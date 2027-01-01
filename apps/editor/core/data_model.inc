// The Data workspace's model (portable, core.inc): the open tab and entry, the .dat tables with the project's edits, the
// extras (stat_txt.tbl's strings, the button sets, the requirements, the units' display) and their files, what each tab
// lists, the fields' notes, the dropdowns' values, the references to an entry, and the saves and undo steps of a value's
// change. Each program keeps one of each (dataState, dataExtras): the Windows program's are gData and gExtras (main.cpp,
// data_extras.inc), the SDL program's are in sdl_data.inc. The windows, the pictures and the menus stay the programs'.

// The workspace's state (the Windows program's DataView adds its windows).
struct DataModel {
    int datTab = 0;  // index into DatSchema::all(); units is 0
    std::vector<std::unique_ptr<DatTable>> tables;  // one per DatSchema::all(), in that order
    std::vector<int> tabEntry;                      // the entry each tab last had open
    const EudProject* project = nullptr;
    stardraft::GameMod* mod = nullptr;  // in place of a project: a game mod's own .dat files (File > Mod)
    const Editor* mapEd = nullptr;  // in place of both: a Cosmonarchy map, whose changes are in one of its triggers (core/data_map.inc)
    const Editor* map() const;      // the same, while its tab is the active one; else null (its editor can be gone with its tab)
    std::vector<std::string> notLoaded;  // a mod's file that did not open, by tab: why ("" for the others)
    int entry = 0;
    std::set<int> picked;  // the entries selected in the list (Ctrl and Shift add more); the Table view shows them when 2 or more
    int pickAnchor = -1;   // the row Shift selects from (data_list.inc: dataListPick)
    bool table = false;    // the Table view shows in place of the entry's form (.dat tabs only)
    std::vector<int> shown;  // entries in the list
    int listScroll = 0, formScroll = 0;  // (the form's height, click areas and section places are its view's)
    int edits = 0;      // goes up with each change (the references follow the values)
    int editing = -1;   // field whose value box holds the number entry
    DataEditHistory history;  // undo: each saved change is a step (core/data_edits.inc)
};

// The tables that are not .dat files: the strings, the button sets, the requirements and the units' display, each the
// game's with the project's edits (the Windows program's DataExtras adds the Strings tab's edit box).
struct DataExtrasModel {
    std::array<std::vector<RequirementList>, size_t(Requirements::kKinds)> fireLists;  // a mod's lists of its .fgp file, when they count
    StatTxt strings;
    StatTxt stringsAll;     // a mod with a language selected: the texts for all languages
    bool stringsLoaded = false;
    Requirements reqs;
    ButtonSets buttons;
    UnitLooks looks;
    std::string saved[6];   // the edits text as last saved: strings, buttons, requirements, unit display, animation scripts, overlay positions
    bool unsaved[6] = {};     // its last save failed: the next change tries it again
    bool loadFailed[6] = {};  // the project's file did not load: it is not saved over or removed
    int button = 0;         // the selected button of the open set
    int textFor = -1;       // the string the edit box shows
    bool textDirty = false;
    bool rawText = false;   // the edit box shows the whole string: a button's hotkey and type characters too
    std::string modWhy;     // a mod's button sets did not open: why (the Buttons tab says it)
    std::string textWhy;    // the same for its texts (the Strings tab)
    bool textXml = false;   // the mod has its texts in a stat_txt.xml, not a .json
    stardraft::iscript::ModScripts scripts;  // a mod's animation scripts (data_scripts.inc)
    std::string scriptsWhy;
    // The overlay files that changed here, and what the mod has of them (empty: the game's shows; data_overlays.inc). The files of data_interface.inc too.
    std::map<std::string, Bytes> overlays, overlaysStored;
};
enum { kExtraStrings, kExtraButtons, kExtraReqs, kExtraLooks, kExtraScripts, kExtraOverlays, kExtraKinds };  // (the last two: a mod's only)

// The program's state (the Windows program's gData and gExtras).
DataModel& dataState();
DataExtrasModel& dataExtras();
bool extrasLoadFailed();

DatTable* datTable(int tab) { return tab >= 0 && tab < int(dataState().tables.size()) ? dataState().tables[size_t(tab)].get() : nullptr; }

int stringsTab();
int buttonsTab();
int scriptsTab();
int iconsTab();
int dataIconCount();  // (core/data_art.inc, and these)
const std::set<int>& dataIconsChanged();
std::wstring dataIconName(int icon);
int dataIconCopy(int from, std::wstring& why);
bool dataArtOn();
int wiresTab();
int dataWireCount();  // (core/data_wires.inc, and these)
const std::set<int>& dataWiresChanged();
int dataWiresChangedCount();
std::wstring dataWireName(int frame);
void dataWireCopy(int from);
int interfaceTab();
int colorsTab();
int dataInterfaceCount();  // (core/data_interface.inc, and these)
int dataInterfaceChangedCount();
bool dataInterfaceEntryChanged(int entry);
std::wstring dataInterfaceName(int entry);
void dataInterfaceChangedFiles();
int dataColorCount();
const stardraft::PlayerColors& dataColors();
std::wstring dataColorName(int color);

DatTable* curTable() { return datTable(dataState().datTab); }

int datTabOf(const std::string& dat) {
    const auto& all = DatSchema::all();
    if (dat == "strings") return stringsTab();
    if (dat == "buttons") return buttonsTab();
    if (dat == "iscript") return dataState().mod ? scriptsTab() : -1;
    if (dat == "icons") return dataState().mod ? iconsTab() : -1;
    if (dat == "wireframes") return dataState().mod ? wiresTab() : -1;
    if (dat == "interface") return dataState().mod ? interfaceTab() : -1;
    if (dat == "colors") return dataState().mod ? colorsTab() : -1;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == dat) return int(i);
    return -1;
}

const DatField* curField(int index) {
    const DatTable* t = curTable();
    if (!t) return nullptr;
    for (const auto& f : t->schema().fields)
        if (f.index == index) return &f;
    return nullptr;
}

int datTabCount() { return int(DatSchema::all().size()); }
int stringsTab() { return datTabCount(); }
int buttonsTab() { return datTabCount() + 1; }
int scriptsTab() { return datTabCount() + 2; }  // (a mod's only: core/data_scripts.inc)
int iconsTab() { return datTabCount() + 3; }    // (a mod's only: the command icons, core/data_art.inc)
int wiresTab() { return datTabCount() + 4; }    // (a mod's only: the wireframes, core/data_wires.inc)
int interfaceTab() { return datTabCount() + 5; }  // (a mod's only: the cursors and the resource icons, core/data_interface.inc)
int colorsTab() { return datTabCount() + 6; }   // (a mod's only: the player colors)
int dataTabCount() { return datTabCount() + (dataState().mod ? 7 : 2); }
bool extraTab(int tab) { return tab >= datTabCount(); }
// The tabs from left to right, in groups. A mod's are by purpose (SCR-381): the rules, the look, the sounds and texts, the game's own parts.
std::vector<std::vector<int>> dataTabGroups() {
    std::vector<std::vector<int>> out(1);
    if (dataState().map()) return {{datTabOf("units"), datTabOf("weapons"), datTabOf("flingy")}};  // (the tables that table_edit changes)
    if (!dataState().mod) {
        for (int i = 0; i < dataTabCount(); ++i) out[0].push_back(i);
        return out;
    }
    static const std::vector<std::vector<const char*>> names = {{"units", "weapons", "upgrades", "techdata", "orders", "buttons"},
                                                                {"images", "sprites", "flingy", "iscript", "icons", "wireframes", "portdata"},
                                                                {"sfxdata", "strings"},
                                                                {"interface", "colors"}};
    out.clear();
    for (const auto& group : names) {
        out.emplace_back();
        for (const char* n : group) out.back().push_back(datTabOf(n));
    }
    return out;
}

fs::path extrasFile(const EudProject& pr, int k) {
    static const char* names[] = {"strings.json", "buttons.json", "requirements.json", "unit_display.json"};
    return pr.folder() / "dat" / names[k];
}
// (A mod: the button sets as its file, which the undo steps keep; its requirements are in its .dat files.)
std::string extrasText(int k) {
    if (dataState().mod) {
        if (k == kExtraScripts) return dataExtras().scripts.text().text();
        if (k == kExtraOverlays) {  // for each file: its name, a 0, the size of its bytes, a 0, the bytes
            std::string s;
            for (const auto& [name, b] : dataExtras().overlays) s += name + '\0' + std::to_string(b.size()) + '\0' + std::string(b.begin(), b.end());
            return s;
        }
        if (k == kExtraStrings) return dataExtras().strings.mod() ? dataExtras().strings.editsText() : std::string();
        if (k != kExtraButtons || !dataExtras().buttons.mod()) return {};
        const Bytes b = dataExtras().buttons.modFile();
        return std::string(b.begin(), b.end());
    }
    if (k >= kExtraScripts) return {};
    return k == kExtraStrings ? dataExtras().strings.editsText()
           : k == kExtraButtons ? dataExtras().buttons.editsText()
           : k == kExtraLooks   ? dataExtras().looks.editsText()
                                : dataExtras().reqs.editsText();
}
bool setExtrasText(int k, const std::string& text, std::string& err) {
    if (k == kExtraScripts) return dataExtras().scripts.loaded() && (dataExtras().scripts.text().set(text), true);
    if (k == kExtraOverlays) {  // (a file that the text does not have was not changed yet then: it stays)
        for (size_t at = 0; at < text.size();) {
            const size_t name = text.find('\0', at), size = name == std::string::npos ? name : text.find('\0', name + 1);
            if (size == std::string::npos) break;
            const size_t n = std::min(text.size() - size - 1, size_t(std::strtoul(text.c_str() + name + 1, nullptr, 10)));
            dataExtras().overlays[text.substr(at, name - at)] = Bytes(text.begin() + std::ptrdiff_t(size + 1), text.begin() + std::ptrdiff_t(size + 1 + n));
            at = size + 1 + n;
        }
        return true;
    }
    if (dataState().mod && k == kExtraStrings) return !dataExtras().strings.mod() || (dataExtras().strings.setEditsText(text, err), true);
    if (dataState().mod) return k != kExtraButtons || dataExtras().buttons.setModFile(Bytes(text.begin(), text.end()), err);
    return k == kExtraStrings ? dataExtras().strings.setEditsText(text, err)
           : k == kExtraButtons ? dataExtras().buttons.setEditsText(text, err)
           : k == kExtraLooks   ? dataExtras().looks.setEditsText(text, err)
                                : dataExtras().reqs.setEditsText(text, err);
}
bool extrasSaveFile(int k, const fs::path& f, std::string& err) {
    if (dataExtras().loadFailed[k]) return err = f.string() + " did not load: not saved, so nothing in it is lost", false;
    return k == kExtraStrings ? dataExtras().strings.saveEdits(f, err)
           : k == kExtraButtons ? dataExtras().buttons.saveEdits(f, err)
           : k == kExtraLooks   ? dataExtras().looks.saveEdits(f, err)
                                : dataExtras().reqs.saveEdits(f, err);
}

