// The form of a new unit in a mod: the Overview, a unit's menu and File > Mod open it (docs/spec/game-mods.md SCR-382 and SCR-383). The unit: data_unit_new.inc.

struct ModUnitForm {
    CampaignFormView view;
    stardraft::kit::Dropdown *base, *maker;
    stardraft::kit::TextField *name, *graphics;
    std::vector<int> units, sets;  // of the items of the lists (sets: -1 is None)

    explicit ModUnitForm(int unit) {
        std::vector<stardraft::kit::DropdownItem> items;
        int at = 0;
        for (int u = 0; u < datEntries("units"); ++u) {
            if (datReserved("units", u)) continue;
            if (u == unit) at = int(units.size());
            units.push_back(u), items.push_back({datEntryName("units", u), -1, u});
        }
        base = &view.pick(tr(L"Based on"), std::move(items), at);
        base->searchable = true;
        name = &view.text(tr(L"Name"), L"");
        graphics = &view.text(tr(L"Graphics"), L"", {}, tr(L"Select graphics"), [] { return sdlArtFile().wstring(); });
        maker = &view.pick(tr(L"Made at"), {}, -1);
        maker->searchable = true;
        base->onChange = [this](int) { follow(); };
        follow();
    }
    int unit() const { return units[size_t(std::max(0, base->value()))]; }
    int set() const { return maker->value() < 0 ? -1 : sets[size_t(maker->value())]; }
    // What the unit in Based on has: the name and the graphics that the new one gets when the fields are empty, and where it is made.
    void follow() {
        const int u = unit();
        name->setPlaceholder(datEntryName("units", u)), graphics->setPlaceholder(datEntryName("units", u));
        sets = {-1};
        std::vector<stardraft::kit::DropdownItem> items{{tr(L"None")}};
        int now = 0;
        for (const int s : dataMakers(u)) {
            const bool room = dataFreePlace(s) > 0, own = dataMakesUnit(s, u);
            if (!room && !own) continue;
            if (room && own && !now) now = int(sets.size());
            sets.push_back(s), items.push_back({modButtonSetName(s) + (room ? std::wstring() : std::wstring(L" (") + tr(L"no free place") + L")")});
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
    while (shellRunCampaignForm(form.view, tr(L"New unit"), tr(L"Create"), nullptr)) {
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
