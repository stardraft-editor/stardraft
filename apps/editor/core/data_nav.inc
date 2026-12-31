// The Data workspace's pins, its back and forward places, and its clipboard (portable, core.inc, after data_model.inc):
// the entries pinned to the top of a list (this user's settings), the places looked at (the arrows and the mouse's side
// buttons), an entry's or a field's values copied and pasted, and the items of the entry's and the field's menus. Each
// program shows the menus (the Windows program a Win32 menu, the SDL program a kit menu) and gives the parts below.

// The program's parts: a value's change saved (dataSaveChange, and what its windows show of it), the list's rows made
// again (with the pins), and the form and the list painted again.
bool dataSaved();
void dataRebuildList();
void dataPanesChanged();
void dataOpenAdded(int e);  // the list with a new entry, which opens

// --- Pins: Data > right-click an entry > Pin to the top ----------------------------------------------------------------
// Pinned entries come first in their table's list, in the order they were pinned, for this user (the settings'
// DataPins/<table>: its entries comma-separated).

std::map<std::string, std::vector<int>> gDataPins;
bool gDataPinsLoaded = false;
int gDataPinnedShown = 0;  // how many of the list's first rows are pinned (a line under the last one)

std::string dataTabKey(int tab) {
    const auto& all = DatSchema::all();
    if (dataState().mod && tab == buttonsTab()) return "modbuttons";  // (a mod's sets have other numbers than a project's, which are its units')
    if (tab == scriptsTab()) return "iscript";
    if (tab == iconsTab()) return "icons";
    if (tab == wiresTab()) return "wireframes";
    if (tab == interfaceTab() || tab == colorsTab()) return dataTabName(tab);
    return tab >= 0 && tab < int(all.size()) ? all[size_t(tab)].name : tab == int(all.size()) ? "strings" : "buttons";
}
std::vector<int>& dataPins(int tab) {
    if (!gDataPinsLoaded) {
        gDataPinsLoaded = true;
        // (tests and snapshot runs: no pins, as the defaults)
        for (const std::wstring& name : gSelfTest || gSettingsOff ? std::vector<std::wstring>{} : prefs::names(L"DataPins")) {
            std::wstring value;
            if (!prefs::text(L"DataPins/" + name, value)) continue;
            auto& v = gDataPins[narrow(name)];
            const std::vector<int> parsed = dataPinsParse(value);
            v.insert(v.end(), parsed.begin(), parsed.end());
        }
    }
    return gDataPins[dataTabKey(tab)];
}
bool dataPinned(int tab, int e) {
    const auto& v = dataPins(tab);
    return std::find(v.begin(), v.end(), e) != v.end();
}
// Pins entry `e` of tab `tab` (or unpins it) and saves the pins. True when it is pinned now. (A classic map's Map data
// page pins its units, upgrades and techs here too: one user's pins in both lists.)
void dataPinsStore(int tab) {
    if (!gSelfTest && !gSettingsOff)  // (tests and snapshot runs leave the user's settings alone)
        prefs::setText(L"DataPins/" + widen(dataTabKey(tab)), dataPinsText(dataPins(tab)));
}
bool dataPinSave(int tab, int e) {
    const bool pin = dataPinToggle(dataPins(tab), e);
    dataPinsStore(tab);
    return pin;
}
// Moves the pinned entry `e` of tab `tab` one place up (dir -1) or down (1) among the pins that the list shows (`shown`)
// and saves the pins. False: it did not move.
bool dataPinMoveSave(int tab, int e, int dir, const std::vector<int>& shown) {
    if (!pinMove(dataPins(tab), e, dir, shown)) return false;
    dataPinsStore(tab);
    return true;
}
// Pins entry `e` of the open tab (or unpins it), saves the pins and makes the list again; the status says which.
void dataTogglePin(int e) {
    const int tab = dataState().datTab;
    const bool pin = dataPinSave(tab, e);
    dataRebuildList();
    const std::wstring name = dataEntryName(gDataListProgram, tab, e);
    setMessage(pin ? tr(L"Pinned ") + name + tr(L" to the top of the list") : tr(L"Unpinned ") + name);
}
// The entries that the entry menu of `u` acts on: the list's selected entries when u is one of 2 or more (in the list's
// order), else u.
std::vector<int> dataMenuEntries(int u) {
    const DataModel& d = dataState();
    if (d.picked.size() < 2 || !d.picked.count(u)) return {u};
    std::vector<int> out;
    for (int e : d.shown)
        if (d.picked.count(e)) out.push_back(e);
    return out.empty() ? std::vector<int>{u} : out;
}
// Pin to the top for the menu of `u`: every selected entry. When all of them are pinned, they are unpinned; else the
// ones that are not pinned are pinned, in the list's order.
void dataTogglePins(int u) {
    const std::vector<int> es = dataMenuEntries(u);
    if (es.size() == 1) return dataTogglePin(es[0]);
    const int tab = dataState().datTab;
    bool all = true;
    for (int e : es) all &= dataPinned(tab, e);
    for (int e : es)
        if (dataPinned(tab, e) == all) dataPinSave(tab, e);
    dataRebuildList();
    setMessage((all ? tr(L"Unpinned ") : tr(L"Pinned ")) + std::to_wstring(es.size()) + tr(L" entries") + (all ? L"" : tr(L" to the top of the list")));
}
// The open tab's list rows: the filter's, with the pins first (gDataPinnedShown: how many are pinned).
std::vector<int> dataListShown(const std::wstring& search, bool changedOnly) {
    DataListRows rows = dataListRows(gDataListProgram, dataState().datTab, search, changedOnly, dataPins(dataState().datTab));
    if (dataState().mod && dataState().datTab < datTabCount())  // (the entries that only stand for "none")
        std::erase_if(rows.shown, [dat = DatSchema::all()[size_t(dataState().datTab)].name](int e) { return datReserved(dat, e); });
    if (dataState().map() && dataState().datTab == datTabOf("units"))  // (the mod's free numbers: no unit)
        std::erase_if(rows.shown, [](int e) { return dataMapFree("units", e); });
    if (dataState().map() && dataState().datTab == datTabOf("weapons")) std::erase_if(rows.shown, [](int e) { return datReserved("weapons", e); });
    if (dataState().datTab == scriptsTab()) std::erase_if(rows.shown, [](int e) { return !dataExtras().scripts.text().has(e); });
    gDataPinnedShown = rows.pinnedShown;
    return rows.shown;
}

