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
        changes.onTab = [&page] { page.toEnd(); };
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
    // What the mod changes, as the keys of the Overview's boxes and buttons: a .dat file's name, or the page's. What has no button
    // there (orders, sprites, wireframes, the game settings) counts for its box.
    static std::set<std::string> areas() {
        const ModLens* lens = modLens();
        const stardraft::GameMod* mod = activeGameMod();
        if (!lens || !mod) return {};
        // (each paint asks: made again only when something of it is another one)
        static std::string made;
        static std::set<std::string> on;
        const std::string now = narrow(mod->folder().wstring()) + "|" + std::to_string(gModLens.seen) + "|" + std::to_string(gModCampaign.seen) + "|" + std::to_string(modFilesList()) + "|" +
                                std::to_string(modSavedValues().values.size()) + "|" + gModPage.ini;
        if (std::exchange(made, now) == now) return on;
        on.clear();
        if (gModCampaign.own || std::any_of(gModCampaign.missions.begin(), gModCampaign.missions.end(), [](const auto& m) { return m.modFiles; })) on.insert("missions");
        if (!modSavedValues().values.empty()) on.insert("values");
        static const std::set<std::string> shown{"units", "weapons", "upgrades", "techdata", "buttons", "images", "icons", "colors", "sfxdata", "portdata", "strings"};
        const auto& all = lens->mod->changes();
        for (int i = 0; i < int(all.size()); ++i) {
            const auto& ch = all[size_t(i)];
            const std::string& dat = ch.at.first;
            const std::string file = modFileLower(ch.file);
            if (ch.kind != stardraft::ModChange::Kind::File) on.insert(shown.count(dat) ? dat : dat == "orders" ? "abilities" : "look");
            else if (lens->owned.count(i) || modPluginFileName(ch.file) || file == "samase\\mtl.ini" || file == "scripts\\aiscript.bin") continue;
            else if (file.ends_with(".scm") || file.ends_with(".scx")) continue;  // (the row of maps has them)
            else if (file == "rez\\gluhist.json" || file == "samase\\mtl_campaign.ini" || file == "arr\\mapdata.dat") on.insert("missions");
            else on.insert(file.ends_with(".ui.json") || modFileEditor(ch.file) == ModFileEdit::Screen ? "screens" : "files");
        }
        for (const auto& s : mp::sections(gModPage.ini)) {
            const auto of = [&](std::initializer_list<const char*> names) { return std::any_of(names.begin(), names.end(), [&](const char* n) { return s.name.starts_with(n); }); };
            on.insert(of({"upgrade"}) ? "effects" : of({"aura"}) ? "auras" : of({"sound_remaps", "info_message_remaps"}) ? "sounds" : of({"lighting", "render", "menu", "status_screen"}) ? "look" : "abilities");
        }
        if (stardraft::ModFolderFiles(shellState().data, mod->folder()).has("scripts\\aiscript.bin")) on.insert("aiscripts");
        return on;
    }
};