// The open project's file of an extra, or the mod's buttons.dat.
bool extrasStore(int k, std::string& err) {
    DataModel& d = dataState();
    if (d.mod) {
        bool overlays = true;
        if (k == kExtraOverlays) {
            const stardraft::ModFolderFiles files(shellState().data, d.mod->folder());
            auto& stored = dataExtras().overlaysStored;
            std::vector<std::pair<std::string, Bytes>> all;
            for (const auto& [name, b] : dataExtras().overlays) {
                const auto was = stored.find(name);  // (none: a step back to a file that is not here any more)
                if (was == stored.end() || was->second != b) all.emplace_back(name, b);
            }
            overlays = files.change(all, err);  // (all or none: a picture has a file for each size)
            for (auto& [name, b] : all)
                if (overlays) stored[name] = std::move(b);
                else stored.erase(name);
            dataInterfaceChangedFiles();
        }
        if (k == kExtraOverlays ? overlays : k == kExtraScripts ? dataExtras().scripts.save(err)
            : k == kExtraStrings ? !dataExtras().strings.mod() || d.mod->saveTexts(dataExtras().strings, err, &shellState().data)
                               : k != kExtraButtons || d.mod->saveButtons(dataExtras().buttons, err))
            return true;
        shellErrorBox(trMessage(err), tr(L"Could not save the mod"));
        return false;
    }
    return !d.project || k >= kExtraScripts || extrasSaveFile(k, extrasFile(*d.project, k), err);
}

// A mod's requirement lists as its tables have them now (after they loaded, an Undo or a new entry).
void modRequirementsRead() {
    if (!dataState().mod) return;
    Requirements& r = dataExtras().reqs;
    if (!r.mod()) r.startMod();
    stardraft::Firegraft fire;  // (classic files: the ones of a .fgp file)
    std::string why;
    const bool other = dataState().mod->firegraftCounts(), read = other && dataState().mod->loadFiregraft(fire, why);
    if (!why.empty()) shellLogLine(trMessage(why));
    for (int k = 0; k < Requirements::kKinds; ++k) {
        const DatTable* t = datTable(datTabOf(Requirements::kind(k).dat));
        std::vector<RequirementList> lists;
        std::string err;
        if (t && !t->requirementLists(k, lists, err)) shellLogLine(trMessage(err)), lists.clear();
        if (t && other && !t->extended()) {
            const int n = int(lists.size());
            lists.clear();
            if (read && !fire.requirementLists(k, n, lists, err)) shellLogLine(trMessage(err)), lists.clear();
        }
        dataExtras().fireLists[size_t(k)] = other ? lists : std::vector<RequirementList>{};
        r.setModLists(k, std::move(lists));
    }
}
void modButtonsLoad() {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    x.modWhy.clear();
    if (const fs::path f = d.mod->firegraftFile(); d.mod->firegraftCounts() && !d.mod->has("arr", "buttons.dat"))
        x.modWhy = narrow(tr(L"Could not read the mod buttons: ") + f.wstring());
    else if (!d.mod->loadButtons(x.buttons, x.modWhy)) shellLogLine(widen(x.modWhy));
    x.saved[kExtraButtons] = extrasText(kExtraButtons);
}
void modScriptsLoad() {
    DataExtrasModel& x = dataExtras();
    x.scriptsWhy.clear();
    if (!x.scripts.load(*dataState().mod, shellState().data, x.scriptsWhy)) shellLogLine(tr(L"Could not read the mod IScripts: ") + widen(x.scriptsWhy));
    x.saved[kExtraScripts] = extrasText(kExtraScripts), x.unsaved[kExtraScripts] = false;
}
std::string modLanguageOf(const fs::path& folder);  // (views_mod_language.inc)
// A mod's texts in the language that its tab shows.
bool modTextsLoad() {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    const std::string language = modLanguageOf(d.mod->folder());
    StatTxt texts, all;
    x.textWhy.clear();
    if (!d.mod->loadTexts(texts, shellState().data, x.textWhy, language, language.empty() ? nullptr : &all)) return false;
    x.textXml = d.mod->textFile(language).extension() == ".xml";
    x.strings = std::move(texts), x.stringsAll = std::move(all), x.stringsLoaded = false;  // (a project reads the game's again)
    return true;
}
// The text for all languages of string `i`, when the selected language has another one.
std::optional<std::string> modTextOfAll(int i) {
    const DataExtrasModel& x = dataExtras();
    if (!dataState().mod || !x.strings.mod() || modLanguageOf(dataState().mod->folder()).empty() || i < 0 || i >= x.strings.count()) return std::nullopt;
    const int at = x.stringsAll.find(x.strings.key(i));
    if (at < 0 || x.stringsAll.text(at) == x.strings.text(i)) return std::nullopt;
    return x.stringsAll.text(at);
}
void modExtrasLoad() {
    DataExtrasModel& x = dataExtras();
    modRequirementsRead();
    if (!modTextsLoad()) shellLogLine(widen(x.textWhy));
    x.saved[kExtraStrings] = extrasText(kExtraStrings);
    modButtonsLoad();
    modScriptsLoad();
}

// The project's strings, button sets and requirements: the game's, plus the project's edits.
void extrasLoad(const EudProject* pr) {
    std::string err;
    if (const Editor* map = dataState().map()) {  // (the mod's texts: its stat.txt has all of them, and its stat_txt.tbl is an old copy)
        Bytes lines;
        if (map->gameData().readFile("rez\\stat.txt", lines, err)) dataExtras().strings.loadLines(lines);
        else dataExtras().strings.load(map->gameData(), err);
        dataExtras().stringsLoaded = false;
    } else if (!dataExtras().stringsLoaded) dataExtras().stringsLoaded = dataExtras().strings.load(shellState().data, err);
    dataExtras().strings.setEdits({});
    dataExtras().reqs = Requirements();
    dataExtras().buttons = ButtonSets();
    dataExtras().looks = UnitLooks();
    dataExtras().scripts = {};
    dataExtras().overlays.clear(), dataExtras().overlaysStored.clear();
    dataExtras().button = 0, dataExtras().textFor = -1;
    for (int k = 0; k < kExtraKinds; ++k) {
        dataExtras().saved[k].clear();
        dataExtras().loadFailed[k] = false;
        if (!pr || k >= kExtraScripts) continue;
        const fs::path f = extrasFile(*pr, k);
        const bool ok = k == kExtraStrings ? dataExtras().strings.loadEdits(f, err)
                        : k == kExtraButtons ? dataExtras().buttons.loadEdits(f, err)
                        : k == kExtraLooks   ? dataExtras().looks.loadEdits(f, err)
                                             : dataExtras().reqs.loadEdits(f, err);
        dataExtras().loadFailed[k] = !ok;
        if (!ok) shellErrorBox(trMessage(err), tr(L"Could not read ") + f.filename().wstring()), err.clear();
        dataExtras().saved[k] = extrasText(k);
    }
}

// The stat_txt.tbl string (1-based) that names an entry in the game: a unit's (its id + 1), or the Label of a weapon,
// upgrade, technology or order; 0 for none (the other .dat files have no name in the game).
int datValue(const std::string& dat, const std::string& name, int e, int fallback = 0);
std::wstring statString(int id);
int entryNameString(const std::string& dat, int e) {
    if (dat == "units" && e >= 228 && dataState().mod) return dataExtras().strings.find("FIRST_UNIT_STRING-" + std::to_string(e)) + 1;
    if (dat == "units") return e >= 0 && e < 228 ? e + 1 : 0;
    if (dat == "weapons" || dat == "upgrades" || dat == "techdata" || dat == "orders") return datValue(dat, "Label", e, 0);
    return 0;
}

