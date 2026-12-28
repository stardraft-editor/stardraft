// The Overview of a mod and its saved values: the views in the tabs of the Mod page (views_mod_page.inc) that need the Campaign page's lists.
// The Overview has the parts of a mod, and under them everything that the mod changes (SCR-358).

// The References of the selected saved value (SCR-365).
class ModValueRefsHost final : public DataRefsHost {
public:
    std::vector<DataRefRow> refs(bool& shown) override {
        const stardraft::SavedValues& v = modSavedValues();
        shown = gModValues.selected >= 0 && gModValues.selected < int(v.values.size()) && modLens();
        return shown ? modValueRefs(v, gModValues.selected) : std::vector<DataRefRow>();
    }
    void goTo(const std::string& dat, int entry) override {
        if (dat == "setting:") return modSettingsGo(entry);
        const stardraft::SavedValues& v = modSavedValues();
        const auto& missions = gModCampaign.missions;
        const ModLens* l = modLens();
        const ModLens::Of* of = l && entry >= 0 && entry < int(missions.size()) ? l->of(missions[size_t(entry)].map) : nullptr;
        if (!of || gModValues.selected < 0 || gModValues.selected >= int(v.values.size())) return;
        // The tab of the mission with the value: the map (its triggers), the choices or the settings.
        const int unit = v.values[size_t(gModValues.selected)].unit, part = of->counts[0].count(unit) ? 1 : of->counts[1].count(unit) ? 2 : 3;
        setWorkspace(Workspace::Briefing), modCampaignShow(entry, -1), modCampaignPart(part);
    }
    bool travel(int) override { return false; }
};

struct ModHome {
    ModValueRefsHost host;
    DataRefsPage refs{host};
    ModChangesView changes;
    ModValuesView values;

    explicit ModHome(ModPageView& page) {
        page.hold(changes), page.hold(values), page.hold(refs);
        changes.onMission = [](int m) { setWorkspace(Workspace::Briefing), modCampaignShow(m, -1); };
        page.body = [this, &page](int tab, draw::Rect room) {
            const bool all = tab == ModSettingsPart::Overview;
            gModValues.shows = tab == ModSettingsPart::Values;
            changes.setVisible(all), values.setVisible(gModValues.shows);
            if (all) changes.bind(-1, ModChangesView::kAll), changes.setFrame(room);
            const bool used = gModValues.shows && gModValues.selected >= 0 && gModValues.selected < int(modSavedValues().values.size());
            const int side = page.width() - scale(260);
            refs.setVisible(used), refs.setFrame({side, room.top, page.width(), room.bottom});
            if (gModValues.shows) modCampaignList(), values.setFrame({room.left, room.top, std::min({room.right, room.left + scale(760), used ? side - scale(12) : room.right}), room.bottom});
        };
        page.changed = [] { return areas(); };
    }
    std::string state() const { return gModValues.shows ? values.state() + used() : changes.visible() ? changes.state() : ""; }
    std::string used() const {
        std::string t;
        for (const auto& r : modValueRefs(modSavedValues(), gModValues.selected)) t += (t.empty() ? "; used by: " : " | ") + narrow(r.group + L" / " + r.name);
        return t;
    }
    // The parts of the Overview that the mod changes, a bit each, in the page's order.
    static unsigned areas() {
        const ModLens* lens = modLens();
        const stardraft::GameMod* mod = activeGameMod();
        if (!lens || !mod) return 0;
        bool campaign = gModCampaign.own, data = false, screens = false, files = false;
        for (const auto& m : gModCampaign.missions) campaign |= m.modFiles;
        const auto& all = lens->mod->changes();
        for (int i = 0; i < int(all.size()); ++i) {
            const auto& ch = all[size_t(i)];
            if (ch.kind != stardraft::ModChange::Kind::File) data = true;
            else if (lens->owned.count(i) || modPluginFileName(ch.file) || modFileLower(ch.file) == "samase\\mtl.ini") continue;
            else (modFilesList() && modFileEditor(ch.file) == ModFileEdit::Screen ? screens : files) = true;
        }
        const bool ai = stardraft::ModFolderFiles(shellState().data, mod->folder()).has("scripts\\aiscript.bin");
        return unsigned(campaign) | unsigned(data) << 1 | unsigned(!mp::sections(gModPage.ini).empty()) << 2 | unsigned(screens) << 3 | unsigned(files) << 4 | unsigned(ai) << 5;
    }
};
