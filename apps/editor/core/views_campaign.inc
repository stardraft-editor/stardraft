// The Campaign window (roadmap R25; portable, core.inc): File > Campaign > New campaign, Open campaign and Show the
// campaign. A campaign is a folder with campaign.json (stardraft/campaign.h): its maps in their order. The window shows
// them as a flow chart (CampaignChart, views_campaign_chart.inc): a card with a picture for each map, or for each copy that
// the build writes, and lines with the values of the scenario outcomes that take them. The + of a card adds the next map
// and the way to it; the panel at the right has the selected map's facts and its commands (open, copy parts of it to other
// maps, move, rename, take out, build one). Under the chart: the scenario outcomes against the maps (CampaignTable:
// docs/dev/campaign-outcomes.md), and the results of the checks. The build (stardraft/campaign_build.h) writes the
// campaign into its output folder for its target (Remastered or Classic), at the top.
//
// The chart is of the map files as they are saved (campaignFlow), read again when one changes. A command that changes a
// map changes its open tab (one undo step) and saves it, or its file.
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
    if (!campaigns()) return here;  // (no map is of a campaign: SHL-150)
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
void openAny(const std::filesystem::path& path, const std::filesystem::path& here);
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
    return n.empty() ? (unit == 181 ? tr(L"Cantina") : tr(L"Unit ") + std::to_wstring(unit)) : n;
}

