// The command ids, the grid presets, the modes and the dock layout: portable (core.inc), moved from main.cpp as they
// were.

#include "dock_layout.h"

// The Ramp and Bridge tools, the ramps that a terrain edit fits again, and Tools > Cosmonarchy > Ramp and bridge mapper:
// in every build (docs/spec/terrain.md TER-70). The switches stay, to hide them again in a build if necessary.
constexpr bool kRampTools = true;
constexpr bool kBridgeTools = true;

// Immersive mode (Program options, core/fun_mode.inc): off in a build with -DSTARDRAFT_IMMERSIVE=OFF (a test build
// without it): no option, nothing unlocks it, and its settings stay as they are in the settings file.
#if defined(STARDRAFT_IMMERSIVE) && !STARDRAFT_IMMERSIVE
constexpr bool kImmersiveMode = false;
#else
constexpr bool kImmersiveMode = true;
#endif

// Collaborative editing (sdl_collab.inc): off in a build with -DSTARDRAFT_COLLAB=OFF: no stardraft:// links, nothing
// of it. collabUi(): its entry points (the File menu's items, the Invite button, Join session, View > Collaborators on
// the minimap, the Collaboration tab in Program options) show in every build that has the feature (TRD-13).
// An invite link opens the session in every build; a guest gets the session's controls while in it.
#if defined(STARDRAFT_COLLAB) && !STARDRAFT_COLLAB
constexpr bool kCollab = false;
#else
constexpr bool kCollab = true;
#endif
// The features that come with 1.0 (docs/spec/shell.md SHL-150): Immersive mode and the themes Dominion, Templar and Swarm.
// The public builds (a release, a daily alpha) of an earlier version do not have them, and nothing turns them on there
// (cmake/features.cmake, build_stamp.h). --public (a test): any build is as a public one before 1.0.
inline bool gAsPublic = false;  // (--public)
inline bool features10() { return stardraft::buildHasFeatures10() && !gAsPublic; }
inline bool immersiveMode() { return kImmersiveMode && features10(); }
constexpr bool kGameMods = true;
inline bool gameMods() { return kGameMods; }  // (File > Mod and maps with a mod: game-mods.md; in every build. False hides them.)
inline bool gMapOnly = false;  // View > Map only (F11): the map in the whole window; Esc (or F11) shows the rest again
bool collabUi();  // (core/fun_mode.inc)

// The largest brush size and height that can be typed (the tool strip; the wheel and the arrows stop at 32: GitHub #299).
constexpr int kBrushTypedMax = 999;

// --- Ids -----------------------------------------------------------------------------------------