// The entries of a .dat: the open table's (a mod's extended file has more than the game's), else the game's.
int dataMapEntries(const std::string& dat);  // (core/data_map.inc)
int datEntries(const std::string& dat) {
    if (const DatTable* t = datTable(datTabOf(dat))) return t->schema().entries;
    if (dataState().map()) return dataMapEntries(dat);
    if (dat == "buttons") return dataExtras().buttons.count();
    const DatSchema* sc = DatSchema::find(dat);
    return sc ? sc->entries : 0;
}
// An entry of an extended file that stands for "none" (weapon 130).
bool datReserved(const std::string& dat, int e) {
    if (dataState().map()) return dat == "weapons" && e == 130;  // (the mod's number for "none")
    const DatTable* t = datTable(datTabOf(dat));
    const auto [first, count] = t ? t->reserved() : std::pair<int, int>{0, 0};
    return e >= first && e < first + count;
}
// A number that points at an entry (a weapon that is there, a subunit), and not at none.
bool datThere(const std::string& dat, int e) { return e >= 0 && e < datEntries(dat) && !datReserved(dat, e); }
// The name of an entry that the game does not have (an extended file's): the text of its Label, else "Extra entry".
std::wstring sfxPath(int sfx);  // (data_pictures.inc)
std::wstring dataMapEntryName(const std::string& dat, int e);
std::wstring datEntryName(const std::string& dat, int e) {
    if (dataState().map()) return dataMapEntryName(dat, e);
    const DatTable* t = datTable(datTabOf(dat));
    if (!t || !t->extended()) return entryName(dat, e);
    if (datReserved(dat, e)) return tr(L"Reserved");
    const int game = DatSchema::find(dat)->entries;
    if (dat == "portdata") {  // (the idle portraits, then the talking ones)
        const int half = t->schema().entries / 2, k = e < half ? e : e - half;
        return k < game / 2 ? entryName(dat, e < half ? k : k + game / 2) : tr(L"Extra entry");
    }
    if (e < game) return entryName(dat, e);
    if (dat == "sfxdata")  // (as the game's sounds: the file)
        if (const std::wstring file = sfxPath(e); !file.empty()) return file;
    const std::wstring label = statString(entryNameString(dat, e));
    return label.empty() ? tr(L"Extra entry") : label;
}

// Name of entry `v` of the .dat a reference points into: "None" past the last entry.
std::wstring refName(const std::string& dat, uint32_t v) {
    if (DatSchema::find(dat) && (v >= uint32_t(datEntries(dat)) || datReserved(dat, int(v)))) return L"None";
    return datEntryName(dat, int(v));
}

bool datHasIcons(const std::string& dat) { return dat == "units" || dat == "icons" || dat == "weapons" || dat == "upgrades" || dat == "techdata" || dat == "orders"; }

#include "data_map.inc"  // a Cosmonarchy map's tables (dataMapLoad, dataMapSave)

// The game's tables, each with the project's edits on top (dat/<name>.dat). A game table that does not load is null;
// err gets the first such error. No message box: this can run from a paint.
std::vector<std::unique_ptr<DatTable>> loadDatTables(const EudProject& pr, std::string& err) {
    std::vector<std::unique_ptr<DatTable>> out;
    std::string first;
    for (const auto& sc : DatSchema::all()) {
        auto t = std::make_unique<DatTable>();
        if (!t->load(shellState().data, sc, err)) {
            shellLogError(trMessage(err));
            setMessage(trMessage(err));
            if (first.empty()) first = err;
            t.reset();
        } else if (!t->loadEdits(pr.datFile(sc.name), err)) {
            shellErrorBox(trMessage(err), tr(L"Could not read the project's ") + widen(sc.name) + L".dat");
            err.clear();
        }
        out.push_back(std::move(t));
    }
    err = first;
    return out;
}

// The same for a game mod: its own files. One that does not open has no table (its tab says why, and
// nothing writes the file).
bool dataSoundsLoad(const stardraft::GameMod& mod, DatTable& t, std::string& err);  // (data_sounds.inc, and these)
bool dataSoundsSave(const DatTable& t, std::string& err);
void dataSoundsTidy(DatTable& t);
std::vector<std::unique_ptr<DatTable>> loadModTables(stardraft::GameMod& mod, std::vector<std::string>& notLoaded) {
    std::vector<std::unique_ptr<DatTable>> out;
    for (const auto& sc : DatSchema::all()) {
        auto t = std::make_unique<DatTable>();
        std::string err;
        if (!t->load(shellState().data, sc, err) || !(sc.name == "sfxdata" ? dataSoundsLoad(mod, *t, err) : mod.loadTable(*t, err))) {
            shellLogLine(trMessage(err));  // (its tab says it too)
            t.reset();
        }
        notLoaded.push_back(t ? "" : err);
        out.push_back(std::move(t));
    }
    return out;
}

// The entries that a mod's values can point at: an extended file has more than the game's (DatSchema::badValue). A mod
// with its own iscript.bin can have any script.
void dataRefCountsChanged() {
    const DataModel& d = dataState();
    if (!d.mod) return;
    std::map<std::string, int> counts;
    for (const auto& t : d.tables)
        if (t) counts[t->schema().name] = t->schema().entries;
    if (dataExtras().scripts.loaded()) counts["iscript"] = dataExtras().scripts.text().freeId();
    else if (d.mod->has("scripts", "iscript.bin")) counts["iscript"] = 0;
    for (const auto& t : d.tables)
        if (t) t->setRefCounts(counts);
}

// Loads (or reloads, for another project) the tables: the game's .dat files plus the project's edits.
// A project file of the open tables or extras did not load: nothing is saved over it. Build reads the files again
// (writeDatEdits), and when they load then, the workspace loads them too.
bool dataLoadFailed() {
    for (const auto& t : dataState().tables)
        if (t && t->editsFailed()) return true;
    return extrasLoadFailed();
}

std::string dataTabName(int tab) {
    return tab == stringsTab() ? "strings" : tab == buttonsTab() ? "buttons" : tab == scriptsTab() ? "iscript" : tab == iconsTab() ? "icons" : tab == wiresTab() ? "wireframes" : tab == interfaceTab() ? "interface" : tab == colorsTab() ? "colors" : tab >= 0 && tab < datTabCount() ? DatSchema::all()[size_t(tab)].name : "";
}

void dataLoadForProject();
// The plugin aice came or went: the mod's scripts are in another file now, and the undo steps of the one before are gone.
void dataModPluginsChanged() {
    DataModel& d = dataState();
    if (!d.mod || d.mod != activeGameMod()) return;
    modScriptsLoad();
    for (auto* steps : {&d.history.undo, &d.history.redo}) std::erase_if(*steps, [](const DataEditStep& s) { return s.extra == kExtraScripts + 1; });
    dataRefCountsChanged();
    ++d.edits;
}
int tabEntries(int tab);
// The sounds of the language that is selected now. (A list that cannot be read: its tab says why.)
void dataSoundsLanguage() {
    DataModel& d = dataState();
    const int tab = datTabOf("sfxdata");
    if (tab < 0 || size_t(tab) >= d.tables.size()) return;
    auto t = std::make_unique<DatTable>();
    std::string err;
    if (!t->load(shellState().data, *DatSchema::find("sfxdata"), err) || !dataSoundsLoad(*d.mod, *t, err)) shellLogLine(trMessage(err)), t.reset();
    d.notLoaded[size_t(tab)] = t ? "" : err;
    d.tables[size_t(tab)] = std::move(t);
    d.history.tableSaved(tab, d.tables[size_t(tab)] ? d.tables[size_t(tab)]->bytes() : Bytes{});
    for (auto* steps : {&d.history.undo, &d.history.redo}) std::erase_if(*steps, [&](const DataEditStep& s) { return s.tab == tab && !s.extra; });
    if (d.datTab == tab) d.entry = std::clamp(d.entry, 0, std::max(0, tabEntries(tab) - 1));
    dataRefCountsChanged();
}
// Another language is selected for the mod in front: its texts and sounds, and no step back to the ones before. False: they cannot be read.
bool dataModLanguageChanged(std::string& why) {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    if (!d.mod || d.mod != activeGameMod()) return true;  // (they are read when the workspace opens)
    const bool ok = modTextsLoad();
    if (!ok) why = x.textWhy;
    x.saved[kExtraStrings] = extrasText(kExtraStrings), x.unsaved[kExtraStrings] = false, x.textFor = -1, x.textDirty = false;
    // (a table's step is the whole table, and an added unit is a step with its name: the steps past the last text go with it)
    for (auto* steps : {&d.history.undo, &d.history.redo}) {
        const auto text = std::find_if(steps->rbegin(), steps->rend(), [](const DataEditStep& s) { return s.extra == kExtraStrings + 1; });
        if (text == steps->rend()) continue;
        auto end = text.base();
        while (end != steps->end() && end->group == text->group) ++end;
        steps->erase(steps->begin(), end);
    }
    if (const int last = tabEntries(d.datTab) - 1; extraTab(d.datTab) && d.entry > last) d.entry = std::max(0, last);
    dataSoundsLanguage();
    ++d.edits;
    return ok;
}
void dataLoadForProject() {
    const EudProject* pr = activeProject();
    stardraft::GameMod* mod = activeGameMod();
    if (dataMapLoad()) return;
    if (pr == dataState().project && mod == dataState().mod && (!dataState().tables.empty() || (!pr && !mod))) return;
    const std::string shown = dataTabName(dataState().datTab);  // (the tab stays; a mod has other ones)
    dataState().mod = mod;
    dataState().notLoaded.clear();
    dataState().datTab = std::max(0, datTabOf(shown));
    dataState().entry = 0, dataState().listScroll = dataState().formScroll = 0;
    dataState().picked.clear(), dataState().pickAnchor = -1;  // (another project: none of its entries is selected)
    dataState().project = pr;
    dataState().tables.clear();
    dataState().tabEntry.assign(size_t(dataTabCount()), 0);
    extrasLoad(pr);
    if (!pr && !mod) return;
    std::string err;
    dataState().tables = pr ? loadDatTables(*pr, err) : loadModTables(*mod, dataState().notLoaded);
    dataRefCountsChanged();
    if (mod) modExtrasLoad(), dataRefCountsChanged();  // (again: the mod's scripts)
    dataState().history.reset(dataState().tables);
    ++dataState().edits;  // other tables: the caches keyed on the edit count (sprites, pictures, references) read them again
}