// --- Back and forward through the entries looked at --------------------------------------------------------------------

struct DataPlace {
    int tab = 0, entry = 0;
    int id = 0;  // which visit it is: an entry can be there more than once
};
std::vector<DataPlace> gDataBack, gDataForward;
int gDataVisit = 0, gDataVisits = 0;  // the visit of the open entry, and how many there were
// Another page opened an entry: Back at that visit goes to the page again (`go`).
struct DataReturn {
    int visit = 0;
    std::function<void()> go;
};
DataReturn gDataReturn;
bool dataReturns() { return gDataReturn.go && gDataVisit == gDataReturn.visit; }
void dataPlacesClear() { gDataBack.clear(), gDataForward.clear(), gDataReturn = {}; }
bool gDataTravelling = false;  // going back or forward: not a new place

// Before the open entry changes to (tab, entry): the open one is a place to go back to. False when nothing is recorded
// (the same entry, or back and forward go on).
bool dataPlaceRecord(int tab, int entry) {
    const DataModel& d = dataState();
    if (gDataTravelling || (tab == d.datTab && entry == d.entry)) return false;
    gDataBack.push_back({d.datTab, d.entry, std::exchange(gDataVisit, ++gDataVisits)});
    if (gDataBack.size() > 200) gDataBack.erase(gDataBack.begin());
    gDataForward.clear();
    return true;
}
// Back (or forward): the place before (after) the open entry opens, through the program's tab switch and selection; the
// open entry is the place to go forward (back) to. False when there is no such place.
bool dataTravelTo(bool back, const std::function<void(int)>& showTab, const std::function<void(int)>& select) {
    auto& from = back ? gDataBack : gDataForward;
    auto& to = back ? gDataForward : gDataBack;
    if (from.empty()) return false;
    DataModel& d = dataState();
    const DataPlace p = from.back();
    from.pop_back();
    to.push_back({d.datTab, d.entry, std::exchange(gDataVisit, p.id)});
    gDataTravelling = true;
    // (Every tab's entry, the Strings and Buttons tabs' too: a place can be on them.)
    d.tabEntry.resize(std::max(d.tabEntry.size(), size_t(dataTabCount())), 0);
    if (p.tab != d.datTab && p.tab >= 0 && p.tab < int(d.tabEntry.size())) d.tabEntry[size_t(p.tab)] = p.entry;
    showTab(p.tab);
    select(p.entry);
    gDataTravelling = false;
    return true;
}