enum : int {
    IDC_TABS = 100, IDC_OWNER, IDC_BRUSH, IDC_FILTER, IDC_LIST, IDC_STATUS, IDC_VIEW, IDC_TOOL, IDC_SHAPE, IDC_SYM, IDC_DENSITY, IDC_UNITSEARCH, IDC_PALVIEW, IDC_PALSECTION,
    ID_EDIT_TERRAINUNITS = 350, ID_EDIT_TERRAINDOODADS, ID_OPT_LOCWRAP, ID_EDIT_MOVENULL, ID_EDIT_SELNEAREST,
    ID_CREATE_MIRRORED = 1410,
    ID_FILE_OPEN = 200, ID_FILE_NEW, ID_FILE_SAVE, ID_FILE_SAVEAS, ID_FILE_EXIT, ID_FILE_CLOSE, ID_FILE_CLOSEALL, ID_TAB_NEXT,
    ID_TAB_PREV,
    ID_EDIT_UNDO = 300, ID_EDIT_REDO, ID_EDIT_CUT, ID_EDIT_COPY, ID_EDIT_PASTE, ID_EDIT_DELETE, ID_EDIT_SELECTALL,
    ID_EDIT_CORRECTION, ID_EDIT_DOODADCHECK, ID_EDIT_SNAPLOC, ID_EDIT_RENAME, ID_EDIT_SNAPUNITS, ID_EDIT_DUPLICATE,
    ID_EDIT_HISTORY,  // Edit > Undo history (core/undo_history.inc)
    ID_EDIT_SNAPGRID,  // Edit > Arrange > Snap selection to the grid: the selected units, doodads or sprites (View > Grid size's grid)
    ID_EDIT_ARRANGE,  // + stardraft::Arrange (12 of them): Edit > Arrange, the selected units
    ID_VIEW_HD = 400, ID_VIEW_HD2, ID_VIEW_SD, ID_VIEW_CARBOT, ID_VIEW_LOCATIONS, ID_VIEW_ZOOMIN, ID_VIEW_ZOOMOUT, ID_VIEW_ZOOM100, ID_VIEW_FIT, ID_VIEW_GRID,
    ID_VIEW_WALK, ID_VIEW_PATHS, ID_VIEW_TOWNS, ID_PATHSIZE_SMALL, ID_PATHSIZE_MEDIUM, ID_PATHSIZE_LARGE, ID_VIEW_KEYHINTS, ID_VIEW_SMOOTHZOOM, ID_VIEW_SMOOTHPAN, ID_VIEW_GAMEVIEW, ID_OPT_MAPLAYERS,  // the R24 overlays (path_overlay.inc)
    ID_MODE_TERRAIN = 500, ID_MODE_UNITS, ID_MODE_DOODADS, ID_MODE_LOCATIONS, ID_MODE_SPRITES, ID_MODE_NOTES, ID_MODE_ELEMENTS,
    ID_PLAYER_1 = 600,  // + player index, keys 1-9
    ID_QUICKPICK = 660,
    ID_QUICKOPEN = 661,
    ID_GAME_MODE = 670,  // + 0 no plugin, 1 Cosmonarchy BW: Program options > Plugins (core/cmbw.inc gameMode)
    ID_CT_ADD_TRIGGER = 666, ID_CT_ADD_CONDITION, ID_CT_ADD_ACTION,  // T, C, A on the Classic triggers page: as its Add links
    ID_CT_TEXT = 669,  // Edit > Triggers > Edit triggers as text: the Classic triggers page's text window (core/views_classic_text.inc)
    ID_TRIG_EUDERROR = 663,  // Edit > Triggers > Find EUD error: the blocks behind the code in StarCraft's message (core/views_trigger_quick.inc)
    ID_TRIG_FIND = 662,  // Edit > Triggers > Find in triggers (Ctrl+Shift+F): the Triggers workspace and the Classic triggers page (roadmap R60)  // File > Quick open (Ctrl+Shift+O): an open tab, a recent project or map
    ID_GAMEMOD_NEW = 680, ID_GAMEMOD_OPEN, ID_GAMEMOD_EXPORT, ID_GAMEMOD_FOLDER, ID_GAMEMOD_START, ID_GAMEMOD_PACK, ID_GAMEMOD_LOADER,
    ID_GAMEMOD_NEWMAP, ID_FILE_REOPEN_MOD, ID_GAMEMOD_SHOW, ID_GAMEMOD_BUILD, ID_GAMEMOD_NEWUNIT,  // File > Mod: a StarCraft: Remastered mod's folder (stardraft/game_mod.h) and maps with it (core/mod_maps.inc)
    ID_PROJ_NEW = 700, ID_PROJ_OPEN, ID_PROJ_COMPILE, ID_PROJ_FOLDER, ID_PROJ_ADDSCRIPT, ID_PROJ_SETTINGS, ID_PROJ_FROMMAP, ID_PROJ_IMPORT,
    ID_PROJ_ADDMUSIC, ID_PROJ_ADDDOTS, ID_PROJ_ADDPICTURES,  // File > Project > Add music, Add dot images, Add pictures (the Assets workspace: core/media_model.inc)
    ID_FILE_SCMSCX,  // File > Import from SCMSCX: maps from scmscx.com (sdl_scmscx.inc)
    ID_WS_MAP = 720, ID_WS_DATA, ID_WS_TRIGGERS, ID_WS_ASSETS, ID_WS_PROJECT, ID_WS_BRIEFING, ID_WS_FILES, ID_WS_HELP,
    ID_WS_AISCRIPTS,  // the AI scripts workspace (EUD projects: core/views_ai_scripts.inc); follows the Workspace order
    ID_WS_SCREENS,    // a game mod's Screens page (core/views_mod_screens.inc)
    ID_WS_ELEMENTS,   // the Elements workspace (EUD projects: core/views_elements.inc)
    ID_DOCK_MINI_LEFT = 740, ID_DOCK_MINI_RIGHT, ID_DOCK_TOOLS_LEFT, ID_DOCK_TOOLS_RIGHT,
    ID_SCEN_PLAYERS = 760, ID_SCEN_CHECK, ID_OPT_INSTALL, ID_VIEW_LOG, ID_VIEW_TRIGCODE, ID_VIEW_KIT, ID_SCEN_REPLAY,
    ID_RECENT_MAP = 1200,      // + index, up to kRecentMax
    ID_RECENT_PROJECT = 1300,  // + index
    ID_RECENT_CLEAR_MAPS = 840, ID_RECENT_CLEAR_PROJECTS,
    ID_HELP_FEEDBACK = 860, ID_HELP_ISSUE, ID_HELP_UPDATES, ID_OPT_UPDATECHECK, ID_HELP_DISCORD, ID_HELP_ABOUT, ID_OPT_CRASHREPORTS, ID_HELP_GITHUB,
    // Help > What is new (the release notes of this version), the top bar's Update (the newer release's notes), Program
    // options > Updates > Previews (pre-releases too).
    ID_HELP_WHATSNEW = 870, ID_UPDATE_NOTES, ID_OPT_PREVIEWS,
    // Help > Documentation (the help window at its index) and F1 (the help window at the page of what has the focus).
    ID_HELP_DOCS = 875, ID_HELP_CONTEXT, ID_HELP_CREDITS,  // (Help > Credits: the help window's Credits page)
    ID_THEME_DARK = 880, ID_THEME_LIGHT, ID_SCEN_PROPS, ID_SCEN_CLASSIC, ID_SCEN_CLASSICTRIG, ID_ACCENT = 890,  // + accent index (theme::kAccents)
    ID_THEME_SKIN = 1620,   // + the themed look (0 to 2: kSkinNames)
    ID_THEME_SYSTEM = 888,  // Program options > Theme > Automatic: the system's theme (macOS)
    ID_OPT_SNAPVALID = 640, ID_OPT_STRICT, ID_OPT_ILLEGAL, ID_OPT_DRAGBACK, ID_OPT_ANIMATE, ID_OPT_STACK, ID_OPT_LASTPROJECT,
    ID_OPT_WINDOW,  // Options > Program options (the window with the program options)
    ID_OPT_SNAPBUILDINGS,  // Options > Units > Snap buildings to tile edges (a check item)
    ID_OPT_RESDIST,  // Options > Units > Keep resources 3 tiles from town halls (a check item; Discord feedback #97)
    ID_OPT_RANDOMFACING,  // Options > Units > Randomize unit direction when placed (a check item)
    ID_OPT_ASKSTARTLOC,   // Program options > Saving maps > Ask about missing start locations (a check box)
    ID_OPT_MANYSTARTS,    // Options > Units > Many start locations for each player (a check item)
    ID_OPT_DRAGOBJECTS,   // Options > Drag to move objects (units, doodads, sprites, locations; GitHub #256)
    ID_OPT_FUNMODE,       // Immersive mode on or off (Program options > Appearance; core/fun_mode.inc)
    ID_OPT_LASTSESSION,   // Program options > Start > Open last session's tabs on start (GitHub feedback #270)
    // The Options menu: Snap to the grid of units, sprites and locations, the place rule of doodads,
    // and the items that show a rule that does not change (always grayed).
    ID_SNAP_UNITS = 910, ID_SNAP_SPRITES, ID_SNAP_LOCATIONS, ID_DOODAD_FIT = 922, ID_DOODAD_NEAREST, ID_DOODAD_ANYWHERE,
    ID_DOODAD_KEEP,  // Options > Doodads > Keep doodads under painted terrain (a check item)
    ID_DOODAD_TO_TERRAIN,  // Options > Doodads > Auto convert to terrain (a check item)
    ID_TERRAIN_TOPROTECTED,  // Options > Paint to protected terrain (a check item; also on the Terrain tool strip)
    ID_PAL_LIST = 620, ID_PAL_ICONS, ID_PAL_SPRITES, ID_PAL_NORMAL, ID_PAL_LARGE,
    ID_PAL_SORT_CATEGORY = 625, ID_PAL_SORT_NAME, ID_PAL_SORT_NUMBER,  // the palette's View menu: its order (PaletteSort)
    ID_PAL_NEW_PANEL = 628, ID_PAL_CLOSE_PANEL,  // ... a palette panel like it (sdl_palette_panels.inc), a panel's Close
    ID_PAL_XLARGE = 630,  // ... Extra large (Discord feedback, GitHub #150)
    ID_PAL_SORT_TIER = 631,  // ... Sort by tier (a mod's units with tiers: Cosmonarchy BW)
    ID_PAL_SORT_NAME_DOWN = 632, ID_PAL_SORT_NUMBER_DOWN,  // ... the names Z to A, the numbers high to low
    ID_PAL_SORT_DATE = 634,  // ... the newest first (the Custom list's Sort menu)
    ID_PAL_LIST_SPRITES = 635,  // ... List: sprites (units: each row the unit's sprite, not its icon)
    ID_OPT_TINTICONS = 636,  // Program options > Appearance: Unit icons in the accent color (TintIcons)
    ID_OPT_DIAGNOSTICS = 637,  // Program options > Appearance > Graphics and diagnostics: Show system diagnostics (ShowDiagnostics)
    ID_PAL_NAMES = 638,  // the Custom list's View menu: Names (each custom terrain's name, shown or hidden)
    ID_PAL_SORT_SIZE = 639,  // the Custom list's Sort menu: the most tiles (width x height) first
    ID_GRID_SIZE = 1160,  // + the preset (kGridPresets); View > Grid (16 places)
    ID_GRID_CUSTOM = 958,
    ID_OPT_LANG = 960,  // + the choice of Program options > Language: 0 automatic, 1 English, 2 Korean, 3 Spanish, 4 Russian, 5 Chinese, 6 French, 7 Portuguese, 8 German
    ID_TOOL_KEY = 970,  // + the tool of the keys V, B, A, F: select, brush or place, spray, fill (GitHub feedback #98)
    ID_TERRAIN_KIND_NEXT = 977,  // Ctrl+Alt+T: Terrain mode's Isometric, Rectangle, Tile, Custom, each in turn
    ID_TERRAIN_KIND = 1130,  // + the place in the tool strip: Mode > Terrain tools > Isometric, Rectangle, Tile, Custom (Ctrl+Alt+1 to 4)
    ID_SHAPE_KEY = 1140,  // + the tool of the keys I, O, P, X, E, H, J, W, K, M, N, Shift+N, C, Shift+C, Z, Shift+Z, Shift+F, Shift+T, Shift+W: Line, Contour, Polygon (core/terrain_shapes.inc), Jumble; Erase (every mode); Bridge, Ramp; the Fog of war
    ID_MIRROR_KEY = 1120,  // + n: the tool strip's symmetry: 0 none (Alt+0), 1 left and right (Alt+1), 2 top and bottom, 3 the line from top left to bottom right, 4 the line from top right to bottom left, 5 and 6 the 2:1 lines (Alt+5, Alt+6)
    ID_SYMMETRY_OPTIONS = 1506,
    ID_VIEW_RANGES = 975,  // View > Ranges > All ranges (of the selected units: GitHub feedback #109)
    ID_GO_TRIGGERS = 1100, ID_GO_BRIEFING, ID_GO_PROPS, ID_GO_ASSETS, ID_GO_DATA,  // Ctrl+Shift+T, B, Enter, A, D: the tab's page or workspace
    ID_VIEW_RANGEKIND = 1090,  // + the kind (modes.inc: kRangeKinds): View > Ranges > Sight, Target acquisition, ...
    ID_VIEW_MINIMAP = 976,  // View > Panels > Minimap (GitHub feedback #127)
    ID_VIEW_INSPECTOR = 1187,  // View > Panels > Inspector (core/views_inspector.inc)
    ID_VIEW_RESETPANELS = 1189,  // View > Panels > Reset panels
    ID_VIEW_SELECTIONBAR = 1188,  // View > Panels > Selection bar (sdl_selection_bar.inc)
    ID_VIEW_FLOATPAL = 1020,  // + int(Mode): View > Panels > Floating palettes (Roadmap R40: a mode's palette in a window of its own)
    ID_PATHING_PROBLEMS = 1190,  // View > Display > Pathing > Pathing problems (core/pathing_layer.inc)
    ID_MAPMENU_PATHNODE = 1191,  // the map's menu on a marked pathing node: Select the tiles
    ID_MAPMENU_PATHFIX = 1186,   // the map's menu on a marked pathing node or problem: Suggest a fix
    ID_CHANGE_SELECTION = 1177,  // + Change selection: 0 edges only, 1 without edges, 2 invert, 3 grow, 4 shrink (changeTerrainSelection; TER-135)
    ID_SELECT_TERRAIN = 1192,  // + Select terrain: a kind of tile, 0 to 7 (selectTerrainKind; the map's menu in Terrain; TER-125)
    ID_VIEW_MAPONLY = 1185,  // View > Map only: the map in the whole window, nothing else (Esc ends it: sdl_main_view.inc)
    ID_LAYER = 990,         // + View > Map content: 0 terrain, 1 doodads, 2 sprites, 3 units, 4 pathing; 5, 6 pathing shows the regions, the connected areas
    ID_DECORATE = 1040,  // + Edit > Decorate terrain: 0 a few, 1 some, 2 many doodads (roadmap R37)
    ID_DECORATE_OPTIONS = 1043,  // Tools > Decorate terrain > Options: the Decorate card (sdl_decorate_card.inc)
    ID_LAYER_CREEP = 989,  // View > Map content > Creep (the start creep of the map's Zerg buildings: core/creep_layer.inc)
    ID_LAYER_PROTECTED = 1048,  // View > Map content > Protected terrain (the tiles no terrain edit changes: core/protected_layer.inc)
    ID_LAYER_REVEALERS = 988,  // View > Map content > Map revealers (the map's Map Revealer units: drawn and picked, or not)
    ID_MEASURE_AREA = 1500, ID_MEASURE_AREA_ALL, ID_MEASURE_AREA_WALK, ID_MEASURE_AREA_BUILD, ID_MEASURE_AREA_CLEAR,
    ID_REVEAL_PLACE = 1050, ID_REVEAL_REMOVE,  // Tools > Place map revealers, Remove all map revealers (Discord feedback #125)
    ID_SIM_MINING = 1070, ID_SIM_COMBAT,  // Tools > Simulate mining, Simulate combat (experimental: STARDRAFT_SIMULATION)
    ID_SIM_RUSH = 1072,                   // Tools > Simulate rush distance (experimental: STARDRAFT_SIMULATION)
    ID_SIM_RUSHPOINTS = 1073,             // Tools > Simulate rush distance between two points (experimental)
    // Tools > Simulation: the bar's Play or Pause, Restart, Skip to the end, Slower, Faster, Simulation settings,
    // Simulation options, Close simulation (sdl_simulation.inc: simCommand)
    ID_SIM_PLAY = 1082, ID_SIM_RESTART, ID_SIM_SKIP, ID_SIM_SLOWER, ID_SIM_FASTER, ID_SIM_SETTINGS, ID_SIM_OPTIONS, ID_SIM_CLOSE,
    ID_CMBW_REPAIRISOM = 1099,  // Tools > Cosmonarchy > Try to repair the ISOM (a Cosmonarchy map's tab only: core/cmbw.inc)
    ID_CMBW_PASSAGES = 1113, ID_OPT_PASSAGES, ID_OPT_PASSAGESFILE,  // Tools > Cosmonarchy > Ramp and bridge mapper (core/views_passages.inc); Program options > Plugins > Ramp and bridge mappings: on or off, Browse
    ID_CMBW_TERRAINMAPPER = 1128,  // Tools > Cosmonarchy > Mod terrain mapper (core/views_isom_rules.inc)
    ID_OPT_GAMETERRAINS = 1105,  // Program options > Plugins > Terrain rules override off: the mod's terrain rules (core/cmbw.inc)
    ID_CMBW_RECOLOR = 1106,  // Tools > Cosmonarchy > Recolor preview (core/views_recolor.inc)
    ID_FILE_NEWCLASSIC = 1109,  // File > New classic map (the New page of a classic map, as the start page's card)
    ID_CMBW_NEW = 1108,  // File > New Cosmonarchy map (the mod installed: the New page of such a map, sdl_new_page.inc)
    ID_CMBW_OPEN = 1107,  // File > Reopen as > Cosmonarchy map (the mod installed: core/cmbw.inc reopenActiveAs)
    ID_FILE_REOPEN_SCR = 1116, ID_FILE_REOPEN_SC,  // File > Reopen as > StarCraft: Remastered map, StarCraft 1.16.1 map
    ID_OPT_TERRAINOVERRIDE = 1110, ID_OPT_TERRAINOVERRIDEFILE,  // Program options > Plugins > Terrain rules override, and its Browse
    ID_OPT_CMBWFOLDER = 1097,  // Program options > Cosmonarchy folder's Browse (Cosmonarchy only: shell_sdl.inc)
    ID_CMBW_CHECKCOMMENTS = 1098,  // Tools > Cosmonarchy > Check the CRIG commands (a Cosmonarchy map's tab only: core/cmbw.inc)
    ID_VIEW_UNITLIST = 1060,  // View > Panels > Unit list (core/units_list.inc: the list of the Units mode's units, in its side bar)
    ID_FOG = 1035,  // View > Display > Fog of war of the selected player (roadmap R32)
    ID_RESOURCE_ZONES = 1046,  // + View > Display: 0 Invalid resource depot, 1 Invalid resource node (core/resource_zones.inc)
    ID_OVERLAYS_OFF = 1037,  // View > Display > Turn off all overlays (the ranges too)
    ID_COMMANDS = 1038,      // View > Quick access > Find command (Ctrl+P: the menus' items in a searchable list, sdl_menus.inc)
    ID_PIE_PALETTE = 1039,   // View > Quick access > Pie palette (Space held on the map; from the menu: until a click, sdl_main_view.inc)
    ID_TERRAIN_FLAGS = 1030,  // + View > Display > Terrain flags: 0 walkable, 1 height, 2 blocks view, 3 buildable, 4 isometric terrain
    ID_SCEN_PATHCHECK = 997,  // Scenario > Check pathing (core/pathing_layer.inc)
    ID_RAIL_KEY = 1000,     // + n: Ctrl+1 to Ctrl+9, the n-th item of the side bar (the tab's mode: a classic map or a project)
    ID_CRASH_MODE = 980,   // + Options > Crash reports: 0 ask, 1 send, 2 do not send
    ID_GPU_DRIVER = 1054,  // + Program options > Graphics (Windows): 0 automatic, 1 Direct3D 12, 2 software (WARP), 3 Vulkan
    ID_MIDDLE_MODE = 984,  // + Options > Middle mouse click and hold: 0 pan the map (the default), 1 drag the map
    ID_OPT_MAPSDEFAULT = 986,  // Options > Maps: .scm and .scx open with StarDraft 2
    ID_OPT_RESTART = 987,      // Options > Language > Restart now: StarDraft 2 starts again in the chosen language
    ID_OPT_RESETALL = 1045,    // Program options > General > Reset all settings (a question, then a restart)
    ID_FILE_EXPORTMAP = 231,  // File > Export map: the layers flattened (core/views_layers.inc)
    ID_MODE_LAYERS = 233,     // Mode > Map Layers
    ID_LAYER_CMD = 234,       // + 0 to 9: Mode > Layer (core/map_layers.inc)
    ID_FILE_EXPORTIMAGE = 230,  // File > Export map image (core/map_image.inc)
    ID_DATA_TABLE = 1080,  // View > Workspaces > Table view (Ctrl+E: the table, or the entry's form again; core/views_data_table.inc)
    ID_DATA_ENTRY = 1081,  // View > Workspaces > Entry view: the form of the open entry
    // File > Collaborative editing (sdl_collab.inc): invite, the invite links, the session window, end, leave, join, the server
    ID_COLLAB_SHARE = 1400, ID_COLLAB_COPYEDIT, ID_COLLAB_COPYVIEW, ID_COLLAB_PEOPLE, ID_COLLAB_NEWLINKS, ID_COLLAB_STOP, ID_COLLAB_LEAVE,
    ID_COLLAB_JOIN, ID_COLLAB_SERVER, ID_COLLAB_MINIMAP,  // (1400-1409: 1410 is ID_CREATE_MIRRORED)
    ID_COLLAB_FLASHES = 1419,  // View > Collaborators > Collaborators' changes (sdl_collab.inc)
    ID_EDIT_RESIZEMAP = 1420,  // Edit > Resize map (core/map_resize_mode.inc)
    ID_VIEW_HDSD = 399,  // View > Graphics > Switch HD and SD (F5, as in the game)
    ID_VIEW_STARS = 1421,  // View > Graphics > Stars in space (core/stars_layer.inc)
    ID_VIEW_PSI_POWER = 1422,  // View > Display > Psi power (core/psi_power.inc)
    ID_VIEW_TIMELINE = 1423,  // View > Panels > Timeline: the map's history as a strip under the map (core/views_timeline.inc)
    ID_TERRAIN_FLAGS_CREEP = 1600,  // View > Display > Creep: the tiles that can carry creep (core/terrain_flags_layer.inc)
    ID_OVERLAYS_WINDOW = 1601,      // View > Display > Display options (sdl_overlays_panel.inc)
    ID_TERRAIN_FLAGS_COVER = 1602, ID_TERRAIN_FLAGS_DOODADS = 1603,  // View > Display > Provides cover, Doodad tiles
    ID_VIEW_HITBOXES = 1604,  // View > Display > Unit collision boxes (core/unit_hitboxes.inc)
    ID_OPT_ANIMATESPRITES = 1605,  // View > Graphics > Animate sprites (core/map_scene.inc)
    ID_OPT_ANIMATEWATER = 1616,  // View > Graphics > Animate water and lava (core/map_scene.inc)
    ID_LAYER_STARTS = 1607,  // Display > Start locations (the start location units: drawn and picked, or not)
    ID_VIEW_EDITED_GRAPHICS = 1606,  // View > Graphics > Edited graphics: a project's .dat edits on the map (core/map_scene.inc)
    ID_MAP_HISTORY = 1610,  // Edit > Map history (core/views_map_history.inc)
    ID_VIEW_MODLIGHT = 1613,  // View > Graphics > Mod lighting (core/mod_maps.inc)
    ID_TOOLS_MODLIGHT = 1614,  // Tools > Edit mod lighting (sdl_light_card.inc)
    ID_NOTES_CMD = 1630,  // + what the notes' menu does (core/notes_tool.inc: NotesDo)
    ID_ELEMENTS_CMD = 1640,  // + what the elements' menu does (core/elements_tool.inc: ElementsDo)
    ID_LAYER_NOTES = 1615,  // View > Map content > Notes (core/notes_tool.inc)
    ID_LAYER_UNITWARNINGS = 1611,  // View > Map content > Unit warnings (core/unit_warnings.inc)
    ID_OPT_UNITWARNINGS = 1617,  // Program options > Map > Unit warnings (core/unit_warnings.inc)
    ID_VIEW_TRIGCOMPACT = 1612,  // View > Workspaces > Compact trigger list (core/views_triggers_pane.inc)
    ID_VIEW_HIDDENLOCS = 1609,  // View > Map content > Hidden locations (core/hidden_locations.inc)
    ID_TERRAIN_FLAGS_SIGHT = 1608,  // View > Display > Sight height: the tiles' heights for vision (core/terrain_flags_layer.inc)
};
// View > Grid: the sizes of the map grid (GitHub feedback #87), then Custom (width, height and offsets).
struct GridPreset {
    int px;
    const wchar_t* tiles;  // (the size in tiles, or nothing when it is not a simple part of a tile)
    int py = 0;            // its height (0: px; 64 x 32: the isometric terrain's diamonds, GitHub #250)
    int h() const { return py ? py : px; }
};
constexpr GridPreset kGridPresets[] = {{2, L""}, {4, L""}, {8, L"quarter tile"}, {16, L"half tile"}, {24, L""}, {32, L"tile"},
                                       {48, L""}, {64, L"2 x 1 tiles", 32}, {64, L"2 tiles"}, {96, L"3 tiles"}, {128, L"4 tiles"},
                                       {256, L"8 tiles"}};