// Another file is in the mod (its Files page): the mod's tables, texts and scripts are read again, and the open entry stays.
void dataReloadMod() {
    DataModel& d = dataState();
    if (!d.mod || d.mod != activeGameMod()) return;
    const std::vector<int> entries = d.tabEntry;
    const int tab = d.datTab, entry = d.entry;
    d.tables.clear();
    dataLoadForProject();
    if (d.tabEntry.size() == entries.size() && d.datTab == tab)
        for (int t = 0; t < int(entries.size()); ++t)
            if (entries[size_t(t)] < tabEntries(t)) d.tabEntry[size_t(t)] = entries[size_t(t)];
    if (d.datTab == tab && entry < tabEntries(tab)) d.entry = entry;
}

// A tab with this project closed: the workspace drops its tables and undo steps, so a project opened later at the same
// address loads its own files (and no edit of the closed project is saved into them).
void dataForgetProject(const EudProject* pr) {
    if (pr && dataState().project == pr) dataState().project = nullptr, dataState().tables.clear(), dataState().history.clear();
}

void dataForgetMod(const stardraft::GameMod* mod) {
    if (mod && dataState().mod == mod) dataState().mod = nullptr, dataState().tables.clear(), dataState().notLoaded.clear(), dataState().history.clear();
}

std::wstring tabTitle(int tab) {
    if (tab == stringsTab()) return L"Strings";
    if (tab == buttonsTab()) return L"Buttons";
    if (tab == scriptsTab()) return L"IScript";
    if (tab == iconsTab()) return L"Icons";
    if (tab == wiresTab()) return L"Wireframes";
    if (tab == interfaceTab()) return L"Interface";
    if (tab == colorsTab()) return L"Colors";
    return tab >= 0 && tab < datTabCount() ? datTitle(DatSchema::all()[size_t(tab)].name) : L"";
}
// A tab's icon (the Data group of the UI icons).
UiIcon datIcon(const std::string& dat) {
    static const std::map<std::string, UiIcon> icons = {
        {"units", UiIcon::DatUnits},     {"weapons", UiIcon::DatWeapons}, {"flingy", UiIcon::DatFlingy},   {"sprites", UiIcon::DatSprites},
        {"images", UiIcon::DatImages},   {"upgrades", UiIcon::DatUpgrades}, {"techdata", UiIcon::DatTech}, {"orders", UiIcon::DatOrders},
        {"sfxdata", UiIcon::DatSfx},     {"portdata", UiIcon::DatPortraits}, {"strings", UiIcon::DatStrings}, {"buttons", UiIcon::DatButtons}};
    const auto it = icons.find(dat);
    return it != icons.end() ? it->second : UiIcon::Data;
}
UiIcon tabIcon(int tab) {
    if (tab == stringsTab()) return UiIcon::DatStrings;
    if (tab == buttonsTab()) return UiIcon::DatButtons;
    if (tab == iconsTab()) return UiIcon::DatIcons;
    if (tab == wiresTab()) return UiIcon::DatWireframes;
    if (tab == interfaceTab()) return UiIcon::Select;
    if (tab == colorsTab()) return UiIcon::DatColors;
    if (tab == scriptsTab()) return UiIcon::Timeline;
    return tab >= 0 && tab < datTabCount() ? datIcon(DatSchema::all()[size_t(tab)].name) : UiIcon::Data;
}
bool dataScriptsOn();  // (core/data_scripts.inc, and these)
const std::set<int>& dataScriptsChanged();
std::wstring dataScriptName(int id);
// Entries of a tab. Strings count from 1, as the game's references to them do (0 is none).
int tabEntries(int tab) {
    if (tab == stringsTab()) return dataState().mod && !dataExtras().strings.mod() ? 0 : dataExtras().strings.count() + 1;
    if (tab == buttonsTab()) return dataState().mod && !dataExtras().modWhy.empty() ? 0 : dataExtras().buttons.count();
    if (tab == scriptsTab()) return dataScriptsOn() ? dataExtras().scripts.text().freeId() : 0;  // (some numbers have no script: dataListShown leaves them out)
    if (tab == iconsTab()) return dataArtOn() ? dataIconCount() : 0;
    if (tab == wiresTab()) return dataArtOn() ? dataWireCount() : 0;
    if (tab == interfaceTab()) return dataArtOn() ? dataInterfaceCount() : 0;
    if (tab == colorsTab()) return dataColorCount();
    return tab >= 0 && tab < datTabCount() ? datEntries(DatSchema::all()[size_t(tab)].name) : 0;
}
int tabFirstEntry(int tab) { return tab == stringsTab() ? 1 : 0; }
int tabChangedCount(int tab) {
    if (tab == stringsTab()) return dataExtras().strings.changedCount();
    if (tab == buttonsTab()) return dataExtras().buttons.changedCount();
    if (tab == scriptsTab()) return int(dataScriptsChanged().size());
    if (tab == iconsTab()) return int(dataIconsChanged().size());
    if (tab == wiresTab()) return dataArtOn() ? dataWiresChangedCount() : 0;
    if (tab == interfaceTab()) return dataInterfaceChangedCount();
    if (tab == colorsTab()) {
        int n = 0;
        for (int c = dataColorCount() - 1; c >= 0; --c) n += dataColors().changed(c);
        return n;
    }
    const DatTable* t = datTable(tab);
    int n = t ? t->changedCount() : 0;
    if (t)
        for (const auto& [unit, name] : gDataMap.unitNames) n += dataMapRenamed(t->schema().name, unit) && !t->entryChanged(unit);
    return n;
}

// The string's text for a list, the button prefix and the control bytes left out (core views_data_strings.inc).
std::wstring statString(int id) {  // stat_txt.tbl string `id` (1-based), as the project has it
    return id >= 1 && id <= dataExtras().strings.count() ? stringLine(dataExtras().strings.text(id - 1)) : L"";
}
std::wstring projectUnitName(int u) {  // a unit's name string (u + 1) when the project changed it, else ""
    const DataModel& d = dataState();
    if ((!d.project && !d.mod) || d.project != activeProject() || d.mod != activeGameMod()) return L"";  // (the texts of another tab)
    const int s = entryNameString("units", u);
    return s > 0 && s <= dataExtras().strings.count() && dataExtras().strings.changed(s - 1) ? statString(s) : L"";
}

// A set's name (views_data_buttons.inc: the units' sets, the others by the button that opens them).
std::wstring modButtonSetName(int s);
std::wstring buttonSetName(int s) { return dataState().mod ? modButtonSetName(s) : buttonSetNameFrom(dataExtras().buttons, s, statString); }

// --- A mod's button sets: units.dat's Button Set says which set a unit has, and several units can have one -------------
// The set of a unit (a classic units.dat: Samase's default one).
int modUnitButtonSet(int u) {
    if (u < 0) return 0;
    if (const DatTable* t = datTable(datTabOf("units")); t && t->extended())
        if (const DatField* f = t->field("Button Set")) return f->covers(u) ? int(t->value(*f, u)) : 0;
    static const std::vector<uint32_t> game = DatTable::extendedDefault("units", 0x44);
    return u < int(game.size()) ? int(game[size_t(u)]) : 0;
}
int modUnitCount() { return std::max(datEntries("units"), int(DatTable::extendedDefault("units", 0x44).size())); }
bool modUnitIsSet(int u) { return u >= 228 && u < 261; }  // (a unit's number that only stands for a button set)
// The first unit that has the set (-1: none), and the names of all sets.
struct ModSetNames {
    int at = -1;  // the edit count that they are of
    const stardraft::GameMod* mod = nullptr;
    std::vector<std::wstring> name;
    std::vector<int> unit;
};
const ModSetNames& modSetNames() {
    static ModSetNames n;
    const ButtonSets& sets = dataExtras().buttons;
    if (n.at == dataState().edits && n.mod == dataState().mod && int(n.name.size()) == sets.count()) return n;
    n.at = dataState().edits, n.mod = dataState().mod;
    n.name.assign(size_t(sets.count()), L""), n.unit.assign(size_t(sets.count()), -1);
    std::vector<int> units(size_t(sets.count()), 0);
    for (int u = 0; u < modUnitCount(); ++u)
        if (const int s = modUnitButtonSet(u); s > 0 && s < sets.count() && !modUnitIsSet(u) && !units[size_t(s)]++) n.unit[size_t(s)] = u;
    for (int s = 0; s < sets.count(); ++s)
        if (const int u = n.unit[size_t(s)]; u >= 0)
            n.name[size_t(s)] = datEntryName("units", u) + (units[size_t(s)] > 1 ? L" +" + std::to_wstring(units[size_t(s)] - 1) : L"");
    // The others by the button that opens them.
    for (int s = 0; s < sets.count(); ++s)
        for (const Button& b : sets.set(s)) {
            const ButtonFunctionDef* a = ButtonSets::action(b.action);
            if (!a || !a->arg || std::string(a->arg) != "buttons") continue;
            const int to = modUnitButtonSet(b.actionArg);
            if (to <= 0 || to >= sets.count() || !n.name[size_t(to)].empty() || n.unit[size_t(s)] < 0) continue;
            const std::wstring text = statString(b.enabledString);
            n.name[size_t(to)] = datEntryName("units", n.unit[size_t(s)]) + L": " + (text.empty() ? L"button set" : text);
        }
    // The ones that the game shows in a state (Tatti 3's names), by the unit number that stands for each.
    static const wchar_t* const states[] = {L"Cancel", L"Cancel building placement", L"Cancel construction", L"Cancel construction and rally point", L"Cancel mutation",
                                            L"Cancel mutation and rally point", L"Cancel infestation", L"Morphing Hatchery", L"Cancel nuclear strike", L"Zerg basic buildings",
                                            L"Terran basic buildings", L"Protoss basic buildings", L"Zerg advanced buildings", L"Terran advanced buildings",
                                            L"Protoss advanced buildings", L"Group", L"Group: workers", L"Group: units that cloak", L"Group: units that burrow", L"Replay paused",
                                            L"Replay playing"};
    for (size_t k = 0; k < std::size(states); ++k)
        if (const int s = modUnitButtonSet(229 + int(k)); s > 0 && s < sets.count() && n.name[size_t(s)].empty()) n.name[size_t(s)] = states[k];
    for (int s = 0; s < sets.count(); ++s)
        if (n.name[size_t(s)].empty()) n.name[size_t(s)] = s ? tr(L"Button set ") + std::to_wstring(s) : tr(L"No buttons");
    return n;
}
std::wstring modButtonSetName(int s) { return s >= 0 && s < dataExtras().buttons.count() ? modSetNames().name[size_t(s)] : L""; }
// The unit whose picture a button set has (-1: none).
int buttonSetUnit(int s) {
    if (!dataState().mod) return s < 228 ? s : -1;
    return s >= 0 && s < dataExtras().buttons.count() ? modSetNames().unit[size_t(s)] : -1;
}
// The kind of a function's value. "Show another button set" has a set's number, and in a mod the number of a unit that has it.
const char* buttonArgKind(const char* arg) { return arg && dataState().mod && std::string(arg) == "buttons" ? "unitbuttons" : arg; }
std::wstring modUnitSetName(int u) { return u >= 0 && !modUnitIsSet(u) && u < datEntries("units") ? datEntryName("units", u) : modButtonSetName(modUnitButtonSet(u)); }