// --- The clipboard: an entry's values (every field it has), or one field's value ---------------------------------------
// Pasting goes to the same .dat: an entry onto another entry, a field onto the same field of another entry.

struct DatClipboard {
    std::string dat;
    int entry = -1;  // copied from (for the message)
    std::vector<std::pair<int, uint32_t>> values;  // field index, value
    int field = -1;                                // a single field's clipboard: its index (-1: none)
    uint32_t fieldValue = 0;
    std::string fieldDat;
    std::map<std::string, int> entries;  // the entries of each .dat where it was copied (an extended file has more than the game's)
};
DatClipboard gDatClip;

// Copied from here: the entries that the values can point at.
void dataClipSource() {
    gDatClip.entries.clear();
    for (const auto& t : dataState().tables)
        if (t) gDatClip.entries[t->schema().name] = t->schema().entries;
}
// Puts a copied value on an entry. False, and not set: one that crashes the game, that the field here has no room for, or that
// points at an entry which only the .dat files it was copied from have.
bool dataPasteValue(DatTable& t, const DatField& f, int e, uint32_t v) {
    if (v > f.maxValue()) return false;
    if (f.ref == "buttons" && dataState().mod && v >= uint32_t(dataExtras().buttons.count())) return false;
    if (const DatSchema* to = DatSchema::find(f.ref); to && v != uint32_t(to->entries) && v >= uint32_t(datEntries(f.ref)))
        if (const auto it = gDatClip.entries.find(f.ref); it != gDatClip.entries.end() && v < uint32_t(it->second)) return false;
    return dataApplyValue(t, f, e, v);
}

// Copy a unit's display (status panel, wireframes) and button set with its values (#11): Paste everything gives them
// to another unit. Its own wireframes and the game's panel are copied as that unit's, so the other unit looks the same.
struct UnitExtrasClip {
    int from = -1;  // -1: nothing copied
    UnitLooks::Unit looks;
    int buttonSet = -1;
} gUnitExtrasClip;
void extrasCopyUnit(int u) {
    DataExtrasModel& x = dataExtras();
    if (u < 0 || u >= UnitLooks::kUnits) return void(gUnitExtrasClip.from = -1);
    UnitLooks::Unit l = x.looks.unit(u);
    l.status = x.looks.status(u), l.display = x.looks.display(u);
    if (l.wireframe < 0 && u < UnitLooks::kWireframes) l.wireframe = u;
    if (l.groupWireframe < 0 && u < UnitLooks::kGroupWireframes) l.groupWireframe = u;
    if (l.transportWireframe < 0 && u < UnitLooks::kTransportWireframes) l.transportWireframe = u;
    gUnitExtrasClip = {u, l, x.buttons.unitSet(u)};
}
bool extrasCanPasteUnit(int to) { return gUnitExtrasClip.from >= 0 && to >= 0 && to < UnitLooks::kUnits && to != gUnitExtrasClip.from; }
// Into the project's copy only: the caller saves (dataSaved) and so makes the undo steps.
void extrasPasteUnit(int to) {
    if (!extrasCanPasteUnit(to)) return;
    DataExtrasModel& x = dataExtras();
    UnitLooks::Unit l = gUnitExtrasClip.looks;
    if (l.status == x.looks.stockStatus(to)) l.status = 0;  // the game's own for that unit: not a change
    if (l.display == x.looks.stockDisplay(to)) l.display = 0;
    if (l.wireframe == to) l.wireframe = -1;
    if (l.groupWireframe == to) l.groupWireframe = -1;
    if (l.transportWireframe == to) l.transportWireframe = -1;
    x.looks.set(to, l);
    if (gUnitExtrasClip.buttonSet >= 0) x.buttons.setUnitSet(to, gUnitExtrasClip.buttonSet);
}

