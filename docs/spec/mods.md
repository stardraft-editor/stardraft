# Mods

Status: current (master, December 2026). The mods that are supported are Cosmonarchy BW (CMBW) and, as a plugin,
SC:R Enhanced (map scripts).

## Purpose and users

Cosmonarchy BW is a StarCraft 1.16.1 mod with its own units, tiles, trigger commands and map files. This area covers how
StarDraft finds the mod, how it decides that a map is a mod map, how a mod map gets the mod's game data, and the mod's own
tools: the CRIG trigger commands, the establishing shot, the recolor preview, and the isometric terrain rules with the Mod
terrain mapper.

Users: mappers of Cosmonarchy maps, and the mod team's tile makers (for the mapper tools). Modders in general are a later
group (STRATEGY.md, STR-3). Mod support is built into the program: there are no plugin binaries (STR-21, TRD-8).

## Behavior

### Finding the mod

- MOD-1: The mod is installed when `cmbw::findInstall` finds a folder that holds `mpq\arr\units.datex`.
- MOD-2: `findInstall` looks in this order: the folder that the user chose (`useInstall`), Crown Launcher's Cosmonarchy folder
  (its registry entry or `Data\location.json`), then `Cosmonarchy` under `ProgramFiles(x86)` and `ProgramFiles`. In a
  `Cosmonarchy` folder the folder itself counts when it holds the file; else its `Prerelease` folder, then its `Release` folder.
- MOD-3: The user's choice is Program options > Plugins > Cosmonarchy folder (the setting `CosmonarchyFolder`). It is read at
  the start. A new folder is used after a restart.
- MOD-4: In a test run or a snapshot run, the mod counts as installed only with `--cmbw` or `--cmbwstart`, so that the run is the same on every computer.
- MOD-5: With the mod installed, File > New has a "Cosmonarchy map" item first, the start page has a Cosmonarchy card, File
  > Reopen as has "Cosmonarchy map" (SHL-144), and Tools has a Cosmonarchy submenu. Without it, none of these exist.
- MOD-6: The mods line of a feedback report and of a crash report says "Cosmonarchy BW (CMBW) installed" or "not installed".
  It names the install folder by its last part only (Cosmonarchy, Prerelease or Release), never the whole path.

### Game data of a mod map

- MOD-7: The mod's files are loose in `<install>\mpq` and lie over the 1.16.1 MPQs (`patch_rt`, `BrooDat`, `StarDat`, `BroodWar`,
  `StarCraft`, in this order, from the StarCraft folder that goes with the install). The loose folder comes first.
