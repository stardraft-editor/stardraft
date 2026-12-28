// A new unit for a mod in one step (docs/spec/game-mods.md SCR-382 and SCR-383): a copy of a unit with a name, weapons of its own, and a button
// where it is made. Its form: views_mod_unit.inc.

struct NewUnit {
    int base = 0;
    std::string name;  // empty: the name of `base`
    int set = -1;      // the button set that gets its button; -1: none
};

// The first place of a button set's command card that no button has, or 0.
int dataFreePlace(int set) {
    bool taken[10] = {};
    for (const Button& b : dataExtras().buttons.set(set))
        if (b.pos < 10) taken[b.pos] = true;
    for (int p = 1; p < 10; ++p)
        if (!taken[p]) return p;
    return 0;
}

// The button of a set that makes `unit`, else one that makes a unit of the same kind (a building or not). -1: none.
int dataMakeButton(int set, int unit) {
    const auto building = [](int u) { return (datValue("units", "Special Ability Flags", u, 0) & 1) != 0; };
    const auto& all = dataExtras().buttons.set(set);
    int like = -1;
    for (int k = 0; k < int(all.size()); ++k) {
        static const std::set<uint32_t> makes = {0x4234B0, 0x423790, 0x423860, 0x423EB0, 0x423DD0, 0x423C50, 0x423D10};  // (make, morph and place: dat_extras.inc)
        const Button& b = all[size_t(k)];
        if (!makes.count(b.action) || b.actionArg >= datEntries("units")) continue;
        if (b.actionArg == unit) return k;
        if (like < 0 && building(b.actionArg) == building(unit)) like = k;
    }
    return like;
}
bool dataMakesUnit(int set, int unit) {
    const int k = dataMakeButton(set, unit);
    return k >= 0 && dataExtras().buttons.set(set)[size_t(k)].actionArg == unit;
}
// The button sets that can make a unit like `base`: the ones that make `base` come first.
std::vector<int> dataMakers(int base) {
    std::vector<int> out;
    for (int own = 1; own >= 0; --own)
        for (int s = 1; s < dataExtras().buttons.count(); ++s)
            if (dataMakeButton(s, base) >= 0 && dataMakesUnit(s, base) == (own == 1)) out.push_back(s);
    return out;
}

// The text of the new unit's button: the words of `like` (a button's text for the unit `of`) with the new name, and a hotkey that the set does not have.
std::string dataMakeText(int set, const std::string& like, int of, const std::string& name) {
    const auto plain = [](const std::string& s) {
        std::string t;
        for (const char c : s)
            if (static_cast<unsigned char>(c) >= 32) t += c;
        return t;
    };
    const auto lower = [](std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z') c = char(c + 32);
        return s;
    };
    const bool prefix = buttonPrefix(like);
    const std::string body = plain(prefix ? like.substr(2) : like), unit = plain(narrow(datEntryName("units", of)));
    // "Train Marine" for "Terran Marine": what is before the words that both end with.
    std::string verb;
    size_t same = 0;
    for (size_t n = 1; n <= std::min(body.size(), unit.size()) && lower(body.substr(body.size() - n)) == lower(unit.substr(unit.size() - n)); ++n)
        if (n == body.size() || body[body.size() - n - 1] == ' ') same = n;
    if (same) verb = body.substr(0, body.size() - same);
    else if (const size_t space = body.find(' '); space != std::string::npos && lower(unit).find(lower(body.substr(0, space))) == std::string::npos) verb = body.substr(0, space + 1);
    std::set<char> taken;
    for (const Button& b : dataExtras().buttons.set(set))
        if (b.enabledString && b.enabledString <= dataExtras().strings.count())
            if (const std::string& t = dataExtras().strings.text(b.enabledString - 1); buttonPrefix(t)) taken.insert(lower(t.substr(0, 1))[0]);
    char hot = 0;
    size_t at = std::string::npos;
    const std::string low = lower(name);
    for (size_t k = 0; k < low.size() && !hot; ++k)
        if (low[k] >= 'a' && low[k] <= 'z' && !taken.count(low[k])) hot = low[k], at = k;
    for (char c = 'a'; c <= 'z' && !hot; ++c)
        if (!taken.count(c)) hot = c;
    const std::string shown = at == std::string::npos ? name : name.substr(0, at) + "\x03" + name[at] + "\x01" + name.substr(at + 1);
    return stringWithButtonPrefix(verb + shown, hot ? hot : ' ', prefix ? like[1] : 1);
}

