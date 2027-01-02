# Mods

Status: current (master, December 2026). The only mod that is supported is Cosmonarchy BW (CMBW).

## Purpose and users

Cosmonarchy BW is a StarCraft 1.16.1 mod with its own units, tiles, trigger commands and map files. This area covers how
StarDraft finds the mod, how it decides that a map is a mod map, how a mod map gets the mod's game data, and the mod's own
tools: the CRIG trigger commands, the establishing shot, the recolor preview, and the isometric terrain rules with the Mod
terrain mapper.

Users: mappers of Cosmonarchy maps, and the mod team's tile makers (for the mapper tools). Modders in general are a later
group (STRATEGY.md, STR-3); StarCraft: Remastered mods are in game-mods.md. Mod support is built into the program: there are no plugin binaries (STR-21, TRD-8).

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
  weapons, upgrades and technologies come from them. The images come from the tables `images` and `iscript_files` of
  `arr\game.db` (an SQLite file), because the mod's program reads them there and its `images.datex` and `images.tbl` are not kept up
  to date. A version of the mod without a `game.db` that can be read has the images of `images.datex`.
- MOD-10: A unit's name comes from `rez\unitnames.tbl`. A unit that `arr\units.txt` calls "Extended Unit #N" is a free slot and has no name.
- MOD-11: A map's settings sections (UNIx, UPGx, TECx) hold the first 228 units, 130 weapons, 61 upgrades and 44 technologies.
  The defaults of those entries come from the mod's tables.
- MOD-12: The palette's units are put in sections by the mod's own data only (unitnames.tbl, units.dat flags): the race, the
  group (Ground units, Air units, Buildings), the faction, then the tech tier. Units that other units have as subunits are in
  "Subunits", and the free slots are last.
- MOD-13: The mod's game data opens once, at the first use, under a lock (the Mod terrain mapper opens it on a worker thread).
  When it cannot open, a map that is a Cosmonarchy map opens with the game's units, and the Log says why.
- MOD-14: The mod uses SD art only. A Cosmonarchy tab shows in Standard definition, and View > HD and Carbot are gray. The user's
  graphics settings come back on a StarCraft tab (not with a 1.16.1 game folder, which has SD art only: FMT-39).
- MOD-15: A Cosmonarchy map is never a project, and a project's map always has the game's data (see projects.md, PRJ-74).
  The mod's maps use no EUD.
- MOD-16: On a Cosmonarchy map the unit limit is 4095 and the owner list has 249 entries. The message names "the limit of Cosmonarchy BW".
- MOD-17: Each save and export with the mod's game data writes the version of the 1.16.1 format (VER 205 for 206, 63 for 64: the mod runs on the 1.16.1 engine and does not open Remastered maps) and the strings in STR, because that engine does not read STRx. When the strings do not fit STR, it is refused with the reason (FMT-25). Tests: `cmbw_test`, `editor_test ... format`.
- MOD-18: A window title of a Cosmonarchy map ends with " - Cosmonarchy BW".
- MOD-19: A collaborative session records the map's mod ("cmbw"), and members open the map with the mod's data.
- MOD-20: A unit's ranges are worked out from the mod's tables (`units.datex`, `weapons.datex`; its turret's weapons when it
  has none). A ground weapon of more than 32 px gains 32 px for each level of height of the tile (the mod's cliff advantage). A tile's
  height is the sum of its walkable minitiles' heights divided by 16, rounded, at most 127.
- MOD-21: Sounds come from the table `sounds` of the mod's `arr\game.db`, else from its `arr\sounds.txt` (line n is the file of sound n), not from the
  `sfxdata.dat` Sound File.
- MOD-22: The path overlay's town areas follow the mod's rule on a Cosmonarchy map (a Player 12 resource with the Burrowed state
  gives its area number in its hit points field; see `docs/dev/cmbw-resource-areas.md`).
- MOD-23: The simulation does not know the mod's units. For a mining simulation, each unit goes through `simUnits` (a worker as an
  SCV, Drone or Probe, a depot as a Command Center, Hatchery or Nexus, resources as mineral fields or a geyser, other
  units past 227 left out). Combat, rush and boost searches are not run for a mod map.
- MOD-24: The Psi power overlay shows the game's rule only, and shows no marks on a Cosmonarchy map (other units give power too).

### Deciding that a map is a mod map

- MOD-25: With the mod installed, a map opens as a Cosmonarchy map, in this order of tests: File > Reopen as sets it; a snapshot's
  `--cmbw`; the program knows the map from before; the map is in the mod's install folder or in the `Maps` folder beside it;
  the map has the mod's signs. Else it opens as a StarCraft map. When only the mod is set up (no StarCraft folder), it opens as a
  Cosmonarchy map, and the status bar says so; File > Reopen as a StarCraft map asks for the folder. Test: `start-scmscx-modonly` (network).
- MOD-26: The signs (`cmbw::mapSigns`) are: a unit with an id of 228 or more (in UNIT or THG2); a sprite with an id of 517 or more
  (in THG2); tiles of tile groups past the game's tileset (only with the mod installed); a trigger Comment that is on and has
  a line with a CRIG command whose name has a `_`. A map has the signs when it has any unit, any sprite, any command line,
  or 16 or more tiles. A few bad tile values are not the mod's art.
