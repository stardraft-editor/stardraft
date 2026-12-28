// The Overview of a mod and its saved values: the views in the tabs of the Mod page (views_mod_page.inc) that need the Campaign page's lists.
// The Overview has the parts of a mod, and under them everything that the mod changes (SCR-358).

struct ModHome {
    ModChangesView changes;
    ModValuesView values;

    explicit ModHome(ModPageView& page) {
        page.hold(changes), page.hold(values);
        changes.onMission = [](int m) { setWorkspace(Workspace::Briefing), modCampaignShow(m, -1); };
        page.body = [this](int tab, draw::Rect room) {
            const bool all = tab == ModSettingsPart::Overview;
            gModValues.shows = tab == ModSettingsPart::Values;
            changes.setVisible(all), values.setVisible(gModValues.shows);
            if (all) changes.bind(-1, ModChangesView::kAll), changes.setFrame(room);
            if (gModValues.shows) modCampaignList(), values.setFrame({room.left, room.top, std::min(room.right, room.left + scale(760)), room.bottom});
        };
        page.changed = [] { return areas(); };
    }
    std::string state() const { return gModValues.shows ? values.state() : changes.visible() ? changes.state() : ""; }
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