// The entries of a .dat (or "buttons", "icons", "strings") for a list picker (views_data_buttons.inc: dataEntryItems).
std::vector<ListPickItem> entryItems(const std::string& kind, bool none = false) {
    if (dataState().mod && (kind == "buttons" || kind == "unitbuttons")) {
        std::vector<ListPickItem> items;
        const bool sets = kind == "buttons";
        for (int i = 0; i < (sets ? dataExtras().buttons.count() : modUnitCount()); ++i) {
            const int unit = sets ? buttonSetUnit(i) : modUnitIsSet(i) ? -1 : i;
            if (!sets && modUnitIsSet(i) && !modUnitButtonSet(i)) continue;
            items.push_back(ofKind({numberedLabel(i, sets ? modButtonSetName(i) : modUnitSetName(i)), L"", std::to_string(i), unit >= 0 ? "units" : "", unit}, "buttons"));
        }
        return items;
    }
    std::vector<ListPickItem> items = dataEntryItems(kind, none, DataPickNames{buttonSetName, statString, dataExtras().strings.count(), dataExtras().buttons.count(), datHasIcons});
    if (dataState().mod && DatSchema::find(kind)) std::erase_if(items, [&](const ListPickItem& it) { return datReserved(kind, std::stoi(it.value)); });
    return items;
}
// A step's or a button's value as its field shows it.
std::wstring argName(const char* kind, int v) {
    if (kind && std::string(kind) == "unitbuttons") return modUnitSetName(v);
    if (kind && dataState().mod && DatSchema::find(kind) && v < datEntries(kind)) return datEntryName(kind, v);  // (the mod's new entries too)
    return dataArgName(kind, v, buttonSetName);
}

bool tabEntryChanged(int tab, int e) {
    if (tab == stringsTab()) return e >= 1 && dataExtras().strings.changed(e - 1);
    if (tab == buttonsTab()) return e >= 0 && e < dataExtras().buttons.count() && dataExtras().buttons.changed(e);
    if (tab == scriptsTab()) return dataScriptsChanged().count(e) > 0;
    if (tab == iconsTab()) return dataIconsChanged().count(e) > 0;
    if (tab == wiresTab()) return dataWiresChanged().count(e) > 0;
    if (tab == interfaceTab()) return dataInterfaceEntryChanged(e);
    if (tab == colorsTab()) return e < dataColorCount() && dataColors().changed(e);
    const DatTable* t = datTable(tab);
    bool req = false;
    if (t) {
        const std::string& dat = t->schema().name;
        for (int k = 0; k < Requirements::kKinds; ++k)
            if (Requirements::kind(k).dat == dat && e < dataExtras().reqs.entries(k)) req |= dataExtras().reqs.changed(k, e);
    }
    return (t && (t->entryChanged(e) || dataMapRenamed(t->schema().name, e))) || req;
}
std::wstring tabEntryName(int tab, int e) {
    if (tab == stringsTab()) return statString(e);
    if (tab == buttonsTab()) return buttonSetName(e);
    if (tab == scriptsTab()) return dataScriptName(e);
    if (tab == iconsTab()) return dataIconName(e);
    if (tab == wiresTab()) return dataWireName(e);
    if (tab == interfaceTab()) return dataInterfaceName(e);
    if (tab == colorsTab()) return dataColorName(e);
    const DatTable* t = datTable(tab);
    return t ? datEntryName(t->schema().name, e) : L"";
}

bool extrasLoadFailed() {
    for (int k = 0; k < kExtraKinds; ++k)
        if (dataExtras().loadFailed[k]) return true;
    return false;
}

// Saves and records an undo step for whatever changed (the .dat tables do theirs in dataSaved). False when a save
// failed (its error is the status message).
bool extrasSaved() {
    bool ok = true;
    std::string err;
    for (int k = 0; k < kExtraKinds; ++k) {
        const std::string now = extrasText(k);
        if (now == dataExtras().saved[k]) {
            if (dataExtras().unsaved[k] && (dataExtras().unsaved[k] = !extrasStore(k, err))) setMessage(trMessage(err)), ok = false;
            continue;
        }
        // The step shows where the edit was made: a unit's Rename changes a string, and its Undo stays on the unit.
        dataState().history.recordExtra(dataState().datTab, dataState().entry, k + 1, Bytes(dataExtras().saved[k].begin(), dataExtras().saved[k].end()), Bytes(now.begin(), now.end()));
        dataExtras().saved[k] = now;
        if ((dataExtras().unsaved[k] = !extrasStore(k, err))) setMessage(trMessage(err)), ok = false;
    }
    return ok;
}

// units.dat Rank/Sublabel: the title under the unit's name in the status panel, from stat_txt.tbl ("None" for 0).
std::wstring rankName(uint32_t v) {
    if (!v) return L"None";
    std::wstring t = shellState().ed && v < 256 ? statString(UnitLooks::kRankString + int(v)) : L"";
    if (const size_t nl = t.find_first_of(L"\r\n"); nl != std::wstring::npos) t.resize(nl);
    return (t.empty() ? tr(L"(no title)") : t) + (v < uint32_t(UnitLooks::kRanks) ? L"" : tr(L"   (not a title)"));
}

// The name of an animation script: the game's, or a mod's new one's (the comment before it).
std::wstring dataScriptName(int id) {
    const auto& names = DatSchema::entryNames("iscript");
    if (id >= 0 && id < int(names.size())) return widen(names[size_t(id)]);
    const auto& mod = dataExtras().scripts;
    if (!mod.loaded() || !mod.text().has(id)) return L"";
    const std::wstring own = widen(mod.text().name(id));
    return own.empty() ? tr(L"New IScript") : own;
}

// A file that a .dat names by its number in a .tbl of the game, from 1 (core/data_overlays.inc): "terran\marine.grp".
const std::vector<std::string>& dataTblFiles(const std::string& ref);
std::wstring dataTblFile(const std::string& ref, uint32_t v) {
    const auto& names = dataTblFiles(ref);
    return v && v <= names.size() ? widen(names[v - 1]) : L"";
}

// What follows the value: the name of a choice or of the entry a reference points at, or a note.
std::wstring fieldNote(const DatField& f, uint32_t v) {
    if (!f.valueNames.empty()) return v < f.valueNames.size() ? f.valueNames[v].empty() ? L"" : widen(f.valueNames[v]) : L"(unnamed)";
    if (!f.ref.empty()) {
        const std::wstring n = refName(f.ref, v + fieldRefFrom(f));
        return n.empty() ? widen(f.ref) + L" #" + std::to_wstring(v) : n;
    }
    if (f.name == "Iscript ID") {
        return dataScriptName(int(v));
    }
    if (f.name == "Rank/Sublabel") return rankName(v);
    if (f.name == "Wireframe") return dataWireName(int(v));
    const std::string ref = fieldRefDat(f);
    if (ref == "icons") return v == 0xFFFF ? tr(L"None") : v < uint32_t(dataIconCount()) ? dataIconName(int(v)) : L"";
    if (ref == "strings") return v ? statString(int(v)) : tr(L"None");
    if (ref == "imagefiles" || ref == "portraitfiles") return v ? dataTblFile(ref, v) : tr(L"None");
    if (f.name == "Unit Map String") return v ? L"" : tr(L"Default name");
    if (f.name == "Elevation Level") return v > 19 ? tr(L"The highest is 19") : v < 12 ? tr(L"Ground") : tr(L"Air");
    // A raw value in a unit that is difficult to read: the value in an easier unit (stardraft/dat_units.h; its help page
    // says the same), "= 15 s (fastest)".
    if (fieldShownScale(f) > 1) {  // (the box shows hit points)
        wchar_t b[96];
        std::swprintf(b, 96, tr(L"stored as %u"), unsigned(v));  // (short: the row is narrow; the field's help says 1/256)
        return b;
    }
    if (const DatTable* t = curTable()) return widen(datConvertedText(t->schema().name, f.name, fieldSigned(f, v)));
    return L"";
}

