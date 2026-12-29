// The map pages on this system (research/ports/MAC-BUILD-PLAN.md step 6): Map properties (with Players and forces under
// it), Players and forces, and Map data. The page frame, the scroll view and each page's view are the core's
// (core/views_map_pages.inc, views_map_props.inc, views_players.inc, views_classic_settings.inc). This file is the SDL
// program's part, the same rules as map_pages.inc, map_properties.inc, classic_settings.inc and main.cpp's players:
// the working copies (kept with the tab, Doc::mapPages), the copy from the map and the change into it, the page's timers,
// the title and description fields, and the modal pickers (the list and the color chooser, kit dialogs).
// Included by main_sdl.cpp after sdl_start.inc, before shell_sdl.inc. registerMapPages() puts the views in the window.

// --- The working copies ----------------------------------------------------------------------------------------------

// The program's copy of one page: its values (the core's view holds them while the page shows), the map's revision when
// the copy read it, and whether it has changes that are not applied (the rail's dot).
struct SdlCopy {
    uint64_t revision = 0;
    bool changed = false;
    virtual ~SdlCopy() = default;
    virtual bool has() const = 0;
    virtual bool differs() const = 0;  // the values differ from the map's (as the page first showed them)
    virtual bool applyToMap() = 0;     // the values into the map (one undo step); false: the map did not take them
    virtual void rebase() = 0;         // the values are the map's now
};
enum SdlPageKind { kSdlProps, kSdlPlayers, kSdlClassic, kSdlClassicTrig, kSdlPageCount };

struct SdlPropsCopy final : SdlCopy {
    std::shared_ptr<MapPropsValues> d;
    bool has() const override { return d != nullptr; }
    bool differs() const override { return d && d->baseSet && (d->era != d->eraBase || d->w != d->wBase || d->h != d->hBase); }
    bool applyToMap() override;
    void rebase() override {}
};
struct SdlPlayersCopy final : SdlCopy {
    std::shared_ptr<PlayersValues> d;
    bool has() const override { return d != nullptr; }
    bool differs() const override;
    bool applyToMap() override;
    void rebase() override;
};
struct SdlClassicCopy final : SdlCopy {
    std::shared_ptr<ClassicDialog> d;
    bool has() const override { return d != nullptr; }
    bool differs() const override;
    bool applyToMap() override;
    void rebase() override;
};
// Classic triggers: the page's model (the core's CtModel) and its copy (the triggers as the page edits them, against the
// map's as the page read them; the map takes them with one undo step, as classic_triggers.inc does).
struct SdlClassicTrigModel : CtModel {};
struct SdlClassicTrigCopy final : SdlCopy {
    std::shared_ptr<SdlClassicTrigModel> d;
    // The selected trigger of a copy that went (the map changed): the page read again selects the same trigger
    // (sdlLoadKind).
    int keepSel = -1, keepCount = 0;
    std::optional<ClassicTrigger> keepTrig;
    bool has() const override { return d != nullptr; }
    bool differs() const override { return d && ctModelChanged(*d); }
    bool applyToMap() override {
        if (!d || !gState.ed) return false;
        bool collabTriggersLocked();  // (sdl_collab.inc: a shared map's triggers are read-only; sdlMapPageCommit says so)
        if (collabTriggersLocked()) return false;
        std::wstring message;
        const int r = ctModelApply(*d, *gState.ed, message);
        if (r == kCtApplySet) updateTitle();
        setMessage(message);
        return r != kCtApplyRefused;
    }
    void rebase() override {
        if (d) ctKeepTriggers(d->before, d->trig.triggers), d->propsBefore = d->props, d->textsChanged = false;
    }
};

// The copies of the map open in a tab (Doc::mapPages): one per page.
struct MapPageCopies {
    const Editor* owner = nullptr;  // the map the copies are of
    std::unique_ptr<SdlCopy> kinds[kSdlPageCount];
    bool dataStale = false;  // the map's mod has other values than the Data page read
    MapPageCopies() {
        kinds[kSdlProps] = std::make_unique<SdlPropsCopy>();
        kinds[kSdlPlayers] = std::make_unique<SdlPlayersCopy>();
        kinds[kSdlClassic] = std::make_unique<SdlClassicCopy>();
        kinds[kSdlClassicTrig] = std::make_unique<SdlClassicTrigCopy>();
    }
};

// The active tab's copies (`make`: made when there are none). A tab that has another map now has none.
MapPageCopies* sdlCopies(bool make) {
    if (gActive < 0 || gActive >= int(gDocs.size()) || !gState.ed) return nullptr;
    auto& sp = gDocs[size_t(gActive)].mapPages;
    if (sp && sp->owner != gState.ed.get()) sp.reset();
    if (!sp && make) sp = std::make_shared<MapPageCopies>(), sp->owner = gState.ed.get();
    return sp.get();
}

// --- The map's values (the copies' loads, changes and applies) -------------------------------------------------------

// A text as StarCraft has its line ends: \r\n (a \n alone gets its \r, as map_properties.inc does).
std::string sdlTextLineEnds(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (ch == '\r') continue;
        if (ch == '\n') out += '\r';
        out += ch;
    }
    return out;
}

// What the size and tileset button will do, under the fields ("" when they are the map's).
void sdlPropsInfo(MapPropsValues& d);
void sdlPropsInvalidate();  // (the Map properties view is painted again: below, with the page's state)
// (the page's own flow, below: the hosts and the frame call them)
void sdlPageRelayoutParts();
void sdlMapPageChanged();
bool collabTriggersLocked();          // (sdl_collab.inc: the open map is shared: its triggers are read-only)
std::wstring collabTriggersNotice();  // (the reason, in one line; "" when they are not)
void sdlMapPageTyped();
void sdlMapPageApply();
void sdlMapPageApplyTerrain();
void sdlMapPageReload();
void sdlShowTab(int k);
void sdlMakeContent();
void sdlDropKind(MapPageCopies& all, int kind);
void sdlDynamicTabSync();  // (Classic triggers | Dynamic triggers: below)

// The Map properties copy from the map (the fields show it when the page is made).
void sdlPropsLoad(MapPropsValues& d) {
    d = MapPropsValues{};
    const Editor& ed = *gState.ed;
    d.nameText = ed.scenarioName(), d.descText = ed.scenarioDescription();
    if (ed.filesRead()) d.notesText = ed.notes();  // (else the page's timer brings them, without a wait here)
    d.era = ed.era() & 7, d.w = ed.width(), d.h = ed.height();
    d.fillTerrain = mapPropsFirstTerrain(d.era);
    d.baseSet = true;  // (the values the page first shows are the map's: a change is a difference from them)
    d.nameBase = d.nameText, d.descBase = d.descText, d.notesBase = d.notesText;
    d.eraBase = d.era, d.wBase = d.w, d.hBase = d.h;
    sdlPropsInfo(d);
}

void sdlPropsInfo(MapPropsValues& d) {
    std::wstring t;
    const Editor& ed = *gState.ed;
    if (d.w != ed.width() || d.h != ed.height())
        t += tr(L"The map becomes ") + std::to_wstring(d.w) + L" x " + std::to_wstring(d.h) + tr(L" tiles. The parts of the map outside the new size are deleted.\r\n");
    if (d.era != int(ed.era()))
        t += tr(L"Each terrain becomes the ") + std::wstring(tr(kTilesetNames[d.era & 7])) +
             L" terrain of the same name or of the same kind (for example water or high ground). If there is none, it becomes the new ground's terrain. The doodads are deleted, because each tileset has its own doodads.\r\n";
    d.infoText = t;
    sdlPropsInvalidate();
}

// The title and the description into the map (one undo step); then they are the map's values.
// A text the page did not change keeps the map's bytes (the box can write a code in another, equal way).
bool sdlPropsTextChanged(const MapPropsValues& d) { return d.baseSet && (d.nameText != d.nameBase || d.descText != d.descBase || d.notesText != d.notesBase); }
void sdlPropsApplyNotes(MapPropsValues& d) {  // (a file of the map: an undo step of its own)
    if (d.notesText != d.notesBase) gState.ed->setNotes(d.notesText);
    d.notesBase = d.notesText;
}
void sdlPropsApplyText(MapPropsValues& d) {
    Editor& ed = *gState.ed;
    if (d.nameText != d.nameBase || d.descText != d.descBase) {
        const std::string name = d.nameText != d.nameBase ? sdlTextLineEnds(d.nameText) : ed.scenarioName();
        const std::string desc = d.descText != d.descBase ? sdlTextLineEnds(d.descText) : ed.scenarioDescription();
        ed.setScenarioText(name, desc);
    }
    d.nameBase = d.nameText, d.descBase = d.descText;
    sdlPropsApplyNotes(d);
    updateTitle();
}

void mapLayersBeforeResize(Editor& ed, int w, int h, int era, int shiftX, int shiftY, uint16_t fill);  // (core/map_layers.inc)
void mapLayersResizeFailed();
// Apply: the text with \r\n (the game's line ends), and the size and tileset, as one undo step. False: the map stays as it was.
bool sdlPropsApplyAll(MapPropsValues& d) {
    Editor& ed = *gState.ed;
    const bool text = sdlPropsTextChanged(d);
    const bool resize = d.w != ed.width() || d.h != ed.height() || d.era != int(ed.era());
    if (!text && !resize) return true;
    std::string err;
    if (resize && d.era == int(ed.era())) {
        const int ax = d.anchorIndex % 3, ay = d.anchorIndex / 3;
        mapLayersBeforeResize(ed, d.w, d.h, d.era, (d.w - ed.width()) * ax / 2, (d.h - ed.height()) * ay / 2, d.fillTerrain);
    }
    ed.beginStroke();
    if (text && (d.nameText != d.nameBase || d.descText != d.descBase)) {
        const std::string name = d.nameText != d.nameBase ? sdlTextLineEnds(d.nameText) : ed.scenarioName();
        const std::string desc = d.descText != d.descBase ? sdlTextLineEnds(d.descText) : ed.scenarioDescription();
        ed.setScenarioText(name, desc);
    }
    bool ok = true;
    if (resize) {
        // Where the old map goes in the new one: the anchor's share of the size difference.
        const int ax = d.anchorIndex % 3, ay = d.anchorIndex / 3;
        const int shiftX = (d.w - ed.width()) * ax / 2, shiftY = (d.h - ed.height()) * ay / 2;
        ok = ed.resizeMap(uint16_t(d.w), uint16_t(d.h), uint16_t(d.era), shiftX, shiftY, d.fillTerrain, err);
    }
    ed.endStroke();
    if (!ok) {
        mapLayersResizeFailed();
        // The title and description of the same step stay set; the size and tileset do not.
        shellWarningBox(tr(L"The map keeps its size and tileset: ") + trMessage(err), tr(L"Map properties"));  // (the warning icon, as on Windows)
        return false;
    }
    if (text) d.nameBase = d.nameText, d.descBase = d.descText;
    sdlPropsApplyNotes(d);
    if (resize) {
        shellRelayout();  // the minimap takes the new shape
        fitMap();
    }
    updateTitle();
    setMessage(resize ? tr(L"Set the map properties: ") + std::to_wstring(d.w) + L" x " + std::to_wstring(d.h) + L" " + kTilesetNames[d.era & 7]
                      : std::wstring(L"Set map properties"));
    return true;
}

