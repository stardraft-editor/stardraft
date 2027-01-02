// The SDL shell's menus, keys and commands (research/ports/MAC-BUILD-PLAN.md steps 5 and 6). The menu bar is the core's menu
// model (buildMenuModel, core/menu_model.inc) shown as kit menus (macOS: the system's menu bar, sdl_native_menus.inc);
// a click or a key runs command(id), the core's command path first. An item the SDL program cannot run yet is grayed,
// and its key does nothing. The keys are the keymap's (core/keymap.inc); Ctrl in a shortcut is Cmd on macOS. File > Open, Save and Save as use the system's file dialogs: they answer later, on another thread, so their
// result comes back to the UI thread through shellPost. Quit asks about unsaved changes (the save question, shellAskSaveChanges: the core message box).
// Included by main_sdl.cpp after sdl_pending.inc, before shell_sdl.inc.

#include "menu.h"

// The menus are made again on the UI thread when the state changed (shellMenusChanged) and no menu is open.
bool gMenusDirty = true;
void sdlClassicSetTable(bool on);
bool sdlDynamicShown();  // (sdl_map_pages.inc: the Dynamic triggers page shows, not the Classic triggers page)
// The first key of a two-key shortcut while the second is to come (sequenceKey).
std::optional<stardraft::KeyChord> gSequenceFirst;
std::wstring gSequenceFirstText;

// The Ctrl of a shortcut: Cmd on macOS.
#ifdef __APPLE__
constexpr unsigned kShortcutCtrl = draw::kSuper;
#else
constexpr unsigned kShortcutCtrl = draw::kCtrl;
#endif

// The shortcuts in a text as this system shows them. On macOS: the Mac symbols, in the Mac order (Control, Option,
// Shift, Command), with Cmd where Windows has Ctrl and Option where it has Alt: "Ctrl+Shift+S" is "⇧⌘S", "Del" "⌦",
// "Ctrl+click" "⌘-click". `whole`: the text is one shortcut (a menu's), so a key with no modifier changes too.
// Elsewhere the text stays as it is.
std::wstring shellKeysText(const std::wstring& s, bool whole) {
#ifdef __APPLE__
    static const std::pair<const wchar_t*, const wchar_t*> kKeys[] = {
        {L"mouse wheel", nullptr}, {L"wheel", nullptr}, {L"click", nullptr}, {L"drag", nullptr}, {L"Backspace", L"\x232B"}, {L"Plus", L"+"},
        {L"Minus", L"-"}, {L"Del", L"\x2326"}, {L"Tab", L"\x21E5"}, {L"Enter", L"\x21A9"}, {L"Esc", L"\x238B"}, {L"Home", L"\x2196"},
        {L"End", L"\x2198"}, {L"PgUp", L"\x21DE"}, {L"PgDn", L"\x21DF"}, {L"Left", L"\x2190"}, {L"Right", L"\x2192"}, {L"Up", L"\x2191"},
        {L"Down", L"\x2193"}, {L"Space", L"Space"}};
    auto word = [](wchar_t c) { return std::iswalnum(wint_t(c)) != 0; };
    std::wstring out;
    for (size_t i = 0; i < s.size();) {
        if (i == 0 || !word(s[i - 1])) {
            bool ctrl = false, shift = false, alt = false;
            size_t j = i;
            for (bool more = true; more;) {
                more = false;
                for (auto [name, flag] : {std::pair{L"Ctrl+", &ctrl}, std::pair{L"Cmd+", &ctrl}, std::pair{L"Shift+", &shift}, std::pair{L"Alt+", &alt}})
                    if (s.compare(j, std::wcslen(name), name) == 0 && j + std::wcslen(name) < s.size()) j += std::wcslen(name), *flag = more = true;
            }
            if (ctrl || shift || alt || whole) {
                std::wstring mods = std::wstring(alt ? L"\x2325" : L"") + (shift ? L"\x21E7" : L"") + (ctrl ? L"\x2318" : L"");
                std::wstring key;
                size_t end = j;
                for (const auto& [name, symbol] : kKeys) {
                    const size_t n = std::wcslen(name);
                    if (s.compare(j, n, name) == 0 && (j + n == s.size() || !word(s[j + n]))) {
                        if (!symbol && mods.empty()) break;  // (a "click" with no modifier is a word)
                        key = symbol ? std::wstring(symbol) : L"-" + std::wstring(name), end = j + n;
                        break;
                    }
                }
                if (key.empty() && j < s.size() && s[j] == L'F' && j + 1 < s.size() && std::iswdigit(wint_t(s[j + 1]))) {
                    end = j + 1;
                    while (end < s.size() && std::iswdigit(wint_t(s[end]))) ++end;
                    if (end < s.size() && word(s[end])) end = j;
                    else key = s.substr(j, end - j);
                }
                if (key.empty() && !mods.empty() && j < s.size() && s[j] > L' ' && (j + 1 == s.size() || !word(s[j + 1]) || !word(s[j])))
                    key = std::wstring(1, wchar_t(std::towupper(wint_t(s[j])))), end = j + 1;
                if (!key.empty()) {
                    out += mods + key;
                    i = end;
                    continue;
                }
            }
        }
        out += s[i++];
    }
    return out;
#else
    (void)whole;
    return s;
#endif
}
std::wstring shellKeysText(const std::wstring& s) { return shellKeysText(s, false); }

// A shortcut as the menus show it (shellKeysText: the Mac symbols on macOS).
std::wstring shortcutText(const std::wstring& s) { return shellKeysText(s, true); }

// On macOS the Control key is no shortcut's key (a shortcut's Ctrl is Cmd there): Control+T is not T. (The host gives
// Cmd as kSuper and also as kCtrl, so that the views' Ctrl keys are Cmd: the Control key itself is SDL's modifier state.)
bool chordIs(const stardraft::KeyChord& c, const draw::KeyEvent& e) {
    draw::Key k{};
    if (!keyOfChord(c.key, k) || k != e.key) return false;
    if (e.rightAlt) return false;  // (right Alt: AltGr on many layouts, Ctrl+Alt on Windows; its keys type characters)
#ifdef __APPLE__
    if (SDL_GetModState() & SDL_KMOD_CTRL) return false;
#endif
    return c.ctrl == ((e.mods & kShortcutCtrl) != 0) && c.shift == ((e.mods & draw::kShift) != 0) && c.alt == ((e.mods & draw::kAlt) != 0);
}

// The command of the table with this native id (nullptr: the item is not in the table).
const stardraft::Command* tableCommand(int id) {
    const auto it = gCommandIds.find(id);
    return it == gCommandIds.end() ? nullptr : gCommands.find(it->second);
}

bool sdlDataUndo(bool redo, const std::wstring& done = {});  // (sdl_data.inc: undo and redo in the Data workspace)
void sdlUndoSteps(bool redo, size_t steps);  // (sdl_history.inc: Undo, Redo and the undo history's jumps)
void sdlShowUndoHistory();
void sdlShowMapHistory(int at = -1);

void sdlExportMapImage();  // (sdl_map_image.inc: File > Export map image)
void sdlClassicToggleCode();  // (sdl_map_pages.inc: the Classic triggers page's code pane)
void sdlClassicLayoutChanged();
void sdlTrigLayoutMenu(draw::View& from, draw::Point at, bool details);  // (sdl_triggers.inc: where the panels are)
void sdlClassicQuickAdd();  // (sdl_classic_triggers.inc: Q on the Classic triggers page)
void sdlClassicFind();
void sdlClassicSearch();
void sdlClassicAdd(int what);  // (sdl_classic_triggers.inc: T, C, A)
void sdlClassicEditText();  // (sdl_classic_triggers.inc: Edit > Triggers > Edit triggers as text)
bool sdlOptionsRuns(int id);     // (sdl_options.inc: the Program options commands)
bool sdlOptionsCommand(int id);

// Whether the SDL program runs the command now. The others are grayed, and their keys do nothing.
bool sdlUpdatesRuns(int id);  // (sdl_updates.inc: Look for updates on start, Crash reports, Maps)
bool sdlHelpRuns(int id);  // (sdl_help.inc: Help > Documentation, F1)
void showScmscxSdl();  // (sdl_scmscx.inc: File > Import from SCMSCX)
void sdlShowHelp(const std::string& topic);  // (sdl_help.inc: the Help workspace, or its window)
void sdlDataTableCommand(int view = -1);  // (sdl_data.inc: View > Data: 0 the entry view, 1 the table view, -1 the other one)
bool sdlDataTableTab(int tab);
void sdlHelpQuick();  // (sdl_help.inc: Q in the Help workspace)
void sdlClassicQuick();  // (sdl_map_pages.inc: Q on the Map data page)
bool sdlCollabRuns(int id);  // (sdl_collab.inc: File > Collaborative editing)
bool sdlCollabLocks(int id);  // (a participant's tab: terrain only)
bool sdlCollabEnabled(int id);
bool sdlCollabCommand(int id);
bool sdlRuns(int id) {
    if (sdlOptionsRuns(id) || sdlUpdatesRuns(id) || sdlHelpRuns(id) || sdlCollabRuns(id)) return true;
    switch (id) {
    case ID_FILE_OPEN:
    case ID_FILE_SAVE:
    case ID_FILE_SAVEAS:
    case ID_FILE_EXPORTIMAGE:  // (core/map_image.inc)
    case ID_FILE_EXPORTMAP:
    case ID_FILE_EXIT:
    case ID_EDIT_UNDO:
    case ID_EDIT_REDO:
    case ID_EDIT_HISTORY:
    case ID_MAP_HISTORY:
    case ID_WS_MAP:
    case ID_WS_DATA:
    case ID_WS_TRIGGERS:
    case ID_WS_ASSETS:
    case ID_WS_PROJECT:
    case ID_WS_BRIEFING:
    case ID_WS_FILES:
    case ID_WS_HELP:
    case ID_WS_AISCRIPTS:
    case ID_WS_SCREENS:
    case ID_WS_ELEMENTS:
    case ID_GO_TRIGGERS:  // Ctrl+Shift+T, B, Enter, A, D: the tab's triggers, briefing, properties, assets, data
    case ID_GO_BRIEFING:
    case ID_GO_PROPS:
    case ID_GO_ASSETS:
    case ID_GO_DATA:
    case ID_SCEN_PROPS:  // the map's pages: the rail and the menus open them as the workspaces do
    case ID_SCEN_PLAYERS:
    case ID_SCEN_CLASSIC:
    case ID_SCEN_CLASSICTRIG:
    case ID_FILE_NEW:  // the New page (sdl_new_page.inc) and the program options / feedback (sdl_options.inc)
    case ID_PROJ_NEW:
    case ID_PROJ_OPEN:  // the project commands (sdl_project.inc)
    case ID_PROJ_FROMMAP:
    case ID_PROJ_ADDSCRIPT:
    case ID_PROJ_ADDMUSIC:
    case ID_PROJ_ADDDOTS:
    case ID_PROJ_ADDPICTURES:
    case ID_PROJ_FOLDER:
    case ID_PROJ_SETTINGS:
    case ID_GAMEMOD_NEW:  // (sdl_project.inc)
    case ID_GAMEMOD_NEWMAP:
    case ID_GAMEMOD_NEWUNIT:
    case ID_GAMEMOD_SHOW:
    case ID_FILE_REOPEN_MOD:
    case ID_GAMEMOD_OPEN:
    case ID_GAMEMOD_EXPORT:
    case ID_GAMEMOD_FOLDER:
    case ID_GAMEMOD_START:
    case ID_GAMEMOD_PACK:
    case ID_GAMEMOD_BUILD:
    case ID_GAMEMOD_LOADER:
    case ID_OPT_WINDOW:
    case ID_HELP_FEEDBACK:
    case ID_HELP_UPDATES:  // Check for updates (sdl_updates.inc)
    case ID_EDIT_RENAME:  // the location's rename and the quick picker (sdl_map_dialogs.inc)
    case ID_QUICKPICK:
    case ID_PIE_PALETTE:
    case ID_COMMANDS: return true;
    case ID_PROJ_IMPORT: return true;
    case ID_FILE_SCMSCX: return true;  // (sdl_scmscx.inc)
    case ID_TRIG_EUDERROR: return activeProject() != nullptr;
    case ID_TRIG_FIND: return gWorkspace == Workspace::Triggers || (gWorkspace == Workspace::ClassicTriggers && !sdlDynamicShown());
    case ID_CT_TEXT:
    case ID_CT_ADD_TRIGGER:
    case ID_CT_ADD_CONDITION:
    case ID_CT_ADD_ACTION: return gWorkspace == Workspace::ClassicTriggers && !sdlDynamicShown();  // (not on the Dynamic triggers page)
    case ID_HELP_ABOUT:  // (sdl_options.inc) and the links
    case ID_VIEW_KIT:
    case ID_HELP_DISCORD:
    case ID_HELP_GITHUB: return true;
    case ID_PROJ_COMPILE:  // Build (core/project_build.inc), the Log, the StarCraft folder and the shell's own commands below
    case ID_VIEW_LOG:
    case ID_OPT_INSTALL:
    case ID_OPT_CMBWFOLDER:
    case ID_OPT_TERRAINOVERRIDE:
    case ID_OPT_TERRAINOVERRIDEFILE:
    case ID_OPT_GAMETERRAINS:
    case ID_OPT_PASSAGES:
    case ID_OPT_PASSAGESFILE:
    case ID_SCEN_CHECK:
    case ID_RECENT_CLEAR_MAPS:
    case ID_RECENT_CLEAR_PROJECTS:
    case ID_DOCK_MINI_LEFT:
    case ID_DOCK_MINI_RIGHT:
    case ID_DOCK_TOOLS_LEFT:
    case ID_DOCK_TOOLS_RIGHT: return true;
    case ID_VIEW_TRIGCOMPACT: return gWorkspace == Workspace::Triggers;  // (the EUD triggers' page)
    case ID_VIEW_TRIGCODE: return gWorkspace == Workspace::Triggers || gWorkspace == Workspace::ClassicTriggers;  // the triggers pages' code pane
    case ID_DATA_TABLE:  // the Data workspace's views (sdl_data.inc): on a tab that has the Table view; Map data's (sdl_classic_table.inc)
    case ID_DATA_ENTRY: return (gWorkspace == Workspace::Data && sdlDataTableTab(dataState().datTab)) || (gWorkspace == Workspace::ClassicSettings && gClassic);
    case ID_QUICKOPEN:  // the core's commands (core/commands_core.inc, core/map_edit_commands.inc)
    case ID_FILE_CLOSE:
    case ID_FILE_CLOSEALL:
    case ID_TAB_NEXT:
    case ID_TAB_PREV:
    case ID_HELP_ISSUE:
    case ID_EDIT_CUT:
    case ID_EDIT_COPY:
    case ID_EDIT_PASTE:
    case ID_EDIT_DUPLICATE:
    case ID_EDIT_DELETE:
    case ID_EDIT_SELECTALL:
    case ID_EDIT_TERRAINUNITS:
    case ID_EDIT_TERRAINDOODADS:
    case ID_EDIT_MOVENULL:
    case ID_EDIT_SELNEAREST:
    case ID_OPT_LOCWRAP:
    case ID_OPT_STRICT:
    case ID_OPT_SNAPVALID:
    case ID_OPT_ILLEGAL:
    case ID_OPT_STACK:
    case ID_OPT_RESDIST:
    case ID_OPT_RANDOMFACING:
    case ID_OPT_SNAPBUILDINGS:
    case ID_OPT_DRAGBACK:
    case ID_OPT_DRAGOBJECTS:
    case ID_OPT_FUNMODE:
    case ID_OPT_MANYSTARTS:
    case ID_OPT_ANIMATE:
    case ID_OPT_ANIMATESPRITES:
    case ID_OPT_ANIMATEWATER:
    case ID_DOODAD_FIT:
    case ID_DOODAD_NEAREST:
    case ID_DOODAD_ANYWHERE:
    case ID_DOODAD_KEEP:
    case ID_DOODAD_TO_TERRAIN:
    case ID_TERRAIN_TOPROTECTED:
    case ID_GRID_CUSTOM:
    case ID_VIEW_TOWNS:  // View > Show town areas, and the other pathing overlays (core/path_overlay.inc)
    case ID_VIEW_WALK:
    case ID_VIEW_PATHS:
    case ID_PATHSIZE_SMALL:
    case ID_PATHSIZE_MEDIUM:
    case ID_PATHSIZE_LARGE: return true;
    default: break;
    }
    if (id >= ID_PLAYER_1 && id < ID_PLAYER_1 + 12) return true;  // the keys 1 to 0 and = (player 12)
    if (id >= ID_TOOL_KEY && id < ID_TOOL_KEY + 4) return true;   // V, B, A, F
    if (id >= ID_SHAPE_KEY && id < ID_SHAPE_KEY + 19) return true;  // I, O, P, X, E, H, J, W, K, M, N, C, Z (Shift: filled), Shift+F, Shift+T, Shift+W
    if (id == ID_TERRAIN_KIND_NEXT) return true;                   // Ctrl+Alt+T
    if (id >= ID_MIRROR_KEY && id < ID_MIRROR_KEY + 7) return true;  // Alt+0 to Alt+6: the symmetry
    if (id >= ID_RAIL_KEY && id < ID_RAIL_KEY + 9) return true;   // Ctrl+1 to Ctrl+9
    if (id >= ID_SNAP_UNITS && id <= ID_SNAP_LOCATIONS) return true;
    if (id >= ID_GRID_SIZE && id < ID_GRID_SIZE + int(std::size(kGridPresets))) return true;
    if (id >= ID_RECENT_MAP && id < ID_RECENT_MAP + kRecentMax) return true;
    if (id >= ID_RECENT_PROJECT && id < ID_RECENT_PROJECT + kRecentMax) return true;
    return gCommandIds.count(id) != 0;  // the Map workspace's table (registerMapCommands)
}