// A field a map cannot change, and why ("" when it can). From the offset table of the EUD book
// (armoha.github.io/eud-book/offset_table.html): the fields marked "Read Only" there; the fields
// that stop the map (DatTable::stopsMap); and fields with no address in memory.
std::wstring datFieldReadOnly(const std::string& dat, const DatField& f) {
    if (dataState().mod || dataState().map()) return L"";  // (a mod's file is read when the game starts: each value of it counts; a Cosmonarchy map has only the fields that it can change)
    static const std::set<std::pair<std::string, std::string>> readOnly = {
        {"sprites", "Health Bar"},     {"sprites", "Sel.Circle Image"}, {"sprites", "Sel.Circle Offset"}, {"images", "GRP File"},
        {"images", "Shield Overlay"},  {"images", "Attack Overlay"},    {"images", "Damage Overlay"},    {"images", "Special Overlay"},
        {"images", "Landing Dust Overlay"}, {"images", "Lift-Off Overlay"}};
    if (readOnly.count({dat, f.name})) return L"Read-only. A change to this value has no effect in StarCraft: Remastered.";
    if (const DatTable* t = datTable(datTabOf(dat)); t && t->stopsMap(f))
        return L"Read-only. A change to this value stops the map in StarCraft: Remastered.";
    if (!f.memory) return L"Read-only. The address of this value in the game memory is not known.";
    return L"";
}

// The game's graphics as the project's edits make them, for the Data workspace and its pictures (the map keeps its
// own copy): set again from sprites.dat and images.dat after each change.
bool dataOverlayBytes(uint32_t tbl, Bytes& b);  // (data_overlays.inc)
UnitSprites& dataSprites() {
    static std::unique_ptr<UnitSprites> own;
    static int appliedAt = -1;
    if (!own) {
        own = std::make_unique<UnitSprites>();
        std::string err;
        own->load(shellState().data, err);
        appliedAt = -1;
    }
    if (appliedAt != dataState().edits) {
        const DatTable* sprites = datTable(datTabOf("sprites"));
        const DatTable* images = datTable(datTabOf("images"));
        own->setScriptFiles(dataExtras().scripts.loaded() ? dataExtras().scripts.pictures().files : std::vector<Bytes>());
        own->setOverlayFiles(dataState().mod ? dataOverlayBytes : nullptr);
        if (sprites && images) own->applyEdits(sprites->classicBytes(), images->classicBytes());
        appliedAt = dataState().edits;
    }
    return *own;
}

const DatField* datFieldNamed(const std::string& dat, const std::string& name) {
    const DatTable* t = datTable(datTabOf(dat));
    if (!t) return nullptr;
    for (const auto& f : t->schema().fields)
        if (f.name == name) return &f;
    return nullptr;
}
// A value shown other than it is: what a trigger block would make it (its pop-out shows the result).
struct {
    std::string dat, field;
    int entry = -1;
    long long value = 0;
} gDatOverride;

// A value of another entry (any .dat), or `fallback` if the field does not cover it.
int datValue(const std::string& dat, const std::string& name, int e, int fallback) {
    if (gDatOverride.entry == e && gDatOverride.entry >= 0 && gDatOverride.field == name && gDatOverride.dat == dat) return int(gDatOverride.value);
    const DatTable* t = datTable(datTabOf(dat));
    const DatField* f = datFieldNamed(dat, name);
    return t && f && f->covers(e) ? int(t->value(*f, e)) : fallback;
}

// Why a value was not set (dataApplyValue).
std::wstring dataBadValueText(const DatField& f, uint32_t v) {
    return datLabel(f.name) + L" " + std::to_wstring(v) + tr(L" is not set: it can crash the game or break the unit");
}

std::vector<ListPickItem> dataAllDropdownItems(const DatField& f);

// How many values were not set because they crash the game, for the end of a status text ("" for 0).
std::wstring dataBadValuesText(int n) {
    if (!n) return L"";
    return L"; " + std::to_wstring(n) + (n == 1 ? tr(L" is not set: it can crash the game or break the unit") : tr(L" are not set: they can crash the game or break the unit"));
}

// The values a dropdown offers, in its order, without those that crash the game (DatSchema::badValue). The entry's value
// now (`current`) stays in the list.
std::vector<ListPickItem> dataDropdownItems(const DatField& f, uint32_t current) {
    std::vector<ListPickItem> items = dataAllDropdownItems(f);
    for (const auto& t : dataState().tables)  // (an extended file's fields are its table's own)
        if (t && (t->extended() || t->schema().cosmonarchy) && !t->schema().fields.empty() && &f >= t->schema().fields.data() && &f < t->schema().fields.data() + t->schema().fields.size())
            std::erase_if(items, [&](const ListPickItem& it) {
                const uint32_t v = uint32_t(std::stoul(it.value));
                return v != current && t->badValue(f, v);
            });
    for (const DatSchema& sc : DatSchema::all())
        if (!sc.fields.empty() && &f >= sc.fields.data() && &f < sc.fields.data() + sc.fields.size())
            std::erase_if(items, [&](const ListPickItem& it) {
                const uint32_t v = uint32_t(std::stoul(it.value));
                return v != current && sc.badValue(f, v);
            });
    return items;
}

std::vector<ListPickItem> dataAllDropdownItems(const DatField& f) {
    std::vector<ListPickItem> items;
    const std::string dat = fieldRefDat(f);
    if (!f.valueNames.empty()) {
        for (size_t i = 0; i < f.valueNames.size(); ++i) items.push_back({widen(f.valueNames[i].empty() ? "(unnamed)" : f.valueNames[i]), L"", std::to_string(i)});
    } else if (dat == "strings") {
        return entryItems(dat, true);
    } else if (dat == "imagefiles" || dat == "portraitfiles") {  // (an overlay is a .lo? file, and a GRP File has no None: such an image crashes the game)
        const bool grp = f.name == "GRP File", overlay = dat == "imagefiles" && !grp;
        if (!grp) items.push_back({L"None", L"", "0"});
        const auto& names = dataTblFiles(dat);
        for (size_t i = 0; i < names.size(); ++i) {
            const std::string low = narrow(dataLower(widen(names[i])));
            if (names[i].empty() || (grp && !low.ends_with(".grp")) || (overlay && (low.size() < 4 || low.compare(low.size() - 4, 3, ".lo")))) continue;
            items.push_back({numberedLabel(int(i + 1), widen(names[i])), L"", std::to_string(i + 1)});
        }
    } else if (const uint32_t from = fieldRefFrom(f)) {
        for (uint32_t i = 0; i < kSelCircles; ++i) items.push_back(ofKind({numberedLabel(int(i), refName(dat, from + i)), L"", std::to_string(i)}, dat));
    } else if (dat == "iscript") {  // the scripts iscript.bin has, by their names
        for (uint32_t id : dataSprites().scriptIds())
            items.push_back({numberedLabel(int(id), dataScriptName(int(id)).empty() ? std::wstring(L"(unnamed)") : dataScriptName(int(id))), L"", std::to_string(id)});
    } else if (dat == "buttons") {
        return entryItems(dat);
    } else if (dat == "ranks") {  // the game's titles (stat_txt.tbl)
        for (int v = 0; v < UnitLooks::kRanks; ++v) items.push_back({numberedLabel(v, rankName(uint32_t(v))), L"", std::to_string(v)});
    } else if (dat == "icons") {
        const auto& names = DatSchema::entryNames("icons");
        items.push_back({L"None", L"", std::to_string(0xFFFF)});
        for (size_t i = 0; i < names.size(); ++i) items.push_back(ofKind({numberedLabel(int(i), widen(names[i])), L"", std::to_string(i), "icons", int(i)}, dat));
        for (int i = int(names.size()); i < dataIconCount(); ++i) items.push_back(ofKind({numberedLabel(i, L"New icon"), L"", std::to_string(i), "icons", i}, dat));
    } else if (dat == "wireframes") {
        for (int i = 0; i < dataWireCount(); ++i) items.push_back({numberedLabel(i, dataWireName(i)), L"", std::to_string(i), "wireframes", i});
    } else {
        const DatSchema* sc = DatSchema::find(dat);
        const int n = datEntries(dat);
        const bool icons = datHasIcons(dat);
        const bool linked = f.name == "Linked Button Unit" || (f.name == "Portrait" && dataState().map());  // (its None is Samase's, or Cosmonarchy's: 65535)
        if (linked) items.push_back({L"None", L"", std::to_string(0xFFFF)});
        // (None: the entry after the game's last one; an extended file keeps it for that, or has no None)
        if (const int none = sc ? sc->entries : 0; !linked && f.maxValue() >= uint32_t(none) && (none >= n || datReserved(dat, none))) items.push_back({L"None", L"", std::to_string(none)});
        for (int i = 0; i < n && uint32_t(i) <= f.maxValue(); ++i) {
            if (datReserved(dat, i)) continue;
            const std::wstring name = datEntryName(dat, i);
            items.push_back({numberedLabel(i, name.empty() ? L"(unnamed)" : name), L"", std::to_string(i), icons ? dat : "", icons ? i : -1, L"", dat == "units" ? unitSearchNames(i) : std::wstring(), dat});
        }
        if (dat == "units") return unitRowsInSections(std::move(items));
    }
    return items;
}

