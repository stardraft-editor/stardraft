// The Map data page's Table view (portable, core.inc, after views_classic_settings.inc): a classic map's unit, weapon,
// upgrade and tech settings as the Data workspace's table shows a .dat (views_data_table.inc). A tab's entries are the
// rows and its value fields are the columns. The columns have the names of the Data workspace's fields (units.dat
// "Hit Points", "Shield Amount", ...), so a CSV file or a copy with column names goes from a classic map into an EUD
// project's Data table and back with each column (Discord feedback #348). The table's values are a copy of the page's
// working copy (gClassic): the game's values as the table's stock, the entry's values (the game's when it uses the
// defaults) as its values. A change in the table goes back into the working copy (the entry stops using the defaults,
// and uses them again when nothing differs), and the program puts it into the map (one undo step).

// The Table view's tabs: the page's three, and Weapons (the table only: the form shows a weapon's values in the form of
// a unit that uses it). The tab bar shows Weapons after Units.
enum { kClassicTableWeapons = kClassicTabCount, kClassicTableCount };

struct ClassicTableModel {
    DatSchema schema[kClassicTableCount];
    DatTable table[kClassicTableCount];
    Bytes built[kClassicTableCount];  // the values when the table was made from the working copy (a change is a difference from them)
    bool made[kClassicTableCount] = {};  // the table has its schema and values
};
ClassicTableModel gClassicTable;
bool gClassicTableOn = false;  // Map data shows the Table view (it stays while the program runs)
bool gClassicWeaponsOn = false;  // the Table view shows the Weapons tab
int gClassicWeaponEntry = -1;  // the weapon whose row opened a unit's form (the row that shows as open)
ClassicHost* gClassicTableHost = nullptr;  // the page's host: the rows' names (the program sets it)

const char* const kClassicTableNames[kClassicTableCount] = {"map units", "map upgrades", "map techs", "map weapons"};

// The table that shows: the page's tab, or Weapons. -1: no page.
int classicTableTab() { return !gClassic ? -1 : gClassicTableOn && gClassicWeaponsOn ? int(kClassicTableWeapons) : gClassic->tab; }

// The .dat that has the same values as a table, and the table's value fields.
const char* classicTableDat(int t) { return t == kClassicTableWeapons ? "weapons" : classicDatName(t); }
int classicTableFieldCount(int t) { return t == kClassicTableWeapons ? 2 : classicFieldCount(t); }
// A field's name: the name of the same value in the Data workspace (DatSchema).
std::string classicTableFieldName(int t, int f) {
    if (t == kClassicTableWeapons) return f == 0 ? "Damage Amount" : "Damage Bonus";  // (the map's two values of a weapon)
    if (const DatSchema* s = DatSchema::find(classicDatName(t)); s && classicDatField(t, f) >= 0)
        if (const DatField* d = dataSchemaField(*s, classicDatField(t, f))) return d->name;
    return narrow(classicFieldName(t, f));
}
// The size of a field's value, as the .dat has it: hit points take 4 bytes (1/256 hit points), armor 1, the others 2.
int classicTableFieldSize(int t, int f) { return t == kClassicUnits ? (f == 0 ? 4 : f == 2 ? 1 : 2) : 2; }
int classicTableEntries(int t) { return t == kClassicTableWeapons ? (gClassic->bw ? kSettingWeapons : kOriginalWeapons) : classicEntryCount(t); }

// A table's schema for `n` entries: one field per value field, each a run of the entries.
DatSchema classicTableSchemaOf(int t, int n) {
    DatSchema s;
    s.name = kClassicTableNames[t];
    s.entries = n;
    s.sections = {t == kClassicTableWeapons ? std::string("Weapons") : narrow(kClassicTabNames[t])};
    uint32_t at = 0;
    for (int f = 0; f < classicTableFieldCount(t); ++f) {
        DatField d;
        d.index = f, d.name = classicTableFieldName(t, f), d.size = classicTableFieldSize(t, f);
        d.first = 0, d.last = n - 1, d.fileOffset = at, d.section = 0, d.order = f;
        at += uint32_t(d.size * n);
        s.fields.push_back(std::move(d));
    }
    s.fileSize = at;
    return s;
}
// The tab's schema (made again when the count changes: an original map has fewer weapons, upgrades and techs).
void classicTableSchema(int t) {
    DatSchema& s = gClassicTable.schema[t];
    const int n = classicTableEntries(t);
    if (s.entries == n && !s.fields.empty()) return;
    gClassicTable.made[t] = false;
    s = classicTableSchemaOf(t, n);
}

