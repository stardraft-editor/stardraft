// The form of a new unit in a mod: the Overview, a unit's menu and File > Mod open it (docs/spec/game-mods.md SCR-382 and SCR-383). The unit: data_unit_new.inc.

struct ModUnitForm {
    RowsFormView view;
    stardraft::kit::Dropdown *base, *maker;
    stardraft::kit::TextField *name, *graphics;
    std::vector<int> units, sets;  // of the items of the lists (sets: -1 is None)
    std::vector<ListPickItem> makers;

    explicit ModUnitForm(int unit) {
        std::vector<stardraft::kit::DropdownItem> items;
        int at = 0;
        for (int u = 0; u < datEntries("units"); ++u) {
            if (datReserved("units", u)) continue;
            if (u == unit) at = int(units.size());
            units.push_back(u), items.push_back({datEntryName("units", u), -1, u});
        }
        base = &view.pick(tr(L"Based on"), std::move(items), at);
        base->pickItems([this] { choose(*base, tr(L"Based on"), entryItems("units"), units); });
        name = &view.text(tr(L"Name"), L"");
        graphics = &view.text(tr(L"Graphics"), L"", {}, tr(L"Select graphics"), [] { return sdlArtFile().wstring(); });
        maker = &view.pick(tr(L"Made at"), {}, -1);
        maker->pickItems([this] { choose(*maker, tr(L"Made at"), makers, sets); });
        base->onChange = [this](int) { follow(); };
        follow();
    }
    int unit() const { return units[size_t(std::max(0, base->value()))]; }
    int set() const { return maker->value() < 0 ? -1 : sets[size_t(maker->value())]; }
    // The list of a field, as every list of units and of button sets: a pick of `ids[i]` is the field's item i.
    static void choose(stardraft::kit::Dropdown& field, const std::wstring& title, const std::vector<ListPickItem>& items, const std::vector<int>& ids) {
        std::string to;
        if (!modSettingPick(field, {0, 0, field.width(), field.height()}, title, items, field.value() < 0 ? "" : std::to_string(ids[size_t(field.value())]), to)) return;
        const auto at = std::find(ids.begin(), ids.end(), std::atoi(to.c_str()));
        if (at == ids.end()) return;
        field.setValue(int(at - ids.begin()));
        if (field.onChange) field.onChange(field.value());
    }
    // What the unit in Based on has: the name and the graphics that the new one gets when the fields are empty, and where it is made.
    void follow() {
        const int u = unit();
        name->setPlaceholder(datEntryName("units", u)), graphics->setPlaceholder(datEntryName("units", u));
        sets = {-1}, makers = {{tr(L"None"), L"", "-1"}};
        std::vector<stardraft::kit::DropdownItem> items{{tr(L"None")}};
        int now = 0;
        for (const int s : dataMakers(u)) {
            const bool room = dataFreePlace(s) > 0, own = dataMakesUnit(s, u);
            if (!room && !own) continue;
            if (room && own && !now) now = int(sets.size());
            const std::wstring name = modButtonSetName(s) + (room ? std::wstring() : std::wstring(L" (") + tr(L"no free place") + L")");
            sets.push_back(s), items.push_back({name, -1, s});
            makers.push_back(ofKind({numberedLabel(s, name), L"", std::to_string(s), buttonSetUnit(s) >= 0 ? "units" : "", buttonSetUnit(s)}, "buttons"));
        }
        maker->setItems(std::move(items)), maker->setValue(now);
    }
};

void newModUnit() {
    dataCommitEdit();
    if (!activeGameMod()) return;
    sdlDataLoad();
    const DataModel& d = dataState();
    if (!d.mod || !datTable(datTabOf("units"))) return;
    const int open = d.datTab == datTabOf("units") ? d.entry : 0;
    ModUnitForm form(datReserved("units", open) ? 0 : open);
    while (shellRunRowsForm(form.view, tr(L"New unit"), tr(L"Create"), nullptr)) {
        const fs::path art = form.graphics->text();
        std::error_code ec;
        std::wstring why;
        if (!art.empty() && !fs::is_regular_file(art, ec)) why = tr(L"The file was not found: ") + art.wstring();
        else {
            const int u = dataMakeUnit({form.unit(), narrow(form.name->text()), form.set()}, why);
            if (u >= 0) {
                setWorkspace(Workspace::Data);
                if (!art.empty()) sdlArtImportSheet(art);
                return;
            }
            if (why.empty()) return;
        }
        shellErrorBox(why, tr(L"Could not create the unit"));
    }
}