bool SdlPropsCopy::applyToMap() { return d && sdlPropsApplyAll(*d); }

// Players and forces: the problems (the rules of Editor::playabilityProblems, on the values in the copy: players 1 to
// 8).
std::vector<std::wstring> sdlPlayersProblems(const PlayersValues& d) {
    std::vector<std::wstring> out;
    const int count = std::min<int>(int(d.players.size()), 8);
    int units[8] = {}, starts[8] = {};
    for (const Unit& u : gState.ed->units())
        if (u.owner < count) ++(u.type == 214 ? starts : units)[u.owner];
    int playing = 0, humans = 0;
    for (int p = 0; p < count; ++p) {
        const auto c = d.players[size_t(p)].controller;
        playing += c == Editor::Controller::Human || (c == Editor::Controller::Computer && (units[p] || starts[p]));  // (a Computer with neither: Inactive for the game)
        humans += c == Editor::Controller::Human;
        if (units[p] && !starts[p])
            out.push_back(tr(L"Player ") + std::to_wstring(p + 1) + tr(L" owns units but has no start location"));
    }
    if (playing < 2) out.push_back(tr(L"Set at least two players to Human or Computer (") + std::to_wstring(playing) + tr(L" now)"));
    if (!humans) out.push_back(L"Set at least one player to Human");
    return out;
}
// A Cosmonarchy map's human players with a race that the mod's custom game menu does not know (Askosi, Bloodsummon, or 71 typed: Kogri): OK
// does nothing there with the game type Scenario, which takes the races of the map (MOD-70).
std::vector<std::wstring> sdlPlayersRaceNotes(const PlayersValues& d) {
    std::vector<std::wstring> out;
    if (!modTab()) return out;
    for (int p = 0; p < std::min<int>(int(d.players.size()), 8); ++p) {
        const Editor::Player& pl = d.players[size_t(p)];
        if (pl.controller != Editor::Controller::Human || int(pl.race) < 69 || int(pl.race) > 71) continue;
        out.push_back(tr(L"Player ") + std::to_wstring(p + 1) + tr(L": a Scenario game cannot start with this race. Use Set race in a trigger."));
    }
    return out;
}
void sdlPlayersRefresh(PlayersValues& d) {
    auto problems = sdlPlayersProblems(d);
    for (auto& note : sdlPlayersRaceNotes(d)) problems.push_back(std::move(note));
    d.problemsText.clear();
    if (problems.empty()) d.problemsText = std::wstring(L"\x2713  ") + tr(L"StarCraft can start this map");
    else
        for (const auto& pr : problems) d.problemsText += L"\x2717  " + pr + L"\r\n";
}
void sdlPlayersLoad(PlayersValues& d) {
    d = PlayersValues{};
    // (9-12: the type and the race)
    for (int p = 0; p < 12; ++p) d.players.push_back(gState.ed->player(p));
    for (int f = 0; f < 4; ++f) d.forces.push_back(gState.ed->force(f));
    sdlPlayersRefresh(d);
    d.baseSet = true, d.basePlayers = d.players, d.baseForces = d.forces;  // (the values the page first shows are the map's)
}
bool sdlPlayersSame(const std::vector<Editor::Player>& a, const std::vector<Editor::Force>& af, const std::vector<Editor::Player>& b,
                    const std::vector<Editor::Force>& bf) {
    if (a.size() != b.size() || af.size() != bf.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].controller != b[i].controller || a[i].race != b[i].race || a[i].force != b[i].force || !(a[i].color == b[i].color)) return false;
    for (size_t i = 0; i < af.size(); ++i)
        if (af[i].name != bf[i].name || af[i].flags != bf[i].flags) return false;
    return true;
}
bool SdlPlayersCopy::differs() const {
    return d && d->baseSet && !sdlPlayersSame(d->players, d->forces, d->basePlayers, d->baseForces);
}
bool SdlPlayersCopy::applyToMap() {
    if (!d) return false;
    gState.ed->setPlayersAndForces(d->players, d->forces);
    updateTitle();
    setMessage(L"Set players and forces");
    return true;
}
void SdlPlayersCopy::rebase() {
    if (!d) return;
    d->basePlayers = d->players, d->baseForces = d->forces;
}

// Map data: the copy from the map, and its changes (as classic_settings.inc).
bool sdlClassicLoad(ClassicDialog& d) {
    const SettingDefaults* def = gState.ed->settingDefaults();
    if (!def) return false;
    d.def = def;
    d.bw = settingsBroodWar(gState.ed->chk());
    d.units = gState.ed->unitSettings(), d.upgrades = gState.ed->upgradeSettings(), d.techs = gState.ed->techSettings();
    for (int u = 0; u < kSettingUnits; ++u) d.names[size_t(u)] = gState.ed->unitSettingName(u);
    d.namesBefore = d.names, d.unitsBefore = d.units, d.upgradesBefore = d.upgrades, d.techsBefore = d.techs;
    return true;
}
bool SdlClassicCopy::differs() const {
    return d && d->def && (d->names != d->namesBefore || d->units != d->unitsBefore || d->upgrades != d->upgradesBefore || d->techs != d->techsBefore);
}
bool SdlClassicCopy::applyToMap() {
    if (!d) return false;
    Editor& ed = *gState.ed;
    std::vector<std::pair<int, std::string>> names;
    for (int u = 0; u < kSettingUnits; ++u)
        if (d->names[size_t(u)] != d->namesBefore[size_t(u)]) names.emplace_back(u, d->names[size_t(u)]);
    const bool units = d->units != ed.unitSettings() || !names.empty(), upgrades = d->upgrades != ed.upgradeSettings(),
               techs = d->techs != ed.techSettings();
    const int kinds = int(units) + int(upgrades) + int(techs);
    if (!kinds) {
        setMessage(L"Map data: no change");
        return true;
    }
    const bool tables = units && dataMapHasChanges(ed);  // (a Cosmonarchy map: its data changes start from these values)
    if (kinds > 1 || tables) ed.beginStroke();
    if (units) ed.setUnitSettings(d->units, names);
    if (tables) dataMapSync(ed);
    if (upgrades) ed.setUpgradeSettings(d->upgrades);
    if (techs) ed.setTechSettings(d->techs);
    if (kinds > 1 || tables) ed.endStroke();
    updateTitle();
    if (units) shellPaletteRebuilt();  // the custom names in the palette
    setMessage(L"Set map data");
    return true;
}
void SdlClassicCopy::rebase() {
    if (!d) return;
    d->namesBefore = d->names, d->unitsBefore = d->units, d->upgradesBefore = d->upgrades, d->techsBefore = d->techs;
}

// The unit's entry in the list and the title: the game name and its custom name (Program options > Unit names).
std::wstring sdlClassicEntryName(int tab, int e) {
    if (tab == kClassicUnits && gState.ed && gClassic && e >= 0 && e < int(gState.ed->unitTypes().size())) {
        const UnitType& t = gState.ed->unitTypes()[uint16_t(e)];
        const std::wstring game = widen(t.name) + (t.subtitle.empty() ? L"" : L" (" + widen(t.subtitle) + L")");
        const bool own = !gClassic->units.units[size_t(e)].useDefault;
        return formatUnitName(game, own ? gameTextPlain(gClassic->names[size_t(e)]) : L"");  // (its colors: in the name's editor)
    }
    std::wstring n = classicDatName(tab == kClassicUpgrades ? "upgrades" : "techdata", e);
    return n.empty() ? L"(" + std::to_wstring(e) + L")" : n;
}

// --- Measuring and drawing text for the views (the canvas of the frame's paint) --------------------------------------

draw::Canvas* gSdlPageCanvas = nullptr;  // the frame's canvas while it paints (its views measure with it)
int sdlTextWidth(const std::wstring& t) {
    if (gSdlPageCanvas) return gSdlPageCanvas->measure(t);
    return int(t.size()) * scale(7);  // (before the first paint: the views measure again when they paint)
}

// --- The pickers: a modal kit dialog with a list of rows, or a grid of swatches (SDL's, for the seam calls) -----------

