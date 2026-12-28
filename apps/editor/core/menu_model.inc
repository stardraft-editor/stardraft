// The menu bar as data (research/ports/MAC-BUILD-PLAN.md step 5): each menu's items in order, with their texts, ids and
// flags. main.cpp's buildMenu makes the Win32 menu from it (toHmenu); the kit's MenuBar can show the same model.

bool gSymmetryOptionsVisible = false;  // Window visibility is local to this editor session.
void toggleSymmetryOptions();
bool gOverlaysVisible = false;  // View > Display > Display options shows (sdl_overlays_panel.inc)
void toggleOverlaysWindow();

struct MenuItem {
    enum class Kind : uint8_t { Command, Separator, Popup };
    Kind kind = Kind::Command;
    std::wstring label;     // the text without the shortcut; an & marks the access key
    std::wstring shortcut;  // shown after the label (Ctrl+N): empty for none
    int id = 0;             // a command's id (0 for a separator or a popup)
    bool checked = false, grayed = false;
    bool reason = false;    // a grayed item whose text says why it cannot be changed (the host marks it)
    std::string recent;     // a popup the host fills at run time: "maps" or "projects" (the recent lists)
    std::vector<MenuItem> items;  // a popup's items
};

using MenuModel = std::vector<MenuItem>;

// The command's Win32 id (the menu and accelerator ids of the command table, core/map_commands.inc).
int nativeCommandId(const std::string& id) {
    for (const auto& [native, name] : gCommandIds)
        if (name == id) return native;
    return 0;
}

// The menu bar as data: each menu's items in order (core/menu_model.inc). The Mode menu and the View items come from the
// command table (commands.inc); the recent lists, the feedback glyph and the icons are the Win32 menu's own (buildMenu).
void menuCommand(MenuModel& m, const char* id) {
    if (const stardraft::Command* c = gCommands.find(id)) {
        MenuItem it;
        it.id = nativeCommandId(id), it.label = widen(c->label);
        m.push_back(std::move(it));
    }
}
void menuCommands(MenuModel& m, const char* menu) {
    for (const stardraft::Command* c : gCommands.inMenu(menu)) {
        MenuItem it;
        it.id = nativeCommandId(c->id), it.label = widen(c->label);
        m.push_back(std::move(it));
    }
}
MenuItem menuItem(int id, std::wstring label, std::wstring shortcut = {}, bool grayed = false, bool checked = false, bool reason = false) {
    MenuItem it;
    it.id = id, it.label = std::move(label), it.shortcut = std::move(shortcut);
    it.grayed = grayed, it.checked = checked, it.reason = reason;
    return it;
}
MenuItem menuSeparator() {
    MenuItem it;
    it.kind = MenuItem::Kind::Separator;
    return it;
}
// Edit > Arrange's items (the Edit menu, the map's menu): align, equal spaces, the shapes.
MenuModel arrangeMenuModel() {
    MenuModel m;
    menuCommands(m, "Edit/Arrange");
    for (size_t at : {size_t(8), size_t(6), size_t(3)})  // (from the end: the places stay)
        if (m.size() > at) m.insert(m.begin() + at, menuSeparator());
    return m;
}
MenuItem menuPopup(std::wstring label, MenuModel items, std::string recent = {}) {
    MenuItem it;
    it.kind = MenuItem::Kind::Popup;
    it.label = std::move(label), it.items = std::move(items), it.recent = std::move(recent);
    return it;
}

std::vector<std::pair<int, std::wstring>> railMenuItems();  // (core/views_rail.inc: the side bar's items)

// The menu items' shortcuts from the keymap (core/keymap.inc: a fixed key first, else the first key of the command); an
// item that has a text of its own keeps it (View > Workspaces' Ctrl+1 to 9, View > Quick access > Pie palette's "Space (held)").
void assignMenuKeys(MenuModel& items) {
    for (MenuItem& it : items) {
        if (it.kind == MenuItem::Kind::Popup) assignMenuKeys(it.items);
        else if (it.kind == MenuItem::Kind::Command && it.id && it.shortcut.empty() && !it.reason) it.shortcut = keymapMenuText(it.id);
    }
}

