// The Data workspace on a Cosmonarchy map (portable, core.inc: in data_model.inc): the mod's units, weapons and flingy, with
// the values that its trigger command table_edit can change. The changes are in the map as one trigger
// (stardraft/mods/cmbw_table_edit.h), so there is no file beside the map, a change is one undo step of the map, and Data's
// Undo is the map's (gDataMapSteps, views_data_players.inc).

struct DataMapTables {
    int doc = 0;                         // the tab
    const Editor* ed = nullptr;
    const GameData* data = nullptr;
    uint64_t generation = 0, revision = 0;
    std::string text;                    // the trigger's text that the tables are of
    UnitSettings settings;               // the map's own unit settings that they are of
    std::vector<std::string> other;      // the text's lines that are not values here: they stay
    std::map<std::string, int> counts;   // the entries of the tables that a value points at
    std::map<std::string, std::vector<std::string>> names;
    std::string why;                     // the mod's files did not open
} gDataMap;

const Editor* DataModel::map() const {
    return mapEd && mapEd == shellState().ed.get() && gDataMap.doc == activeDocKey() ? mapEd : nullptr;
}
bool dataHasPictures() { return !dataState().map(); }
int dataMapEntries(const std::string& dat) {
    const auto it = gDataMap.counts.find(dat);
    return it != gDataMap.counts.end() ? it->second : 0;
}
const std::vector<std::string>& dataMapNames(const std::string& dat) {
    const auto [it, fresh] = gDataMap.names.try_emplace(dat);
    if (fresh && gDataMap.data) it->second = stardraft::cmbw::tableEntryNames(*gDataMap.data, dat);
    return it->second;
}
std::wstring unitDisplayName(int u);
bool tabEntryChanged(int tab, int e);
std::wstring dataMapEntryName(const std::string& dat, int e) {
    if (dat == "units") return unitDisplayName(e);
    if (dat == "sfxdata") return sfxPath(e);
    const std::vector<std::string>& names = dataMapNames(dat);
    return e >= 0 && e < int(names.size()) ? widen(names[size_t(e)]) : L"";
}

// A free number of the mod's units (no unit), which the map did not change: the list and References do not have it.
bool dataMapFree(const std::string& dat, int e) {
    return dataState().map() && dat == "units" && unitDisplayName(e).empty() && !tabEntryChanged(datTabOf(dat), e);
}

void extrasLoad(const EudProject* pr);
// The active tab is a Cosmonarchy map: its tables are open and as the map has them now. False: the tab is something else (and the tables
// that were open here are gone).
bool dataMapLoad() {
    DataModel& d = dataState();
    DataMapTables& m = gDataMap;
    const Editor* ed = !activeProject() && !activeGameMod() && docOpen() && modTab() ? shellState().ed.get() : nullptr;
    if (!ed) {
        if (d.mapEd) d.mapEd = nullptr, d.tables.clear(), d.history.clear(), m = {}, dataExtras().stringsLoaded = false, ++d.edits;
        return false;
    }
    const GameData& data = ed->gameData();
    const bool same = d.mapEd == ed && m.ed == ed && m.doc == activeDocKey() && m.data == &data && m.generation == data.generation();
    if (same && m.revision == ed->revision()) return true;
    std::string text = stardraft::cmbw::mapTableEdits(*ed);
    UnitSettings settings = ed->unitSettings();
    m.revision = ed->revision();
    if (same && m.text == text && m.settings == settings) return true;  // (another part of the map changed)
    stardraft::cmbw::TableEdits t;
    std::string why;
    const bool ok = stardraft::cmbw::loadTableEdits(data, &settings, t, why);
    if (ok) stardraft::cmbw::readTableEditsText(text, t);
    if (!same) {
        const std::string shown = d.datTab < int(DatSchema::all().size()) ? DatSchema::all()[size_t(d.datTab)].name : std::string();
        d.project = nullptr, d.mod = nullptr, d.mapEd = ed;
        m = {};
        m.ed = ed, m.doc = activeDocKey(), m.data = &data, m.generation = data.generation(), m.revision = ed->revision();
        d.notLoaded.clear();
        d.datTab = datTabOf(shown == "weapons" || shown == "flingy" ? shown : "units");
        d.entry = 0, d.listScroll = d.formScroll = 0, d.picked.clear(), d.pickAnchor = -1;
        d.tabEntry.assign(size_t(dataTabCount()), 0);
        extrasLoad(nullptr);
        if (!ok) shellLogLine(trMessage(why));
    }
    m.text = std::move(text), m.settings = std::move(settings), m.other = std::move(t.other), m.counts = t.counts, m.why = why;
    d.tables.clear();
    for (const DatSchema& sc : DatSchema::all()) d.tables.push_back(ok && t.table(sc.name) ? std::make_unique<DatTable>(std::move(*t.table(sc.name))) : nullptr);
    d.history.reset(d.tables);
    ++d.edits;
    return true;
}

// Another tab shows (or a map opened in this one): the tables of a Cosmonarchy map go with its tab, and each tab has its own undo
// steps of the map in Data.
void dataTabShown() {
    static int shown = 0;
    static std::map<int, std::pair<std::vector<uint64_t>, std::vector<uint64_t>>> steps;
    const int key = activeDocKey();
    if (dataState().mapEd && !dataState().map()) dataMapLoad();
    if (key == shown) return;
    steps[shown] = {std::move(gDataMapSteps), std::move(gDataMapRedo)};
    std::tie(gDataMapSteps, gDataMapRedo) = std::exchange(steps[key], {});
    std::erase_if(steps, [](const auto& s) { return docOfKey(s.first) < 0; });
    shown = key;
}

// The tables' changes into the map's trigger: one undo step of the map, which Data's Undo takes back.
bool dataMapSave() {
    DataMapTables& m = gDataMap;
    Editor* ed = shellState().ed.get();
    if (!ed || ed != dataState().map()) return false;
    stardraft::cmbw::TableEdits t;
    for (const auto& x : dataState().tables)
        if (x) *t.table(x->schema().name) = *x;
    if (!t.units.bytes().size()) return false;
    t.other = m.other;
    m.text = stardraft::cmbw::tableEditsText(t);
    if (stardraft::cmbw::setMapTableEdits(*ed, m.text)) gDataMapSteps.push_back(ed->stateId()), gDataMapRedo.clear();
    m.revision = ed->revision();
    return true;
}

// The map has data changes (a Cosmonarchy map), and those changes again after its unit settings changed: each one starts from the map's
// own values.
bool dataMapHasChanges(const Editor& ed) { return modTab() && !stardraft::cmbw::mapTableEdits(ed).empty(); }
void dataMapSync(Editor& ed) {
    const UnitSettings settings = ed.unitSettings();
    stardraft::cmbw::TableEdits t;
    std::string why;
    if (!stardraft::cmbw::loadTableEdits(ed.gameData(), &settings, t, why)) return shellLogLine(trMessage(why));
    stardraft::cmbw::readTableEditsText(stardraft::cmbw::mapTableEdits(ed), t);
    stardraft::cmbw::setMapTableEdits(ed, stardraft::cmbw::tableEditsText(t));
}