enum class Mode { Terrain, Units, Doodads, Locations, Sprites, Layers, Notes, Elements };
// The cue of a mode's search box (docs/dev/PATTERNS.md: "Search <things>").
inline const wchar_t* paletteSearchCue(Mode m) {
    static const wchar_t* const cues[] = {L"Search terrains", L"Search units", L"Search doodads", L"Search locations", L"Search sprites", L"Search layers", L"Search notes", L"Search elements"};
    return cues[std::clamp(int(m), 0, 7)];
}
constexpr int kModeCount = 8;
// The modes in the order the mode bar shows them.
constexpr Mode kModeOrder[kModeCount] = {Mode::Terrain, Mode::Units, Mode::Doodads, Mode::Sprites, Mode::Locations, Mode::Notes, Mode::Elements, Mode::Layers};
// Map layers, Notes and Elements: their panel is one view of their own, with no search and no rows of a palette.
constexpr bool modePanelPlain(Mode m) { return m == Mode::Layers || m == Mode::Notes || m == Mode::Elements; }
// The modes with one panel in the program (their window too): the others have palettes, of each map tab's own.
constexpr bool modePanelSingle(Mode m) { return m == Mode::Locations || modePanelPlain(m); }

// Where the map workspace's panels sit (dock_layout.h). The minimap is always at the top of its side; each layer's toolbar
// (Terrain / Units / Doodads / Locations: the layer buttons, its options, its palette) docks left or right
// on its own. Right-click the minimap or a toolbar to move it. Kept in HKCU\Software\StarDraft\Layout.
// The Map workspace's panels: the modes' (by int(Mode)), then the minimap and the Inspector (dock_layout.h).
constexpr int kPanelMinimap = kModeCount, kPanelInspector = kModeCount + 1, kPanelFixed = kModeCount + 2;
// ... and the palette panels that the user made (Duplicate: sdl_palette_panels.inc), each map tab its own.
constexpr int kPanelCopy = kPanelFixed, kMaxCopies = 12, kPanelCount = kPanelCopy + kMaxCopies;
inline const std::vector<std::string>& dockPanelNames() {  // (in the settings; by the panel)
    static const std::vector<std::string> names = {"terrain", "units", "doodads", "locations", "sprites", "layers", "notes", "elements", "minimap", "inspector",
                                                   "copy1", "copy2", "copy3", "copy4", "copy5", "copy6", "copy7", "copy8", "copy9", "copy10", "copy11", "copy12"};
    return names;
}
inline DockLayout dockDefaults() {
    DockLayout l;
    DockLayout::read("*minimap;*terrain,doodads,sprites,locations,notes,elements,layers|*units;*inspector", dockPanelNames(), l);
    return l;
}
struct Dock {
    DockLayout panels = dockDefaults();
    bool folded[2] = {};  // a side bar is a strip of icons; a click on one opens it over the map
    bool minimapHidden = false;  // View > Panels > Minimap off: its side has the panel only (GitHub feedback #127)
    bool inspectorHidden = false;  // View > Panels > Inspector
    int leftW = 280, rightW = 280, dataListW = 300, scriptTextW = 400;    // column widths, 96-dpi pixels; drag their edges
    bool triggerCode = false;                          // the Triggers workspace's code pane is shown
    int triggerCodeW = 0;                              // its width, 96-dpi pixels (0: 2/5 of the workspace); drag its edge
    bool triggersCompact = false;                      // the trigger pane's rows are close together (TRG-206)
    bool triggerCodeBelow = false;                     // the triggers pages' code pane is at the bottom (else at the right)
    int triggerBottomH = 0;                            // the height of the panels at their bottom, 96-dpi pixels (0: the program's); drag its edge
    int triggerSyntax = 0;                             // the classic triggers' text: 0 TrigEdit, 1 TrigEdit+ (ClassicTextSyntax)
    bool triggerColors = true, triggerLines = true;    // ... its syntax colors, and the line numbers of the code panes of all triggers pages
    bool ctCode = false;                               // the Classic triggers page's code pane is shown
    int ctDetailsW = 0;                                // the width of that page's details at the right, 96-dpi pixels (0: the program's); drag its edge
    bool ctDetailsBelow = false;                       // that page's details are at the bottom (else at the right)
    bool aiCode = false;                               // the AI scripts workspace's code pane (the script's bytes) is shown
    bool scriptPreview = false;                        // the Project page's preview of the selected script is shown
    bool recentList = false;                           // the Start page lists the recent maps and projects as rows (else a grid of cards)
    int recentRows = 1;                                // the cards' rows: 1, one row that pages sideways; 4, a full grid of up to 4 rows
    int triggerZoom = 100;                             // the trigger pane's size, percent (Ctrl+mouse wheel)
    int codeZoom = 100;                                // the text size of the code panes, percent (Ctrl+mouse wheel over one)
    int unitWinX = 0, unitWinY = 0, unitWinW = 0, unitWinH = 0;  // the Unit properties window: its place (screen points) and size (pixels); W 0: none kept
    int volume = 100;                                  // every sound StarDraft plays, percent (Program options, an SFX entry)
    int unitNames = 2;  // how lists name a unit with a custom name: 0 game, 1 game (custom), 2 custom (game), 3 custom
    int logH = 220;     // the open Log's height, 96-dpi pixels; drag its top edge
    bool selectionBar = true;  // View > Panels > Selection bar: the selection's actions at the bottom of the map
    int gridW = 32, gridH = 32, gridX = 0, gridY = 0;  // the map grid: cell size and offset, map pixels (View > Grid size)
    bool timelineEdges = true;    // the timeline's playback: a stroke of the isometric brush has its borders while it comes
    bool timelineFollow = false;  // ... and the view goes to what changes
    int timelineImmersive = 0;    // ... with Immersive mode: 0 as the program's, 1 on, 2 off
    bool timelineHidden = false;  // View > Panels > Timeline off: no strip for a map that keeps its history
};
constexpr int kMinSideW = 200, kMaxSideW = 640;
Dock gDock;
bool gMapLayersOption = false;  // Program options > Map > Map layers: shown for a map without layers too
bool gUnitWarningsOption = true;  // Program options > Map > Unit warnings; off: no map shows them, whatever its own display is
bool mapLayersShown();          // (core/map_layers.inc)
stardraft::HistoryLook* timelineLook();  // the earlier state in the map's place, or null (core/views_timeline.inc)
bool mapHeld();                          // the map view shows a live game or an earlier state: nothing changes the map (the same)
void mapLayersShownUpdate();
bool elementsModeShown();        // (core/elements_tool.inc: the tab has an EUD project)
// The modes that the tab has: they show in the mode bar, the menus and the side bars.
inline bool modeShown(Mode m) { return m == Mode::Layers ? mapLayersShown() : m != Mode::Elements || elementsModeShown(); }
inline int modesShown() { return int(std::count_if(std::begin(kModeOrder), std::end(kModeOrder), modeShown)); }
// The mode at place `k` of the mode bar.
inline Mode modeAt(int k) {
    for (const Mode m : kModeOrder)
        if (modeShown(m) && k-- == 0) return m;
    return Mode::Terrain;
}
RECT gDockRects[2] = {};  // the left and right columns, for right-clicks on their empty space
RECT gSplitters[2] = {};  // the strips between the columns and the map: drag to resize
int gSplitDrag = -1, gSplitGrab = 0;  // which strip is being dragged (0 left, 1 right), and where it was grabbed

enum class Workspace { Map, Data, Triggers, Assets, Project, Briefing, Files, Help, AiScripts, Screens, Elements, Properties, Players, ClassicTriggers, ClassicSettings };
// The recent maps and the recent projects: kRecentMax of each are kept (the start page and the quick pick show them
// all); a menu shows the newest kRecentMenu.
constexpr int kRecentMax = 50, kRecentMenu = 15;