// A form: rows of a label and a control (a text field with or without its Browse button, or a dropdown), and a note.
class CampaignFormView final : public draw::View {
public:
    static constexpr int kLabelW = 120, kBoxW = 400, kBrowseW = 88, kGap = 8;  // (px at 100 %)
    stardraft::kit::TextField& text(const std::wstring& label, const std::wstring& value, const std::wstring& placeholder = {}, const std::wstring& browse = {},
                                      std::function<std::wstring()> file = {}) {  // (file: what Browse asks for in place of a folder)
        Row& row = addRow(label);
        row.field = std::make_unique<stardraft::kit::TextField>();
        row.field->setText(value), row.field->setPlaceholder(placeholder);
        add(*row.field, {0, 0, 0, 0});
        if (!browse.empty()) {
            row.browse = std::make_unique<stardraft::kit::Button>(tr(L"Browse\x2026"), stardraft::kit::Tone::Normal, [f = row.field.get(), browse, file = std::move(file)] {
                const std::wstring dir = file ? file() : shellPickFolder(browse);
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
    // Check boxes in two columns.
    std::vector<stardraft::kit::CheckBox*> checks(const std::wstring& label, const std::vector<std::wstring>& texts, const std::vector<bool>& on) {
        Row& row = addRow(label);
        std::vector<stardraft::kit::CheckBox*> out;
        for (size_t i = 0; i < texts.size(); ++i) {
            row.boxes.push_back(std::make_unique<stardraft::kit::CheckBox>(texts[i], i < on.size() && on[i]));
            row.boxes.back()->setPlainLabel(true);
            add(*row.boxes.back(), {0, 0, 0, 0});
            out.push_back(row.boxes.back().get());
        }
        return out;
    }
    void note(const std::wstring& text, int lines) {
        note_.setText(text), note_.setTone(stardraft::kit::LabelTone::Dim), note_.setWrap(true), noteLines_ = lines;
        add(note_, {0, 0, 0, 0});
    }
    void focusFirst() { focused_ = false; }  // (at the next picture: the dialog shows again after an error)
    // The content's size.
    draw::Point size() const {
        int h = noteLines_ ? 4 + noteLines_ * 18 : 0;
        for (const Row& row : rows_) h += rowHeight(row);
        return {scale(kLabelW + kBoxW), scale(h)};
    }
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
        const int h = scale(stardraft::kit::kFieldH), x = scale(kLabelW);
        int y = 0;
        for (Row& row : rows_) {
            row.label->setFrame({0, y, x - scale(kGap), y + h});
            const int right = x + scale(kBoxW) - (row.browse ? scale(kBrowseW + kGap) : 0);
            if (row.field) row.field->setFrame({x, y, right, y + h});
            if (row.list) row.list->setFrame({x, y, right, y + h});
            if (row.browse) row.browse->setFrame({right + scale(kGap), y, right + scale(kGap + kBrowseW), y + h});
            for (size_t i = 0; i < row.boxes.size(); ++i) {
                const int bx = x + int(i % 2) * scale(kCheckW), by = y + int(i / 2) * scale(kCheckH);
                row.boxes[i]->setFrame({bx, by, bx + scale((i % 2 ? kBoxW - kCheckW : kCheckW) - kGap), by + scale(kCheckH)});
            }
            y += scale(rowHeight(row));
        }
        note_.setFrame({0, y + scale(4), width(), y + scale(4 + noteLines_ * 18)});
    }

private:
    struct Row {
        std::unique_ptr<stardraft::kit::Label> label;
        std::unique_ptr<stardraft::kit::TextField> field;
        std::unique_ptr<stardraft::kit::Dropdown> list;
        std::unique_ptr<stardraft::kit::Button> browse;
        std::vector<std::unique_ptr<stardraft::kit::CheckBox>> boxes;
    };
    static constexpr int kCheckW = 230, kCheckH = 26;  // (the first column of check boxes)
    static int rowHeight(const Row& row) {
        return row.boxes.empty() ? stardraft::kit::kFormRowH : int(row.boxes.size() + 1) / 2 * kCheckH + stardraft::kit::kFormRowH - stardraft::kit::kFieldH;
    }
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
        location = &view.text(tr(L"Location"), defaultProjectsFolder().make_preferred().wstring(), {}, tr(L"Select campaign folder"));
        output = &view.text(tr(L"Output folder"), L"", L"output", tr(L"Select output folder"));
        target = &view.pick(tr(L"Target"), campaignTargetItems(), 0);
        view.note(tr(L"The campaign gets its own folder in the location. Put your maps in its \"source\" folder. Build campaign writes the finished maps to the output folder."), 3);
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
        for (int p = 1; p <= 12; ++p) players.push_back({std::wstring(tr(L"Player")) + L" " + std::to_wstring(p), -1, -1});
        unit = &view.pick(tr(L"Counter unit"), std::move(items), int(std::find(units.begin(), units.end(), d.unit) - units.begin()));
        player = &view.pick(tr(L"Counter player"), std::move(players), d.player);
        view.note(campaignText(tr(L"Triggers in {1} set the value, and later maps read it. Enter 2 to 8 values. The game stores the value as deaths of the counter unit: 1 for A, 2 for B."), map), 3);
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

// The parts of a map that another one can take (CampaignParts), in the order of the forms' check boxes.
struct CampaignPartItem {
    const wchar_t* label;
    bool stardraft::CampaignParts::*part;
};
constexpr CampaignPartItem kCampaignParts[] = {
    {L"Units, upgrades, technologies", &stardraft::CampaignParts::settings},
    {L"Unit names", &stardraft::CampaignParts::unitNames},
    {L"Players and forces", &stardraft::CampaignParts::players},
    {L"Switch names", &stardraft::CampaignParts::switches},
    {L"Title and description", &stardraft::CampaignParts::title},
    {L"Locations", &stardraft::CampaignParts::locations},
    {L"Terrain", &stardraft::CampaignParts::terrain},
};
std::vector<stardraft::kit::CheckBox*> campaignPartChecks(CampaignFormView& view, const std::wstring& label, int count, int on) {
    std::vector<std::wstring> texts;
    std::vector<bool> ticks;
    for (int i = 0; i < count; ++i) texts.push_back(tr(kCampaignParts[i].label)), ticks.push_back(i < on);
    return view.checks(label, texts, ticks);
}
stardraft::CampaignParts campaignPartsOf(const std::vector<stardraft::kit::CheckBox*>& boxes) {
    stardraft::CampaignParts p;
    for (size_t i = 0; i < boxes.size(); ++i) p.*kCampaignParts[i].part = boxes[i]->on();
    return p;
}
std::wstring campaignMapName(size_t i) { return gCampaign.mapFile(i).stem().wstring(); }

// When the game goes from a map to the next one: always, or with one value of a scenario outcome that is set in the map or
// before it.
struct CampaignWhen {
    std::vector<std::pair<int, int>> values{{-1, -1}};  // (decision, value) of each item
    std::vector<stardraft::kit::DropdownItem> items;
    explicit CampaignWhen(int from) {
        items.push_back({tr(L"Always"), -1, -1});
        for (size_t d = 0; d < gCampaign.decisions.size(); ++d) {
            const stardraft::CampaignDecision& dec = gCampaign.decisions[d];
            if (const int m = gCampaign.mapIndex(dec.map); m < 0 || m > from) continue;
            for (size_t o = 0; o < dec.outcomes.size(); ++o) {
                std::wstring text = campaignText(tr(L"{1}: {2}"), widen(dec.name));
                if (const size_t at = text.find(L"{2}"); at != std::wstring::npos) text.replace(at, 3, widen(dec.outcomes[o]));
                items.push_back({std::move(text), -1, -1}), values.push_back({int(d), int(o)});
            }
        }
    }
};

// The + of a map: which map comes next, and when. The map is a new one, a copy, a file, or one of the campaign.
struct CampaignNextForm {
    enum Kind { New, Copy, File, Existing };
    CampaignFormView view;
    CampaignWhen when;
    stardraft::kit::Dropdown *what, *whenList;
    stardraft::kit::TextField* name;
    std::vector<stardraft::kit::CheckBox*> parts;
    std::vector<int> maps;  // the campaign's maps in the list, after the first three items
    // `size`: the map's size and tileset. `goes`: the map has a next map now.
    CampaignNextForm(int from, const std::wstring& size, bool goes) : when(from) {
        const std::wstring map = campaignMapName(size_t(from));
        std::vector<stardraft::kit::DropdownItem> items{{campaignText(tr(L"New map, {1}"), size), int(UiIcon::Add), -1}, {campaignText(tr(L"Copy of {1}"), map), int(UiIcon::Map), -1},
                                                        {tr(L"Map file\x2026"), int(UiIcon::Open), -1}};
        for (int i = 0; i < int(gCampaign.maps.size()); ++i)
            if (i != from) items.push_back({campaignMapName(size_t(i)), int(UiIcon::Link), -1}), maps.push_back(i);
        what = &view.pick(tr(L"Next map"), std::move(items), 0);
        name = &view.text(tr(L"Name"), widen(stardraft::campaignNextName(gCampaign, from)));
        whenList = &view.pick(tr(L"When"), when.items, 0);
        parts = campaignPartChecks(view, tr(L"Settings to copy"), 6, 4);
        view.note(goes ? campaignText(tr(L"{1} already has a next map. \"Always\" replaces it. A value adds a branch for that value only."), map)
                       : campaignText(tr(L"The Victory triggers in {1} get the new next map. If there are none, a new trigger gives Victory when the opponents have no buildings."), map),
                  2);
        what->onChange = [this](int) { sync(); };
    }
    Kind kind() const { return Kind(std::min(what->value(), 3)); }
    int existing() const { return kind() == Existing ? maps[size_t(what->value() - 3)] : -1; }
    void sync() {
        name->setReadOnly(kind() != New && kind() != Copy);
        for (stardraft::kit::CheckBox* b : parts) b->setEnabled(kind() == New);
    }
};

// The + of a map dragged onto another one: only when the game goes there.
struct CampaignLinkForm {
    CampaignFormView view;
    CampaignWhen when;
    stardraft::kit::Dropdown* whenList;
    // `goes`: the map goes to other maps now.
    CampaignLinkForm(int from, int to, bool goes) : when(from) {
        whenList = &view.pick(tr(L"When"), when.items, 0);
        std::wstring text = campaignText(tr(L"After a victory in {1}, the game goes to {2}."), campaignMapName(size_t(from)));
        if (const size_t at = text.find(L"{2}"); at != std::wstring::npos) text.replace(at, 3, campaignMapName(size_t(to)));
        if (goes) text += L" " + campaignText(tr(L"{1} already has a next map. \"Always\" replaces it. A value adds a branch for that value only."), campaignMapName(size_t(from)));
        view.note(text, goes ? 3 : 1);
    }
};

// Copy to other maps: the parts of a map, and the maps that take them.
struct CampaignCopyForm {
    CampaignFormView view;
    std::vector<stardraft::kit::CheckBox*> parts, to;
    std::vector<int> maps;
    explicit CampaignCopyForm(int from, int only = -1) {
        parts = campaignPartChecks(view, tr(L"Settings"), int(std::size(kCampaignParts)), 2);
        std::vector<std::wstring> names;
        for (int i = 0; i < int(gCampaign.maps.size()); ++i)
            if (i != from) names.push_back(campaignMapName(size_t(i))), maps.push_back(i);
        std::vector<bool> ticks;
        for (int m : maps) ticks.push_back(only < 0 || m == only);
        to = view.checks(tr(L"Maps"), names, ticks);
        view.note(tr(L"These settings replace the same settings in the selected maps. The maps are saved. Terrain needs maps of the same size."), 2);
    }
};

class CampaignView final : public draw::View {
public:
    CampaignView()
        : add_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Add)), stardraft::kit::IconStyle::Boxed, L"Add map", [this] { addMenu(); }),
          output_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Folder)), stardraft::kit::IconStyle::Boxed, L"Change output folder\x2026", [this] { changeOutput(); }),
          openOutput_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::OpenExternal)), stardraft::kit::IconStyle::Boxed, L"Show output folder", [] { shellOpenFolder(gCampaign.outputFolder()); }),
          check_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Check)), stardraft::kit::IconStyle::Boxed, L"Check campaign", [this] { checkAll(); }),
          build_(L"Build campaign", stardraft::kit::Tone::Primary, [this] { buildAll(); }),
          open_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Open)), stardraft::kit::IconStyle::Boxed, L"Open map", [this] { openSelected(); }),
          next_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Add)), stardraft::kit::IconStyle::Boxed, L"Add next map\x2026", [this] { addNext(selected()); }),
          copy_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Copy)), stardraft::kit::IconStyle::Boxed, L"Copy settings\x2026", [this] { copyTo(); }),
          rename_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Rename)), stardraft::kit::IconStyle::Boxed, L"Rename\x2026", [this] { renameMap(); }),
          one_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Build)), stardraft::kit::IconStyle::Boxed, L"Build one copy\x2026", [this] { buildOne(); }),
          remove_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Remove)), stardraft::kit::IconStyle::Boxed, L"Remove from campaign", [this] { takeOut(); }),
          removeLink_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Delete)), stardraft::kit::IconStyle::Boxed, L"Remove link", [this] { removeLink(); }),
          addDecision_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Add)), stardraft::kit::IconStyle::Boxed, L"Add scenario outcome\x2026", [this] { addDecision(); }),
          editDecision_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Edit)), stardraft::kit::IconStyle::Boxed, L"Edit scenario outcome\x2026", [this] { editDecision(); }),
          removeDecision_(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Delete)), stardraft::kit::IconStyle::Boxed, L"Remove scenario outcome", [this] { removeDecision(); }) {
        title_.setFont(kitpaint::titleFontDesc());
        note_.setTone(stardraft::kit::LabelTone::Dim), note_.setPath(true);
        target_.setItems(campaignTargetItems());
        target_.onChange = [this](int i) { setTarget(i == 1 ? stardraft::CampaignTarget::Classic : stardraft::CampaignTarget::Remastered); };
        checks_.label = [this](int i) {
            const auto& [stops, text] = results_[size_t(i)];
            return (stops ? tr(L"Error: ") : tr(L"Warning: ")) + text;
        };
        checks_.setEmptyHint(L"Not checked yet");
        mode_.setTabs({{tr(L"Maps"), -1, false, false, tr(L"Maps of the campaign and the links between them")}, {tr(L"Copies"), -1, false, false, tr(L"Maps that the build writes, one for each combination of values")}});
        mode_.select(0), mode_.movable = false;
        mode_.onSelect = [this](int) { showFlow(), enable(); };
        below_.movable = false;
        below_.onSelect = [this](int) { showBelow(); };
        chart_.emptyHint = tr(L"No maps. Drop map files here.");
        chart_.onSelect = [this] { showSelected(); };
        chart_.onOpen = [this](int) { openSelected(); };
        chart_.onNext = [this](int i) { addNext(mapOfCard(i)); };
        chart_.onLink = [this](int a, int b) { linkMaps(mapOfCard(a), mapOfCard(b)); };
        chart_.onMenu = [this](int i, draw::Point at) { cardMenu(i, at); };
        chart_.onZoom = [this] { fitChart(); };
        chart_.onRemove = [this] { selectedLink() ? removeLink() : takeOut(); };
        chart_.onStep = [this](int d) { move(d); };
        chart_.dropOut = [this](draw::Point p) { return panel_.contains(fromChart(p)); };
        chart_.dropText = [this](int i, CampaignChart::Drop at) { return dropText(i, at); };
        chart_.onDrop = [this](int i, CampaignChart::Drop at) { dropped(i, at); };
        chart_.onDrag = [this] { showSelected(); };
        scroll_.setHorizontal(true), scroll_.setContent(&chart_);
        table_.emptyHint = tr(L"No scenario outcomes");
        table_.onEdit = [this](int) { editDecision(); };
        table_.onSelect = [this] { enable(); };
        table_.onMap = [this](int m) { selectMap(m); };
        tableScroll_.setHorizontal(true), tableScroll_.setContent(&table_);
        for (draw::View* v : std::initializer_list<draw::View*>{&title_, &note_, &target_, &output_, &openOutput_, &check_, &build_, &mode_, &add_, &scroll_,
                                                                &open_, &next_, &copy_, &rename_, &remove_, &one_, &removeLink_, &addDecision_,
                                                                &below_, &editDecision_, &removeDecision_, &tableScroll_, &checks_})
            add(*v, {0, 0, 0, 0});
    }
    static draw::Point size() { return {scale(1180), scale(780)}; }
    static draw::Point smallest() { return {scale(900), scale(600)}; }

    // The campaign again (another one opened, or its list changed).
    void refresh() {
        title_.setText(gCampaign.name.empty() ? std::wstring(L"Campaign") : widen(gCampaign.name));
        note_.setText(gCampaign.folder.wstring());
        target_.setValue(gCampaign.target == stardraft::CampaignTarget::Classic ? 1 : 0);
        if (gCampaign.folder != resultsOf_) clearResults();  // (another campaign: its checks are not run yet)
        readFlow();
        if (selected() < 0 && !selectedLink() && !gCampaign.maps.empty()) selectMap(0);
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
        setMessage(results_.empty() ? tr(L"Found no problems") : results_.size() == 1 ? tr(L"Found 1 problem") : campaignText(tr(L"Found {1} problems"), std::to_wstring(results_.size())));
    }
    // The results of the checks as text (a snapshot prints them).
    std::vector<std::pair<bool, std::wstring>> results() const { return results_; }

    // Each turn of the event loop while the window shows: the buttons follow the main window's open map, and the chart the
    // map files (looked at once a second).
    void follow() {
        enable();
        const auto now = std::chrono::steady_clock::now();
        if (now - looked_ < std::chrono::seconds(1)) return;
        looked_ = now;
        if (stampOfMaps() != stamp_) readFlow(), enable();
    }
    // The chart shows the copies (a snapshot), or map i is selected.
    void showCopies(bool on) { mode_.select(on ? 1 : 0), showFlow(), enable(); }
    void selectMap(int i) {
        if (copiesShown() && !flow_.copies.empty()) {
            const auto at = std::find_if(flow_.copies.begin(), flow_.copies.end(), [i](const stardraft::CampaignVariant& v) { return v.map == i; });
            chart_.select(at == flow_.copies.end() ? -1 : int(at - flow_.copies.begin()));
        } else {
            chart_.select(i >= 0 && i < int(gCampaign.maps.size()) ? i : -1);
        }
        if (draw::Rect r = chart_.cardRect(chart_.card()); !r.empty()) r.left -= 14, r.right += 14, scroll_.scrollTo(r);  // with its + button
        showSelected();
    }
    void selectLink(int i) { chart_.select(-1, i), showSelected(); }
    const stardraft::CampaignFlow& flow() const { return flow_; }
    // Files dropped on the window: maps for the campaign.
    void dropFile(const std::filesystem::path& f) {
        std::wstring ext = f.extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        if (!gCampaignOpen) return;
        if (ext != L".scx" && ext != L".scm") return setMessage(campaignText(tr(L"Did not add {1}. A campaign has only maps (.scx, .scm)."), f.filename().wstring()));
        addFile(f);
    }
    void repaint() {
        if (host()) chart_.invalidate();
    }

    void resized() override {
        const int pad = scale(16), bh = scale(stardraft::kit::kButtonH), gap = scale(8), side = scale(264);
        const auto row = [&](int right, int y, std::initializer_list<std::pair<draw::View*, int>> views) {  // (from the right)
            for (const auto& [v, w] : views) v->setFrame({right - scale(w), y, right, y + bh}), right -= scale(w) + scale(4);
            return right;
        };
        const int topRight = row(width() - pad, pad, {{&build_, 130}, {&check_, 28}, {&openOutput_, 28}, {&output_, 28}, {&target_, 210}});
        title_.setFrame({pad, pad - scale(4), topRight - pad, pad + scale(22)});
        note_.setFrame({pad, pad + scale(22), topRight - pad, pad + scale(40)});

        const int top = pad + bh + scale(20), belowH = std::clamp(table_.contentSize().y + scale(stardraft::kit::kScrollBarW), scale(120), height() / 3), split = height() - pad - belowH;
        const int right = width() - pad - side - gap * 2;
        mode_.setFrame({pad, top, pad + scale(220), top + bh});
        row(right, top, {{&add_, 28}});
        scroll_.setFrame({pad, top + bh + gap, right, split - gap - bh - gap});
        fitChart();
        panel_ = {right + gap * 2, top, width() - pad, height() - pad};

        // The selected map's or link's tool bar is under the panel's title; what takes it out is at the right.
        int x = panel_.left + scale(12);
        toolsTop_ = panel_.top + scale(46);
        for (stardraft::kit::IconButton* b : {&open_, &next_, &copy_, &rename_, &one_}) b->setFrame({x, toolsTop_, x + bh, toolsTop_ + bh}), x += bh + scale(4);
        for (stardraft::kit::IconButton* b : {&remove_, &removeLink_}) b->setFrame({panel_.right - scale(12) - bh, toolsTop_, panel_.right - scale(12), toolsTop_ + bh});

        const int by = split - bh;
        below_.setFrame({pad, by, pad + scale(420), by + bh});
        row(right, by, {{&removeDecision_, 28}, {&editDecision_, 28}, {&addDecision_, 28}});
        tableScroll_.setFrame({pad, split + gap, right, height() - pad});
        checks_.setFrame(tableScroll_.frame());
        fitTable();
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        kitpaint::drawBox(c, panel_, kPanel, kBorder);
        c.pushClip(panel_);
        if (chart_.dragged() >= 0) paintOut(c);
        else paintPanel(c);
        c.popClip();
    }
    void enable() {
        const int i = selected();
        const AppState& app = shellState();
        auto set = [](auto& b, bool on) {
            if (b.enabled() != on) b.setEnabled(on);
        };
        const int n = int(gCampaign.maps.size());
        const bool opens = i >= 0 && size_t(i) < flow_.maps.size() && flow_.maps[size_t(i)].error.empty();
        openMap_ = app.ed && app.ed->isOpen() && !app.ed->path().empty() && gCampaignOpen;
        set(add_, gCampaignOpen);
        set(remove_, i >= 0), set(open_, opens), set(rename_, opens), set(one_, opens);
        set(next_, opens), set(copy_, opens && n > 1), set(addDecision_, i >= 0);
        set(editDecision_, selectedDecision() >= 0), set(removeDecision_, selectedDecision() >= 0);
        set(check_, n > 0), set(build_, n > 0);
        table_.mark(i);
    }

