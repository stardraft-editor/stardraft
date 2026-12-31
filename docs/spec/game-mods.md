# Game mods

Status: current (master, December 2026), in every build since 0.9.9 (`gameMods()`). Experimental: mods made here were run in the game on one computer only.

## Purpose and users

A game mod is a folder of files that take the place of the files of StarCraft: Remastered. A mod loader starts the game
with the folder. This area covers how StarDraft makes, opens, edits, starts and exports such a folder, and how it edits maps that
are made for a mod. Cosmonarchy BW, a mod of the 1.16.1 game, is another area (mods.md).

Users: modders (STRATEGY.md, STR-3).

### Workflows

The pages of a mod follow the work that modders do. A new command goes to the workflow that it belongs to, and each workflow starts at the Overview (SCR-358).

1. Start a mod: a new one, or a copy of another one, and see what it changes (New mod, the list on the Overview).
2. Make a campaign: replace or add maps, intros, choices, saved values, the order of the missions and the menu, then play it (card Campaign).
3. Make a new unit: from a unit of the game, with a name, a weapon, graphics and a building that makes it, then place it in a map (card Units, New unit: SCR-382).
4. Change the balance: the values of units, weapons and upgrades (card Units).
5. Make abilities: technologies, unit effects, auras and the buttons that use them (card Abilities).
6. Change the look and the sound: screens, images, icons, colors, sounds, portraits and texts (cards Look, and Sounds and texts).
7. Change the computer players: AI scripts, and the missions that use them (card Computer players).
8. Set the rules of the game, then test and share: Game settings, Start mod, Play map, Build program and Export mod.

## Behavior

### The folder

- SCR-1: A mod is the folder that the mod loader Samase takes (`samase.exe <folder>`). Its files are at the game's own paths
  (`arr\units.dat`, `rez\stat_txt.json`, `scripts\iscript.bin`, ...). What is known of the loader, and from where, is in
  `docs/dev/research-game-mods.md`.
- SCR-2: StarDraft writes no file that the user did not change, but for the extended set (SCR-32). Its own files in the folder are
  `.stardraft\aiscripts.json` (SCR-40), `.stardraft\values.json` (SCR-321), `.stardraft\maps.json` (SCR-60), `.stardraft\mod.json` (SCR-386), `.stardraft\iscript.txt` (SCR-74), `.stardraft\iscript-<number>.draft.txt` (SCR-97), `.stardraft\screens.json` (SCR-286) and `.stardraft\old` (SCR-70, SCR-71, SCR-74, SCR-195, SCR-294),
  which do not go into the export.
- SCR-3: A folder is a mod when it has one of the folders at the top of the game's paths, or `samase` or `firegraft`, in any case of
  letters (`GameMod::isMod`). A folder with a `project.stardraft` or a `.eds` file is a project and not a mod.
- SCR-386: A mod has a name of its own, which the title of the Mod page changes. It is in `.stardraft\mod.json`, so the folder keeps its name. The tabs, the window's title and Build program use it. Without one, or with an empty one, the folder's name is the mod's name. A name
  cannot have a character that a file name cannot have. The name has no undo step.
- SCR-4: A new mod needs an empty folder or a folder that is not there yet. It gets the extended set (SCR-31) at once, with the game's values.

### The .dat files

- SCR-5: A table of a mod has the game's values, and then the values of the mod's `arr\<name>.dat` when the mod has that file. The file is
  found in any case of letters, and a save keeps its name.
- SCR-6: A file in the game's own format has the size of the game's file. A save writes the whole file in that format. All bytes
  that no edit changed stay.
- SCR-7: A file that is in neither format (SCR-6, SCR-19), or a damaged one, does not open: its tab says why. Nothing writes that
  file.
- SCR-8: A file with no changed bytes is not written. A classic table with the game's values gets no file, and a file that an edit made goes when
  its last edit goes. A file that the mod had stays, also with the game's values.
- SCR-9: When another program changed the file after StarDraft read it, the save writes nothing and a box says why, as
  for each save that fails.

### The extended format

- SCR-19: A file that starts with `Dat+` is in Samase's extended format (`DatTable::setExtended`). Its arrays can be in any order, each
  with values of 8, 16 or 32 bits. An edit changes only the bytes of its value: the version, the lists, the requirements and the
  fields that StarDraft does not know stay. `sfxdata.dat` has no such format.
- SCR-20: The form and the Table view show the classic fields and the extended fields that have one value for each entry (the sections
  Extended and AI). They do not show the places of lists and requirements, because a wrong place breaks the file.
- SCR-21: The game's value of a classic field is the game's file's. The extended fields and entries have none: a change is marked against,
  and Reset goes back to, the value when the file opened.
- SCR-22: An entry that the game does not have shows the text of its Label, else "Extra entry". The entries that stand for "none" (units
  228 to 260, weapon 130, upgrade 61, technology 44) are not in the list of entries. A field that points at one shows "None", and the dropdowns
  leave them out but for the first. A unit's picture in the lists is its Command Icon.
- SCR-23: A field can point at each entry that the mod's own files have, also above the game's count. An Iscript ID can be
  up to the highest one of the mod's scripts.
- SCR-24: Duplicate as new entry, in an entry's menu, adds a copy of the entry at the end of the file and opens it. It is one undo step.
  A copy has the same lists. An extended file
  without the reserved entries (SCR-22) takes no new entry, because it would be a reserved one: the box says so. The item is
  gray for portdata. Sounds: SCR-172.
- SCR-394: Remove entry, in the menu of an entry that the game does not have, takes the entry out of the file (`DatTable::removeLast`). It is one undo step. Only the last entry of the list goes, because values
  point at the entries by number, and only when no field, requirement, button or mission of the mod uses it. A box says what stops it: the entries that use it, and the missions only when no entry does (most missions use it through one). The scripts of images are not searched. The name of a removed unit stays in the strings.
- SCR-382: New unit (the Overview, the menu of a unit in the list, File > Mod) makes a unit from another one (Based on), with a name, graphics and the place where it is made (`dataMakeUnit`). Without a name it has the name of the other unit.
  It gets its own copy of the ground and the air weapon, so that a change of them does not change the other unit. A turret (Subunit 1) and its weapon stay shared, and the status bar says so. One Undo takes all of it back. The graphics are a file for Import graphics (SCR-377), which comes after the unit and is an undo step of its own.
- SCR-383: Made at lists the button sets that make units, first the ones that make the unit in Based on. The new unit gets a button in the first free place of the set, with the tooltip of the like button, the new name and a hotkey that no other button of the set has. A full set that makes the unit in Based on
  shows with "(no free place)" and cannot be used. A unit from another kind of building gets the requirements of a unit that is made there. None makes no button.
- SCR-32: When the mod does not have the whole extended set (SCR-31), the first new entry makes it. A question comes first when the mod has a `.dat` file of the set. The mod's classic
  values stay. The game's values fill the files that the mod does not have. The extended fields, the requirements and the button
  sets get the default values of Tatti 3, which act as the game does. This change has no Undo, and it clears the undo steps before it. The requirements
  and buttons of a `.fgp` file that counts (SCR-107) go into the new files, and the `.fgp` file stays. When a file cannot be
  written, all files go back to what they were, and the undo steps stay.
- SCR-56: The requirements of a mod's units, upgrades, tech data and orders are in the same `.dat` files, in the extended format (`DatTable::requirementLists`). The
  form has them in its Requirements section, as in a project (data-editor.md), without the bar of used memory: a kind's lists can take 65,535 words.
  A list can also have the two steps that only Samase has: Must have fewer than (a unit and a number) and The tech is not researched. Default is
  Samase's default list, which is the game's but for the orders 36 and 102. A new entry has the list of its original. A file that changes in another way keeps its lists byte for byte.
  A list with an end between its steps and no level step before that end is refused: the game would stop reading there.
- SCR-57: The Buttons tab of a mod has the button sets of `arr\buttons.dat` (`ButtonSets::setModFile`). A unit's field Button Set says which set it has, and several units
  can have one. A set has the name of its first unit, with the count of the others (Terran Marine +3), else the button that opens it, else the state that
  the game shows it in. References lists the units and the buttons that use the set. Duplicate as new entry adds a set. The conditions are the game's and the four that Samase
  adds (The upgrade is at its maximum level, and at level 1, 2 or 3 or more). Show another button set takes a unit's number in the file and goes to that unit's set.
  A set can have 255 buttons. When a save of `buttons.dat` fails, the next change tries it again.
- SCR-58: A mod with classic files shows the default requirements and button sets. The first change to them makes the extended set, as SCR-32. With
  No, the change is not made. With a `.fgp` file that counts, the requirements are from it, and the Buttons tab shows a message in place of the buttons until the extended set is there.
- SCR-59: A button's tooltip in a mod is one of its strings (SCR-62): another one can be picked, and its text can be changed, for each button that has it.

### Game text

- SCR-62: The Strings tab of a mod has the text of its `rez\stat_txt.json`, or of `locales\enUS\Assets\rez\stat_txt.json` when the mod has that one only
  (`StatTxt::loadMod`), or of the selected language (SCR-243). The game merges the file with its own, by key: the game's entries come first, with the mod's texts, then the entries that only the
  mod has. The number of a string is its place in that list, from 1. With no file, the texts are the game's (English).
- SCR-63: The first change makes the file, with all of the game's entries, because the plugins aice and mtl count the entries of the file. A change writes
  only its own value, and a new entry goes to the end: the rest of the file stays byte for byte. Without the change (Undo, Reset), a file that StarDraft made goes.