- MOD-8: A file name loses a leading `SD\`, because the SD files are the 1.16.1 files.
- MOD-9: The mod's `.datex` files hold the fields of the classic `.dat` files, each field with all entries (3000 units, 1000
  flingy, 2000 sprites, 5000 images). Some fields are 2 bytes wide (units.dat graphics and weapons). Unit types, sprites,
  weapons, upgrades and technologies come from them.
- MOD-10: A unit's name comes from `rez\unitnames.tbl`. A unit that `arr\units.txt` calls "Extended Unit #N" is a free slot and has no name.
- MOD-11: A map's settings sections (UNIx, UPGx, TECx) hold the first 228 units, 130 weapons, 61 upgrades and 44 technologies.
  The defaults of those entries come from the mod's tables.
- MOD-12: The palette's units are put in sections by the mod's own data only (unitnames.tbl, units.dat flags): the race, the
  group (Ground units, Air units, Buildings), the faction, then the tech tier. Units that other units have as subunits are in
  "Subunits", and the free slots are last.
- MOD-13: The mod's game data opens once, at the first use, under a lock (the Mod terrain mapper opens it on a worker thread).
  When it cannot open, a map that is a Cosmonarchy map opens with the game's units, and the Log says why.
- MOD-14: The mod uses SD art only. A Cosmonarchy tab shows in Standard definition, and View > HD and Carbot are gray. The user's
  graphics settings come back on a StarCraft tab.
- MOD-15: A Cosmonarchy map is never a project, and a project's map always has the game's data (see projects.md, PRJ-74).
  The mod's maps use no EUD.
- MOD-16: On a Cosmonarchy map the unit limit is 4095 and the owner list has 249 entries. The message names "the limit of Cosmonarchy BW".
- MOD-17: A save of a Cosmonarchy map writes VER 205 for 206 (the mod runs on the 1.16.1 engine and does not open Remastered maps); the strings stay as they are (FMT-25).
- MOD-18: A window title of a Cosmonarchy map ends with " - Cosmonarchy BW".
- MOD-19: A collaborative session records the map's mod ("cmbw"), and members open the map with the mod's data.
- MOD-20: A unit's ranges are worked out from the mod's tables (`units.datex`, `weapons.datex`; its turret's weapons when it
  has none). A ground weapon of more than 32 px gains 32 px for each level of height of the tile (the mod's cliff advantage). A tile's
  height is the sum of its walkable minitiles' heights divided by 16, rounded, at most 127.
- MOD-21: Sounds come from the mod's `arr\sounds.txt` (line n is the file of sound n), not from the `sfxdata.dat` Sound File.
- MOD-22: The path overlay's town areas follow the mod's rule on a Cosmonarchy map (a Player 12 resource with the Burrowed state
  gives its area number in its hit points field; see `docs/dev/cmbw-resource-areas.md`).
- MOD-23: The simulation does not know the mod's units. For a mining simulation, each unit goes through `simUnits` (a worker as an
  SCV, Drone or Probe, a depot as a Command Center, Hatchery or Nexus, resources as mineral fields or a geyser, other
  units past 227 left out). Combat, rush and boost searches are not run for a mod map.
- MOD-24: The Psi power overlay shows the game's rule only, and shows no marks on a Cosmonarchy map (other units give power too).

### Deciding that a map is a mod map

- MOD-25: With the mod installed, a map opens as a Cosmonarchy map, in this order of tests: File > Reopen as sets it; a snapshot's
  `--cmbw`; the program knows the map from before; the map is in the mod's install folder or in the `Maps` folder beside it;
  the map has the mod's signs. Else it opens as a StarCraft map.
- MOD-26: The signs (`cmbw::mapSigns`) are: a unit with an id of 228 or more (in UNIT or THG2); a sprite with an id of 517 or more
  (in THG2); tiles of tile groups past the game's tileset (only with the mod installed); a trigger Comment that is on and has
  a line with a CRIG command whose name has a `_`. A map has the signs when it has any unit, any sprite, any command line,
  or 16 or more tiles. A few bad tile values are not the mod's art.
- MOD-27: A tile that the map's tileset has in StarCraft: Remastered (its `.cv5`) is not the mod's, because Remastered's newer
  tile groups are past 1.16.1's too.
- MOD-28: The program keeps only a choice, never what the map shows: a Reopen or a save remembers the kind of the map (the settings
  `CosmonarchyMaps` and `StarCraftMaps`: full paths, lower case, 2000 at most, the newest first). The signs are looked at again at each open, so that a better test fixes a map that an older test got wrong.
- MOD-29: A project's map is never tested for the mod.
- MOD-30: File > Reopen as Cosmonarchy map (or as a StarCraft: Remastered or StarCraft 1.16.1 map, SHL-144) is for a map with
  a file, not a project. Only the items of another kind than the tab's are on. It asks the save question, opens the file in
  a new tab with the other game data, and closes the old tab.
- MOD-31: When the mod's data does not open on Reopen, the map opens as a StarCraft map and the status bar says so.
- MOD-32: A save remembers the kind of the map when the mod is installed.
- MOD-33: File > New > Cosmonarchy map makes a 128 x 128 Badlands map with the mod's units, in a tab of its own.

### CRIG commands

- MOD-34: A CRIG is a line in a trigger's Comment action: a command name and its arguments (for example `kill Anywhere 2 * 5 true`;
  a condition starts with `condition`). A line that is not a command is plain text and stays as it is.
- MOD-35: A command has a kind (condition, action, local action), names (the first is the name to write, the others are aliases),
  and arguments with a kind (area, players, player, units, unit, quota, equality, time, seconds, number, bool, text, name,
  position, word, ...). Some arguments are optional. A command can read the rest of its line itself.
- MOD-36: A word of a line can be quoted text or parentheses; each is one word.
- MOD-37: On the Classic triggers page of a Cosmonarchy map, a Comment whose lines are all commands shows as one row for each
  line: conditions in the conditions, the rest in the actions, where the Comment was.
- MOD-38: A Comment with a line that is not a command, a turned-off Comment, and a trigger whose rows would not give back the same
  trigger stay as they are.
- MOD-39: The rows go back into Comments (`crigExpand`). A Comment keeps its string while its text is the same. A row that is turned
  off becomes a turned-off Comment of its own.
- MOD-40: When a trigger needs more than 64 actions written back, or has more than 64 rows without command rows, the page does not set the triggers.
- MOD-41: Each command has a title ("set_race" is "Set race") and a help text from the mod's Scenario Setup page. New lines get a value for each argument that the command needs.
- MOD-42: A location that is renamed changes in each command line that uses it as a location (any case; a name with a space is quoted).
  Other lines stay.
- MOD-43: Tools > Cosmonarchy > Check the CRIG commands lists the lines that the game skips and the values that the Classic
  triggers page marks, in one list. The dialog shows at most 30 lines.
- MOD-44: A line that the game skips is a line whose first word has a `_` and is one letter off a command's name. Turned-off Comments are left out.
- MOD-45: Values are checked loosely, because the game reads them loosely (the mod's maps were used to decide what to mark). Only these are marked: a location that the
  map does not have, a unit id that is no unit, an order id that is no order, a value that is not true or false, a flag that is not 0 or 1,
  and a word of an enum argument that is not one of its words (MOD-99).
- MOD-46: A line that starts with a capital letter is a note, and its values are not marked.
- MOD-99: The commands and their arguments come from Cosmonarchy-GPTP's development branch (`cmbw_crigs.inc`), and the words of
  each enum argument from its enum there (`cmbw_crig_words.inc`, snake_case; the game also takes the names as written, any case,
  and numbers). Both are made again for each release (`tools/release.py check`). A value that takes a number (a number, a quota,
  an amount) lists the map's variables as `$name` (the names that its `var`, `bank_link_var` and `campaign_link_var` lines set).
- MOD-47: Before a save of a Cosmonarchy map, the lines that the game skips ask "Save anyway" or "Cancel". The value problems are not part of this question.

### Establishing shot and recolor

- MOD-48: The establishing shot is `rez\est.txt` in the map: pages with a picture (BACKGROUND, an 8-bit PCX of 1920 x 1080), text at a
  place, a display time, and a fade time. Map properties has its editor, only for a Cosmonarchy map. Each change is one undo step.
- MOD-49: A page keeps the COMMENT lines and the tags that the editor does not know, as they are. The file is written with CR LF line ends.
- MOD-50: A PNG becomes an 8-bit PCX of the game's size (1920 x 1080) with 256 colors chosen by median cut.
- MOD-51: The recolor commands (`recolor`, `recolor_loop_add`) have 1 to 16 stops (dark to bright) of 5 numbers each (red, green, blue, gamma,
  saturation) and a time. The color math is the one of the mod's exe plugin: it works on each color's brightness, `(r + g + b) / 3`.
- MOD-52: A time that cannot be read is 0, and stops past 16 are not read (as the plugin does).
- MOD-53: Tools > Cosmonarchy > Recolor preview shows the recolor on the map while its window is open, or while Keep recolor preview is on.
  Its line is for a trigger's Comment.

### Terrain rules

- MOD-54: The isometric terrains of a Cosmonarchy map are the mod author's rules, `mapper_cm.isom`, built into the program as
  `src/mods/cmbw_mapper_rules.inc`. The release check fetches the newest file from Google Drive (`tools/plugins/cmbw/fetch_mapper_rules.py`);
  the `.inc` changes only when the file is newer.
- MOD-55: Program options > Plugins > Terrain rules override puts a `.isom` file over those rules. Its terrains replace the built-in
  terrains with the same id, and a new id is a new terrain. It applies to the maps that open after the setting.
- MOD-56: When the override is on, only its terrains stay: the mod author's rules are left out.
- MOD-57: When the Mod terrain mapper saves the file that is the override in use, the open mod maps load their terrain rules again. The map's
  tiles stay.
- MOD-58: A rules file does not apply to a tileset whose tile groups differ from those it was made for (a fingerprint of the groups). The file
  is little-endian, starts with `SDTR`, and has version 2 to 5.
- MOD-59: A mod terrain is a game border (its template: a stand-in terrain on a ground) with the mod's tiles in the template's rects. It gets 15
  ISOM values past the game's. The tiles come from the template first, then from the pieces (`IsomGrid::putPieces`), and a piece is
  accepted only next to a neighbor that the mod's maps show (`cmbw_neighbors.inc`).
- MOD-60: A rect with no piece stays a NULL tile (black). The program does not fill it with an approximate tile.
- MOD-61: A terrain is complete when every rect of its template has a piece with two tiles: the mod's own, or the game's own tiles of that rect (borrowed).
  A NULL half is a hole.
- MOD-62: Tools > Cosmonarchy > Mod terrain mapper edits the rules: the list of terrains, the example painted with the real brush, the target rect, a checklist of the
  template's rects, the tileset's tiles, Load and Save for `.isom` files. Closing with changes asks Save, Do not save or Cancel.
  Its texts are terse and technical (not STE100).
- MOD-63: The old rows (built-in rows, repaired rules, the mod team's rules) are only for the research tools and `cmbw_test`
  (`useBuiltinTerrains(true)`). The program does not change them.
- MOD-64: The tile groups that the mod adds have terrains learned from the mod's maps (`cmbw_isom.inc`), so that the Tiles list's terrain filter and the terrain checks know them.
- MOD-65: A Cosmonarchy tab has the mod's brushes as stamps named `Cosmonarchy_<folder>_<name>`, from the SCMDraft brush files in the StarCraft folder. They are the mod's, not the user's: they have no file of their own, and are read once for each tileset.
- MOD-66: Tools > Cosmonarchy > Try to repair the ISOM makes the map's ISOM again from its tiles. It is one undo step, and the tiles stay.
- MOD-67: Tools > Cosmonarchy > Ramp and bridge mapper edits the mod's ramps and bridges (`.scpass`). It is hidden in public builds (`STARDRAFT_PUBLIC_BUILD`) until it is reviewed.
  The mod's passages are in use only while a Cosmonarchy tab is active.

### SC:R Enhanced

SC:R Enhanced is a mod of SC4J that runs map scripts (JavaScript, or TypeScript built by tsc) in StarCraft: Remastered
maps. Its format is the mod's (`ScriptStorageUtils.java`); StarDraft calls the mod's launcher and script tool and does
not implement its script runtime.

- MOD-100: A map's script package is a trailer after the MPQ archive: padding, the stored files, a directory and a
  28-byte footer that ends with the magic `53 43 45 53 1A 0D 0A 00` (`screnhanced::readTrailer`). A file that does not
  end with the magic has no package. A file that ends with it but whose package is not valid is an error, never "no
  package".
- MOD-101: The open of any .scm, .scx or .sce map reads the trailer. A save keeps its bytes and its protection flag,
  with or without the plugin; only the padding is calculated again for the new archive (`screnhanced::withTrailer`). The
  written file is read again: when the package is not the same or the map does not open, the old file stays.
- MOD-102: A map with a damaged package opens, but a save over it is refused. A save as .chk of a map with a package is
  refused. Export flattened and `Editor::writeCopy` keep the package as a save does.
- MOD-103: A .sce map is a .scm or .scx map that only SC:R Enhanced plays. It opens from the file dialog and from drag
  and drop; a save keeps the extension.
- MOD-104: The plugin is Program options > Plugins > SC:R Enhanced (the setting `ScrEnhancedPlugin`), off by default.
  Its other settings: `ScrEnhancedSc4jFolder`, `ScrEnhancedBrowser` (0 Automatic, 1 Chrome, 2 Microsoft Edge) and
  `ScrEnhancedDevToolsPort` (9339 by default). In a snapshot run the plugin is on only with `--scr-enhanced`.
- MOD-105: While the plugin is on and a map is open, the rail has the SC:R Enhanced page (`Workspace::ScrEnhanced`):
  the map's script folder (link, new JavaScript or TypeScript project, open, remove the link), the run configuration
  (Use Map Settings or Melee; Check, Run, Run with DevTools) and Export (Automatic, Enhanced only, Compatible).
- MOD-106: A map's script settings are a file beside the map, `<map name>.screnhanced` (`screnhanced::linkFile`): the
  script folder relative to the map's folder, and `run` (`ums` or `melee`). Unknown fields stay. With only default
  values the file is deleted. Save as writes it beside the new map.
- MOD-107: Run and Export read a copy of the map as it is now (`Editor::writeCopy`); an EUD project is built first.
  StarDraft does not run tsc: a TypeScript project that is not built gives a message, and a .ts file changed after the
  build asks Use the last build or Cancel.
- MOD-108: Run with DevTools waits for the target "SC:R Enhanced script" on `http://127.0.0.1:<port>/json/list`, then
  opens its DevTools over HTTP in Chrome or Microsoft Edge with a profile of StarDraft's own.