// Whether the item is enabled now: it runs, and it is there for the open tab (a map, its mode).
// While a simulation shows (Tools > Simulate), the commands that change the map, or what a click on it does, are gray:
// the map shows the game, not the map. Saving, the view, the tabs and the other workspaces stay.
bool simBarShown();  // (sdl_simulation.inc)
bool simCommandEnabled(int id);  // (sdl_simulation.inc)
bool simLocksCommand(int id) {
    return (id >= ID_EDIT_UNDO && id <= ID_EDIT_DUPLICATE) || id == ID_CREATE_MIRRORED || id == ID_EDIT_HISTORY || id == ID_MAP_HISTORY || id == ID_EDIT_SNAPGRID || (id >= ID_EDIT_ARRANGE && id < ID_EDIT_ARRANGE + 12) || id == ID_EDIT_TERRAINUNITS || id == ID_EDIT_TERRAINDOODADS || id == ID_EDIT_MOVENULL || id == ID_EDIT_SELNEAREST ||
           (id >= ID_MODE_TERRAIN && id <= ID_MODE_ELEMENTS) || (id >= ID_PLAYER_1 && id < ID_PLAYER_1 + 12) || id == ID_QUICKPICK ||
           (id >= ID_TOOL_KEY && id < ID_TOOL_KEY + 4) || (id >= ID_SHAPE_KEY && id < ID_SHAPE_KEY + 19) || id == ID_TERRAIN_KIND_NEXT || (id >= ID_TERRAIN_KIND && id < ID_TERRAIN_KIND + kTerrainKinds) || (id >= ID_MIRROR_KEY && id < ID_MIRROR_KEY + 7) || id == ID_REVEAL_PLACE || id == ID_REVEAL_REMOVE || id == ID_SCEN_PLAYERS ||
           (id >= ID_MEASURE_AREA && id <= ID_MEASURE_AREA_CLEAR) || id == ID_SCEN_PROPS || id == ID_SCEN_CLASSIC || id == ID_SCEN_CLASSICTRIG || id == ID_PROJ_FROMMAP;
}

// An earlier state on the timeline (core/views_timeline.inc): the same, and the other commands of a map's tools. The other
// workspaces stay: they show the map as it is now.
bool pastLocksCommand(int id) {
    if (id == ID_MAP_HISTORY || id == ID_SCEN_PLAYERS || id == ID_SCEN_PROPS || id == ID_SCEN_CLASSIC || id == ID_SCEN_CLASSICTRIG || id == ID_PROJ_FROMMAP) return false;
    return simLocksCommand(id) || id == ID_SYMMETRY_OPTIONS || id == ID_EDIT_RENAME || id == ID_PIE_PALETTE || id == ID_EDIT_RESIZEMAP || id == ID_MODE_LAYERS ||
           id == ID_VIEW_UNITLIST || id == ID_SCEN_PATHCHECK || (id >= ID_SELECT_TERRAIN && id < ID_SELECT_TERRAIN + 8) || (id >= ID_CHANGE_SELECTION && id < ID_CHANGE_SELECTION + 5) || (id >= ID_LAYER_CMD && id < ID_LAYER_CMD + 10) || (id >= ID_DECORATE && id <= ID_DECORATE_OPTIONS) || id == ID_CMBW_REPAIRISOM;
}

// The commands of mods (ids.inc gameMods; File > Reopen as > Map with a mod is one of them).
bool modCommand(int id) { return (id >= ID_GAMEMOD_NEW && id <= ID_GAMEMOD_BUILD) || id == ID_VIEW_MODLIGHT || id == ID_TOOLS_MODLIGHT; }
// The commands that this build does not have: of mods, and of the features of 1.0 (ids.inc features10).
bool hiddenCommand(int id) {
    if (modCommand(id)) return !gameMods();
    return id >= ID_THEME_SKIN && id < ID_THEME_SKIN + 3 && !features10();
}

bool sdlEnabled(int id) {
    if (!sdlRuns(id) || hiddenCommand(id)) return false;
    if (mapPickBlocks(id)) return false;  // (a trigger value's pick on the map: no edit, mode or tool, VIEW-77)
    if (sdlCollabRuns(id)) return sdlCollabEnabled(id);
    if (sdlCollabLocks(id)) return false;
    if ((id == ID_MODE_LAYERS || (id >= ID_LAYER_CMD && id < ID_LAYER_CMD + 10) || id == ID_VIEW_FLOATPAL + int(Mode::Layers)) && !mapLayersShown()) return false;
    if ((id == ID_MODE_ELEMENTS || id == ID_VIEW_FLOATPAL + int(Mode::Elements)) && !elementsModeShown()) return false;
    if (id == ID_LAYER_UNITWARNINGS && !gUnitWarningsOption) return false;  // (off for every map in Program options)
    if ((id == ID_CMBW_REPAIRISOM || id == ID_CMBW_CHECKCOMMENTS) && !modTab()) return false;  // (a Cosmonarchy map's tab only)
    if ((id == ID_CMBW_TERRAINMAPPER || id == ID_CMBW_PASSAGES || id == ID_CMBW_NEW) && !cmbwInstalled()) return false;  // (the mod installed)
    if ((id == ID_FILE_NEWCLASSIC || id == ID_PROJ_NEW) && !gDataOk) return false;  // (the game's files: the start page says why)
    if (id == ID_CMBW_RECOLOR && !cmbwMode()) return false;  // (a Cosmonarchy map's tab)
    if (id == ID_CMBW_OPEN || id == ID_FILE_REOPEN_SCR || id == ID_FILE_REOPEN_SC)  // (a map with a file, not a project's; another kind than the tab's)
        if (!reopenAsEnabled(id == ID_CMBW_OPEN ? 2 : id == ID_FILE_REOPEN_SC ? 1 : 0)) return false;
    if ((id == ID_VIEW_HD || id == ID_VIEW_HD2 || id == ID_VIEW_CARBOT || id == ID_VIEW_HDSD) && sdArtOnly()) return false;  // (SD art only: cmbwKeepSd)
    if (simBarShown() && simLocksCommand(id)) return false;
    if (simBarShown() && id == ID_SYMMETRY_OPTIONS) return false;
    if (timelinePast() && pastLocksCommand(id)) return false;
    if (id >= ID_SIM_PLAY && id <= ID_SIM_CLOSE && !simCommandEnabled(id)) return false;  // (the bar's: while it shows)
    if (mapCommand(id) && !docOpen() && !(activeGameMod() && gameModCommand(id))) return false;
    if ((id == ID_GAMEMOD_EXPORT || id == ID_GAMEMOD_FOLDER || id == ID_GAMEMOD_NEWUNIT) && !activeGameMod()) return false;
    if ((id == ID_GAMEMOD_PACK || id == ID_GAMEMOD_BUILD) && !activeGameMod()) return false;
    if (id == ID_TOOLS_MODLIGHT && !tabHasLightSettings()) return false;
    if (id == ID_GAMEMOD_SHOW && tabMod().empty()) return false;
    if ((id == ID_GAMEMOD_START || id == ID_GAMEMOD_NEWMAP) && anyTabMod().empty()) return false;  // (a map with a mod too)
    if (id == ID_FILE_REOPEN_MOD && (!gDataOk || gState.data.isClassic() || !mapCanReopen())) return false;
    if (((id >= ID_GAMEMOD_START && id <= ID_GAMEMOD_LOADER) || id == ID_GAMEMOD_BUILD) && !modLoaderReady()) return false;
    if ((id == ID_GAMEMOD_NEW || id == ID_GAMEMOD_OPEN) && !gDataOk) return false;
    if ((id == ID_EDIT_UNDO || id == ID_EDIT_REDO || id == ID_EDIT_HISTORY) && gWorkspace == Workspace::Help) return false;  // (GitHub 384)
    if (id == ID_EDIT_SNAPGRID && (gWorkspace != Workspace::Map || !canSnapToGrid(gState))) return false;  // (a selection in the map)
    if (id >= ID_EDIT_ARRANGE && id < ID_EDIT_ARRANGE + 12 && (gWorkspace != Workspace::Map || !canArrange(gState))) return false;  // (units to arrange)
    if (id == ID_CREATE_MIRRORED && gState.ed && gState.ed->isProtectedMap()) return false;
    if (!editInWorkspace(id)) return false;  // (the map's Edit commands in another workspace: core/commands_core.inc)
    // The start page or the New page over the open map (File > New, the tabs' +): the map's commands are gray, as on the
    // Windows program's page tabs (a Delete or Paste would change the map nobody sees).
    if (mapCommand(id) && (gStartOpen || gNewOpen) && gWorkspace == Workspace::Map) return false;
    // ...and the other workspaces (the side bar's items, Ctrl+1 to 9, View and Scenario's pages): the page stays until
    // Create or Cancel.
    if (newPageCovers() && ((id > ID_WS_MAP && id <= ID_WS_FILES) || id == ID_WS_AISCRIPTS || id == ID_WS_SCREENS || id == ID_WS_ELEMENTS || id == ID_SCEN_PROPS || id == ID_SCEN_PLAYERS || id == ID_SCEN_CLASSIC ||
                            id == ID_SCEN_CLASSICTRIG))
        return false;
    if (id == ID_PROJ_COMPILE && gBuilding) return false;  // (a build runs)
    if (mapMenuGrayed(id)) return false;                    // (Paste with no copy: core/map_edit_commands.inc)
    return activeGameMod() ? commandInMode(id) : commandForMode(id, projectMode());
}

// The top tool bar's icons are enabled as the menu items are (core/views_topbar.inc).
bool commandEnabled(int id) { return sdlEnabled(id); }

// The menu item's text in the program's language, without its access keys (core/views_shortcuts.inc).
std::wstring accessFree(std::wstring s) { return shortcutsLabel(s); }

// What "Report feedback on ..." names at `at` of `from` (sdl_feedback_name.inc): the part there, else `pane`, else the
// workspace.
std::wstring sdlFeedbackOn(draw::View& from, draw::Point at, const std::wstring& pane) {
    const std::vector<std::wstring> names = feedbackNamesAt(from, at);
    if (!names.empty() && !(feedbackGeneral(names.front()) && !pane.empty())) return names.front();
    if (!pane.empty()) return pane;
    draw::View* top = &from;
    while (top->parent()) top = top->parent();
    if (top != gRoot && gHost)  // (in a dialog or a pop-out: its title)
        if (const std::wstring title = gHost->windowTitle(*top); !title.empty()) return shellTr(title.c_str());
    return names.empty() ? feedbackWorkspaceName(gWorkspace) : names.front();
}

// Where `at` of `from` is, for the report's "In:" line, from the window to the part: its window's title, and the names
// around it ("Program options > Overlays"), without `on` itself. Empty: the main window, with no other name.
std::wstring sdlFeedbackPlace(draw::View& from, draw::Point at, const std::wstring& on) {
    std::vector<std::wstring> parts;
    auto put = [&](const std::wstring& t) {
        if (!t.empty() && t != on && std::find(parts.begin(), parts.end(), t) == parts.end()) parts.push_back(t);
    };
    for (const std::wstring& t : feedbackNamesAt(from, at)) put(t);
    draw::View* top = &from;
    while (top->parent()) top = top->parent();
    if (top == gRoot) put(feedbackWorkspaceName(gWorkspace));
    else if (gHost) put(shellTr(gHost->windowTitle(*top).c_str()));
    std::wstring out;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) out += (out.empty() ? L"" : L" > ") + *it;
    return out;
}

void showFeedbackSdl(const std::wstring& on);  // (sdl_options.inc)
void showFeedbackSdl(const std::wstring& on, draw::View* owner, const std::wstring& place);

// --rclick in a snapshot (kit::Menu's test hook): the items of the menu that opens next go to the output ("menu:
// <label>"). With gMenuShotPick n >= 0, item n runs and the menu does not open; with -1, the menu opens and the
// snapshot shows it (the host paints it over the window), and gMenuShotOpen says so. An item n with a submenu shows the
// submenu. -2: no snapshot click.
int gMenuShotPick = -2;
int gMenuShotSub = -1;  // (x,y:n.m: item m of item n's submenu runs)
std::string gMenuShotLabel;  // (Menu=<label>: the item with that label runs, wherever it is in the menu or a submenu)
bool gMenuShotOpen = false;
std::vector<std::string>* gMenuShotLabels = nullptr;  // (sdlRightClickGrid: the labels of the menu that opens go here, nothing runs)
bool sdlMenuShot(const std::vector<kit::MenuItem>& items) {
    if (gMenuShotLabels) {
        for (const kit::MenuItem& it : items) gMenuShotLabels->push_back(it.separator ? "-" : narrow(it.label));
        return true;
    }
    if (gMenuShotPick == -2) return false;
    for (const kit::MenuItem& it : items) {
        std::printf("menu: %s%s\n", it.separator ? "-" : narrow(it.label).c_str(), it.checked ? " (checked)" : "");
        for (const kit::MenuItem& in : it.sub) std::printf("submenu: %s%s\n", in.separator ? "-" : narrow(in.label).c_str(), in.checked ? " (checked)" : "");
    }
    const int n = std::exchange(gMenuShotPick, -2);
    if (const std::string label = std::exchange(gMenuShotLabel, {}); !label.empty()) {
        const auto run = [&](const kit::MenuItem& it) { return !it.separator && it.enabled && it.run && narrow(it.label) == label && (it.run(), true); };
        for (const kit::MenuItem& it : items)
            if (run(it) || std::any_of(it.sub.begin(), it.sub.end(), run)) return true;
        std::printf("menu: no item %s to pick (WRONG)\n", label.c_str());
        return true;
    }
    if (n < 0) return gMenuShotOpen = true, false;
    const int sub = std::exchange(gMenuShotSub, -1);
    if (n < int(items.size()) && sub >= 0 && sub < int(items[size_t(n)].sub.size())) {
        const kit::MenuItem& it = items[size_t(n)].sub[size_t(sub)];
        std::printf("menu: picked %s\n", narrow(it.label).c_str());
        if (it.enabled && it.run) it.run();
        return true;
    }
    if (n < int(items.size()) && !items[size_t(n)].sub.empty() && gRoot) {  // a submenu's item: the snapshot shows the submenu
        gMenuShotOpen = true;
        const std::vector<kit::MenuItem>& in = items[size_t(n)].sub;
        kit::Menu::popup(*gRoot, {gRoot->width() / 3, gRoot->height() / 4}, in, kit::Menu::measure(in));
        return true;
    }
    if (n < int(items.size()) && items[size_t(n)].enabled && items[size_t(n)].run) items[size_t(n)].run();
    return true;
}

// "Report feedback on <on>..." at the end of a context menu, as every Windows context menu ends (popupMenu).
// owner: the root view of the window the menu opens in (the feedback dialog opens over it); null: the main window.
std::string sdlHelpTopicAt(draw::View* from, draw::Point at, const std::wstring& on, std::wstring& title);  // (sdl_help.inc)
void sdlShowHelp(const std::string& topic);
// "Help on <section>" at `at` of `items` (the group of Report feedback): the section of what is at `pt` of `from` (the
// right click; null: of the name `on`). Not when the menu has a help item of its own (a Data field's), nor when no
// help topic is found. True: it went in.
bool sdlInsertHelpItem(std::vector<kit::MenuItem>& items, const std::wstring& on, size_t at, draw::View* from = nullptr, draw::Point pt = {}) {
    for (const kit::MenuItem& it : items)
        if (it.label.rfind(L"Help for ", 0) == 0 || it.label.rfind(shellTr(L"Help for "), 0) == 0) return false;
    std::wstring title;
    const std::string topic = sdlHelpTopicAt(from, pt, on, title);
    if (topic.empty()) return false;
    kit::MenuItem help;
    help.label = shellTr(L"Help on ") + title;
    help.icon = int(UiIcon::Help);
    help.run = [topic] { sdlShowHelp(topic); };
    items.insert(items.begin() + std::ptrdiff_t(std::min(at, items.size())), std::move(help));
    return true;
}
// from, pt: the right click (Help on: what is there); null: the name `on`.
void sdlAddFeedbackItem(std::vector<kit::MenuItem>& items, const std::wstring& on, draw::View* owner = nullptr, draw::View* from = nullptr,
                        draw::Point pt = {}) {
    if (!items.empty()) items.push_back(kit::MenuItem{}), items.back().separator = true;
    sdlInsertHelpItem(items, on, items.size(), from, pt);  // ("Help on <section>" first, in the same group)
    kit::MenuItem fb;
    fb.label = shellTr(L"Report feedback on ") + on + (on.empty() || on.back() != L'\x2026' ? L"\x2026" : L"");
    fb.icon = int(kFeedbackIcon);
    fb.iconColor = draw::Color(kFeedback);  // (as the Windows menus' feedbackBitmap)
    // (the place now: the view may be gone when the item runs)
    fb.run = [on, owner, place = from ? sdlFeedbackPlace(*from, pt, on) : std::wstring()] { showFeedbackSdl(on, owner, place); };
    items.push_back(std::move(fb));
}
// A context menu (the Windows popupMenu): `items` at `at` of `from`, then the feedback item (on: sdlFeedbackOn).
bool sdlPopupMenu(draw::View& from, draw::Point at, std::vector<kit::MenuItem> items, const std::wstring& on, kit::MenuOptions opts) {
    draw::View* owner = &from;  // the window's root: the feedback dialog opens over that window (a dialog, a pop-out)
    while (owner->parent()) owner = owner->parent();
    sdlAddFeedbackItem(items, on, owner, &from, at);
    ImDrawList list(ImGui::GetDrawListSharedData());  // (the menu's text measured with a canvas of its own)
    kit_sdl::ImguiCanvas measure(list, nullptr);
    return kit::Menu::popup(from, at, items, kit::Menu::measure(items, &measure), std::move(opts));
}