- SCR-64: A string has no size limit in a mod. Its second and third part (a unit's subtitle and editor group) stay.
- SCR-65: Rename on a unit changes the string that the game finds by the unit's number (`FIRST_UNIT_STRING-<number>`). Duplicate as new entry on a unit makes
  that string for the new unit, with the name of the unit that it copies (a mod that has the string keeps its text). Rename makes it when a unit has none.
- SCR-66: Duplicate as new entry on a string adds one at the end (`MOD_STRING-<number>`), for a label or a tooltip.
- SCR-67: A mod with a `rez\stat_txt.xml` has its texts in that file: the loader takes it before a `stat_txt.json` beside it (by its author; each language's folder too), and that `.json` stays as it is.
  It is a list of `<string>` with an `<id>` and a `<value>`. The game has one in each language, with the entries of its `.json` in the same order. An id has `_1` where the key has `-1`, control characters are in the
  file as they are, and a unit's subtitle and group are not there: they are the game's. A change writes only its own value into the `.xml` (`StatTxt::intoXml`), and a new entry goes to the end. A file that is not UTF-8 is read
  as Korean or Western European, and is UTF-8 after the first change. A text file that StarDraft cannot read in full stays as it is: the Strings tab says why, and Rename and the tooltips do not change it.
- SCR-68: The form of an image in a mod has a Graphics section with the image's art in the three sizes: HD (`anim\main_NNN.anim`), HD2 (`HD2\anim\main_NNN.anim`)
  and SD (its entry in `SD\mainSD.anim`; not for a new image). It says whether the art is the mod's or the game's, and shows each frame of each layer.
- SCR-69: Export > PNG pictures writes each frame of each layer as a PNG file (`<layer>_<frame>.png`, the names of Animosity) into a new folder. Import > PNG pictures takes a folder with such files:
  only the pictures that are there change. Import > GRP file takes a `.grp` file of the 1.16.1 game: its player colors become the layer Player color. Copy from HD makes the shown
  size from the mod's HD art.
- SCR-70: A change writes the shown size, and HD and HD2 together (SCR-375). The mod's art before it goes to `.stardraft\old`, and Previous version puts it back (again: the newer one). Reset puts the game's art
  back; a file with only the game's art goes. The other images of `mainSD.anim` stay as they are, byte for byte.
- SCR-71: The menu beside a button's Icon has the command icons of the mod: Replace icon, New icon, Export icon and Reset icon, with one PNG picture for the three sizes of
  `unit\cmdicons\cmdicons.dds.grp`. The mod's icon before a change goes to `.stardraft\old`. The lists of icons have the new ones, and the pictures in the Data workspace are the mod's.
- SCR-106: The Icons tab has every command icon, in a list and in a grid. The open one has Replace, Export, New icon and Reset, and References has the entries and button
  sets that show it. A dot marks a picture of the mod. Duplicate as new entry copies an icon. The changes have no undo step: SCR-71's old copies are the way back. The tab needs StarCraft: Remastered.
- SCR-370: Export > Sprite sheet writes one PNG picture for each layer into a new folder: all frames in cells of the image's size, 17 in a row when the image turns (Gfx Turns). The file's name has the image,
  the size, the layer and the grid (`image 239 HD diffuse 17x14.png`), so that the import finds them. Export > GRP file writes the shown size as a `.grp` file of the 1.16.1 game, in the colors of the units, with the player colors.
- SCR-371: Import > Sprite sheet, or a picture dropped on the window, opens a dialog with the sheet and its cells (`views_art_sheet.inc`). The grid comes from the file's name, else from the size and the number of the image's frames,
  else from the empty lines between the pictures (`guessGrid`), also with an edge and gaps. Columns and rows set the cell size, or the cell size sets how many there are: what the user typed last. The wheel over a number changes it.
  Empty cells at the end are no frames. The selected cell (a click, Left and Right, the wheel) shows large over the same frame of the art of now, with the middle of the image. When the image has more frames than the sheet, the sheet's frames come again up to that number (`repeatFrames`:
  whole sets of 17 directions for an image that turns), so that its animation script always finds the frame that it shows.
- SCR-372: All layers takes the sheets of the other layers beside the file, by their names. Remove background color is there for a sheet with no see-through pixel: the color of its first pixel goes.
  All sizes makes HD, HD2 and SD from the sheet (SD not for a new image). Keep other layers leaves the layers that the sheet does not have; it is on when the frames have the same size and number, and always when the sheet has no Colors.
- SCR-373: When a sheet gives an image another size or more frames, or the image is new, the import also writes `unit\custom\image_NNN.grp`, adds its name to `arr\images.tbl` and sets the image's GRP File, as one change for Undo: the game takes the size, the number of frames and the place for clicks from that file.
  A `.grp` has up to 256 x 256 pixels in SD size.
- SCR-374: On the Icons tab, Export sheet writes all command icons as one PNG picture, and Import sheet takes one with the dialog of SCR-371: as the same icons (only cells that changed) or as new icons after the last. Replace and New icon also take
  `.dds`, `.pcx`, `.bmp` and `.jpg` files. On the Files page, Extract sprite sheet writes all frames of a `.grp`, `.dds.grp` or `.anim` file as one PNG picture, and Replace takes such a picture of the same size for a `.grp` or `.dds.grp` file: frames that did not change keep their bytes.
- SCR-375: The files of HD and HD2 have one list of frames, and the textures of HD2 are half of those of HD, as in all files of the game: it can use the frames of one with the texture of the other, and shows wrong parts when they differ (seen in the game).
  So a change of one writes both (`ModArt::writeArt`). The other one keeps the mod's pictures when it has as many frames; else it is made from the changed one. Reset and Previous version are for both.
- SCR-376: A unit's form has the Graphics of the image that the unit shows (units Graphics > flingy Sprite > sprites Image File), with a link to it. Import graphics under the unit's name, Import there, or a file dropped on the
  window take a sprite sheet (the dialog of SCR-371) or a `.grp` or `.anim` file, always for HD and HD2 (and SD for an image of the game).
- SCR-377: When other entries show the unit's flingy, sprite or image too, Use for says for whom the graphics are. This unit (the default, also for a `.grp` or `.anim` file) gives the unit copies of its image, sprite and flingy with the next
  free numbers (`dataUnitOwnArt`): the other units keep their graphics. The mod needs the extended format for that (asked before the work). The entries, the script and the names are one change for Undo; if a part fails, all is as before.
- SCR-378: Make shadow is there when the script of the unit's image shows an image with Draw Function 10 (`imgul`). The new shadow is the outline of the new frames, as high, as far down and in the color as the unit's shadow of now is to
  the unit's image of now (`shadowShape`): 0.37 times as high for the Marine, the same height for the Battlecruiser. For This unit, the shadow is a new image too, and the unit's image gets a copy of its script that shows it.
  For All units, a shadow that more scripts show does not change.
- SCR-379: Undo and Redo of a change in more tables keep the open tab when the change has a step in it.
- SCR-190: The Wireframes tab has the wireframes of the mod: the pictures of a selected unit. Selection picks one of the three sets: Single (`unit\wirefram\wirefram.dds.grp`), Group (`grpwire`)
  and Transport (`tranwire`), each in the sizes HD, HD2 and SD. The open one shows as the status panel colors it: full, medium and low health, and with full shields when it has outlines.
  The colors are those of `game\twire.pcx`, the mod's or the game's. A dot marks a picture of the mod that looks different from the game's, and References has the units that show it. The tab needs StarCraft: Remastered.
- SCR-191: A wireframe has four parts, which change color with the damage, and two outlines. Export writes them as one PNG picture, side by side (the strip): the parts, the outside outline and the
  inside one, and in the set Single in HD and HD2 also the whole drawing and one more cell, which is empty in nearly all of them. The small pictures of Group and Transport have one color for each of the six.
- SCR-192: Replace takes a PNG picture, also one dropped on the window. One with the size of the strip of the largest size is a strip: the cells that changed go into the three sizes, and the others keep their
  pixels. One with the size of a smaller size's strip changes that size only. The exported picture with no change changes no file. The whole drawing follows a changed part.
- SCR-193: Any other picture must have transparent pixels. It is scaled to fit and becomes gray. It is split into four places with as much of the drawing each, or into four shades when the wireframe
  has shades (most Zerg units). Two outlines go around it in the sizes where the wireframe has them.
- SCR-194: New wireframe adds one after the last, and Duplicate as new entry copies one. A size whose file ends before that number is left out, and the status bar names the sizes that changed. In the extended
  format, a unit's field Wireframe has a list with the pictures. The field has one number for the three sets.
- SCR-195: A change writes all of its files or none. The pictures of the mod before it go to `.stardraft\old` as strips. Reset puts the game's picture back in all sizes, and a file with only the game's pictures
  goes. The classic `.grp` file of a set changes only when the mod has it. A file that StarDraft cannot read stays as it is, and the status bar says why. The changes have no undo step.
- SCR-196: The form of a unit in a mod shows its three wireframes. A click opens one in the Wireframes tab.
- SCR-290: The Interface tab has the mouse cursors and the resource icons, in a list and in a grid. The files are the ones that Remastered reads: `cursor\*.dds.grp` and `game\icons.dds.grp`, at that path (HD),
  in `HD2\` and in `SD\`. The classic `cursor\*.grp` and `game\icons.grp` have no effect there. Size selects the size that shows, and a cursor shows each of its frames. The tab needs StarCraft: Remastered.
- SCR-291: Replace takes a PNG picture, also one dropped on the window, for the frame that shows; Replace all frames gives it to each frame of the cursor. The picture becomes as large as it fits in the frame of
  each size, in the middle (the arrow: at the top left corner), and the frame keeps its size, because the files do not say which point of a cursor clicks. The other frames keep their bytes.
- SCR-292: A change writes all three sizes, because a file of the mod at the plain path hides the game's other two. A size that the mod does not have takes the mod's pictures from another one, and as many frames. The files change all or none. When all pictures are the
  game's again, the mod's three files go.
- SCR-293: The Colors tab has the player colors: the units' color with its shades (`game\tunit.pcx`) and the minimap color (`game\tminimap.pcx`). The names are StarCraft's, and a color past the fourteenth has a number. A
  click on a color opens the colors to choose from: the 188 numbers of the palette that are the same color in all tilesets. The seven darker shades follow the color of the units. A mod with more colors or more rows shows them all.
- SCR-294: A dot marks a picture or a color that is not the game's, and Reset gives the game's one back, also when the mod's file has more or fewer frames. The right button opens the same commands, also in the list, where Reset takes every selected entry. Each change is one undo step (SCR-18) and writes
  its files at once. A file that StarDraft cannot read stays as it is. When the Files page or another program changes one of the files, the tabs show it, and a change on the Files page also takes the undo steps of these files away.
- SCR-295: The color tables of effects (`tileset\*\ofire.pcx`, `gfire`, `bfire`, `bexpl`, `trans50`, `red` and `green`) have no editor: the art of the 112 images with that Remapping is in full color in `SD\mainSD.anim` and
  in the HD files, so the tables do not change it. The Graphics section (SCR-70) changes these images.
- SCR-230: The Frame of Graphics and of Overlay positions is a slider and a number. The wheel over them and, while the form has the focus, Left and Right step it (Shift: 10).
- SCR-231: The right button on a picture under All icons and All wireframes opens that entry and has Replace, Export, Reset (when the mod changed it) and Copy number.
- SCR-72: The IScript tab, the menu beside an image's Iscript ID, and Edit over the script's code change the animation scripts of the mod: `scripts\iscript.bin`, else the game's.
  Edit script has one script as text in the format of IceCC: its header and all code that it reaches. OK is possible only while the text has no problem; the line of a problem shows.
- SCR-73: A change of a script never changes another one. Code that other scripts use too stays theirs, and the changed script gets a copy with labels of its own.
  Copy to new IScript gives the image a new script with the next free number and the same code. Its name is the comment before its header.
- SCR-74: `.stardraft\iscript.txt` keeps the text with its names and comments. It counts only while it makes the same `iscript.bin` as the mod has. A file of another program goes to
  `.stardraft\old` before the first change, and when another program changed the file while the mod is open, nothing is written.
- SCR-75: With the plugin aice the scripts are those of `scripts\iscript.txt`, with aice's own commands. The pictures and the map leave those out. A line that aice would not read is a problem of that line.
- SCR-350: The pictures of the Data page, of the units and of the map use the scripts of `scripts\iscript.txt` whatever their size (`iscript::preview`): `iscript.bin` has room for 64 KB, so the text becomes more than one file for them, each with all code of its scripts. A script
  with a problem in a line that it comes to (or in its header, or an ID that is there two times) shows as the game's script with its ID; the other scripts stay the mod's. A problem in a value of aice's own commands does not change the pictures. The last texts are kept, so the pages and the maps of a mod make them once.
- SCR-76: In a mod the Data workspace has an IScript tab: the scripts, named by their images, and in the form the steps of one animation as blocks that look and work as those of a trigger (`views_block_rows.inc`, `sdl_script_blocks.inc`). A label is a card that folds, with its steps under it; a label that an
  animation starts at has the animation's name. A step is a sentence with its values as chips ("Wait 2 ticks", "Show frame 34"). A command without a sentence of its own shows as text and is edited as text.
- SCR-77: A click on a chip opens a number in the value pop-out (Tab applies it and goes on to the next value), or picks an image, sprite, flingy, sound, weapon or a named value (ground or air weapon, a direction, the kind of overlay).
  A click on a label goes to its steps; the pencil of the step (Change target) picks another one.
  The wheel steps each of them but a target (Shift: 10): steps that nothing goes to any more are removed, so a target changes only by a pick, and a number stays in the range of the command. A number with a unit has it after it (pixels, degrees, percent).
  Under the mouse, a step with an entry has an open button, one with a sound also Play. A drag moves a step, a step has Duplicate (one with a list of sounds: Add sound) and Delete, and Add step (Q) under the steps of a label puts one after the selected
  step, else before the last one. A command about an entry or a named value asks for it first, and Esc there adds nothing; one that goes to a label asks for the target.
  The right button on a step, and the keys while the form has the focus, have Duplicate (Ctrl+D), Cut, Copy, Paste, Move up and Move down (Alt+Up, Alt+Down) and Delete (Del). Ctrl+click, Shift+click, Shift+Up, Shift+Down and Ctrl+A select more steps, and these commands take all of them
  as one undo step. Up and Down go through the steps, Tab and Enter through the values of one.
  The name of a label and the text of a step are typed in a pop-out under the row, which shows what is wrong while it is typed. The last command of the steps stays the last: it can only become Go to, Wait for next order, End or Return. Each change is one undo step.
- SCR-78: Steps that other animations run too show the names of those animations. Make separate copy gives this animation steps of its own.
- SCR-79: The image plays beside the steps and stays in view while they scroll, and the step that runs has a mark. A click on a step stops the image there. The timeline has one block for each wait; a drag of its right edge
  changes a wait with one number.
- SCR-80: Frames shows one picture for each set of directions, and each frame after the last whole set. A click puts the frame into the selected Show frame step, else it adds
  a step with this frame and a wait of 2 ticks.
- SCR-81: The Animation box also adds an animation that the script does not have. Init and Death cannot be removed.
- SCR-95: At the right of the IScript tab is the script's text (`SdlScriptTextPane`), with the images that use it under it. The line of the selected step is marked. Its left edge
  drags; the width is kept. A window with no room for it has Edit as text in its place. A script with text that is not UTF-8 is read only there.
- SCR-96: The text is checked while it is typed: the line that is wrong is red, with the reason under the text. Compile (Ctrl+Enter) puts it in the mod as one undo step. Revert shows the
  mod's text again. When the script changed since the text began, Compile says so once, and the next one replaces it.
- SCR-97: A click on a step, another script, tab or program compiles a changed text, and that click does nothing else in the steps. A text that has an error, or whose script changed since it began, goes to `.stardraft\iscript-<number>.draft.txt`, and
  shows again when the script opens.
- SCR-101: Add label, under all steps and in the right-click menu of a step, puts a label with a name of the user's before the selected step. It stays with no step that goes to it. Rename label changes it in all steps and animations of the script that name it. Remove
  label works when nothing names it. A name has letters, digits and `_`, no digit first, and is no command or animation.
- SCR-102: Add step opens the pick list of the triggers with the commands: the common ones first, then a category for each kind (Conditions and values, Units, Attack), Favorites, and the last ones used. It finds a command by its text and by its own name (`playfram`), which is in
  the note under the list and in the tooltip of the step.
- SCR-310: The commands of aice are in the same list, in the category of what they do: If, Change value, Set and Clear flags, Create unit and sprite, Give order, Give unit, Change type, Hide and Show unit, Add image to unit, Fire weapon, Print. When aice is off, a pick of one asks
  whether to turn it on; Cancel adds nothing.
- SCR-311: An If is a sentence with its conditions as chips, one on a line: "If shots at least 3 / and Hit points below 40, go to Heal". Add condition adds one, a click on "and" makes all of them "or", a condition has a remove button (the first one with the buttons of the step). `call` reads "run Heal and return". A condition in
  brackets shows in brackets. A jump is always shown as "go to": steps are never drawn inside an If, because another part of the script can jump between them.
- SCR-312: Change value has what changes, how (set to, add, subtract, and set at start to for a variable of each sprite) and the value. A new variable cannot have the name of a value of the game: aice would read the variable in its place in all scripts. The list for what changes has the variables that the script uses first, New variable, the values of the unit, then those of its target and of the other
  units that it knows, and the variables of other scripts last. New variable asks once what it is (a number or a unit, for each sprite or for the game), then its name.
  Add and subtract keep a formula as what is added. Another player or unit of the value changes in both places of the text.
- SCR-313: A value of a unit has the name and the group that the triggers have for the same value (`triggerField`; Hit points, Stim time left). Hit points, shields and energy show in points, not in the 256 parts of the text.
- SCR-314: A number of aice can be a formula: the value pop-out takes one, with Insert value, and says while it is typed why aice would not read it. A formula that goes into a longer one gets the ( ) that keep the result. A formula that has no chips of its own shows as text in one chip. What aice does not read is never written.
  Where a number shows in points or seconds, the numbers that a formula adds or takes away are points or seconds too (`40 + 5`); factors are not (`(40 + 5) * 2` is 90 points).
- SCR-315: Create unit, Create sprite and Give order have a position from a list (unit's position, target's position, order target, position on map) and a distance from it. A player is "its owner" or a number.
- SCR-316: The variables of a new unit, sprite or bullet (`with { }`) are lines of its step, each with a remove button; Add variable adds one.
- SCR-317: A change of a step changes only its own value in the text: the spaces, the comments, the order of the scripts and the line ends of all other lines stay as they are. Only when the code is shared with another script do the steps that change go into a copy with new labels at
  the end of the text (SCR-73). Code that no animation comes to stays. A change that gives another script a new problem (its variable is gone) is refused with that problem.
- SCR-318: With aice, a step that no sentence shows (a block in `{ }`, a line that aice does not read) is a step with its text: it can move, be copied, deleted and edited.
- SCR-82: Below the Graphics of an image, Overlay positions has the points of the overlay files (`.lo?`) that its images.dat entry names, on a
  frame of the image. A drag, a typed number (-128 to 127) or the wheel over a number moves a point, and the eye turns one off: the file then has 127, 127, as the
  game's files have. Change all frames moves the point as far in each frame, and
  turns it on only where it was off. When another program changed the file, a change is refused once and the new points show. Each change writes the file into the mod and is one undo step.
- SCR-83: Many images can have the same overlay file. The section says how many, and a change shows on each of them. Reset takes the
  file out of the mod.

### Files

- SCR-84: The Files page of a mod has every file of the game with the mod's files on top, in folders that open in the list. A dot marks what the mod has. The search looks for
  each word anywhere in the path. In mod has the mod's files only. Files that the game knows by number only, and names that start with a
  dot, are not in the list.
- SCR-384: Each file on the Files page has an icon by its type: map, data (`.dat`), picture, sound, video, text, script and screen (`.ui`). Other files have a plain page.
- SCR-85: A file shows as a picture (`.png .jpg .dds .pcx .grp .anim .wpe`, with a slider for the frame and, in a file with more than one, the image: also with the wheel, the arrow keys and a typed number), as text (text files, `.tbl` and `.lo?`), as a video that plays without
  sound (`.webm`, its first 400 MB of pictures, and `.smk`, up to 64 million pixels in all), or with a play button (sounds). Any other file shows its first 4 KB as numbers.
- SCR-86: Replace puts a file with the same extension into the mod, at the same path. Pictures, sounds, `.webm`, `.tbl`, `.lo?`, the `.dat` files and
  `iscript.bin` must be readable, else the mod's file stays; other files are not checked. A .png for a .dds becomes one. The game's own file never changes.
- SCR-87: Before the mod's file changes or goes, a copy goes to `.stardraft\old\files`. Previous version puts the last one back, and again
  changes them back. Reset takes out a file that the game has too, and Remove one that only the mod has.
- SCR-351: Of the versions of a file in `.stardraft\old\files` (SCR-87) these stay: the first, which is the mod's file from before StarDraft changed it; the last four; and of the ones before them the last of each day, for the last ten days that have one. A change of the file takes the others away
  (`ModFolderFiles::thinOld`). When Previous version puts the first one back over a changed file, the first one stays there too.
- SCR-88: Extract writes the shown file, the mod's or the game's. A picture can also be saved as a .png, in the frame that shows.
- SCR-89: When Replace, Reset or Previous version changes a file that the Data workspace has open, the workspace reads it again, and its undo steps are gone.
- SCR-103: Back and Forward (Alt+Left, Alt+Right, and the mouse's buttons) go through the files that were selected. The folders of the file open, and a search
  that hides it ends. Left and Right close and open a folder.
- SCR-104: Edit (also a double click or Enter) opens a map in a tab, a `.dat` file on its Data tab, `rez\stat_txt` in Strings, `iscript.bin` (with the plugin aice: `iscript.txt`) in IScript, `aiscript.bin` in AI Scripts, a `.ui.json` file in Screens,
  a mission's story text in Campaign, and any other text file in the page, with Save and Cancel. Only a file that the other page changes opens there: not one in `SD`, or one that a file of the mod replaces. Strings and Screens then show the language of the file (SCR-243). A screen of the game in another language opens as text, because its change is for all languages. Edit as text opens the text files among them in the page. Another file, page or tab saves it too. A text file keeps its line ends and
  its byte order mark. One that is over 1 MB, is not UTF-8, or has mixed line ends or control characters is refused, and when another program changed the file since, that file stays and the text goes to `.stardraft\<file>.draft`.
- SCR-105: The right-click menu of a file has Edit, Edit as text (SCR-104), Close map (when the map is open), Replace, Extract, Previous version, Reset or Remove, Copy path (the name that the game has for the file), and Show in folder. A map that is
  open with unsaved changes is not replaced or reset.
- SCR-90: The Campaign page of a mod has the missions of the game's campaigns, in the game's order (`arr\mapdata.dat`), and the epilogues
  that the game shows. A mission has the name in the last page of its story text, and its map is `<folder>\staredit\scenario.chk`, with
  the folder from `arr\mapdata.tbl`: the mod's when its files are in the game's or the extended format, with 64 missions or more. Another format shows a message. A dot marks a mission with a file of the mod.
- SCR-91: Edit map opens a mission's map in a tab with the mod. The game's map (the English one) goes into the mod first. The Files page has the same button for
  each map file. Edit briefing does the same and shows the map's Briefing workspace. The tab has the name of the mission's folder, because each map is a `scenario.chk`.
- SCR-92: Replace map puts the scenario of a .scx, .scm or .chk file in the mission's place, and the sounds of its archive (`staredit\wav\...`) beside it.
  A sound that cannot be a file there (another folder, or a name that is no UTF-8) is left out, and the message counts it. The mod's sounds of the map before go. A file that is no map changes nothing. Reset map takes the mission's map and sounds out of the mod; it is there only when the game has a map at that place. A map that is
  open with unsaved changes is not replaced or reset. A save of a mission's map writes the sounds that the open map has beside it.
- SCR-93: Intro has the pages that the game shows before a mission (`rez\est*.txt`) or at the end (`rez\epilog*.txt`, `rez\finz09bx.txt`). HD
  graphics use `*_hd.txt` where there is one. HD and SD select the file, and each has its own pages. A change of a text in the file for HD goes into the page for SD with the same words too; every other change is in the shown file only. Previous version takes back the last change in all files that it wrote: a file that the change put into the mod leaves the mod again.
  The text goes into the mod when the field loses the focus. A line that starts with `</` is refused, and stays in its field. Esc gets the text of the file back.
  A mod with its own SD text and none for HD shows that one, and a change makes it the text for HD too. Previous version takes the shown file before its last change. Reset text takes both
  files out of the mod, and Previous version puts them back, also when another text shows after the reset (SCR-94, `pre_mission.txt`). Missions 4a to 4f of the Brood War Zerg campaign have one text. A mission with `rez\pre_mission.txt` beside its map shows that text.
- SCR-94: The mod's file of a mission is the one in `locales\enUS\Assets` when it is there, because the loader takes that one first, else the one at the plain
  path, which the loader uses for every language and for SD. A mission's stories and maps are the ones of the selected language (SCR-243, SCR-247); its choices are the same for all. Previous versions are kept as for the Files page (SCR-87).
- SCR-25: A file with a field that StarDraft does not know takes no new entry, because the field can need a value for each entry.
- SCR-98: A mod with `samase\mtl_campaign.ini` (the plugin mtl reads it) shows its own mission list: the campaigns, missions and cinematics in the order of the
  file, then the missions of the game that are not in it. A mission number is the entry of mapdata.dat. A text number N is the N-th name of the game's `rez\gluHist.json`, from 1 (SCR-255).
- SCR-99: Move up, Move down, Hide in menu (`hidden`, `hidden_cinematic`), Show in menu and the race change one line of the file or swap two in the same campaign.
  All other lines stay, comments too. When another program changed the line, the change is refused. A drag of a mission does the same as Move up and Move down, and stays in its campaign.
- SCR-100: A file that mtl does not read shows its line and the reason, and the page shows the game's order.
- SCR-107: Requirements and buttons in extended `.dat` files go before the ones in a `.fgp` file (`samase\firegraft.fgp`, else the first `firegraft\*.fgp`). The `.fgp`
  file counts only when units, upgrades, techdata, orders or buttons are not extended. That the loader does the same is not tried in the game.
- SCR-250: A mod opens on the Overview of its Mod page, the first item of the side bar, a new mod too. Campaign, Data, Files, Screens and AI Scripts follow, and Ctrl+number follows the side bar. Another tab and back shows the page that the mod's tab was on.
- SCR-385: The Overview starts with buttons for the whole mod: Start mod, Build program, Open map, New map, Open mod folder and Export mod. Under them are the parts Maps, Edit and Changes. Maps has one row of the mod's maps, the open ones first, and All maps goes to
  the Maps tab. A mod with no maps does not have that part. In a low window the page scrolls.
- SCR-358: Edit on the Overview has six boxes, one for each kind of work (Workflows, above): Campaign, Units, Abilities, Look, Sounds and texts, and Computer players. Each has a button with an icon for each of its pages and tabs. Two buttons in the accent's color start the work at once: New unit (SCR-382), and Replace maps, with a menu of the six campaigns (SCR-360). A button has a dot when the mod changes something there, and a box's title has one for a change that none of its buttons shows (orders, sprites, wireframes, the game settings). Map files have no dot: they are in the row Maps. Under Changes is everything that the mod changes: the rows of SCR-265 for all campaigns together. A click on a mission opens it on the Campaign page. Back from an entry or a file shows the page that it was opened from. The files that the plugins need to start are no change.
- SCR-251: A mission has the tabs Map, Intro (its story), Choices, Settings (SCR-300) and Changes. An epilogue has its story only, and a cinematic has no tabs. The next mission shows the same tab, when it has it.
- SCR-357: The list of missions has a search box: it finds a mission by its name, its number or its campaign. A campaign's heading has a chevron that hides or shows its missions (Left and Right do it too), and a click on the heading opens the campaign's page (SCR-265). While a text is in the box all campaigns with a match are open and a mission cannot be dragged. A link from another page to a mission clears the search and opens its campaign. The headings of the Screens page close and open the same way.
- SCR-252: Map has a picture of the mission's map (`preview::render`), made on a worker, and a map that changes gets a new one. Its buttons are Replace map, Edit map, Edit briefing, Edit map data (SCR-262) and Reset map.
- SCR-253: A mod with no mission list of its own shows the game's, and has all commands for it. The first change makes `samase\mtl_campaign.ini` with the game's own order (`campaignListCreate`), turns the plugin mtl on, and is made when the page has read that file. A name or a video is asked for first, so Cancel changes nothing. When the mod has the file and the plugin is off, a button turns it on.
- SCR-359: The mission's name at the top is a button, and F2 and Rename do the same (`campaignRename`). The new name goes into the first line of the intro's last page, in the files for HD and SD, and into the game menu; there it takes the place of the old name, and the other words of the menu text stay. With one language selected, the menu does not change. An epilogue has no name. A cinematic has its name in the menu only.
- SCR-360: Replace maps, on a campaign's page and in its right-click menu, takes several map files. In the order of their names (2 is before 10) they go to the missions of the campaign from mission 1 on (not the tutorial and the bonus mission), as with Replace map (SCR-92), after a question that lists each mission with its file. More files than missions become new missions. With all languages selected, each mission gets the name of its file, without a number before it (`03 - Arrival.scm` is Arrival), but not a mission whose intro the mod has already, or that has one intro together with others. All files are read before the first change. The heading of a campaign in the list has an icon for it.
- SCR-364: The References sidebar of a unit has the unit effects and auras of the mod's settings for that unit (and for Any unit), by what they do. A click opens the effect on the Mod page. The Overview and Changes name an effect by what it does too.
- SCR-366: Undo and Redo on the Campaign page take Replace maps back in one step: the maps with their sounds, the names, the new missions and a mission list that it made (`ModFileRecord`, up to 10 steps until the mod closes). They show with the tabs Map, Intro and Changes and with a campaign; Choices and Settings have their own steps (SCR-261, SCR-306).
  When one of the files has a later change, or a map of the step is open with unsaved changes, or is open and would go, nothing changes and a box names the reason. The Samase extended format, which more missions than the game has need, stays.
- SCR-361: Play map starts the game with the mission's map, without its intro and choices. The loader starts no .chk, so the map and its sounds go into a map file in the folder for temporary files (`campaignPackMap`). When the map is open with unsaved changes, its tab saves it first (SCR-52).
- SCR-254: Add mission (the menu of the + of a campaign, or the right-click menu) asks a name and adds a mission. It takes a number that is not in the list and that the mod has no files of: the lowest one above the mission before it, else the lowest one, else a new number (SCR-280), so no other mission has to leave. The game shows a player the missions of a campaign up to the highest number that the player got to, so the order of the numbers is the order in which the missions show. All parts are written or none. The parts are: a mission number that is not in the list, a map of 128 x 128 with dirt only (SCR-297), a story of one page with the name, a name in the game menu, and the line.
  Files of the mod are not overwritten: a mission that has some keeps them, and the new one gets a folder of its own (`campaign\custom\mission<n>`) in `arr\mapdata.dat` and `arr\mapdata.tbl`. The new mission is selected.
- SCR-280: When no number is free, the new mission gets a new entry at the end of `arr\mapdata.dat` (65, 66, ...) and its folder at the end of `arr\mapdata.tbl`. All entries that are there stay as they are. Its text is `rez\pre_mission.txt` beside its map, because the game has no text file for such a number. That text has no Reset text, and a mission with no text yet has an empty page on the tab Intro.
- SCR-281: Only an extended `mapdata.dat` takes a new entry, and the loader wants the whole extended set then (SCR-31). A mod without that set gets it first, as in SCR-32, with its question, but only after StarDraft knows that it can add the mission (`campaignAddMission`, `tryOnly`). A classic `mapdata.dat` with more than 64 missions keeps them all.
  A `mapdata.dat` with a field that StarDraft does not know takes no new entry (SCR-25).
- SCR-255: Menu name changes the mission's name in the game menu, in `rez\gluHist.json` of the mod. That file has the changed names only. A name can be one of the game's 87 only (SCR-282).
- SCR-256: Remove takes the line out of the list. Its line stays in the file as a comment (`# map = ...`). The mission stays under "Not in the mission list" with its map and texts, and Add to list puts it back at its place, with its campaign and its name in the menu; with no such line it goes to the end of the game's campaign for it. A cinematic leaves with no trace: Add cinematic has the same video again. Remove all missions empties one campaign, after a question. The section stays, because mtl gives a campaign without a section a mission of its own.
- SCR-282: Each new mission and cinematic has a name of its own in the menu, out of the 87 that `rez\gluHist.json` has. When the list uses all of them, Add mission and Add cinematic say so and change nothing. StarDraft writes no number above 87.
- SCR-283: Add cinematic (the same menus as Add mission) has a list of the game's 15 videos with their names, by campaign. The new line goes after the selected mission, or to the end of the campaign. Its name in the menu is the game's name of that video, or a free one with the same words. As in the game's own list, its mission number is the one of the next mission, or one above the mission before it at the end of a campaign.
- SCR-284: The page of a cinematic has its video as a list with a search, and the wheel steps it (SHL-142). The name in the menu changes with the video when it is the name of the video before; a name that the user typed stays. A number that is not one of the 15 shows as a number and stays until another video is selected.
- SCR-296: Edit menu screen, in the right-click menu of a campaign, opens the game's screen for the selection of a campaign on the Screens page: `rez\gluCmpgn.ui.json`, or `rez\gluExpCmpgn.ui.json` for Brood War. The titles of the campaigns are texts of it. The six campaigns themselves are fixed, because mtl knows no other section.
- SCR-288: The StarCraft campaigns (zerg, terran, protoss) start a map of the original format only (`missionMapFit`): VER 63 or lower, with the original sections IVER, UNIS, UPGS, TECS, UPGR and PTEC, and not with the tilesets Desert, Arctic and Twilight. A mission whose map does not start has a red dot in the list, and the tab Map says why, with Convert map when the map can be converted. The game leaves out Brood War units with no message: such a map starts, so it has a yellow dot, and the tab names the units on the map and in triggers, and the AI scripts of Brood War. The check is of the mod's maps, and of the game's Brood War maps in a StarCraft campaign.
- SCR-289: Conversion (`missionMapConvert`) sets VER 63, writes the original sections with the values of the map beside the ones for Brood War, and puts the texts in STR. A new mission, Replace map and Add to list convert a map for a StarCraft campaign. Add to list converts each file of the mod for that map, and does nothing when one of them is open with unsaved changes. A map with a Brood War tileset is not converted, and one with data in STRx beside its texts is not either, because an EUD project keeps its code there and it would be lost: such a map goes in as it is.
- SCR-297: The map of a new mission (`missionMapStart`) has player 1 as a human, with the race of the campaign and a start location in the middle, and player 2 as a computer (Terran) with a force of its own, a start location and a Supply Depot in the top left corner. The other players are inactive. Without an opponent the game counts a Victory as a draw and starts the same mission again. Whether a start location alone is enough for an opponent is not known, so there is a building. The tab Map says so for a map of the mod with one human and no computer or rescuable player (`missionMapAlone`), with a yellow dot in the list.
- SCR-298: A save in the editor keeps VER 63 and the original sections, and a change of the unit, upgrade or technology settings goes into both sets of sections.
- SCR-257: After a change of the list's lines no other change of it runs until the page has read the file again.
- SCR-108: Choices shows what the player can select in a mission's briefing room: `staredit\briefing.ini` beside the map, which Samase reads
  (`MissionChoices`). Each choice has a name and rows: units to create, levels of upgrades, techs, units that are available, and death counts, which a
  trigger of the map can read. A row that StarDraft does not know shows as text. A change writes only its own line: comments and order stay.
- SCR-109: Add difficulty choices makes the file with the choices Easy, Normal and Hard, each with its own death count, and adds the list (control -700) and its label
  (-701) to the three briefing room screens of the mod (`rez\glurdy?.ui.json`) where they are not there. Samase hides both in missions without choices.
- SCR-258: A choice looks and works as a trigger (`views_block_rows.inc`): a card with the choice's name, and a block for each row, a sentence with its values as chips ("Create Zerg Zergling for Player 3 at 1216 , 1312"). A row that StarDraft does not know is a block with its text: it can move, and be copied and deleted.
- SCR-259: Add action has a list with a search. A drag moves a block, also to another choice, or a card among the choices of its control. Shift and Ctrl select more blocks of a card. Cut, Copy, Paste, Duplicate, Delete and Select all have their keys and are in the right-click menu; Alt+Up and Alt+Down move. The clipboard has the file's lines as text. Lines that StarDraft does not know paste only when it copied them. A drag ends when the rows change under it.
- SCR-260: A click on a value opens its list or its number, a list of players with check marks, and the wheel steps it (SHL-142). A value from a pop-out goes nowhere when another mission or other rows show by then. Open data entry goes to the unit, upgrade or technology. Select on the map takes the place of a new unit on a picture of the map.
- SCR-261: Undo and Redo take the changes of Choices back, each for the mission and the mod that show. A turn of the wheel on one value is one step. When another program changed the file, Undo is refused, and the page starts a new history when it reads the file.
- SCR-262: What the players can use in a mission is in its map. Edit map data on the tab Map opens the map in a tab, on its page Data (units, upgrades and technologies). StarDraft shows and writes no `staredit\availability.ini`, because nothing reads it: a mod that has the file keeps it, and the Files page shows it.
- SCR-300: The tab Settings of a mission has its own settings of mtl, the file `samase\mtl_map.ini` in the folder of its map. mtl reads the file at each start of the map, on top of the mod's `mtl.ini`. It is
  the page of the Mod settings (`ModPageView`, SCR-36 and SCR-180 to SCR-277) with another file (`ModMissionDoc`): the same tabs, controls, wheel and menus. With mtl off, the tab has only Turn on mtl.
- SCR-301: A value that the mission does not set is the mod's, in gray. A change writes the value in the mission's file, and a green dot marks it. Reset (under the mouse, and in the menu) takes it out, and the mod's value counts again.
  A switch that gets the mod's value again is taken out too.
- SCR-302: The page has only the settings that count in a mission (`missionTakes`). mtl reads `[render]`, `[menu]` and `[map]` at the start of the game, so they are not there. The rally points show only when the mod's `can_rally` has units, and the
  tooltips (also the two switches of `[buttons]`) only when the mod has one of these settings on or a tooltip: mtl changes these parts of the game only then. A setting that the mission's file has already shows always.
- SCR-303: `[lighting]` of a mission takes the place of the mod's whole section (SCR-178). So the first change of a color or of the cycle writes the mod's other light values too, and the section goes when it is the same as the mod's again. Cycle by deaths is `death`: the light moves only while the player's death count of the unit is not 0, and by that many frames.
  Trigger control is `config_death`: triggers change the light with the death counts of that unit. Both are on the Mod page too.
- SCR-304: An upgrade of a mission takes the place of all levels of the same upgrade in the mod. The mod's unit effects, tooltips, replaced sounds and messages are in the lists, in gray (`missionText`): the first change of one copies it to the mission, an upgrade with
  all its levels, and it stays where it is in the list. Reset of an upgrade takes it out again. Auras, timed units and bunkers of a mission are added to the mod's: those show in gray, and a click on one opens it on the Mod page.
- SCR-305: A change writes only its own lines. Comments, unknown lines and sections, and the line ends stay. The file before a change is kept (Previous version, SCR-87). A file with nothing left leaves the mod. The file is one for all languages; when the
  mod has it only in the folder of a language, that one changes. When another program changed the file, nothing is written.
- SCR-306: Undo and Redo take the changes back, for the mission that shows. Each mission has its own steps until the mod closes. Undo of the first change removes the file.
- SCR-307: A file that StarDraft cannot read, or that is not text, shows the reason and cannot be changed here. A file with problems lists them (SCR-37), and none of the mod's unit effects, auras, tooltips, sounds and messages show until they are corrected.
- SCR-308: Sounds (`[sound_remaps]`) and Messages (`[info_message_remaps]`) are tabs of the Mod page and of a mission. A row has the sound (the text) of the game and the one that takes its place, and can have a condition (SCR-270). The sounds are the entries of
  sfxdata.dat with Play, and No sound makes one silent. The texts are the ones with a key in the list of game texts. Later rows count before earlier ones, and a mission's before the mod's. A row whose condition is not true leaves the sound of the game.
- SCR-309: Changes of the mission lists its own settings, with the mod's value and the mission's, and a click goes to the setting. The dot in the list of missions and the page of the campaign (SCR-265) count the file too.
- SCR-263: The data of a mod is one for all missions. A mission's tab Changes (`ModChangesView`) shows what of it the mission's players see: first the mission's own files (a click opens the tab, or the file), then the data that the mission uses and the mod changed, by table, with the value of the game and of the mod. A flag field shows the flags that differ.
- SCR-264: A mission uses (`mapUnits`, `ModChanges::uses`) the units on its map, the ones that triggers create or give, and the ones of its choices; all that these can build, train and research by their buttons, but not what the map's settings take away; and from these the weapons, graphics, scripts, sounds, texts and requirements that their values lead to. The new units of the mod count too.
  Units that an AI script or an animation script makes are not followed.
- SCR-265: A click on a campaign's heading shows its missions with files of their own, and the changed data that they use. Under "Not used in the missions" are the changes that no mission of the list uses, and under "Other files" the files of the mod that belong to no mission and no entry, the ones that could not be read, and the texts and sound lists for other languages than the one that the page shows: no change is hidden. An extended file with the values of the game is no change.
- SCR-354: The fields that only the extended format has (Button Set, Linked Button Unit, Wireframe, Command Icon, the AI's and the others) are changes when they differ from the defaults of the format (SCR-32), which act as the game does. The AI flag of a unit that burrows, which StarDraft sets in a new extended file, is none.
- SCR-355: Command icons, wireframes (single, group, transport), cursors, resource icons and player colors with a picture or color of the mod are entries of Changes, by their tabs in Data, and their files are not under "Other files". A file with the game's pictures is no change. A mission shows the icons and wireframes that its units use, and each campaign the cursors, resource icons and colors, because all missions have them.
- SCR-356: Mod settings are the lines of `samase\mtl.ini` that set something, with a unit effect or an aura as one row; a click goes to it on the Mod page. A campaign shows all of them, and a mission the effects and auras of the units that it uses (also those for Any unit). A campaign has the
  screens of the mod by name, and a click opens the screen in its language. The saved values are on the same page (SCR-320).
- SCR-266: A mission that has no files of its own but uses changed data has a dim dot in the list. The References sidebar of Data has the missions that use the open entry, by campaign; a click opens the mission.
- SCR-267: A row of Changes opens the entry in Data with its field in view and marked, or the file in Files. Back there shows the mission again, also after a long way through other entries.
- SCR-268: A worker reads the mod and the maps (`modLens`), again after a change here and at most every 2 seconds for other programs. A map is read again only when its files change. A result for another mod or language is dropped, and the rows of before stay until the new ones are there. When the worker fails, the page shows the reason and not "Loading".
- SCR-111: A mod that has extended files starts only when the whole set is extended, but a classic `images.dat` of the game's size is right: a released mod has it.
- SCR-110: The plugins of a mod are the ones in `samase\plugins64` when the mod has it, else in `samase\plugins`. A file name can end in 64 (`mtl64.dll`).

- SCR-30: A pasted value that the field has no room for, or that points at an entry which only the source mod has, is not set. The
  message counts it. In a field that can be below 0, a number such as -5 can be typed.
- SCR-31: Samase takes extended files only as a whole set: units, weapons, flingy, sprites, images, upgrades, techdata, portdata,
  mapdata, orders and buttons. When a mod has some of them only, Start mod and Build program do not run, and the export warns. The
  text names the files that are missing or classic.

### Mission stories

- SCR-200: A story text is a list of pages. A page has commands, one on a line in `</...>`, then its text, and `</PAGE>`. The commands are the ones in the game's program: `BACKGROUND`, `VIDEO` (the page waits), `VIDEOAUTOPROCEED` (the next page comes),
  `SOUND`, `DISPLAYTIME` (thousandths of a second), `FADESPEED`, `FONTCOLOR`, and the place of the text: `SCREENLEFT`, `SCREENRIGHT`, `SCREENTOP`, `SCREENBOTTOM`, `SCREENCENTER`, `SCREENLOWERLEFT`, `TEXTBOX`. A command that StarDraft does not know shows as it is and stays in the file.
- SCR-201: A page with no command of a kind has the one of the page before it, but not its sound. Such a value is gray. A page that is added, moved or deleted changes no other page: a page that would change gets a line with the value that it had. No command means "none": a page that had no value of a kind gets black, the usual font color, 5 seconds (a video: 0), a fade speed of 100, or the left side.
- SCR-202: A change writes only its own lines. Comments, order, line ends and all other bytes stay. When another program changed the file since the page read it, the change is refused. A text that was typed goes to its page when that page
  is still the same; when the page itself changed, StarDraft asks which text to keep; when the page cannot be found, the text goes to the clipboard. The same applies to a text that is being typed when a value of the wheel cannot be saved.
- SCR-209: A text that is not UTF-8 is read as Korean (CP949) or Western European (Windows-1252). A page is written as UTF-8 only when its text changes.
- SCR-203: The selected page shows at 4:3 with its picture or video and its text: the text at its rectangle in `rez\credits.ui.json` and in the color of its `FONTCOLOR` picture. A picture named `.pcx` is a `.dds` file: for HD at the plain path and in `HD2`, for SD in `SD`. Of a wider picture the middle shows, as in the game's own SD pictures; a video shows whole.
- SCR-204: A click on the picture, or Picture, shows the pictures of the mod and of the game. Video and Sound have a list with a search. Font color has each color of the game's and the mod's story texts once. A video and a sound play in the page. A video of any length plays: only the next pictures are in memory. It stops when its page does not show any more, also after a change that selects another page.
- SCR-205: Browse, or a file dropped on the page, puts the user's own file into the mod: a picture (`.png`, `.jpg`, `.dds`) as `glue\screens\<name>.dds` at the three sizes of the game's (1920 high, half of it in `HD2`, 640 x 480 in `SD`), a `.webm` video in `interstitials`, a `.wav` sound in `interstitials\sounds`. The name is always a new one, so no other page changes. A file that StarDraft cannot read is refused.
- SCR-206: A page that changes from a picture to a video gets no time and the text box; from a video to a picture, 5 seconds and the lower left. These are the values of the game's own pages.
- SCR-210: Time and Fade speed are lists with the values of the game's own pages, and take a typed value: seconds (`2.5`) or a number. The text position has a small screen for each place, and the one under the mouse shows on the page. Font color shows
  the color only. The wheel steps each of these values, and the picture, the video and the sound (SHL-142): the page shows each step at once, and the file gets the last one, as one change.
- SCR-211: Cut, Copy, Paste, Duplicate and Delete of the Edit menu, with their keys, are for the selected page after a click on it. A copied page is text in the clipboard with all that it has from the pages before it, so it is the same in another mission or mod. Paste puts it after the selected page.
- SCR-207: A drag moves a page in the row. Add, Duplicate and Delete are beside the row, and a right click has them too. The only page of a text cannot be deleted.
- SCR-208: Pictures and videos are read on a worker, the selected page first. A change belongs to the mission and the mod that show: when they, the page or the file change while a list is open, nothing is written.

### Screens

- SCR-220: The Screens page of a mod has the game's screens (`rez\*.ui.json`): the ones that mods change most, in groups, and then all others. A search finds
  them by title and file name. A dot marks a screen with a file or a text of the mod. The icons beside the title show the screen's file on the Files page and, for a screen of the campaign, the Campaign page; a right click on a row has them too, and Reset screen.
- SCR-221: The page draws the selected screen with the files of the mod, then the game's: background, pictures, the first picture of each animation, texts
  in the game's font and colors. SD and HD use the art of that quality. HD shows the wide screen, with the parts outside 4:3 dark. What the game's code sets
  while it runs (names, lists, portraits) is empty. The backgrounds, consoles and text sizes are not in the screen files: `docs/dev/ui-screens.md` says which are guesses.
- SCR-222: A click selects the smallest control under the mouse, and the next click the one under it. A drag moves it and the eight handles resize it. Edges and middles
  go to the ones of other controls that are near, with a line. The arrow keys move by 1 and with Shift by 10; keys that follow fast are one step.
- SCR-223: Cut, Copy, Paste, Duplicate and Delete work on the selected control. Delete and Cut hide a control of the game (SCR-285), and the menu and the button then say Hide. A copy has the same text under a key of its own, and a free ID below 0. Add control makes a text, a button or a picture
  in the middle of the screen. The list has all controls, the top one first, with hidden ones gray and the parts of the selected button under it. A drag moves a row, with a line where it goes: one undo step. A right click on the screen or on a row selects the control
  and has these commands, Bring forward, Send backward, Hide control or Show control, and Open in Files for a picture; where no control is, it has Paste and Add control.
- SCR-224: The panel has the text with its colors, the hotkey (the first letter of the text, which does not show on the control), text size, position, size, ID and Visible. The numbers of the place have arrows and step with the wheel (SHL-142; Shift: 10); steps that follow fast are one undo step. A hotkey that another control on the screen has too gets a warning
  icon, which selects that control. An ID connects a control with the game's code: the one of a control of the game is shown and cannot be changed. An added control has a free ID, which can be typed (a plugin can need its own), but not one that another control has. An added
  control has Acts as when the game has a control of its kind with an ID on the screen (SCR-286). The text goes into `rez\RC3.json` (or a language's own, SCR-245), which gets only the texts that the mod changes; a new text has the key `<screen>-<number>` from 100.
- SCR-225: The picture of a control is one of the mod's or the game's. The wheel steps through them (SHL-142), and the icon beside it shows the file on the Files page. Replace picture puts a .png or .dds in the place of the file in each size that the game has
  (no folder, `HD2`, `SD`), for all screens that use it. Reset picture takes these files out of the mod. Both are not undo steps; the Files page has their previous versions.
- SCR-226: Each change writes the mod's file at once, and only the bytes that it is about change. The place is the file for all languages (SCR-242), or the selected language's when the mod has a layout of its own for it, else a copy in `SD`.
  A value that was typed goes into the file before another control, screen, page or tab shows. A text that cannot be written stays in its field.
- SCR-227: Undo and Redo have up to 200 steps of the shown screen, and end when another screen opens. When another program changed a file, the page reads it again, and
  a change goes on top of that file.
- SCR-228: Reset screen takes the screen's file out of the mod and gives its texts the game's values, also the texts of the game's controls that are not in it (SCR-286); it is one undo step. Previous version is as on the Files page (SCR-87).
- SCR-229: HD places an animation by `rez\flc.json`, not by the screen's file. The page shows that place and does not change it.
- SCR-285: The page takes no control of the game out of a screen, because the game can crash without it (tried on the main menu only): Delete hides it. Only a control that Acts as gives its ID takes its place. This is for each ID, also for -1 and lower, which were not tried. A part of
  a button has the ID 0. A button with an ID of the game's keeps at least as many parts of each type as the game's button has: Delete is off for the others. A new control gets no ID that the game has on the screen (buttons on many screens have -2 and -3).
- SCR-286: Acts as lists the game's controls of the same kind with an ID, by name (and by ID when two have the same name), but not one that another added control acts as. A button without parts can act as one with parts. A selection gives the added control the ID and takes the game's control out. None gives
  the ID from before back. None, another selection, another typed ID and Delete put the game's control back at the place in the order that it had, as the mod had it. Each is one undo step. The file of the screen does not say which control is the mod's, so
  `.stardraft\screens.json` has these controls with the game's ones that they replaced (`UiScreen::standIns`). The entries are for one version of the file. The last four versions that StarDraft wrote have theirs, also a version with none, so Previous version (SCR-87) and Reset screen find the right ones. In a version that is not known (another program changed the file) the last entries count, each while the screen has a control with its ID, type and content (and place, when type and content are the game's). Without one (the mod came
  from elsewhere) a control with the ID, type and content of the game's, or an ID and type where the content is a file or the game has none, counts as the game's; else the game's control comes back as the game has it, at its place among the game's others.
  While the wheel steps through Acts as, nothing in the screen changes until it stops.
- SCR-287: When a file of the mod does not have all controls of the game with an ID above 0 (`uiMissing`), a warning icon is before the title. A click puts them back as hidden controls, in one undo step. Start mod and Build program name each such file with the other
  problems (SCR-39, `screenProblems`), and one click goes on. The texts say "can crash": the crash was seen on the main menu only, and released mods leave out controls of the campaign screen (5, 10, 11) and of the game type popup (6).

### Languages

- SCR-240: The languages are the folders `locales\<two small and two capital letters>\Assets` in the names of the game's files (`gameLanguages`), each with its name in its own language. The game's texts of a language that is not installed cannot be read: the
  pages show the English ones in their place, and it is no error.
- SCR-241: The file that counts for a player is the language's own (`locales\<language>\Assets\<path>`), the plain one (`<path>`), the one of another language, the same without `HD2\` or `SD\`, then the game's (`languagePlace`). With more than one other language, StarDraft shows the
  English one, else the game's. No change depends on which one the loader takes. A map that is opened with the mod shows what an English player gets, in this order.
- SCR-242: All languages is the plain file. When the mod has only the English one, it is that one. When it has none, a change makes the plain one. A mod with both shows the plain one, and English is a language of its own.
- SCR-243: The Strings tab, the SFX data tab, the Screens page and a mission's tabs Intro and Map have the same list of languages, with one choice for each open mod: All languages first, then the game's, then others that the mod has files for. The other Data tabs show the list while a language is selected, because
  their names are in it. A selection writes nothing. What was being typed goes to the language before; a text that the mod did not take is lost only when the user says so. The undo steps of the texts, and the older ones, end, and those of the sounds (SCR-352).
- SCR-244: A change for one language goes into its own file. A new list of texts starts with what its players see: the game's texts of the language with the mod's on top. When the game's are not installed, it is a copy of the mod's list, or only the changed texts when the mod has none.
- SCR-245: A language's file never shows for players of other languages. A list of texts (`rez\stat_txt.json`, `rez\RC3.json`) with no plain file gets one in the same change: a copy of the English one, or an empty list. All files of a change are written, or none. When the
  last text of a language goes with Undo, a list that StarDraft made goes, and the empty one too.
- SCR-246: A change for all languages also changes the texts in the languages' own lists that were the same, or were the game's. A translation stays, also one that was the same as the text for all languages for a while. A list that did not have the text gets it, and has none again when the text for all languages goes back (Undo). A new text gets a key that no list of the mod has, or, for a new unit, the unit's key in place of a text that is left there. It (a new unit's name, a new control's) goes into every list, and Undo in a language leaves it in the others.
- SCR-247: For one language, a whole file (a story text, a map, a sound) is refused before anything is written when the mod has no plain one, and the message names the file. When the mod has the English one only, the same change makes the plain one of it, so that the other players keep it. Reset text and Reset map take the language's own files out of the mod; they show only when it has some. A change for all languages also changes the copies in the languages that were the same bytes, but not a file that such a change made the same: it stays, also with Undo. The plain
  file is not reset while a language has another one (`languageWrite`). A new picture, video or sound of a page is a plain file with a new name, for each language.
- SCR-248: A text that is not the one for all languages has a way back to it: Reset in the Strings tab, and the arrow over the text on the Screens page. The screens' layouts are for all languages, unless the mod has one for the language beside the one for all. Reset screen with a language takes only the language's own layout
  and texts back, and Undo writes them into the language's files again. A text of a language that is not installed goes out of its file, because the game's words are not known.
- SCR-249: With the plugin aice or mtl, which count the texts (SCR-63), a text of one language is refused until the mod has a list for all languages: they would count an empty one. When another program changed one of the files, the change is refused.

### Saved values

A saved value goes from one mission of a campaign to the next: a setting, a count, research points. aise has a bank for it (a file of the player), but only AI scripts read it, and
only triggers know what happens in a mission. StarDraft makes the script, the death counts between the two and their order in time.

- SCR-320: The Mod page has the tab Saved values: a row for each, with its name, its kind (number or on/off) and what it starts at, as chips. They are of the whole mod.
  Add saved value asks for the name only. A click on a chip changes it, the wheel steps the number, and Del or the button in the row deletes. A value that is in use asks first (SCR-337). A change turns aise on. When somebody turned it off and the list has values, Turn on aise is at the top: nothing works without it, so the list stays and the rest waits.
- SCR-365: The References sidebar of the selected saved value has the missions that use it, by campaign, and the effects, auras and other settings of the mod that ask for it. A click opens the mission with the tab that has the value (Map for its triggers, Choices or Settings), or the setting. An unsaved change of an open map does not count yet.
- SCR-321: The list is `.stardraft\values.json` (`SavedValues`), one version for each change, with Undo of its own (as SCR-261). A file with a problem shows it and is not written. An exported mod has no list (SCR-10) and still works: the
  script is in `aiscript.bin`, and the maps have plain triggers.
- SCR-322: A value has a key (`v1`, `v2`...) that never changes and is never used again, and the bank has the key, not the name. So a new name keeps what players have saved, and a new value with the name of a deleted
  one does not get its number. The bank has one name for a mod, `sd<16 hex digits>.bank`, made with the first value: all mods share the folder `Documents\StarCraft\save`.
- SCR-323: Undo of the first value leaves the file with no values, not no file: the names of the bank and the script stay, and the script too, because a map can already start it. Undo never gives a key back. When Undo brings a value back, the mission maps of the mod get its parts again (SCR-329).
- SCR-324: A value takes the death counts of one unit type, for players 6, 7 and 8, and the script those of one more. In the game, triggers do not change the counts of players 9 to 12, so those cannot be used. The types are first the ones that the game does not use, then the beacons, which never die, so nothing in a mission counts there. The start location is never one: the choices of a mission count with it. They are also ones that
  no trigger, choice, setting, AI script or animation script (`scripts\iscript.txt`, `iscriptCounts`) of the mod uses for these players; StarDraft looks in each mission when it adds a value. Player 6 has the value itself. Player 7 has the mark "changed". Player 8 has what a choice sets.
  For the type of the script, player 6 says that the values are there, and player 7 that the script runs.
- SCR-325: The script (`savedScript`, an ID `SV00` or the next one that is free) goes into `scripts\aiscript.bin` beside the mod's own scripts, and is made again after each change of the list, of the AI scripts and of aise. It does not show in the AI
  Scripts workspace. aise takes only fixed numbers, so the script copies a value bit by bit: 20 bits, thus the range 0 to 999,999. An on/off value above 1 counts as on.
- SCR-326: The script loads the bank first, then sets the counts, then says that the values are there. A value that the bank does not have gets the number that it starts at: the first start of all, with no file, and a value that came later work
  the same. The bank has the value plus 1, because aise cannot tell 0 from nothing. After that the script looks at the marks in each frame. For a changed value it loads the bank again, writes this value and saves, with no wait between.
- SCR-327: A change is saved at once and not at the victory, because no trigger runs after Victory. So a lost or restarted mission keeps its changes. To save only for a win, put the action in the trigger with Victory. A saved game has the
  values of its own time: after it loads, these count in the mission. The bank is a file, so it does not go back; only a value that changes from then on is written to it, and the others keep what the player reached later.
- SCR-328: The triggers have only plain rows (TRG-242), so the map stays a classic map for each campaign (SCR-288) and other programs open it. When a mission first uses a value, its map gets a last trigger that starts the script once,
  for the computer players (`savedComputers`): the game runs an AI script only for a computer player. A map with none has the trigger for all players, and it does nothing. Tools > Check map and Start mod say then that the map needs a computer player with a unit (a save makes a computer player with no unit inactive); a save does not, because a map in progress often has none yet. It is the last trigger so that the numbers of the others stay. A save of the map sets these players again.
- SCR-329: Each trigger that uses a value waits until the values are there: it has one more condition, and so 15 conditions of its own. A trigger with Victory, Defeat or Draw gets a Wait of 84 ms before it in a map that changes values, so
  that the script has two frames to save. None of this shows in the blocks. When it does not fit in the trigger, the edit is refused, and the message names the trigger; a trigger with a block has the same 64 rows.
  This Wait has a mark in a field that the game does not read for a Wait (`SavedValues::kSaveMark`). So a Wait of the user before the end of the mission is never taken for it: it shows, it stays, and with 84 ms or more it is the time to save too.
- SCR-330: A trigger that uses the death counts of SCR-324 for something else is a clash. Current player is one only when player 6, 7 or 8 or a group has the trigger. Tools > Check map names the triggers and the value, and Start mod does it for all missions (as SCR-39). Both also name an animation script that sets such a count for one of these players (its line, its label and the value); one with a calculated player (`player`, `unit.player`) is none, because only the game knows the player. Build program looks for the same as Start mod. Start mod also lists a map whose parts are not up to date, and a script of the user with the ID of SCR-325.
- SCR-331: A choice of a mission can set a value: Add action has "Set <value>" for each. The choice writes the count of player 8, and the script takes it over the value of the bank, then saves it. StarDraft puts the
  start of the script in the map of the mission then, also in an open map (one undo step, no save), and copies the game's map into the mod when it has none. Replace map, Reset map, and Undo and Redo of the choices put the start in again. The choices are read where the page reads them, also in the folder of a language.
- SCR-332: A choice cannot ask for a value: the loader shows the briefing room before the mission, when no script runs, and `briefing.ini` cannot read a bank. StarDraft does not offer it.
- SCR-333: A condition of a unit effect in mtl can ask for a value, because mtl reads death counts of players 1 to 12: `savedMtlCondition` gives the text, `deaths(5, <type>) >= <n> && deaths(5, <type of the script>) >= 1` (mtl counts players from 0). The second part is true when the values are there. Without it "at most" and "off" would be true before, and in a mission that does not start the script.
- SCR-334: Each list of conditions of the settings of mtl has the saved values under Saved values: for a unit effect, an aura (from the list of + it goes to the source), a tooltip, a sound and a message, of the mod and of one mission. In the sentence a value shows
  as in a trigger, "while Marines rescued is at least 3" or "while Easy mode is on", with chips for the value, the comparison, the number and on or off, and the wheel on each. The second part of SCR-333 never shows: `savedMtlShort` takes it out for the
  chips, and `savedMtlFull` puts it beside each value again at a change, with brackets beside "or". For a value that must not be true ("not") it goes outside the "not", so that the condition does not count before the values are there.
- SCR-335: A condition that somebody wrote in another form, for example without the second part, stays byte for byte and shows as the death count that it is. The editor shows a value only when it would write the same text. Edit as text and Copy have the text of the file.
- SCR-336: A mission's map starts the script also when only its settings (`mtl_map.ini`) or the settings of the mod (`mtl.ini`) ask for a value. When settings first ask for one, the maps get the start as for a choice (SCR-331). For the settings of the mod only the
  maps that the mod has get it: in a mission with the game's own map no value is there, and such an effect does not count. A copy of all maps of the game would be too much for that. Start mod names a map that has no start.
- SCR-337: Delete of a saved value names where it is in use: the missions, and in brackets the units of the effects and auras that ask for it, also for the settings of the mod. The effect keeps its condition, which is not true from then on.
- SCR-338: The death count that settings ask for is in use for SCR-324 in each form, so a new value does not get it. It is no clash (SCR-330): mtl only reads the counts.
- SCR-339: Tools > Check map also says why the saved values cannot work in the open map, for example a trigger with too many conditions. What a save puts right shows nothing.
- SCR-390: An amount is an action that takes a number of the game into a saved value, or gives a value to the game. Add action has four for each number value (not for an on/off value): "Set <value> to resources" (the minerals or the gas of a player), "Set <value> to
  unit count" (the units of a type that a player has at a location, up to 100), "Add <value> to resources", and "Create <value> units" (up to 255). So a mission can save what the player has at its end, and the next one can give it back. The value itself stays when it is given.
  In the row, the value, the resource, the player, the unit and the location are chips, with the lists and the wheel as in other rows.
- SCR-391: A trigger compares and changes only with fixed numbers, so in the map an amount is a chain of triggers. The trigger ends at the row and sets a switch that no trigger uses (from 256 down, one for the map). The next triggers run only with this switch, for the same players. They move the number
  bit by bit, through the count of player 8 (SCR-324), and then back to where it came from: 40 triggers for resources, 16 for Create units. Units cannot be taken away and put back, so a unit count has one trigger for each number from 1 to 100. The last trigger clears the switch and has the
  actions after the row. All of them run in one trigger cycle, so nothing shows in the game. The rows before and after an amount keep their order, also with Victory and its time to save (SCR-329).
- SCR-392: The row stays in the map as a Create unit action that is off, with the value in its count, and a mark and the kind in its time, which the game does not read (`savedAmountOf`). `savedCollapse` makes one row from the chain only when `savedExpand` would write exactly the same triggers again. When another program changed one of them, all of them show as they are, and stay.
- SCR-393: An amount cannot be in a For each block, and resources can be saved from one player only (or the current player), not from a group. The edit is refused, and the message names the trigger. In a mission whose mod does not have the value, the row is off, so that the game creates nothing.

### Start and program

- SCR-26: File > Mod > Start mod runs `samase64.exe <folder>`. Build program runs it with `--pack <file> --pack-name <the mod's name>` on a
  temporary copy that Export makes (SCR-10), so that no dot files go into the program. Both save a value being typed first. The
  loader's output goes to the Log. The place of the program is kept in `.stardraft\program.txt` for the next Build program. An error in the first 20 seconds of a start shows in a box.
- SCR-27: StarDraft does not include Samase. When it is not there, both commands ask for it, and File > Mod > Get Samase asks at any time:
  Download gets the newest build, Select file takes a program that the user has. The question names the file, its size, its author and its
  source each time, and the user's own file when there is one. Nothing downloads without a yes. The user's own file (the setting `SamaseFile`)
  is used where it is until Download; when it is gone, the commands ask again. A file that is not a Windows program is refused.
  Test: `game_mod_test` ("loader:").
- SCR-28: The download is `bin/samase64.exe` of `github.com/BoneHorror/sezam`, over https, from GitHub's own address for it. It takes the place
  of StarDraft's copy (`%LOCALAPPDATA%\StarDraft\samase`) only when it is a program of the size that GitHub says.
- SCR-29: These three commands are on Windows only, as the loader is. They are gray while a download or a packing runs.

### Plugins

- SCR-33: The Mod page has the three plugins of Samase that StarDraft knows, each with a check box: aise (AI script commands), mtl (settings and
  .dat files in maps) and aice (iscript as text). StarDraft contains their .dll files (`third_party/samase-plugins`, built from the sources
  that its `licence.txt` names), in the Windows program only.
- SCR-34: On writes `samase\<id>.dll`, the licence (`samase\plugins-licence.txt`), and a line at the end of `samase\plugins`. Off takes out
  the line and the .dll. The other lines and files stay, also the plugin's settings and scripts.
  A line can also name the plugin with `.qdp`, with no ending, or with `64` after the name.
- SCR-35: mtl does not start without `samase\mtl.ini`, and aice not without `scripts\iscript.txt`: On makes them when they are not there. The
  iscript.txt has the scripts of the mod's iscript.bin, else the game's.
- SCR-362: A new mod has all three plugins on, and the whole extended set (SCR-32). In another mod, the first change that needs mtl or aise turns that plugin on.
- SCR-363: New mod is a kind of the New page (SHL-74): Start from (Original game, or Copy a mod with the folder of that mod), the maps that go on the mod's list, and a name and a location. Map files can be dropped on the page. The mod gets a folder with its name in the location. With maps, the Mod page opens on its Maps tab. A copy has the files of the other mod (SCR-10), its saved values and its list of maps in other folders. Its plugins and .dat files stay as they are in the other mod.
- SCR-380: Parts that belong together are one tab of the Mod page, with its parts under it: Unit effects has Effects, Auras and Tooltips, and Game settings has General, Sounds and Messages. The Settings tab of a mission has all parts in one row, under the mission's own tabs.
- SCR-381: The tabs of Data are in groups with a line between them (`dataTabGroups`): what a unit is and does (Units, Weapons, Upgrades, Tech data, Orders, Buttons), how it looks (Images, Sprites, Flingy, IScript, Icons, Wireframes, Portraits), sounds and texts (SFX data, Strings), and the game's own pictures (Interface, Colors). A project has its own order.
- SCR-36: The Mod page has the tabs Overview (SCR-358), Unit effects (SCR-340), Game settings, Saved values (SCR-320), Maps and Plugins, each with an icon. With mtl off and settings in the file, a button turns it on. An edit changes only the lines of its value: comments,
  order and unknown lines stay. An empty value takes the line out. Edit as text has the whole file. Each edit is one undo step. When another program changed the file while a list or box was open, the edit is not made.
- SCR-180: The settings show the names and pictures of the mod's data: units, weapons, images, sprites, orders and upgrades come from the lists of the Data workspace. A time shows its seconds at the Fastest
  speed, and a maximum supply its half. A list of numbers keeps the numbers that stay as they are in the file (`0x6a`). A value that its control cannot show, or that has a problem, shows as text.
  A timer with no value shows "Default": StarDraft does not know the value of the game. An entry that the game does not have also shows its number. A tooltip has a text of its own or a text of the game (`STAT_TXT:`), which a list has. A game text with a key that an earlier text also has is not in the list.
- SCR-181: Tooltips has one row for each `[status_screen.*]`. An open row shows each line of its section. Add setting lists the settings
  of mtl that the section does not have. The lines that mtl needs in a section have no Delete. Delete of a section takes out its header and values; comments stay.
- SCR-270: A condition shows as chips: a chip for each part (what the game compares, the comparison, the value, the player or the entry), with "and" or "or" between two terms and brackets around a group.
  A change writes only the characters of its chip. The rest of the condition stays byte for byte, with its spaces, brackets and hexadecimal numbers. A part that the chips cannot show stays as text (a "Formula" chip).
- SCR-271: "and" and "or" in one group are always the same word, because mtl stops at a mix of `&&` and `||` with no brackets. A new "or" beside an "and" gets brackets.
- SCR-272: The words, their types and the range of a value come from the source of mtl. Hit points, shields and energy show in points (the file has 1/256). Regeneration shows per second (the file has 1/256 per game frame).
  A value whose unit is not known shows as in the file. The tooltip of a chip has the text of the file.
- SCR-273: A box for a value says at once what is wrong, by the rules of SCR-37, and does not apply such a value. The box of a formula or a tooltip text has Insert value, with each value that mtl has there.
  The same text in a number box makes no change, so a number between two shown ones stays.
- SCR-274: The mouse wheel over a chip changes its value as in the other pages (SHL-142): a number by one step, a list by one entry. Steps of the wheel on the same value within one second of each other are one undo step.
- SCR-275: The right button opens a menu: on an entry Open in Data; on a setting Edit as text, Copy, Paste and Delete (Use default); on a term of a condition also Add "and" condition, Add "or" condition and Reverse condition; on a unit effect, an aura or a tooltip Duplicate and Delete; on a unit effect also Add level. An upgrade can have a level more than once: mtl uses each section of it that fits the units, the state and the condition. Duplicate gives the copy the same level, and Add level gives the number after the highest one.
  Paste is gray when mtl does not take the text there. On a map: Open map, Start the game with this map, Show in folder and Remove from list.
- SCR-276: A click on a problem of the settings opens its section and scrolls to it. For a line that no control shows, Edit as text opens.
- SCR-277: Tab and Shift+Tab go through the controls of the Mod page. Enter or Space is a click, Up and Down change the value, and Shift+F10 opens the menu. With no control selected, Up, Down, Home, End, Page Up and Page Down scroll.
- SCR-340: Unit effects has a card for each effect that a `[upgrade.N.level.M]` section gives to units, with the look of a trigger's block. The card is a sentence with chips: the units, what changes and by how much, and when. mtl calls these
  sections upgrades, but the units do not need a research: level 0 counts always, and a higher level can come from a trigger that sets the upgrade.
- SCR-341: A value shows in the units of the player: regeneration per second, and attack, harvest, unload, larva and creep times in seconds (a step of the wheel is one game frame). The timers of larvae and creep count in steps of 9 game frames, and act one step after 0; -1 shows "never".
  A formula shows as its text, with the unit of the file after it ("/ 256 life per frame"). A negative number that a user types there is "never": mtl takes each number below 0 so.
- SCR-342: "When" is one of these, or more with "and": "always"; an upgrade at a level (from which to which level the section counts: `effectLevels`, up to the next level that has one of the units with the same states); the states of `state`, with the lists of orders and animations; and the condition (SCR-270).
  A click on "always", or the +, lists the conditions. The ones that mods use most come first: Upgrade level, Hit points %, Deaths, Burrowed, Order. Not complete is a state there, because mtl gives an effect with no such state to complete units only.
- SCR-343: Sections that are one effect show as one card with a table (`effectCards`): the same upgrade, units, states and condition, each with another level, and a value that all of them have (or the same values). A row is a level, a column is a value. A change of the units, the states or the condition goes into each of its sections; a change in the table
  goes into its own line. A section with the name of another one (the same level twice) is an effect of its own; the same levels all over again, as Duplicate writes them, are a second card. A copy of an effect stays a card of its own, also when its levels are not those of the first one any more: a new card starts where the level does not go up. Two effects that take turns in the file (1, 1, 2, 2) have a card for each section.
- SCR-344: The list of upgrades for "while ... is at level" has the ones that the mod does not use first: no data, button, requirement or setting has them. An effect with no such condition is at level 0 of an upgrade that has no other level in the file. "Change into" always has an upgrade level, because mtl changes a unit only when the player gets the level: its card keeps the upgrade, with level 1 or more. A list of values, a formula, a tooltip (`{expr(...)}`) and the condition of a sound or a message can use an upgrade too: `upgradesIn` reads all of them. When "Change into" goes to an effect at level 0, StarDraft asks for the upgrade; in a table only the rows from level 1 on get it.
- SCR-345: Add effect asks for the units, then for what changes and its value, and makes an effect that counts always. The unit list also has Any unit (229). It has Men, Buildings and Factories (230 to 232) only when the file has them: mtl skips them, except to change a unit. The list of an aura's units has no group, because mtl compares their IDs.
  Next to a section with an ID above 229, mtl does not see that Any unit names each unit.
- SCR-346: An aura shows as a card with the same sentence: the units that have it, whose units get it, the circle or square and its size in tiles, the values, the conditions of the target and of the source, and the image. The numbers of an aura are added to the ones of the unit. Change into, Show energy and Show shields are not in the lists of an aura: mtl reads them there and does nothing with them. One that a file has stays, with "(does nothing in an aura)" after it. A formula has the name of its value after it.
- SCR-347: Each line of a section is in its card. A line with a problem, a line that a later one with the same key replaces, and a key that mtl does not know show as their text in red. A change writes only the lines of the changed value (SCR-36), and a file with no change stays byte for byte.
- SCR-348: On a mission's page an effect can go to an upgrade that the mod has too: it is written beside the mod's levels of that upgrade, which the mission takes as a whole (SCR-304). When it leaves that upgrade again, the levels go too. An effect that is all of an upgrade of the mod has no Delete and stays with that upgrade, because without it the mod's effect would count again. When the mission's file has a problem, the page cannot show the mod's effects; the levels of the mod are written then too (`withUpgradeOf`).
- SCR-349: "Change into" offers only units with the size of each unit of the effect (the four values of `units.dat`, not the placement box), also with the wheel: mtl stops the game when the two sizes are not the same. For a group it is the size of all units in it. A file can have another one: its chip is red with the reason, and Start mod and Build program name the line, in the settings of the mod and of each mission. An effect at level 0 has no such problem (mtl never changes the unit), and neither has a group with a condition that asks for `unit_id`.
- SCR-278: Open iscript.txt opens the file in the Files workspace.
- SCR-279: In a mod, the lists of the AI Scripts workspace have the units, upgrades, technologies and orders of the mod, also the new ones.
- SCR-37: mtl stops the game for a section, key or value that it does not know. The Mod page lists these with their lines (`checkSettings`),
  by the rules of mtl's own reader.
- SCR-38: Add .dat files to map puts the mod's .dat files that mtl can read from a map (units, weapons, flingy, upgrades, techdata, sprites, orders,
  portdata) in the archive of a map file, and sets `enable_map_dat_files`. The map must not be open in a tab. The rest of the map stays.
- SCR-39: Start mod and Build program show what stops the game at the start (a missing file of a plugin, SCR-37) and the problems
  of the AI scripts (SCR-41) and of the screens (SCR-287), and ask first.
- SCR-40: The AI Scripts workspace of a mod has the scripts as blocks (ai-scripts.md) in `.stardraft\aiscripts.json`. Each change also writes
  `scripts\aiscript.bin`: the game's scripts, or those of the file that the mod had (kept as `.stardraft\aiscript.bin`), and the mod's own.
  The kept file is never written again. When another program changed `aiscript.bin`, a copy of its file stays in `.stardraft`.
- SCR-41: While a script has a problem, `aiscript.bin` stays as it was and a message says why. When the last script goes, the file that the
  mod had comes back, or no file stays.
- SCR-42: Without aise the file can have 65,535 bytes of code: a mod loads it in place of the game's. The file that the mod had, or the game's,
  goes in byte for byte. When the scripts do not fit after it, its own scripts are written again without unused code. With aise the file is
  then in the long form (SCR-150). Without it the last ones that have no room are left out: the side panel names them.
- SCR-43: With aise on, the workspace has aise's commands and conditions (AIS-67).
- SCR-150: The long form of aise is for more than 64 KB. aise reads a file so when the number at offset 0 (where the table starts) is 65,536 or more.
  The jumps of go to and of aise's commands then have 4 bytes. The game's own commands keep 2 bytes: a far one goes to a go to
  near the file's start, which goes on to the place (13,106 of them at most). StarDraft writes this form when the scripts need it, or when the
  mod's file has it. The scripts of the mod's file keep their commands and values; their jumps get the new places, and code that no script
  reaches is left out.
- SCR-151: Without aise, a mod whose `aiscript.bin` is in the long form has a problem that names the plugin, and the file stays as it was.
- SCR-152: The scripts whose code is in the mod's `bwscript.bin` (an entry with offset 0), or the game's when the mod has none, are read from it.
  StarDraft never writes that file: a changed one goes into `aiscript.bin`, with its ID.
- SCR-153: Open a script lists each script of the mod's files and shows it as blocks. It is not in `aiscripts.json` until its first change, which
  replaces it in the mod. Undo of that change, or Delete, gives the file's script back. Copy a script makes a copy with a new ID.
  A script can have thousands of blocks: only the ones in view are painted, and the largest of the released mods (28 KB) scrolls without a delay.
- SCR-154: A unit parameter of an aise command can be a list (a number above 0xFF00: its low byte is the count). The chip shows the first units, and its
  tooltip all. A pick replaces the list; Add a unit type and Remove change it.
- SCR-155: The options of idle_orders have conditions for the target and for the unit itself: effects, numbers and percents, an order, units.dat flags, the
  target's own target, a random rate, units around it and the ground. The chip shows all, and its list adds and removes them. aise compares hit points, shields and
  energy in 256ths, so a file's 3584 shows as 14. aiscripts.json keeps the bytes (`more`).
- SCR-156: The old aise commands and the command 0xA3 (it reads a jump and does nothing) are read, shown and written, but the lists do not offer them.

### Maps with a mod

- SCR-44: A map can be open with a mod. Its tab then has the mod's units, sprites and terrain: the game's files with the files of the mod on
  top (`mod_data`). The map file is an ordinary map, and nothing of the mod goes into it. A map with a mod is a StarCraft map in all
  other ways (it is not a Cosmonarchy BW map, mods.md). A project's map has no mod: Convert map to project refuses a map with a mod.
- SCR-45: File > Mod has New map in the tab of a mod and of a map with a mod. File > Open opens a map with the mod there (SHL-157). New map opens the New map page with the
  mod as the Format, by its folder's name. File > Reopen as > StarCraft: Remastered map with mod asks for the folder of a mod. Reopen as StarCraft:
  Remastered map or StarCraft 1.16.1 map opens the map with no mod.
- SCR-46: A map opens with a mod again when the user opened or saved it with that mod on this computer (the setting `ModMaps`: paths, 2000 at
  most, the newest first). Else a map in a mod's folder, or up to three folders under it (a mission's map, SCR-91: seven), opens with that mod: a folder with `arr` or `samase` in it.
  When the mod does not open (its folder is not there, or a file is damaged), the map opens with the game's units, and the status bar and the
  log say so. A save then keeps the map's mod. Reopen as with no mod is remembered too, also for a map in a mod's folder.