// The combinations of an EUD project's values that crash the game or stop a unit (stardraft/dat_checks.h). A mod and a
// Cosmonarchy map have their own scripts: none there.
const std::vector<stardraft::DatProblem>& dataProblems() {
    static std::vector<stardraft::DatProblem> found;
    static stardraft::DatChecks checks;
    static bool tried = false;
    static std::pair<const EudProject*, int> key{nullptr, -1};
    static uint64_t ran = 0;  // the values that `found` is of
    const DataModel& d = dataState();
    if (key == std::pair{d.project, d.edits}) return found;
    key = {d.project, d.edits};
    const auto none = [&]() -> const std::vector<stardraft::DatProblem>& { return ran = 0, found.clear(), found; };
    if (!d.project || d.mod || d.map()) return none();
    const auto table = [](const char* name) -> const DatTable* { return datTable(datTabOf(name)); };
    const stardraft::DatCheckTables t{table("units"), table("weapons"), table("flingy"), table("sprites"), table("images")};
    const uint64_t changes = t.complete() ? t.changes() : 0;
    if (!changes) return none();  // (most projects: the scripts are not read)
    if (changes == ran) return found;  // (another value: hit points, a cost)
    ran = changes;
    std::string error;
    if (!std::exchange(tried, true)) checks.load(shellState().data, error);
    return found = checks.run(t);
}
// The problems to show under a field of an entry, a crash first: those that this value makes. An entry with more than one of a
// problem's values shows it once. Other units and weapons: their names come first ("Terran Marine: ...").
std::vector<std::pair<bool, std::wstring>> dataFieldProblems(const std::string& dat, int entry, const std::string& field) {
    std::vector<std::pair<bool, std::wstring>> out;
    std::vector<std::pair<const stardraft::DatProblem*, std::vector<int>>> shown;  // and the owners with the same text
    for (const stardraft::DatProblem& p : dataProblems()) {
        const auto at = std::find_if(p.places.begin(), p.places.end(), [&](const auto& x) { return x.dat == dat && x.entry == entry; });
        if (at == p.places.end() || at->field != field) continue;
        const auto same = std::find_if(shown.begin(), shown.end(), [&](const auto& s) { return s.first->text == p.text && s.first->owner.dat == p.owner.dat; });
        if (same != shown.end()) same->second.push_back(p.owner.entry);
        else shown.push_back({&p, {p.owner.entry}});
    }
    std::stable_sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.first->crash > b.first->crash; });
    for (const auto& [p, owners] : shown) {
        std::wstring who;
        if (p->owner.dat != dat || owners != std::vector<int>{entry}) {
            for (size_t i = 0; i < owners.size() && i < 2; ++i) who += (i ? L", " : L"") + datEntryName(p->owner.dat, owners[i]);
            if (owners.size() > 2) who += L" +" + std::to_wstring(owners.size() - 2);
            who += L": ";
        }
        out.push_back({p->crash, who + trMessage(p->text)});
    }
    return out;
}

// References: every entry of any .dat whose fields point at the open one, grouped by its .dat. Click a name to
// go there.
struct DataRef {
    std::string dat;
    int entry;
    std::vector<std::string> via;
};
int modLensSeen();  // (views_mod_lens.inc)
std::vector<int> modMissionsUsing(const std::string& dat, int entry);
std::string modMissionCampaign(int mission);
const std::vector<DataRef>& dataRefs(const std::string& dat, int e) {
    static std::vector<DataRef> refs;
    static std::tuple<std::string, int, int, int> key{"", -1, -1, -1};
    const int missions = dataState().mod ? modLensSeen() : -1;
    if (key == std::make_tuple(dat, e, dataState().edits, missions)) return refs;
    key = {dat, e, dataState().edits, missions};
    refs.clear();
    for (const auto& sc : DatSchema::all()) {
        const DatTable* t = datTable(datTabOf(sc.name));
        if (!t) continue;
        for (int i = 0; i < t->schema().entries; ++i)
            for (const auto& f : t->schema().fields) {
                if (dat == "buttons" && datReserved(sc.name, i)) continue;
                if ((dat == "iscript" || dat == "icons" || dat == "wireframes" ? fieldRefDat(f) : f.ref) != dat || !f.covers(i) || int(t->value(f, i) + fieldRefFrom(f)) != e) continue;
                if ((sc.name == dat && i == e) || dataMapFree(sc.name, i)) continue;
                if (refs.empty() || refs.back().dat != sc.name || refs.back().entry != i) refs.push_back({sc.name, i, {}});
                refs.back().via.push_back(f.name);
            }
    }
    auto add = [&](const std::string& d, int i, const std::string& via) {
        for (auto& r : refs)
            if (r.dat == d && r.entry == i) return r.via.push_back(via);
        refs.push_back({d, i, {via}});
    };
    if (const DatTable* units = datTable(datTabOf("units")); dat == "buttons" && dataState().mod && units && !units->extended())
        for (int u = 0; u < units->schema().entries; ++u)  // (a classic units.dat: the units that Samase's default set is of)
            if (modUnitButtonSet(u) == e) add("units", u, "Button Set");
    if (const DatTable* units = datTable(datTabOf("units")); dat == "wireframes" && e < 228 && units && !units->extended()) add("units", e, "Wireframe");  // (a classic units.dat: its own)
    if (dat == "strings") {  // a string: the unit it names, the fields that show it, the buttons that show it
        if (dataState().mod) {
            for (int u = 0; u < datEntries("units"); ++u)
                if (entryNameString("units", u) == e) add("units", u, "Name");
        } else if (e >= 1 && e <= 228) add("units", e - 1, "Name");
        for (const auto& sc : DatSchema::all()) {
            const DatTable* t = datTable(datTabOf(sc.name));
            if (!t) continue;
            for (const auto& f : t->schema().fields)
                if (fieldRefDat(f) == "strings")
                    for (int i = f.first; i <= f.last; ++i)
                        if (int(t->value(f, i)) == e) add(sc.name, i, f.name);
        }
        for (int b = 0; b < dataExtras().buttons.count(); ++b)
            for (const Button& btn : dataExtras().buttons.set(b))
                if (btn.enabledString == e || btn.disabledString == e) add("buttons", b, "Text");
    } else if (!dataState().map()) {  // (a Cosmonarchy map has no lists and buttons here)
        // The requirement lists that name this entry, and the buttons whose condition or action does.
        for (int k = 0; k < Requirements::kKinds; ++k)
            for (int i = 0; i < dataExtras().reqs.entries(k); ++i)
                for (const RequirementOp& r : dataExtras().reqs.list(k, i).ops) {
                    const char* kind = requirementOpArgKind(r);
                    if (kind && kind == dat && requirementOpValue(r) == e) {
                        add(Requirements::kind(k).dat, i, "Requirements");
                        break;
                    }
                }
        for (int b = 0; b < dataExtras().buttons.count(); ++b)
            for (const Button& btn : dataExtras().buttons.set(b)) {
                if (dat == "icons" && btn.icon == e) add("buttons", b, "Icon");
                const ButtonFunctionDef* c = ButtonSets::condition(btn.condition);
                const ButtonFunctionDef* a = ButtonSets::action(btn.action);
                const bool opens = dataState().mod && dat == "buttons" && a && a->arg && a->arg == dat;  // (a unit's number: its set)
                if (opens ? modUnitButtonSet(btn.actionArg) == e :
                    (c && c->arg && c->arg == dat && btn.conditionArg == e) || (a && a->arg && a->arg == dat && btn.actionArg == e)) {
                    if (!(dat == "buttons" && b == e)) add("buttons", b, "Button");
                    break;
                }
            }
    }
    if (dataState().mod)
        for (const int m : modMissionsUsing(dat, e)) refs.push_back({"mission:" + modMissionCampaign(m), m, {}});  // (a mission of the Campaign page, not an entry)
    return refs;
}

// The Data list's model host (core/data_list.inc): the tables, the entries' names and the changed flags.
class DataListProgram final : public DataListHost {
public:
    bool hasTable(int tab) override { return datTable(tab) != nullptr || extraTab(tab); }
    int entries(int tab) override { return tabEntries(tab); }
    int firstEntry(int tab) override { return tabFirstEntry(tab); }
    bool changed(int tab, int e) override { return tabEntryChanged(tab, e); }
    std::wstring name(int tab, int e) override { return tabEntryName(tab, e); }
};
DataListProgram gDataListProgram;

// The table's file: the project's edits, or the mod's own file.
bool dataSaveTable(const DatTable& t, std::string& err) {
    const DataModel& d = dataState();
    if (d.mod) {
        if (t.schema().name == "sfxdata" ? dataSoundsSave(t, err) : d.mod->saveTable(t, err)) return true;
        shellErrorBox(trMessage(err), tr(L"Could not save the mod"));  // (a box: the tab can close next, and its values go)
        return false;
    }
    return !d.project || t.saveEdits(d.project->datFile(t.schema().name), err);
}

// A mod's .dat files in Samase's extended format, all of them, after a question `why` (Undo does not go back over it).
// A mod with none of the files has nothing to lose: no question.
bool modExtend(const std::wstring& why) {
    DataModel& d = dataState();
    bool any = false;
    if (d.mod->extendedGaps(&any).empty() && any) return true;
    const auto& set = stardraft::GameMod::extendedSet();
    const bool own = std::any_of(set.begin(), set.end(), [&](const std::string& n) { return d.mod->has("arr", n + ".dat"); });
    if (own && !shellAskYesNo(why, tr(L"Change the .dat files?"), tr(L"Change files"), tr(L"Cancel"))) return false;
    std::vector<DatTable*> tables;
    for (const auto& x : d.tables) tables.push_back(x.get());
    std::string err;
    const bool fire = d.mod->firegraftCounts();
    if (!d.mod->extend(tables, err)) return shellErrorBox(trMessage(err), tr(L"Could not change the .dat files")), false;
    if (fire) modRequirementsRead(), modButtonsLoad();  // (they are in the .dat files now; the other parts can have changes that are not saved)
    dataRefCountsChanged();
    d.history.reset(d.tables);
    ++d.edits;
    return true;
}
// A change to a mod's requirements goes into the open tab's table, and one to its buttons needs the extended files too. False:
// the user said no, or it does not fit; the lists are as before.
bool modExtrasCommit() {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    DatTable* t = curTable();
    std::string err;
    auto changedKind = [&](int k) {
        std::vector<RequirementList> now;
        if (!t || Requirements::kind(k).dat != t->schema().name || !x.reqs.entries(k)) return false;
        if (!t->extended() && !x.fireLists[size_t(k)].empty()) return x.fireLists[size_t(k)] != x.reqs.lists(k);  // (a classic table does not have the ones of a .fgp file)
        return t->requirementLists(k, now, err) && now != x.reqs.lists(k);
    };
    bool reqs = false, kinds[Requirements::kKinds] = {};
    for (int k = 0; k < Requirements::kKinds; ++k) reqs |= kinds[k] = changedKind(k);
    const bool buttons = extrasText(kExtraButtons) != x.saved[kExtraButtons];
    if (!reqs && !buttons) return true;
    // (the lists that the classic table shows are fewer or more than its entries: the same list for each)
    const Requirements want = x.reqs;
    bool ok = modExtend(tr(L"Buttons and requirements need all mod .dat files in the Samase extended format. You cannot undo this change."));
    for (int k = 0; ok && reqs && k < Requirements::kKinds; ++k)
        if (kinds[k] && !t->setRequirementLists(k, want.lists(k), err)) shellErrorBox(trMessage(err), tr(L"Could not save the mod")), ok = false;
    if (ok && reqs) modRequirementsRead();
    if (ok) return true;
    modRequirementsRead();
    setExtrasText(kExtraButtons, x.saved[kExtraButtons], err);
    return false;
}