void classicClipFromDat(const DatTable& t, int e);  // (views_classic_settings.inc)

void dataCopyEntry(int u) {
    const DatTable* t = curTable();
    if (!t) return;
    gDatClip.dat = t->schema().name, gDatClip.entry = u, gDatClip.values.clear(), dataClipSource();
    for (const auto& f : t->schema().fields)
        if (f.covers(u)) gDatClip.values.push_back({f.index, t->value(f, u)});
    if (gDatClip.dat == "units") extrasCopyUnit(u);
    classicClipFromDat(*t, u);  // (the Map data page of a classic map pastes them too)
    setMessage(tr(L"Copied ") + datEntryName(gDatClip.dat, u) + tr(L"'s values"));
}

bool dataCanPasteEntry() { return curTable() && !gDatClip.values.empty() && gDatClip.dat == curTable()->schema().name; }
// A unit: Paste everything: the values, the display (status panel, wireframes) and the button set of the copied unit.
bool dataCanPasteAll(int u) { return dataCanPasteEntry() && gDatClip.dat == "units" && extrasCanPasteUnit(u) && gDatClip.entry != u; }
void dataPasteAll(int u) {
    DatTable* t = curTable();
    if (!t || !dataCanPasteAll(u)) return;
    int n = 0, skipped = 0, bad = 0;
    for (const auto& [fi, v] : gDatClip.values) {
        if (const DatField* f = curField(fi); f && f->covers(u)) ++(dataPasteValue(*t, *f, u, v) ? n : bad);
        else ++skipped;
    }
    extrasPasteUnit(u);
    const bool saved = dataSaved();
    dataPanesChanged();
    if (saved)
        setMessage(tr(L"Pasted everything of ") + entryName("units", gDatClip.entry) + tr(L" onto ") + entryName("units", u) + L": " + std::to_wstring(n) +
                   tr(L" values, the display and the button set") +
                   (skipped ? L" (" + std::to_wstring(skipped) + tr(L" values that this unit does not have: not pasted)") : L"") + dataBadValuesText(bad));
}

void dataPasteEntry(int u) {
    DatTable* t = curTable();
    if (!t || !dataCanPasteEntry()) return;
    int n = 0, bad = 0;
    for (const auto& [fi, v] : gDatClip.values) {
        const DatField* const fp = curField(fi);  // (an extended file can have it at another place, or not)
        if (!fp) continue;
        const DatField& f = *fp;
        if (f.covers(u) && datFieldReadOnly(t->schema().name, f).empty()) ++(dataPasteValue(*t, f, u, v) ? n : bad);
    }
    const bool saved = dataSaved();
    dataPanesChanged();
    if (saved) setMessage(tr(L"Pasted ") + datEntryName(gDatClip.dat, gDatClip.entry) + tr(L"'s values onto ") + datEntryName(gDatClip.dat, u) + L" (" + std::to_wstring(n) + tr(L" fields)") + dataBadValuesText(bad));
}