- SCR-47: The units are those of the mod's units.dat, also the new ones (261 and up), with their sizes, hit points and flags. The
  entries that stand for "none" (SCR-22) are not in the palette. New units are in the palette's section Extra units. A unit's name comes from the
  mod's `rez\stat_txt.json` (`FIRST_UNIT_STRING-<number>`), else the game's, else "Extra unit #<number>".
- SCR-48: A unit has the picture that the mod's units, flingy, sprites and images.dat give. The mod's `.anim` files are used at the game's own paths:
  an HD file also shows in HD2 and an HD2 file in HD, when the mod has only one of them, and `SD\mainSD.anim` shows in Standard definition. An image above 998 is not in
  mainSD.anim: Standard definition shows its HD art. A new image with no art of its own shows the game's image with the same
  GRP File. A `.grp` file of the mod does not show, because Remastered does not draw it, but for the command icons.
- SCR-49: The palettes, the ranges, the simulation and the unit lists of the map's pages use the mod's values. The unit settings of a map (UNIx) hold the first 228
  units only. The simulation has no units above 227 and
  no other new entries: a new weapon is none, and a new flingy, sprite or image is the game's own of that entry.
- SCR-60: The Maps tab of the Mod page has the maps of the mod as cards with a picture: the map files in its folder, and the ones in the list `.stardraft\maps.json`. A map goes on
  the list when it opens or is saved with the mod. The paths in the list are from the mod's folder when the map is on the same drive, so that the list works on
  another computer with the same folders. A click opens the map with the mod, or goes to its tab. An open map has a border in the accent's color. Add maps, and map files dropped on the tab, put maps on the list and do not open them. Open all maps opens the ones that are not open. Under the mouse a card has Play, which goes to the map's tab and starts the game with
  the map (SCR-52), and a cross for a map that is not in the mod's folder. The cross takes it off the list; the file stays, and it then opens with no mod. A map that is not there
  shows Not found. A list that cannot be read is not written.