// A right click that no view took in a dialog or a pop-out (Program options, About, the block help, a value's
// pop-out...; SdlHost's right-click hook): a menu with only "Report feedback on ...", as the Windows program's
// feedbackAfterRightClick, about the view there, else the window's title, else the workspace. Not when the click
// opened a menu, not on a text field (it has its own menu), not in the feedback dialog itself.
extern FeedbackView* gFbView;  // (sdl_options.inc)
void sdlWindowRightClick(draw::View& root, draw::Point at, const std::wstring& title) {
    if (kit::Menu::open() || (gFbView && &root == static_cast<draw::View*>(gFbView))) return;
    std::vector<kit::MenuItem> items;  // a floating palette's window: Dock in the side bar first (as the side bar's Make floating)
    if (&root == static_cast<draw::View*>(&gFloatPalView) && gFloatPalOpen) items.push_back(sdlPaletteFloatItem(gFloatPalMode));
    if (auto* pv = dynamic_cast<PalettePanelView*>(&root); pv && pv->floating) items.push_back(sdlPaletteFloatItem(pv->mode));
    sdlPopupMenu(root, at, std::move(items), sdlFeedbackOn(root, at, title.empty() ? std::wstring() : std::wstring(shellTr(title.c_str()))));
}

// A right click that a view took in any window, or that no view of the main window took: when no menu opened for it, the
// menu with only Report feedback opens (an empty part of a list or a pane, a picture). Not where the right button does
// something of its own: the map (a tool stops), the Custom isom terrain editor and the Ramp and bridge mapper (it
// accepts, it erases).
void sdlRightClickTaken(draw::View& root, draw::Point at, const std::wstring& title) {
    draw::Point local;
    draw::View* const under = root.viewAt(at, local);
    if (gRoot && under == static_cast<draw::View*>(&gRoot->map) && !simBarShown()) return;  // (a simulation: its map has no menu of its own)
    for (draw::View* v = under; v; v = v->parent())
        if (dynamic_cast<IsomRulesView*>(v) || dynamic_cast<PassagesView*>(v)) return;
    shellPost([r = &root, at, title] {  // (a view's menu may open after the event)
        if (kit::Menu::open() || !gHost || (r != gRoot && !gMenuShotLabels && !gHost->hasWindow(r)) || (gFbView && r == static_cast<draw::View*>(gFbView))) return;
        sdlPopupMenu(*r, at, {}, sdlFeedbackOn(*r, at, title.empty() ? title : std::wstring(shellTr(title.c_str()))));
    });
}

// A text field's edit menu (kit::TextField::setMenuHook): its items, then Report feedback as every menu has. The
// feedback dialog's own box keeps the plain menu.
bool sdlTextFieldMenu(kit::TextField& field, draw::Point at, const std::vector<kit::MenuItem>& items) {
    draw::View* top = &field;
    while (top->parent()) top = top->parent();
    if (!gHost || (gFbView && top == static_cast<draw::View*>(gFbView))) return false;
    const draw::Point o = field.origin(), pt{at.x + o.x, at.y + o.y};  // (from the window: a field with no name takes its parent's)
    const std::wstring title = top == gRoot ? std::wstring() : gHost->windowTitle(*top);
    sdlPopupMenu(*top, pt, items, sdlFeedbackOn(*top, pt, title.empty() ? title : std::wstring(shellTr(title.c_str()))));
    return true;
}

// A core menu model as kit items (a pick runs `pick` with the item's id; a check, a gray item as the model has them).
std::vector<kit::MenuItem> sdlModelItems(const MenuModel& model, std::function<void(int)> pick) {
    std::vector<kit::MenuItem> out;
    for (const MenuItem& it : model) {
        kit::MenuItem k;
        if (it.kind == MenuItem::Kind::Separator) k.separator = true;
        else {
            k.label = accessFree(it.label), k.shortcut = it.shortcut, k.checked = it.checked, k.enabled = !it.grayed && it.id != 0;
            const int id = it.id;
            k.run = [pick, id] { pick(id); };
        }
        out.push_back(std::move(k));
    }
    return out;
}

std::vector<kit::MenuItem> recentItems(bool projects) {
    const std::vector<std::wstring>& list = projects ? gRecentProjects : gRecentMaps;
    const int base = projects ? ID_RECENT_PROJECT : ID_RECENT_MAP;
    std::vector<kit::MenuItem> out;
    for (size_t i = 0; i < list.size() && i < size_t(kRecentMenu); ++i) {
        kit::MenuItem k;
        k.label = list[i];
        const int id = base + int(i);
        k.run = [id] { command(id); };
        out.push_back(std::move(k));
    }
    if (out.empty()) {
        kit::MenuItem none;
        none.label = L"None";
        none.enabled = false;
        out.push_back(std::move(none));
    }
    return out;
}

// The core's menu model as kit items: a popup's items, a command's text, check and enabled state and its run.
std::vector<kit::MenuItem> toKit(const MenuModel& items) {
    std::vector<kit::MenuItem> out;
    for (const MenuItem& it : items) {
        kit::MenuItem k;
        switch (it.kind) {
        case MenuItem::Kind::Separator: k.separator = true; break;
        case MenuItem::Kind::Popup:
            k.label = accessFree(it.label);
            if (it.recent == "maps") k.sub = recentItems(false);
            else if (it.recent == "projects") k.sub = recentItems(true);
            else k.sub = toKit(it.items);
            // (gray when none of its items can run: Tools > Decorate terrain with no map)
            k.enabled = std::any_of(k.sub.begin(), k.sub.end(), [](const kit::MenuItem& s) { return !s.separator && s.enabled; });
            break;
        case MenuItem::Kind::Command: {
            k.label = accessFree(it.label), k.shortcut = it.shortcut;  // (the keymap's: core/menu_model.inc; the menus show it with shortcutText)
            const stardraft::Command* tc = tableCommand(it.id);
            k.checked = it.checked || (tc && tc->isChecked()) || mapMenuCheck(it.id) == 1;
            k.enabled = !it.grayed && sdlEnabled(it.id);
            const int id = it.id;
            k.run = [id] { command(id); };
            break;
        }
        }
        out.push_back(std::move(k));
    }
    return out;
}

// Find command (Ctrl+P): each item of the menu bar in the quick picker's list, found by its name, its menus or its
// keys. Out of its menu a name can say too little: an item of a submenu ("Regions") or one whose name another item has
// too ("Units": Mode, Layers, Workspaces) starts with its menu's name ("Pathing: Regions", "Mode: Units"), unless it has
// it already ("Show grid"). Under it, the row's menus and keys; an option has a check box (on or off); an item that
// cannot run now is gray (picked, it says so). Enter runs the item as its menu item does. After them, the options of
// Program options that are on or off or one of some (its check boxes and the theme), under "Options > Program options >
// <tab>": Enter changes the option as its control does.
struct FindCommandRow {
    int id;
    std::wstring name;
    bool enabled;
    bool program = false;  // an option of Program options (it runs with no window, in each workspace)
};
struct ProgramOptionRow {
    int id;
    const wchar_t* name;  // (in the list; its control's label can say too little out of its row)
    const wchar_t* tab;
    bool on;
};
std::vector<ProgramOptionRow> sdlProgramOptionRows();  // (sdl_options.inc)
std::vector<FindCommandRow> gFindCommandRows;
void sdlFindCommand() {
    gQuickCustom.cue = tr(L"Find command or option");
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::ChevronRight;  // (a command; an option has its check box)
    gQuickCustom.rows = [] {
        std::vector<PaletteUnit> out;
        gFindCommandRows.clear();
        auto lower = [](std::wstring s) {
            std::transform(s.begin(), s.end(), s.begin(), ::towlower);
            return s;
        };
        struct Found {
            const MenuItem* it;
            std::wstring path, menu;  // its menus ("View > Display > Pathing"), the last of them
        };
        std::vector<Found> found;
        std::map<std::wstring, int> names;  // how many items have each name
        std::function<void(const MenuModel&, const std::wstring&, const std::wstring&)> walk = [&](const MenuModel& items, const std::wstring& path,
                                                                                                    const std::wstring& menu) {
            for (const MenuItem& it : items) {
                if (it.kind == MenuItem::Kind::Popup) {
                    const std::wstring name = accessFree(it.label);
                    if (it.recent.empty()) walk(it.items, (path.empty() ? L"" : path + L" > ") + name, name);  // (not the recent files)
                    continue;
                }
                if (it.kind != MenuItem::Kind::Command || !it.id || it.id == ID_COMMANDS) continue;
                found.push_back({&it, path, menu});
                ++names[lower(accessFree(it.label))];
            }
        };
        const MenuModel model = buildMenuModel();
        walk(model, L"", L"");
        for (const Found& f : found) {
            const MenuItem& it = *f.it;
            const std::wstring& path = f.path;
            {
                const stardraft::Command* tc = tableCommand(it.id);
                const int check = mapMenuCheck(it.id);
                const bool option = it.checked || (tc && tc->checked) || check >= 0;
                const bool on = it.checked || (tc && tc->isChecked()) || check == 1;
                const bool enabled = !it.grayed && sdlEnabled(it.id);
                const std::wstring keys = shortcutText(it.shortcut);
                std::wstring allKeys;  // (each key of the command: a search by any of them finds it)
                for (const std::wstring& k : keymapAllTexts(it.id)) allKeys += L" " + shortcutText(k);
                PaletteUnit u;
                u.value = int(gFindCommandRows.size());
                u.label = accessFree(it.label);
                const bool submenu = path.find(L" > ") != std::wstring::npos, twice = names[lower(u.label)] > 1;
                if ((submenu || twice) && lower(u.label).find(lower(f.menu)) == std::wstring::npos) u.label = f.menu + L": " + u.label;
                u.section = path + (keys.empty() ? L"" : L"   " + keys);
                u.mark = uint8_t((option ? kQuickMarkOption : 0) | (on ? kQuickMarkOn : 0) | (enabled ? 0 : kQuickMarkGray));
                u.hay = u.label + L" " + path + L" " + keys + allKeys;
                std::transform(u.hay.begin(), u.hay.end(), u.hay.begin(), ::towlower);
                gFindCommandRows.push_back({it.id, u.label, enabled});
                out.push_back(std::move(u));
            }
        }
        for (const ProgramOptionRow& o : sdlProgramOptionRows()) {
            if (std::any_of(found.begin(), found.end(), [&](const Found& f) { return f.it->id == o.id; })) continue;  // (a menu has it)
            PaletteUnit u;
            u.value = int(gFindCommandRows.size());
            u.label = tr(o.name);
            u.section = std::wstring(tr(L"Options")) + L" > " + tr(L"Program options") + L" > " + tr(o.tab);
            u.mark = uint8_t(kQuickMarkOption | (o.on ? kQuickMarkOn : 0));
            u.hay = u.label + L" " + u.section;
            std::transform(u.hay.begin(), u.hay.end(), u.hay.begin(), ::towlower);
            gFindCommandRows.push_back({o.id, u.label, true, true});
            out.push_back(std::move(u));
        }
        return out;
    };
    gQuickCustom.run = [](int v) {
        if (v < 0 || v >= int(gFindCommandRows.size())) return;
        const FindCommandRow& r = gFindCommandRows[size_t(v)];
        if (!r.program && (!r.enabled || !sdlEnabled(r.id))) return setMessage(tr(L"Not available now: ") + r.name);
        command(r.id);
    };
    shellShowQuickPickerCustom();
}

bool sdlNativeMenusRebuild(const MenuModel& model);  // (sdl_native_menus.inc: the system's menu bar on macOS)
void sdlNativeMenusPoll();

// Makes the menu bar again from the model (its checks, its enabled items, the recent lists): the window's, and the
// system's when the program uses it (macOS).
void rebuildMenus() {
    if (!gRoot) return;
    const MenuModel model = buildMenuModel();
    std::vector<kit::MenuGroup> groups;
    for (const MenuItem& top : model) groups.push_back(kit::MenuGroup{accessFree(top.label), toKit(top.items)});
    gRoot->menus.setMenus(std::move(groups));
    gMenusDirty = !sdlNativeMenusRebuild(model);  // (a system menu that is open: again on a later frame)
}

// The frame hook's part: the menus are made again when they changed and none is open (an open menu keeps its items).
void sdlKeyRecordingFollow();  // (sdl_options.inc)
void menusIfDirty() {
    sdlKeyRecordingFollow();
    // Undo, Redo and Paste follow the edits (an edit does not say that the menus changed): the menus are made again
    // when one of them goes gray or comes back.
    // (View > In-game view too: a zoom sets it off, and its check goes)
    gameViewFollow(gState);
    static int grayed = -1;
    // (and File > Reopen as: its name follows the tab's kind of map; Trigger code pane's check follows the </> button and the page)
    const int now = int(mapMenuGrayed(ID_EDIT_UNDO)) | int(mapMenuGrayed(ID_EDIT_REDO)) << 1 | int(mapMenuGrayed(ID_EDIT_PASTE)) << 2 | int(cmbwMode()) << 3 | int(gState.gameView) << 4 | int(trigCodePaneShown()) << 5;
    if (now != grayed) grayed = now, gMenusDirty = true;
    sdlNativeMenusPoll();  // (the Window menu's tabs)
    if (gMenusDirty && gRoot && gRoot->menus.openIndex() < 0) rebuildMenus();
}

// Runs a command of the keymap. F1 (Help > Documentation's key) opens the help of what has the keyboard when there is
// one (a Data field's page, a trigger check's part).
void keymapRun(int id) {
    if (id == ID_HELP_DOCS && sdlEnabled(ID_HELP_CONTEXT)) return command(ID_HELP_CONTEXT);
    command(id);
}

// Whether a command of the keymap runs here: its scope (the Map workspace) and the command's own rules.
bool keymapScopeOn(const stardraft::KeyCommand& c) { return c.scope == stardraft::KeyScope::Everywhere || gWorkspace == Workspace::Map; }

// The key of the event as a chord of the keymap (Ctrl is Cmd on macOS); false for a key that no shortcut has.
bool eventChord(const draw::KeyEvent& e, stardraft::KeyChord& c) {
    c.key = chordKeyName(e.key);
    if (c.key.empty()) return false;
    c.ctrl = (e.mods & kShortcutCtrl) != 0, c.shift = (e.mods & draw::kShift) != 0, c.alt = (e.mods & draw::kAlt) != 0;
    return true;
}