MenuModel buildMenuModel() {
    MenuModel project{menuItem(ID_PROJ_NEW, L"&New EUD project"),
                      menuItem(ID_PROJ_OPEN, L"&Open project\x2026"),
                      menuItem(ID_PROJ_FROMMAP, L"Convert &map to project\x2026"),
                      menuSeparator(),
                      menuItem(ID_PROJ_COMPILE, L"&Build"),
                      menuItem(ID_PROJ_ADDSCRIPT, L"&Add script\x2026"),
                      menuItem(ID_PROJ_ADDMUSIC, L"Add m&usic\x2026"),
                      menuItem(ID_PROJ_ADDDOTS, L"Add do&t images\x2026"),
                      menuItem(ID_PROJ_FOLDER, L"Open project &folder"),
                      menuSeparator(),
                      menuItem(ID_PROJ_SETTINGS, L"Project &settings")};
    // File > New: the start page's cards, in their order (Cosmonarchy map first when the mod is installed), then the
    // start page itself.
    MenuModel newItems{menuItem(ID_FILE_NEWCLASSIC, L"C&lassic map"),
                       menuItem(ID_PROJ_NEW, L"&EUD project"),
                       menuSeparator(),
                       menuItem(ID_FILE_NEW, L"Start &page")};
    if (cmbwInstalled()) newItems.insert(newItems.begin(), menuItem(ID_CMBW_NEW, L"&Cosmonarchy map"));
    MenuModel file{menuPopup(L"&New", newItems),
                   menuItem(ID_FILE_OPEN, L"&Open\x2026"),
                   menuPopup(L"&Reopen as", {menuItem(ID_FILE_REOPEN_SCR, L"StarCraft: &Remastered map"), menuItem(ID_FILE_REOPEN_SC, L"StarCraft &1.16.1 map"),
                                             menuItem(ID_CMBW_OPEN, L"&Cosmonarchy map"),
                                             menuItem(ID_FILE_REOPEN_MOD, L"StarCraft: Remastered map with &mod\x2026")}),  // (Cosmonarchy map: the mod installed, removed below)
                   menuItem(ID_QUICKOPEN, L"&Quick open\x2026"),
                   menuPopup(L"Recent &maps", {}, "maps"),  // (the lists are filled by refreshRecentMenus)
                   menuPopup(L"Recent pro&jects", {}, "projects"),
                   menuSeparator(),
                   menuPopup(L"&Project", project),  // EUD projects: new, open, build, settings
                   menuPopup(L"Mo&d (experimental)", {menuItem(ID_GAMEMOD_NEW, L"&New mod\x2026"),  // a StarCraft: Remastered mod's folder (sdl_project.inc)
                                                      menuItem(ID_GAMEMOD_OPEN, L"&Open mod\x2026"),
                                                      menuSeparator(),
                                                      menuItem(ID_GAMEMOD_NEWUNIT, L"New &unit\x2026"),
                                                      menuItem(ID_GAMEMOD_NEWMAP, L"New ma&p"),  // (with the tab's mod: core/mod_maps.inc)
                                                      menuItem(ID_GAMEMOD_OPENMAP, L"Open map with mod\x2026"),
                                                      menuItem(ID_GAMEMOD_SHOW, L"&Go to mod"),  // (from a map with a mod: the mod's own tab)
                                                      menuSeparator(),
                                                      menuItem(ID_GAMEMOD_START, L"&Start mod"),  // (through Samase: stardraft/mod_loader.h)
                                                      menuItem(ID_GAMEMOD_BUILD, L"&Build program"),
                                                      menuItem(ID_GAMEMOD_PACK, L"Build program &as\x2026"),
                                                      menuItem(ID_GAMEMOD_LOADER, L"&Download Samase\x2026"),
                                                      menuSeparator(),
                                                      menuItem(ID_GAMEMOD_EXPORT, L"&Export mod\x2026"),
                                                      menuItem(ID_GAMEMOD_FOLDER, L"Open mod &folder")}),
                   menuPopup(L"&Import", {menuItem(ID_PROJ_IMPORT, L"&EUD project (experimental)\x2026"),  // EUD Editor 3 and 2, euddraft (core/views_import_project.inc)
                                          menuItem(ID_FILE_SCMSCX, L"&Map from SCMSCX\x2026")}),  // maps from scmscx.com (sdl_scmscx.inc)
                   menuPopup(L"&Campaign", {menuItem(ID_CAMPAIGN_NEW, L"&New campaign\x2026"),  // (roadmap R25; core/views_campaign.inc)
                                            menuItem(ID_CAMPAIGN_OPEN, L"&Open campaign\x2026"),
                                            menuItem(ID_CAMPAIGN_SHOW, L"&Show campaign")}),
                   menuSeparator(),
                   menuItem(ID_FILE_SAVE, L"&Save"),
                   menuItem(ID_FILE_SAVEAS, L"Save &as\x2026"),
                   menuItem(ID_FILE_EXPORTMAP, L"Expor&t map\x2026"),
                   menuItem(ID_FILE_EXPORTIMAGE, L"&Export map image\x2026"),
#if !defined(STARDRAFT_COLLAB) || STARDRAFT_COLLAB  // (shown with collabUi: below)
                   menuSeparator(),
                   menuPopup(L"Colla&borative editing (experimental)", {menuItem(ID_COLLAB_SHARE, L"&Invite\x2026"),
                                                         menuItem(ID_COLLAB_JOIN, L"&Join session\x2026")}),
#endif
                   menuSeparator(),
                   menuItem(ID_FILE_CLOSE, L"&Close"),
                   menuItem(ID_FILE_CLOSEALL, L"Close a&ll"),
                   menuSeparator(),
                   menuItem(ID_FILE_EXIT, L"E&xit")};
    if (!gameMods()) {  // (not in the public builds yet)
        std::erase_if(file, [](const MenuItem& it) { return !it.items.empty() && it.items.front().id == ID_GAMEMOD_NEW; });
        for (MenuItem& it : file) std::erase_if(it.items, [](const MenuItem& sub) { return sub.id == ID_FILE_REOPEN_MOD; });
    }
    if (!campaigns()) std::erase_if(file, [](const MenuItem& it) { return !it.items.empty() && it.items.front().id == ID_CAMPAIGN_NEW; });  // (the same)
    if (!cmbwInstalled())
        for (MenuItem& it : file)
            if (!it.items.empty() && it.items.front().id == ID_FILE_REOPEN_SCR)
                std::erase_if(it.items, [](const MenuItem& sub) { return sub.id == ID_CMBW_OPEN; });
    if (kCollab && !collabUi())  // (File > Collaborative editing and the separator over it: hidden, ids.inc)
        for (size_t i = 0; i < file.size(); ++i)
            if (!file[i].items.empty() && file[i].items.front().id == ID_COLLAB_SHARE) {
                file.erase(file.begin() + std::ptrdiff_t(i));
                if (i > 0 && file[i - 1].kind == MenuItem::Kind::Separator) file.erase(file.begin() + std::ptrdiff_t(i - 1));
                break;
            }
    MenuModel edit{menuItem(ID_EDIT_UNDO, L"&Undo"),
                   menuItem(ID_EDIT_REDO, L"&Redo"),
                   menuItem(ID_EDIT_HISTORY, L"Undo &history\x2026"),
                   menuSeparator(),
                   menuItem(ID_EDIT_CUT, L"Cu&t"),
                   menuItem(ID_EDIT_COPY, L"&Copy"),
                   menuItem(ID_EDIT_PASTE, L"&Paste"),
                   menuItem(ID_EDIT_DUPLICATE, L"&Duplicate"),
                   menuItem(ID_EDIT_DELETE, L"De&lete"),
                   menuItem(ID_EDIT_SELECTALL, L"Select &all"),
                   menuSeparator()};
    if (devFeatures())  // (History: the undo steps, and the versions that the map keeps)
        edit[2] = menuPopup(L"&History", {menuItem(ID_EDIT_HISTORY, L"Undo &history\x2026"), menuItem(ID_MAP_HISTORY, L"&Map history\x2026")});
    {
        MenuModel arrange;
        menuCommand(arrange, "edit.snapToGrid");
        arrange.push_back(menuSeparator());
        for (MenuItem& it : arrangeMenuModel()) arrange.push_back(std::move(it));
        edit.push_back(menuPopup(L"Arran&ge", arrange));
    }
    edit.push_back(menuPopup(L"T&riggers", {menuItem(ID_TRIG_FIND, L"&Find in triggers\x2026"), menuItem(ID_CT_TEXT, L"Edit triggers as te&xt")}));
    edit.push_back(menuItem(ID_EDIT_RENAME, activeGameMod() ? L"Re&name mission" : L"Re&name location"));
    menuCommand(edit, "edit.resizeMap");
    // The Tools menu: the checks of the map, doodads where they fit (roadmap R37), the map revealers and the simulation.
    MenuModel tools{menuItem(ID_SCEN_CHECK, L"&Check map")};
    {
        menuCommand(tools, "scen.checkPathing");
        menuCommand(tools, "area.draw");  // (the area's Measure tools; the ruler, Measure line, is in the tool strip)
        tools.push_back(menuSeparator());
        MenuModel decorate;
        menuCommands(decorate, "Edit/Decorate");
        decorate.push_back(menuSeparator());
        menuCommand(decorate, "edit.decorate.options");
        tools.push_back(menuPopup(L"&Decorate terrain", decorate));
        if (tabHasLightSettings()) menuCommand(tools, "tools.modLight");  // (the open map's mod has mtl: sdl_light_card.inc)
        tools.push_back(menuSeparator());  // the map revealers (Discord feedback #125)
        menuCommand(tools, "edit.revealers.place");
        menuCommand(tools, "edit.revealers.removeAll");
#ifdef STARDRAFT_SIMULATION
        tools.push_back(menuSeparator());  // (experimental: the game simulated, in a submenu with the bar's commands)
        MenuModel simulation;
        menuCommand(simulation, "edit.simulate.mining");
        menuCommand(simulation, "edit.simulate.rush");
        menuCommand(simulation, "edit.simulate.combat");
        simulation.push_back(menuSeparator());
        for (const char* id : {"sim.play", "sim.restart", "sim.skip", "sim.slower", "sim.faster"}) menuCommand(simulation, id);
        simulation.push_back(menuSeparator());
        for (const char* id : {"sim.settings", "sim.close"}) menuCommand(simulation, id);
        tools.push_back(menuPopup(L"&Simulation (experimental)", simulation));
#endif
    }
    // The View menu: what the map shows (its graphics, grid, overlays and content), how much of it, the panels round it, the
    // workspaces. Each group of more than two is a submenu, so that the menu stays short.
    MenuModel view;
    {
        MenuModel graphics;
        for (const char* id : {"view.hd2", "view.hd", "view.sd", "view.carbot"}) menuCommand(graphics, id);
        graphics.push_back(menuSeparator());
        menuCommand(graphics, "view.stars");
        graphics.push_back(menuSeparator());
        graphics.push_back(menuItem(ID_OPT_ANIMATE, L"A&nimate units"));         // (the units' idle animations on the map)
        graphics.push_back(menuItem(ID_OPT_ANIMATESPRITES, L"Animate s&prites"));  // (the map's sprites play their iscript)
        if (activeProject()) menuCommands(graphics, "View/Edited graphics");  // (an EUD project's .dat edits on the map: core/map_scene.inc)
        if (tabLighting()) menuCommand(graphics, "view.modLight");  // (the open map's mod has a light: core/mod_maps.inc)
        view.push_back(menuPopup(L"Grap&hics", graphics));
    }
    {  // Grid: Show grid, then the grid's sizes (GitHub feedback #87)
        MenuModel grid;
        menuCommand(grid, "view.grid");
        grid.push_back(menuSeparator());
        for (int k = 0; k < int(std::size(kGridPresets)); ++k)
            grid.push_back(menuItem(ID_GRID_SIZE + k, std::to_wstring(kGridPresets[k].px) +
                                                          (kGridPresets[k].py ? L" x " + std::to_wstring(kGridPresets[k].py) : std::wstring()) + tr(L" pixels") +
                                                          (*kGridPresets[k].tiles ? L" (" + std::wstring(tr(kGridPresets[k].tiles)) + L")" : std::wstring())));
        grid.push_back(menuSeparator());
        grid.push_back(menuItem(ID_GRID_CUSTOM, L"&Custom\x2026"));
        view.push_back(menuPopup(L"&Grid", grid));
    }
    {  // what shows over the map: the town areas, the pathing (core/pathing_layer.inc), the terrain flags
       // (core/terrain_flags_layer.inc), the ranges of the selected units
        // (first the overlays that are on or off, then those with views: a submenu each, whose item that is on turns off
        // when it is clicked again; then Turn off all overlays)
        // (in groups by what they answer, as the Overlays window has them: the ground, building, movement, the map, the
        // terrain checks)
        MenuModel overlays;
        menuCommand(overlays, "view.overlays.window");
        overlays.push_back(menuSeparator());
        for (const char* id : {"view.flags.walkable", "view.flags.height", "view.flags.sightHeight", "view.flags.blocksview", "view.flags.cover"}) menuCommand(overlays, id);
        overlays.push_back(menuSeparator());
        for (const char* id : {"view.flags.buildable", "view.flags.creep"}) menuCommand(overlays, id);
        overlays.push_back(menuSeparator());
        MenuModel pathing;
        menuCommands(pathing, "View/Pathing");
        overlays.push_back(menuPopup(L"&Pathing", pathing));
        {  // the sight and the weapon ranges of the selected units (Units mode), all or each kind (GitHub feedback #109)
            MenuModel ranges;
            menuCommand(ranges, "view.ranges");
            ranges.push_back(menuSeparator());
            menuCommands(ranges, "View/Unit vision and ranges");
            overlays.push_back(menuPopup(L"&Unit vision and ranges", ranges));
        }
        menuCommands(overlays, "View/Psi power");  // (core/psi_power.inc)
        overlays.push_back(menuSeparator());
        overlays.push_back(menuItem(ID_VIEW_TOWNS, L"Town a&reas"));
        menuCommands(overlays, "View/Fog");  // (core/fog_layer.inc)
        menuCommands(overlays, "View/Resource distance");  // (core/resource_zones.inc)
        overlays.push_back(menuSeparator());
        for (const char* id : {"view.flags.doodads", "view.flags.isom"}) menuCommand(overlays, id);
        overlays.push_back(menuSeparator());
        menuCommand(overlays, "view.overlays.off");
        view.push_back(menuPopup(L"Displa&y", overlays));
    }
    {  // the map's layers that show (GitHub feedback #117)
        MenuModel layers;
        menuCommands(layers, "View/Layers");
        layers.push_back(menuItem(ID_VIEW_LOCATIONS, L"&Locations"));
        layers.push_back(menuItem(ID_VIEW_HIDDENLOCS, L"&Hidden locations"));
        view.push_back(menuPopup(L"Map conten&t", layers));
    }
    view.push_back(menuSeparator());
    // (Smooth zoom and Smooth pan: Program options > Map; Show key hints: Program options > Appearance; set once and left)
    {
        MenuModel zoom;
        for (const char* id : {"view.zoomIn", "view.zoomOut", "view.actualSize", "view.fit"}) menuCommand(zoom, id);
        view.push_back(menuPopup(L"&Zoom", zoom));
    }
    menuCommand(view, "view.gameView");
    menuCommand(view, "view.mapOnly");
    view.push_back(menuSeparator());
    {  // the panels and bars round the map, and each mode's palette in a window of its own (core/dock_prefs.inc, kFloatPalNames)
        MenuModel panels;
        for (const char* id : {"view.minimap", "view.inspector", "view.selectionBar", "view.unitsList"}) menuCommand(panels, id);
        panels.push_back(menuItem(ID_VIEW_LOG, L"&Log"));
        if (devFeatures()) menuCommand(panels, "view.timeline");
        panels.push_back(menuSeparator());
        MenuModel floating;
        menuCommands(floating, "View/Floating palettes");
        if (!mapLayersShown()) std::erase_if(floating, [](const MenuItem& it) { return it.id == ID_VIEW_FLOATPAL + int(Mode::Layers); });
        panels.push_back(menuPopup(L"Floating palette&s", floating));
        menuCommand(panels, "view.resetPanels");
        view.push_back(menuPopup(L"&Panels", panels));
    }
    bool collabMapShared();  // (sdl_collab.inc: in a session; without the entry points (collabUi), the item only then)
    if (collabUi() || (kCollab && collabMapShared()))  // (collaborative editing: their views, and a mark on their changes)
        view.push_back(menuPopup(L"Colla&borators", {menuItem(ID_COLLAB_MINIMAP, L"Colla&borators on minimap"), menuItem(ID_COLLAB_FLASHES, L"Collaborators' cha&nges")}));
    // (Space is held on the map: the text says it, no key of the menu's; Find command: each menu item, on or off: sdl_menus.inc)
    view.push_back(menuPopup(L"&Quick access", {menuItem(ID_QUICKPICK, L"&Quick picker\x2026"), menuItem(ID_PIE_PALETTE, L"Pie palett&e", L"Space (held)"), menuItem(ID_COMMANDS, L"Find &command\x2026")}));
#ifndef NDEBUG  // the control kit is for developers: only in debug builds (the kit: datashot opens it in any build)
    view.push_back(menuItem(ID_VIEW_KIT, L"Control &kit"));
#endif
    view.push_back(menuSeparator());
    {  // the side bar's items, in its order, with their keys (Ctrl+n: the n-th item; core/views_rail.inc)
        MenuModel workspaces;
        int n = 0;
        for (const auto& [id, name] : railMenuItems()) {
            ++n;
            workspaces.push_back(menuItem(id, L"&" + name, n <= 9 ? L"Ctrl+" + std::to_wstring(n) : L""));
        }
        // The workspaces' own views (gray outside them).
        workspaces.push_back(menuSeparator());
        workspaces.push_back(menuItem(ID_DATA_ENTRY, L"&Entry view"));
        workspaces.push_back(menuItem(ID_DATA_TABLE, L"&Table view"));
        workspaces.push_back(menuItem(ID_VIEW_TRIGCODE, L"Trigger &code pane"));
        menuCommands(workspaces, "View/Workspaces");  // Compact trigger list
        view.push_back(menuPopup(L"&Workspaces", workspaces));
    }
    MenuModel mode, terrainTools;
    menuCommands(mode, "Mode");
    if (!mapLayersShown()) std::erase_if(mode, [](const MenuItem& it) { return it.id == ID_MODE_LAYERS; });
    menuCommands(terrainTools, "Mode/Terrain tools");
    MenuModel layerCommands;
    menuCommands(layerCommands, "Mode/Layer");
    terrainTools.insert(terrainTools.end() - 1, menuSeparator());  // (before Next)
    mode.push_back(menuSeparator());
    mode.push_back(menuPopup(L"Te&rrain tools", terrainTools));
    if (mapLayersShown()) mode.push_back(menuPopup(L"La&yer", layerCommands));
    // (No Scenario menu: Map properties, Players and forces, Map data and Classic triggers are the side bar's items
    // (their keys: Ctrl+1 to Ctrl+9; Players and forces is part of Properties), and the checks are in Tools.)
    // Options: the snap and placement rules of units and of doodads (a submenu each), the sprites' and the locations'
    // own items, the terrain copy, then the program options (the window).
    auto placeItems = [](int fit, int nearest, int anywhere) {
        return MenuModel{menuItem(fit, L"Place &only where valid"), menuItem(nearest, L"&Move to nearest valid place"),
                         menuItem(anywhere, L"Place &anywhere"), menuSeparator()};
    };
    auto append = [](MenuModel& to, MenuModel&& from) {
        for (MenuItem& it : from) to.push_back(std::move(it));
    };
    MenuModel units, doodads;
    units.push_back(menuItem(ID_SNAP_UNITS, L"&Snap units to grid"));
    units.push_back(menuItem(ID_OPT_SNAPBUILDINGS, L"Snap &buildings to tiles"));
    units.push_back(menuSeparator());
    append(units, placeItems(ID_OPT_STRICT, ID_OPT_SNAPVALID, ID_OPT_ILLEGAL));
    units.push_back(menuItem(ID_OPT_STACK, L"Allow sta&cking"));
    units.push_back(menuItem(ID_OPT_RESDIST, L"Enfo&rce resource distance"));
    units.push_back(menuItem(ID_OPT_RANDOMFACING, L"Ran&dom unit direction"));
    units.push_back(menuItem(ID_OPT_DRAGBACK, L"Return dra&gged units to valid place"));
    units.push_back(menuItem(ID_OPT_MANYSTARTS, L"A&llow extra start locations"));
    append(doodads, placeItems(ID_DOODAD_FIT, ID_DOODAD_NEAREST, ID_DOODAD_ANYWHERE));
    doodads.push_back(menuItem(ID_DOODAD_KEEP, L"&Keep doodads when painting"));
    doodads.push_back(menuItem(ID_DOODAD_TO_TERRAIN, L"Auto &convert to terrain"));
    MenuModel options{menuPopup(L"&Units", units),
                      menuPopup(L"&Doodads", doodads),
                      menuItem(ID_SNAP_SPRITES, L"&Snap sprites to grid"),
                      menuItem(ID_SNAP_LOCATIONS, L"Snap &locations to grid"),
                      menuSeparator(),
                      menuItem(ID_OPT_LOCWRAP, L"&Wrap location names"),
                      menuItem(ID_OPT_DRAGOBJECTS, L"D&rag to move objects"),
                      menuSeparator(),
                      menuItem(ID_TERRAIN_TOPROTECTED, L"Paint &to protected terrain"),
                      menuItem(ID_EDIT_TERRAINUNITS, L"Terrain copy includes u&nits"),
                      menuItem(ID_EDIT_TERRAINDOODADS, L"Terrain copy includes d&oodads"),
                      menuSeparator(),
                      menuItem(ID_OPT_WINDOW, L"&Program options\x2026")};
    MenuModel help{menuItem(ID_HELP_DOCS, L"&Documentation"),
                   menuSeparator(),
                   menuItem(ID_HELP_FEEDBACK, L"Report &feedback\x2026"),
                   menuItem(ID_HELP_ISSUE, L"Report &issue on GitHub"),
                   menuItem(ID_HELP_DISCORD, L"&Join Discord"),
                   menuItem(ID_HELP_GITHUB, L"StarDraft 2 on &GitHub"),
                   menuSeparator(),
                   menuItem(ID_HELP_WHATSNEW, L"&Release notes"),
                   menuItem(ID_HELP_UPDATES, L"Check for &updates"),
                   menuSeparator(),
                   menuItem(ID_HELP_CREDITS, L"&Credits"),
                   menuItem(ID_HELP_ABOUT, L"&About StarDraft 2")};
    if (cmbwInstalled()) {  // (the mod installed: its own tools, a submenu at the end of Tools)
        MenuModel cosmonarchy;
        menuCommand(cosmonarchy, "edit.cmbw.repairIsom");
        menuCommand(cosmonarchy, "scen.cmbw.checkComments");
        menuCommand(cosmonarchy, "tools.cmbw.terrainMapper");
        menuCommand(cosmonarchy, "tools.cmbw.recolor");
        if (kBridgeTools) menuCommand(cosmonarchy, "tools.cmbw.passages");
        tools.push_back(menuSeparator());
        tools.push_back(menuPopup(L"&Cosmonarchy", cosmonarchy));
    }
    MenuModel bar{menuPopup(L"&File", file), menuPopup(L"&Edit", edit), menuPopup(L"&View", view), menuPopup(L"&Mode", mode),
                  menuPopup(L"&Tools", tools), menuPopup(L"&Options", options), menuPopup(L"&Help", help)};
    assignMenuKeys(bar);
    return bar;
}

// The dock menu of the minimap (mini) or of the active mode's toolbar (a right click on it): its name (grayed), then
// Left and Right (the side it is on checked) and, for the minimap, Hide. `right`: it is on the right now.
MenuModel dockMenuModel(bool mini, bool right, Mode mode) {
    const std::wstring what = mini ? L"Minimap" : std::wstring(tr(kModeNames[int(mode)])) + tr(L" toolbar");
    MenuModel m{menuItem(0, what, {}, true), menuSeparator(),
                menuItem(mini ? ID_DOCK_MINI_LEFT : ID_DOCK_TOOLS_LEFT, L"Left", {}, false, !right),
                menuItem(mini ? ID_DOCK_MINI_RIGHT : ID_DOCK_TOOLS_RIGHT, L"Right", {}, false, right)};
    if (mini) m.push_back(menuItem(ID_VIEW_MINIMAP, L"Hide"));
    return m;
}