- SCR-61: File > Mod > Go to mod, in the tab of a map with a mod, shows the mod's tab, and opens it when it is not open.
- SCR-50: When a `.dat` file, a name, a graphics file or a setting of the mod changes, the open maps with that mod show the change at the next switch to their tab,
  or in a few seconds while they show, also on the map's Data page, whose values are the mod's until the map changes them. The undo steps and the terrain masks of the maps stay.
  A picked unit that the mod no longer has is not picked any more. A save of a map in the mod's folder is no change of the mod.
- SCR-51: View > Graphics > Mod lighting shows the light that mtl puts on the map (`[lighting]`: start, end and cycle), when the mod has mtl
  on. It colors the terrain, units and sprites, and not the glows, the locations and the grid. With Animate units on it goes through
  its cycle at the game's speed; else it is the color of the first frame. It is on at first, and it never is in an exported picture. The `death` setting
  works in the game only.
- SCR-52: Start mod in the tab of a map with a mod saves the map and starts the game with that map (`--map`). The map of a mission is packed first (SCR-361).
- SCR-53: `stardraft-cli --mod <folder>` opens a map with a mod.
- SCR-54: Tools > Edit mod lighting opens the Mod lighting card over a map whose mod has mtl on (other tabs do not have the item, and
  the card closes). It has a slider for red, green and blue (0 to 2 in steps of 0.05; 1 is no change). With Change over time it has two colors and
  the seconds of a cycle: First color is `end`, which the game starts with, and Second color is `start`. The map shows a slider's value while it moves, and the
  color that the mouse is over. When the mouse button goes up, the value goes into `[lighting]` of the mod's `mtl.ini`; the other text
  of the file stays. Undo is the card's own, for the changes made in it. A change is also an undo step of the Mod page, when that page has shown this mod last.
  When the window loses the focus or the card closes with a slider held, its value is not kept. The card never
  adds a plugin and changes none. A file with a problem (SCR-37) is not changed.