- MOD-27: A tile that the map's tileset has in StarCraft: Remastered (its `.cv5`) is not the mod's, because Remastered's newer
  tile groups are past 1.16.1's too.
- MOD-28: The program keeps only a choice, never what the map shows: a Reopen or a save remembers the kind of the map (the settings
  `CosmonarchyMaps` and `StarCraftMaps`: full paths, lower case, 2000 at most, the newest first). A save with the mod
  installed also writes it in the map's data (`Mod`: `cmbw` or `none`, FMT-93), so a moved map or one from another
  computer opens as the same kind; the settings come first. The signs are looked at again at each open, so that a better test fixes a map that an older test got wrong.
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
- MOD-36: A word of a line can be quoted text or parentheses; each is one word. A set with spaces around `|` or `&` (`1 | 2`) is one word too.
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
- MOD-43: Tools > Cosmonarchy > Check CRIG commands lists the lines that the game skips, the lines of MOD-120 and the values that
  the Classic triggers page marks, in one list. The dialog shows at most 30 lines.
- MOD-44: A line that the game skips is a line whose first word has a `_` and is one letter off a command's name. Turned-off Comments are left out.
- MOD-45: Values are checked loosely, because the game reads them loosely (the mod's maps were used to decide what to mark). Only these are marked: a location that the
  map does not have, a unit id that is no unit, an order id that is no order, a value that is not true or false, a flag that is not 0 or 1, a `$name` that no command of the map makes, the problems of MOD-126,
  and a word of an enum argument that is not one of its words (MOD-99). Numbers can be hexadecimal (`0x1`). A `$name` is also checked in a
  recolor's stops, in a word, and in the rest of a line that the game reads as numbers (`var x = $y`); a condition after `wait_until`, `exit_if` and the
  like has the checks of a condition (`crigRestProblem`). A variable's name has letters, digits, `_`, `.` and `*`.
- MOD-46: A line that starts with a capital letter is a note, and its values are not marked.
- MOD-120: After the first command of a Comment, the game takes each line as a command, unless it starts with `#`. Marked (`crigCommentProblems`): a line there
  whose first word is no command, a line there that starts with a capital letter and is a command (the game runs it), and a line with no word (`---`)
  that has commands after it (the game stops there). A `#lua` Comment is not checked. These lines are not part of the question before a save (MOD-47).
- MOD-99: The commands and their arguments come from Cosmonarchy-GPTP's development branch (`cmbw_crigs.inc`), and the words of
  each enum argument from its enum there (`cmbw_crig_words.inc`, snake_case; the game also takes the names as written, any case,
  and numbers). `cmbw_rules.inc` has the mod's colors, ready sounds and units with no range from height from the same code. All are
  made again for each release (`tools/release.py check`), which also warns when code that StarDraft follows by hand changed. A value that the mod reads as a number (a number, a
  quota, an amount, a time, true or false, a unit, a player, a color, an order) takes a variable and lists the map's variables as `$name`
  (`crigTakesVariable`; the names that its `var`, `format`, `bank_link_var`, `campaign_link_var` and `show_button` lines, and `var` conditions with `===`, make). In a time it means seconds.
- MOD-126: A variable has a number or a text (`CrigMapInfo::variableType`: what the map's commands give it; not known when they give it both). A value that is
  a number lists the variables with a number, a text the ones with a text, `var` and `format` each. The variable that `var`, `format`,
  `print_var`, `bank_link_var` and `campaign_link_var` name (`crigNamesVariable`; no `$`) shows as `variable` and is picked from all of the map's. A name typed in the
  list's search that the map does not have is its last row, New variable "name", which adds it (`crigVariableName`: a space is `_`); not for `print_var`, which makes none
  (test: `cmbw-crig-varname`). A typed name of a variable, a bank, a timer, a HUD or a button is one word: a space in it is `_`. `var`, `timer`, `bank_link_var` and `campaign_link_var`
  have the rest of the line as one value: a number, a text in quotes, a variable, `random` and two numbers, or a calculation with `+ - * / %` and
  parentheses; for `timer` a time, a variable, or `random` and two times. `50%` in a calculation is 0.5. A
  calculation can have values of the game (`[player_minerals 1]`, `[elapsed_time]`; `crigGetters`, made from the mod's code), which the
  values' lists show; a player's asks for the player. The final value of `unit_vital_stat`, `unit_kills`, `set_unit_vital_stat` and
  `set_unit_kills` is a calculation for each unit, and only it takes the values of a unit (`[unit_max_health]`). `var` and `timer` have their operation as a list, and no value after `toggle`, `unset`, `floor`, `ceil`, `round` and `trunc`.
  Marked: a value that the game cannot read, a text where a number must be and the other way round, a text compared with other than
  `==` and `!=`, a `format` whose text needs more values than it has, and a
  percent alone as hit points, shields or energy (`= 100%` is 1 point; it was a share of the maximum before).
  An operator that is picked for a quota (`>= 3`) stays when Esc closes the number after it. Test: `cmbw-crig-operator-kept`.
- MOD-140: In a command's details, a calculation (the value of `var`, `bank_link_var` and `campaign_link_var`, the values of `format`, the final value of the unit commands
  of MOD-126) is a chip for each operand, operator and comparison, with its parentheses as text (`crigParts`). An operand's list has the values of the game,
  the variables, a typed value, "Add parentheses" (`($n + 1)`) and Remove (its operator goes too, and the parentheses that have only it); the button after the last chip adds an operand. An operand that is a
  calculation itself gets parentheses. A long calculation takes more lines, as many as the width of the details needs (`crigPartLines`); the add button is always there. `random`, a time, and a value that is no calculation stay one chip. A typed text without quotes
  gets them (`crigTypedValue`): in a calculation when the game cannot read it as a value, in a text when it has more than one word.
  Marked too (from the code of the mod's 0.12.0-dev.1): a `{:...}` of a `format` that does not fit its value (a number has only `f` and `.2f`, a text a width, a side and a precision), a division by 0, a number of
  2147483648 or more, a calculation or a value of the game in a value that takes none, also after it (`print "a" + $n`, `wait $n * 2`: the game reads only the first part), an operation with no value,
  a variable or timer name with an operator and a value in it (`var x=5`), and a whole number with a minus (`random -5 5`: the game skips the sign, but not that of a variable). Test: `cmbw_test --crigs`, `cmbw-crig-parts`.
- MOD-47: Before a save of a Cosmonarchy map, the lines that the game skips ask "Save anyway" or "Cancel". The value problems are not part of this question.

### Establishing shot and recolor

- MOD-48: The establishing shot is `rez\est.txt` in the map: pages with a picture (BACKGROUND, an 8-bit PCX of 1920 x 1080), text at a
  place, a display time, and a fade time. Map properties has its editor, only for a Cosmonarchy map. Each change is one undo step.
  The text is edited in the game text editor and saved with the color codes' control characters, never as a typed-out `<04>`; a text that
  has typed-out codes opens with them as codes. The preview shows the text in the colors of MOD-105.
- MOD-105: The game draws a page's text with indexes into the palette of the page's picture, so the game's own text colors are other colors
  on each picture. Each change of the shot gives each page a FONTCOLOR file in the map, made for the picture that it shows (`est\est2.pcx`
  has `est\est2_font.pcx`: 192 x 1, the picture's nearest colors to the game's text colors), and takes the ones that no page has out of the
  map. A made file has a mark in its PCX header: any other FONTCOLOR file is the mapper's own and stays, also for the next pages that take
  it over with the same picture, and a file of the map that is not a made one is never replaced (the font gets another name). A page
  whose picture cannot be read keeps its font. Font files are not in the Picture list. Tests: `cmbw-est-colors`, `cmbw-est-own-font`, `cmbw_test`.
- MOD-106: On a Cosmonarchy map, the game text editors and previews have the mod's colors: in messages 1A is pale yellow (almost
  black in the game), 1C is light blue and 1D is a lighter gray-green (`game\tfontgam.pcx`), and the lobby's colors are those of
  `glue\dynamic\tfont.pcx`. The swatches have 1A only there.
- MOD-100: The pages are thumbnails at the left of the preview, each with its picture, its number and the first line of its text. A click
  shows a page, a drag (or Alt+Up and Alt+Down) moves it, and the x on the page under the mouse (or Delete) deletes it; the last page
  stays. In a narrow window the preview is smaller (640 to 320 px wide), so that the fields right of it show.
  Tests: `cmbw-est-pages`, `cmbw-est-page-move`, `cmbw-est-page-delete`.
- MOD-101: The page shown stays after a change of the shot, an undo and a redo; only Add page (the new page) and Delete page (the page
  before) go to another one. A moved page stays shown. Each open map has its own page. Test: `cmbw-est-page-kept`.
- MOD-102: A page without a BACKGROUND shows the picture of the page before it. When pages move or go, each page still shows the picture
  that it showed (but a page that showed none takes the picture of the page before it). A deleted page's picture goes from the map in the same undo step when no other page has it.
- MOD-103: The text's place is a grid of nine parts: the part under the mouse shows the text there in the preview, a click keeps it. A click
  on the text in the preview puts the keys in the page's text box; on a page without a picture, a click on the preview imports one.
- MOD-104: Right of the preview, as the other parts of Map properties (a label column and fields): the shown page's rows (Picture: a
  list of the map's PCX pictures, "Same as page n" and Import picture...; Text: the game text editor in the page; Text place; Display
  time: a list of times, or typed seconds) with Delete page on its heading, then All pages (Fade time, typed seconds too) with Delete
  establishing shot on its heading. The typed text goes into the map when its box loses the keys, and before another change, a Save, a Build, an Undo or a tab switch;
  the page waits with its reload while the box has them. Tests: `cmbw-est-text`, `cmbw-est-text-undo`.
- MOD-49: A page keeps the COMMENT lines and the tags that the editor does not know, as they are. The file is written with CR LF line ends.
- MOD-50: Import picture takes an 8-bit PCX as it is, and makes one of a PNG, JPG or BMP: 1920 x 1080 with 256 colors chosen by median
  cut. The picture keeps its shape, with black bars where it is not 16 : 9. Test: `media_test`.
- MOD-51: The recolor commands (`recolor`, `recolor_loop_add`) have 1 to 16 stops (dark to bright) of 5 numbers each (red, green, blue, gamma,
  saturation) and a time. The color math is the one of the mod's exe plugin: it works on each color's brightness, `(r + g + b) / 3`.
- MOD-52: A time that cannot be read is 0, and stops past 16 are not read (as the plugin does). A variable (`$name`) is 1 in the preview.
- MOD-53: Tools > Cosmonarchy > Recolor preview shows the recolor on the map while its window is open, or while Keep recolor preview is on.
  Its line is for a trigger's Comment.

### Terrain rules

- MOD-54: The isometric terrains of a Cosmonarchy map are the mod author's rules, `mapper_cm.isom`, built into the program as
  `src/mods/cmbw_mapper_rules.inc`. The release check fetches the newest file from Google Drive (`tools/plugins/cmbw/fetch_mapper_rules.py`);
  the `.inc` changes only when the file is newer.
- MOD-55: Program options > Plugins > Terrain rules override puts a `.isom` file over those rules. Its terrains replace the built-in
  terrains with the same id, and a new id is a new terrain. It applies to the maps that open after the setting.
  The file and its Browse show while the override is on; on with no file asks for one. Ramp and bridge mappings has the same.
- MOD-56: When the override is on, only its terrains stay: the mod author's rules are left out.
- MOD-57: When the Mod terrain mapper saves the file that is the override in use, the open mod maps load their terrain rules again. The map's
  tiles stay.
- MOD-58: A rules file does not apply to a tileset whose tile groups differ from those it was made for (a fingerprint of the groups). The file
  is little-endian, starts with `SDTR`, and has version 2 to 6.
- MOD-59: A mod terrain is a game border (its template: a stand-in terrain on a ground) with the mod's tiles in the template's rects. It gets 15
  ISOM values past the game's. The tiles come from the template first, then from the pieces (`IsomGrid::putPieces`), and a piece is
  accepted only next to a neighbor that the mod's maps show (`cmbw_neighbors.inc`).
- MOD-60: A rect with no piece stays a NULL tile (black). The program does not fill it with an approximate tile.
- MOD-61: A terrain is complete when every rect of its template has a piece with two tiles: the mod's own, or the game's own tiles of that rect (borrowed).
  A NULL half is a hole.
- MOD-62: Tools > Cosmonarchy > Mod terrain mapper edits the rules: the list of terrains, the example painted with the real brush, the target rect, a checklist of the
  template's rects, the tileset's tiles, Load and Save for `.isom` files. Closing with changes asks Save, Do not save or Cancel.
  Its texts are terse and technical (not STE100).
- MOD-71: The mapper's New terrain keeps the template picked. When the Border needs another border of this tileset with the same shapes (one at
  the Border's level), the rects pair with the picked border's by their shapes: the variants, the Template tiles, Rectangle match and Match by
  offset show the picked border's tiles. A template of another tileset with no border of its shapes here gets a stand-in on the Border
  itself when the Border is a game terrain with borders on it, so that the canvas puts no other ground between the Border and the terrain.
  When no border of the template's shapes is at the Border's level, the border of any level goes in: each of the game's templates can go on
  each Border, and the brush paints its shapes the same way there.
- MOD-139: Ash World's High Dirt on Dirt has the 8 rects for a cliff right beside Magma, as the other tilesets' High Dirt has them for Water. A
  template can leave such rects NULL (the ones where a third terrain always meets the border): the brush then keeps the ground between the two,
  and paints no black tile. In Ash World they do not count as missing rects.
- MOD-72: The rects beside a terrain show the Border's own inside tiles, on the canvas and on a map. The template's ground and the
  stand-in's walls do not show there. This is also true when the Border is a terrain of the rules, when the template is another
  tileset's, and when the Border is at another level than the template's ground (Duplicate with offset: Asphalt (Dirt) on High Dirt).
- MOD-74: A rect takes a piece that the rules have for that rect, on a map as on the mapper's canvas. Only a rect with no piece of its own
  takes another piece of the terrain, the one whose edges meet the tiles around it.
- MOD-75: The edge of two game terrains has the game's tiles (TER-46), never a tile of a mod terrain: only that terrain's brush paints it.
- MOD-131: What stands on a terrain (the game's or a mod's) stands on each terrain that has the same tile groups at its center and the same height (MOD-137): Higher Dirt
  (High Dirt) on High Dirt that is on Dirt, on Crushed Rock or on Jungle. The program finds these grounds from the tiles
  (`Editor::buildModTable`, `SameGround`); a rules file does not list them. They are used only where such a terrain lies already: on other
  terrain a terrain takes its own ground. A stroke that comes to another of the grounds goes on with it. The map's ISOM has the border as the
  one on the terrain's own ground, and the terrain around it says which ground it is when the map opens (`IsomGrid::findSavedTwins`), so a
  change of the rules file does not break a saved map.
  An edit of another terrain does not make such a ground either: beside a plateau, the program uses the ground that this plateau stood on
  before the edit (`IsomGrid::findLikes`), its own or another one. A patch of such a ground with no corner of its own comes back as the
  terrain's own ground after an undo or a reopen; its tiles are the same.
  High Crushed Rock goes level onto High Dirt that is on Crushed Rock. That High Dirt painted on High Crushed Rock goes down to its own ground, Crushed
  Rock, first (MOD-137). If the rules give two terrains of which each stands on the other, the painted one is the one on top. The program keeps such a level
  patch as a copy of its terrain (`IsomTerrainTable::levelCopy`), in memory only: it has the name, the tiles and the ISOM values of the
  terrain. A level patch that meets the terrain itself becomes one with it. A level patch that is dragged past the plateau's edge takes the
  plateau along. A map layer does
  not store which of the two it has: a ring of High Dirt with High Crushed Rock inside, both in one layer, is level there after the layer was hidden. A terrain painted on its own ground is not such a copy: Higher
  Dirt on Highest Dirt (Higher Dirt) goes down to its own level.
  On each of these grounds a terrain has the shape that it has on its own one, with the lowest row of its walls (`IsomGrid::gameWall`).
- MOD-135: The terrain around an edit of a mod's terrains goes down to the first ground that it has in common with the painted terrain, and up from
  there to the painted one, one border for each corner (`IsomGrid::giveWay`). Each terrain is on a ground that the rules file gives it
  (`IsomTerrainTable::stepsTo`), not on a terrain that only has the same center tiles. Where a border needs more room, the terrain goes farther along
  the same way. A place that was broken before the edit, and that the edit does not touch, stays as it is. Where pasted corners ask for borders
  that do not exist, the corners at the edge of the paste take what fits.
- MOD-137: No edit makes a border of a mod's terrain on a ground of another height than the terrain's own ground: the border's tiles are made for one step up
  or down. Flagstones (Crushed Rock) has a flat border, so in a plateau of High Dirt it goes down a cliff to Dirt and Crushed Rock first, as the
  game's own terrains do. A terrain's height is the elevation (VF4) that most of its center tiles have, the lower one where two have as many
  (`Editor::buildModTable`). Up to 0.9.10 the program made such borders: a map that has one opens with it, and the border keeps its ISOM values
  (`IsomTerrainTable::Extra::savedOnly`), also when the map is resized (`Editor::withSavedBorders`). An edit that touches it gives that patch of terrain the
  right border, all around it.
- MOD-138: The ground between a mod's terrain and a third terrain has room for both of its edges: Mud (Dirt) painted on Snow gets Dirt around it that is wide enough
  for the edge of the Mud and the edge of the Snow. A rect with the corners of all three is only right with a piece of the rules, or where the
  ground is the same terrain in the mod terrain's template (`IsomTerrainTable::templateRect`, `IsomGrid::rectTileable`). Else the repair moves the
  terrain apart. A fix for a rect that has no piece never takes the tiles of a rect beside it.
- MOD-141: Terrains with the same tile groups at their center and the same height, on grounds of one height, have one more entry in the Isometric list:
  High Dirt (Dynamic) for High Dirt (Dirt), High Dirt (Mud) and High Dirt (Jungle). The program finds these groups from the tiles
  (`IsomTerrainTable::joinedGroups`); a rules file does not list them. Each corner that High Dirt (Dynamic) paints becomes the terrain whose ground is beside
  it, else the one of the nearest corner (`Editor::resolveDynamic`), and the terrains of the group join there: one plateau, with a cliff foot for
  each ground. The map's ISOM has the borders and tiles that exist for the nearest of these terrains, and the plateau joins again when the map opens
  (`IsomGrid::findJoined`). High Dirt (Dynamic) is of the brush only: the map has High Dirt (Mud) there. Only (Dynamic) joins terrains. An edit
  beside a plateau that is already joined keeps it joined (`IsomGrid::joinedPlaces`), and so do a paste, a resize and a map layer (`IsomGrid::joinsIn`). All other painting is as without the groups. In a
  terrain mask, High Dirt (Dynamic) is each terrain of its group.
  The right-click menu of the Isometric list (and its View button) has Hide border variants (`gHideBorderVariants`, off by default, kept in the
  settings) when the tileset has such groups. On: the list hides High Dirt (Dirt), High Dirt (Mud) and High Dirt (Jungle), and High Dirt (Dynamic) has the
  name High Dirt. The picked terrains and the terrains in the mask that it hides become High Dirt. Rectangle's terrain list always has each terrain.
  In Isometric, the pipette (Alt+click) and Ctrl+click on the map take High Dirt (Dynamic) for each terrain of the group, with the option on or off.
  A stroke of (Dynamic) is fitted as if all grounds of the group were the lowest one (`IsomGrid::applyOnOneGround`): the plateau has the shape that High
  Dirt (Dirt) has on Dirt, and the ground outside it does not change, except for the step below. A group has only terrains whose ground stands on that lowest one, over one or
  more others. Where something near the stroke has no place on the lowest ground, the stroke is fitted as a paste is.
  Where the edge between two grounds comes to the cliff, the tiles that have only ground there are those of the grounds' own border
  (`IsomGrid::putGroundEdges`), so the edge has no straight cut. Where the edge runs along the cliff, the ground at the cliff's foot grows by one
  corner at most three corners from the cliff (`IsomGrid::easeGroundEdges`), as a cliff piece has one ground.
- MOD-142: Check map warns on a Cosmonarchy map that has start locations of Players 9 to 12, and lists these players (`Editor::startLocationsPastPlayer8`).
  The mod's version of 2026-12-31 stops when a multiplayer lobby is made with such a map; versions before it do not. The warning comes only when the
  map has no other problem, and changes nothing. A StarCraft map has no such warning. Tests: `cmbw-check-starts`, `map-check-starts`, editor_test.
- MOD-136: A terrain whose template is another tileset's needs only that tileset's tile groups (`Tileset::loadGroups`, CV5): the program does not
  read that tileset's pictures or terrain rules when a map opens.
- MOD-132: New variants during a stroke (TER-22) take only whole pieces of the terrain's own set, also for a terrain whose template is another
  tileset's.
- MOD-133: The detailed tiles (TER-15) of a mod terrain are those after the first empty megatile of the mod's own tile group, and the variants
  whose number in the rules file is past the first of them (`Tileset::detailedPieces`). They come with the chance of Detailed tiles; at 0
  percent there are none. A piece with both halves in one tile group says nothing about this. For a rect with no detailed piece, the first two
  variants come 4 times as often as each other one.
- MOD-134: In the mapper, Mark as detailed and Mark as common (the right-click menus of Template tiles and the canvas) say whether a variant is a
  detailed tile. The mark is for the variant's two tiles and goes before MOD-133. With Matched on, a detailed variant has a D. The rules file has a
  mark only where the tile group says something else, and is version 6 then (`ModTerrain::detailedMarks`).
- MOD-107: In the mapper, each template tile keeps the mod tile that was clicked for it, also when a rect repeats its tiles (several variants with the
  same two tiles). The variant number is part of the piece (`TerrainPiece`), so each edit (NULL, clear, Make Unique, Shift tiles, Duplicate with
  offset, undo, a save) changes only the tiles it is for.
- MOD-108: In the mapper, Ctrl+click (or a double-click) on a mod tile matches only the template tiles selected. Edit > Fill rect, variants
  and mirror (Ctrl+Shift+click for one match) also fills the rect: its other half, its variants, the inside's other tiles, and the mirrored
  rect. Edit > Fill on Ctrl+click does that for each Ctrl+click; it is off at first. A fill never changes a tile that the user matched; it
  changes the tiles that an earlier fill put in the same rect, and in its mirrored rect while no tile there is the user's. One undo takes back
  the match and its fill. The file's format is the same.
- MOD-117: In the mapper, with Tile pair on, a selected block of whole rects (the left tile over the right one) goes on a packed set of the mod
  (the two side by side) as such: each rect a row, each variant two tiles. The frame under the mouse shows it. Ctrl+click in Template tiles puts
  selected pairs of Mod tiles in the same way.
- MOD-109: The fill takes another terrain's arrangement when that terrain is made from the same game border, in any tileset of the file, and
  its tiles a step away show the same art.
  Else it takes the arrangement that the terrain's matched rects show, exactly, else it reads one from the mod's tiles around the one
  clicked (`tilejoin::layoutAt`). No repeat length is the usual one: each mod terrain can repeat its tiles after a different number of them.
- MOD-110: The suggestions are made in the background, the window stays free; Accept takes the ones shown. When another terrain made from the
  same game border shows the same art a step away, its tiles there are the suggestions, and they are clear. Accept all takes those, and the
  other clear ones with at least the match picked beside it; at 0% it takes every suggestion.
- MOD-111: In the mapper, an eye button beside the tileset opens a menu of the overlays: Matched, Suggested, Unmapped, Other terrains, Height,
  Walkability (red: only one of the template tile and the mod tile is walkable there), then the terrain canvas's Unjoined edges and Rect frames. A row under the mouse lights up and shows its overlay at once, a click turns it on or off,
  and the menu stays open. The View menu has the same ones. Unjoined edges (on at first) marks the canvas's edges where the terrain meets the
  ground with no transition (orange bars). There are no bars while the canvas is made again after a match.
- MOD-112: In the mapper, while Ctrl is down over a mod tile, Template tiles and the canvas show what a click there would put in (with Shift, or
  Fill on Ctrl+click: the fill too), exactly. Nothing changes until the click.
- MOD-113: In the mapper, Ctrl+Enter accepts the selected tiles' suggestions and fills from them, Shift+1 to 6 the same with a choice. The next
  tile with a suggestion and no match is selected then.
- MOD-114: In the mapper, F8 and Shift+F8 go through the rects with unjoined edges, the one that explains the most of them first, then the
  rects whose mod tiles are at another height than the Border asks for (not for walls and cliffs: their sets can have heights of their own).
  The pane beside the counts says how many there are. When the terrain and its ground look too alike to tell, F8 says so.
- MOD-115: In the mapper, Ctrl+C copies the mapping as text, a line a template tile (`108.0<tab>3267.2`, `-` for none): the selected block's, else
  all. Ctrl+V puts such lines in (tab, spaces, comma or semicolon between), one undo step; it skips and counts the lines that are no tile of the
  template or whose mod tile has no picture.
- MOD-116: In the mapper, Mirror (the inspector pane's button, the right-click menus of Template tiles and Mod tiles, Ctrl+Shift+Enter) matches each
  selected tile (its match, else its suggestion; in Mod tiles the tile clicked) and the same variant's other half in the mirrored rect. It never
  changes a matched tile there, and one undo takes both back. The mouse on the button shows the result.
- MOD-118: In the mapper, Terrain > Unmapped sets (Ctrl+U) lists the mod's edge sets that no terrain of the file uses: the tile groups, the
  height and the two terrains whose colours they mix. A pick goes to the set. The terrains are found by colour, so a name can be a
  similar terrain's.
- MOD-119: In the mapper, a click in Go to group selects its text. Enter after a number gives the keys back to the
  mapper; after a name, Enter again finds the next tile group of that name. Mod tiles then stays there while
  unmatched template tiles are clicked, until Tab or an accept goes to the next suggestion.
- MOD-73: A question of the mapper (Rename) opens over the mapper's window, and the mapper has the focus after it.
- MOD-64: The tile groups that the mod adds have terrains learned from the mod's maps (`cmbw_isom.inc`), so that the Tiles list's terrain filter and the terrain checks know them.
- MOD-65: A Cosmonarchy tab has the mod's brushes as stamps named `Cosmonarchy_<folder>_<name>`, from the SCMDraft brush files in the StarCraft folder. They are the mod's, not the user's: they have no file of their own, and are read once for each tileset.
- MOD-66: Tools > Cosmonarchy > Repair ISOM makes the map's ISOM again from its tiles. It is one undo step, and the tiles stay.
- MOD-67: Tools > Cosmonarchy > Ramp and bridge mapper edits the mod's ramps and bridges (`.scpass`). It is hidden in public builds (`STARDRAFT_PUBLIC_BUILD`) until it is reviewed.
  The mod's passages are in use only while a Cosmonarchy tab is active.

### Classic pages on a mod map

- MOD-68: The Classic triggers page of a Cosmonarchy map has no Upgrades tab. Unit ids above 232 are units when the mod's table names them.
- MOD-69: The Files workspace names its sound section "Cosmonarchy BW and game sounds".
- MOD-70: The Players page of a Cosmonarchy map has the game's races, Askosi and Bloodsummon (races 69 and 70, which the mod's lobby
  and AI read). With one of these two (or 71, Kogri, typed) on a human player, the page warns that a Scenario game cannot start: that game type takes the
  map's races, and the mod's custom game menu goes on only with Zerg, Terran or Protoss. The CRIG action Set race can set them in the game.
  Test: `cmbw-players-askosi`. The mod's
  player colors have names (`colorNames`): a map's COLR byte is the row of the mod's `game\tunit.pcx`.

### Data of a mod map

- MOD-121: A Cosmonarchy map has the Data workspace (`Data` in the rail, second as in an EUD project; `Map data` follows it). Its tabs are Units, Weapons and Flingy, with all
  the entries of the mod's own tables, also the units above 227. The form has only the fields that the mod's CRIG command `table_edit`
  can change. The map's own settings page is `Map data` there (MOD-11). A weapon's Label is a line of the mod's `rez\stat.txt` (its
  `stat_txt.tbl` is an old copy). References leaves out the unit numbers that have no unit. Tests: `cmbw-data-edit`, `cmbw-data-labels`.
