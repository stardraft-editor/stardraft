// The names of the entries (portable, core.inc): moved from main.cpp. paletteItemName is the palette's label of a value
// (a terrain, a doodad, a sprite or a unit); entryName is the name of an entry of a .dat (the units' and the buttons' names
// come from the Data workspace, which stays in main.cpp).

AppState& shellState();
std::wstring projectUnitName(int u);  // core/data_model.inc: the project's name of the unit when its string is changed, else ""

std::wstring mapDataUnitName(int u);  // core/data_map.inc: the unit's new name in a Cosmonarchy map's data changes, else ""

// A unit's game name with its custom name `c`, in the format of Program options > Unit names.
std::wstring formatUnitName(const std::wstring& game, const std::wstring& c) {
    if (c.empty() || c == game || gDock.unitNames == 0) return game;
    return gDock.unitNames == 1 ? game + L" (" + c + L")" : gDock.unitNames == 2 ? c + L" (" + game + L")" : c;
}
// A unit's custom name (the map's unit settings), else "". The names are read once for each version of the map.
std::wstring unitCustomName(int u) {
    AppState& app = shellState();
    if (!app.ed || u < 0 || u >= kSettingUnits) return L"";
    static const Editor* forEd = nullptr;
    static uint64_t forRev = ~0ull;
    static std::vector<std::wstring> custom;
    if (forEd != app.ed.get() || forRev != app.ed->revision()) {
        forEd = app.ed.get(), forRev = app.ed->revision();
        custom.assign(kSettingUnits, L"");
        const UnitSettings s = app.ed->unitSettings();
        for (int i = 0; i < kSettingUnits; ++i)
            if (!s.units[size_t(i)].useDefault && s.units[size_t(i)].nameString) custom[size_t(i)] = widen(app.ed->unitSettingName(i));
    }
    return custom[size_t(u)];
}
// A unit's name with its custom name, as Program options > Unit names says (feedback #68).
std::wstring withCustomName(const std::wstring& game, int u) { return gDock.unitNames == 0 ? game : formatUnitName(game, unitCustomName(u)); }
// A unit's name: the game's, or the project's own, with its subtitle and its custom name (the Data workspace's names too).
std::wstring unitNameBeforeData(int u) {  // (without a new name of a Cosmonarchy map's data changes)
    AppState& app = shellState();
    if (!app.ed || u < 0 || u >= int(app.ed->unitTypes().size())) return L"";
    const UnitType& t = app.ed->unitTypes()[uint16_t(u)];
    // The project's name when its string is changed (Data > Strings, or Rename at the top of the unit's form).
    const std::wstring own = projectUnitName(u);
    return withCustomName((own.empty() ? widen(t.name) : own) + (t.subtitle.empty() ? L"" : L" (" + widen(t.subtitle) + L")"), u);
}
std::wstring unitDisplayName(int u) {
    std::wstring named = mapDataUnitName(u);  // (as the game shows it, also when Map data has a name)
    return named.empty() ? unitNameBeforeData(u) : named;
}
// All names of a unit, for a search (TRG-239): the game's, the project's own and the map's custom name, also those that
// Program options > Unit names does not show.
std::wstring unitSearchNames(int u) {
    AppState& app = shellState();
    if (!app.ed || u < 0 || u >= int(app.ed->unitTypes().size())) return L"";
    const UnitType& t = app.ed->unitTypes()[uint16_t(u)];
    std::wstring all = widen(t.name);
    for (const std::wstring& n : {widen(t.subtitle), projectUnitName(u), unitCustomName(u), mapDataUnitName(u)})
        if (!n.empty()) all += L" " + n;
    return all;
}

extern bool gHideBorderVariants;  // (core/panel_state.inc)
// The name of value `v` of a palette of `mode` (a floating or second palette can be of another mode than the map's).
std::wstring paletteItemNameOf(Mode mode, int v) {
    AppState& app = shellState();
    if (!app.ed || v < 0) return L"";
    if (mode == Mode::Terrain) {
        std::wstring name = widen(app.ed->terrainName(uint16_t(v)));
        if (gHideBorderVariants && IsomTerrainTable::isDynamic(uint16_t(v))) name = name.substr(0, name.rfind(L" (Dynamic)"));  // (the list has no other High Dirt)
        return name;
    }

    if (mode == Mode::Doodads) {
        const DoodadType* d = app.ed->doodadTypes().find(uint16_t(v));
        return d ? widen(app.ed->unitTypes().statText(d->groupString - 1u)) + L"  #" + std::to_wstring(v) : L"";
    }
    if (mode == Mode::Sprites && isUnitSpriteValue(v)) {  // a unit's sprite: the unit's name
        const uint16_t u = spriteValueId(v);
        return u < app.ed->unitTypes().size() ? (mapDataUnitName(u).empty() ? widen(app.ed->unitTypes()[u].name) : mapDataUnitName(u)) + L"  #" + std::to_wstring(u) : L"";
    }
    if (mode == Mode::Sprites) return entryName("sprites", v) + L"  #" + std::to_wstring(v);
    if (mode == Mode::Locations || v >= int(app.ed->unitTypes().size())) return L"";
    if (std::wstring named = mapDataUnitName(v); !named.empty()) return named;
    const UnitType& t = app.ed->unitTypes()[uint16_t(v)];
    return widen(t.name) + (t.subtitle.empty() ? L"" : L" (" + widen(t.subtitle) + L")");
}
// The name of value `v` of the map's mode's palette.
std::wstring paletteItemName(int v) { return paletteItemNameOf(shellState().mode, v); }
// The name of an entry: units from stat_txt.tbl, the rest from the generated lists ("" when unnamed).
std::wstring buttonSetName(int s);
int datEntries(const std::string& dat);
std::wstring entryName(const std::string& dat, int v) {
    if (dat == "units") return unitDisplayName(v);
    if (dat == "buttons") return v >= 0 && v < datEntries(dat) ? buttonSetName(v) : L"";
    const auto& names = DatSchema::entryNames(dat);
    return v >= 0 && v < int(names.size()) ? widen(names[size_t(v)]) : L"";
}