- SCR-55: The unit lists of the map's triggers, and the values of a For each unit block, have the mod's named new units (261 and up). The conditions and actions of
  deaths and kills (Deaths, Set deaths, Kill, Most kills, Least kills and the kills leader boards) do not offer them, nor the variable of a For each unit block that has one: the game counts these for its own 228 units
  only. A trigger that has such a unit already keeps it, with its name.

- SCR-176: A mission's folder beside its map can have files of its own: `arr\*.dat` and `samase\mtl_map.ini`. A map's archive can have the same files. They count for that map
  only: the map shows the mission's file, else the mod's, else the game's. Of the `.dat` files, units, weapons, flingy, upgrades, techdata, sprites, orders and portdata
  count, and only when the mod has mtl on with `enable_map_dat_files = true` in `[map]`. A map in the folder of a language (`locales`) has the files at the plain place.
- SCR-177: A mission's `.dat` file is the whole table. A file in the game's format changes the game's entries only: the new entries of an extended mod stay, as in the plugin's source. A damaged
  file gives the mod's values and a line in the log.
- SCR-178: The light of a mission is `[lighting]` of its `mtl_map.ini`; it takes the place of the whole section in the mod's `mtl.ini`, and a key that is not there has the plugin's default (white, no cycle), as in the plugin's source. Edit mod lighting on such a map changes the
  mission's file and not the mod's. A light in a map's archive shows, and Edit mod lighting is not there for it.