- MOD-122: The changes are `table_edit` lines in one trigger: the first of the map, for All players, with the condition Always and one Comment
  that starts with the line `# StarDraft data changes: ...`. That trigger is where the map keeps them: a map that opens reads them from it, and no
  other part of the file changes. With no change left, the trigger is removed. Lines in it that the program does not know stay.
- MOD-123: Each edit is one undo step of the map. The trigger can also be changed on the Classic triggers page; Data then shows the new values.
  Each tab keeps its own steps for Data's Undo, and the data of a tab's map goes when another tab shows.
- MOD-124: A field's stock value is the mod's value, or the map's own setting (UNIx) where it has one, because the game reads those first.
- MOD-125: Units that are placed on the map get the new hit points and shields: `set_unit_vital_stat` lines after a line that lets them run only
  once in a game (a trigger for All players runs once for each player).
- MOD-127: A unit has the value Sprite on the Units tab, a sprite of the mod. It is not in the mod's `units.datex`: its stock value is the sprite
  of the unit's flingy, and a change is a `unit_sprite * <units> sprite_id <sprite>` line in the same trigger. The game gives that sprite's image
  to all units of the type, also the units that were on the map before the trigger, and leaves other types with the same flingy alone.
- MOD-128: The map view, the palette and the pictures show a unit with its changed Sprite, from the map's own trigger, so undo and a second open map
  are right. The selection circle and the turret stay, as in the game. A Sprite change on the Flingy tab is not shown on the map: the units on
  the map keep the sprite that they started with, also when their type has a changed Sprite. Tests: `cmbw_test` (data changes, sprites of a map), `cmbw-data-sprite`.
