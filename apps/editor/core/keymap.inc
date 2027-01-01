// The keymap (roadmap R57; portable, core.inc): the one source of the menu commands' keys. Its defaults are the table
// kDefaultKeys below, by command id; the user's changes (Program options > Keyboard shortcuts) are differences from
// them, kept in the settings as Keys/<id> (a list of key texts; empty: no key) with Keys/Version. The menus, the keys
// (sdl_menus.inc: shortcutRun), Find command, the tooltips (tipKey), the key hints and the help page read it.
// The keys that do not change are kFixedKeys (they run) and kOtherFixedKeys (the map's and the window's own keys):
// a key of one of them cannot be recorded (Keymap::clashes).

#include "stardraft/commands.h"

// A fixed key that runs a command (the first one that matches and is enabled runs: T is Add trigger on the Classic
// triggers page, else Terrain mode). mapOnly: in the Map workspace only.
struct ProgramKey {
    const char* chord;  // "Ctrl+Shift+N", "V", "Ctrl+Tab" (Ctrl is Cmd on macOS)
    int id;
    bool mapOnly = false;
    const wchar_t* what = L"";  // what the key does (the recorder's refusal says it)
};
constexpr ProgramKey kFixedKeys[] = {
    {"Ctrl+Tab", ID_TAB_NEXT, false, L"Next tab"}, {"Ctrl+Shift+Tab", ID_TAB_PREV, false, L"Next tab"},
    {"Ctrl+Shift+T", ID_GO_TRIGGERS, false, L"Tab pages"}, {"Ctrl+Shift+B", ID_GO_BRIEFING, false, L"Tab pages"},
    {"Ctrl+Shift+Enter", ID_GO_PROPS, false, L"Tab pages"}, {"Ctrl+Shift+A", ID_GO_ASSETS, false, L"Tab pages"},
    {"Ctrl+Shift+D", ID_GO_DATA, false, L"Tab pages"}, {"Ctrl+Shift+M", ID_CREATE_MIRRORED, false, L"Create mirrored version"},
    // (before the tools' letters: on the Classic triggers page only)
    {"T", ID_CT_ADD_TRIGGER, false, L"Classic triggers"}, {"C", ID_CT_ADD_CONDITION, false, L"Classic triggers"},
    {"A", ID_CT_ADD_ACTION, false, L"Classic triggers"},
    {"T", ID_MODE_TERRAIN, false, L"Modes"}, {"U", ID_MODE_UNITS, false, L"Modes"}, {"D", ID_MODE_DOODADS, false, L"Modes"},
    {"S", ID_MODE_SPRITES, false, L"Modes"}, {"L", ID_MODE_LOCATIONS, false, L"Modes"}, {"Y", ID_MODE_LAYERS, false, L"Modes"},
    {"Shift+D", ID_MODE_NOTES, false, L"Modes"}, {"Shift+E", ID_MODE_ELEMENTS, false, L"Modes"},
    {"V", ID_TOOL_KEY, false, L"Tools"}, {"B", ID_TOOL_KEY + 1, false, L"Tools"}, {"A", ID_TOOL_KEY + 2, false, L"Tools"},
    {"F", ID_TOOL_KEY + 3, false, L"Tools"},
    {"I", ID_SHAPE_KEY, false, L"Tools"}, {"O", ID_SHAPE_KEY + 1, false, L"Tools"}, {"P", ID_SHAPE_KEY + 2, false, L"Tools"},
    {"X", ID_SHAPE_KEY + 3, false, L"Tools"}, {"E", ID_SHAPE_KEY + 4, false, L"Tools"}, {"H", ID_SHAPE_KEY + 5, false, L"Tools"},
    {"J", ID_SHAPE_KEY + 6, false, L"Tools"}, {"W", ID_SHAPE_KEY + 7, false, L"Tools"}, {"K", ID_SHAPE_KEY + 8, false, L"Tools"},
    {"M", ID_SHAPE_KEY + 9, false, L"Tools"}, {"N", ID_SHAPE_KEY + 10, false, L"Tools"}, {"Shift+N", ID_SHAPE_KEY + 11, false, L"Tools"},
    {"C", ID_SHAPE_KEY + 12, false, L"Tools"}, {"Shift+C", ID_SHAPE_KEY + 13, false, L"Tools"}, {"Z", ID_SHAPE_KEY + 14, false, L"Tools"},
    {"Shift+Z", ID_SHAPE_KEY + 15, false, L"Tools"}, {"Shift+F", ID_SHAPE_KEY + 16, false, L"Tools"}, {"Shift+T", ID_SHAPE_KEY + 17, false, L"Tools"},
    {"Shift+W", ID_SHAPE_KEY + 18, false, L"Tools"},
    {"Ctrl+1", ID_RAIL_KEY, false, L"Workspaces"}, {"Ctrl+2", ID_RAIL_KEY + 1, false, L"Workspaces"}, {"Ctrl+3", ID_RAIL_KEY + 2, false, L"Workspaces"},
    {"Ctrl+4", ID_RAIL_KEY + 3, false, L"Workspaces"}, {"Ctrl+5", ID_RAIL_KEY + 4, false, L"Workspaces"}, {"Ctrl+6", ID_RAIL_KEY + 5, false, L"Workspaces"},
    {"Ctrl+7", ID_RAIL_KEY + 6, false, L"Workspaces"}, {"Ctrl+8", ID_RAIL_KEY + 7, false, L"Workspaces"}, {"Ctrl+9", ID_RAIL_KEY + 8, false, L"Workspaces"},
    // The tool strip's symmetry: each mirror on or off (they combine), Alt+0 none
    {"Alt+0", ID_MIRROR_KEY, true, L"Symmetry"}, {"Alt+1", ID_MIRROR_KEY + 1, true, L"Symmetry"}, {"Alt+2", ID_MIRROR_KEY + 2, true, L"Symmetry"},
    {"Alt+3", ID_MIRROR_KEY + 3, true, L"Symmetry"}, {"Alt+4", ID_MIRROR_KEY + 4, true, L"Symmetry"}, {"Alt+5", ID_MIRROR_KEY + 5, true, L"Symmetry"},
    {"Alt+6", ID_MIRROR_KEY + 6, true, L"Symmetry"},
#ifdef __APPLE__  // macOS: Cmd+` (with Shift: back) is the next tab; Cmd+, is the application menu's Settings
    {"Ctrl+`", ID_TAB_NEXT, false, L"Next tab"}, {"Ctrl+Shift+`", ID_TAB_PREV, false, L"Next tab"},
    {"Ctrl+,", ID_OPT_WINDOW, false, L"System keys"},
#endif
    // The zoom (sdl_main_view.inc: MainView::key takes Ctrl with - + = in the Map workspace first)
    {"Ctrl++", ID_VIEW_ZOOMIN, false, L"Zoom"}, {"Ctrl+=", ID_VIEW_ZOOMIN, false, L"Zoom"}, {"Ctrl+-", ID_VIEW_ZOOMOUT, false, L"Zoom"},
    {"Ctrl+0", ID_VIEW_ZOOM100, false, L"Zoom"},
    {"1", ID_PLAYER_1, false, L"Players"}, {"2", ID_PLAYER_1 + 1, false, L"Players"}, {"3", ID_PLAYER_1 + 2, false, L"Players"},
    {"4", ID_PLAYER_1 + 3, false, L"Players"}, {"5", ID_PLAYER_1 + 4, false, L"Players"}, {"6", ID_PLAYER_1 + 5, false, L"Players"},
    {"7", ID_PLAYER_1 + 6, false, L"Players"}, {"8", ID_PLAYER_1 + 7, false, L"Players"}, {"9", ID_PLAYER_1 + 8, false, L"Players"},
    {"0", ID_PLAYER_1 + 9, false, L"Players"},
    {"=", ID_PLAYER_1 + 11, false, L"Players"}, {"Shift+=", ID_PLAYER_1 + 11, false, L"Players"},  // (player 12: the key after 0 and - on a US keyboard, with or without Shift; + and - stay the zoom keys)
    // (In the Map workspace the number row goes by the key's place first, for any layout: 1 to 0, then - and = for the
    // players 11 and 12, sdl_main_view.inc: MainView::key. These keys are the number pad's digits and the other workspaces'.)
};
// The keys that the views and the window take themselves (no command): they cannot be recorded either.
struct OtherFixedKey {
    const char* chord;
    const wchar_t* what;
};
constexpr OtherFixedKey kOtherFixedKeys[] = {
    {"Space", L"Pie palette (held)"}, {"Shift+Space", L"Pie palette (held)"}, {"Ctrl+Space", L"Overview (held)"},
    {"Shift+1", L"Players"}, {"Shift+2", L"Players"}, {"Shift+3", L"Players"}, {"Shift+4", L"Players"}, {"Shift+5", L"Players"},
    {"Shift+6", L"Players"}, {"Shift+7", L"Players"}, {"Shift+8", L"Players"}, {"Shift+9", L"Players"}, {"Shift+0", L"Players"},
    {"-", L"Players"}, {"Shift+-", L"Players"}, {"+", L"Zoom"}, {"Shift++", L"Zoom"}, {"Ctrl+Shift++", L"Zoom"},
    {"Ctrl+Shift+=", L"Zoom"}, {"Ctrl+Shift+-", L"Zoom"},
    // (a text field takes these with no modifier: a one-key shortcut on them would run while it types)
    {"Backspace", L"Window keys"}, {"Home", L"Window keys"}, {"End", L"Window keys"},
    {"PgUp", L"Window keys"}, {"PgDn", L"Window keys"},
    {"R", L"Turn and mirror"}, {"Shift+R", L"Turn and mirror"}, {"Shift+M", L"Turn and mirror"},
    {"Left", L"Move selection"}, {"Right", L"Move selection"}, {"Up", L"Move selection"}, {"Down", L"Move selection"},
    {"Shift+Left", L"Move selection"}, {"Shift+Right", L"Move selection"}, {"Shift+Up", L"Move selection"},
    {"Shift+Down", L"Move selection"}, {"Ctrl+Left", L"Move selection"}, {"Ctrl+Right", L"Move selection"},
    {"Ctrl+Up", L"Move selection"}, {"Ctrl+Down", L"Move selection"},
    {"Esc", L"Window keys"}, {"Tab", L"Window keys"}, {"Shift+Tab", L"Window keys"}, {"Enter", L"Window keys"},
    {"F10", L"Window keys"}, {"Alt+F4", L"Window keys"},
#ifdef __APPLE__  // (the application menu's and the Window menu's keys: macOS takes them first)
    {"Ctrl+Q", L"System keys"}, {"Ctrl+M", L"System keys"}, {"Ctrl+H", L"System keys"},
    {"Ctrl+Alt+H", L"System keys"},
#endif
};