// A list to pick one row from: a click picks it and closes the dialog; the rows are the caller's.
class SdlPickList final : public draw::View {
public:
    SdlPickList(kit::Dialog& dlg, std::vector<std::wstring> rows, int checked) : dlg_(dlg), rows_(std::move(rows)), checked_(checked) {}
    int picked = -1;
    static int rowH() { return scale(28); }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        for (size_t i = 0; i < rows_.size(); ++i) {
            const draw::Rect r{0, int(i) * rowH(), width(), int(i + 1) * rowH()};
            const bool hot = int(i) == hot_;
            if (hot) c.fill(r, kRowHot);
            if (int(i) == checked_) c.icon({r.left + scale(6), r.top, r.left + scale(24), r.bottom}, int(UiIcon::Check), hot ? kText : kDim, scale(16));  // (the check: an icon)
            c.text({r.left + scale(28), r.top, r.right - scale(8), r.bottom}, rows_[i], hot ? kText : kDim, draw::kMiddle | draw::kEllipsis);
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int i = e.pt.y / rowH();
        if (e.kind == draw::MouseKind::Leave || e.kind == draw::MouseKind::Move) {
            const int hot = i >= 0 && i < int(rows_.size()) ? i : -1;
            if (hot != hot_) hot_ = hot, invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && i >= 0 && i < int(rows_.size())) {
            picked = i;
            dlg_.close(0);
            return true;
        }
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override { return pt.y / rowH() < int(rows_.size()) ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    int preferredHeight() const { return int(rows_.size()) * rowH(); }

private:
    kit::Dialog& dlg_;
    std::vector<std::wstring> rows_;
    int checked_ = -1;
    int hot_ = -1;
};

// --- The page's views -----------------------------------------------------------------------------------------------

// The Map properties view with its title and description: kit text fields in the boxes the core's view gives them. The
// title and the description are game text editors (core/views_game_text.inc): the text in its colors, the swatches
// under it (#288: a title's colors stay).
class SdlPropsView final : public MapPropsView {
public:
    // The title or the description has the keyboard (the program's shortcuts wait for it).
    bool typingField() const { return name_.hasFocusInside() || desc_.hasFocusInside() || notes_.hasFocus(); }
    SdlPropsView(MapPropsHost& host, MapPropsValues& v) : MapPropsView(host, v), val_(v), name_(nameSpec()), desc_(descSpec()) {
        for (GameTextView* t : {&name_, &desc_}) t->setColors(draw::rgb(184, 184, 232), draw::rgb(0x11, 0x11, 0x11));  // (the game's colors on its dark ground)
        name_.setBytes(v.nameText);
        name_.onChange = [this] { val_.nameText = name_.bytes(), sdlMapPageTyped(); };
        desc_.setBytes(v.descText);
        desc_.onChange = [this] { val_.descText = desc_.bytes(), sdlMapPageTyped(); };
        notes_.setMultiline(true), notes_.setWrap(true);
        notes_.setText(widen(v.notesText));
        notes_.setReadOnly(!gState.ed || !gState.ed->filesRead());
        notes_.onChange = [this] { val_.notesText = narrow(notes_.text()), sdlMapPageTyped(); };
        add(name_, draw::Rect(0, 0, 0, 0));
        add(desc_, draw::Rect(0, 0, 0, 0));
        add(notes_, draw::Rect(0, 0, 0, 0));
    }
    void showNotes(const std::string& text) { notes_.setText(widen(text)); }
    void notesReady() {  // (they cannot be typed over before the map's own are read)
        if (notes_.readOnly()) notes_.setReadOnly(false);
    }
    void paint(draw::Canvas& c) override {
        MapPropsView::paint(c);
        name_.setFrame(nameBox());
        desc_.setFrame(descBox());
        notes_.setFrame(notesBox());
    }

    // The title's or the description's height for a text box of boxH (the page's layout: the box, its swatches under it).
    int textHeight(bool description, int boxW, int boxH) const { return (description ? desc_ : name_).heightFor(boxW, boxH); }

private:
    static GameTextSpec nameSpec() {
        GameTextSpec s;
        s.multiline = false, s.align = false;
        return s;
    }
    static GameTextSpec descSpec() {
        GameTextSpec s;
        s.crlf = true;  // (map texts: lines end in CR LF)
        return s;
    }
    MapPropsValues& val_;
    GameTextView name_, desc_;
    kit::TextField notes_;
};

// The program's part of the Map properties view (core/views_map_props.inc: MapPropsHost).
class SdlPropsHost final : public MapPropsHost {
public:
    void changed() override;
    void applyTerrain() override;
    void reset() override;
    void cropOrExtend() override;
    void showHistory() override { shellPost([] { command(ID_MAP_HISTORY); }); }
    void showTimeline() override;
    void historyChanged() override { updateTitle(), shellMenusChanged(); }
    void resizeOnMap() override;
    int textHeight(bool description, int boxW, int boxH) override;
    void fitHeight(int w, int h) override;
    int availableWidth() override;
};

class SdlPlayersHost final : public PlayersHost {
public:
    void changed() override;
    void typed() override;
    int textWidth(const std::wstring& t) override { return sdlTextWidth(t); }
    void fitSize(int w, int h) override;
    int availableWidth() override;
};

class SdlClassicHost final : public ClassicHost {
public:
    void changed() override;
    void typed() override;
    std::wstring entryName(int tab, int e) override { return sdlClassicEntryName(tab, e); }
    std::wstring unitGameName(int u) override { return widen(gState.ed->unitTypes()[uint16_t(u)].name); }
    bool hasShields(int u) override { return gState.ed->unitTypes()[uint16_t(u)].hasShields; }
    void drawIcon(draw::Canvas& c, int tab, int e, draw::Rect box) override;
    // The unit's name in the game text pop-out (its colors, Preview and Raw) under the Units page's title, with the
    // game's name it has when the text is empty. False: Cancel, or the same name.
    bool editUnitName(int u, std::string& text, draw::Point at) override;
    int textWidth(const std::wstring& t) override { return sdlTextWidth(t); }
    void fitSize(int tab, int w, int h) override;
    void menu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick, const std::wstring& on) override {
        sdlPopupMenu(from, at, sdlModelItems(items, std::move(pick)), on);
    }
};

SdlPropsHost gSdlPropsHost;
SdlPlayersHost gSdlPlayersHost;
SdlClassicHost gSdlClassicHost;

// Classic triggers: the page's view and its commands (sdl_classic_triggers.inc; the model is the core's).
#include "sdl_classic_triggers.inc"
// Dynamic triggers: the Classic triggers page's second page (classic maps only).
#include "sdl_dynamic_triggers.inc"

// The page's views of the open page (the copy's values are held by the copy; the views are made when the page opens).
struct SdlPageState {
    int kind = -1;               // the open page (SdlPageKind), -1: none
    const Editor* ed = nullptr;  // the map the page shows
    bool ready = false;          // the views are made
    bool typing = false;         // a text is being typed (it goes into the map when the typing stops)
    int reloadTimer = 0, typingTimer = 0;
    std::unique_ptr<SdlPropsView> props;
    std::unique_ptr<PlayersView> players;
    std::unique_ptr<EstShotView> est;  // a Cosmonarchy map's establishing shot (Map properties' last part)
    std::unique_ptr<ClassicPageView> classic[kClassicTabCount];
    DataTableView* classicTable = nullptr;  // Map data's Table view (sdl_classic_table.inc: one view, kept with its selection and scroll when the page is made again)
    std::unique_ptr<SdlClassicTrigPage> classicTrig;
    std::unique_ptr<sdldyn::DynamicView> dynamic;  // the Dynamic triggers page (Classic triggers | Dynamic triggers)
    std::unique_ptr<MapStringsView> strings;  // Map data's Strings tab (sdl_map_strings.inc)
};
SdlPageState gSdlPage;
#include "sdl_map_strings.inc"
bool sdlStringsShown() { return gSdlPage.kind == kSdlClassic && gSdlStringsTab && gSdlPage.strings; }
DataTableView& sdlClassicTableView();  // (sdl_classic_table.inc)
bool gSdlClassicTableFocus = false;  // the table had the keyboard when the page's views went (an undo: they are made again)
bool sdlClassicTableShown() { return gSdlPage.kind == kSdlClassic && gClassicTableOn && gSdlPage.classicTable; }

bool SdlClassicHost::editUnitName(int u, std::string& text, draw::Point at) {
    draw::View* page = gSdlPage.classic[kClassicUnits].get();
    if (!page) return false;
    const int y = at.y - scale(2);  // (the pop-out's top at `at`, as on Windows)
    return shellEditGameText(*page, {at.x, y, at.x, y},::tr(L"Unit name   (empty: ") + unitGameName(u) + L")", text);
}

void sdlPropsInvalidate() {
    if (gSdlPage.props) gSdlPage.props->invalidate();
}

MapPageCopies* sdlOpenCopies() { return gSdlPage.ready ? sdlCopies(false) : nullptr; }
// A text field of the open page has the keyboard: the title or description, a force name, a Map data search box or
// number field. The program's one-letter shortcuts wait for it, as they wait for the other search boxes.
bool sdlMapPageTyping() {
    if (gSdlPage.props && gSdlPage.props->typingField()) return true;
    if (gSdlPage.players && gSdlPage.players->typingName()) return true;
    for (auto& v : gSdlPage.classic)
        if (v && v->typingField()) return true;
    return false;
}
SdlCopy* sdlOpenCopy() {
    MapPageCopies* c = sdlOpenCopies();
    return c && gSdlPage.kind >= 0 ? c->kinds[gSdlPage.kind].get() : nullptr;
}
SdlPropsCopy& sdlPropsCopy(MapPageCopies& c) { return static_cast<SdlPropsCopy&>(*c.kinds[kSdlProps]); }
SdlPlayersCopy& sdlPlayersCopy(MapPageCopies& c) { return static_cast<SdlPlayersCopy&>(*c.kinds[kSdlPlayers]); }
SdlClassicCopy& sdlClassicCopy(MapPageCopies& c) { return static_cast<SdlClassicCopy&>(*c.kinds[kSdlClassic]); }
SdlClassicTrigCopy& sdlClassicTrigCopy(MapPageCopies& c) { return static_cast<SdlClassicTrigCopy&>(*c.kinds[kSdlClassicTrig]); }

// A copy goes: the page reads the map again when it is opened next.
void sdlDropKind(MapPageCopies& all, int kind) {
    switch (kind) {
    case kSdlProps: sdlPropsCopy(all).d.reset(); break;
    case kSdlPlayers: sdlPlayersCopy(all).d.reset(); break;
    case kSdlClassic: sdlClassicCopy(all).d.reset(); break;
    case kSdlClassicTrig: {
        auto& k = sdlClassicTrigCopy(all);
        if (const ClassicTrigger* t = k.d ? ctModelSelected(*k.d) : nullptr) k.keepSel = k.d->sel, k.keepCount = int(k.d->trig.triggers.size()), k.keepTrig = *t;
        k.d.reset();
        break;
    }
    }
    all.kinds[kind]->revision = 0, all.kinds[kind]->changed = false;
}

// Loads the copy of page `kind` from the map (a Map data copy keeps its tab and entries).
bool sdlLoadKind(int kind, MapPageCopies& c) {
    const uint64_t rev = gState.ed->revision();
    switch (kind) {
    case kSdlProps: {
        auto& k = sdlPropsCopy(c);
        k.d = std::make_shared<MapPropsValues>(), sdlPropsLoad(*k.d);
        k.revision = rev, k.changed = false;
        return true;
    }
    case kSdlPlayers: {
        auto& k = sdlPlayersCopy(c);
        k.d = std::make_shared<PlayersValues>(), sdlPlayersLoad(*k.d);
        k.revision = rev, k.changed = false;
        return true;
    }
    case kSdlClassic: {
        auto& k = sdlClassicCopy(c);
        auto d = std::make_shared<ClassicDialog>();
        if (!sdlClassicLoad(*d)) return false;
        if (k.d) d->tab = k.d->tab, std::copy(std::begin(k.d->entry), std::end(k.d->entry), d->entry);  // the same tab and entries show
        k.d = d, k.revision = rev, k.changed = false;
        return true;
    }
    case kSdlClassicTrig: {
        auto& k = sdlClassicTrigCopy(c);
        auto d = std::make_shared<SdlClassicTrigModel>();
        ctModelLoad(*d, *gState.ed);  // the map's triggers (a batch is its template in the list)
        d->ai = loadClassicAiScripts(gState.data);
        // The same trigger stays selected (also when the page reads the map again while it is open: an undo, Revert).
        // As many triggers as before: the trigger at its old place (an undo may have changed it). Else the triggers
        // before it may have moved: the trigger equal to it nearest its old place; none equal: the one at its old place.
        const ClassicTrigger* was = k.d ? ctModelSelected(*k.d) : k.keepTrig ? &*k.keepTrig : nullptr;
        const int wasAt = k.d ? k.d->sel : k.keepSel;
        const int n = int(d->trig.triggers.size()), wasCount = k.d ? int(k.d->trig.triggers.size()) : k.keepCount;
        for (int step = 0; was && n != wasCount && step < n + wasAt + 1 && d->sel < 0; ++step)
            for (const int i : {wasAt - step, wasAt + step})
                if (i >= 0 && i < n && d->trig.triggers[size_t(i)] == *was) {
                    d->sel = i;
                    break;
                }
        if (was && d->sel < 0 && wasAt < n) d->sel = wasAt;
        if (k.d && n == wasCount && d->sel == wasAt) d->kind = k.d->kind, d->entry = k.d->entry;  // (and its row: an undo of a typed text)
        k.keepSel = -1, k.keepCount = 0, k.keepTrig.reset();
        k.d = d, k.revision = rev, k.changed = false;
        return true;
    }
    }
    return false;
}

// The views of the open page, made from its copies (Properties: its players and forces under the fields).
void sdlDropViews() {
    gSdlPage.props.reset();  // (each view takes itself out of the scroll view)
    gSdlPage.players.reset();
    gSdlPage.est.reset();
    for (auto& v : gSdlPage.classic) v.reset();
    if (DataTableView* t = std::exchange(gSdlPage.classicTable, nullptr); t && t->parent()) {
        gSdlClassicTableFocus = t->hasFocus() || t->editing();
        t->cancelEdit();
        t->parent()->remove(*t);
    }
    gSdlPage.classicTrig.reset();
    sdldyn::DynamicView::gView = nullptr;
    gSdlPage.dynamic.reset();
    gSdlPage.strings.reset();
    gClassic = nullptr;
}
void sdlShowTab(int k);
void sdlMakeContent();

// The page frame's scroll view holds the page's parts: the Map properties page has a part for each of its tabs (its
// fields, players and forces, the establishing shot), the others one; Map data has its three tabs (one shows).
int gSdlPropsTab = 0;
void sdlPropsTabSync() {
    if (gSdlPropsTab == 2 && !gSdlPage.est) gSdlPropsTab = 0;
    if (gSdlPage.props) gSdlPage.props->setVisible(gSdlPropsTab == 0);
    if (gSdlPage.players) gSdlPage.players->setVisible(gSdlPropsTab == 1);
    if (gSdlPage.est) gSdlPage.est->setVisible(gSdlPropsTab == 2);
}
// The Dynamic triggers page shows (its title is selected; not an EUD project's map).
bool sdlDynamicShown() { return gSdlPage.kind == kSdlClassicTrig && sdldyn::gTab == 1 && gSdlPage.dynamic && !projectMode(); }
std::vector<draw::View*> sdlParts() {
    std::vector<draw::View*> out;
    if (gSdlPage.kind == kSdlProps) {  // (its tab's part)
        if (gSdlPropsTab == 0 && gSdlPage.props) out.push_back(gSdlPage.props.get());
        if (gSdlPropsTab == 1 && gSdlPage.players) out.push_back(gSdlPage.players.get());
        if (gSdlPropsTab == 2 && gSdlPage.est) out.push_back(gSdlPage.est.get());
    } else if (gSdlPage.kind == kSdlPlayers) {
        if (gSdlPage.players) out.push_back(gSdlPage.players.get());
    } else if (gSdlPage.kind == kSdlClassic) {
        if (sdlStringsShown()) {
            out.push_back(gSdlPage.strings.get());
        } else if (sdlClassicTableShown()) {
            out.push_back(gSdlPage.classicTable);
        } else {
            for (auto& v : gSdlPage.classic)
                if (v) out.push_back(v.get());
        }
    } else if (gSdlPage.kind == kSdlClassicTrig) {
        if (sdlDynamicShown()) out.push_back(gSdlPage.dynamic.get());
        else if (gSdlPage.classicTrig) out.push_back(gSdlPage.classicTrig.get());
    }
    return out;
}
// Where the part k starts (the Map properties page stacks its parts; the others have one).
int sdlPartTop(size_t k) {
    int y = 0;
    const auto parts = sdlParts();
    if (gSdlPage.kind == kSdlProps)
        for (size_t i = 0; i < k && i < parts.size(); ++i) y += parts[i]->height();
    return y;
}

// --- The frame: the page's title and tabs (core/views_map_pages.inc) and the scroll view with the parts ----------------

// Map data's tabs that show: a Cosmonarchy map has no upgrades (core/cmbw.inc: modTab).
std::vector<int> sdlClassicTabsShown() {
    std::vector<int> out;
    for (int k = 0; k < kClassicTabCount; ++k)
        if (!(k == kClassicUpgrades && modTab())) out.push_back(k);
    return out;
}
// The tab bar's Map data tabs: the page's tabs, and in the Table view Weapons after Units (core/classic_table.inc).
std::vector<int> sdlClassicBarTabs() {
    std::vector<int> out = sdlClassicTabsShown();
    if (gClassicTableOn) out.insert(out.begin() + 1, int(kClassicTableWeapons));
    return out;
}

// View > Workspaces > Trigger code pane and </>, on the Classic triggers page (its Dynamic triggers have a pane of their own).
void sdlClassicToggleCode() {
    if (gSdlPage.kind != kSdlClassicTrig) return;
    if (sdlDynamicShown()) return gSdlPage.dynamic->toggleCode();
    gDock.ctCode = !gDock.ctCode;
    saveDock();
    sdlClassicLayoutChanged();
}
// Whether the triggers page that shows has its code pane open (each page keeps its own): the check of View > Workspaces >
// Trigger code pane.
bool trigCodePaneShown() {
    if (gWorkspace == Workspace::Triggers) return gDock.triggerCode;
    return gWorkspace == Workspace::ClassicTriggers && (sdlDynamicShown() ? sdldyn::gShowCode : gDock.ctCode);
}
// --check mapsettings: what Import from map takes (the title, the players' types, races, forces and colors, the forces' names,
// the establishing shot's files), and the undo steps.
void sdlMapSettingsCheck() {
    if (!gState.ed || !gState.ed->isOpen()) return (void)std::printf("settings: no map\n");
    const Editor& ed = *gState.ed;
    std::string players, forces, shot;
    for (int p = 0; p < 8; ++p) {
        const Editor::Player pl = ed.player(p);
        players += " " + std::to_string(int(pl.controller)) + "/" + std::to_string(int(pl.race)) + "/" + std::to_string(pl.force) + "/" + std::to_string(int(pl.color.id));
    }
    for (int f = 0; f < 4; ++f) forces += " \"" + ed.force(f).name + "\"";
    for (const ArchiveFile& f : ed.archiveFiles())
        if (f.name.rfind("est\\", 0) == 0 || f.name == "rez\\est.txt") shot += " " + f.name + ":" + std::to_string(f.data.size());
    std::printf("settings: title \"%s\"; players%s; forces%s; shot%s; %zu undo steps\n", ed.scenarioName().c_str(), players.c_str(), forces.c_str(),
                shot.empty() ? " none" : shot.c_str(), workspaceHistory().done.size());
}

void gSdlMapPages_scrollTop();  // (below: the new tab's part from its top)
// Import from map: what is typed on the page goes in first; then the page shows the map again.
void mapPageFlush();
void sdlImportSettings() {
    if (!gRoot || !docOpen()) return;
    mapPageFlush();
    if (importSettingsRun(*gRoot)) sdlMapPageReload();
}
class SdlPageFrameHost final : public MapPagesHost {
public:
    std::wstring title() override { return gSdlPage.kind < 0 ? L"" : gSdlPage.kind == kSdlClassic && modTab() ? L"Map data" : kSdlTitles[gSdlPage.kind]; }
    // Classic triggers | Dynamic triggers in the title's place (a classic map's; an EUD project's map has the title).
    std::vector<Tab> titleTabs() override {
        if (gSdlPage.kind != kSdlClassicTrig || projectMode() || !gSdlPage.dynamic) return {};
        return {{tr(L"Classic triggers"), UiIcon::Triggers}, {tr(L"Dynamic triggers"), UiIcon::Loop}};
    }
    int titleTab() override { return sdldyn::gTab; }
    int titleCode() override { return gSdlPage.kind == kSdlClassicTrig && gSdlPage.classicTrig && !sdlDynamicShown() ? int(gDock.ctCode) : -1; }
    void toggleTitleCode() override { sdlClassicToggleCode(); }
    void titleCodeMenu(draw::View& from, draw::Point at) override { sdlTrigLayoutMenu(from, at, true); }
    std::wstring titleAction() override { return gSdlPage.kind == kSdlProps && gSdlPage.ready ? std::wstring(tr(L"Import from map\x2026")) : std::wstring(); }
    void runTitleAction() override { shellPost([] { sdlImportSettings(); }); }
    std::wstring notice() override { return gSdlPage.kind == kSdlClassicTrig ? collabTriggersNotice() : std::wstring(); }
    void showTitleTab(int k) override {
        sdldyn::gTab = k == 1 ? 1 : 0;
        sdlDynamicTabSync();
        gSdlMapPages_scrollTop();
    }
    std::vector<Tab> tabs() override {
        std::vector<Tab> out;
        if (gSdlPage.kind == kSdlProps) {
            out.push_back({L"General", UiIcon::Tag});
            out.push_back({L"Players and forces", UiIcon::Units});
            if (gSdlPage.est) out.push_back({L"Establishing shot", UiIcon::DatImages});
        }
        if (gSdlPage.kind == kSdlClassic)
            for (int k : sdlClassicBarTabs())
                out.push_back(k == kClassicTableWeapons ? Tab{L"Weapons", UiIcon::DatWeapons} : Tab{kClassicTabNames[k], kClassicTabIcons[k]});
        if (gSdlPage.kind == kSdlClassic) out.push_back({L"Strings", UiIcon::DatStrings});  // (the last: the map's string table)
        return out;
    }
    int tab() override {  // (the tab's place in the ones that show)
        if (gSdlPage.kind == kSdlProps) return gSdlPropsTab;
        const std::vector<int> shown = sdlClassicBarTabs();
        if (gSdlStringsTab) return int(shown.size());
        const auto it = std::find(shown.begin(), shown.end(), gClassic ? classicTableTab() : 0);
        return it == shown.end() ? 0 : int(it - shown.begin());
    }
    void showTab(int k) override {
        if (gSdlPage.kind == kSdlProps) {
            gSdlPropsTab = k;
            sdlPropsTabSync();
            gSdlMapPages_scrollTop();
            return;
        }
        const std::vector<int> shown = sdlClassicBarTabs();
        if (k == int(shown.size())) return sdlShowStringsTab();
        if (k >= 0 && k < int(shown.size())) sdlShowTab(shown[size_t(k)]);
    }
    bool changed() override {
        const SdlCopy* c = sdlOpenCopy();
        return c && c->changed;
    }
    int footerH() override { return 0; }  // (no bar: every change goes into the map at once, GitHub feedback #102)
    void apply() override { sdlMapPageApply(); }
    void revert() override { sdlMapPageReload(); }
    draw::Point contentSize() override {
        int w = 0, h = 0;
        const auto parts = sdlParts();
        for (size_t k = 0; k < parts.size(); ++k) {
            w = std::max(w, parts[k]->width());
            h = std::max(h, sdlPartTop(k) + parts[k]->height());
        }
        return {w, h};
    }
    void fitContent(int w, int h) override {  // (Classic triggers fill the view, and are as tall as they need; Map data's table fills it)
        // (the columns follow the width: a part's paint sizes it)
        static int columnsFor = -1;
        if (w != columnsFor && (gSdlPage.kind == kSdlProps || gSdlPage.kind == kSdlPlayers)) {
            columnsFor = w;
            if (gSdlPage.props) gSdlPage.props->invalidate();
            if (gSdlPage.players) gSdlPage.players->invalidate();
        }
        if (sdlStringsShown()) return gSdlPage.strings->setSize(w, h);
        if (sdlClassicTableShown()) return gSdlPage.classicTable->setSize(w, h);
        if (gSdlPage.kind == kSdlClassic && h != gClassicFitH) {  // Map data: its list goes down to the view's bottom
            gClassicFitH = h;
            for (auto& v : gSdlPage.classic)
                if (v) v->invalidate();
        }
        if (sdlDynamicShown()) return gSdlPage.dynamic->setSize(w, h);  // (it fills the view: its parts scroll)
        if (gSdlPage.kind != kSdlClassicTrig || !gSdlPage.classicTrig) return;
        // (the scroll view places the parts after this: a relayout here would call this again, without end)
        gSdlPage.classicTrig->setSize(std::max(w, gSdlPage.classicTrig->preferredWidth()), std::max(h, gSdlPage.classicTrig->preferredHeight()));
    }
    void placeContent(int x, int y) override {
        const auto parts = sdlParts();
        for (size_t k = 0; k < parts.size(); ++k) {
            const int top = sdlPartTop(k) - y;
            parts[k]->setFrame({-x, top, -x + parts[k]->width(), top + parts[k]->height()});
        }
    }
    int viewKind() override { return gSdlPage.kind == kSdlClassic && !gSdlStringsTab ? (gClassicTableOn ? 1 : 0) : -1; }
    void setViewKind(int k) override;
    static inline const wchar_t* const kSdlTitles[kSdlPageCount] = {L"Map properties", L"Players and forces", L"Data", L"Classic triggers"};
};
SdlPageFrameHost gSdlPageFrameHost;

// The page's frame and its scroll view, as one view in the workspace area (registered for the three page workspaces).
struct SdlMapPagesView final : draw::View {
    MapPagesView frame{gSdlPageFrameHost};
    MapScrollView scroll{gSdlPageFrameHost};
    SdlBarFrame scrollFrame{scroll};  // the scroll view with its scroll bar
    SdlMapPagesView() {
        add(frame, draw::Rect(0, 0, 0, 0));
        add(scrollFrame, draw::Rect(0, 0, 0, 0));
    }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        place();
        gSdlPageCanvas = &c;
    }
    void paintOver(draw::Canvas&) override { gSdlPageCanvas = nullptr; }
    void place() {
        const int top = std::min(height(), frame.headerH());
        frame.setFrame(draw::Rect(0, 0, width(), height()));
        scrollFrame.setFrame(draw::Rect(0, top, width(), height()));
        if (gSdlPage.est) {  // (its preview has the size that the window's width leaves)
            gSdlPage.est->setRoom(width() - scale(stardraft::kit::kScrollBarW));
            const int w = gSdlPage.est->preferredWidth(), h = gSdlPage.est->preferredHeight();
            if (w != gSdlPage.est->width() || h != gSdlPage.est->height()) gSdlPage.est->setSize(w, h), scroll.scrollTo(scroll.scrollX(), scroll.scrollY());
        }
    }
};
SdlMapPagesView gSdlMapPages;