- MOD-129: The pencil beside a unit's name on the Units tab changes the name, for each unit of the mod (Map data has only the first 228). A change is a
  `set_player_unit_name * <unit> "<name>"` line in the same trigger, one for each unit. A name is one line, and quotation marks in it become
  apostrophes, because the command has no way to write them. An empty name, or the name that the unit has without
  the line (Map data's, else the mod's), removes the line, and Reset to game values too. The palette,
  the lists and the pickers show the new name, also when Map data has another one, because the game does. The text
  of the classic triggers reads the old name and the new one. The game shows it for the units of the
  players; the texts of a unit type (a button's tooltip) stay. A weapon has no such command: its Label selects one of the mod's texts. Tests: `cmbw_test`
  (data changes), `cmbw-data-rename`.
- MOD-130: A unit whose image has no picture (`grp` is empty in the mod's data) shows a box in the player's color with a question mark, on the map
  and in the pictures of the palette and the lists (`UnitSprites::kNoPicture`). The game shows nothing there.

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
- `include/stardraft/mods/cmbw_table_edit.h`, `src/mods/cmbw_table_edit.cpp`: the data changes of a map (`table_edit` lines and their trigger). `apps/editor/core/data_map.inc`: the Data workspace on them.
- `src/sqlite_table.h`, `src/sqlite_table.cpp`: the reader of SQLite files (`game.db`).
- `src/mods/cmbw_recolor.cpp`: the recolor CRIGs. `src/mods/cmbw_registry.cpp`: Crown Launcher's registry entry.
- `include/stardraft/mods/terrain_rules.h`, `src/mods/terrain_rules.cpp`: the `.isom` rules file.
- `include/stardraft/mods/tile_match.h`, `src/mods/tile_match.cpp`: suggestions for the Mod terrain mapper.
- `include/stardraft/mods/tile_sets.h`, `src/mods/tile_sets.cpp`: the mod's edge sets that no terrain has, for the Mod terrain mapper.
- `include/stardraft/mods/tile_join.h`, `src/mods/tile_join.cpp`: its fill and the unjoined edges.
- `src/mods/*.inc`: generated tables (`cmbw_mapper_rules`, `cmbw_isom`, `cmbw_isom_pieces`, `cmbw_neighbors`, `cmbw_unit_tiers`, `cmbw_crigs`, `cmbw_rules`, ...) and hand-written ones (`cmbw_crig_docs`).
- `apps/editor/core/cmbw.inc`: install, detection, Reopen as, settings, game data, Tools > Cosmonarchy commands.
- `apps/editor/core/views_isom_rules.inc`, `views_isom_rules_parts.inc`, `views_isom_rules_build.inc`, `views_isom_rules_match.inc`, `views_isom_rules_paint.inc`, `views_isom_rules_input.inc`, `eye_check.inc` (Mod terrain mapper), `views_crigs.inc` (CRIG editor), `views_passages.inc`, `views_est.inc`, `views_recolor.inc`.
- `tools/plugins/cmbw/`: the probes that make the learned tables (`-Dcmbw_probes=ON`), `cmbw_update.py`, `fetch_mapper_rules.py`, `cmbw_test`.
- `docs/dev/cmbw-update.md` (a mod update, a new terrain row), `docs/dev/cmbw-resource-areas.md` (on hold).
- Not part of this area: `apps/editor/core/map_mod_mark.inc` is the mark for the modifier keys (Shift, Ctrl, Alt) next to the mouse, not mod support.

## Tests

- `tools/plugins/cmbw/tests/cmbw_test.cpp` (`cmbw_test <install> <Cosmonarchy map> <scratch dir> [Remastered install]`): the mod author's rules give terrains,
  recolor lines and math, the learned terrains, the brush on a Cosmonarchy map, an Askosi player saved and opened again, CRIG word lists. `cmbw_test --crigs` has only the checks of the CRIG values and lines and of the data changes, with no game data.
- `tools/terrain_sim.py --exe <terrain_sim> --mod <install>`: the terrain fitting against the rules file (MOD-135, TER-I1): each terrain painted onto each other one, the heights at each border (MOD-137), places where three terrains meet (MOD-138), maps with the
  borders of 0.9.10 and earlier, random edits, and saved cases. Run it after a change of the settle, the repair or the rules.
- Snapshot cases (`tools/sdl_snapshots.py`, need `--cmbwmap`): `cmbw-players-askosi`, `cmbw-solid-brush`, `cmbw-rect-variants`,
  `cmbw-terrain-mapper-new`, `cmbw-terrain-mapper-detailed`, `cmbw-terrain-mapper-fill`, `cmbw-terrain-mapper-repeat-mixed`, `cmbw-terrain-mapper-repeat-mixed-new`, `cmbw-terrain-mapper-fill-clicks`, `cmbw-terrain-mapper-file`, `cmbw-terrain-mapper-copy`, `cmbw-terrain-mapper-copy-mod`, `cmbw-terrain-mapper-stand-in`, `cmbw-terrain-mapper-any-level`, `cmbw-terrain-mapper-ash-cliff`, `cmbw-options-plugins`, `cmbw-start-card`, `cmbw-file-menu`, `cmbw-reopen-starcraft`,
  `cmbw-crig-words`, `cmbw-crig-quickadd`, `cmbw-crig-comment-condition`, `cmbw-crig-parts`.
- The probes in `tools/plugins/cmbw/probes/` are research tools, not tests, except those that `docs/dev/cmbw-update.md` names for a mod update.

## Open questions

- MOD-22 gives the rule as `docs/dev/cmbw-resource-areas.md` and `src/pathing.cpp` state it (owner 11 is Player 12; the area limit is `kAreaLimit`). Its details were read only in part.