// The weapons that the game takes from the map: the weapons of the units with their own settings (classic_settings.cpp).
std::array<bool, kSettingWeapons> classicOwnWeapons() {
    std::array<bool, kSettingWeapons> own{};
    for (int u = 0; u < kSettingUnits; ++u)
        if (!gClassic->units.units[size_t(u)].useDefault)
            for (int w : classicUnitWeapons(u)) own[size_t(w)] = true;
    return own;
}
// The unit that holds weapon `w`'s values: a unit with its own settings that uses it, else the first unit that uses it.
// -1: no unit uses it (the map cannot change it).
int classicWeaponUnit(int w) {
    int first = -1;
    for (int u = 0; u < kSettingUnits; ++u) {
        const auto& ws = gClassic->def->unitWeapons[size_t(u)];  // (130: none; the entries count limits w)
        if (std::find(ws.begin(), ws.end(), uint8_t(w)) == ws.end()) continue;
        if (!classicUseDefault(kClassicUnits, u)) return u;
        if (first < 0) first = u;
    }
    return first;
}

// A value of the table (the game's, or the entry's as the page shows it). Hit points: in 1/256 hit points, as units.dat.
uint32_t classicTableValue(int t, int e, int f, bool game, const std::array<bool, kSettingWeapons>& own) {
    const ClassicDialog& d = *gClassic;
    if (t == kClassicTableWeapons) {
        const UnitSettings::Weapon& w = (game || !own[size_t(e)] ? d.def->units : d.units).weapons[size_t(e)];
        return f == 0 ? w.damage : w.bonus;
    }
    game = game || classicUseDefault(t, e);
    if (t == kClassicUnits && f == 0) return (game ? d.def->units : d.units).units[size_t(e)].hitPoints;
    return classicFieldValue(t, e, f, game);
}

// The values of the tab laid out as its schema says.
Bytes classicTableBytes(int t, bool game) {
    const DatSchema& s = gClassicTable.schema[t];
    const std::array<bool, kSettingWeapons> own = classicOwnWeapons();
    Bytes b(s.fileSize, 0);
    for (const DatField& f : s.fields)
        for (int e = 0; e < s.entries; ++e) {
            const uint32_t v = classicTableValue(t, e, f.index, game, own);
            const size_t o = f.fileOffset + size_t(e) * size_t(f.size);
            for (int k = 0; k < f.size; ++k) b[o + size_t(k)] = uint8_t(v >> (8 * k));
        }
    return b;
}

// The tab's table, made again when the working copy changed (an undo, a change in the form, another map).
DatTable* classicTable(int t) {
    if (!gClassic || t < 0 || t >= kClassicTableCount) return nullptr;
    classicTableSchema(t);
    Bytes now = classicTableBytes(t, false);
    if (!gClassicTable.made[t] || now != gClassicTable.built[t]) {
        gClassicTable.table[t].setValues(gClassicTable.schema[t], classicTableBytes(t, true), now);
        gClassicTable.built[t] = std::move(now);
        gClassicTable.made[t] = true;
    }
    return &gClassicTable.table[t];
}