// Undo or Redo with its shortcut held down: the first step at the press, then, after a wait, one step at a time at a
// steady pace (VIEW-103). The pace is the program's, not the system's key repeat (often 30 a second, too fast to stop at
// the right step), and it counts from the end of a step: a slow step leaves no row of steps to run after the release.
// Another key, the release or a key with it (Shift) ends it.
struct UndoHold {
    static constexpr double kWaitMs = 500, kStepMs = 150;
    int id = 0;  // the command (0: none held)
    stardraft::KeyChord chord;
    double nextAt = 0;
    void begin(int command, const stardraft::KeyChord& c, double now) { id = command, chord = c, nextAt = now + kWaitMs; }
    void end() { id = 0; }
};
UndoHold gUndoHold;
double gUndoHoldTestMs = -1;  // a snapshot's clock (--key <keys>:hold<ms>); -1: the real one
double undoHoldNow() {
    if (gUndoHoldTestMs >= 0) return gUndoHoldTestMs;
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A key's repeat (the system sends it while the key is held). True when it is the held Undo or Redo.
bool undoHoldRepeat(const draw::KeyEvent& e) {
    stardraft::KeyChord c;
    if (!gUndoHold.id || !eventChord(e, c)) return false;
    if (!(c == gUndoHold.chord)) return gUndoHold.end(), false;
    const int id = gUndoHold.id;
    if (undoHoldNow() < gUndoHold.nextAt || !sdlEnabled(id)) return true;  // (no step left: nothing, until the release)
    keymapRun(id);
    gUndoHold.nextAt = undoHoldNow() + UndoHold::kStepMs;
    return true;
}

void aiFindBlock();  // (sdl_ai_scripts.inc)
// Ctrl+F in the AI Scripts workspace: Find a block. On the trigger pages: the search box of the Classic triggers page, Find in triggers in the Triggers workspace
// (its list has no search box). A command that has the key in the keymap goes first.
bool triggerSearchKey(const stardraft::KeyChord& c) {
    if (c.key != "F" || !c.ctrl || c.shift || c.alt) return false;
    if (gWorkspace == Workspace::AiScripts) return aiFindBlock(), true;
    if (!sdlEnabled(ID_TRIG_FIND)) return false;
    if (gWorkspace == Workspace::ClassicTriggers) sdlClassicSearch();
    else command(ID_TRIG_FIND);
    return true;
}

// A key that a shortcut runs (the window's keys, after the views that take them). True when one ran. The fixed keys
// first (core/keymap.inc: kFixedKeys; Ctrl+2 is the side bar's second item, T on the Classic triggers page adds a
// trigger), then the keymap's (each command of the key whose scope is on and that is enabled), then the first key of
// a two-key shortcut. Right Alt (AltGr) with a key runs nothing: it types a character on many keyboards.
bool shortcutRun(const draw::KeyEvent& e) {
    if (e.down && e.repeat && !e.rightAlt) return undoHoldRepeat(e);
    if (!e.down || e.rightAlt) return false;
    gUndoHold.end();
    for (const ProgramKey& k : kFixedKeys)
        if (const auto c = stardraft::parseShortcut(k.chord);
            c && chordIs(*c, e) && (!k.mapOnly || gWorkspace == Workspace::Map) && sdlEnabled(k.id)) {
            command(k.id);
            return true;
        }
    stardraft::KeyChord chord;
    if (!eventChord(e, chord)) return false;
#ifdef __APPLE__
    if (SDL_GetModState() & SDL_KMOD_CTRL) return false;  // (the Control key is no shortcut's key there: chordIs)
#endif
    for (const stardraft::KeyCommand* c : keymap().single(chord)) {
        int id = nativeOfKeyId(c->id);
        if (id == ID_PROJ_COMPILE && activeGameMod()) id = ID_GAMEMOD_BUILD;
        if (id && keymapScopeOn(*c) && sdlEnabled(id)) {
            keymapRun(id);
            if (id == ID_EDIT_UNDO || id == ID_EDIT_REDO) gUndoHold.begin(id, chord, undoHoldNow());
            return true;
        }
    }
    if (triggerSearchKey(chord)) return true;
    // The first key of a two-key shortcut: the second key comes to sequenceKey.
    if (keymap().isPrefix(chord)) {
        gSequenceFirst = chord;
        gSequenceFirstText = shortcutText(widen(stardraft::chordText(chord)));
        setMessage(gSequenceFirstText + L": " + std::wstring(shellTr(L"press the second key (Esc: none)")));
        return true;
    }
    return false;
}

// The second key of a two-key shortcut, before any view takes the key (a search box would type it): its command, or
// nothing (Esc, or a key that no shortcut has). True when the key was the second key.
bool sequenceKey(const draw::KeyEvent& e) {
    if (e.down && e.key == draw::Key::Escape && kitui::ItemDrag::escape()) return true;  // (Esc ends a list's drag)
    if (!gSequenceFirst) return false;
    if (e.key == draw::Key::None) return gSequenceFirst.reset(), setMessage(L""), false;  // (a press or a lost keyboard: SdlHost::setKeyFilter)
    if (!e.down) return false;
    if (e.repeat) return true;  // (the first key held: its repeats are no second key)
    const stardraft::KeyChord first = *std::exchange(gSequenceFirst, std::nullopt);
    if (e.key == draw::Key::Escape) return setMessage(L""), true;
    stardraft::KeyChord chord;
    if (!e.rightAlt && eventChord(e, chord)) {
        const auto found = keymap().second(first, chord);
        for (const stardraft::KeyCommand* c : found) {
            const int id = nativeOfKeyId(c->id);
            if (id && keymapScopeOn(*c) && sdlEnabled(id)) return setMessage(L""), keymapRun(id), true;
        }
        if (!found.empty()) return setMessage(gSequenceFirstText + L": " + std::wstring(shellTr(L"that command is not available here"))), true;
    }
    setMessage(gSequenceFirstText + L": " + std::wstring(shellTr(L"no command has that second key")));
    return true;
}

// A key pressed in the window (main_sdl.cpp's --key, for a snapshot): "Ctrl+A", "5", "Ctrl+Shift+Z" (Ctrl is Cmd on macOS).
// --rclick x,y[:n]: the right button pressed and let go at (x, y) of the window (the panes' own handling), then the
// posted work; the menu that opens shows its items in the output and runs item n (sdlMenuShot), or with no n stays
// open in the picture. `in`: the snapshot's view (the window, or a dialog of --dialog with its title: a click that no
// view takes there gets the dialogs' Report feedback menu, sdlWindowRightClick).
// STARDRAFT_RCLICK_GRID=<step>, in a snapshot: a right click on each point of a grid over the window on top (a dialog, a pop-out, else the main
// window). One line for each name that Report feedback gives: how many points, the first one, the name, where it
// is (the report's "In:"), and the view there (tools/feedback_names.py reads them). "(no menu)", "(no feedback)": what the point has instead.
void sdlRightClickGrid(int step, draw::View* in, const std::wstring& title) {
    if (!gRoot || !gHost || step < 1) return;
    draw::Point size{};
    draw::View& target = in ? *in : gHost->snapshotTop(*gRoot, size);
    if (in) size = {in->width(), in->height()};
    std::wstring name = title;
    if (name.empty() && &target != gRoot) name = gHost->windowTitle(target);
    kit::Menu::setTestHook(sdlMenuShot);
    draw::Host* before = target.host();
    if (!before) target.attach(gHost);
    struct Found { int n = 0; draw::Point at; };
    std::map<std::string, Found> found;
    auto each = [&](auto&& visit) {
        for (int y = step / 2; y < size.y; y += step)
            for (int x = step / 2; x < size.x; x += step) visit(draw::Point{x, y});
    };
    auto add = [&](draw::Point pt, const std::string& report, const std::string& more) {
        draw::Point local;
        const draw::View* under = target.viewAt(pt, local);
        Found& f = found[report + "\t" + more + "\t" + (under ? typeid(*under).name() : "none")];
        if (!f.n++) f.at = pt;
    };
    // First the names, with nothing clicked (a right click can select a row, or open another tab), then the clicks: whether
    // each opens a menu with Report feedback.
    const std::wstring pane = name.empty() ? name : std::wstring(shellTr(name.c_str()));
    each([&](draw::Point pt) {
        const std::wstring on = sdlFeedbackOn(target, pt, pane);
        add(pt, narrow(on), narrow(sdlFeedbackPlace(target, pt, on)));
    });
    each([&](draw::Point pt) {
        draw::Router router(target);
        std::vector<std::string> labels;
        gMenuShotLabels = &labels;
        draw::MouseEvent e;
        e.button = 1, e.pt = pt, e.kind = draw::MouseKind::Down;
        router.mouse(e);
        e.kind = draw::MouseKind::Up;
        const bool taken = router.mouse(e);
        if (!taken && &target != gRoot && labels.empty()) sdlWindowRightClick(target, pt, name);
        runPosted();
        if ((taken || &target == gRoot) && labels.empty()) sdlRightClickTaken(target, pt, name), runPosted();
        gMenuShotLabels = nullptr;
        const std::string r = narrow(shellTr(L"Report feedback on "));
        if (std::none_of(labels.begin(), labels.end(), [&](const std::string& l) { return l.rfind(r, 0) == 0; }))
            add(pt, labels.empty() ? "(no menu)" : "(no feedback)", labels.empty() ? "" : labels.front());
    });
    if (!before) target.attach(nullptr);
    std::printf("feedback grid: %dx%d step %d, window \"%s\"\n", size.x, size.y, step, narrow(name).c_str());
    for (const auto& [k, f] : found) std::printf("feedback at\t%d\t%d,%d\t%s\n", f.n, f.at.x, f.at.y, k.c_str());
}

void sdlRightClickShot(const std::string& spec, draw::View* in, const std::wstring& title) {
    int x = 0, y = 0, n = -1, sub = -1;
    draw::View* target = in ? in : gRoot;
    if (target && std::sscanf(spec.c_str(), "%d,%d:%d.%d", &x, &y, &n, &sub) == 4) gMenuShotSub = sub;
    if (!target || std::sscanf(spec.c_str(), "%d,%d:%d", &x, &y, &n) < 2) return void(std::fprintf(stderr, "--rclick %s: not x,y[:n]\n", spec.c_str()));
    kit::Menu::setTestHook(sdlMenuShot);  // (every kit menu: a text field's too)
    static const bool echo = std::getenv("STARDRAFT_RCLICK_ECHO") != nullptr;  // (tools/help_rclick_sweep.py: which click)
    if (echo) std::printf("rclick %d,%d\n", x, y);
    target->attach(gHost);  // the views are in the host while the click runs: a menu that opens shows in the picture
    draw::Router router(*target);
    draw::MouseEvent e;
    e.button = 1, e.pt = {x, y};
    e.kind = draw::MouseKind::Down;
    gMenuShotPick = n;  // (before the press: a text field's menu opens on it)
    gMenuShotOpen = false;
    router.mouse(e);
    e.kind = draw::MouseKind::Up;
    if (!router.mouse(e) && target != gRoot) sdlWindowRightClick(*target, e.pt, title);
    runPosted();
    gMenuShotPick = -2, gMenuShotSub = -1;
    target->attach(nullptr);
}

void sdlInputLine(const std::string& what);

// "pathnode" at the start of a mouse input's place (move, click, rclick: "pathnode:0"): the place of the first marked
// node of the Pathing problems overlay, in the middle of the view (pathingProblemsShotNode), as window pixels.
std::string sdlShotPathNode(char kind, const std::string& value) {
    if ((kind != 'm' && kind != 'c' && kind != 'r') || value.rfind("pathnode", 0) != 0) return value;
    float wx = 0, wy = 0;
    if (!gRoot || !pathingProblemsShotNode(wx, wy)) return std::printf("%c %s: no marked pathing node (WRONG)\n", kind, value.c_str()), "0,0";
    const draw::Point o = gRoot->map.origin();
    const int x = o.x + int(std::lround((wx - gState.camX) * gState.zoom)), y = o.y + int(std::lround((wy - gState.camY) * gState.zoom));
    return std::to_string(x) + "," + std::to_string(y) + value.substr(8);
}

// The window that takes a snapshot's keys and text now (SdlHost::snapshotTop): a dialog or pop-out that an input
// opened, else the main window. (The mouse: SdlHost::snapshotMouse finds the window under the point.)
// A dialog's view that is the picture (--dialog: main_sdl.cpp sets it): the snapshot's inputs go to it, not to the
// window under it.
draw::View* gShotView = nullptr;
draw::Point gShotViewSize;
draw::View& sdlShotRoot() { return gShotView ? *gShotView : *gRoot; }
draw::View& sdlShotTarget(draw::Point& size) {
    if (gShotView) return size = gShotViewSize, gHost ? gHost->snapshotTop(*gShotView, size) : *gShotView;
    size = {gRoot->width(), gRoot->height()};
    return gHost ? gHost->snapshotTop(*gRoot, size) : *gRoot;
}

// After a --key, --type or --ime: the view with the keyboard in the window that takes the keys now, on a line of its
// own: its kind and place (a dialog's Tab order), and for a text field its text, selection and composition, and
// whether the input method is on with its area at the caret (SDL_SetTextInputArea: the system's composition and
// candidate windows show there): "(WRONG)" when it is off or not at the caret.
bool gCaretCheck = false;  // --check caret (main_sdl.cpp)
extern OptionsView gOptionsView;  // (sdl_options.inc: its list of tabs has a name in the focus line)
void sdlFocusLine() {
    if (!gRoot || !gHost) return;
    draw::Point size;
    const draw::View& top = sdlShotTarget(size);
    gHost->snapshotLayout(top);  // (a field places its caret as it paints)
    const draw::View* f = gHost->focusedView(top);
    if (!f) return void(std::printf("  focus: none\n"));
    const draw::Point o = f->origin();
    std::string kind = "view", text;
    draw::Rect caret;
    bool typing = false;
    std::wstring comp;
    size_t a = 0, b = 0;
    if (const auto* t = dynamic_cast<const kit::TextField*>(f)) {
        kind = "text field", text = narrow(t->text()), caret = t->caretRect(), typing = true, comp = t->composition();
        a = t->model().selectionStart(), b = t->model().selectionEnd();
    } else if (const auto* r = dynamic_cast<const kit::RichField*>(f)) {
        kind = "rich field", text = narrow(r->plainText()), caret = r->caretRect(), typing = true, comp = r->composition();
        a = std::min(r->anchor(), r->caret()), b = std::max(r->anchor(), r->caret());
    } else if (const auto* bt = dynamic_cast<const kit::Button*>(f)) {
        kind = "button", text = narrow(bt->text());
    } else if (const auto* cb = dynamic_cast<const kit::ChoiceBox*>(f)) {
        kind = "check box", text = narrow(cb->label());
    } else if (dynamic_cast<const kit::Dropdown*>(f)) {
        kind = "dropdown";
    } else if (const auto* ts = dynamic_cast<const kit::TabStrip*>(f)) {
        kind = "tab strip", text = ts->selected() >= 0 ? narrow(ts->tabs()[size_t(ts->selected())].text) : "";
    } else if (gOptionsView.isTabList(f)) {  // Program options' list of tabs: the tab that shows
        kind = "tab list", text = gOptionsView.tab() >= 0 ? narrow(optionsview::kTabs[gOptionsView.tab()].name) : "";
    } else {  // a view with parts of its own: which view, and the part with the focus (View::focusedItem)
        if (dynamic_cast<const kit::MenuBar*>(f)) kind = "menu bar";
        else if (dynamic_cast<const TopBarView*>(f)) kind = "top bar";
        else if (dynamic_cast<const ModeBarView*>(f)) kind = "modes";
        else if (dynamic_cast<const TabsView*>(f)) kind = "tabs";
        else if (dynamic_cast<const RailView*>(f)) kind = "rail";
        else if (dynamic_cast<const PanelTabsView*>(f)) kind = "panel tabs";
        else if (dynamic_cast<const ToolStripView*>(f)) kind = "tool strip";
        else if (dynamic_cast<const PaletteGridView*>(f)) kind = "palette";
        else if (dynamic_cast<const MinimapView*>(f)) kind = "minimap";
        else if (dynamic_cast<const MapView*>(f)) kind = "map";
        else if (dynamic_cast<const LogPaneView*>(f)) kind = "log";
        else if (dynamic_cast<const msgbox::MessageView*>(f)) kind = "message box";
        else if (dynamic_cast<const PartStop*>(f)) kind = "part";
        text = narrow(f->focusedItem());
    }
    std::string shown;  // (one line: a line end as \n)
    for (const char ch : text)
        if (ch == '\n') shown += "\\n";
        else if (ch != '\r') shown += ch;
    std::printf("  focus: %s at %d,%d \"%s\"", kind.c_str(), o.x, o.y, shown.c_str());
    if (gCaretCheck) {  // --check caret: the caret and the end of the drawn letters of its line (the caret at the end)
        int right = -1;
        if (const auto* t = dynamic_cast<const kit::TextField*>(f)) right = t->textRight();
        else if (const auto* r = dynamic_cast<const kit::RichField*>(f)) right = r->textRight();
        if (right >= 0)
            std::printf(" [caret at %d, the letters end at %d %s]", caret.left, right, std::abs(caret.left - right) <= 1 ? "(yes)" : "(WRONG)");
    }
    if (typing) {
        draw::Rect area;
        const bool on = gHost->textInputState(*f, area);
        const draw::Rect want(o.x + caret.left, o.y + caret.top, o.x + caret.right, o.y + caret.bottom);
        const bool at = area.left == want.left && area.top == want.top && area.bottom == want.bottom;
        std::printf(" selected %zu-%zu composing \"%s\"; input method %s at %d,%d-%d,%d, the caret at %d,%d-%d,%d %s", a, b,
                    narrow(comp).c_str(), on ? "on" : "off", area.left, area.top, area.right, area.bottom, want.left, want.top, want.right,
                    want.bottom, on && at ? "(yes)" : "(WRONG)");
    }
    std::printf("\n");
}

void sdlPressKey(const std::string& chordIn) {
    const bool up = chordIn.size() > 3 && chordIn.compare(chordIn.size() - 3, 3, ":up") == 0;  // (<key>:up: the key's release, after a --key that holds it)
    // (<key>:hold<ms>: the key held for that long, with the system's repeats every 33 ms, then its release)
    const size_t holdAt = up ? std::string::npos : chordIn.rfind(":hold");
    const int holdMs = holdAt == std::string::npos ? 0 : std::clamp(std::atoi(chordIn.c_str() + holdAt + 5), 0, 60000);
    const std::string chord = up ? chordIn.substr(0, chordIn.size() - 3) : chordIn.substr(0, holdAt);
    // (RAlt+: the right Alt key, as AltGr gives it on Windows: Ctrl and Alt, the right one)
    const bool rightAlt = chord.rfind("RAlt+", 0) == 0;
    const auto c = stardraft::parseShortcut(rightAlt ? "Ctrl+Alt+" + chord.substr(5) : chord);
    draw::KeyEvent e;
    e.down = !up;
    if (!gRoot || !gHost || !c || !keyOfChord(c->key, e.key)) return void(std::fprintf(stderr, "--key %s: no such key\n", chord.c_str()));
    e.mods = (c->ctrl ? kShortcutCtrl : 0) | (c->shift ? draw::kShift : 0) | (c->alt ? draw::kAlt : 0);
    e.rightAlt = rightAlt;
    if (const char ch = c->key.size() == 1 ? c->key[0] : 0; ch >= '0' && ch <= '9')  // (the keys' places on a US keyboard)
        e.numberRow = ch == '0' ? 10 : ch - '0';
    else if (ch == '-' || ch == '=')
        e.numberRow = ch == '-' ? 11 : 12;
    draw::Point size;
    draw::View& target = sdlShotTarget(size);
    gHost->snapshotLayout(target);  // (a window that an input opened has painted before a key comes, as on the screen)
    if (holdMs) gUndoHoldTestMs = 0;
    gHost->snapshotKey(target, size.x, size.y, e);  // (the view with the focus first, then its parents: the window's keys)
    if (holdMs) {
        e.repeat = true;
        for (gUndoHoldTestMs = 250; gUndoHoldTestMs <= holdMs; gUndoHoldTestMs += 33) gHost->snapshotKey(target, size.x, size.y, e);
        gUndoHoldTestMs = -1;
        e.repeat = false, e.down = false;
        gHost->snapshotKey(target, size.x, size.y, e);
    }
    runPosted();
    sdlInputLine("key " + chord + (holdMs ? " held " + std::to_string(holdMs) + " ms" : ""));
    sdlFocusLine();
    if (gStartView.shown()) std::printf("key %s: start page: keys on %s\n", chord.c_str(), gStartView.keysOn().c_str());
}

// --type <text> in a snapshot: the text typed into the view with the focus (a search box, a number entry), as the
// keyboard's text events give it.
void sdlTypeText(const std::string& text) {
    if (!gRoot || !gHost) return;
    draw::Point size;
    draw::View& target = sdlShotTarget(size);
    gHost->snapshotText(target, size.x, size.y, text);
    runPosted();
    sdlInputLine("type " + text);
    sdlFocusLine();
}

// --ime <text>[@<caret>] in a snapshot: an input method's composition (Korean, Chinese, Japanese) as SDL gives it
// (SDL_EVENT_TEXT_EDITING): the text is not committed; its caret is <caret> characters in (default: at its end). An
// empty text ends the composition (a cancel); --type commits it, as the input method's text event does.
void sdlImeText(const std::string& spec) {
    if (!gRoot || !gHost) return;
    std::string text = spec;
    int start = -1;
    if (const size_t at = spec.rfind('@'); at != std::string::npos && at + 1 < spec.size() &&
                                           spec.find_first_not_of("0123456789", at + 1) == std::string::npos)
        text = spec.substr(0, at), start = std::atoi(spec.c_str() + at + 1);
    if (start < 0) {  // (SDL counts the characters: the bytes that start one)
        start = 0;
        for (const char ch : text) start += (static_cast<unsigned char>(ch) & 0xC0) != 0x80;
    }
    draw::Point size;
    draw::View& target = sdlShotTarget(size);
    gHost->snapshotCompose(target, size.x, size.y, text, start);
    runPosted();
    sdlInputLine("ime " + spec);
    sdlFocusLine();
}

// The output line after a --key, --type, --click, --drag, --move or --wait (as the Windows self-test's log: Delete,
// then Undo, gives the units back): the units, the doodads, the selection (the first selected unit's place) and the
// status bar's text ("no map" in place of the counts when no map is open); then, on a line of its own, what the
// workspace holds (sdl_shot_state.inc: the map's parts, the Data entry's changed values, the selected trigger's
// blocks...). This is the only state line. Then a line "  ui: ..." with the window's own parts (sdl_shot_state.inc:
// sdlShotUi: the page shown, the side bars' widths, the cursor, the New page's choices).
std::string sdlShotState();
std::string sdlShotUi();
draw::Point gShotMouse{-1, -1};  // where the last --click, --drag or --move left the mouse (the ui line's cursor)
double gInputLineMs = 0;  // the time of the input lines (the stats line's inputs do not count it: sdl_soak.inc)
void sdlInputLine(const std::string& what) {
    struct Timed {  // (the time of this line, into gInputLineMs)
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() { gInputLineMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timed;
    if (!gState.ed || !gState.ed->isOpen()) {
        std::printf("%s: no map: %s\n", what.c_str(), narrow(gState.message).c_str());
    } else {
        const auto& units = gState.ed->units();
        const auto& sel = gState.ed->selection();
        std::string first;
        if (!sel.empty() && sel[0] >= 0 && size_t(sel[0]) < units.size())
            first = " (the first at " + std::to_string(units[size_t(sel[0])].x) + "," + std::to_string(units[size_t(sel[0])].y) + ")";
        std::printf("%s: %zu units, %zu doodads, %zu selected%s: %s\n", what.c_str(), units.size(), gState.ed->doodads().size(), sel.size(),
                    first.c_str(), narrow(gState.message).c_str());
    }
    if (const std::string state = sdlShotState(); !state.empty()) std::printf("  state: %s\n", state.c_str());
    std::printf("  ui: %s\n", sdlShotUi().c_str());
    sdlFloatPaletteLine();  // (the floating palettes, once one is in use: sdl_palette_float.inc)
    if (gListPickShown) {  // a list picker is open: its search and the rows it shows
        const auto rows = gListPickShown->shownLabels();
        std::string s;
        for (size_t i = 0; i < rows.size() && i < 12; ++i) s += (i ? ", " : "") + narrow(rows[i]);
        std::printf("  picker: search \"%s\", %zu rows: %s\n", narrow(gListPickShown->searchField().text()).c_str(), rows.size(), s.c_str());
        for (const std::wstring& l : gListPickShown->freshLabels()) std::printf("  picker: a dot at %s\n", narrow(l).c_str());  // (TRG-251)
    }
}

void sdlMouseShot(const std::string& spec, char kind);
bool sdlShortcutPartCenter(const std::string& part, int& x, int& y);  // (sdl_options.inc)
bool popShotOpen(const std::function<void()>& open);  // (sdl_popshot.inc)
bool tilesSlotCenter(int k, int& x, int& y);  // (core/views_tiles.inc)
void sdlWheelShot(const std::string& spec);
void sdlPinchShot(const std::string& spec);
void sdlGestureShot(const std::string& spec, bool smartZoom);
std::string sdlScrollLine(int x, int y);
bool sdlScriptStep(char kind, const std::string& value);  // --script's own verbs (sdl_soak.inc)

// A snapshot's inputs (main_sdl.cpp: --key, --type, --click, --drag, --move, --wait; the option's letter k, t, c, d,
// m, w and its value) that have not run yet, in their order.
std::deque<std::pair<char, std::string>> gShotInputs;
int gShotInputCount = 0, gShotDeferredAt = 0;  // the inputs that ran; the input during which a dialog's answer waits (--pick defer:)
bool sdlShotDeferredAnswer();
bool sdlFileDialogOpen();
// Runs the next input (the main loop, or the loop of a modal window an input opened). False when there is none. A
// dialog's answer that waits (--pick defer:) comes after the input that follows the one that opened the dialog, or
// when there are no more inputs: its line is "wait dialog answer".
bool sdlShotInputNext() {
    if (sdlFileDialogOpen() && (gShotInputs.empty() || gShotInputCount >= gShotDeferredAt + 1) && sdlShotDeferredAnswer()) {
        runPosted();
        sdlInputLine("wait dialog answer");
        return true;
    }
    if (gShotInputs.empty()) return false;
    const auto [kind, spec] = gShotInputs.front();
    gShotInputs.pop_front();
    ++gShotInputCount;
    const std::string value = sdlShotPathNode(kind, spec);
    if (sdlScriptStep(kind, value)) return true;
    if (kind == 'k') sdlPressKey(value);
    else if (kind == 't') sdlTypeText(value);
    else if (kind == 'i') sdlImeText(value);
    else if (kind == 'w') {  // --wait ms: the program's timers that are due in that time run (a page that reads the map again)
        bool sdlCollabWait(int ms);  // (sdl_collab.inc: a shared map's messages need the real time)
        sdlCollabWait(std::atoi(value.c_str()));
        if (gHost) gHost->snapshotTimers(std::atoi(value.c_str()));
        advanceAnimsFor(std::atoi(value.c_str()));  // (Animate units: the units' ticks of that time)
        funAdvanceFor(std::atoi(value.c_str()));  // (Options > Fun mode: core/fun_mode.inc)
        runPosted();
        sdlInputLine("wait " + value);
    }
    else if (kind == 'o') popShotOpen([value] { sdlMouseShot(value, 'c'); });  // (--popclick: the pop-out goes into the picture)
    else if (kind == 'h') sdlWheelShot(value);
    else if (kind == 'p') sdlPinchShot(value);
    else if (kind == 'z' || kind == 'g') sdlGestureShot(value, kind == 'z');
    else sdlMouseShot(value, kind);  // 'c', 'd', 'l' or 'm'
    return true;
}

// A snapshot's click on a palette's item by its name (--click pal=<label>): the middle of that item, in the main
// window's pixels. First the palettes of the main window (in the views' order; an item under a panel's window does not
// count), then those of the open panels' windows (the last opened first). False: no palette shows the item.
bool sdlPaletteItemAt(const std::wstring& label, int& x, int& y) {
    auto underPanel = [](draw::Point pt) {
        for (const auto& p : gPanels)
            if (p->open && p->at.contains(pt)) return true;
        return false;
    };
    std::function<bool(draw::View&, draw::View&, draw::Point, bool)> find = [&](draw::View& root, draw::View& v, draw::Point off, bool mainWindow) {
        if (!v.visible()) return false;
        if (const auto* pal = dynamic_cast<const PaletteGridView*>(&v)) {
            draw::Point c, local;
            if (pal->itemCenter(label, c)) {
                const draw::Point o = pal->origin(), in{o.x + c.x, o.y + c.y}, onMain{off.x + in.x, off.y + in.y};
                const draw::View* hit = root.viewAt(in, local);
                if ((hit == pal || pal->isAncestorOf(*hit)) && !(mainWindow && underPanel(onMain))) return x = onMain.x, y = onMain.y, true;
            }
        }
        for (draw::View* ch : v.children())
            if (find(root, *ch, off, mainWindow)) return true;
        return false;
    };
    draw::View& root = sdlShotRoot();
    gHost->snapshotLayout(root);
    if (find(root, root, {0, 0}, true)) return true;
    for (auto it = gPanels.rbegin(); it != gPanels.rend(); ++it)
        if ((*it)->open) {
            draw::View& panel = *(*it)->view;
            gHost->snapshotLayout(panel);
            if (find(panel, panel, {(*it)->at.left, (*it)->at.top}, false)) return true;
        }
    return false;
}

// --click x,y[:mods] and --drag x0,y0-x1,y1[:mods] in a snapshot (main_sdl.cpp): the left button as a user's mouse
// gives it, in the window's pixels: the mouse comes to the first point, the button goes down, (a drag: the mouse moves
// to the second point in steps, the button held), the button goes up. The events go the host's way for a window's
// (SdlHost::snapshotMouse), with the modifier keys held (Shift, Ctrl, Alt, joined with +; Ctrl is Cmd on macOS);
// Double in the mods: a double click (a second press and release, SDL's clicks 2). Repeat<n> in a click's mods: n quick
// clicks at the point, as SDL counts them (clicks 1, 2, ... n: each even press is a double click to the views, each
// odd one a click: SdlHost). Quick in a click's mods: the click comes quickly after the click before it (SDL's clicks 2, anywhere: the
// system counts it as a double click when it is near the first). Undo in a drag's mods: Ctrl+Z is pressed halfway,
// while the button is held. Right in a click's mods: the right button; Menu<n>: a right click, and the menu that opens
// runs its item n (its items go to the output, as --rclick's: sdlMenuShot); Pick<n>: the same with a left click (a
// button that opens a menu, as a panel's Settings).
// The points are the main window's, as a user's mouse is on the screen: a pop-out that an input opened takes the
// events when the first point is on it, and a press outside it closes it; a dialog takes them in its own pixels.
// A drag can go on through more points: x0,y0-x1,y1-x2,y2... (the mouse moves to each in turn, in steps). Hold in a
// drag's mods: the button does not go up (the press goes on: a preview that shows while the button is held).
// --move x,y: only the mouse comes to the point (no button): a paste's copy follows it there. --lostdrag
// x0,y0-x1,y1[:mods]: a drag, but the window loses the focus (Alt+Tab) before the button goes up, and the release does
// not come (SDL_EVENT_WINDOW_FOCUS_LOST): the press ends there. `kind`: 'c', 'd', 'l' or 'm'.
void sdlMouseShot(const std::string& spec, char kind) {
    const bool lost = kind == 'l', drag = kind == 'd' || lost, moveOnly = kind == 'm';
    const std::string name = lost ? "lostdrag " : drag ? "drag " : moveOnly ? "move " : "click ";
    const size_t colon = spec.find(':');
    const std::string at = spec.substr(0, colon), mods = colon == std::string::npos ? "" : spec.substr(colon + 1);
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int got = drag ? std::sscanf(at.c_str(), "%d,%d-%d,%d", &x0, &y0, &x1, &y1) : std::sscanf(at.c_str(), "%d,%d", &x0, &y0);
    std::vector<std::pair<int, int>> via;  // a drag's points after the first (x1, y1: the last)
    if (drag && got == 4) {
        std::vector<std::string> parts{""};  // (a '-' after a digit separates two points; else it is a minus sign)
        for (size_t i = 0; i < at.size(); ++i)
            if (at[i] == '-' && i > 0 && std::isdigit(static_cast<unsigned char>(at[i - 1]))) parts.emplace_back();
            else parts.back() += at[i];
        for (size_t k = 1; k < parts.size(); ++k) {
            int px = 0, py = 0;
            if (std::sscanf(parts[k].c_str(), "%d,%d", &px, &py) != 2) got = 0;
            else via.push_back({px, py});
        }
        if (!via.empty()) x1 = via.back().first, y1 = via.back().second;
    }
    if (!drag && at.rfind("tile", 0) == 0 && gRoot && gHost) {  // tile<k>: the middle of the Tiles list's k-th slot
        gHost->snapshotLayout(*gRoot);
        if (tilesSlotCenter(std::atoi(at.c_str() + 4), x0, y0)) got = 2;
        else return void(std::printf("%s%s: the Tiles list does not show that slot (WRONG)\n", name.c_str(), spec.c_str()));
    }
    if (!drag && at.rfind("walk", 0) == 0 && gRoot && gHost) {  // walkbox: the Tiles list's walkability box; walk<k>: the k-th block of its pattern
        gHost->snapshotLayout(*gRoot);
        draw::View& v = at == "walkbox" ? static_cast<draw::View&>(gTilesPanel->walk()) : gTilesPanel->pattern();
        if (!v.shown()) return void(std::printf("%s%s: the Tiles list does not show that (WRONG)\n", name.c_str(), spec.c_str()));
        const draw::Rect r = at == "walkbox" ? draw::Rect{0, 0, v.width(), v.height()} : gTilesPanel->pattern().cellRect(std::clamp(std::atoi(at.c_str() + 4), 0, 15));
        const draw::Point o = v.origin();
        x0 = o.x + (r.left + r.right) / 2, y0 = o.y + (r.top + r.bottom) / 2, got = 2;
    }
    if (!drag && at.rfind("shortcut=", 0) == 0) {  // shortcut=<part>: the middle of a part of Program options > Keyboard shortcuts ('@' for ':')
        std::string part = at.substr(9);
        for (char& ch : part)
            if (ch == '@') ch = ':';
        if (sdlShortcutPartCenter(part, x0, y0)) got = 2;
        else return void(std::printf("%s%s: Keyboard shortcuts does not show that part (WRONG)\n", name.c_str(), spec.c_str()));
    }
    if (!drag && at.rfind("custom=", 0) == 0 && gRoot && gHost) {  // custom=<name>: the middle of that row of the Custom list (an item, or a heading's groups)
        gHost->snapshotLayout(*gRoot);
        if (gTilesPanel->stamps().itemCenter(widen(at.substr(7)), x0, y0)) got = 2;
        else return void(std::printf("%s%s: the Custom list does not show that row (WRONG)\n", name.c_str(), spec.c_str()));
    }
    if (!drag && at.rfind("pal=", 0) == 0 && gRoot && gHost) {  // pal=<label>: the middle of that item in a palette (sdlPaletteItemAt)
        if (sdlPaletteItemAt(widen(at.substr(4)), x0, y0)) got = 2;
        else return void(std::printf("%s%s: no palette shows that item (WRONG)\n", name.c_str(), spec.c_str()));
    }
    if (!drag && at.rfind("loceye=", 0) == 0 && gRoot && gHost) {  // loceye=<number>: the eye of that location in the Locations list (loceye=selected: of the selected one)
        gHost->snapshotLayout(*gRoot);
        const Editor* ed = appState().ed.get();
        const int loc = at == "loceye=selected" ? (ed ? ed->selectedLocation() : -1) : std::atoi(at.c_str() + 7) - 1;
        const auto it = std::find(gLocItems.begin(), gLocItems.end(), loc);
        const draw::Rect eye = it == gLocItems.end() ? draw::Rect{} : locationEyeRect(gLocList.rowRect(int(it - gLocItems.begin())));
        const draw::Point c{(eye.left + eye.right) / 2, (eye.top + eye.bottom) / 2}, o = gLocList.origin();
        if (it != gLocItems.end() && gLocList.visible() && gLocList.eyeAt(c) >= 0) x0 = o.x + c.x, y0 = o.y + c.y, got = 2;
        else return void(std::printf("%s%s: the Locations list does not show that eye (WRONG)\n", name.c_str(), spec.c_str()));
    }
    if (!gRoot || !gHost || got != (drag ? 4 : 2))
        return void(std::fprintf(stderr, "--%s%s: not %s[:mods]\n", name.c_str(), spec.c_str(), drag ? "x0,y0-x1,y1" : "x,y"));
    if (!drag) x1 = x0, y1 = y0;
    SDL_Keymod held = SDL_KMOD_NONE;
    bool twice = false, undoHalfway = false, right = false, middle = false, hold = false;
    int repeat = 1, menuPick = -2;
    Uint8 firstClicks = 1;
    std::stringstream in(mods);
    for (std::string m; std::getline(in, m, '+');) {
#ifdef __APPLE__
        if (m == "Ctrl") held = SDL_Keymod(held | SDL_KMOD_LGUI);
#else
        if (m == "Ctrl") held = SDL_Keymod(held | SDL_KMOD_LCTRL);
#endif
        else if (m == "Shift") held = SDL_Keymod(held | SDL_KMOD_LSHIFT);
        else if (m == "Alt") held = SDL_Keymod(held | SDL_KMOD_LALT);
        else if (m == "Double" && !drag) twice = true;
        else if (m == "Quick" && !drag && !moveOnly) firstClicks = 2;
        else if (m.rfind("Repeat", 0) == 0 && m.size() > 6 && !drag && !moveOnly) repeat = std::clamp(std::atoi(m.c_str() + 6), 1, 100);
        else if (m == "Undo" && drag) undoHalfway = true;
        else if (m == "Hold" && drag && !lost) hold = true;
        else if (m == "Right" && !drag && !moveOnly) right = true;
        else if (m == "Middle" && !moveOnly) middle = true, gNewView.middleDrag = true;  // (the test's drag: Drag map, whatever the setting is)  // (a drag too: the middle button held)
        else if (m.rfind("Menu=", 0) == 0 && m.size() > 5 && !drag && !moveOnly) right = true, menuPick = 0, gMenuShotLabel = m.substr(5);  // Menu=<label>
        else if (m.rfind("Menu", 0) == 0 && m.size() > 4 && !drag && !moveOnly) {  // Menu<item>, Menu<item>.<item of its submenu>
            const size_t dot = m.find('.');
            right = true, menuPick = std::atoi(m.c_str() + 4), gMenuShotSub = dot == std::string::npos ? -1 : std::atoi(m.c_str() + dot + 1);
        }
        else if (m.rfind("Pick", 0) == 0 && m.size() > 4 && !drag && !moveOnly) menuPick = std::atoi(m.c_str() + 4);
        else return void(std::fprintf(stderr, "--%s%s: %s is not Shift, Ctrl, Alt, Double, Quick, Repeat<n>, Right, Middle, Menu<n>, Menu=<label>, Pick<n>, Undo or Hold\n", name.c_str(), spec.c_str(), m.c_str()));
    }
    std::vector<SDL_Event> events;
    float px = float(x0), py = float(y0);
    auto move = [&](float x, float y, bool down) {
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.x = x, e.motion.y = y, e.motion.xrel = x - px, e.motion.yrel = y - py;
        e.motion.state = down ? (middle ? SDL_BUTTON_MMASK : SDL_BUTTON_LMASK) : 0;
        events.push_back(e);
        px = x, py = y;
    };
    auto button = [&](bool down, float x, float y, Uint8 clicks = 1) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = right ? SDL_BUTTON_RIGHT : middle ? SDL_BUTTON_MIDDLE : SDL_BUTTON_LEFT, e.button.down = down, e.button.clicks = clicks, e.button.x = x, e.button.y = y;
        events.push_back(e);
    };
    gHost->snapshotLayout(sdlShotRoot());  // (the window paints between a user's inputs: the views are placed, a page's fields too)
    move(float(x0), float(y0), false);
    if (!moveOnly) {
        button(true, float(x0), float(y0), firstClicks);
        if (drag)
            for (int i = 1; i <= 10 * int(via.size()); ++i) {  // (10 steps to each point)
                const auto [ax, ay] = i <= 10 ? std::pair<int, int>{x0, y0} : via[size_t((i - 1) / 10 - 1)];
                const auto [bx, by] = via[size_t((i - 1) / 10)];
                const float f = float((i - 1) % 10 + 1) / 10;
                move(float(ax) + float(bx - ax) * f, float(ay) + float(by - ay) * f, true);
                if (i == 5 && undoHalfway)
                    for (const bool down : {true, false}) {
                        SDL_Event k{};
                        k.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                        k.key.key = SDLK_Z, k.key.down = down;
#ifdef __APPLE__
                        k.key.mod = SDL_KMOD_LGUI;
#else
                        k.key.mod = SDL_KMOD_LCTRL;
#endif
                        events.push_back(k);
                    }
            }
        if (lost) {
            SDL_Event e{};
            e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
            events.push_back(e);
        } else if (!hold) {
            button(false, float(x1), float(y1), firstClicks);
        }
        if (twice) button(true, float(x0), float(y0), 2), button(false, float(x0), float(y0), 2);
        for (int k = 2; k <= repeat; ++k) button(true, float(x0), float(y0), Uint8(std::min(k, 255))), button(false, float(x0), float(y0), Uint8(std::min(k, 255)));
    }
    const SDL_Keymod before = SDL_GetModState();
    SDL_SetModState(held);
    if (menuPick != -2) kit::Menu::setTestHook(sdlMenuShot), gMenuShotPick = menuPick;  // (Menu<n>: the menu's item n runs)
    gHost->snapshotMouse(sdlShotRoot(), events);
    SDL_SetModState(before);
    runPosted();
    if (menuPick != -2) gMenuShotPick = -2, gMenuShotLabel.clear();
    gShotMouse = {x1, y1};
    sdlInputLine(name + spec);
}

// The map's camera before and after a --wheel or --pinch at the window's point (x, y) (the CHECKS read it): the point
// in the map view, then each camera: the map's point at the view's top left and the zoom.
struct SdlCamera {
    float x, y, zoom;
};
SdlCamera sdlCamera() { return {gState.camX, gState.camY, gState.zoom}; }
void sdlCameraLine(const std::string& what, const SdlCamera& was, float x, float y) {
    const draw::Point o = gRoot ? gRoot->map.origin() : draw::Point{};
    std::printf("%s: at map %.1f,%.1f; camera %.2f,%.2f zoom %.4f -> %.2f,%.2f zoom %.4f\n", what.c_str(), double(x - float(o.x)), double(y - float(o.y)),
                double(was.x), double(was.y), double(was.zoom), double(gState.camX), double(gState.camY), double(gState.zoom));
}

// --wheel x,y,dx,dy[:precise][:mac][:mods] in a snapshot: the wheel at (x, y) in the main window's pixels, as SDL gives it:
// dy notches away from the user, dx to the right (fractions allowed). precise: a trackpad's two-finger scroll (macOS:
// hasPreciseScrollingDeltas), not a wheel's notches; only macOS tells them apart, so elsewhere (with no mac) it is a
// smooth wheel's scroll, as the system gives it (a wheel's). mac: as macOS gives it on any system (dx and dy in tenths of
// points; a precise one is exact: the lists move by its distance). mods: Shift, Ctrl, Alt joined with + (Ctrl is Cmd
// on macOS). Repeat<n>: n notches in one input, with no frame of the main window between them (a pop-out under the
// point paints before each, as only its window paints when it scrolls). The output's line says the map's camera, and
// the scroll position of the lists under the point.
void sdlWheelShot(const std::string& spec) {
    std::stringstream parts(spec);
    std::string at, word;
    std::getline(parts, at, ':');
    bool precise = false, mac = false;
    int repeat = 1;
    SDL_Keymod held = SDL_KMOD_NONE;
    while (std::getline(parts, word, ':')) {
        if (word == "precise" || word == "mac") {
            (word == "mac" ? mac : precise) = true;
            continue;
        }
        if (word.rfind("Repeat", 0) == 0) {
            repeat = std::clamp(std::atoi(word.c_str() + 6), 1, 1000);
            continue;
        }
        std::stringstream keys(word);
        for (std::string m; std::getline(keys, m, '+');) {
#ifdef __APPLE__
            if (m == "Ctrl") held = SDL_Keymod(held | SDL_KMOD_LGUI);
#else
            if (m == "Ctrl") held = SDL_Keymod(held | SDL_KMOD_LCTRL);
#endif
            else if (m == "Shift") held = SDL_Keymod(held | SDL_KMOD_LSHIFT);
            else if (m == "Alt") held = SDL_Keymod(held | SDL_KMOD_LALT);
            else return void(std::fprintf(stderr, "--wheel %s: %s is not precise, Shift, Ctrl or Alt\n", spec.c_str(), m.c_str()));
        }
    }
    float x = 0, y = 0, dx = 0, dy = 0;
    if (!gRoot || !gHost || std::sscanf(at.c_str(), "%f,%f,%f,%f", &x, &y, &dx, &dy) != 4)
        return void(std::fprintf(stderr, "--wheel %s: not x,y,dx,dy[:precise][:mods]\n", spec.c_str()));
    std::vector<SDL_Event> events(2);
    events[0].type = SDL_EVENT_MOUSE_MOTION;
    events[0].motion.x = x, events[0].motion.y = y;
    events[1].type = SDL_EVENT_MOUSE_WHEEL;
    events[1].wheel.x = dx, events[1].wheel.y = dy, events[1].wheel.mouse_x = x, events[1].wheel.mouse_y = y;
    events[1].wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    const SdlCamera was = sdlCamera();
    const SDL_Keymod before = SDL_GetModState();
    SDL_SetModState(held);
    const std::string scrolledBefore = sdlScrollLine(int(x), int(y));
#ifndef __APPLE__
    precise = precise && mac;  // (Windows and Linux have no hook: a scroll with fractions is a smooth wheel's)
#endif
    gHost->setPreciseScrollHook([precise] { return precise; });
    gHost->setMacScrollTest(mac);
    if (gOverlaysVisible) gHost->snapshotLayout(*gRoot);  // (the Display card: its rows are where its paint puts them)
    draw::noteScriptedRest({int(x), int(y)});  // (as a user who moved there and rested: SHL-142)
    for (int k = 0; k < repeat; ++k) gHost->snapshotMouse(sdlShotRoot(), events);
    gHost->setMacScrollTest(false);
    gHost->setPreciseScrollHook(nullptr);
    SDL_SetModState(before);
    runPosted();
    sdlInputLine("wheel " + spec);
    sdlCameraLine("wheel " + spec, was, x, y);
    std::printf("wheel %s: scroll %s -> %s\n", spec.c_str(), scrolledBefore.c_str(), sdlScrollLine(int(x), int(y)).c_str());
}

// The scroll positions of the scrolling views under the window's point (x, y), from the inside out (the CHECKS read
// them): the kit's lists and trees and the program's pages (a view's scroll is what it paints from).
std::string sdlScrollLine(int x, int y) {
    if (!gRoot) return "-";
    draw::Point local;
    std::string out;
    for (draw::View* v = gRoot->viewAt({x, y}, local); v; v = v->parent()) {
        int at = -1;
        if (auto* l = dynamic_cast<kit::ListView*>(v)) at = l->scrollTop();
        else if (auto* t = dynamic_cast<kit::TreeView*>(v)) at = t->scrollY();
        else if (v == &gStartView) at = gStartView.scrollPos();
        if (at >= 0) out += (out.empty() ? "" : ",") + std::to_string(at);
    }
    return out.empty() ? "-" : out;
}

// --smartzoom x,y and --swipe x,y,left|right in a snapshot: a trackpad's gesture with the mouse at (x, y), as macOS's
// monitor gives it (mac_input.mm: SdlHost::pushGesture): a smart zoom (a double tap with two fingers), or a swipe of
// three fingers (left: the next tab). The output's line says the map's camera and the tabs.
void sdlGestureShot(const std::string& spec, bool smartZoom) {
    const std::string name = smartZoom ? "smartzoom " : "swipe ";
    float x = 0, y = 0;
    char dir[16] = {};
    const int got = smartZoom ? std::sscanf(spec.c_str(), "%f,%f", &x, &y) : std::sscanf(spec.c_str(), "%f,%f,%15s", &x, &y, dir);
    const std::string d = dir;
    if (!gRoot || !gHost || got != (smartZoom ? 2 : 3) || (!smartZoom && d != "left" && d != "right"))
        return void(std::fprintf(stderr, "--%s%s: not %s\n", name.c_str(), spec.c_str(), smartZoom ? "x,y" : "x,y,left|right"));
    std::vector<SDL_Event> events(2);
    events[0].type = SDL_EVENT_MOUSE_MOTION;
    events[0].motion.x = x, events[0].motion.y = y;
    events[1] = kit_sdl::SdlHost::gestureEvent(smartZoom ? draw::MouseKind::SmartZoom : draw::MouseKind::Swipe, d == "left" ? -1 : d == "right" ? 1 : 0);
    const SdlCamera was = sdlCamera();
    gHost->snapshotMouse(sdlShotRoot(), events);
    runPosted();
    sdlInputLine(name + spec);
    sdlCameraLine(name + spec, was, x, y);
}

// --pinch x,y,scale[:Alt] in a snapshot: a trackpad's pinch with the mouse at (x, y): it begins, the fingers move
// apart (scale more than 1) or together, it ends. Alt: held during it (the brush's size).
void sdlPinchShot(const std::string& spec) {
    float x = 0, y = 0, scale = 1;
    const size_t colon = spec.find(':');
    const std::string mods = colon == std::string::npos ? "" : spec.substr(colon + 1);
    if (!gRoot || !gHost || std::sscanf(spec.c_str(), "%f,%f,%f", &x, &y, &scale) != 3 || (!mods.empty() && mods != "Alt"))
        return void(std::fprintf(stderr, "--pinch %s: not x,y,scale[:Alt]\n", spec.c_str()));
    std::vector<SDL_Event> events(4);
    events[0].type = SDL_EVENT_MOUSE_MOTION;
    events[0].motion.x = x, events[0].motion.y = y;
    events[1].type = SDL_EVENT_PINCH_BEGIN;
    events[2].type = SDL_EVENT_PINCH_UPDATE;
    events[2].pinch.scale = scale;
    events[3].type = SDL_EVENT_PINCH_END;
    const SdlCamera was = sdlCamera();
    const SDL_Keymod before = SDL_GetModState();
    if (!mods.empty()) SDL_SetModState(SDL_Keymod(before | SDL_KMOD_LALT));
    gHost->snapshotMouse(sdlShotRoot(), events);
    SDL_SetModState(before);
    runPosted();
    sdlInputLine("pinch " + spec);
    sdlCameraLine("pinch " + spec, was, x, y);
}

// --command <name> in a snapshot: a command of the menus by its name in the command table (core/map_commands.inc:
// view.grid, view.ranges...) or one of the names below, as its menu item runs it. The output says whether the item is
// enabled (a gray item: "(WRONG)").
void sdlCommandShot(const std::string& name) {
    static const std::pair<const char*, int> kNames[] = {{"view.towns", ID_VIEW_TOWNS}, {"view.animate", ID_OPT_ANIMATE}, {"view.animateSprites", ID_OPT_ANIMATESPRITES}, {"view.animateWater", ID_OPT_ANIMATEWATER}, {"options.dragobjects", ID_OPT_DRAGOBJECTS}, {"craftmode", ID_OPT_FUNMODE}, {"view.log", ID_VIEW_LOG}, {"scen.check", ID_SCEN_CHECK},
                                                         {"edit.undo", ID_EDIT_UNDO}, {"edit.redo", ID_EDIT_REDO}, {"edit.history", ID_EDIT_HISTORY}, {"edit.mapHistory", ID_MAP_HISTORY},
                                                         {"project.open", ID_PROJ_OPEN}, {"project.frommap", ID_PROJ_FROMMAP}, {"project.addscript", ID_PROJ_ADDSCRIPT}, {"project.addmusic", ID_PROJ_ADDMUSIC}, {"project.adddots", ID_PROJ_ADDDOTS}, {"project.addpictures", ID_PROJ_ADDPICTURES},
                                                         {"file.exit", ID_FILE_EXIT}, {"file.scmscx", ID_FILE_SCMSCX},{"file.save", ID_FILE_SAVE}, {"tab.next", ID_TAB_NEXT}, {"options.restart", ID_OPT_RESTART},
                                                         {"options.unitsnap", ID_SNAP_UNITS},  // (Options > Units > Snap units to the grid)
                                                         {"options.movenull", ID_EDIT_MOVENULL},  // (Options > Terrain move leaves null tiles)
                                                         {"options.selnearest", ID_EDIT_SELNEAREST},  // (Options > Snap terrain selection to nearest tile edges)
                                                         {"options.stack", ID_OPT_STACK},  // (Options > Units > Can be on top of others)
                                                         {"options.tinticons", ID_OPT_TINTICONS},
                                                         {"mod.new", ID_GAMEMOD_NEW}, {"mod.newUnit", ID_GAMEMOD_NEWUNIT}, {"mod.start", ID_GAMEMOD_START}, {"mod.makeProgram", ID_GAMEMOD_PACK}, {"mod.build", ID_GAMEMOD_BUILD}, {"mod.downloadSamase", ID_GAMEMOD_LOADER}, {"mod.newMap", ID_GAMEMOD_NEWMAP}, {"mod.show", ID_GAMEMOD_SHOW},  // (File > Mod)
                                                         {"options.diagnostics", ID_OPT_DIAGNOSTICS},  // (Program options > Appearance > Unit icons)
                                                         {"view.pie", ID_PIE_PALETTE}};  // (View > Terrain pie palette)
    int id = -1;
    for (const auto& [native, cmd] : gCommandIds)
        if (cmd == name) id = native;
    for (const auto& [n, native] : kNames)
        if (name == n) id = native;
    if (id < 0) return void(std::printf("command %s: no such command (WRONG)\n", name.c_str()));
    if (!sdlEnabled(id)) return void(std::printf("command %s: the menu item is gray (WRONG)\n", name.c_str()));
    command(id);
    runPosted();
    pathOverlayPoll(true);  // (a pathing overlay: its analysis is done before the picture)
    if (pathingAnyOn()) pathingLayerPoll(true);  // (View > Display > Pathing: its regions too, and its problems)
    std::printf("command %s: ran (yes): %s\n", name.c_str(), narrow(gState.message).c_str());
}

// --- File dialogs -----------------------------------------------------------------------------------------------------

// A system file dialog's request: its result goes to `done` (an empty path when canceled) on the UI thread, with the
// index of the filter that the user selected (-1: the system does not say).
struct DialogCall {
    std::function<void(const fs::path&, int)> done;
};

// SDL's callback: another thread. The result is posted to the UI thread; the call's memory goes with it.
void dialogDone(void* data, const char* const* list, int filter) {
    std::unique_ptr<DialogCall> call(static_cast<DialogCall*>(data));
    const std::string picked = list && list[0] ? list[0] : std::string();
    const std::function<void(const fs::path&, int)> done = call->done;
    shellPost([done, picked, filter] { done(picked.empty() ? fs::path() : fs::path(widen(picked)), filter); });  // (UTF-8)
}

// The window the dialogs belong to: the main window (nullptr when there is none). (SDL_GetWindows' first window is the
// newest one: a menu that just closed, or a tooltip.)
SDL_Window* dialogWindow() { return gHost ? gHost->mainWindow() : nullptr; }

// The file and folder dialogs that are open. While one is open the program waits for it, as for a sheet: no window
// takes input (a click, a key, a tab switch, Close all, a quit), and no file opens from the system.
int gFileDialogsOpen = 0;
bool sdlFileDialogOpen() { return gFileDialogsOpen > 0; }
void sdlFileDialogBegins() {
    ++gFileDialogsOpen;
    if (gHost) gHost->setSheetOpen(true);
}
void sdlFileDialogEnds() {
    if (gFileDialogsOpen <= 0) return;
    --gFileDialogsOpen;
    if (gHost) gHost->setSheetOpen(false);
}
// The dialog's answer, on SDL's thread: the program takes input again (on the UI thread, before the answer's own work).
struct FileDialogWrap {
    SDL_DialogFileCallback answered;
    void* data;
};
void fileDialogAnswered(void* p, const char* const* list, int filter) {
    std::unique_ptr<FileDialogWrap> w(static_cast<FileDialogWrap*>(p));
    shellPost([] { sdlFileDialogEnds(); });
    w->answered(w->data, list, filter);
}

// A snapshot's dialog answer that waits (--pick defer:<path>): it comes after the next input, as a user's answer comes
// while the program runs. sdlShotDeferredAnswer gives it (true when there was one).
std::function<void()> gShotDeferred;
bool sdlShotDeferredAnswer() {
    if (!gShotDeferred) return false;
    const std::function<void()> f = std::exchange(gShotDeferred, {});
    f();
    return true;
}

// A snapshot's file and folder dialogs (main_sdl.cpp: --pick): none shows. Each answers at once with the next --pick
// in order (a path; "cancel", or none left: canceled; "filter<n>:<path>": the path with the filter n selected, from 0;
// else filter 0), and the output says what it asked: the kind, the title, the filters and where it starts.
bool gShotDialogs = false;
std::deque<std::string> gShotPicks;
std::deque<std::string> gShotListPicks;  // --listpick: the answers of the next lists of the Classic triggers page
// --box <n> in a snapshot: the answer of the next message box (its button n, from 0; the output says which button it took).
// A box with no answer left is shown as before (its keys do not reach it in a snapshot: it closes with its cancel button).
std::deque<int> gShotBoxes;
void popShotBox(const std::wstring& caption, const msgbox::Box& box);  // (sdl_popshot.inc)
int sdlShotBox(draw::View&, const std::wstring& caption, const msgbox::Box& box) {
    if (gShotBoxes.empty()) return -1;
    int k = gShotBoxes.front();
    gShotBoxes.pop_front();
    if (k < 0 || k >= int(box.buttons.size())) k = box.cancel;
    popShotBox(caption, box);
    std::printf("box: \"%s\": %s\n", narrow(caption).c_str(), narrow(box.buttons[size_t(k)].name).c_str());
    return k;
}

// Where a file or folder dialog starts, as SDL takes it (UTF-8): `folder`, or the nearest folder above it that is there
// (Windows' dialog does not open in a folder that is not there), with a separator at its end (a folder: SDL's dialogs on
// Windows and macOS take the last part of a path without one as the file's name), then `fileName` (a save dialog's).
// Empty when there is no such folder and no name: the system chooses.
std::string sdlDialogLocation(const fs::path& folder, const std::wstring& fileName = {}) {
    std::error_code ec;
    fs::path dir = folder;
    while (!dir.empty() && !fs::is_directory(dir, ec)) {
        const fs::path up = dir.parent_path();
        if (up == dir) dir.clear();
        else dir = up;
    }
    std::wstring where = dir.wstring();
    if (!where.empty() && where.back() != L'/' && where.back() != fs::path::preferred_separator) where += fs::path::preferred_separator;
    return narrow(where + fileName);
}

// Shows the system's file or folder dialog (asynchronous: `answered` gets the list, on any thread). `location` from
// sdlDialogLocation; `filters` must stay until the answer.
void sdlFileDialog(SDL_FileDialogType type, SDL_DialogFileCallback answered, void* data, const SDL_DialogFileFilter* filters,
                   int filterCount, const std::string& location, const std::string& title, bool many = false) {
    if (gShotDialogs || !gShotPicks.empty()) {  // (a demo's --pick answers too, while it has answers left)
        static const char* const kKinds[] = {"open", "save", "folder"};
        std::string list;
        for (int i = 0; i < filterCount; ++i) list += std::string(i ? " | " : "") + filters[i].name + " (" + filters[i].pattern + ")";
        std::string answer = gShotPicks.empty() ? std::string("cancel") : gShotPicks.front();
        if (!gShotPicks.empty()) gShotPicks.pop_front();
        std::printf("dialog: %s, title \"%s\", filters %s, starts at \"%s\": %s\n", kKinds[int(type) % 3], title.c_str(),
                    list.empty() ? "none" : list.c_str(), location.c_str(), answer.c_str());
        sdlFileDialogBegins();
        auto* wrap = new FileDialogWrap{answered, data};
        const bool later = answer.rfind("defer:", 0) == 0;
        if (later) answer = answer.substr(6);
        int filter = 0;
        if (answer.rfind("filter", 0) == 0 && answer.size() > 7 && std::isdigit(static_cast<unsigned char>(answer[6])) && answer.find(':') != std::string::npos)
            filter = std::atoi(answer.c_str() + 6), answer = answer.substr(answer.find(':') + 1);
        auto give = [wrap, answer, filter] {
            const char* const none[] = {nullptr};
            std::vector<std::string> each;  // (several files: a|b)
            for (size_t from = 0; from <= answer.size();) {
                const size_t end = std::min(answer.find('|', from), answer.size());
                each.push_back(answer.substr(from, end - from)), from = end + 1;
            }
            std::vector<const char*> picked;
            for (const std::string& one : each) picked.push_back(one.c_str());
            picked.push_back(nullptr);
            fileDialogAnswered(wrap, answer == "cancel" ? none : picked.data(), filter);  // (SDL: an empty list is a cancel)
        };
        if (later) gShotDeferred = give, gShotDeferredAt = gShotInputCount;
        else give();
        return;
    }
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, dialogWindow());
    if (filters && filterCount > 0) {
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, const_cast<SDL_DialogFileFilter*>(filters));
        SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, filterCount);
    }
    if (!location.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, location.c_str());
    // (the title says what to pick: the dialog's title bar on Windows and Linux, the panel's message on macOS)
    if (!title.empty()) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title.c_str());
    SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, many);
    sdlFileDialogBegins();
    SDL_ShowFileDialogWithProperties(type, fileDialogAnswered, new FileDialogWrap{answered, data}, props);
    SDL_DestroyProperties(props);
}