// The string ids of the menu items that are not in the command table (gCommandIds has those): the key of each in the
// settings file. An id never changes, also when its label does.
struct MenuKeyId {
    int native;
    const char* id;
};
constexpr MenuKeyId kMenuKeyIds[] = {
    {ID_FILE_NEW, "file.startPage"}, {ID_FILE_OPEN, "file.open"}, {ID_QUICKOPEN, "file.quickOpen"}, {ID_PROJ_NEW, "project.new"},
    {ID_PROJ_OPEN, "project.open"}, {ID_PROJ_FROMMAP, "project.fromMap"}, {ID_PROJ_COMPILE, "project.build"},
    {ID_PROJ_ADDSCRIPT, "project.addScript"}, {ID_PROJ_ADDMUSIC, "project.addMusic"}, {ID_PROJ_ADDDOTS, "project.addDotImages"}, {ID_PROJ_ADDPICTURES, "project.addPictures"},
    {ID_PROJ_FOLDER, "project.openFolder"}, {ID_PROJ_SETTINGS, "project.settings"}, {ID_PROJ_IMPORT, "file.importProject"},
    {ID_GAMEMOD_NEW, "mod.new"}, {ID_GAMEMOD_OPEN, "mod.open"}, {ID_GAMEMOD_EXPORT, "mod.export"}, {ID_GAMEMOD_FOLDER, "mod.openFolder"},
    {ID_GAMEMOD_START, "mod.start"}, {ID_GAMEMOD_BUILD, "mod.build"}, {ID_GAMEMOD_PACK, "mod.makeProgram"}, {ID_GAMEMOD_LOADER, "mod.downloadSamase"},
    {ID_GAMEMOD_NEWMAP, "mod.newMap"}, {ID_GAMEMOD_NEWUNIT, "mod.newUnit"}, {ID_FILE_REOPEN_MOD, "file.reopenWithMod"}, {ID_GAMEMOD_SHOW, "mod.show"},
    {ID_FILE_SCMSCX, "file.importScmscx"}, {ID_FILE_SAVE, "file.save"}, {ID_FILE_SAVEAS, "file.saveAs"}, {ID_FILE_EXPORTMAP, "file.exportMap"},
    {ID_FILE_EXPORTIMAGE, "file.exportImage"}, {ID_COLLAB_SHARE, "file.collab.invite"}, {ID_COLLAB_JOIN, "file.collab.join"},
    {ID_FILE_CLOSE, "file.close"}, {ID_FILE_CLOSEALL, "file.closeAll"}, {ID_FILE_EXIT, "file.exit"},
    {ID_EDIT_UNDO, "edit.undo"}, {ID_EDIT_REDO, "edit.redo"}, {ID_EDIT_HISTORY, "edit.history"}, {ID_MAP_HISTORY, "edit.mapHistory"}, {ID_EDIT_CUT, "edit.cut"},
    {ID_EDIT_COPY, "edit.copy"}, {ID_EDIT_PASTE, "edit.paste"}, {ID_EDIT_DUPLICATE, "edit.duplicate"}, {ID_TRIG_FIND, "edit.findInTriggers"}, {ID_TRIG_EUDERROR, "edit.findEudError"}, {ID_CT_TEXT, "edit.triggersAsText"},
    {ID_EDIT_DELETE, "edit.delete"}, {ID_EDIT_SELECTALL, "edit.selectAll"}, {ID_EDIT_RENAME, "edit.renameLocation"},
    {ID_SCEN_CHECK, "tools.checkMap"}, {ID_GRID_CUSTOM, "view.grid.custom"}, {ID_VIEW_TOWNS, "view.townAreas"},
    {ID_OPT_ANIMATE, "view.animateUnits"}, {ID_OPT_ANIMATESPRITES, "view.animateSprites"}, {ID_OPT_ANIMATEWATER, "view.animateWater"}, {ID_QUICKPICK, "view.quickPicker"},
    {ID_PIE_PALETTE, "view.piePalette"}, {ID_COMMANDS, "view.findCommand"}, {ID_COLLAB_MINIMAP, "view.collabMinimap"}, {ID_COLLAB_FLASHES, "view.collabChanges"}, {ID_VIEW_LOG, "view.log"},
    {ID_DATA_ENTRY, "view.data.entry"}, {ID_DATA_TABLE, "view.data.table"}, {ID_VIEW_TRIGCODE, "view.triggers.codePane"},
    {ID_VIEW_KIT, "view.controlKit"},
    {ID_WS_MAP, "workspace.map"}, {ID_WS_DATA, "workspace.data"}, {ID_WS_TRIGGERS, "workspace.triggers"}, {ID_WS_BRIEFING, "workspace.briefing"},
    {ID_WS_FILES, "workspace.assets"}, {ID_WS_PROJECT, "workspace.project"}, {ID_WS_HELP, "workspace.help"}, {ID_WS_SCREENS, "workspace.screens"}, {ID_WS_ELEMENTS, "workspace.elements"},
    {ID_SCEN_CLASSIC, "workspace.mapData"}, {ID_SCEN_CLASSICTRIG, "workspace.classicTriggers"}, {ID_SCEN_PROPS, "workspace.properties"},
    {ID_SNAP_UNITS, "options.units.snap"}, {ID_OPT_SNAPBUILDINGS, "options.units.snapBuildings"}, {ID_OPT_STRICT, "options.units.placeFits"},
    {ID_OPT_SNAPVALID, "options.units.placeNearest"}, {ID_OPT_ILLEGAL, "options.units.placeAnywhere"}, {ID_OPT_STACK, "options.units.stack"},
    {ID_OPT_RESDIST, "options.units.resourceDistance"}, {ID_OPT_RANDOMFACING, "options.units.randomDirection"},
    {ID_OPT_DRAGBACK, "options.units.dragBack"}, {ID_OPT_MANYSTARTS, "options.units.manyStarts"}, {ID_DOODAD_FIT, "options.doodads.placeFits"},
    {ID_DOODAD_NEAREST, "options.doodads.placeNearest"}, {ID_DOODAD_ANYWHERE, "options.doodads.placeAnywhere"},
    {ID_DOODAD_KEEP, "options.doodads.keep"}, {ID_DOODAD_TO_TERRAIN, "options.doodads.toTerrain"},
    {ID_TERRAIN_TOPROTECTED, "options.terrainToProtected"},
    {ID_SNAP_SPRITES, "options.sprites.snap"}, {ID_SNAP_LOCATIONS, "options.locations.snap"},
    {ID_OPT_LOCWRAP, "options.locations.wrapNames"}, {ID_OPT_DRAGOBJECTS, "options.dragObjects"},
    {ID_EDIT_TERRAINUNITS, "options.terrainCopyUnits"}, {ID_EDIT_TERRAINDOODADS, "options.terrainCopyDoodads"}, {ID_EDIT_MOVENULL, "options.terrainMoveNull"}, {ID_EDIT_SELNEAREST, "options.terrainSelectNearest"}, {ID_OPT_WINDOW, "options.program"},
    {ID_HELP_DOCS, "help.docs"}, {ID_HELP_FEEDBACK, "help.feedback"}, {ID_HELP_ISSUE, "help.issue"}, {ID_HELP_DISCORD, "help.discord"},
    {ID_HELP_GITHUB, "help.github"}, {ID_HELP_WHATSNEW, "help.whatsNew"}, {ID_HELP_UPDATES, "help.updates"}, {ID_HELP_CREDITS, "help.credits"},
    {ID_HELP_ABOUT, "help.about"},
};