// Makes the unit, as one undo step, and opens it. Its number, or -1: `why` says why (empty: a box said it, or the user said no).
int dataMakeUnit(const NewUnit& n, std::wstring& why) {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    if (!d.mod || n.base < 0 || n.base >= datEntries("units") || datReserved("units", n.base)) return -1;
    if (n.set >= 0 && !dataFreePlace(n.set)) return why = tr(L"The command card has no free place: ") + modButtonSetName(n.set), -1;
    if (n.set >= 0 && x.buttons.set(n.set).size() >= size_t(ButtonSets::kMostButtons)) return why = tr(L"The button set is full"), -1;
    dataGoTo("units", n.base);
    d.history.beginGroup();
    const int u = dataAddEntry(n.base);
    DatTable* units = datTable(datTabOf("units"));
    DatTable* weapons = datTable(datTabOf("weapons"));
    if (u < 0 || !units || !weapons) return d.history.endGroup(), -1;
    std::string err;
    std::wstring left;  // what could not be made
    const std::string name = n.name.empty() ? narrow(datEntryName("units", n.base)) : n.name;
    if (!n.name.empty()) {
        int s = entryNameString("units", u);
        if (s <= 0) s = x.strings.add("FIRST_UNIT_STRING-" + std::to_string(u), 0) + 1;
        if (s > 0) x.strings.set(s - 1, n.name);
    }
    // Its weapons: a change of one then changes this unit only.
    std::map<uint32_t, uint32_t> own;
    for (const char* field : {"Ground Weapon", "Air Weapon"}) {
        const DatField* f = datFieldNamed("units", field);
        if (!f || !f->covers(u)) continue;
        const uint32_t was = units->value(*f, u);
        if (was >= uint32_t(weapons->schema().entries) || datReserved("weapons", int(was))) continue;
        if (!own.count(was)) {
            if (uint32_t(weapons->schema().entries) + 1 > f->maxValue() || !weapons->canAddEntry(err) || !weapons->addEntry(int(was), err)) {
                left = tr(L"The new unit has the weapon of the original");
                break;
            }
            const uint32_t to = uint32_t(weapons->schema().entries) - 1;  // (a file without the entry for "none" gets that one first)
            own[was] = to;
            const DatField* label = datFieldNamed("weapons", "Label");
            const int s = entryNameString("weapons", int(was));
            if (const int text = label && s > 0 ? x.strings.add("", s - 1) + 1 : 0; text > 0 && uint32_t(text) <= label->maxValue()) weapons->set(*label, int(to), uint32_t(text));
        }
        units->set(*f, u, own[was]);
    }
    if (const int turret = datValue("units", "Subunit 1", u, 228); left.empty() && turret >= 0 && turret < datEntries("units") && !datReserved("units", turret))
        left = tr(L"The turret of the new unit has the weapon of the original");
    // Its button, and the requirements of a unit that is made there.
    if (const int k = n.set < 0 ? -1 : dataMakeButton(n.set, n.base); k >= 0) {
        std::vector<Button> all = x.buttons.set(n.set);
        Button b = all[size_t(k)];
        const int like = b.actionArg;
        const std::string text = b.enabledString && b.enabledString <= x.strings.count() ? x.strings.text(b.enabledString - 1) : std::string();
        b.pos = uint16_t(dataFreePlace(n.set));
        if (const ButtonFunctionDef* c = ButtonSets::condition(b.condition); c && c->arg && std::string(c->arg) == "units" && b.conditionArg == like) b.conditionArg = uint16_t(u);
        b.actionArg = uint16_t(u);
        if (like != n.base) b.icon = uint16_t(datValue("units", "Command Icon", u, b.icon));
        if (const int s = x.strings.add("", std::max(0, b.enabledString - 1)) + 1; s > 0 && s <= 0xFFFF) x.strings.set(s - 1, dataMakeText(n.set, text, like, name)), b.enabledString = uint16_t(s);
        all.push_back(b), ButtonSets::sortPlaces(all);
        x.buttons.set(n.set, std::move(all));
        if (like != n.base) x.reqs.set(0, u, x.reqs.lists(0)[size_t(like)]);
    }
    dataRefCountsChanged();
    bool ok = dataSaved();
    if (const int tab = datTabOf("weapons"); !own.empty() && dataSaveTable(*weapons, err)) d.history.recordTable(tab, weapons->schema().entries - 1, weapons->bytes());
    else ok = ok && own.empty();
    d.history.endGroup();
    modRequirementsRead();
    dataPanesChanged();
    dataOpenAdded(u);
    if (ok) setMessage(left.empty() ? tr(L"Added unit ") + std::to_wstring(u) + L": " + widen(name) : left);
    return u;
}
