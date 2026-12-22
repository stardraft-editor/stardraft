// Map data's Table view (the SDL program's part; the model is core/classic_table.inc, the view the Data workspace's
// core/views_data_table.inc): the table of the tab that shows, its rows' names and pictures, and its changes into the
// map (one undo step each, as a change in the form).

// A CSV file's place at first: the Documents folder.
static fs::path sdlClassicCsvFolder() { return shellDocumentsFolder(); }

class SdlClassicTableHost final : public DataTableViewHost {
public:
    DatTable* table() override {
        gClassicTableHost = &gSdlClassicHost;
        return gClassic ? classicTable(classicTableTab()) : nullptr;
    }
    const std::vector<int>& rows() override {
        rows_.clear();
        if (gClassic)
            for (int e = 0; e < classicTableEntries(classicTableTab()); ++e) rows_.push_back(e);
        return rows_;
    }
    bool rowsPicked() override { return false; }
    int openEntry() override {
        if (!gClassic) return -1;
        return classicTableTab() == kClassicTableWeapons ? gClassicWeaponEntry : gClassic->entry[gClassic->tab];
    }
    draw::Image icon(int e) override {  // (a unit: its picture; a weapon, an upgrade or a tech: its icon)
        if (!gClassic || !gClassic->def) return {};
        const int tab = classicTableTab();
        if (tab == kClassicUnits) return sdlDataImage({DataPicture::Unit, e});
        const SettingDefaults& d = *gClassic->def;
        const uint16_t frame = tab == kClassicTableWeapons ? d.weaponIcon[size_t(e)] : tab == kClassicUpgrades ? d.upgradeIcon[size_t(e)] : d.techIcon[size_t(e)];
        return frame >= 0xFFFF ? draw::Image{} : sdlDataImage({DataPicture::IconFrame, int(frame)});
    }
    draw::Image refIcon(const std::string&, uint32_t) override { return {}; }
    std::wstring note(const DatField&, uint32_t) override { return L""; }
    std::vector<ListPickItem> dropdownItems(const DatField&, uint32_t) override { return {}; }
    bool choose(const DatField&, uint32_t, draw::Rect, uint32_t&, const std::wstring&) override { return false; }
    void saved(const std::wstring& what) override {
        setMessage(what);
        // (after the table's handler: the map's change can make the page's views again, an undo before it read again)
        // The changes are taken now; an old copy (an undo just before) reads the map first, then they go in.
        const int tab = gClassic ? classicTableTab() : 0;
        shellPost([tab, edits = classicTableEdits(tab)] {
            if (const SdlCopy* c = sdlOpenCopy(); c && gState.ed && c->revision != gState.ed->revision()) sdlMapPageReload();
            if (gClassic && classicTableApply(tab, edits)) gSdlClassicHost.changed();  // (into the map: one undo step)
            if (gSdlPage.classicTable) gSdlPage.classicTable->invalidate();
        });
    }
    void open(int e) override {  // a row's number or name: the entry's form (a weapon: the form of the unit that holds its values)
        if (!gClassic) return;
        int tab = classicTableTab();
        if (tab == kClassicTableWeapons) {
            const int u = classicWeaponUnit(e);
            if (u < 0) return setMessage(L"No unit uses this weapon");
            gClassicWeaponEntry = e, tab = gClassic->tab = kClassicUnits, e = u;
        }
        sdlClassicSetTable(false);
        if (gSdlPage.classic[tab]) gSdlPage.classic[tab]->select(e);
    }
    void importCsv() override {
        DatTable* t = table();
        if (!t || !gClassic) return;
        const int tab = classicTableTab();
        sdlTableImportCsv(*t, sdlClassicCsvFolder(), std::wstring(L"the map's ") + (tab == kClassicTableWeapons ? L"Weapons" : kClassicTabNames[tab]),
                          [this] { saved(L""); });
        if (gSdlPage.classicTable) gSdlPage.classicTable->invalidate();
    }
    void exportCsv() override {
        const DatTable* t = table();
        if (!t || !gSdlPage.classicTable) return;
        std::wstring stem = widen(t->schema().name);
        std::replace(stem.begin(), stem.end(), L' ', L'_');
        sdlTableExportCsv(*t, gSdlPage.classicTable->columns(), rows(), sdlClassicCsvFolder(), stem);
    }
    void status(const std::wstring& text) override { setMessage(text); }
    bool travel(int) override { return false; }
    bool editGameText(draw::Rect, const std::wstring&, std::string&) override { return false; }  // (names: in the form)
    void menu(draw::Point pt, const MenuModel& items, std::function<void(int)> pick) override {
        if (gSdlPage.classicTable) sdlDataMenu(*gSdlPage.classicTable, pt, items, std::move(pick), L"Map data table");
    }
    bool pickMany(const std::wstring& title, std::vector<ListPickItem> items, std::set<std::string>& checked, draw::Point pt,
                  std::function<void(const std::string&, bool, std::set<std::string>&)> toggle) override {
        if (!gSdlPage.classicTable) return false;
        ListPickView v(title, std::move(items), "");
        if (toggle) v.setLive(checked, shellTr(L"Close"), std::move(toggle));
        else v.setMulti(checked, shellTr(L"Set"));
        const draw::Point o = gSdlPage.classicTable->origin();
        if (!runListPick(v, {o.x + pt.x, o.y + pt.y})) return false;
        checked = v.checked();
        return true;
    }

private:
    std::vector<int> rows_;
};
SdlClassicTableHost gSdlClassicTableHost;
DataTableView& sdlClassicTableView() {
    static DataTableView view(gSdlClassicTableHost);
    return view;
}