// The name of a map file from a save dialog, with a map's extension. `filter`: what the user selected in the dialog in place of its
// first filter (the system changes no name then): Scenario data gives .chk, and a filter of maps no .chk. Else the typed
// extension counts, and a name with none gets `usual` (".scx"). "Map v1.2" is "Map v1.2.scx": the part after the last dot is not a map's extension.
enum class SaveFilter { None, Map, Chk };
fs::path withMapExtension(fs::path p, SaveFilter filter = SaveFilter::None, const char* usual = ".scx") {
    if (p.empty()) return p;
    std::wstring ext = p.extension().wstring();
    for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
    const bool map = ext == L".scx" || ext == L".scm", chk = ext == L".chk";
    if (!map && !chk) return p += filter == SaveFilter::Chk ? ".chk" : filter == SaveFilter::Map ? ".scx" : usual;
    if (map && filter == SaveFilter::Chk) p.replace_extension(".chk");
    if (chk && filter == SaveFilter::Map) p.replace_extension(".scx");
    return p;
}

// Opens the system's open or save dialog (asynchronous: `done` runs later, on the UI thread; a save's path has its extension).
// `formats`: a save of the open map (File > Save as): the filters are the map formats, the open file's own kind first (SDL cannot select a filter),
// and `picked` gets the format of the filter that the user selected (int(MapFormat); -1: Scenario data, All files, a
// Cosmonarchy map, or a system that does not say).
void showFileDialog(bool save, std::function<void(const fs::path&)> done, std::function<void(const fs::path&, int)> picked = {}) {
    static const SDL_DialogFileFilter kOpen[] = {{"Maps and projects", "scx;scm;chk;stardraft;eds"},
                                                 {"StarCraft maps", "scx;scm"},
                                                 {"StarDraft 2 projects", "stardraft;eds"},
                                                 {"Scenario data", "chk"},
                                                 {"All files", "*"}};
    static const SDL_DialogFileFilter kMaps = {"StarCraft maps", "scx;scm"}, kRemastered = {"StarCraft: Remastered maps", "scx;scm"},
                                      kClassic = {"StarCraft 1.16.1 maps", "scx;scm"}, kChk = {"Scenario data", "chk"}, kAll = {"All files", "*"};
    const std::wstring untitled = L"Untitled.scx";
    bool cmbwMode();  // (core/cmbw.inc: a Cosmonarchy map is always saved for the 1.16.1 game)
    const bool formats = save && picked && gState.ed && !cmbwMode();
    const bool classicFirst = formats && gState.ed->mapFormat() == MapFormat::Classic;
    const fs::path own = formats ? gState.ed->path() : fs::path();
    const bool chkFirst = !own.empty() && withMapExtension(own, SaveFilter::Chk) == own;  // (the open file is a .chk)
    auto filters = std::make_shared<std::vector<SDL_DialogFileFilter>>();  // (they stay until the answer)
    if (chkFirst) filters->push_back(kChk);
    if (!formats) filters->push_back(kMaps);
    else filters->insert(filters->end(), {classicFirst ? kClassic : kRemastered, classicFirst ? kRemastered : kClassic});
    if (!chkFirst) filters->push_back(kChk);
    filters->push_back(kAll);
    auto* call = new DialogCall{[done = std::move(done), picked = std::move(picked), formats, save, chkFirst, filters](const fs::path& p, int filter) {
        fs::path to = p;
        int format = -1;
        if (save && !p.empty()) {
            const std::string name = filter >= 0 && filter < int(filters->size()) ? (*filters)[size_t(filter)].name : "";
            const bool maps = name == kMaps.name || name == kRemastered.name || name == kClassic.name;
            to = withMapExtension(p, filter <= 0 ? SaveFilter::None : name == kChk.name ? SaveFilter::Chk : maps ? SaveFilter::Map : SaveFilter::None, chkFirst ? ".chk" : ".scx");
            if (formats && maps) format = int(name == kClassic.name ? MapFormat::Classic : MapFormat::Remastered);
            // (the system asked about the name that was typed, not about this one)
            std::error_code ec;
            if (to != p && fs::exists(to, ec) && !shellAskYesNo(to.filename().wstring() + tr(L" already exists. Replace it?"), L"Save as", L"Replace", L"Cancel")) to.clear();
        }
        if (picked) picked(to, format);
        else done(to);
    }};
    // StarCraft's maps folder, where the game lists the maps (macOS: ~/Library/Application Support/Blizzard/StarCraft/
    // Maps), when it is there; else "" (the system chooses).
    auto mapsFolder = []() -> fs::path {
#ifdef __APPLE__
        std::error_code ec;
        if (const char* h = std::getenv("HOME"); h && *h)
            if (const fs::path d = fs::path(h) / "Library" / "Application Support" / "Blizzard" / "StarCraft" / "Maps"; fs::is_directory(d, ec)) return d;
#endif
        return {};
    };
    if (save) {
        // The map's own folder and name; a new map: Untitled.scx in the maps folder (else where the system chooses).
        const fs::path path = gState.ed ? gState.ed->path() : fs::path();
        const fs::path maps = mapsFolder();
        const std::string where = !path.empty() ? sdlDialogLocation(path.parent_path(), path.filename().wstring())
                                  : maps.empty() ? narrow(untitled)
                                                 : sdlDialogLocation(maps, untitled);
        sdlFileDialog(SDL_FILEDIALOG_SAVEFILE, dialogDone, call, filters->data(), int(filters->size()), where, "");
    } else {
        const fs::path maps = mapsFolder();
        sdlFileDialog(SDL_FILEDIALOG_OPENFILE, dialogDone, call, kOpen, 5, maps.empty() ? std::string() : sdlDialogLocation(maps), "");
    }
}