private:
    // --- The picture of the campaign ----------------------------------------------------------------------------------
    bool copiesShown() const { return mode_.selected() == 1; }
    int mapOfCard(int i) const {
        if (!copiesShown()) return i;
        return i >= 0 && i < int(flow_.copies.size()) ? flow_.copies[size_t(i)].map : -1;
    }
    std::wstring stampOfMaps() const {
        std::wstring s = gCampaign.folder.wstring();
        for (size_t i = 0; i < gCampaign.maps.size(); ++i) {
            std::error_code ec;
            const std::filesystem::path f = gCampaign.mapFile(i);
            const auto time = std::filesystem::last_write_time(f, ec);
            s += L"|" + f.wstring() + L":" + (ec ? L"-" : std::to_wstring((long long)time.time_since_epoch().count()));
        }
        return s;
    }
    void readFlow() {
        stamp_ = stampOfMaps();
        const int map = selected();
        flow_ = stardraft::campaignFlow(gCampaign);
        showFlow(map);
    }
    static std::wstring valueNames(const stardraft::CampaignLink& l, bool full) {
        std::wstring s;
        for (size_t d = 0; d < l.values.size(); ++d) {
            if (l.values[d].empty()) continue;
            const stardraft::CampaignDecision& dec = gCampaign.decisions[d];
            std::wstring values;
            for (int v : l.values[d])
                if (size_t(v) < dec.outcomes.size()) values += (values.empty() ? L"" : L", ") + widen(dec.outcomes[size_t(v)]);
            s += (s.empty() ? L"" : full ? L"\n" : L" \xB7 ") + (full ? widen(dec.name) + L": " + values : values);
        }
        return s;
    }
    std::wstring sizeText(const stardraft::CampaignFlowMap& m) const { return std::to_wstring(m.width) + L" \xD7 " + std::to_wstring(m.height) + L" \xB7 " + tr(kTilesetNames[m.era & 7]); }
    // The chart and the table from flow_. `map`: the map that stays selected (-2: the one now).
    void showFlow(int map = -2) {
        if (map == -2) map = panelMap_;
        const bool copies = copiesShown();
        std::vector<CampaignChart::Card> cards;
        std::vector<CampaignChart::Link> links;
        const auto& ways = copies ? flow_.copyLinks : flow_.links;
        const size_t count = copies ? flow_.copies.size() : flow_.maps.size();
        for (size_t i = 0; i < count; ++i) {
            const size_t k = copies ? size_t(flow_.copies[i].map) : i;
            const stardraft::CampaignFlowMap& m = flow_.maps[k];
            CampaignChart::Card card;
            card.file = gCampaign.mapFile(k);
            card.name = std::to_wstring(k + 1) + L". " + campaignMapName(k);
            card.missing = !m.error.empty(), card.plus = !card.missing;
            card.note = card.missing ? tr(L"Could not open the map") : sizeText(m);
            card.tip = card.missing ? trMessage(m.error) : !m.title.empty() ? widen(m.title) : campaignMapName(k);
            if (copies) {
                for (size_t d = 0; d < flow_.copies[i].outcomes.size(); ++d)
                    if (const int o = flow_.copies[i].outcomes[d]; o >= 0) {
                        card.pills.push_back({widen(gCampaign.decisions[d].outcomes[size_t(o)]), CampaignTone::Accent});
                        card.tip += L"\n" + widen(gCampaign.decisions[d].name) + L": " + widen(gCampaign.decisions[d].outcomes[size_t(o)]);
                    }
                card.tip += L"\n" + widen(stardraft::campaignVariantName(gCampaign, flow_.copies[i]));
            } else {
                bool goes = false;
                for (const stardraft::CampaignLink& l : flow_.links) {
                    goes |= l.from == int(i);
                    if (l.from != int(i) || l.to > int(i)) continue;
                    card.pills.push_back({l.to == int(i) ? tr(L"Link to itself") : campaignText(tr(L"Back to {1}"), campaignMapName(size_t(l.to))), CampaignTone::Neutral});
                }
                if (!m.lost.empty()) card.pills.push_back({tr(L"Unknown next map"), CampaignTone::Bad}), card.tip += L"\n" + campaignText(tr(L"The campaign has no map \"{1}\""), widen(m.lost[0]));
                else if (!goes && !card.missing && i + 1 < count) card.pills.push_back({tr(L"No next map"), CampaignTone::Warn});
                for (int d : gCampaign.decisionsSetIn(int(i))) card.pills.push_back({campaignText(tr(L"Sets {1}"), widen(gCampaign.decisions[size_t(d)].name)), CampaignTone::Good});
                if (m.copies > 1) card.pills.push_back({campaignText(tr(L"{1} copies"), std::to_wstring(m.copies)), CampaignTone::Neutral});
            }
            cards.push_back(std::move(card));
        }
        for (const stardraft::CampaignLink& l : ways) {
            const std::wstring from = copies ? widen(stardraft::campaignVariantName(gCampaign, flow_.copies[size_t(l.from)])) : campaignMapName(size_t(l.from));
            const std::wstring to = copies ? widen(stardraft::campaignVariantName(gCampaign, flow_.copies[size_t(l.to)])) : campaignMapName(size_t(l.to));
            const std::wstring values = valueNames(l, true);
            links.push_back({l.from, l.to, valueNames(l, false), from + L" \x2192 " + to + (values.empty() ? L"" : L"\n" + values)});
        }
        chart_.movable = !copies;
        chart_.emptyHint = copies && !flow_.error.empty() ? trMessage(flow_.error) : tr(L"No maps. Drop map files here.");
        chart_.set(std::move(cards), std::move(links));
        if (map >= 0 && mapOfCard(chart_.card()) != map) {
            chart_.select(-1);
            for (size_t i = 0; i < count; ++i)
                if (mapOfCard(int(i)) == map) {
                    chart_.select(int(i));
                    break;
                }
        }
        fitChart();

        std::vector<std::wstring> names;
        std::vector<CampaignTable::Row> rows;
        for (size_t k = 0; k < gCampaign.maps.size(); ++k) names.push_back(std::to_wstring(k + 1) + L". " + campaignMapName(k));
        for (size_t d = 0; d < gCampaign.decisions.size(); ++d) {
            const stardraft::CampaignDecision& dec = gCampaign.decisions[d];
            CampaignTable::Row row;
            row.name = widen(dec.name);
            for (const std::string& o : dec.outcomes) row.values += (row.values.empty() ? L"" : L", ") + widen(o);
            const int owner = gCampaign.mapIndex(dec.map);
            const auto has = [&](const std::vector<int>& v) { return std::find(v.begin(), v.end(), int(d)) != v.end(); };
            for (size_t k = 0; k < flow_.maps.size(); ++k) {
                std::vector<CampaignTable::Cell> cells;
                const stardraft::CampaignFlowMap& m = flow_.maps[k];
                if (int(k) == owner) cells.push_back(has(m.sets) ? CampaignTable::Cell::Sets : CampaignTable::Cell::SetHere);
                if (has(m.reads)) cells.push_back(CampaignTable::Cell::Reads);
                else if (has(m.carries)) cells.push_back(CampaignTable::Cell::Carries);
                row.cells.push_back(std::move(cells));
            }
            rows.push_back(std::move(row));
        }
        table_.set(std::move(names), std::move(rows));
        resized();  // (the table's height)
        showBelow();
        showSelected();
    }
    // The content of a scroll view: its own size, or all the room that the bars leave.
    static void fitContent(stardraft::kit::ScrollView& in, draw::View& content, draw::Point want) {
        const int bar = scale(stardraft::kit::kScrollBarW);
        const bool across = want.x > in.width(), down = want.y > in.height() - (across ? bar : 0);
        content.setSize(std::max(want.x, in.width() - (down ? bar : 0)), std::max(want.y, in.height() - (across ? bar : 0)));
        in.refresh();
    }
    void fitChart() {
        chart_.fit(scroll_.width(), scroll_.height());
        fitContent(scroll_, chart_, chart_.contentSize());
    }
    void fitTable() { fitContent(tableScroll_, table_, table_.contentSize()); }
    void showBelow() {
        const int at = std::max(0, below_.selected());
        below_.setTabs({{tr(L"Scenario outcomes"), -1}, {results_.empty() ? tr(L"Checks") : campaignText(tr(L"Checks ({1})"), std::to_wstring(results_.size())), -1}});
        below_.select(at);
        tableScroll_.setVisible(at == 0), addDecision_.setVisible(at == 0), editDecision_.setVisible(at == 0), removeDecision_.setVisible(at == 0);
        checks_.setVisible(at == 1);
        invalidate();
    }
    // The panel for the selected map or link.
    void showSelected() {
        const int i = selected();
        panelMap_ = i;
        const bool still = chart_.dragged() < 0;  // (while a map is dragged, the panel is the place to take it out)
        for (stardraft::kit::IconButton* b : {&open_, &next_, &copy_, &rename_, &remove_, &one_}) b->setVisible(i >= 0 && still);
        removeLink_.setVisible(selectedLink() != nullptr && still);
        enable();
        invalidate();
    }
    const stardraft::CampaignLink* selectedLink() const {
        const auto& ways = copiesShown() ? flow_.copyLinks : flow_.links;
        return chart_.link() >= 0 && chart_.link() < int(ways.size()) ? &ways[size_t(chart_.link())] : nullptr;
    }
    void paintPanel(draw::Canvas& c) {
        const int x = panel_.left + scale(12), right = panel_.right - scale(12);
        int y = panel_.top + scale(12);
        const auto line = [&](const std::wstring& text, draw::Color col, unsigned flags = draw::kWrap) {
            const int h = std::max(scale(18), c.measureBox(text, right - x, flags).y);
            c.text({x, y, right, y + h}, text, col, flags);
            y += h + scale(2);
        };
        const auto group = [&](const std::wstring& name, const std::wstring& text) {
            if (text.empty()) return;
            y += scale(6);
            const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
            c.text({x, y, right, y + scale(18)}, name, kDim, draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
            y += scale(18);
            line(text, kText);
        };
        const auto title = [&](const std::wstring& text) {
            const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
            c.text({x, y, right, y + scale(28)}, text, kText, draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
            y += scale(30);
        };
        if (const stardraft::CampaignLink* l = selectedLink()) {
            title(tr(L"Link"));
            y = toolsTop_ + scale(36);
            group(tr(L"From map"), campaignMapName(size_t(mapOfCard(l->from))));
            group(tr(L"To map"), campaignMapName(size_t(mapOfCard(l->to))));
            const std::wstring values = valueNames(*l, true);
            group(tr(L"When"), values.empty() ? tr(L"Always") : values);
            return;
        }
        const int i = selected();
        if (i < 0 || size_t(i) >= flow_.maps.size()) {
            title(tr(L"No map selected"));
            return line(tr(L"Drag a map to move it. Drag its + onto another map to link them."), kDim);
        }
        const stardraft::CampaignFlowMap& m = flow_.maps[size_t(i)];
        title(campaignMapName(size_t(i)));
        y = toolsTop_ + scale(40);
        if (!m.error.empty()) return line(trMessage(m.error), kBad);
        CampaignChart::Card card;
        card.file = gCampaign.mapFile(size_t(i));
        const draw::Rect pic{x, y, right, y + scale(200)};
        c.fill(pic, kBg);
        CampaignChart::paintPicture(c, card, pic);
        y = pic.bottom + scale(8);
        line(sizeText(m), kDim);
        if (campaignOutside(size_t(i))) line(gCampaign.mapFile(size_t(i)).parent_path().wstring(), kDim);
        group(tr(L"Title"), widen(m.title));
        std::wstring next, sets, reads;
        for (const stardraft::CampaignLink& l : flow_.links)
            if (l.from == i) {
                const std::wstring values = valueNames(l, false);
                next += (next.empty() ? L"" : L"\n") + campaignMapName(size_t(l.to)) + (values.empty() ? L"" : L" (" + values + L")");
            }
        for (int d : gCampaign.decisionsSetIn(i)) sets += (sets.empty() ? L"" : L", ") + widen(gCampaign.decisions[size_t(d)].name);
        for (int d : m.reads) reads += (reads.empty() ? L"" : L", ") + widen(gCampaign.decisions[size_t(d)].name);
        group(tr(L"Next map"), next.empty() ? tr(L"None") : next);
        group(tr(L"Sets"), sets);
        group(tr(L"Reads"), reads);
        group(tr(L"Copies"), m.copies > 1 ? std::to_wstring(m.copies) : std::wstring());
    }
    // While a map is dragged: the panel takes it out of the campaign.
    void paintOut(draw::Canvas& c) {
        const bool on = chart_.drop().kind == CampaignChart::Drop::Out;
        kitpaint::drawBox(c, panel_, on ? kSel : kPanel, on ? kAccentBright : kBorder);
        const int s = scale(32), x = (panel_.left + panel_.right - s) / 2, y = (panel_.top + panel_.bottom) / 2 - s;
        c.icon({x, y, x + s, y + s}, int(UiIcon::Remove), on ? kAccentBright : kDim, s);
        c.text({panel_.left + scale(12), y + s + scale(8), panel_.right - scale(12), y + s + scale(60)}, tr(L"Drop here to remove the map from the campaign. The file is not deleted."), on ? kAccentBright : kDim,
               draw::kWrap | draw::kCenter);
    }
    draw::Point fromChart(draw::Point p) const {
        const draw::Point o = chart_.origin(), mine = origin();
        return {o.x - mine.x + p.x, o.y - mine.y + p.y};
    }
    static stardraft::kit::MenuItem campaignItem(const std::wstring& label, UiIcon icon, bool enabled, std::function<void()> run, const wchar_t* keys = L"") {
        stardraft::kit::MenuItem m;
        m.label = label, m.icon = int(icon), m.enabled = enabled, m.run = std::move(run), m.shortcut = keys;
        return m;
    }
    void addMenu() {
        const draw::Rect r = add_.frame();
        shellPopupMenuAt(*this, {r.left, r.bottom}, {campaignItem(tr(L"Add open map"), UiIcon::Map, openMap_, [this] { addOpenMap(); }), campaignItem(tr(L"Add map file\x2026"), UiIcon::Open, true, [this] { addMapFile(); })}, L"", {});
    }
    void cardMenu(int card, draw::Point at) {
        const int i = mapOfCard(card), n = int(gCampaign.maps.size());
        if (i < 0) return;
        stardraft::kit::MenuItem line;
        line.separator = true;
        const auto of = [](const wchar_t* label, UiIcon icon, stardraft::kit::IconButton& b, const wchar_t* keys = L"") { return campaignItem(tr(label), icon, b.enabled(), b.onClick, keys); };
        shellPopupMenuAt(*this, fromChart(at),
                         {of(L"Open map", UiIcon::Open, open_, L"Enter"), of(L"Add next map\x2026", UiIcon::Add, next_, L"Insert"), of(L"Copy settings\x2026", UiIcon::Copy, copy_),
                          of(L"Add scenario outcome\x2026", UiIcon::Flow, addDecision_), of(L"Rename\x2026", UiIcon::Rename, rename_), of(L"Build one copy\x2026", UiIcon::Build, one_), line,
                          campaignItem(tr(L"Move earlier"), UiIcon::Back, i > 0, [this] { move(-1); }, L"Alt+Left"), campaignItem(tr(L"Move later"), UiIcon::Forward, i + 1 < n, [this] { move(1); }, L"Alt+Right"), line,
                          of(L"Remove from campaign", UiIcon::Remove, remove_, L"Delete")},
                         campaignMapName(size_t(i)), {});
    }

    // --- A dragged map ---------------------------------------------------------------------------------------------------
    // The plan of a drop that moves map i. False: `why` it cannot go there.
    bool planDrop(int i, CampaignChart::Drop at, stardraft::CampaignMove& plan, std::wstring& why) const {
        int from = -1, to = -1;
        if (at.kind == CampaignChart::Drop::Line) from = flow_.links[size_t(at.at)].from, to = flow_.links[size_t(at.at)].to;
        else if (at.kind == CampaignChart::Drop::Before) from = stardraft::kCampaignAllBefore, to = at.at;
        else {
            const std::vector<int> next = nextOfMap(from = at.at);
            if (next.size() > 1) return why = campaignText(tr(L"{1} has branches. Drop the map on a branch."), campaignMapName(size_t(from))), false;
            if (!next.empty() && next[0] == i) return plan = {}, true;
            if (!next.empty() && next[0] != from) to = next[0];
        }
        std::string err;
        if (stardraft::planCampaignMove(gCampaign, flow_, i, from, to, plan, err)) return true;
        why = campaignText(tr(L"{1} has branches. Remove them first."), campaignMapName(size_t(i)));
        return false;
    }
    std::pair<bool, std::wstring> dropText(int i, CampaignChart::Drop at) const {
        const std::wstring name = at.at >= 0 && at.kind != CampaignChart::Drop::Line ? campaignMapName(size_t(at.at)) : std::wstring();
        if (at.kind == CampaignChart::Drop::Out) return {true, tr(L"Remove from campaign")};
        if (at.kind == CampaignChart::Drop::Onto) return {true, campaignText(tr(L"Copy settings to {1}"), name)};
        stardraft::CampaignMove plan;
        std::wstring why;
        if (!planDrop(i, at, plan, why)) return {false, why};
        if (!plan.any) return {};
        if (at.kind == CampaignChart::Drop::Line) {
            const stardraft::CampaignLink& l = flow_.links[size_t(at.at)];
            std::wstring text = campaignText(tr(L"Between {1} and {2}"), campaignMapName(size_t(l.from)));
            if (const size_t k = text.find(L"{2}"); k != std::wstring::npos) text.replace(k, 3, campaignMapName(size_t(l.to)));
            return {true, text};
        }
        return {true, campaignText(at.kind == CampaignChart::Drop::Before ? tr(L"Before {1}") : tr(L"After {1}"), name)};
    }
    // The steps of a plan in their maps. False: a message said why.
    bool changeWays(const stardraft::CampaignMove& plan, const std::wstring& title) {
        // (all the changes are tried first: a map that cannot change leaves the others as they are)
        for (const stardraft::CampaignMoveStep& step : plan.steps) {
            std::unique_ptr<Editor> own;
            const Editor* now = readMap(step.map, own, title);
            if (!now) return false;
            Editor trial(shellState().data);
            std::string err;
            if (!trial.openChk(now->chk(), err) || !stardraft::applyCampaignMoveStep(trial, gCampaign, step, err)) return shellErrorBox(campaignText(tr(L"Could not change {1}. "), campaignMapName(size_t(step.map))) + trMessage(err), title), false;
        }
        for (const stardraft::CampaignMoveStep& step : plan.steps)
            if (!changeMap(step.map, title, [&](Editor& ed, std::string& err) { return stardraft::applyCampaignMoveStep(ed, gCampaign, step, err); })) return false;
        return true;
    }
    void dropped(int i, CampaignChart::Drop at) {
        if (at.kind == CampaignChart::Drop::Out) return takeOut();
        if (at.kind == CampaignChart::Drop::Onto) return copyTo(at.at);
        const std::wstring title = tr(L"Move map");
        stardraft::CampaignMove plan;
        std::wstring why;
        if (!mapsSaved(title) || !planDrop(i, at, plan, why) || !plan.any) return;
        if (!changeWays(plan, title)) return refresh();
        const std::wstring name = campaignMapName(size_t(i));
        stardraft::placeCampaignMap(gCampaign, i, plan.place);
        saved();
        selectMap(plan.place);
        setMessage(campaignText(tr(L"Moved {1} and updated the links"), name));
    }

    // --- Changes of the maps -------------------------------------------------------------------------------------------
    // Map i open in a tab (-1: in none).
    static int tabOf(int i) {
        for (int t = 0; t < int(gDocs.size()); ++t) {
            const Editor* ed = gDocs[size_t(t)].page ? nullptr : docEditor(t);
            if (ed && !ed->path().empty() && gCampaign.mapIndex(ed->path()) == i) return t;
        }
        return -1;
    }
    // `change` on map i, then the map is saved: in its tab (one undo step there), else in its file. The tab has no
    // unsaved changes (mapsSaved). False: a message said why.
    bool changeMap(int i, const std::wstring& title, const std::function<bool(Editor&, std::string&)>& change) {
        std::string err;
        const std::filesystem::path file = gCampaign.mapFile(size_t(i));
        const int tab = tabOf(i);
        bool ok = false;
        if (tab >= 0) {
            Editor& ed = tab == gActive ? *shellState().ed : *gDocs[size_t(tab)].ed;
            ok = change(ed, err);
            if (ok && tab == gActive) ok = saveMapFile(ed.path(), err), shellState().dirty = true;
            else if (ok && (ok = ed.save(ed.path(), err))) fileStampOf(ed.path(), gDocs[size_t(tab)].fileTime, gDocs[size_t(tab)].fileSize);
        } else {
            Editor ed(shellState().data);
            ok = ed.open(file, err) && change(ed, err) && ed.save(file, err);
        }
        if (!ok) shellErrorBox(campaignText(tr(L"Could not change {1}. "), campaignMapName(size_t(i))) + trMessage(err), title);
        return ok;
    }
    // Map i to read: its tab's, else its file in `own`. Null: a message said why.
    const Editor* readMap(int i, std::unique_ptr<Editor>& own, const std::wstring& title) {
        if (const int tab = tabOf(i); tab >= 0) return docEditor(tab);
        own = std::make_unique<Editor>(shellState().data);
        std::string err;
        if (own->open(gCampaign.mapFile(size_t(i)), err)) return own.get();
        shellErrorBox(trMessage(err), title);
        return nullptr;
    }
    std::vector<int> nextOfMap(int i) const {
        std::vector<int> out;
        for (const stardraft::CampaignLink& l : flow_.links)
            if (l.from == i) out.push_back(l.to);
        return out;
    }
    bool link(int from, int to, std::pair<int, int> when, const std::wstring& title) {
        bool made = false;
        if (!changeMap(from, title, [&](Editor& ed, std::string& err) { return stardraft::linkCampaignMap(ed, gCampaign, from, to, when.first, when.second, made, err); })) return false;
        clearResults();
        setMessage(campaignText(made ? tr(L"Linked {1}. A new trigger gives Victory when the opponents have no buildings.") : tr(L"Linked {1} to the next map"),
                                campaignMapName(size_t(from))));
        return true;
    }
    // The + of map i: its form, the map, and the way to it.
    void addNext(int i) {
        const std::wstring title = tr(L"Add next map");
        if (i < 0 || size_t(i) >= flow_.maps.size() || !mapsSaved(title)) return;
        const std::vector<int> goes = nextOfMap(i);
        CampaignNextForm form(i, sizeText(flow_.maps[size_t(i)]), !goes.empty());
        while (shellRunCampaignForm(form.view, title, tr(L"Add"), this)) {
            int to = form.existing();
            const int place = stardraft::campaignPlaceAfter(i, goes);
            std::string err;
            if (form.kind() == CampaignNextForm::File) {
                const std::filesystem::path f = pickMapFile();
                if (f.empty()) continue;
                if (to = gCampaign.mapIndex(f); to < 0) {
                    gCampaign.add(f);
                    const std::filesystem::path added = gCampaign.maps.back();
                    gCampaign.maps.pop_back();
                    gCampaign.maps.insert(gCampaign.maps.begin() + place, added), to = place;
                    if (!gCampaign.save(err)) shellErrorBox(trMessage(err), title);
                }
            } else if (to < 0) {
                std::unique_ptr<Editor> own;
                const Editor* like = readMap(i, own, title);
                if (!like) return;
                if (!stardraft::newCampaignMap(gCampaign, shellState().data, *like, i, narrow(form.name->text()), form.kind() == CampaignNextForm::Copy, campaignPartsOf(form.parts), place, err)) {
                    shellErrorBox(trMessage(err), title);
                    continue;
                }
                to = place;
            }
            link(i, to, form.when.values[size_t(std::max(0, form.whenList->value()))], title);
            refresh();
            return selectMap(to);
        }
    }
    void linkMaps(int from, int to) {
        const std::wstring title = tr(L"Link maps");
        if (from < 0 || to < 0 || !mapsSaved(title)) return;
        CampaignLinkForm form(from, to, !nextOfMap(from).empty());
        if (form.when.items.size() > 1 || !nextOfMap(from).empty())  // (one way only and none before it: no question)
            if (!shellRunCampaignForm(form.view, title, tr(L"Link"), this)) return;
        link(from, to, form.when.values[size_t(std::max(0, form.whenList->value()))], title);
        refresh();
        selectMap(from);
    }
    void removeLink() {
        const stardraft::CampaignLink* l = selectedLink();
        const std::wstring title = tr(L"Remove link");
        if (!l || !mapsSaved(title)) return;
        const int from = mapOfCard(l->from), to = mapOfCard(l->to);
        if (changeMap(from, title, [&](Editor& ed, std::string&) { return stardraft::unlinkCampaignMap(ed, gCampaign, from, to) > 0; }))
            setMessage(campaignText(tr(L"Removed the link from {1}"), campaignMapName(size_t(from))));
        clearResults(), refresh();
        selectMap(from);
    }
    // Parts of the selected map into other maps of the campaign.
    // `only`: the one map that is ticked (-1: all).
    void copyTo(int only = -1) {
        const int i = selected();
        const std::wstring title = tr(L"Copy settings");
        if (i < 0 || !mapsSaved(title)) return;
        CampaignCopyForm form(i, only);
        if (!shellRunCampaignForm(form.view, title, tr(L"Copy"), this)) return;
        const stardraft::CampaignParts parts = campaignPartsOf(form.parts);
        if (!parts.any()) return;
        std::unique_ptr<Editor> own;
        const Editor* from = readMap(i, own, title);
        int done = 0;
        for (size_t k = 0; from && k < form.to.size(); ++k)
            if (form.to[k]->on() && changeMap(form.maps[k], title, [&](Editor& ed, std::string& err) { return stardraft::copyCampaignParts(ed, *from, parts, err); })) ++done;
        clearResults(), refresh();
        if (done) setMessage(done == 1 ? tr(L"Copied the settings to 1 map") : campaignText(tr(L"Copied the settings to {1} maps"), std::to_wstring(done)));
    }

    // --- The commands ----------------------------------------------------------------------------------------------------
    // Every map of the campaign that is open has no unsaved changes (a command that reads or writes the map files); else
    // a message that names one.
    bool mapsSaved(const std::wstring& title) {
        for (int i = 0; i < int(gDocs.size()); ++i) {
            const Editor* ed = gDocs[size_t(i)].page ? nullptr : docEditor(i);
            if (!ed || !docHasWork(i) || ed->path().empty() || gCampaign.mapIndex(ed->path()) < 0) continue;
            shellErrorBox(campaignText(tr(L"{1} has unsaved changes. Save the map, then try again."), ed->path().filename().wstring()), title);
            return false;
        }
        return true;
    }
    void clearResults() {
        results_.clear(), resultsOf_ = gCampaign.folder;
        checks_.setEmptyHint(L"Not checked yet");
        checks_.setCount(0);
        showBelow();
    }
    // The checks' results in the list: the problems that stop the build first, then the warnings. `failed`: the cause
    // when the checks could not run (a map that does not open, too many copies).
    void showResults(const stardraft::CampaignBuildReport& report, const std::string& failed) {
        results_.clear(), resultsOf_ = gCampaign.folder;
        if (!failed.empty()) results_.push_back({true, widen(failed)});
        for (const std::string& e : report.errors) results_.push_back({true, widen(e)});
        for (const std::string& w : report.warnings) results_.push_back({false, widen(w)});
        checks_.setEmptyHint(L"Found no problems");
        checks_.setCount(int(results_.size()));
        below_.select(1), showBelow();
    }
    void setTarget(stardraft::CampaignTarget t) {
        if (gCampaign.target == t) return;
        gCampaign.target = t;
        clearResults();  // (the checks of the other target)
        saved();
    }
    int selectedDecision() const { return table_.row() >= 0 && table_.row() < int(gCampaign.decisions.size()) ? table_.row() : -1; }
    void selectDecision(int i) {
        below_.select(0), table_.select(i), showBelow(), enable();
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
        if (!trial.addDecision("?", map, {"A", "B"}, err, stardraft::campaignUsedUnits(gCampaign))) return shellErrorBox(trMessage(err), tr(L"Add scenario outcome"));
        d = trial.decisions.back(), d.name.clear(), d.outcomes.clear();
        CampaignDecisionForm form(d, map.stem().wstring());
        while (shellRunCampaignForm(form.view, tr(L"Add scenario outcome"), tr(L"Add"), this)) {
            if (!form.read(d)) err = narrow(tr(L"Give each value a name. Only the last rows can be empty."));
            else if (trial = gCampaign; trial.addDecision(d.name, map, d.outcomes, err) && trial.editDecision(trial.decisions.size() - 1, d, err)) {
                gCampaign = trial;
                saved();
                selectDecision(int(gCampaign.decisions.size()) - 1);
                return;
            }
            shellErrorBox(trMessage(err), tr(L"Add scenario outcome"));
        }
    }
    void editDecision() {
        const int i = selectedDecision();
        if (i < 0) return;
        stardraft::CampaignDecision d = gCampaign.decisions[size_t(i)];
        CampaignDecisionForm form(d, d.map.stem().wstring());
        while (shellRunCampaignForm(form.view, tr(L"Edit scenario outcome"), tr(L"OK"), this)) {
            std::string err;
            if (!form.read(d)) err = narrow(tr(L"Give each value a name. Only the last rows can be empty."));
            else if ((d.unit != gCampaign.decisions[size_t(i)].unit || d.player != gCampaign.decisions[size_t(i)].player) && counterUsed(i))
                err = narrow(tr(L"Could not change the counter. Triggers in the maps use it. Remove those conditions and actions first."));
            else if (gCampaign.editDecision(size_t(i), d, err)) return saved(), selectDecision(i);
            shellErrorBox(trMessage(err), tr(L"Edit scenario outcome"));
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
        if (!stardraft::removeCampaignDecision(gCampaign, size_t(i), changed, err)) shellErrorBox(trMessage(err), tr(L"Remove scenario outcome"));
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
            shellErrorBox(trMessage(err), tr(L"Rename map"));
        } else if (!changed.empty()) {
            setMessage(campaignText(tr(L"Renamed the map to {1}"), name));
            for (int k = 0; k < int(gDocs.size()); ++k) {  // (its tab: the file has another name now)
                const Editor* ed = gDocs[size_t(k)].page ? nullptr : docEditor(k);
                if (!ed || ed->path() != was) continue;
                closeDocAsked(k);
                openAny(gCampaign.mapFile(size_t(i)));
                break;
            }
        }
        clearResults(), refresh();
        selectMap(i);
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
        if (!stardraft::campaignCarried(shellState().data, gCampaign, carried, err)) return shellErrorBox(trMessage(err), tr(L"Build one copy"));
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
            setMessage(tr(L"Could not build the campaign. ") + trMessage(err));
            if (report.errors.empty()) shellErrorBox(tr(L"Could not build the campaign. ") + trMessage(err) + L".", tr(L"Build campaign"));
            return;
        }
        if (only) return setMessage(campaignText(tr(L"Built {1}"), report.written[0].filename().wstring()));
        setMessage(report.written.size() == 1 ? tr(L"Built 1 map") : campaignText(tr(L"Built {1} maps"), std::to_wstring(report.written.size())));
    }
    int selected() const {
        const int i = mapOfCard(chart_.card());
        return i >= 0 && i < int(gCampaign.maps.size()) ? i : -1;
    }
    void saved() {
        clearResults();  // (a changed campaign: the checks are not run for it)
        std::string err;
        if (!gCampaign.save(err)) shellErrorBox(trMessage(err), L"Campaign");
        refresh();
    }
    void addOpenMap() {
        const AppState& app = shellState();
        if (!app.ed || app.ed->path().empty()) return;
        if (!gCampaign.add(app.ed->path())) return setMessage(L"The map is already in the campaign");
        saved();
        selectMap(int(gCampaign.maps.size()) - 1);
    }
    static std::filesystem::path pickMapFile() {
        ShellFilePick p;
        p.title = L"Add map file";
        p.filters = {{L"StarCraft maps (*.scx, *.scm)", L"*.scx;*.scm"}};
        p.initialDir = gCampaign.folder;
        return shellPickFile(p);
    }
    void addMapFile() {
        if (const std::filesystem::path f = pickMapFile(); !f.empty()) addFile(f);
    }
    void addFile(const std::filesystem::path& f) {
        if (!gCampaign.add(f)) return setMessage(L"The map is already in the campaign");
        saved();
        selectMap(int(gCampaign.maps.size()) - 1);
    }
    void move(int d) {
        const int i = selected();
        if (i < 0 || i + d < 0 || i + d >= int(gCampaign.maps.size())) return;
        std::swap(gCampaign.maps[size_t(i)], gCampaign.maps[size_t(i + d)]);
        saved();
        selectMap(i + d);
    }
    void takeOut() {
        const int i = selected();
        const std::wstring title = tr(L"Remove from campaign");
        if (i < 0 || !mapsSaved(title)) return;
        if (!gCampaign.decisionsSetIn(i).empty()) {  // (a question over this window)
            CampaignFormView form;
            form.note(campaignText(tr(L"Remove {1} from the campaign? This also removes its scenario outcomes."), campaignMapName(size_t(i))), 2);
            if (!shellRunCampaignForm(form, title, tr(L"Remove"), this)) return;
        }
        // (what led to the map leads to its next map; a map with branches leaves its links as they are)
        stardraft::CampaignMove plan;
        std::string err;
        if (stardraft::planCampaignMove(gCampaign, flow_, i, -1, -1, plan, err) && !changeWays(plan, title)) return refresh();
        // (the decisions that the map sets go with it: no other map sets them)
        std::erase_if(gCampaign.decisions, [i](const stardraft::CampaignDecision& d) { return gCampaign.mapIndex(d.map) == i; });
        gCampaign.maps.erase(gCampaign.maps.begin() + i);
        saved();
        if (!gCampaign.maps.empty()) selectMap(std::min(i, int(gCampaign.maps.size()) - 1));
    }
    void openSelected() {
        const int i = selected();
        if (i >= 0) openAny(gCampaign.mapFile(size_t(i)));
    }

    stardraft::kit::Label title_, note_;
    stardraft::kit::Dropdown target_;
    stardraft::kit::TabStrip mode_{stardraft::kit::TabLook::Segmented}, below_{stardraft::kit::TabLook::Tabs};
    CampaignChart chart_;
    CampaignTable table_;
    stardraft::kit::ScrollView scroll_, tableScroll_;
    stardraft::kit::ListView checks_;
    stardraft::kit::IconButton add_, output_, openOutput_, check_;
    stardraft::kit::Button build_;
    stardraft::kit::IconButton open_, next_, copy_, rename_, one_, remove_, removeLink_, addDecision_, editDecision_, removeDecision_;
    draw::Rect panel_;      // the panel at the right
    int toolsTop_ = 0;      // its tool bar
    bool openMap_ = false;  // the open map can go into the campaign
    int panelMap_ = -1;     // the map that it shows
    stardraft::CampaignFlow flow_;
    std::wstring stamp_;    // the map files that flow_ is of
    std::chrono::steady_clock::time_point looked_{};
    std::vector<std::pair<bool, std::wstring>> results_;  // (stops the build, text)
    std::filesystem::path resultsOf_;                     // the campaign of results_
};
CampaignView gCampaignView;