// Every entry that the menu of `u` acts on (dataMenuEntries), in one undo step.
bool dataInterfaceResetEntries(const std::vector<int>& entries);  // (core/data_interface.inc, and the next one)
bool dataInterfaceResets(int entry);
void dataResetEntry(int u) {
    if (dataInterfaceResetEntries(dataMenuEntries(u))) return dataPanesChanged();
    DatTable* t = curTable();
    if (!t) return;
    const std::vector<int> es = dataMenuEntries(u);
    for (int e : es)
        for (const auto& f : t->schema().fields)
            if (f.covers(e)) t->reset(f, e);
    for (int e : es)
        if (dataMapRenamed(t->schema().name, e)) gDataMap.unitNames.erase(e);
    const bool saved = dataSaved();
    dataPanesChanged();
    if (saved) setMessage(tr(L"Reset ") + (es.size() > 1 ? std::to_wstring(es.size()) + tr(L" entries") : datEntryName(t->schema().name, u)) + tr(L" to the game's values"));
}

// Edit > Copy and Edit > Paste (Ctrl+C, Ctrl+V) in the Data workspace: the open entry's values.
void dataCopySelected() { dataCopyEntry(dataState().entry); }
void dataPasteSelected() { dataPasteEntry(dataState().entry); }

// --- The menus ----------------------------------------------------------------------------------------------------------

// An entry's menu (the right button over the list): its items' ids are what dataEntryMenuPick takes.
MenuModel dataEntryMenuModel(int u) {
    MenuModel m;
    const DatTable* t = curTable();
    if (dataState().mod && extraTab(dataState().datTab)) {  // (a mod's button sets and strings: as many as it needs)
        MenuItem it;
        it.id = 8, it.label = tr(L"&Duplicate as new entry"), it.grayed = !dataCanAddEntry();
        if (dataState().datTab == interfaceTab() || dataState().datTab == colorsTab()) {
            const std::vector<int> all = dataMenuEntries(u);
            it.id = 3, it.label = tr(L"&Reset"), it.grayed = std::none_of(all.begin(), all.end(), dataInterfaceResets);
        }
        m.push_back(std::move(it));
        return m;
    }
    if (!t) return m;
    bool changed = false;
    const std::vector<int> all = dataMenuEntries(u);
    for (int e : all) {
        for (const auto& f : t->schema().fields) changed |= f.covers(e) && t->changed(f, e);
        changed |= dataMapRenamed(t->schema().name, e);
    }
    auto item = [&m](int id, const std::wstring& label, const std::wstring& shortcut, bool enabled) {
        MenuItem it;
        it.id = id, it.label = label, it.shortcut = shortcut, it.grayed = !enabled;
        m.push_back(std::move(it));
    };
    auto separator = [&m] {
        MenuItem it;
        it.kind = MenuItem::Kind::Separator;
        m.push_back(std::move(it));
    };
    item(1, L"&Copy values", L"Ctrl+C", true);
    item(2, tr(L"&Paste values") + (dataCanPasteEntry() ? tr(L" of ") + datEntryName(gDatClip.dat, gDatClip.entry) : std::wstring()), L"Ctrl+V", dataCanPasteEntry());
    if (t->schema().name == "units" && !dataState().mod && !dataState().map())  // (a mod has no display and buttons to paste)
        item(5, tr(L"Paste &everything") + (dataCanPasteAll(u) ? tr(L" of ") + entryName("units", gDatClip.entry) : std::wstring()) + tr(L" (values, display, buttons)"), L"",
             dataCanPasteAll(u));
    separator();
    item(3, all.size() > 1 ? tr(L"&Reset ") + std::to_wstring(all.size()) + tr(L" entries to game values") : std::wstring(tr(L"&Reset to game values")), L"", changed);
    if (dataState().mod && all.size() == 1) item(8, tr(L"&Duplicate as new entry"), L"", dataCanAddEntry());
    if (all.size() == 1 && dataExtraEntry(u)) item(10, tr(L"Re&move entry"), L"", true);
    if (dataState().mod && all.size() == 1 && t->schema().name == "units") item(9, tr(L"&New unit\x2026"), L"", dataCanAddEntry());
    separator();
    {  // (the list's selected entries, when u is one of them)
        const std::vector<int> es = dataMenuEntries(u);
        bool pinned = true;
        for (int e : es) pinned &= dataPinned(dataState().datTab, e);
        const std::wstring n = es.size() > 1 ? L" " + std::to_wstring(es.size()) + tr(L" entries") : L"";
        item(4, pinned ? tr(L"Un&pin") + n : tr(L"&Pin") + n + tr(L" to the top"), L"", true);
        if (es.size() == 1 && pinned) {  // (a pinned entry: its place in the pinned entries)
            item(6, L"Move &up", L"", pinCanMove(dataPins(dataState().datTab), u, -1, dataState().shown));
            item(7, L"Move &down", L"", pinCanMove(dataPins(dataState().datTab), u, 1, dataState().shown));
        }
    }
    return m;
}
void dataEntryMenuPick(int u, int pick) {
    if (pick == 1) dataCopyEntry(u);
    else if (pick == 2) dataPasteEntry(u);
    else if (pick == 3) dataResetEntry(u);
    else if (pick == 4) dataTogglePins(u);
    else if (pick == 5) dataPasteAll(u);
    else if (pick == 9) dataOpenAdded(u), command(ID_GAMEMOD_NEWUNIT);  // (based on this one)
    else if (pick == 8) {
        if (const int e = dataAddEntry(u); e >= 0) dataOpenAdded(e), setMessage(tr(L"Added entry ") + std::to_wstring(e));
    }
    else if (pick == 10) {
        if (dataRemoveEntry(u)) dataOpenAdded(dataState().entry), setMessage(tr(L"Removed entry ") + std::to_wstring(u));
    }
    else if ((pick == 6 || pick == 7) && dataPinMoveSave(dataState().datTab, u, pick == 6 ? -1 : 1, dataState().shown)) dataRebuildList();
}