// --- Save and quit ----------------------------------------------------------------------------------------------------

// Writes the open map to `path` (core's saveMapFile); an error is shown in a message box. True when it was saved.
// `asked`: the map that asked (a dialog's answer): when it is no longer the open map, nothing is written.
bool saveTo(const fs::path& path, const Editor* asked = nullptr) {
    std::string err;
    if (saveMapFileOf(asked ? asked : gState.ed.get(), path, err)) return true;
    shellErrorBox(trMessage(err), shellTr(L"Could not save the map"));  // (the core message box, as on Windows)
    return false;
}

// File > Save (the map's own file, or a new one when it has none) and Save as (always asks). `done` gets whether the map
// was saved; it runs later when a dialog answers.
bool sdlSaveUnsavedProject();  // (shell_sdl.inc: Save for an unsaved project, as on Windows)
// A .chk file holds the scenario only: what the open map has beside it is not in the file. Asks; false: do not save. (A mission's
// sounds go beside its map: campaignSaveSounds.)
bool confirmChkSave(const fs::path& path) {
    const Editor* ed = gState.ed.get();
    if (!ed || withMapExtension(path, SaveFilter::Chk) != path) return true;
    size_t sounds = 0, others = 0;
    bool notes = false, layers = false, dynamic = false;
    for (const stardraft::ArchiveFile& f : ed->archiveFiles()) {
        std::string n = f.name;
        for (char& c : n) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
        if (n.ends_with(".wav") || n.ends_with(".ogg")) sounds += !(stardraft::campaignMapPath(path) && stardraft::campaignSoundFits(f.name));
        else if (n == stardraft::kNotesFile || n == stardraft::kMapNotesFile) notes = true;
        else if (n == stardraft::kLayersFile) layers = true;
        else if (n == stardraft::kDynamicBlocksFile || n == stardraft::kDynamicTriggersSourceFile) dynamic = true;
        else if (!n.starts_with("stardraft\\") && !n.starts_with("(")) ++others;
    }
    std::wstring list;
    const auto item = [&](const std::wstring& what) { list += L"\r\n\x2022 " + what; };
    if (sounds) item(std::to_wstring(sounds) + tr(sounds == 1 ? L" sound" : L" sounds"));
    if (others) item(std::to_wstring(others) + tr(others == 1 ? L" other file" : L" other files"));
    if (notes) item(tr(L"Notes"));
    if (dynamic) item(tr(L"Dynamic trigger blocks and text"));
    if (layers) item(tr(L"Map layers"));
    return list.empty() || shellAskYesNo(std::wstring(tr(L"These parts of the map are not saved in a .chk file:")) + L"\r\n" + list, L"Save as", L"Save", L"Cancel");
}
void saveOpenMap(bool as, std::function<void(bool)> done = {}) {
    if (!gState.ed || !gState.ed->isOpen()) {
        if (done) done(false);
        return;
    }
    typingFlush();  // a text being typed (a map page's field, the Briefing's text) is saved too
    if (!confirmStartLocations()) {  // a map StarCraft cannot start for want of start locations: Place them, Save anyway or Cancel
        if (done) done(false);
        return;
    }
    if (isUnsavedProject(activeProject())) {
        const bool ok = sdlSaveUnsavedProject();
        if (done) done(ok);
        return;
    }
    const fs::path path = gState.ed->path();
    if (!as && !path.empty() && !saveNeedsOtherPlace(path)) {
        const bool ok = confirmMapFileChanged() && saveTo(path);
        trigSavedOrTold();  // (the map was saved, the triggers perhaps not)
        if (done) done(ok);
        return;
    }
    if (!as && !path.empty()) setMessage(L"Could not write to the map's folder. Select another place for the map.");
    const Editor* asked = gState.ed.get();  // (the answer saves this map, not the tab that is active then)
    // The filter that the user selected gives the map's format (a format filter: the map is saved for that game from
    // now on; a save that fails keeps the format the map had).
    showFileDialog(true, nullptr, [done, asked](const fs::path& picked, int format) {
        const fs::path p = gState.ed.get() == asked && !picked.empty() && !confirmChkSave(picked) ? fs::path() : picked;
        Editor* ed = !p.empty() && gState.ed.get() == asked ? gState.ed.get() : nullptr;
        const MapFormat before = ed ? ed->mapFormat() : MapFormat::Remastered;
        if (ed && format >= 0) ed->setMapFormat(MapFormat(format));
        const bool ok = !p.empty() && saveTo(p, asked);
        if (!ok && ed && gState.ed.get() == ed) ed->setMapFormat(before);
        if (done) done(ok);
    });
}