// The default keys (UX-14: today's keys). Two keys at most; "Ctrl+K, G" is a two-key shortcut. Map: in the Map
// workspace only (elsewhere the key can have another meaning: Ctrl+G is Grid in the quick picker).
struct DefaultKey {
    const char* id;
    stardraft::KeyScope scope;
    const char* keys[2];
};
constexpr stardraft::KeyScope kAll = stardraft::KeyScope::Everywhere, kMap = stardraft::KeyScope::Map;
constexpr DefaultKey kDefaultKeys[] = {
    {"file.startPage", kAll, {"Ctrl+N"}}, {"project.new", kAll, {"Ctrl+Shift+N"}}, {"file.open", kAll, {"Ctrl+O"}},
    {"file.quickOpen", kAll, {"Ctrl+Shift+O"}}, {"file.save", kAll, {"Ctrl+S"}}, {"file.saveAs", kAll, {"Ctrl+Shift+S"}},
    {"file.exportImage", kAll, {"Ctrl+Shift+E"}}, {"file.close", kAll, {"Ctrl+W"}}, {"file.closeAll", kAll, {"Ctrl+Shift+W"}},
    {"project.build", kAll, {"Ctrl+B"}}, {"mod.start", kAll, {"Ctrl+F5"}},  // (Build's key is Build program's in a mod's tab: shortcutRun)
#ifndef __APPLE__  // (macOS: Cmd+, is a fixed key, the application menu's)
    {"options.program", kAll, {"Ctrl+,"}},
#endif
    {"edit.undo", kAll, {"Ctrl+Z"}},
#ifdef __APPLE__  // (macOS: Redo is Cmd+Shift+Z first; Delete is Cmd+Delete too, the Delete key of a Mac keyboard is Backspace)
    {"edit.redo", kAll, {"Ctrl+Shift+Z", "Ctrl+Y"}}, {"edit.delete", kAll, {"Ctrl+Backspace", "Del"}},
#else
    {"edit.redo", kAll, {"Ctrl+Y", "Ctrl+Shift+Z"}}, {"edit.delete", kAll, {"Del"}},
#endif
    {"edit.history", kAll, {"Ctrl+Shift+H"}}, {"edit.cut", kAll, {"Ctrl+X"}}, {"edit.copy", kAll, {"Ctrl+C"}},
    {"edit.paste", kAll, {"Ctrl+V"}}, {"edit.duplicate", kAll, {"Ctrl+D"}}, {"edit.findInTriggers", kAll, {"Ctrl+Shift+F"}},
    {"edit.selectAll", kAll, {"Ctrl+A"}}, {"edit.renameLocation", kAll, {"F2"}}, {"edit.resizeMap", kAll, {"Ctrl+Shift+R"}},
    // SCMDraft's layer keys, in the Map workspace: Ctrl+T, G, L, U and R the modes (the letters alone are fixed keys;
    // Doodads on G, as Ctrl+D is Duplicate), Ctrl+F the fog of war (the
    // trigger pages: their search, triggerSearchKey in sdl_menus.inc)
    {"mode.terrain", kMap, {"Ctrl+T"}}, {"mode.doodads", kMap, {"Ctrl+G"}}, {"mode.locations", kMap, {"Ctrl+L"}},
    {"mode.units", kMap, {"Ctrl+U"}}, {"mode.sprites", kMap, {"Ctrl+R"}}, {"mode.terrain.next", kMap, {"Ctrl+Alt+T"}},
    {"mode.terrain.isometric", kAll, {"Ctrl+Alt+1"}}, {"mode.terrain.rectangle", kAll, {"Ctrl+Alt+2"}}, {"mode.terrain.tile", kAll, {"Ctrl+Alt+3"}},
    {"mode.terrain.custom", kAll, {"Ctrl+Alt+4"}},
    {"layer.new", kAll, {"Ctrl+Alt+N"}}, {"layer.lock", kAll, {"Ctrl+Alt+L"}}, {"layer.merge", kAll, {"Ctrl+Alt+E"}},
#ifndef __APPLE__  // (macOS: Cmd+Option+H is the system's Hide others, which takes it first: Hide or show has no default key there)
    {"layer.hide", kAll, {"Ctrl+Alt+H"}},
#endif
    {"layer.duplicatelinked", kAll, {"Ctrl+Alt+D"}}, {"layer.selectall", kAll, {"Ctrl+Alt+A"}}, {"layer.up", kAll, {"Alt+PgUp"}},
    {"layer.down", kAll, {"Alt+PgDn"}}, {"layer.moveup", kAll, {"Alt+Shift+PgUp"}}, {"layer.movedown", kAll, {"Alt+Shift+PgDn"}},
#ifdef STARDRAFT_SIMULATION
    {"edit.simulate.mining", kAll, {"Ctrl+Alt+M"}}, {"edit.simulate.rush", kAll, {"Ctrl+Alt+R"}}, {"edit.simulate.combat", kAll, {"Ctrl+Alt+C"}},
#endif
    {"view.grid", kAll, {"G"}}, {"view.fog", kMap, {"Ctrl+F"}}, {"view.gameView", kAll, {"Ctrl+Shift+G"}},
#ifndef __APPLE__  // (macOS: Cmd+H is the system's Hide, which takes it first: Fit map has no default key there)
    {"view.fit", kAll, {"Ctrl+H"}},
#endif
    {"view.quickPicker", kAll, {"Q"}}, {"view.findCommand", kAll, {"Ctrl+P"}}, {"view.mapOnly", kAll, {"F11"}},
#ifndef __APPLE__  // (macOS: Cmd+M is the system's Window > Minimize; View > Panels > Log has no key there)
    {"view.log", kAll, {"Ctrl+M"}},
#endif
    {"view.data.table", kAll, {"Ctrl+E"}}, {"help.docs", kAll, {"F1"}},
    // The two-key shortcuts (sdl_menus.inc: the first key, then the second: one letter or digit, with no Shift): Ctrl+K
    // the View menu's (View > Map content, View > Panels > Floating palettes and the newer View items: Ctrl+Shift+L), Ctrl+J the
    // Options menu's, Ctrl+Shift+K the others' (File, Tools, Help).
    {"project.open", kAll, {"Ctrl+Shift+K, O"}}, {"project.fromMap", kAll, {"Ctrl+Shift+K, M"}}, {"file.importProject", kAll, {"Ctrl+Shift+K, I"}},
    {"project.addScript", kAll, {"Ctrl+Shift+K, S"}}, {"project.openFolder", kAll, {"Ctrl+Shift+K, F"}},
    {"project.settings", kAll, {"Ctrl+Shift+K, P"}}, {"file.exit", kAll, {"Ctrl+Shift+K, X"}},
    {"view.switchHd", kAll, {"F5"}},  // (as in the game)
    {"view.hd2", kAll, {"Ctrl+K, E"}}, {"view.hd", kAll, {"Ctrl+K, K"}}, {"view.sd", kAll, {"Ctrl+K, S"}}, {"view.carbot", kAll, {"Ctrl+K, C"}},
    {"view.grid.8", kAll, {"Ctrl+K, 1"}}, {"view.grid.16", kAll, {"Ctrl+K, 2"}}, {"view.grid.32", kAll, {"Ctrl+K, 3"}},
    {"view.grid.64", kAll, {"Ctrl+K, 4"}}, {"view.grid.128", kAll, {"Ctrl+K, 5"}}, {"view.grid.24", kAll, {"Ctrl+K, 7"}},
    {"view.grid.48", kAll, {"Ctrl+K, 8"}}, {"view.grid.96", kAll, {"Ctrl+K, 9"}}, {"view.grid.256", kAll, {"Ctrl+K, 0"}},
    {"view.grid.custom", kAll, {"Ctrl+K, 6"}},
    {"view.townAreas", kAll, {"Ctrl+K, T"}}, {"view.pathing.regions", kAll, {"Ctrl+K, P"}}, {"view.pathing.areas", kAll, {"Ctrl+K, A"}},
    {"view.pathing.problems", kAll, {"Ctrl+Shift+L, V"}}, {"view.flags.walkable", kAll, {"Ctrl+K, W"}}, {"view.flags.height", kAll, {"Ctrl+K, H"}},
    {"view.flags.sightHeight", kAll, {"Ctrl+Shift+L, H"}},
    {"view.flags.blocksview", kAll, {"Ctrl+K, B"}}, {"view.flags.buildable", kAll, {"Ctrl+K, G"}}, {"view.flags.isom", kAll, {"Ctrl+K, F"}},
    {"view.overlays.window", kAll, {"Ctrl+K, Z"}}, {"view.ranges", kAll, {"Ctrl+K, R"}}, {"view.ranges.sight", kAll, {"Ctrl+K, V"}},
    {"view.ranges.acquisition", kAll, {"Ctrl+K, Q"}}, {"view.ranges.ground", kAll, {"Ctrl+K, Y"}}, {"view.ranges.air", kAll, {"Ctrl+K, J"}},
    {"view.ranges.detection", kAll, {"Ctrl+K, D"}}, {"view.ranges.psi", kAll, {"Ctrl+K, I"}}, {"view.overlays.off", kAll, {"Ctrl+K, O"}},
    {"view.layer.terrain", kAll, {"Ctrl+Shift+L, T"}}, {"view.layer.doodads", kAll, {"Ctrl+Shift+L, D"}},
    {"view.layer.sprites", kAll, {"Ctrl+Shift+L, S"}}, {"view.layer.units", kAll, {"Ctrl+Shift+L, U"}},
    {"view.layer.revealers", kAll, {"Ctrl+Shift+L, R"}}, {"view.layer.creep", kAll, {"Ctrl+Shift+L, C"}},
    {"view.layer.protected", kAll, {"Ctrl+Shift+L, P"}}, {"view.locations", kAll, {"Ctrl+Shift+L, L"}},
    {"view.animateUnits", kAll, {"Ctrl+K, N"}}, {"view.minimap", kAll, {"Ctrl+K, M"}},
    {"view.floatPalette.terrain", kAll, {"Ctrl+Shift+L, 1"}}, {"view.floatPalette.units", kAll, {"Ctrl+Shift+L, 2"}},
    {"view.floatPalette.doodads", kAll, {"Ctrl+Shift+L, 3"}}, {"view.floatPalette.sprites", kAll, {"Ctrl+Shift+L, 4"}},
    {"view.floatPalette.locations", kAll, {"Ctrl+Shift+L, 5"}}, {"view.unitsList", kAll, {"Ctrl+K, U"}},
    {"view.data.entry", kAll, {"Ctrl+K, L"}}, {"view.triggers.codePane", kAll, {"Ctrl+K, X"}},
    {"tools.checkMap", kAll, {"Ctrl+Shift+K, C"}}, {"scen.checkPathing", kAll, {"Ctrl+Shift+K, H"}},
    {"edit.decorate.few", kAll, {"Ctrl+Shift+K, 1"}}, {"edit.decorate.some", kAll, {"Ctrl+Shift+K, 2"}}, {"edit.decorate.many", kAll, {"Ctrl+Shift+K, 3"}},
    {"edit.decorate.options", kAll, {"Ctrl+Shift+K, 4"}},
    {"edit.revealers.place", kAll, {"Ctrl+Shift+K, R"}}, {"edit.revealers.removeAll", kAll, {"Ctrl+Shift+K, E"}},
    {"edit.cmbw.repairIsom", kAll, {"Ctrl+Shift+K, Y"}}, {"scen.cmbw.checkComments", kAll, {"Ctrl+Shift+K, K"}},
    {"options.units.snap", kAll, {"Ctrl+J, 1"}}, {"options.units.snapBuildings", kAll, {"Ctrl+J, B"}}, {"options.units.placeFits", kAll, {"Ctrl+J, F"}},
    {"options.units.placeNearest", kAll, {"Ctrl+J, N"}}, {"options.units.placeAnywhere", kAll, {"Ctrl+J, A"}}, {"options.units.stack", kAll, {"Ctrl+J, T"}},
    {"options.units.resourceDistance", kAll, {"Ctrl+J, R"}}, {"options.units.randomDirection", kAll, {"Ctrl+J, D"}},
    {"options.units.dragBack", kAll, {"Ctrl+J, G"}}, {"options.doodads.placeFits", kAll, {"Ctrl+J, P"}},
    {"options.doodads.placeNearest", kAll, {"Ctrl+J, M"}}, {"options.doodads.placeAnywhere", kAll, {"Ctrl+J, Y"}},
    {"options.sprites.snap", kAll, {"Ctrl+J, 5"}}, {"options.locations.snap", kAll, {"Ctrl+J, Z"}}, {"options.locations.wrapNames", kAll, {"Ctrl+J, L"}},
    {"options.terrainCopyUnits", kAll, {"Ctrl+J, U"}}, {"options.terrainCopyDoodads", kAll, {"Ctrl+J, O"}},
    {"options.terrainToProtected", kAll, {"Ctrl+J, E"}},
    {"help.feedback", kAll, {"Ctrl+Shift+K, B"}}, {"help.issue", kAll, {"Ctrl+Shift+K, G"}}, {"help.discord", kAll, {"Ctrl+Shift+K, D"}},
    {"help.github", kAll, {"Ctrl+Shift+K, L"}}, {"help.whatsNew", kAll, {"Ctrl+Shift+K, W"}}, {"help.updates", kAll, {"Ctrl+Shift+K, U"}},
    {"help.about", kAll, {"Ctrl+Shift+K, A"}},
};