void shellShowHelp(const std::string& topic);  // (the host: the help window at a topic)
// The help page of a .dat's field ("units-dat#hit-points"; empty: the field has no help).
std::string dataFieldHelpTopic(const std::string& dat, const std::string& field) {
    const stardraft::HelpTopic t = stardraft::helpFieldTopic(dat, field);
    return t.anchor.empty() ? std::string() : t.page + "#" + t.anchor;
}

// A field's menu (the right button over a field of the form): copy, paste and reset its value, and the field's help.
MenuModel dataFieldMenuModel(const DatField& f) {
    MenuModel m;
    const DatTable* t = curTable();
    if (!t) return m;
    const int u = dataState().entry;
    const bool canPaste = gDatClip.field == f.index && gDatClip.fieldDat == t->schema().name && f.covers(u) && datFieldReadOnly(t->schema().name, f).empty();
    auto item = [&m](int id, const std::wstring& label, bool enabled) {
        MenuItem it;
        it.id = id, it.label = label, it.grayed = !enabled;
        m.push_back(std::move(it));
    };
    item(1, tr(L"&Copy ") + datLabel(f.name, false), f.covers(u));
    item(2, tr(L"&Paste ") + datLabel(f.name, false) + (canPaste ? L" (" + fieldValueText(f, gDatClip.fieldValue) + L")" : std::wstring()), canPaste);
    MenuItem sep;
    sep.kind = MenuItem::Kind::Separator;
    m.push_back(std::move(sep));
    item(3, L"&Reset to game value", f.covers(u) && t->changed(f, u));
    if (!dataFieldHelpTopic(t->schema().name, f.name).empty()) {
        MenuItem sep2;
        sep2.kind = MenuItem::Kind::Separator;
        m.push_back(std::move(sep2));
        item(4, tr(L"&Help for ") + datLabel(f.name, false), true);
    }
    return m;
}
void dataFieldMenuPick(const DatField& f, int pick) {
    DatTable* t = curTable();
    if (!t) return;
    const int u = dataState().entry;
    if (pick == 4) return shellShowHelp(dataFieldHelpTopic(t->schema().name, f.name));
    if (pick == 1) {
        gDatClip.field = f.index, gDatClip.fieldDat = t->schema().name, gDatClip.fieldValue = t->value(f, u), dataClipSource();
        setMessage(tr(L"Copied ") + datLabel(f.name, false) + L": " + fieldValueText(f, gDatClip.fieldValue));
    } else if (pick == 2) {
        if (!dataPasteValue(*t, f, u, gDatClip.fieldValue)) return setMessage(dataBadValueText(f, gDatClip.fieldValue));
        if (dataSaved()) setMessage(tr(L"Pasted ") + datLabel(f.name, false));
    } else if (pick == 3) {
        t->reset(f, u);
        if (dataSaved()) setMessage(tr(L"Reset ") + datLabel(f.name, false) + tr(L" to the game's value"));
    }
    dataPanesChanged();
}