void sdlSessionWrite();  // (sdl_options.inc)
void quitNow() {
    if (gShotDialogs) std::printf("quit: StarDraft 2 ends\n");  // (a snapshot: the run goes on, the output says it)
    sdlSessionWrite();
    mapDisplaySave(true);  // (a change of the last half second: core/map_display.inc)
    if (gHost) gHost->quit();
}

// True while the quit's questions are open: their boxes. A quit request then waits for them.
bool gQuitPrompt = false;
// While the quit's questions are open: what a Save that asks for a file (an untitled map) runs once it saved: the
// questions go on, and then the quit.
std::function<void()> gQuitRetry;

// Before StarDraft ends (quit, Restart now, an update's install): each tab with changes is asked about (Save, Do not
// save, Cancel: core/views_tabs.inc, confirmAllDocs). `then` runs when StarDraft may end.
void confirmQuit(std::function<void()> then) {
    if (gQuitPrompt || sdlFileDialogOpen()) return;
    gQuitPrompt = true;
    gQuitRetry = [then] { confirmQuit(then); };
    const bool ok = !gRoot || (isomRulesConfirmQuit() && passagesConfirmQuit() && confirmAllDocs());
    gQuitRetry = {};
    gQuitPrompt = false;
    if (ok) return then();
    void isomRulesQuitStopped();  // (core/views_isom_rules.inc)
    isomRulesQuitStopped();
}