void gSdlMapPages_scrollTop() {
    gSdlMapPages.scroll.scrollTo(0, 0);
    gSdlMapPages.invalidate();
}
int SdlPropsHost::availableWidth() { return gSdlMapPages.scroll.width(); }
int SdlPlayersHost::availableWidth() { return gSdlMapPages.scroll.width(); }
// The scroll view again: the parts are placed where it says (after a part changes its size).
void sdlPageRelayoutParts() {
    gSdlMapPages.scroll.scrollTo(gSdlMapPages.scroll.scrollX(), gSdlMapPages.scroll.scrollY());
}

// --- The program's hosts' methods -----------------------------------------------------------------------------------

void SdlPropsHost::changed() {
    if (MapPageCopies* c = sdlOpenCopies(); c && gSdlPage.props && c->kinds[kSdlProps]) {
        auto& pc = sdlPropsCopy(*c);
        if (pc.d) sdlPropsInfo(*pc.d);
    }
    sdlMapPageChanged();
}
// (after the tileset's pick: the change makes the page's views again, the dropdown's among them)
void SdlPropsHost::applyTerrain() { shellPost([] { sdlMapPageApplyTerrain(); }); }
int SdlPropsHost::textHeight(bool description, int boxW, int boxH) {
    return gSdlPage.props ? gSdlPage.props->textHeight(description, boxW, boxH) : boxH + scale(kGameTextRowH) + scale(4);
}
void SdlPropsHost::reset() { sdlMapPageReload(); }
void sdlMapPageResize();
void SdlPropsHost::cropOrExtend() { shellPost([] { sdlMapPageResize(); }); }  // (after the click: the page's views can go)
void sdlMapPageStopTyping();
void sdlPropsAutoApply();
void SdlPropsHost::showTimeline() {  // (the page's changes go in first, then the map with the strip)
    shellPost([] {
        sdlMapPageStopTyping();
        sdlPropsAutoApply();
        gDock.timelineHidden = false, saveDock();
        if (gWorkspace != Workspace::Map) setWorkspace(Workspace::Map);
        shellRelayout(), shellMenusChanged();
    });
}
void SdlPropsHost::resizeOnMap() {  // (Edit > Resize map: the page's changes go in first, then the map)
    shellPost([] {
        sdlMapPageStopTyping();
        sdlPropsAutoApply();
        if (gWorkspace != Workspace::Map) setWorkspace(Workspace::Map);
        mapResizeStart();
    });
}
void SdlPropsHost::fitHeight(int w, int h) {
    if (!gSdlPage.props) return;
    gSdlPage.props->setSize(w, h);
    sdlPageRelayoutParts();  // the players part under it moves
}