// --- The entries' pictures ----------------------------------------------------------------------------------------------
// What picture an entry has; each program makes it from the game's art (the Windows program's unitPaletteBitmap, the
// SDL program's paletteBitmap).
struct DataPicture {
    enum Kind { None, Unit, IconFrame, Wireframe, Interface, Color } kind = None;
    int value = 0;  // the unit, or the command icon's frame, or the wireframe's (of the set that the Wireframes tab shows), or the entry of the Interface or Colors tab
};
// An entry's picture: units their command icon (or sprite); weapons, upgrades and tech their Icon field; orders their
// Highlight icon. The rest have none.
DataPicture dataEntryPicture(int tab, int e) {
    const DatTable* t = datTable(tab);
    if (!t) return {};
    const std::string& dat = t->schema().name;
    if (dat == "units" && dataState().map()) return {DataPicture::Unit, e};  // (the map's own unit types)
    if (dat == "units") {
        if (datReserved(dat, e)) return {};
        // (a mod: the icon that its field Command Icon names; the game's units have their own number there)
        if (const DatField* f = t->extended() ? t->field("Command Icon") : nullptr; f && f->covers(e) && (e >= 228 || int(t->value(*f, e)) != e))
            if (const uint32_t icon = t->value(*f, e); icon < uint32_t(dataIconCount())) return {DataPicture::IconFrame, int(icon)};
        return e < 228 ? DataPicture{DataPicture::Unit, e} : DataPicture{};
    }
    const char* field = dat == "orders" ? "Highlight" : (dat == "weapons" || dat == "upgrades" || dat == "techdata") ? "Icon" : nullptr;
    if (!field) return {};
    for (const auto& f : t->schema().fields)
        if (f.name == field && f.covers(e)) {
            const uint32_t frame = t->value(f, e);
            return frame < 0xFFFF ? DataPicture{DataPicture::IconFrame, int(frame)} : DataPicture{};
        }
    return {};
}
// The picture of entry `v` of a .dat ("icons": a command icon frame).
DataPicture dataRefPicture(const std::string& dat, uint32_t v) {
    if (DatSchema::find(dat) && (v >= uint32_t(datEntries(dat)) || datReserved(dat, int(v)))) return {};  // (it stands for "none")
    if (dat == "units") return datTable(datTabOf(dat)) ? dataEntryPicture(datTabOf(dat), int(v)) : DataPicture{DataPicture::Unit, int(v)};
    if (dat == "icons") return v < 0xFFFF ? DataPicture{DataPicture::IconFrame, int(v)} : DataPicture{};
    if (dat == "wireframes") return {DataPicture::Wireframe, int(v)};
    if (dat == "weapons" || dat == "upgrades" || dat == "techdata" || dat == "orders") return dataEntryPicture(datTabOf(dat), int(v));
    return {};
}
// A value's picture by its kind (a button's or a requirement's value: a .dat, "icons" or "buttons", a set: its unit's).
DataPicture dataArgPicture(const char* kind, int v) {
    if (!kind) return {};
    const std::string k = kind;
    if (k == "buttons") return buttonSetUnit(v) >= 0 ? DataPicture{DataPicture::Unit, buttonSetUnit(v)} : DataPicture{};
    if (k == "unitbuttons") return modUnitIsSet(v) ? DataPicture{} : DataPicture{DataPicture::Unit, v};
    return datHasIcons(k) ? dataRefPicture(k, uint32_t(v)) : DataPicture{};
}
void dataGoTo(const std::string& dat, int e);  // (the program's: the entry in its tab)
// The open button of a value's pick box: goes to entry `v` of `kind` (a .dat, "buttons" or "strings"); null: none.
std::function<void()> openEntry(const char* kind, int v) {
    if (!kind) return nullptr;
    const std::string k = kind;
    if (k == "unitbuttons") return [v] { dataGoTo("buttons", modUnitButtonSet(v)); };
    return [k, v] { dataGoTo(k, v); };
}
// Where the open button of a field's value goes: a tab's name (or "strings") and the entry there; -1: nowhere.
std::pair<std::string, int> dataFieldTarget(const DatField& f, uint32_t v) {
    const std::pair<std::string, int> none{"", -1};
    const std::string dat = fieldRefDat(f);
    if (dat.empty()) return none;
    if (dataState().map()) return datTable(datTabOf(dat)) && v < uint32_t(datEntries(dat)) && !datReserved(dat, int(v)) ? std::pair{dat, int(v)} : none;
    if (dat == "ranks") {  // (a title is a string)
        const int sid = UnitLooks::kRankString + int(v);
        return v && v < 256 && (dataState().project || dataExtras().strings.mod()) && sid <= dataExtras().strings.count() ? std::pair{std::string("strings"), sid} : none;
    }
    if (dat == "iscript") return dataState().mod && dataExtras().scripts.loaded() && dataExtras().scripts.text().has(int(v)) ? std::pair{dat, int(v)} : none;
    if (dat == "strings") return v && v <= uint32_t(dataExtras().strings.count()) && (dataState().project || dataExtras().strings.mod()) ? std::pair{dat, int(v)} : none;
    if (dat == "imagefiles") return !dataState().mod || dataTblFile(dat, v).empty() ? none : std::pair{dat, int(v)};  // (the Files page)
    if (dat == "portraitfiles") return none;
    v += fieldRefFrom(f);
    if (dat == "icons") return datTabOf(dat) >= 0 && dataArtOn() && v < uint32_t(dataIconCount()) ? std::pair{dat, int(v)} : none;
    if (dat != "wireframes" && ((!DatSchema::find(dat) && dat != "buttons") || v >= uint32_t(datEntries(dat)) || datReserved(dat, int(v)))) return none;
    return {dat, int(v)};
}
const std::vector<int>& dataScriptImagesOf(int id);  // (core/data_scripts.inc)
// A list row's picture: the Strings tab has none; a button set has its unit's.
DataPicture dataTabEntryPicture(int tab, int e) {
    if (tab == stringsTab()) return {};
    if (tab == iconsTab()) return {DataPicture::IconFrame, e};
    if (tab == wiresTab()) return {DataPicture::Wireframe, e};
    if (tab == interfaceTab()) return {DataPicture::Interface, e};
    if (tab == colorsTab()) return {DataPicture::Color, e};
    if (tab == scriptsTab()) return dataScriptImagesOf(e).empty() ? DataPicture{} : dataEntryPicture(datTabOf("images"), dataScriptImagesOf(e)[0]);
    if (tab == buttonsTab()) return buttonSetUnit(e) >= 0 ? dataEntryPicture(datTabOf("units"), buttonSetUnit(e)) : DataPicture{};
    return dataEntryPicture(tab, e);
}