### Classic pages on a mod map

- MOD-68: The Classic triggers page of a Cosmonarchy map has no Upgrades tab. Unit ids above 232 are units when the mod's table names them.
- MOD-69: The Files workspace names its sound section "Cosmonarchy BW and game sounds".
- MOD-70: The Players page of a Cosmonarchy map has the game's races and Askosi (race 69, which the mod's lobby and AI read). The mod's
  player colors have names (`colorNames`): a map's COLR byte is the row of the mod's `game\tunit.pcx`.

## Invariants

- MOD-I1: No Cosmonarchy file and no Cosmonarchy table is used for a StarCraft map. A standard tileset gets none of the mod's tables.
- MOD-I2: The mod's tables in `src/mods/*.inc` are made by tools from the mod's own files and maps. The hand-written ones are listed in
  `docs/dev/cmbw-update.md` (`kModTerrainSets`, `cmbw_crig_docs.inc`, ...).
- MOD-I3: A rect that the mod has no art for stays NULL.
- MOD-I4: The old CMBW ISOM rows and the override stay as they are (no change to the old rows).
- MOD-I5: A save of a Cosmonarchy map writes a map that the 1.16.1 engine opens.
- MOD-I6: Reports never hold the whole path of the install.

## Deliberate tradeoffs

- MOD-T1: Mod support is source code in this repository, not a plugin (STR-21, TRD-8). The cost: a change of the mod needs a release of the program.- MOD-T2: The kind of a map (mod or StarCraft) is decided by tests that can be wrong, and the user can correct it with Reopen as. The program keeps the user's
  choice, not the test's result.