void SdlPlayersHost::changed() {
    if (gSdlPage.players) {
        if (MapPageCopies* c = sdlOpenCopies()) {
            auto& k = sdlPlayersCopy(*c);
            if (k.d) sdlPlayersRefresh(*k.d);
        }
        gSdlPage.players->invalidate();
    }
    sdlMapPageChanged();
}
void SdlPlayersHost::typed() { sdlMapPageTyped(); }
void SdlPlayersHost::fitSize(int w, int h) {
    if (!gSdlPage.players) return;
    gSdlPage.players->setSize(w, h);
    sdlPageRelayoutParts();
}

void SdlClassicHost::changed() { sdlMapPageChanged(); }
void SdlClassicHost::typed() { sdlMapPageTyped(); }
void SdlClassicHost::drawIcon(draw::Canvas& c, int tab, int e, draw::Rect box) {
    if (!gState.ed || !gClassic) return;
    uint16_t value = uint16_t(e);
    if (tab != kClassicUnits) {
        const SettingDefaults& def = *gClassic->def;
        value = tab == kClassicUpgrades ? def.upgradeIcon[size_t(e)] : def.techIcon[size_t(e)];
        if (value >= 0xFFFF) return;
    }
    if (draw::Bitmap* b = paletteBitmap(Mode::Units, int(value), 0)) drawPaletteArt(c, *b, box);
}
void SdlClassicHost::fitSize(int tab, int w, int h) {
    if (!gSdlPage.classic[tab]) return;
    gSdlPage.classic[tab]->setSize(w, h);
    sdlPageRelayoutParts();
}

// --- The page's flow: open, close, changes, the reload -------------------------------------------------------------