// A value the table changed: the entry, the value field, the new value.
struct ClassicTableEdit {
    int entry = 0, field = 0;
    uint32_t value = 0;
};
// The table's changes: each value that differs from the one the table was made with.
std::vector<ClassicTableEdit> classicTableEdits(int t) {
    std::vector<ClassicTableEdit> out;
    if (!gClassic || t < 0 || t >= kClassicTableCount || !gClassicTable.made[t]) return out;
    const DatSchema& s = gClassicTable.schema[t];
    if (gClassicTable.built[t].size() != s.fileSize) return out;
    DatTable before;
    before.setValues(s, {}, gClassicTable.built[t]);
    for (int e = 0; e < s.entries; ++e)
        for (const DatField& f : s.fields)
            if (const uint32_t v = gClassicTable.table[t].value(f, e); v != before.value(f, e)) out.push_back({e, f.index, v});
    return out;
}
// The weapons' changes: the unit that holds a weapon's values gets its own settings (the game takes a weapon's values
// from the map only for those units), and the units that use a changed weapon use the game's values again when nothing
// differs. True when there was a change.
bool classicTableApplyWeapons(const std::vector<ClassicTableEdit>& edits) {
    std::set<int> changed;
    for (const ClassicTableEdit& d : edits) {
        if (d.entry < 0 || d.entry >= classicTableEntries(kClassicTableWeapons) || d.field < 0 || d.field > 1) continue;
        const int u = classicWeaponUnit(d.entry);
        if (u < 0) continue;
        if (classicUseDefault(kClassicUnits, u)) classicSetUseDefault(kClassicUnits, u, false);  // (the game's values, then this one)
        UnitSettings::Weapon& w = gClassic->units.weapons[size_t(d.entry)];
        (d.field == 0 ? w.damage : w.bonus) = uint16_t(std::min<uint32_t>(d.value, 0xFFFF));
        changed.insert(d.entry);
    }
    for (int u = 0; u < kSettingUnits && !changed.empty(); ++u)
        for (int w : classicUnitWeapons(u))
            if (changed.count(w)) {
                classicFollowDefault(kClassicUnits, u);
                break;
            }
    gClassicTable.made[kClassicTableWeapons] = false;
    return !changed.empty();
}
// The changes into the working copy (an entry stops using the game's values, and uses them again when nothing
// differs). True when there was a change. The table is made again from the working copy (a value it caps shows as it is).
bool classicTableApply(int t, const std::vector<ClassicTableEdit>& edits) {
    if (!gClassic || t < 0 || t >= kClassicTableCount) return false;
    if (t == kClassicTableWeapons) return classicTableApplyWeapons(edits);
    const int n = classicEntryCount(t);
    int last = -1;
    for (const ClassicTableEdit& d : edits) {
        if (d.entry < 0 || d.entry >= n || d.field < 0 || d.field >= classicFieldCount(t)) continue;
        if (d.entry != last && last >= 0) classicFollowDefault(t, last);
        if (d.entry != last && classicUseDefault(t, d.entry)) classicSetUseDefault(t, d.entry, false);  // (the game's values, then this one)
        if (t == kClassicUnits && d.field == 0) gClassic->units.units[size_t(d.entry)].hitPoints = d.value;  // (1/256 hit points)
        else classicSetField(t, d.entry, d.field, d.value);
        last = d.entry;
    }
    if (last >= 0) classicFollowDefault(t, last);
    gClassicTable.made[t] = false;
    return last >= 0;
}

// A row's name: the page's (a unit's game name and its own name; a weapon's name).
std::wstring classicTableRowName(const std::string& dat, int e) {
    if (dat == kClassicTableNames[kClassicTableWeapons]) return gClassic ? classicDatName("weapons", e) : L"";
    for (int t = 0; t < kClassicTabCount; ++t)
        if (dat == kClassicTableNames[t]) return gClassicTableHost && gClassic ? gClassicTableHost->entryName(t, e) : L"";
    return L"";
}
// Why a cell cannot change: a unit's shields, when the unit has none (as the form grays them); a weapon that no unit uses.
std::wstring classicTableCellLocked(const std::string& dat, int field, int e) {
    if (dat == kClassicTableNames[kClassicUnits] && field == 1 && gClassicTableHost && !gClassicTableHost->hasShields(e)) return L"This unit has no shields.";
    if (dat == kClassicTableNames[kClassicTableWeapons] && gClassic && classicWeaponUnit(e) < 0) return L"No unit uses this weapon.";
    return L"";
}
inline const bool kClassicTableNamesSet = (gDataMapRowName = classicTableRowName, gDataMapCellLocked = classicTableCellLocked, true);

// --check classictable: each tab's columns by their CSV names, each with the Data workspace's column of the same name
// (an import from a classic map into a project, and back, keeps each column), and the same shown unit (hit points).
std::string classicTableColumnsCheck() {
    std::string out;
    for (int t = 0; t < kClassicTableCount; ++t) {
        const DatSchema s = classicTableSchemaOf(t, 1);
        const DatSchema* p = DatSchema::find(classicTableDat(t));
        out += "classic table " + s.name + " -> " + classicTableDat(t) + ".dat:";
        if (!p) {
            out += " no such .dat (WRONG)\n";
            continue;
        }
        const std::vector<DataTableColumn> pc = dataTableColumns(*p);
        int wrong = 0;
        for (const DataTableColumn& c : dataTableColumns(s)) {
            const std::wstring key = dataColumnKey(s, c);
            out += " " + narrow(key);
            const int i = dataColumnNamed(*p, pc, key);  // (classic -> project)
            const DatField* pf = i < 0 ? nullptr : dataSchemaField(*p, pc[size_t(i)].field);
            const DatField* cf = dataSchemaField(s, c.field);
            const std::vector<DataTableColumn> sc = dataTableColumns(s);
            const bool back = i >= 0 && dataColumnNamed(s, sc, dataColumnKey(*p, pc[size_t(i)])) >= 0;  // (project -> classic)
            if (i < 0 || !back) out += " (WRONG: not a column of " + std::string(classicTableDat(t)) + ".dat)", ++wrong;
            else if (cf && pf && fieldShownScale(*cf) != fieldShownScale(*pf)) out += " (WRONG: another unit)", ++wrong;
        }
        out += wrong ? "\n" : " (all in the Data table)\n";
    }
    return out;
}