- MOD-T3: The terrain rules are the mod author's file, taken at each release, not rules that the program works out. The program does not write
  approximate fills for rects with no art: the mod team fills them.
- MOD-T4: CRIG values are checked loosely, because the game reads them loosely. The program marks less than the documentation says, so that the
  maps that work are not marked.
- MOD-T5: Cosmonarchy maps show in SD only, because the mod has no HD art.
- MOD-T6: The mod's units are not in the simulation. A mining simulation uses the game's units that match each unit's role; the combat simulation does not run.
- MOD-T7: The mapper tools use terse, technical text (not STE100), because their users are the mod's tile makers.
- MOD-T8: The custom resource areas tool (TOWN section) is on hold. Only the mod's present rule is built (MOD-22).

## Non-goals

- No plugin binaries and no download of mods.
- No support for a mod other than Cosmonarchy BW now. A general mod layer is a later step.
- No use of a mod's data in a project.
- No change of the mod's own files.
- No editor for the mod's executable plugin.

## Code map

- `include/stardraft/mods/cmbw.h`, `src/mods/cmbw.cpp`: install, layered files, `.datex` tables, units, sprites, settings, CRIGs, establishing shot, PCX, signs, sounds, ranges, brush stamps.
- `src/mods/cmbw_recolor.cpp`: the recolor CRIGs. `src/mods/cmbw_registry.cpp`: Crown Launcher's registry entry.
- `include/stardraft/mods/terrain_rules.h`, `src/mods/terrain_rules.cpp`: the `.isom` rules file.
- `include/stardraft/mods/tile_match.h`, `src/mods/tile_match.cpp`: suggestions for the Mod terrain mapper.
- `src/mods/*.inc`: generated tables (`cmbw_mapper_rules`, `cmbw_isom`, `cmbw_isom_pieces`, `cmbw_neighbors`, `cmbw_unit_tiers`, `cmbw_crigs`, ...) and hand-written ones (`cmbw_crig_docs`).
- `apps/editor/core/cmbw.inc`: install, detection, Reopen as, settings, game data, Tools > Cosmonarchy commands.
- `apps/editor/core/views_isom_rules.inc` (Mod terrain mapper), `views_crigs.inc` (CRIG editor), `views_passages.inc`, `views_est.inc`, `views_recolor.inc`.
- `tools/plugins/cmbw/`: the research probes (`-Dcmbw_probes=ON`), `cmbw_update.py`, `fetch_mapper_rules.py`, `cmbw_test`.
- `include/stardraft/mods/scr_enhanced.h`, `src/mods/scr_enhanced.cpp`: SC:R Enhanced's trailer, link file, install check, command lines and output.
- `apps/editor/core/scr_enhanced.inc` (settings, commands, runs, DevTools), `apps/editor/core/views_scr_enhanced.inc` (the SC:R Enhanced page).
- `docs/dev/cmbw-update.md` (a mod update, a new terrain row), `docs/dev/cmbw-resource-areas.md` (on hold).
- Not part of this area: `apps/editor/core/map_mod_mark.inc` is the mark for the modifier keys (Shift, Ctrl, Alt) next to the mouse, not mod support.