// The change of a page's field: the page's copy goes into the map at once (Map properties: its title, description and
// players; the size and tileset wait for their button).
void sdlPropsAutoApply() {
    MapPageCopies* all = sdlOpenCopies();
    if (!all || gSdlPage.kind != kSdlProps) return;
    auto& pc = sdlPropsCopy(*all);
    auto& pl = sdlPlayersCopy(*all);
    if (pc.d && sdlPropsTextChanged(*pc.d)) sdlPropsApplyText(*pc.d);
    if (pl.d && pl.differs()) {
        pl.applyToMap();
        pl.rebase();
    }
    const uint64_t rev = gState.ed->revision();
    pc.revision = pl.revision = rev;  // the copies have the map's values (no reload)
    pl.changed = false;
    const bool terrain = pc.differs();
    if (terrain != pc.changed) pc.changed = terrain;
}

// Any other page: its change goes into the map now (one undo step); a copy that is old reads the map again first.
void sdlMapPageCommit() {
    MapPageCopies* all = sdlOpenCopies();
    if (!all || gSdlPage.kind == kSdlProps || gSdlPage.kind < 0) return;
    SdlCopy& c = *all->kinds[gSdlPage.kind];
    if (!c.differs()) return;
    if (c.revision != gState.ed->revision()) return sdlMapPageReload();  // the map changed (an undo): the page shows it
    if (gSdlPage.kind == kSdlClassicTrig && collabTriggersLocked()) {  // (a shared map's triggers are read-only: the map's again)
        setMessage(collabTriggersNotice());
        return shellPost([] { sdlMapPageReload(); });
    }
    if (c.applyToMap()) {
        c.rebase();
        c.revision = gState.ed->revision();
    }
    const bool now = c.differs();
    if (now != c.changed) c.changed = now;
}

// After an edit on the page: the change goes into the map at once (a typed text when the typing stops).
void sdlMapPageChanged() {
    if (!gSdlPage.ready) return;
    if (gSdlPage.kind == kSdlProps) sdlPropsAutoApply();
    else sdlMapPageCommit();
}

// A text typed on the page: it goes into the map half a second after the last key (each key starts the wait again).
void sdlMapPageStartTyping();
void sdlMapPageTyped() {
    if (!gSdlPage.ready) return;
    gSdlPage.typing = true;
    sdlMapPageStartTyping();
}

stardraft::draw::Host* sdlPageHost() { return gSdlMapPages.host(); }
void sdlMapPageStartTyping() {
    draw::Host* h = sdlPageHost();
    if (!h) return;
    if (gSdlPage.typingTimer) h->cancelTimer(gSdlPage.typingTimer);
    gSdlPage.typingTimer = h->timer(500, [] {
        gSdlPage.typingTimer = 0, gSdlPage.typing = false;
        gSdlPage.kind == kSdlProps ? sdlPropsAutoApply() : sdlMapPageCommit();
    });
}
void sdlMapPageStopTyping() {
    if (draw::Host* h = sdlPageHost(); h && gSdlPage.typingTimer) h->cancelTimer(gSdlPage.typingTimer);
    gSdlPage.typingTimer = 0;
    gSdlPage.typing = false;
}

// A text still being typed goes into the map now (another row is selected: the next text is an undo step of its own).
void sdlMapPageTypingDone() {
    if (!gSdlPage.ready || !gSdlPage.typing) return;
    sdlMapPageStopTyping();
    sdlMapPageCommit();
}

// Apply: the size and tileset (their button), as one undo step; then the page shows the map again.
void sdlMapPageApplyTerrain() {
    if (!gSdlPage.ready || gSdlPage.kind != kSdlProps) return;
    sdlMapPageStopTyping();
    sdlPropsAutoApply();
    MapPageCopies* all = sdlOpenCopies();
    if (!all) return;
    auto& pc = sdlPropsCopy(*all);
    if (!pc.d || !pc.applyToMap()) return;
    sdlMapPageReload();
}

// Crop or extend (core/views_resize.inc): the size and the offset on a picture of the map, from the page's size and
// "Map content at"; OK changes the map's size (one undo step, the map's tileset) and the page shows the map again (a
// tileset that is not applied stays).
bool sdlApplyResize(const ResizeValues& v, bool fromDialog);
void sdlMapPageResize() {
    if (!gSdlPage.ready || gSdlPage.kind != kSdlProps || !gRoot || !gState.ed || !gState.ed->isOpen()) return;
    sdlMapPageStopTyping();
    sdlPropsAutoApply();
    MapPageCopies* all = sdlOpenCopies();
    if (!all || !sdlPropsCopy(*all).d) return;
    Editor& ed = *gState.ed;
    const MapPropsValues& d = *sdlPropsCopy(*all).d;
    ResizeValues v;
    v.w = d.w, v.h = d.h;
    v.shiftX = (d.w - ed.width()) * (d.anchorIndex % 3) / 2, v.shiftY = (d.h - ed.height()) * (d.anchorIndex / 3) / 2;
    v.fill = d.era == int(ed.era()) ? d.fillTerrain : mapPropsFirstTerrain(ed.era());
    if (!runResizeDialog(*gRoot, ed, v)) return;
    sdlApplyResize(v, true);
}

// The map's new size (Crop or extend, Edit > Resize map): one undo step; the page shows the map again if it is open.
// fromDialog: the dialog's preview (the copy of the map it made) is the map after the change. False: the map keeps its
// size (a message box says why).
bool sdlApplyResize(const ResizeValues& v, bool fromDialog) {
    Editor& ed = *gState.ed;
    if (!fromDialog) gResizeRecord = ResizeRecord{};  // (no dialog: no preview of one)
    gResizeRecord.unitsBefore = ed.units();
    gResizeRecord.oldW = ed.width(), gResizeRecord.oldH = ed.height();
    int sx = v.shiftX, sy = v.shiftY;
    Editor::resizeShift(sx, sy);
    gResizeRecord.shiftPxX = sx * 32, gResizeRecord.shiftPxY = sy * 32;
    mapLayersBeforeResize(ed, v.w, v.h, ed.era(), v.shiftX, v.shiftY, v.fill);
    // The map that the preview showed (the copy's, tile for tile); else (the copy holds another map) the same change.
    std::string err;
    const bool taken = fromDialog && resizeCopyHolds(gResizeRecord.preview, ed) && ed.takeScenario(resizeCopy(ed.gameData()), sx, sy);
    if (!taken && !ed.resizeMap(uint16_t(v.w), uint16_t(v.h), ed.era(), v.shiftX, v.shiftY, v.fill, err)) {
        mapLayersResizeFailed();
        shellWarningBox(tr(L"The map keeps its size: ") + trMessage(err), fromDialog ? tr(L"Crop or extend map") : tr(L"Resize map"));
        return false;
    }
    gResizeRecord.made = true, gResizeRecord.fromCopy = taken;
    shellRelayout();  // the minimap takes the new shape
    fitMap();
    updateTitle();
    setMessage(tr(L"Changed the map size to ") + std::to_wstring(v.w) + L" x " + std::to_wstring(v.h) + tr(L" tiles"));
    // The page again: its size is the map's; a title, a description or a tileset that is not applied stays.
    MapPageCopies* now = sdlOpenCopies();
    if (!now || !sdlPropsCopy(*now).d) return true;
    MapPropsValues& p = *sdlPropsCopy(*now).d;
    p.w = p.wBase = ed.width(), p.h = p.hBase = ed.height(), p.anchorIndex = 0;
    sdlPropsInfo(p);
    SdlPropsCopy& pc = sdlPropsCopy(*now);
    pc.revision = ed.revision(), pc.changed = pc.differs();
    sdlPlayersCopy(*now).revision = ed.revision();  // (the players did not change)
    gSdlMapPages.invalidate();
    return true;
}
bool applyMapResize(const ResizeValues& v) { return gState.ed && gState.ed->isOpen() && sdlApplyResize(v, false); }

// Apply (the frame's bar, which this system does not show): the copy's changes into the map.
void sdlMapPageApply() {
    if (!gSdlPage.ready) return;
    if (gSdlPage.kind == kSdlProps) sdlMapPageApplyTerrain();
    else sdlMapPageCommit();
}

// The copy again from the map, and the views again (Revert, Reset, a change from outside).
void sdlMapPageReload() {
    // (not while a pop-out or dialog waits: its loop runs the page's timers, and a reload frees the views that wait for
    // it; the reload timer reloads after it closes, as the copy's revision is still behind the map's)
    if (gHost && gHost->modalOpen()) return;
    MapPageCopies* all = sdlOpenCopies();
    if (!all || gSdlPage.kind < 0) return;
    // (the same page again: it stays where it was scrolled to, as after an edit of its establishing shot)
    const int x = gSdlMapPages.scroll.scrollX(), y = gSdlMapPages.scroll.scrollY();
    gSdlPage.ready = false;
    const EstShotView::Focus estFocus = gSdlPage.est ? gSdlPage.est->focusNow() : EstShotView::Focus{};
    // (the blocks have the keyboard again: after an undo, Ctrl+D or Alt+Down goes on with the selected one)
    const bool blockKeys = gSdlTrigPage && gSdlTrigPage->entries().hasFocus(), dynKeys = gSdlPage.dynamic && gSdlPage.dynamic->blocksFocused();
    sdlDropViews();
    sdlLoadKind(gSdlPage.kind, *all);
    if (gSdlPage.kind == kSdlProps) sdlLoadKind(kSdlPlayers, *all);  // (players and forces are on this page too)
    sdlMakeContent();
    if (gSdlPage.est) gSdlPage.est->focusAgain(estFocus);  // (Alt+Down twice moves the shot's page two places)
    if (gSdlTrigPage && gSdlPage.kind == kSdlClassicTrig) gSdlTrigPage->refreshCode();  // (the text pane has the keyboard again)
    if (blockKeys && gSdlTrigPage) gSdlTrigPage->entries().focus();
    if (dynKeys && gSdlPage.dynamic) gSdlPage.dynamic->focusBlocks();
    gSdlMapPages.scroll.scrollTo(x, y);
    if (draw::Host* h = sdlPageHost())  // (and again once the page has laid out its parts: their heights may come later)
        h->timer(30, [x, y] { gSdlMapPages.scroll.scrollTo(x, y); });
}

