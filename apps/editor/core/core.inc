// The editor's portable core: the parts of apps/editor that compile without Win32 (research/ports/MAC-BUILD-PLAN.md).
// main_sdl.cpp includes this file; core_check.cpp compiles it on every system without Win32
// headers, so a Win32 call that comes into the core breaks the build at once (the ratchet). A file moves in here when it
// has no Win32 call left; it never moves back.

#include "strings.inc"
#include "ids.inc"
#include "prefs.inc"
#include "install_search.inc"
#include "releases.inc"
#include "recent.inc"
#include "dock_prefs.inc"
#include "modes.inc"
#include "colors.inc"
#include "app_state.inc"
#include "palette_tools.inc"
#include "kit_paint.inc"
#include "item_focus.inc"  // the keyboard focus on a view's own parts: Tab between them, Enter and Space, the outline
#include "kit_surface.inc"  // the kit's controls painted on a view, with their click areas (kitui::Surface)
#include "views_loading.inc"  // the map's loading view: the file, a progress bar and the steps (openMap)
#include "documents.inc"
#include "keymap.inc"  // the menu commands' keys: the defaults, the user's changes, the fixed keys (roadmap R57)
#include "cmbw.inc"  // Cosmonarchy BW maps: tabs with the mod's data (src/mods/cmbw.cpp)
#include "mod_maps.inc"  // maps with a mod of StarCraft: Remastered (File > Mod)
#include "layout.inc"
#include "menu_model.inc"
#include "commands_core.inc"
#include "views_status.inc"
#include "views_stub.inc"
#include "hidden_locations.inc"  // locations that the map does not show (Hide in a location's menu)
#include "map_edit.inc"
#include "tiles_edit.inc"
#include "tile_variations.inc"  // a tile's variations: the other megatiles of its group (Alt + wheel, the side bar's strip)
#include "terrain_shapes.inc"  // Terrain's Line, Contour and Polygon: the shape, its preview and its end
#include "panel_state.inc"  // each palette panel's own pick, tools, brush, player, mirrors, Isometric or Rectangle and tiles
#include "path_overlay.inc"
#include "area_measure.inc"
#include "notes_tool.inc"  // Notes: lines, shapes and texts over the terrain
#include "map_input.inc"
#include "map_pick.inc"  // Select on the map: a trigger value's location, unit or point by a click on the map (TRG-135)
#include "tool_hints.inc"  // the key hints at the bottom of the map: what the modifier keys do with the tool that is on
#include "map_mod_mark.inc"  // the mark next to the mouse on the map while a modifier key changes what the tool does
#include "views_rail.inc"
#include "views_minimap.inc"
#include "views_tabs.inc"
#include "file_watch.inc"  // a map file that another program changed: read again
#include "map_commands.inc"
#include "views_modebar.inc"
#include "views_toolstrip.inc"
#include "views_panel_tabs.inc"
#include "map_edit_commands.inc"  // the Map's Edit and Options commands, the player and tool keys, Close (commandMapEdit)
#include "app_settings.inc"  // the menus' options in the settings file (appSettings, saveSettingsTable, loadSettingsTable)
#include "startup.inc"
#include "names.inc"
#include "palette_items.inc"
#include "map_prefs.inc"  // each map's palette panels in the user's folder (Maps next to the settings); the doodad pins (map data)
#include "palette_view.inc"  // the palette's views: list or grid, the View menu, the pins, the rows' places, the pie's terrains
#include "stamps.inc"  // custom terrain: the user's own saved tiles (Terrain's Custom), its files, save, rename, delete
#include "data_list.inc"
#include "views_data.inc"
#include "views_data_requirements.inc"
#include "views_data_requirements_paint.inc"
#include "views_data_display.inc"
#include "views_data_players.inc"  // the Data form's Players section (the map's settings for each player)
#include "data_edits.inc"
#include "views_data_form.inc"
#include "views_data_strings.inc"
#include "views_data_buttons.inc"
#include "data_model.inc"
#include "data_sounds.inc"  // the sounds of a mod (rez\sfx.json)
#include "data_nav.inc"  // the Data workspace's pins, back and forward, clipboard, menus and entry pictures
#include "data_art.inc"  // the graphics of a mod: the Images tab's Graphics section and the command icons
#include "data_wires.inc"  // the wireframes of a mod
#include "data_scripts.inc"  // the animation scripts of a mod
#include "data_overlays.inc"  // the overlay positions of a mod
#include "data_unit_art.inc"  // a unit's own graphics in a mod
#include "data_unit_new.inc"  // a new unit in a mod, in one step
#include "data_interface.inc"  // the cursors, the resource icons and the player colors of a mod
#include "data_pictures.inc"  // the Data pictures' model: the game's images, the image player, the timeline, the portraits
#include "pathing_layer.inc"  // View > Display > Pathing, Scenario > Check pathing (the game's regions, the nooks and crannies)
#include "terrain_flags_layer.inc"  // View > Display > Terrain flags (walkable, height, blocks view, buildable)
#include "creep_layer.inc"  // View > Map content > Creep: the start creep of the map's Zerg buildings
#include "map_layers.inc"  // Map layers (a prototype): the active layer, flattening, the map's mouse
#include "protected_layer.inc"  // Protected terrain: the menu, View > Map content > Protected terrain, kept in the map's data
#include "stars_layer.inc"  // View > Graphics > Stars in space: the game's parallax stars behind space (Space Platform)
#include "map_scene.inc"
#include "others_tools.inc"  // a shared map: the others' brushes, and what the followed person is about to place
#include "fun_mode.inc"  // Immersive mode: sounds, particles and pops when the map is edited
#include "psi_power.inc"  // View > Display > Psi power: the buildings with and without power from Pylons
#include "unit_hitboxes.inc"  // View > Display > Unit collision boxes: each unit's collision box
#include "unit_warnings.inc"  // View > Map content > Unit warnings: the units that the game does not create
#include "resource_zones.inc"  // View > Display > Invalid resource depot, Invalid resource node (GitHub feedback #181)
#include "remix_tool.inc"  // Terrain's Remix brush (TER-115)
#include "fog_layer.inc"  // View > Display > Fog of war of the selected player (roadmap R32)  // the map's scene: the grid, the sprites, the units and their animations, the locations, the selection, the ghosts (buildScene)
#include "view_look.inc"  // the view settings that a followed person's map has, and the user's own in that time
#include "map_display.inc"  // each map's own display settings: kept with its tab and in its file on this computer
#include "map_image.inc"  // File > Export map image: the options, the dialog
#include "views_data_pictures.inc"  // the Data pictures on the Canvas: the image player, the timeline, the portrait (the SDL form's)
#include "views_art_sheet.inc"  // Import a sprite sheet: its cells and the frame in them
#include "views_data_diagrams.inc"  // the Data diagrams on the Canvas: footprint, ranges, damage, speed, sprite, sound player, script code
#include "game_text_model.inc"
#include "views_data_button_pop.inc"
#include "views_game_text.inc"
#include "views_search.inc"
#include "views_tiles.inc"
#include "views_data_entry.inc"
#include "sound_lists.inc"
#include "media_model.inc"  // the project's music tracks and dot images (the Assets workspace), with their undo steps
#include "pictures_model.inc"  // ... and its effect pictures: their dots, made in the background
#include "views_files.inc"
#include "views_notes.inc"  // The Notes panel
#include "views_layers.inc"  // The Layers panel (a prototype)
#include "views_data_refs.inc"
#include "views_data_list.inc"
#include "data_table.inc"  // the Data workspace's Table view: the columns, the cells, the selected cells, the clipboard and CSV text
#include "views_data_table.inc"  // the Data workspace's Table view (an entry a row, a field a column)
#include "views_data_workspace.inc"
#include "views_project.inc"
#include "views_map_pages.inc"
#include "views_map_props.inc"
#include "views_est.inc"  // a Cosmonarchy map's establishing shot (Map properties' last part)
#include "views_import_settings.inc"  // Map properties > Import from map
#include "views_resize.inc"  // Map properties > Crop or extend: the new size and offset on a picture of the map (its preview)
#include "map_resize_mode.inc"  // Edit > Resize map: the map's edges dragged on the map (after views_resize.inc: its rules)
#include "views_color_pop.inc"
#include "views_players.inc"
#include "views_classic_settings.inc"
#include "classic_table.inc"  // the Map data page's Table view: a classic map's settings as the Data workspace's table
#include "views_block_rows.inc"  // how a condition or an action looks (also a row of a mission's choices)
#include "views_classic_triggers.inc"
#include "views_classic_batch.inc"
#include "views_classic_value.inc"
#include "views_list_pick.inc"
#include "fog_players_pick.inc"  // the fog tools' players: the tool strip's multi-pick (core/fog_layer.inc)
#include "views_variations.inc"  // the side bar's Variations strip (a selected tile's variations: core/tile_variations.inc)
#include "views_pick_pie.inc"  // the pie palette of the Units, Doodads and Sprites modes (PickPieView)
#include "views_palette.inc"  // the palette's list and grid (PaletteGridView) and the pie palette (PieView): the SDL program's
#include "views_palette_float.inc"  // the floating palettes' window and its note in the side bar
#include "unit_props_pick.inc"  // the list of a created unit's properties (the classic action, the EUD block)
#include "views_classic_page.inc"
#include "views_classic_text.inc"  // the Classic triggers as SCMDraft's text: the text window (Edit as text)
#include "views_map_strings.inc"  // Data > Strings of a classic map: the map's string table (the move of a string renumbers its uses)
#include "views_triggers_tree.inc"
#include "views_triggers_pane.inc"
#include "views_triggers_pick.inc"
#include "triggers_model.inc"  // the Triggers workspace's program parts (the set, the tree's commands, the menus' models)
#include "undo_history.inc"  // Edit > Undo history: the steps of the workspace's undo, with their names
#include "views_map_history.inc"  // Edit > Map history: the entries of the map's own history, restore and export
#include "views_timeline.inc"  // View > Panels > Timeline: the history as a strip under the map, to and fro, and its playback
#include "views_triggers_help.inc"  // the block help page, the code pane, the build errors' line map
#include "views_value_pop.inc"
#include "views_text_menu.inc"  // a text menu of the triggers on the game's screen, its lines typed in place
#include "views_command_card.inc"  // a command card of the triggers: its 9 buttons, and the units that show it
#include "views_effect.inc"  // an effect of the triggers: its layers, its frames and its timeline, with the preview (EffectPageView)
#include "views_elements.inc"  // the Elements workspace: the list of texts, icons, menus, pictures and effects, and the sprite bar (ElementsView)
#include "elements_tool.inc"  // Elements mode of the map: the same elements, put on the map (the tools, the paint, ElementsPanelView)
#include "triggers_values.inc"  // the Triggers pane's values: which pop-out each one opens, Tab, the value block's menu
#include "units_list.inc"  // View > Panels > Unit list: the units of the map, in the left column of the Unit properties window (Discord feedback #126)
#include "views_unit_props.inc"
#include "views_sprite_props.inc"  // Sprites mode: right-click a sprite > Properties
#include "views_location_props.inc"
#include "views_inspector.inc"  // the Inspector: the selection's properties in a panel, or the map's state (OBJ-115)
#include "views_symmetry_copies.inc"
#include "views_revealers_dialog.inc"  // Tools > Place map revealers: the players' dialog (Discord feedback #125)
#include "views_decorate.inc"   // the Decorate card's content: the doodad filter, the doodads, the placement (roadmap R37)
#include "views_text_prompt.inc"
#include "views_rows_form.inc"  // a form of text fields and dropdowns in a dialog (shellRunRowsForm)
#include "views_number_prompt.inc"  // the number form: numbers with their ranges and units, OK and Cancel (shellAskNumbers)
#include "views_map_menu.inc"
#include "views_quick_pick.inc"
#include "saved_values.inc"  // the saved values of a mod's campaign in the triggers of a mission
#include "views_trigger_quick.inc"  // Q in the trigger editors: Quick add (roadmap R61)
#include "views_briefing.inc"
#include "views_briefing_page.inc"  // the Briefing workspace's page (BriefingPageView; the SDL host is sdl_briefing.inc)
#include "views_start.inc"
#include "views_new_page.inc"
#include "views_new_page_rows.inc"
#include "views_new_page_paint.inc"
#include "views_shortcuts.inc"  // Program options > Keyboard shortcuts (core/keymap.inc)
#include "views_options.inc"
#include "views_screenshot.inc"  // Report feedback's screenshot: the picture and the dialog that draws on it
#include "views_feedback.inc"
#include "feedback_send.inc"  // the feedback's files and sending (both programs' Send)
#include "views_new_project.inc"
#include "views_import_project.inc"  // File > Import a project (EUD Editor 3 and 2, euddraft)
#include "views_message_box.inc"
#include "eye_check.inc"  // Show or hide: a check box with the eye (the Mod terrain mapper, the Mining simulation)
#include "views_isom_rules_parts.inc"  // Tools > Cosmonarchy > Mod terrain mapper (the mod's terrain rules files)
#include "views_isom_rules.inc"
#include "views_isom_rules_build.inc"
#include "views_isom_rules_match.inc"
#include "views_isom_rules_paint.inc"
#include "views_isom_rules_input.inc"
#include "views_passages.inc"    // Tools > Cosmonarchy > Ramp and bridge mapper (the mod's passages files)
#include "views_recolor.inc"     // Tools > Cosmonarchy > Recolor preview (the recolor CRIG's values on a part of the map)
#include "views_about.inc"
#include "views_changelog.inc"  // the release notes window (the top bar's Update, Help > What is new): the HTML view (html_view.h)
#include "views_help.inc"  // the help window (Help > Documentation, F1): the pages of website/help in the HTML view
#include "views_tip.inc"
#include "views_kit_gallery.inc"
#include "title.inc"
#include "project_page.inc"  // the Project page's program parts, createProject, newMap, addProjectScript (the host shows the page)
#include "game_watch.inc"  // the block behind an EUD error, from the running StarCraft
#include "project_build.inc"  // Build: the files it writes, euddraft on a thread, the log of the build
#include "views_topbar.inc"  // the top tool bar: the icons, Build, Debug mode, Report feedback (TopBarView)
#include "views_log.inc"  // the Log at the bottom of the window: its lines, its bar and its height (the SDL program's; Windows keeps its own panel)