// The campaign that opened: its window shows, and File > Campaign > Show campaign opens it again in the next run.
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
            err = narrow(tr(L"The campaign needs a location and a name without \\ / : * ? \" < > |"));
        else if (c.create(std::filesystem::path(location) / name, narrow(name), err, "source", std::filesystem::path(form.output->text()))) {
            c.target = form.target->value() == 1 ? stardraft::CampaignTarget::Classic : stardraft::CampaignTarget::Remastered;
            if (c.save(err)) return campaignOpened(c);
        }
        shellErrorBox(trMessage(err), L"New campaign");
    }
}
// File > Campaign > Open campaign: a folder with campaign.json.
void campaignOpenAt(const std::filesystem::path& path) {
    stardraft::Campaign c;
    std::string err;
    if (!c.load(path, err)) return shellErrorBox(trMessage(err), L"Open campaign");
    campaignOpened(c);
}
void campaignOpen() {
    const std::wstring dir = shellPickFolder(L"Select campaign folder");
    if (!dir.empty()) campaignOpenAt(std::filesystem::path(dir));
}
// File > Campaign > Show campaign: the open one, else the open map's, else the last one.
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
    return campaignSentence(tr(L"Go to {1} with {2} after this map."), map, names.empty() ? std::wstring(tr(L"the values set by triggers")) : names);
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
        item(tr(L"Values set by triggers"), 0);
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