### Sounds

- SCR-170: The sounds of Remastered are in `rez\sfx.json`, not in sfxdata.dat. The number of a sound is its place in the groups of `original`, in the order of the file. The first 1144 are those of
  sfxdata.dat, with the same values. The groups of `scr` (the announcers) have no numbers and do not show.
- SCR-171: A mod's `rez\sfx.json` replaces the game's: it is the whole list, with the mod's sounds at the end. A mod with no such file has the game's list. In a mod, and on a map with a mod, each place that
  shows a sound uses this list for the name and for Play: SFX data, the fields of units, the steps of a script, the lists to choose from, and References. The sound itself is the mod's file under `sound\`, else the game's.
- SCR-352: SFX data shows the list of the selected language (SCR-243), and its form has the list of languages: the mod's file of the language, else the one for all languages, else the game's. When another language is selected, the undo steps of the sounds end; a change that could not be saved is lost only when the user says so. For one language, Reset gives a sound the values for all languages.
- SCR-353: A change for one language goes into its own file, a whole list that starts with what its players hear. A mod with no list for all languages gets one in the same change: a copy of its English one, else of the only one that it has (SCR-241), else of the game's, so that the other players keep theirs. A change for all languages starts in the same way from the only list that the mod has. The versions before are kept (SCR-87). A change for all languages
  also changes the values in the languages' own lists that were the same. A new sound goes into all lists of the mod with the same number of sounds, because its number is its place. All files of a change are written, or none (`ModSfxLists`).