// View > Grid's sizes: "view.grid.<px>" ("view.grid.64x32" for 2 x 1 tiles).
std::string gridKeyId(int k) {
    const GridPreset& g = kGridPresets[k];
    return "view.grid." + std::to_string(g.px) + (g.py ? "x" + std::to_string(g.py) : std::string());
}

// The string id of a menu command (its native id: ids.inc); empty when it has none.
std::string keyIdOf(int native) {
    if (const auto it = gCommandIds.find(native); it != gCommandIds.end()) return it->second;
    for (const MenuKeyId& m : kMenuKeyIds)
        if (m.native == native) return m.id;
    if (native >= ID_GRID_SIZE && native < ID_GRID_SIZE + int(std::size(kGridPresets))) return gridKeyId(native - ID_GRID_SIZE);
    return {};
}
// The native id of a string id (0: none).
int nativeOfKeyId(const std::string& id) {
    for (const auto& [native, name] : gCommandIds)
        if (name == id) return native;
    for (const MenuKeyId& m : kMenuKeyIds)
        if (id == m.id) return m.native;
    for (int k = 0; k < int(std::size(kGridPresets)); ++k)
        if (gridKeyId(k) == id) return ID_GRID_SIZE + k;
    return 0;
}

// The view system's key of a shortcut's key name ("S", "0", "+", "Del", "F2"); false when the name is no key (a key
// text with such a key never runs: the settings file's is left out).
bool keyOfChord(const std::string& name, draw::Key& out) {
    if (name.size() == 1) {
        const unsigned char c = static_cast<unsigned char>(name[0]);
        if (std::isalnum(c)) {
            out = static_cast<draw::Key>(std::toupper(c));
            return true;
        }
        switch (c) {
        case '+': out = draw::Key::Plus; return true;
        case '-': out = draw::Key::Minus; return true;
        case ',': out = draw::Key::Comma; return true;
        case '.': out = draw::Key::Period; return true;
        case '/': out = draw::Key::Slash; return true;
        case '\\': out = draw::Key::Backslash; return true;
        case ';': out = draw::Key::Semicolon; return true;
        case '\'': out = draw::Key::Quote; return true;
        case '`': out = draw::Key::Grave; return true;
        case '[': out = draw::Key::LeftBracket; return true;
        case ']': out = draw::Key::RightBracket; return true;
        case '=': out = draw::Key::Equals; return true;
        case ' ': out = draw::Key::Space; return true;
        default: return false;
        }
    }
    static const std::pair<const char*, draw::Key> kNames[] = {
        {"Del", draw::Key::Delete},   {"Backspace", draw::Key::Backspace}, {"Tab", draw::Key::Tab},     {"Home", draw::Key::Home},
        {"End", draw::Key::End},      {"Enter", draw::Key::Enter},         {"Esc", draw::Key::Escape},  {"Space", draw::Key::Space},
        {"Left", draw::Key::Left},    {"Right", draw::Key::Right},         {"Up", draw::Key::Up},       {"Down", draw::Key::Down},
        {"PgUp", draw::Key::PageUp},  {"PgDn", draw::Key::PageDown},       {"Ins", draw::Key::Insert}};
    for (const auto& [n, k] : kNames)
        if (name == n) return out = k, true;
    if (name.size() >= 2 && name[0] == 'F' && std::isdigit(static_cast<unsigned char>(name[1]))) {
        const int n = std::atoi(name.c_str() + 1);
        if (n < 1 || n > 12) return false;
        out = static_cast<draw::Key>(int(draw::Key::F1) + n - 1);
        return true;
    }
    return false;
}
// The key name of a view system's key (keyOfChord's way back); empty for a key that no shortcut can have.
std::string chordKeyName(draw::Key k) {
    const int v = int(k);
    if ((v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')) return std::string(1, char(v));
    switch (k) {
    case draw::Key::Plus: return "+";
    case draw::Key::Minus: return "-";
    case draw::Key::Comma: return ",";
    case draw::Key::Period: return ".";
    case draw::Key::Slash: return "/";
    case draw::Key::Backslash: return "\\";
    case draw::Key::Semicolon: return ";";
    case draw::Key::Quote: return "'";
    case draw::Key::Grave: return "`";
    case draw::Key::LeftBracket: return "[";
    case draw::Key::RightBracket: return "]";
    case draw::Key::Equals: return "=";
    case draw::Key::Space: return "Space";
    case draw::Key::Delete: return "Del";
    case draw::Key::Backspace: return "Backspace";
    case draw::Key::Tab: return "Tab";
    case draw::Key::Home: return "Home";
    case draw::Key::End: return "End";
    case draw::Key::Enter: return "Enter";
    case draw::Key::Escape: return "Esc";
    case draw::Key::Left: return "Left";
    case draw::Key::Right: return "Right";
    case draw::Key::Up: return "Up";
    case draw::Key::Down: return "Down";
    case draw::Key::PageUp: return "PgUp";
    case draw::Key::PageDown: return "PgDn";
    case draw::Key::Insert: return "Ins";
    default: break;
    }
    if (v >= int(draw::Key::F1) && v <= int(draw::Key::F12)) return "F" + std::to_string(v - int(draw::Key::F1) + 1);
    return {};
}
bool keyChordValid(const stardraft::KeyChord& c) {
    draw::Key k{};
    return keyOfChord(c.key, k);
}

// A key is being recorded (Program options > Keyboard shortcuts): the system's menu bar (macOS) has no keys then, or
// it would take the key before the window (sdl_native_menus.inc).
bool gKeyRecording = false;

// --bind id=keys (main_sdl.cpp, for a snapshot: the tests run with no settings): the keys of a command for this run.
std::vector<std::pair<std::string, std::string>> gKeyBindArgs;

void shellLogLine(const std::wstring& line);
// The keymap: the defaults (the user's changes: keymapLoad). The command table (gCommandIds) is filled at the start
// (registerMapCommands); the keymap takes its ids again when it grew.
stardraft::Keymap& keymap() {
    static stardraft::Keymap map;
    static size_t tableIds = size_t(-1);
    if (tableIds == gCommandIds.size()) return map;
    const bool first = tableIds == size_t(-1);
    tableIds = gCommandIds.size();
    std::vector<stardraft::KeyCommand> commands;
    std::set<std::string> have;
    auto add = [&](const std::string& id) {
        if (id.empty() || !have.insert(id).second) return;
        stardraft::KeyCommand c;
        c.id = id;
        for (const DefaultKey& d : kDefaultKeys)
            if (id == d.id) {
                c.scope = d.scope;
                for (const char* t : d.keys)
                    if (t)
                        if (const auto k = stardraft::parseKeys(t)) c.defaults.push_back(*k);
            }
        commands.push_back(std::move(c));
    };
    for (const MenuKeyId& m : kMenuKeyIds) add(m.id);
    for (int k = 0; k < int(std::size(kGridPresets)); ++k) add(gridKeyId(k));
    for (const auto& [native, id] : gCommandIds) add(id);
    std::vector<std::string> problems;
    map.setCommands(std::move(commands), &problems);
    for (const std::string& p : problems) shellLogLine(tr(L"Keyboard shortcuts: a key that StarDraft 2 cannot use is left out: ") + widen(p));
    if (!first) return map;
    std::vector<stardraft::FixedKey> fixed;
    for (const ProgramKey& p : kFixedKeys)
        if (const auto k = stardraft::parseKeys(p.chord))
            fixed.push_back({*k, p.mapOnly ? kMap : kAll, keyIdOf(p.id), narrow(p.what)});
    for (const OtherFixedKey& o : kOtherFixedKeys)
        if (const auto k = stardraft::parseKeys(o.chord)) fixed.push_back({*k, kAll, {}, narrow(o.what)});
    map.setFixed(std::move(fixed));
    return map;
}

// The user's changes from the settings, then --bind's (main_sdl.cpp, once the settings are known: before that the
// settings file can be the user's in a test, SHL-I5). A test has no changes of its own (gSettingsOff).
void keymapLoad() {
    std::map<std::string, std::vector<std::string>> changes;
    for (const std::wstring& name : gSelfTest || gSettingsOff ? std::vector<std::wstring>() : prefs::names(L"Keys")) {
        if (name == L"Version") continue;
        std::vector<std::wstring> texts;
        if (!prefs::list(L"Keys/" + name, texts)) continue;
        std::vector<std::string>& to = changes[narrow(name)];
        for (const std::wstring& t : texts) to.push_back(narrow(t));
    }
    for (const auto& [id, text] : gKeyBindArgs) changes[id] = text.empty() ? std::vector<std::string>() : std::vector<std::string>{text};
    // (an id that is not a command yet, as the command table's before registerMapCommands, is kept: setCommands takes
    // its keys when the command comes)
    std::vector<std::string> problems;
    keymap().loadOverrides(changes, keyChordValid, &problems);
    for (const std::string& p : problems) shellLogLine(tr(L"Keyboard shortcuts: a key that StarDraft 2 cannot use is left out: ") + widen(p));
}

// Writes the user's changes into the settings (Keys/Version, and Keys/<id> for each changed command; the others go).
// Not in a test (SHL-I5: the user's settings are neither read nor written).
void keymapSave() {
    if (gSelfTest || gSettingsOff) return;
    const auto changes = keymap().overrides();
    for (const std::wstring& name : prefs::names(L"Keys"))
        if (name != L"Version" && !changes.count(narrow(name))) prefs::remove(L"Keys/" + name);
    if (changes.empty()) prefs::remove(L"Keys/Version");
    else prefs::setNumber(L"Keys/Version", 1);
    for (const auto& [id, texts] : changes) {
        std::vector<std::wstring> w;
        for (const std::string& t : texts) w.push_back(widen(t));
        prefs::setList(L"Keys/" + widen(id), w);
    }
}

void shellMenusChanged();
void shellStatusChanged();
// After a change of keys: saved, and the menus (their key texts) made again.
void keymapChanged() {
    keymapSave();
    shellMenusChanged();
    shellStatusChanged();
}

// The text of a fixed key that runs this command (the menu shows it first: Mode > Terrain is T); empty: none.
std::string fixedKeyText(int native) {
    for (const ProgramKey& p : kFixedKeys)
        if (p.id == native) return p.chord;
    return {};
}
// The shortcut that a menu item shows: its fixed key, else its first key in the keymap. Empty: none.
std::wstring keymapMenuText(int native) {
    if (const std::string f = fixedKeyText(native); !f.empty()) return widen(f);
    const std::string id = keyIdOf(native);
    if (id.empty()) return {};
    const auto& keys = keymap().keys(id);
    return keys.empty() ? std::wstring() : widen(stardraft::keysText(keys.front()));
}
// Every key of a menu item (its fixed keys and the keymap's), as one text: "T, Ctrl+T" ... with " or " between keys.
std::vector<std::wstring> keymapAllTexts(int native) {
    std::vector<std::wstring> out;
    for (const ProgramKey& p : kFixedKeys)
        if (p.id == native) out.push_back(widen(p.chord));
    if (const std::string id = keyIdOf(native); !id.empty())
        for (const stardraft::KeySeq& k : keymap().keys(id)) out.push_back(widen(stardraft::keysText(k)));
    return out;
}

std::wstring shellKeysText(const std::wstring& s);
// A tooltip with the command's key: "Save (Ctrl+S)", or "Save" when the command has no key (the user removed it). The
// text is the English key of its translation (SHL-I6) without the key.
std::wstring tipKey(const wchar_t* text, int native) {
    const std::wstring key = keymapMenuText(native);
    return std::wstring(tr(text)) + (key.empty() ? std::wstring() : L" (" + shellKeysText(key) + L")");
}