// A value's change is saved: the edit count goes up (the references and the pictures follow it), the extras' and the
// open table's files are written, and each change is an undo step. False when a save failed (its error is the status
// message).
bool dataSaveChange() {
    DataModel& d = dataState();
    if (d.map()) return ++d.edits, dataMapSave();
    if (d.mod && !modExtrasCommit()) return false;
    if (DatTable* t = curTable(); t && d.mod) dataSoundsTidy(*t);
    ++d.edits;
    d.history.beginGroup();  // (the strings and the table: one undo step)
    bool ok = extrasSaved();
    std::string err;
    if (const DatTable* t = curTable(); t && !dataSaveTable(*t, err)) setMessage(trMessage(err)), ok = false;
    if (const DatTable* t = curTable()) d.history.recordTable(d.datTab, d.entry, t->bytes());
    d.history.endGroup();
    return ok;
}

// Undo (redo: redo) in the Data workspace: the step's table, or its extra's text, as it was, saved to the project's file.
// False when there is no step (or its table is not open). `s` is the step; `err` a save's error (empty: saved).
bool dataApplyUndo(bool redo, DataEditStep& s, std::string& err) {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    if (!d.history.take(redo, s)) return false;
    if (s.extra) {
        const int k = s.extra - 1;
        const Bytes& b = redo ? s.after : s.before;
        std::string textErr;
        setExtrasText(k, std::string(b.begin(), b.end()), textErr);
        x.saved[k] = extrasText(k);
        x.textFor = -1;
        if (k == kExtraScripts) dataRefCountsChanged();
        x.unsaved[k] = !extrasStore(k, err);
        if (const int last = tabEntries(d.datTab) - 1; extraTab(d.datTab) && d.entry > last) d.entry = std::max(0, last);  // (an added button set is gone)
        d.history.done(redo, s);
        ++d.edits;
        return true;
    }
    DatTable* t = datTable(s.tab);
    if (!t) return false;
    t->setBytes(redo ? s.after : s.before);
    dataRefCountsChanged();
    // (an added entry can be gone)
    const int last = t->schema().entries - 1;
    if (s.tab < int(d.tabEntry.size())) d.tabEntry[size_t(s.tab)] = std::min(d.tabEntry[size_t(s.tab)], last);
    if (s.tab == d.datTab) d.entry = std::min(d.entry, last), std::erase_if(d.picked, [last](int e) { return e > last; }), d.pickAnchor = std::min(d.pickAnchor, last);
    modRequirementsRead();
    ++d.edits;
    d.history.tableSaved(s.tab, t->bytes());
    d.history.done(redo, s);
    if (!dataSaveTable(*t, err) && err.empty()) err = "Could not save " + t->schema().name + ".dat";
    return true;
}

// Whether the open .dat file of a mod can take a new entry (a classic one is extended first).
bool dataCanAddEntry() {
    if (dataState().datTab == interfaceTab() || dataState().datTab == colorsTab()) return false;
    if (dataState().mod && extraTab(dataState().datTab)) return tabEntries(dataState().datTab) > 0;
    const DatTable* t = dataState().mod ? curTable() : nullptr;
    return t && t->schema().name != "portdata";
}
// A mod's new entry: a copy of entry `u`, as the last one. Samase reads new entries only when all the mod's .dat files are
// extended, so the first one extends them (the user is asked: Undo does not go back over it). The entry's number, or -1.
int dataScriptAdd(int from, std::wstring& why);  // (core/data_scripts.inc)
int dataAddEntry(int u) {
    DataModel& d = dataState();
    if (!dataCanAddEntry()) return -1;
    if (d.datTab == buttonsTab()) {
        const int set = dataExtras().buttons.addSet(u);
        dataSaveChange();
        return set < dataExtras().buttons.count() ? set : -1;  // (the user said no: it is gone again)
    }
    if (d.datTab == stringsTab()) {
        const int at = dataExtras().strings.add("", u - 1);
        dataSaveChange();
        return at < 0 ? -1 : at + 1;
    }
    if (d.datTab == scriptsTab()) {
        std::wstring why;
        const int to = dataScriptAdd(u, why);
        if (to < 0) return setMessage(why), shellLogLine(why), -1;
        dataSaveChange();
        return to;
    }
    if (d.datTab == iconsTab()) {
        std::wstring why;
        const int to = dataIconCopy(u, why);
        if (to < 0) setMessage(why), shellLogLine(why);
        return to;
    }
    if (d.datTab == wiresTab()) return dataWireCopy(u), -1;  // (it opens when it is there)
    DatTable* t = curTable();
    std::string err;
    if (t->schema().name == "sfxdata") {  // (no .dat file: rez\sfx.json)
        if (!t->addEntry(u, err)) return shellErrorBox(trMessage(err), tr(L"Could not add the entry")), -1;
        dataRefCountsChanged();
        dataSaveChange();
        return t->schema().entries - 1;
    }
    if (t->extended() && !t->canAddEntry(err)) return shellErrorBox(trMessage(err), tr(L"Could not add the entry")), -1;
    if (!modExtend(tr(L"New entries need all mod .dat files in the Samase extended format. You cannot undo this change."))) return -1;
    if (!t->addEntry(u, err)) return shellErrorBox(trMessage(err), tr(L"Could not add the entry")), -1;
    if (const int s = entryNameString("units", u); t->schema().name == "units" && s > 0)  // (its name, which the game finds by the unit's number)
        dataExtras().strings.add("FIRST_UNIT_STRING-" + std::to_string(t->schema().entries - 1), s - 1);
    // (graphics that an undone import left for this number: they go to the old versions)
    if (std::string none; t->schema().name == "images") stardraft::ModArt(shellState().data, d.mod->folder()).reset(4, t->schema().entries - 1, none);
    dataRefCountsChanged();
    modRequirementsRead();
    dataSaveChange();
    return t->schema().entries - 1;
}

std::wstring modMissionName(int mission);  // (views_mod_lens.inc)
// Whether a mod's entry `u` can go: only one that the game does not have (Duplicate as new entry, New unit).
bool dataExtraEntry(int u) {
    const DatTable* t = dataState().mod ? curTable() : nullptr;
    return t && t->extended() && t->schema().name != "portdata" && u >= DatSchema::find(t->schema().name)->entries && !datReserved(t->schema().name, u);
}
// Removes a mod's entry `u`, as one undo step. Values point at the entries by number, so only the last one goes, and only
// when nothing in the mod points at it: a box says what stops it.
bool dataRemoveEntry(int u) {
    DataModel& d = dataState();
    DatTable* t = curTable();
    if (!dataExtraEntry(u)) return false;
    const std::wstring title = tr(L"Could not remove the entry");
    if (u != t->schema().entries - 1)
        return shellErrorBox(tr(L"Only the last entry of the list can be removed, because the other entries must keep their numbers."), title), false;
    std::wstring users;
    int more = 0;
    const std::vector<DataRef>& refs = dataRefs(t->schema().name, u);
    const auto isMission = [](const DataRef& r) { return r.dat.starts_with("mission:"); };
    const bool onlyMissions = std::all_of(refs.begin(), refs.end(), isMission);
    for (const DataRef& r : refs) {
        if (isMission(r) && !onlyMissions) continue;  // (a mission uses it through these entries: a weapon of a unit that its Barracks make)
        if (std::count(users.begin(), users.end(), L'\n') >= 8) { ++more; continue; }
        const bool mission = isMission(r);
        const std::wstring name = mission ? modMissionName(r.entry) : tabEntryName(datTabOf(r.dat), r.entry);
        users += L"\n" + (mission ? tr(widen(r.dat.substr(8))) : tabTitle(datTabOf(r.dat))) + L": " + (mission ? name : (name.empty() ? L"" : name + L" ") + L"#" + std::to_wstring(r.entry));
    }
    if (more) users += L"\n+ " + std::to_wstring(more);
    if (!users.empty()) return shellErrorBox(tr(L"The mod still uses this entry. Select another entry in:") + users, title), false;
    std::string err;
    if (!t->removeLast(err)) return shellErrorBox(trMessage(err), title), false;
    const int last = t->schema().entries - 1;
    d.entry = std::min(d.entry, last), std::erase_if(d.picked, [last](int e) { return e > last; }), d.pickAnchor = std::min(d.pickAnchor, last);
    while (d.entry > 0 && datReserved(t->schema().name, d.entry)) --d.entry;
    dataRefCountsChanged();
    modRequirementsRead();
    return dataSaveChange();
}

// Whether Edit > Undo (or Redo) has a step of the Data workspace's edits (the menus gray it when not).
bool dataCanUndo(bool redo) { return dataState().history.canUndo(redo) || dataMapCanUndo(redo); }