## Tests

- `tools/plugins/cmbw/tests/cmbw_test.cpp` (`cmbw_test <install> <Cosmonarchy map> <scratch dir> [Remastered install]`): the mod author's rules give terrains,
  recolor lines and math, the learned terrains, the brush on a Cosmonarchy map, an Askosi player saved and opened again, CRIG word lists.
- Snapshot cases (`tools/sdl_snapshots.py`, need `--cmbwmap`): `cmbw-players-askosi`, `cmbw-solid-brush`, `cmbw-rect-variants`,
  `cmbw-terrain-mapper-new`, `cmbw-terrain-mapper-file`, `cmbw-options-plugins`, `cmbw-start-card`, `cmbw-file-menu`, `cmbw-reopen-starcraft`,
  `cmbw-crig-words`, `cmbw-crig-quickadd`.
- `tools/plugins/scr-enhanced/tests/scr_enhanced_test.cpp` (`scr_enhanced_test <scratch dir> [<SC4J folder>]`): the trailer's read, write and
  padding, a save that keeps it, damaged packages, command lines and output, script folders and the link file; with an SC4J folder, the real tool.
- The probes in `tools/plugins/cmbw/probes/` are research tools, not tests, except those that `docs/dev/cmbw-update.md` names for a mod update.

## Open questions

- MOD-22 gives the rule as `docs/dev/cmbw-resource-areas.md` and `src/pathing.cpp` state it (owner 11 is Player 12; the area limit is `kAreaLimit`). Its details were read only in part.
- The code does not say what happens to the setting `CosmonarchyMaps` when the user moves a map file: the key is the full path.
- `cmbw_creator_rules.inc` and `cmbw_repaired_rules_*.inc` are used only with `useBuiltinTerrains(true)`; the code does not say whether they will be removed.