// The mod's values changed: the Data page's copy is old, once what is typed on it is in the map.
void sdlTakeDataStale(MapPageCopies& all) {
    SdlCopy& c = *all.kinds[kSdlClassic];
    if (!all.dataStale || (c.has() && c.differs())) return;
    all.dataStale = false;
    if (c.has()) c.revision = ~uint64_t(0);
}

// The copy is old (the map changed from outside, an undo) and has no changes: the page reads the map again.
void sdlReloadIfStale() {
    MapPageCopies* all = sdlOpenCopies();
    if (!all || gSdlPage.ed != gState.ed.get() || gSdlPage.typing) return;
    // (not while a pop-out or dialog of the page waits: its loop runs this timer, and a reload frees the views that
    // wait for it; the next tick after it closes reloads)
    if (gHost && gHost->modalOpen()) return;
    if (stardraft::kit::Dropdown::anyListOpen()) return;  // (nor while a field's list is open: the reload would close it)
    if (kitui::ItemDrag::sActive) return;                    // (nor during a drag)
    if (gSdlPage.est && gSdlPage.est->typing()) return;     // (nor while the shot's text is typed: it goes in when the box loses the keys)
    if (gSdlPage.est && gSdlPage.est->height() != gSdlPage.est->preferredHeight())  // (more pages while the page keeps another change: no reload)
        gSdlPage.est->setSize(gSdlPage.est->width(), gSdlPage.est->preferredHeight()), sdlPageRelayoutParts();
    if (sdlStringsShown()) return;  // (the Strings tab reads the map itself; the other tabs read it again when they show)
    sdlTakeDataStale(*all);
    SdlCopy& c = *all->kinds[gSdlPage.kind];
    if (gSdlPage.kind == kSdlProps && gSdlPage.props && gState.ed->filesRead()) {  // (the notes follow the map also while the page keeps a change of the size)
        auto& pc = sdlPropsCopy(*all);
        gSdlPage.props->notesReady();
        if (const std::string now = gState.ed->notes(); pc.d && pc.d->notesText == pc.d->notesBase && now != pc.d->notesBase) {
            pc.d->notesText = pc.d->notesBase = now;
            gSdlPage.props->showNotes(now);
        }
    }
    if (c.revision != gState.ed->revision() && !c.changed) sdlMapPageReload();
}
void sdlArmReload() {
    if (draw::Host* h = sdlPageHost()) gSdlPage.reloadTimer = h->timer(300, [] { sdlReloadIfStale(), sdlArmReload(); });
}

// The views of the open page: made from the copies, placed in the scroll view (the page is as big as its content).
void sdlMakeContent() {
    gSdlPage.ready = false;
    sdlDropViews();
    MapPageCopies* all = sdlCopies(false);
    if (!all) return;
    auto& scroll = gSdlMapPages.scroll;
    switch (gSdlPage.kind) {
    case kSdlProps: {
        auto& pc = sdlPropsCopy(*all);
        // (a copy from while the map's files were being read: the notes as they are now, before they can be typed over)
        if (pc.d && gState.ed->filesRead() && pc.d->notesText == pc.d->notesBase) pc.d->notesText = pc.d->notesBase = gState.ed->notes();
        gSdlPage.props = std::make_unique<SdlPropsView>(gSdlPropsHost, *pc.d);
        scroll.add(*gSdlPage.props, draw::Rect(0, 0, gSdlPage.props->preferredWidth(), gSdlPage.props->baseHeight()));
        auto& pl = sdlPlayersCopy(*all);
        gSdlPage.players = std::make_unique<PlayersView>(gSdlPlayersHost, *pl.d);
        scroll.add(*gSdlPage.players, draw::Rect(0, 0, gSdlPage.players->preferredWidth(), gSdlPage.players->preferredHeight()));
        if (modTab()) {  // a Cosmonarchy map: its establishing shot (core/views_est.inc)
            gSdlPage.est = std::make_unique<EstShotView>();
            scroll.add(*gSdlPage.est, draw::Rect(0, 0, gSdlPage.est->preferredWidth(), gSdlPage.est->preferredHeight()));
        }
        sdlPropsTabSync();
        break;
    }
    case kSdlPlayers: {
        auto& pl = sdlPlayersCopy(*all);
        gSdlPage.players = std::make_unique<PlayersView>(gSdlPlayersHost, *pl.d);
        scroll.add(*gSdlPage.players, draw::Rect(0, 0, gSdlPage.players->preferredWidth(), gSdlPage.players->preferredHeight()));
        break;
    }
    case kSdlClassicTrig: {
        auto& k = sdlClassicTrigCopy(*all);
        gSdlPage.classicTrig = std::make_unique<SdlClassicTrigPage>(*k.d);
        scroll.add(*gSdlPage.classicTrig, draw::Rect(0, 0, gSdlPage.classicTrig->preferredWidth(), gSdlPage.classicTrig->preferredHeight()));
        if (!projectMode()) {  // Dynamic triggers: classic maps only (TRG-112)
            gSdlPage.dynamic = std::make_unique<sdldyn::DynamicView>();
            sdldyn::DynamicView::gView = gSdlPage.dynamic.get();
            gSdlPage.dynamic->onCommitted = [](uint64_t before) {  // (the classic triggers did not change: no read again)
                if (MapPageCopies* c = sdlOpenCopies(); c && c->kinds[kSdlClassicTrig]->revision == before)
                    c->kinds[kSdlClassicTrig]->revision = gState.ed->revision();
            };
            gSdlPage.dynamic->reload();
            scroll.add(*gSdlPage.dynamic, draw::Rect(0, 0, 0, 0));
        }
        sdlDynamicTabSync();
        break;
    }
    case kSdlClassic: {
        auto& k = sdlClassicCopy(*all);
        gClassic = k.d.get();  // (the core's Map data functions read the copy that shows)
        for (int t = 0; t < kClassicTabCount; ++t) {
            gSdlPage.classic[t] = std::make_unique<ClassicPageView>(gSdlClassicHost, *k.d, t);
            scroll.add(*gSdlPage.classic[t], draw::Rect(0, 0, gSdlPage.classic[t]->preferredWidth(), gSdlPage.classic[t]->preferredHeight()));
        }
        gSdlPage.classicTable = &sdlClassicTableView();
        scroll.add(*gSdlPage.classicTable, draw::Rect(0, 0, 0, 0));
        gMapStringGoTo = sdlStringsGoTo;
        gSdlPage.strings = std::make_unique<MapStringsView>();
        scroll.add(*gSdlPage.strings, draw::Rect(0, 0, 0, 0));
        if (gSdlStringsTab) sdlShowStringsTab();
        else sdlShowTab(gClassicTableOn && gClassicWeaponsOn ? int(kClassicTableWeapons) : gClassic->tab);  // (the Weapons table stays)
        if (gClassicTableOn && std::exchange(gSdlClassicTableFocus, false)) gSdlPage.classicTable->focus();
        break;
    }
    }
    gSdlPage.ready = true;
    scroll.scrollTo(0, 0);
    if (gSdlPage.kind != kSdlProps) sdlMapPageChanged();  // (a page's copy may differ from the map: as Windows, once)
    gSdlMapPages.invalidate();
}

// The panels of the triggers pages have another place: the page is laid out again.
void sdlClassicLayoutChanged() {
    if (gSdlPage.kind != kSdlClassicTrig) return;
    if (gSdlPage.dynamic) gSdlPage.dynamic->place();
    sdlPageRelayoutParts();
    if (gSdlPage.classicTrig) gSdlPage.classicTrig->place();
    gSdlMapPages.invalidate();
}

// Classic triggers | Dynamic triggers: the page that shows (the other is hidden).
void sdlDynamicTabSync() {
    const bool dyn = sdlDynamicShown();
    if (gSdlPage.classicTrig) gSdlPage.classicTrig->setVisible(!dyn);
    if (gSdlPage.dynamic) gSdlPage.dynamic->setVisible(dyn);
    if (dyn) gSdlPage.dynamic->reload();
    sdlPageRelayoutParts();
    gSdlMapPages.invalidate();
}

// Map data's Units tab at unit type `type` (Unit properties' Edit unit type on a classic map).
void sdlMapDataShowUnit(int type) {
    setWorkspace(Workspace::ClassicSettings);
    if (gSdlPage.kind != kSdlClassic || !gClassic) return;
    gClassicTableOn = false;  // (the unit's form)
    sdlShowTab(kClassicUnits);
    if (gSdlPage.classic[kClassicUnits]) gSdlPage.classic[kClassicUnits]->select(type);
}

// Map data: the tab that shows (the others are hidden). Weapons (kClassicTableWeapons): the Table view's Weapons tab
// (the form shows Units).
void sdlShowTab(int k) {
    if (gSdlPage.kind != kSdlClassic || !gClassic) return;
    // (the form of a weapon's unit keeps the Weapons tab for the Table view again; another tab of the form does not)
    if (gClassicTableOn) gClassicWeaponsOn = k == kClassicTableWeapons;
    else if (k != kClassicUnits) gClassicWeaponsOn = false;
    if (k == kClassicTableWeapons) k = kClassicUnits;
    if (std::exchange(gSdlStringsTab, false)) {
        if (gSdlPage.strings) gSdlPage.strings->setVisible(false);
        // The Strings tab changed the map (a name's text or id): the tab shows the map's values again.
        if (MapPageCopies* all = sdlOpenCopies(); all && all->kinds[kSdlClassic]->revision != gState.ed->revision() && !all->kinds[kSdlClassic]->changed) {
            gClassic->tab = std::clamp(k, 0, kClassicTabCount - 1);
            return shellPost([] { sdlMapPageReload(); });
        }
    }
    if (gSdlPage.strings) gSdlPage.strings->setVisible(false);
    gClassic->tab = std::clamp(k, 0, kClassicTabCount - 1);
    if (gClassic->tab == kClassicUpgrades && modTab()) gClassic->tab = kClassicUnits;  // (not a Cosmonarchy map's)
    for (int t = 0; t < kClassicTabCount; ++t)
        if (gSdlPage.classic[t]) gSdlPage.classic[t]->setVisible(!gClassicTableOn && t == gClassic->tab);
    if (gSdlPage.classicTable) {
        gSdlPage.classicTable->setVisible(gClassicTableOn);
        gSdlPage.classicTable->refresh();
    }
    sdlPageRelayoutParts();
    gSdlMapPages.invalidate();
}
// Map data: the Strings tab shows (the other tabs and the Table view are hidden).
void sdlShowStringsTab() {
    if (gSdlPage.kind != kSdlClassic || !gClassic || !gSdlPage.strings) return;
    gSdlStringsTab = true;
    for (auto& v : gSdlPage.classic)
        if (v) v->setVisible(false);
    if (gSdlPage.classicTable) gSdlPage.classicTable->setVisible(false);
    gSdlPage.strings->setVisible(true);
    sdlPageRelayoutParts();
    gSdlMapPages.invalidate();
}
// Form | Table (the icons at the tabs' right, Ctrl+E): the selected entry's form, or the tab's Table view.
void sdlClassicSetTable(bool on) {
    if (gSdlPage.kind != kSdlClassic || !gClassic || gSdlStringsTab) return;
    gClassicTableOn = on;
    sdlShowTab(on && gClassicWeaponsOn ? int(kClassicTableWeapons) : gClassic->tab);  // (the form of Weapons: Units)
    if (on && gSdlPage.classicTable) gSdlPage.classicTable->focus();
    else if (!on) gSdlMapPages.frame.focus();  // (the hidden table keeps no keys: a Delete there would change the map unseen)
    setMessage(on ? L"Opened the Table view: each entry of the tab is a row" : L"Opened the entry's form");
}
void SdlPageFrameHost::setViewKind(int k) { sdlClassicSetTable(k == 1); }