- SCR-172: SFX data of a mod has all sounds of the list. Add sound asks for a `.wav` or `.ogg` file and makes a new sound from it, at the end. Replace file does the same for the shown sound only. The file is copied to
  `sound\Custom`, with a number behind the name when another file has it; a file that is in the mod's folder `sound` already stays there. A file that is no sound is refused. Duplicate as new entry makes a copy of a sound. None of these needs the extended format.
- SCR-173: A change is saved at once and can be undone. Undo of a new sound takes it out of the list; its file stays in the folder. The flags that the list does not have (0x04, 0x08, 0x40, 0x80) stay off.
- SCR-174: A change writes only the characters of the changed values: the rest of `rez\sfx.json` stays, byte for byte. A new sound looks as the one before it and has an ID of its own (`SND_` and the file's name). With all
  changes undone, a file that StarDraft made goes again. A file that another program changed is not written.
- SCR-175: A list that cannot be read shows an error, and SFX data has the game's sounds with nothing saved.

### Export

- SCR-10: Export mod writes a copy in a new folder with the mod's name, in the folder that the user selects. Each file is the same, byte for byte, at the same
  path. Files and folders whose name starts with a dot (`.git`) and links are left out.
- SCR-11: The export's folder must be empty or not there yet, and outside the mod's own folder. A mod with no files has no export.
- SCR-12: The export warns of a `.dat` file that is not extended and has a wrong size.

### In the program

- SCR-13: File > Mod has New mod, Open mod, Start mod, Build program, Build program as, Download Samase, Export mod and Open mod folder. Build
  program, Export mod and Open mod folder are gray in another tab, and Start mod also but in the tab of a map with a mod. Start mod and Build program are in the top bar too (SHL-59). New and Open need the
  game's files. A mod's folder also opens from the command line, from a drop on the window, and from Recent projects, where mods are listed too.
- SCR-14: A mod opens in a tab of its own, "<folder> (mod)". A mod that is open already shows its tab.
- SCR-15: A mod's own tab has the Campaign page (SCR-90), the Data workspace, the Files page (SCR-84), the Mod page (SCR-33), the AI Scripts workspace (SCR-40) and Help only. It has no map (maps have tabs of their own, SCR-44): the commands of maps and projects are gray and do nothing.
- SCR-16: The Data workspace of a mod has the ten .dat tabs, Strings, Buttons, IScript, Icons, Wireframes, Interface and Colors. It has no Display and Players
  sections, and no "Not shown on the map" chip.
- SCR-17: In a mod no field is read-only: the reasons of DAT-36 are of EUD maps. The values that crash the game (DAT-113) are refused as in a project.
- SCR-18: Each change is written to the mod's file at once and is one undo step (DAT-40). A value being typed goes into its own mod before a tab switch, a
  close and the end of the program.

## Invariants

- SCR-I1: No file of a mod loses data: a file that StarDraft cannot read in full is never written (SCR-7, SCR-9).
- SCR-I2: The core (`game_mod.cpp`) has no platform calls.

## Deliberate tradeoffs

- The folder is the mod, with no StarDraft project around it, so that other modding tools and version control work on the same files.
- StarDraft does not include Samase: it is closed source and gives no license to share it. The download comes from the repository
  that the loader's topic names for the newest builds. The file in the author's own first post is from 2023.
- StarDraft contains the plugins because nobody publishes 64-bit builds of them, and their license (Apache-2.0) allows it.
- A value with a calculation is text, with the checks of SCR-37. In a condition, only the part with the calculation is text. The lists of `[map]` are only in Edit as text.

## Non-goals

- The other lists in extended `.dat` files, the status panels and program edits of Firegraft (`.fgp`), and Carbot graphics.
  Such files stay as they are and go into the export.
- An icon and a version number for the program (`--pack_icon`, `--pack-version`).

## Code map

- Library: `include/stardraft/game_mod.h`, `src/game_mod.cpp` (`GameMod`), on `DatTable` (data-editor.md). `include/stardraft/sfx_list.h`, `src/sfx_list.cpp`: the list of sounds. `src/dat_extended.cpp`: the
  extended format (`src/data/samase_defaults.inc`: its default values). `include/stardraft/mod_loader.h`, `src/mod_loader.cpp`: the loader. `include/stardraft/mod_plugins.h`,
  `include/stardraft/anim_file.h`, `src/anim_file.cpp`: `.anim` and `.dds.grp` files read and written; `sprite_sheet.h`, `sprite_sheet.cpp`: sprite sheets and `.grp` files made from pictures (the dialog: `core/views_art_sheet.inc`); `mod_art.h`, `mod_art.cpp`: a mod's. `src/mod_text.cpp`: the texts. `include/stardraft/iscript.h`, `src/iscript.cpp`: the animation scripts as text; `src/iscript_plugin.cpp`, `src/plugin_expr.h`: the commands and formulas of aice (the formulas also for mtl). `include/stardraft/mod_files.h`, `src/mod_files.cpp`: the files of the game and the mod, and `.lo?` files. `include/stardraft/mod_languages.h`, `src/mod_languages.cpp`: the languages. `src/mod_plugins.cpp`: the plugins, their settings and iscript.txt. `include/stardraft/mod_data.h`, `src/mod_data.cpp`: the game's data
  with a mod on top (a `FileSource` and a `UnitDataLoader`).
- Core: `apps/editor/core/documents.inc` (`openGameMod`, `activeGameMod`, `gameModCommand`), `data_model.inc` (`loadModTables`,
  `dataSaveTable`), `data_art.inc`, `data_unit_art.inc` and `views_art_sheet.inc` (the graphics), `data_unit_new.inc`, `views_mod_unit.inc` and `views_rows_form.inc` (New unit and its form), `data_wires.inc` (the wireframes, with `src/mod_wires.cpp` and `src/mod_disk.h`), `data_interface.inc` (the cursors, the resource icons and the player colors, with `src/mod_interface.cpp`), `src/mission_map.cpp` (the map of a mission for its campaign), `data_scripts.inc` (the animation scripts), `data_overlays.inc` (the overlay positions), `data_sounds.inc` (the sounds), `views_mod_page.inc` (the Mod page, and the settings of a mission on the Campaign page), `views_mod_settings.inc` (with `views_mod_effects.inc`: the unit effects and the auras; the settings of mtl), `views_mod_words.inc` (the words of its conditions and values), `views_mod_campaign.inc` (the Campaign page, with `src/mod_campaign.cpp`), `views_mod_story.inc` (its story texts, with `src/mission_story.cpp`), `views_mod_language.inc` (the list of languages), `views_mod_rows.inc` (its choices and what is available, with `src/mission_choices.cpp`; the look of a block is `views_block_rows.inc`), `views_mod_values.inc` and `saved_values.inc` (the saved values, on its page and in the triggers of a mission, with `src/campaign_values.cpp`), `views_mod_home.inc` (the Overview and the saved values on the Mod page), `views_mod_lens.inc` (its changes, with `src/mod_changes.cpp`), `src/firegraft.cpp`, `src/ui_screen.cpp`, `apps/editor/sdl_script_text.inc` (the script text), `views_mod_files.inc` (the Files page), `views_mod_screens.inc` (the Screens page), `menu_model.inc`, `views_mod_page.inc` (the Mod page), `mod_maps.inc` (maps with a mod, the light), `views_ai_scripts.inc` (`aiSaveMod`).
- SDL program: `apps/editor/sdl_project.inc` (the commands), `sdl_light_card.inc` (the Mod lighting card), `sdl_data.inc` (the form in a mod), `sdl_data_art.inc` (the Graphics section), `sdl_data_wires.inc` (the Wireframes tab), `sdl_data_interface.inc` (the Interface and Colors tabs), `sdl_data_sounds.inc` (Add sound, Replace file), `sdl_data_scripts.inc` (the script's menu and text), `sdl_script_blocks.inc` (the steps as blocks), `sdl_script_plugin.inc` (the sentences of aice's commands), `sdl_data_overlays.inc` (the Overlay positions section), `sdl_mod_files.inc` (the Files page), `sdl_pending.inc` (`setWorkspace`).

## Tests

- `tools/tests/game_mod_test.cpp`: each value of each `.dat` changed, saved and read back; the files that stay; the extended format; the plugins; another
  program's change; the export's files; a map's data with a mod (names, sizes, a new unit, its art, the light), and a mission's own files; the settings of a mission on top of the mod's. With an install folder it also uses the game's own files.
- `tools/tests/mod_expr_test.inc` (in `game_mod_test.cpp`): 434 conditions, read as parts and changed in each way that the editor can; a reader of the test gives the value of each text before and after.
- `tools/tests/sfx_list_test.cpp`: the list of sounds read, changed and written, and the lists of the languages; with an install folder the game's list, and with mods' folders their lists and missions.
- `tools/tests/anim_file_test.cpp`: the graphics files read, written and changed; with an install folder also the game's own, and a mod's art and icons.
- `tools/tests/mod_wires_test.cpp`: wireframes as strips and back, one changed cell, an ordinary picture, a new one, a copy, a damaged file, the classic files; with an install folder also each wireframe of the game.
- `tools/tests/mod_interface_test.cpp`: a picture in all sizes of a cursor and of the icons, one frame and all, Reset, a size that is missing, damaged files; the player colors read, changed and reset, also with more colors and rows; with an install folder the game's own files, and that the colors to choose from are the same in all tilesets.
- `tools/tests/iscript_test.cpp`: scripts as text and back, a change of one that leaves the others, what is wrong and in which line, aice's commands and their changes, the files for pictures (more than 64 KB, a problem in one script); with an install folder each script of the game, and a mod's files.
- `tools/tests/ui_screen_test.cpp`: screens and texts read, changed and written, damaged files, the places of animations; with an install folder each screen of the game.
- `tools/tests/mission_story_test.cpp`: story texts read, changed and written back, and a user's picture in a mod; with an install folder and mods' folders each story text there.
- `tools/tests/mod_languages_test.cpp`: which file counts in a language, and changes for one and for all, with Korean, Chinese and Russian texts: lists, story texts and maps, with data made up in the test.
- `tools/tests/mod_files_test.cpp`: files replaced, reset and put back, which versions stay, names that leave the folder, `.lo?` files; with an install folder the pictures and overlay files of the game.
- `tools/tests/campaign_values_test.cpp`: the list as text and back, triggers with their hidden parts and without, conditions of mtl with the part of SCR-333 and without, clashes, and the script. The test runs the script and the triggers as the plugin and the game do, over
  more missions: the first start, a choice, a lost mission, an old saved game, a new name, the largest values.
- Snapshot cases in `tools/sdl_snapshots.py`: `mod-values` and `mod-values-*` (`tools/tests/data/values-mod`), `mod-story` and `mod-story-*`, `mod-language` and `mod-language-*`, `mod-screens-language` and `mod-screens-language-*` (`tools/tests/data/lang-mod`), `mod-screens` and `mod-screens-*`, `mod-files`, `mod-files-replace`, `mod-files-reset`, `mod-files-wrong`, `mod-overlays`, `mod-overlays-all`, `mod-graphics-frame`, `mod-icons-menu`, `mod-fields-*`, `mod-scripts-*` (`mod-scripts-large`: more than 64 KB), `mod-lens` and `mod-lens-*`, `mod-script`, `mod-script-edit`, `mod-script-copy`, `mod-sound-add`, `mod-sound-language`, `mod-sound-language-back`, `mod-graphics`, `mod-graphics-export`, `mod-sheet`, `mod-sheet-*`, `mod-icon-new`, `mod-wireframes`, `mod-wireframes-drop`, `mod-wireframes-new`, `mod-wireframes-reset`, `mod-wireframes-wrong`, `mod-wireframes-unit`, `mod-interface`, `mod-interface-drop`, `mod-interface-all`, `mod-interface-undo`, `mod-interface-reset`, `mod-interface-icon`, `mod-colors`, `mod-colors-pick`, `mod-colors-set`, `mod-colors-undo`, `mod-colors-reset`, `mod-data`, `mod-data-edit`, `mod-data-typing`, `mod-data-add`, `mod-page`, `mod-page-edit`, `mod-set-general`, `mod-effects` and `mod-effects-*` (`tools/tests/data/effects-mod`), `mod-set-auras`, `mod-set-tooltips` (`tools/tests/data/settings-mod`), `mod-ai`, `mod-newmap`, `mod-buttons`, `mod-buttons-extend`, `mod-buttons-wheel`, `mod-buttons-keys`, `mod-buttons-menu`, `mod-buttons-set`, `mod-requirements`, `mod-requirements-menu`, `mod-maps`,
  `mod-mission-settings` and `mod-mission-settings-*` (`tools/tests/data/settings-mod`, `tools/tests/data/mission-settings`), `mod-group`, `mod-group-fold`, `newpage-mod`, `map-mod`, `map-mod-nolight`, `map-mod-lightcard`, `mod-page-colors` (`tools/tests/data/light-mod`).

- `tools/tests/ai_script_test.cpp`: the long form, lists of units, the conditions of idle_orders and more than 64 KB, with data made up in the test.
  `--mod <folder>` (more than one can be given) does the same with a mod's own files: each script reads, builds, and reads the same again.

## Open questions

- Tried in the game: saved values (SCR-320 to SCR-339). They are there about 5 seconds after the mission starts at the latest. A script that a person's player starts does not run; one that a computer player starts does, also when it has no units. A trigger does not change the counts of players 9 to 12. A change is in the bank file at once, a change
  in the trigger with Victory too, and the next mission and the next start of the game have it. A choice counts at the start, and a unit effect with a value works. Not tried: a restart after a defeat, and a saved game.
- aise has one bank in memory for all scripts. A mod with scripts of its own that load a bank once and save it later must load it again before each change: the script of the saved values loads another bank over it.
- Not tried in the game: the amounts (SCR-390 to SCR-393). The unit test runs their triggers with the script in a small model of the game.
- The dynamic triggers of a mission (TRG-112) do not offer saved values. A campaign mission needs plain triggers (SCR-328), which the Classic triggers page has.
- Tried in the game: settings of one mission (SCR-300 to SCR-309), with a light and a color, which other mods and missions do not get; script steps (SCR-310 to SCR-318), with an explosion and a new unit; unit effects and auras (SCR-340 to SCR-348), with colors by hit points and an aura that heals. Not seen: a supply maximum, and a step that adds hit points.
- Not tried in the game: the seconds of the larva and creep timers (SCR-341). They follow mtl's source and the steps in which the game counts a building's second order.
- Tried in the game (1.23.10 with Samase 0.10.28): the mission list and its order, the N-th name of `rez\gluHist.json` from 1, a changed name in the menu, the story page, and the choices of `briefing.ini`. `deaths` and `spawn` count players from 1, and `upgrade_availability` and `tech_availability` work in a choice. The game reads `briefing.ini` at each start of a mission from the menu, but Restart mission keeps the first values. A file that is new in the mod counts only after a restart of the game.
- Tried in the game: a map in a StarCraft campaign. VER 206 goes back to the menu with no message. VER 63 opens the briefing, but Start says "Error loading scenario file." VER 63 with IVER, UPGR, PTEC, UNIS, UPGS and TECS beside the other sections plays. In a Brood War campaign VER 206 plays. A map of VER 63 with Brood War units plays without them. One with the tileset Desert goes back to the menu of the campaign. Not tried: VER 64, and Brood War units and AI scripts in triggers.
- Tried in the game: `staredit\availability.ini` does nothing, and the loader never asks for it.
- Not known: names after the game's 87 in `rez\gluHist.json` (a text number that is not there can stop the game); so StarDraft adds none of these.
- Tried in the game: missions 66 and 67 play, with their names, texts in `rez\pre_mission.txt` and maps. A victory goes on to the next line of the list, an added cinematic plays, and the progress is kept.
- Tried in the game: the list of missions shows the ones with a number up to the player's progress, which is one mission number for each campaign. A new player starts at the first line, with no list. So a mission with a high number shows only after the player got to it, and from then on the missions with lower numbers show too, also the ones that the player did not get to.
- Tried in the game: a Victory with player 1 alone on the map is a draw, and the same mission starts again. With a computer player (own force, a start location, a unit and a building) it is a victory.
- The numbers of the 15 videos and their names come from the game's own list. The game has more videos (such as the ones before a campaign), but their numbers are not known.
- mtl looks for a mission's race only up to the first line of a campaign without a name (0), so the race of a mission after such a line can be ignored.
- Not known: whether the loader takes an `.xml` before the `.json` for `rez\RC3` too. The Screens page does not look for one.
- Not tried in the game: a mod with files for one language. Not known: in which order the loader asks the other languages, whether an empty plain list keeps the other languages' lists away, and whether the game adds its own texts to a list in `locales` as it does for the plain one (SCR-244 writes them all when it can).
- The first change of `rez\stat_txt.json` for all languages has all of the game's English entries (SCR-63), so players of other languages get these too.

- Not tried in the game: a story text that StarDraft changed, a picture of the user's in one, and a video on a screen of 4:3. That a page takes the settings of the page before it, that the text starts at the top left of its rectangle, and that `DISPLAYTIME` is in thousandths of a second come from the game's own files. The unit of
  `FADESPEED` is not known (the game's files have 100 only), and `rez\pre_mission.txt` comes from a released mod.

- Tried in the game (1.23.10, Samase 0.10.28), on the main menu: without a button of the game (ID 16) or a text (ID 9) the game crashes when the screen opens. The same control without `WS_VISIBLE` is fine. An added control with a free ID below 0 is fine and
  shows. An added button with the ID of the game's button, and without the game's own, does its job (it opened the credits). So do a copy of Exit (ID 2) with its parts, and a plain button with that ID and no parts: both exit. Plain buttons for Single Player (3) and Multiplayer (4) work too. The game hides the other Single Player button (21) by itself, also a plain one in its place. Not tried: the other screens and types, a missing control with an ID below 0, a button with only some of the parts, and a control of another type with the ID.
- Not tried in the game: which text size and plate the game has for each screen.

- Not tried in the game: a file in the long form that StarDraft wrote. It follows aise's source and the files of released mods.

- Tried in the game (1.23.10.13515, Samase 0.10.28): a mod with a classic units.dat, and one with the whole extended set (SCR-32), play with their new values. An extended
  file that StarDraft makes has minor version 10.
- Tried in the game: a mod with a changed button set and a changed requirement list, both written by StarDraft, starts and plays with a map. Not
  looked at there: the changed buttons on a selected unit.
- Not tried in the game: a changed or a new wireframe. Not known: how the game colors a wireframe of four shades by its health (the preview uses one color for the four), what
  the last cell of the set Single is for, and whether the game reads group and transport wireframes above its own 131 and 106.
- Tried in the game (1.23.10, a campaign mission), in HD and SD: a changed cursor and resource icon show, and `game\tunit.pcx` gives the units their color. A changed `tileset\*\ofire.pcx` does not change the fire on a building
  (SCR-295). On the minimap the player's own units are always the game's green, also with every color of `game\tminimap.pcx` changed. Other players' units take their color from it; with ally and enemy colors on (Shift+Tab) the game uses its own.
- Not known: whether the colors that players select before a game go before both files, and which point of a cursor clicks. The score screen has minimap colors of its own (`glue\score*\tminimap.pcx`), which no page edits but Files.
- Tried in the game: aise's print, bank and deaths commands (a bank value kept over three games), mtl's lighting and a map's units.dat, and
  a changed iscript.txt. The other commands and settings follow the plugins' sources and were not tried one by one.
- Tried in the game: a unit made with New unit from the Marine, made at the Barracks. Its button shows and works with its hotkey, and the unit comes out. The button did not show while it was the last one of its set (DAT-71). Not tried: a unit of a Larva or a worker.
- Tried in the game: a map made here with a unit 261 whose flingy, sprite and image are new entries and whose art is `anim\main_999.anim`, started
  with `--map`. The unit stands there with that art. The ground in mtl's light has the colors of SCR-51 (24.7, 30.1, 37.1 in the game; 24.7, 29.8, 36.8 here).
  Not tried: whether the game shows the name `FIRST_UNIT_STRING-261`, or `FIRST_UNIT_STRING_261` in a `stat_txt.xml`.
- Tried in the game: an image moved by a script (the IScript tab), SD pictures imported into `SD\mainSD.anim`, and an overlay file with a moved point. All show as set.
- Tried in the game: triggers with unit 261. Create unit, Command, Bring, Give units, Kill unit at location and Remove unit at location work. Deaths does not
  count a dead unit 261, and Kill reads a wrong number. Set deaths and then Deaths agree, but they write and read outside the game's table. Not
  tried: Move unit, Order, the Modify actions, and the leader boards (no clear result).