// Quit (File > Exit, the window's close, the system's quit).
void requestQuit() { confirmQuit(quitNow); }

// --- Commands ---------------------------------------------------------------------------------------------------------

// Runs a command by its id: the core's command path first (the table, the recent lists, the checks of the tab's mode),
// then the commands the core leaves to the shell.
bool sdlProjectCommand(int id);  // (sdl_project.inc: Open project, New EUD map, Add script, the folder, the settings)
bool sdlUpdatesCommand(int id);  // (sdl_updates.inc: Check for updates, Look for updates on start, Crash reports, Maps)
bool sdlHelpCommand(int id);  // (sdl_help.inc: Help > Documentation, F1)
void commandSdl(int id);
void sdlOptionsRefresh();  // (sdl_options.inc)
void command(int id) {
    commandSdl(id);
    saveSettingsTable();  // an option the command changed stays for the next start (core/app_settings.inc)
    // (Immersive mode: About's logo changes it too, with Program options open; the others: Find command)
    if (id == ID_OPT_FUNMODE || id == ID_VIEW_SMOOTHZOOM || id == ID_VIEW_SMOOTHPAN || id == ID_VIEW_KEYHINTS || id == ID_OPT_MAPLAYERS || id == ID_OPT_UNITWARNINGS) sdlOptionsRefresh();
}
void commandSdl(int id) {
    if (hiddenCommand(id)) return;
    if (mapPickBlocks(id)) return;  // (a trigger value's pick on the map: VIEW-77)
    if ((id >= ID_RECENT_MAP && id < ID_RECENT_MAP + kRecentMax) || (id >= ID_RECENT_PROJECT && id < ID_RECENT_PROJECT + kRecentMax))
        return void(commandPortable(gState, id));  // (a map opens in a tab of its own: the open tabs keep their work)
    if (commandPortable(gState, id)) return;
    if (commandMapEdit(gState, id)) return;  // the Map's Edit and Options commands, the keys, Close (core/map_edit_commands.inc)
    if (sdlProjectCommand(id)) return;
    if (sdlOptionsCommand(id)) return;  // (sdl_options.inc: the theme, the language, the program's options)
    if (sdlUpdatesCommand(id)) return;
    if (sdlHelpCommand(id)) return;
    if (sdlCollabCommand(id)) return;
    if (sdlCollabLocks(id)) return setMessage(L"Collaborative editing (experimental): invited users edit the map only");
    switch (id) {
    case ID_FILE_OPEN:  // (a map opens in a tab of its own: the open tabs keep their work, no save question)
        showFileDialog(false, [mod = openModHere()](const fs::path& p) {  // (in a mod: the map opens in it)
            if (!p.empty()) openAny(p, mod);
        });
        return;
    case ID_FILE_SAVE: saveOpenMap(false); return;
    case ID_FILE_SAVEAS: saveOpenMap(true); return;
    case ID_FILE_EXPORTMAP:
        showFileDialog(true, [](const fs::path& p) {
            if (!p.empty()) mapLayersExport(p);
        });
        return;
    case ID_FILE_EXPORTIMAGE:
        sdlExportMapImage();  // (sdl_map_image.inc; as Save as, its dialogs run here)
        return;
    case ID_FILE_SCMSCX: showScmscxSdl(); return;  // File > Import from SCMSCX (sdl_scmscx.inc)
    case ID_FILE_EXIT: requestQuit(); return;
    case ID_EDIT_UNDO:
        if (gWorkspace == Workspace::Map && areaMeasureCanUndo()) {  // (Measure area: its selection's last step)
            areaMeasureUndo();
            return;
        }
        [[fallthrough]];
    case ID_EDIT_REDO: sdlUndoSteps(id == ID_EDIT_REDO, 1); return;  // (sdl_history.inc: the workspace's own steps)
    case ID_EDIT_HISTORY: sdlShowUndoHistory(); return;
    case ID_MAP_HISTORY: sdlShowMapHistory(); return;
    case ID_WS_ASSETS: setWorkspace(Workspace::Files); return;  // Assets is part of Files
    case ID_SCEN_PROPS: setWorkspace(Workspace::Properties); return;
    case ID_SCEN_PLAYERS: {  // (Map properties at its Players and forces tab: one place for the page, the rail's Properties on)
        extern int gSdlPropsTab;
        void sdlPropsTabSync();
        void gSdlMapPages_scrollTop();
        const int was = gSdlPropsTab;
        gSdlPropsTab = 1;
        setWorkspace(Workspace::Properties);
        if (gWorkspace != Workspace::Properties) gSdlPropsTab = was;  // (the page did not show: its tab as it was)
        else sdlPropsTabSync(), gSdlMapPages_scrollTop();               // (open already: the tab's part shows)
        return;
    }
    case ID_SCEN_CLASSIC: setWorkspace(Workspace::ClassicSettings); return;
    case ID_SCEN_CLASSICTRIG: setWorkspace(Workspace::ClassicTriggers); return;
    // The keys of the pages: a project's Triggers and Data workspaces, a classic map's Classic triggers and Map data pages.
    case ID_GO_TRIGGERS: return command(activeProject() ? ID_WS_TRIGGERS : ID_SCEN_CLASSICTRIG);
    case ID_GO_BRIEFING: return command(ID_WS_BRIEFING);
    case ID_GO_PROPS: return command(ID_SCEN_PROPS);
    case ID_GO_ASSETS: return command(ID_WS_ASSETS);
    case ID_GO_DATA: return command(activeProject() || activeGameMod() ? ID_WS_DATA : ID_SCEN_CLASSIC);
    case ID_FILE_NEW: openNewPageSdl(-1); return;  // the start page (its cards: the kinds of maps and projects)
    case ID_PROJ_NEW: openNewPageSdl(1); return;   // the New page, an EUD project's choices
    case ID_OPT_WINDOW: showOptionsSdl(); return;
    case ID_HELP_FEEDBACK: showFeedbackSdl(L"StarDraft 2"); return;
    case ID_EDIT_RENAME:
        if (gState.ed && gState.ed->isOpen()) renameSelectedLocation();
        return;
    case ID_TRIG_FIND:  // the Classic triggers page (the Triggers workspace's: core/commands_core.inc)
        if (gWorkspace == Workspace::ClassicTriggers && !sdlDynamicShown()) sdlClassicFind();
        return;
    case ID_CT_TEXT:  // Edit > Triggers > Edit triggers as text (sdl_classic_triggers.inc)
        if (gWorkspace == Workspace::ClassicTriggers && !sdlDynamicShown()) sdlClassicEditText();
        return;
    case ID_CT_ADD_TRIGGER:  // T, C, A on the Classic triggers page (sdl_classic_triggers.inc)
    case ID_CT_ADD_CONDITION:
    case ID_CT_ADD_ACTION:
        if (gWorkspace == Workspace::ClassicTriggers && !sdlDynamicShown()) sdlClassicAdd(id - ID_CT_ADD_TRIGGER);
        return;
    case ID_COMMANDS: return sdlFindCommand();
    case ID_PIE_PALETTE: return sdlPieFromMenu();
    case ID_QUICKPICK:  // in the trigger editors: Quick add (core/views_trigger_quick.inc)
        if (gWorkspace == Workspace::Triggers) return trigQuickAdd();
        if (gWorkspace == Workspace::ClassicTriggers && !sdlDynamicShown()) return sdlClassicQuickAdd();
        if (gWorkspace == Workspace::Help) return sdlHelpQuick();
        if (gWorkspace == Workspace::ClassicSettings) return sdlClassicQuick();  // (sdl_map_pages.inc)
        shellShowQuickPicker(false, false);
        return;
    case ID_HELP_ABOUT: showAboutSdl(); return;
    case ID_VIEW_KIT: showKitGallerySdl(); return;
    case ID_HELP_DISCORD: shellOpenUrl(kDiscordInvite); return;
    case ID_HELP_GITHUB: shellOpenUrl(L"https://github.com/" + std::wstring(kIssueRepo)); return;
    case ID_PROJ_COMPILE: compileProject(); return;
    case ID_VIEW_LOG: gLogPane.setExpanded(!gLogPane.expanded()); return;
    case ID_OPT_INSTALL: shellChooseInstallFolder(); return;
    case ID_OPT_CMBWFOLDER: shellChooseCmbwFolder(); return;
    case ID_OPT_TERRAINOVERRIDE: shellUseTerrainOverride(); return;
    case ID_OPT_GAMETERRAINS: cmbwSetIsomTerrains(0); return;  // (core/cmbw.inc: the override off; the options view shows it)
    case ID_OPT_TERRAINOVERRIDEFILE: shellChooseTerrainOverride(); return;
    case ID_OPT_PASSAGES: passagesToggle(); return;  // (core/views_passages.inc)
    case ID_OPT_PASSAGESFILE: passagesChoose(); return;
    case ID_SCEN_CHECK: {
        const std::wstring problems = playabilityText();
        // A trigger or an animation script that uses the count of a saved value for something else (SCR-329).
        if (const std::wstring clash = gState.ed && gState.ed->isOpen() ? savedMapClashes() : std::wstring(); problems.empty() && !clash.empty())
            return shellErrorBox(tr(L"These use the death counts of saved values:") + std::wstring(L"\r\n") + clash, shellTr(L"Check map"));
        if (const std::wstring why = gState.ed && gState.ed->isOpen() ? savedMapProblem() : std::wstring(); problems.empty() && !why.empty())
            return shellErrorBox(tr(L"The saved values do not work in this map:") + std::wstring(L"\r\n") + why, shellTr(L"Check map"));
        // Disabled sprites that are units: the game can stop at the start (OBJ-118).
        if (const std::vector<int> stops = gState.ed && gState.ed->isOpen() ? spritesThatStopGame(*gState.ed) : std::vector<int>{}; problems.empty() && !stops.empty() && gRoot) {
            std::map<uint16_t, int> types;
            for (int i : stops) ++types[gState.ed->sprites()[size_t(i)].id];
            std::wstring list;
            for (const auto& [type, n] : types) list += L"\r\n" + std::to_wstring(n) + L"  " + unitDisplayName(type);
            if (msgbox::ask(*gRoot, shellTr(L"Check map"), shellTr(L"The game can stop when this map starts. These disabled sprites are units with no animation for it:") + L"\r\n" + list,
                            {shellTr(L"Enable them"), shellTr(L"Cancel")}, msgbox::Icon::Warning) == 0) {
                std::vector<std::pair<int, MapSprite>> changes;
                for (int i : stops) {
                    MapSprite s = gState.ed->sprites()[size_t(i)];
                    s.flags = uint16_t(s.flags & ~SpriteFlag::Disabled);
                    changes.push_back({i, s});
                }
                const int n = gState.ed->updateSprites(changes);
                setMessage(shellTr(L"Sprites enabled: ") + std::to_wstring(n));
                gState.dirty = true, invalidateMapView();
            }
            return;
        }
        // Cosmonarchy's multiplayer lobby can stop on the start locations of Players 9 to 12 (MOD-142).
        if (const std::vector<int> extra = cmbwMode() && gState.ed && gState.ed->isOpen() ? gState.ed->startLocationsPastPlayer8() : std::vector<int>{}; problems.empty() && !extra.empty() && gRoot) {
            std::wstring list;
            for (int p : extra) list += L"\r\n" + playerLabel(p);
            msgbox::ask(*gRoot, shellTr(L"Check map"), shellTr(L"Cosmonarchy can stop when you make a multiplayer lobby with this map. Delete the start locations of these players:") + L"\r\n" + list,
                        {L"OK"}, msgbox::Icon::Warning);
            return;
        }
        if (problems.empty()) setMessage(L"StarCraft can start this map");
        else if (gRoot)
            msgbox::ask(*gRoot, shellTr(L"Check map"), shellTr(L"StarCraft will not start this map:") + L"\r\n\r\n" + problems,
                        {L"OK"}, msgbox::Icon::Warning);
        return;
    }
    case ID_RECENT_CLEAR_MAPS:
    case ID_RECENT_CLEAR_PROJECTS:
        (id == ID_RECENT_CLEAR_MAPS ? gRecentMaps : gRecentProjects).clear();
        saveRecent();
        gMenusDirty = true;
        return;
    case ID_DOCK_MINI_LEFT:
    case ID_DOCK_MINI_RIGHT:
        dockToSide(kPanelMinimap, id == ID_DOCK_MINI_RIGHT), gDock.minimapHidden = false;
        saveDock(), shellRelayout();
        return;
    case ID_DOCK_TOOLS_LEFT:
    case ID_DOCK_TOOLS_RIGHT:
        dockToSide(int(gState.mode), id == ID_DOCK_TOOLS_RIGHT);
        saveDock(), shellRelayout();
        setMessage(std::wstring(tr(kModeNames[int(gState.mode)])) + tr(L" toolbar on the ") + (id == ID_DOCK_TOOLS_RIGHT ? tr(L"right") : tr(L"left")));
        return;
    case ID_VIEW_TRIGCODE:  // shows or hides the code pane
        if (gWorkspace == Workspace::ClassicTriggers) sdlClassicToggleCode();  // (sdl_map_pages.inc)
        else if (activeProject()) setWorkspace(Workspace::Triggers), showTriggerCode();
        return;
    case ID_DATA_TABLE:  // Ctrl+E: the Data workspace's Table view, or the entry's form again (sdl_data.inc); Map data's
        if (gWorkspace == Workspace::ClassicSettings) sdlClassicSetTable(!gClassicTableOn);
        else if (commandInMode(ID_WS_DATA)) sdlDataTableCommand();
        return;
    case ID_DATA_ENTRY:
        if (gWorkspace == Workspace::ClassicSettings) sdlClassicSetTable(false);
        else if (commandInMode(ID_WS_DATA)) sdlDataTableCommand(0);
        return;
    default:
        // (the workspaces in their order; a command this system does not run is gray in the menus, and its key does nothing)
        if (id == ID_WS_HELP) return sdlShowHelp("");  // (the Help workspace; on the start page, the window)
        if ((id >= ID_WS_MAP && id <= ID_WS_FILES) || id == ID_WS_AISCRIPTS || id == ID_WS_SCREENS || id == ID_WS_ELEMENTS) return setWorkspace(Workspace(id - ID_WS_MAP));
        return;
    }
}