// Edit > Copy and Edit > Paste on the Map data page (core/commands_core.inc): the selected entry's values of the tab that
// shows (the page's own menu has them too).
ClassicPageView* sdlClassicShownTab() {
    if (gSdlPage.kind != kSdlClassic || !gSdlPage.ready || !gClassic || gSdlStringsTab) return nullptr;
    return gSdlPage.classic[gClassic->tab].get();
}
void classicCopySelected() {
    if (ClassicPageView* v = sdlClassicShownTab()) v->copySelected();
}
void classicPasteSelected() {
    if (ClassicPageView* v = sdlClassicShownTab()) v->pasteSelected();
}

// Q on the Map data page (the Data workspace's Q): the quick picker with the entries of the three tabs; a pick shows its
// tab and selects it.
void sdlClassicQuick() {
    if (!sdlClassicShownTab()) return;
    gQuickCustom.cue = tr(L"Go to a unit, upgrade or technology");
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::Search;
    gQuickCustom.rows = [] {
        std::vector<PaletteUnit> out;
        for (int t : sdlClassicTabsShown())
            for (int e = 0; e < classicEntryCount(t); ++e) {
                if (t == kClassicUnits && gSdlClassicHost.unitGameName(e).empty()) continue;  // (a mod's free slots)
                PaletteUnit u;
                u.value = t * 10000 + e;
                u.label = sdlClassicEntryName(t, e) + L"  #" + std::to_wstring(e);
                u.section = tr(kClassicTabNames[t]);
                u.hay = u.label + L" " + u.section;
                std::transform(u.hay.begin(), u.hay.end(), u.hay.begin(), ::towlower);
                out.push_back(std::move(u));
            }
        return out;
    };
    gQuickCustom.run = [](int v) {
        if (v < 0) return;
        sdlShowTab(v / 10000);
        if (ClassicPageView* p = sdlClassicShownTab()) p->goTo(v % 10000);
    };
    shellShowQuickPickerCustom();
}

// Closes the open page (its views go; its copy stays with the tab, and an edit is put into the map first).
void sdlCloseOpenPage() {
    if (gSdlPage.kind < 0) return;
    sdlMapPageStopTyping();
    if (gSdlPage.kind == kSdlProps) sdlPropsAutoApply();
    else sdlMapPageCommit();
    if (draw::Host* h = sdlPageHost(); h && gSdlPage.reloadTimer) h->cancelTimer(gSdlPage.reloadTimer);
    gSdlPage.reloadTimer = 0;
    gSdlPage.ready = false;
    sdlDropViews();
    gSdlPage = SdlPageState{};
}

// Opens page `kind` of the map (the views are made from the tab's copies). False: no page (no map, or the game data).
bool sdlMapPageOpen(int kind) {
    if (!gState.ed || !gState.ed->isOpen() || activePage()) return false;
    if (gSdlPage.kind == kind && gSdlPage.ed == gState.ed.get() && gSdlPage.ready) return true;
    sdlCloseOpenPage();
    MapPageCopies* all = sdlCopies(true);
    if (!all) return false;
    sdlTakeDataStale(*all);
    SdlCopy& c = *all->kinds[kind];
    if (c.has() && !c.changed && c.revision != gState.ed->revision()) sdlDropKind(*all, kind);  // the map changed: read it again
    if (!c.has() && !sdlLoadKind(kind, *all)) {
        setMessage(L"Could not read the game data files units.dat, weapons.dat, upgrades.dat and techdata.dat. Select the StarCraft folder in Options > Program options, then restart StarDraft 2.");
        return false;
    }
    if (kind == kSdlProps) {  // players and forces are on this page too
        SdlCopy& pl = *all->kinds[kSdlPlayers];
        if (pl.has() && pl.revision != gState.ed->revision()) sdlDropKind(*all, kSdlPlayers);
        if (!pl.has()) sdlLoadKind(kSdlPlayers, *all);
    }
    gSdlPage.kind = kind, gSdlPage.ed = gState.ed.get();
    sdlMakeContent();
    sdlArmReload();  // the map changed from outside: a copy without changes reads it again
    return true;
}


// Whether the open page of the tab has changes (the rail's dot).
bool sdlPageKindChanged(int kind) {
    MapPageCopies* all = sdlCopies(false);
    return all && all->kinds[kind]->changed;
}

// The mod of tab i's map has other values now: the map's Data page reads them again when it shows.
void docMapPagesStale(int i) {
    if (const auto& sp = gDocs[size_t(i)].mapPages) sp->dataStale = true;
}

// Tab i's map pages have changes that are not applied (a size or tileset not applied yet): the quit asks about them.
bool docMapPagesChanged(int i) {
    if (i < 0 || i >= int(gDocs.size())) return false;
    if (sdlClassicTextWaits(docEditor(i))) return true;  // (trigger text that is not in the map, in the code pane)
    const auto& sp = gDocs[size_t(i)].mapPages;
    if (!sp || sp->owner != docEditor(i)) return false;
    for (const auto& k : sp->kinds)
        if (k->has() && k->changed) return true;
    return false;
}

// The rail's dot: the page of workspace `id` has changes that are not applied.
int sdlPageKindOfCommand(int id) {
    return id == ID_SCEN_PROPS ? kSdlProps : id == ID_SCEN_PLAYERS ? kSdlPlayers : id == ID_SCEN_CLASSIC ? kSdlClassic
           : id == ID_SCEN_CLASSICTRIG ? kSdlClassicTrig : -1;
}
bool mapPageChangesFor(int id) {
    const int kind = sdlPageKindOfCommand(id);
    return kind >= 0 && sdlPageKindChanged(kind);
}

// The page kind of a workspace (-1: none on this system).
int sdlPageKindOfWorkspace(Workspace w) {
    switch (w) {
    case Workspace::Properties: return kSdlProps;
    case Workspace::Players: return kSdlPlayers;
    case Workspace::ClassicSettings: return kSdlClassic;
    case Workspace::ClassicTriggers: return kSdlClassicTrig;
    default: return -1;
    }
}

// The workspace's page is opened (its view shows) or the page goes (the copy stays with the tab).
bool sdlWorkspacePage(Workspace w) {
    const int kind = sdlPageKindOfWorkspace(w);
    if (kind < 0) {
        sdlCloseOpenPage();
        return false;
    }
    if (!sdlMapPageOpen(kind)) {
        sdlCloseOpenPage();
        return false;
    }
    return true;
}

// Leaving the map (closing its tab, or StarDraft) with changes that are not applied: apply them, or not, or stay.
bool mapPagesConfirm() {
    if (sdlClassicTextWaits(gState.ed.get())) {  // (trigger text that is not in the map: one that reads goes in now)
        mapPageFlush();
        if (std::wstring why; !ctFlushTextDraft(*gState.ed, why)) {
            if (!shellAskYesNo(tr(L"The changed trigger text is not in the map. Discard it?") + (L"\n\n" + why), tr(L"Classic triggers"), tr(L"Discard"), tr(L"Cancel"))) return false;
            ctTextDrafts().erase(gState.ed->openMark());
        }
    }
    if (gSdlPage.kind >= 0 && gSdlPage.ed == gState.ed.get()) sdlMapPageStopTyping(), sdlCloseOpenPage();
    MapPageCopies* all = sdlCopies(false);
    if (!all) return true;
    std::wstring names;
    static const wchar_t* const kNames[kSdlPageCount] = {L"Properties", L"Players", L"Data", L"Classic triggers"};
    for (int k = 0; k < kSdlPageCount; ++k)
        if (all->kinds[k]->has() && all->kinds[k]->changed) names += (names.empty() ? L"" : L", ") + std::wstring(tr(k == kSdlClassic && modTab() ? L"Map data" : kNames[k]));
    if (names.empty()) return true;
    const std::wstring q = tr(L"These pages have changes that are not applied: ") + names + tr(L".\n\nApply them to the map?");
    const int r = shellAskUnapplied(q, L"Unapplied changes");  // 0: Apply, 1: Do not apply, 2: Cancel
    if (r == 2) return false;
    for (int k = 0; k < kSdlPageCount; ++k) {
        SdlCopy& one = *all->kinds[k];
        if (!one.has() || !one.changed) continue;
        if (r == 0 && !one.applyToMap()) return false;  // the map did not take it: stay
        sdlDropKind(*all, k);  // (the page reads the map again when it opens)
    }
    return true;
}

// The frame's close (the core's: a tab closes, a new map opens, a workspace leaves the page).
void mapPageClose() { sdlCloseOpenPage(); }

// Makes the map pages' views the window's workspace views (the rail's Properties, Players and Data workspaces).
void registerMapPages() {
    registerWorkspaceView(Workspace::Properties, gSdlMapPages);
    registerWorkspaceView(Workspace::Players, gSdlMapPages);
    registerWorkspaceView(Workspace::ClassicSettings, gSdlMapPages);
    registerWorkspaceView(Workspace::ClassicTriggers, gSdlMapPages);
}
