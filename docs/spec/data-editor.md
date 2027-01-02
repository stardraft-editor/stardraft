# Data editor

The Data workspace edits the game's data of an EUD project: the .dat files, the game's strings, the requirements, the
button sets and the units' status panels and wireframes. This spec says what it does. Rule numbers (DAT-n) keep their
number for life. Paths are relative to the repository.

## Purpose and users

The Data workspace lets a user change how the game works (a unit's hit points, a weapon's range, a button's place)
without writing memory code. Each change is stored in the project, and Build turns it into epScript that the map runs
at its start.

- **New EUD mappers** need a form that explains each value: its name, the entry that a reference points to, the value
  in a unit that they can read (seconds, tiles, hit points), a help page, and a picture where one helps.
- **Experienced EUD mappers** need the raw values one step away, a table of many entries, copy and paste, CSV, and
  generated code that is clean and the same each time.
- **Modders** (later) need data that comes from the game's files, not tables by hand (PRINCIPLES.md, "Rules come from
  the game's data").
- **Classic mappers** (melee and UMS) do not use this workspace. A classic map has the Map data page instead (unit,
  upgrade and tech settings that the map stores). That page is not in this spec, except where it shares code.

## Behavior

### Workspace and tabs

- DAT-1: The Data workspace edits the data of the open EUD project, or the .dat files of a game mod (game-mods.md, SCR-16). A classic map has no Data workspace in its rail: it
  has the Map data page. A Cosmonarchy map has both (mods.md, MOD-121).
- DAT-2: With no project or game mod open, no table loads. The form shows no entry and the References panel shows nothing.
- DAT-3: The tabs are the ten .dat files in this order: Units, Weapons, Flingy, Sprites, Images, Upgrades, Tech data,
  Orders, SFX data, Portraits. Then come Strings and Buttons (`datTitle`, `tabTitle` in `core/data_model.inc`).
- DAT-4: A tab shows its icon and its name, not its number of entries. The entries are the schema's: units 228, weapons 130, flingy
  209, sprites 517, images 999, upgrades 61, tech data 44, orders 189, SFX data 1144, portraits 220. Buttons has 250
  sets. Strings has as many entries as stat_txt.tbl has strings.
- DAT-5: When the tabs do not fit before the arrows, the strip drops the icons, then takes room between the names, then cuts the names short. No tab is
  under the arrows (`dataTabLayout`).
- DAT-6: A tab with at least one changed entry shows a green dot.
- DAT-7: A tab remembers its open entry. A tab switch brings back that entry and puts the list and the form at the top.
- DAT-8: Strings count from 1, as the game's references to them do. String 0 means "none" and has no row.
- DAT-9: The workspace has the tab strip on top. Under it, from the left: the entry list (search box and Changed
  toggle on top), the entry's form, and the References panel. The edge between the list and the form can be dragged.
- DAT-10: In a narrow window the References panel narrows so that the form keeps 400 px at scale 1. When the panel
  would be less than 160 px wide, it goes away.
- DAT-11: Back and forward arrows (and the mouse's back and forward buttons) go through the places looked at. A place
  is a tab and an entry. At most 200 places are kept. A new place clears the forward places. Back and forward record
  no place themselves.
- DAT-12: Entry and Table switch (icons at the right of the tabs; Ctrl+E) shows the entry's form or the Table view. The
  Table view exists for the .dat tabs and Strings, not for Buttons (`sdlDataTableTab`).

### The entry list

- DAT-13: A row shows the entry's number, its picture, its name, a pin when it is pinned, and a green dot when it
  differs from the game. An entry with no name shows "#n".
- DAT-14: A unit's picture is its command icon (or its sprite). A weapon, an upgrade and a tech entry show their Icon
  field. An order shows its Highlight icon. A Buttons row shows the picture of its unit. Strings have no picture.
- DAT-15: The search box matches the entry's number and name, fuzzy. Its cue says "Search <tab>". A tab switch clears
  it.
- DAT-16: The Changed toggle shows only the entries that differ from the game. The status line says "Showing changed
  units only" or "Showing all units".
- DAT-17: A click selects one entry. Ctrl+click adds or removes one. Shift+click (and Shift+Up, Shift+Down) selects the
  rows from the anchor. Ctrl+A selects every row. Up, Down, PageUp and PageDown move the selection by 1 and by 15.
- DAT-18: Right-click on an entry opens its menu: Copy values, Paste values, Paste everything (units only), Reset to
  the game's values (gray when nothing changed), and Pin to top (Unpin). A pinned entry also has Move up and Move
  down. With 2 or more selected entries, Pin works on all of them.
- DAT-19: Pinned entries come first in their list, in the order they were pinned. They are stored in the user's
  settings (`DataPins/<table>`), not in the project. Test runs and snapshot runs do not read or write the pins.
- DAT-20: Copy values takes every field that the entry has. Paste values goes to an entry of the same .dat only, and
  skips fields that the target does not have. Ctrl+C and Ctrl+V do the same for the open entry. The clipboard is one
  for all map tabs, and it is shared with the Map data page of a classic map: a unit, upgrade or technology copied on
  one pastes its Map data values (hit points, shields, armor, build time, costs; the upgrade and technology costs,
  times and energy) onto the other, in either way (Discord feedback #345). A copy from Map data has no display or
  buttons for Paste everything.
- DAT-21: Paste everything (units) also gives the copied unit's status panel, wireframes and button set to the target.
  A function or wireframe that is the target's own is not stored as a change.
- DAT-22: Reset to game values puts the stock value back in every field of the entry. On one of several selected entries it
  resets all of them (the item says how many), in one undo step.
- DAT-23: A double click on an SFX data row plays or stops its sound.

### The form

- DAT-24: The form shows the schema's sections in order, and each section's fields in their order. The Units form also
  has the Display section. Units, Upgrades and Tech data also have the Players section. Units, Upgrades, Tech data and
  Orders have a Requirements section.
- DAT-25: The form has two columns when the fields (at most 650 px) and the pictures (at least 160 px) both have room:
  fields at the left, pictures at the right. Else it has one column, with the pictures under their section's fields.
- DAT-26: The control follows the field's type. A flag field is a grid of check boxes. A fixed list of yes/no bytes is
  one check box ("Yes (n)" when the byte is more than 1). A reference or a choice is a dropdown. All other fields are
  number boxes.
- DAT-27: A dropdown shows the entry's picture, its name and its number; in the open list the number is before the name
  (`0 • Terran Marine`, as in the trigger lists: TRG-231). A reference list ends with "None" (the value
  equal to the entry count) when the field can hold that value. Choices come from the field's value names. Iscript ID
  lists the scripts of iscript.bin by name. Rank/Sublabel lists the game's titles ("Private" to "Admiral"). Icon and
  Highlight list the command icons. Graphics of units.dat, Sprite and Image File have no "None" (DAT-113).
- DAT-118: The fields that hold the number of a text or a file have a dropdown too: Label, Target Error Message and Other
  Rank Text list the strings, GRP File and the overlay fields the files of `images.tbl`, Portrait File those of
  `portdata.tbl`. Sel.Circle Image lists the selection circles (images 561 to 570) and keeps the number from 561.
  Right-click Action, Unit Direction (degrees; 32 is Random) and the AI Internal flags have names, as in the help pages.
- DAT-119: A field that can be below 0 shows and takes a number with a sign. Its hex form is the bytes. Beside a number
  is its value in the unit that says more (`datConvertedText`), only where a source proves the unit.
- DAT-28: The mouse wheel over a dropdown steps through its values, but not while the form scrolls (SHL-142). This is so for
  each dropdown of the workspace, also those of the Buttons, Strings, IScript and Images tabs and of the requirements. A
  list opens under its field.
  In the list of a field's options, a typed number finds the option with that value, selected first; Enter picks it.
- DAT-29: An open button beside a reference jumps to the entry that it points to (`dataFieldTarget`). An SFX reference also
  has a play button. Rank/Sublabel opens its string. In a mod, Icon, Highlight, Command Icon and Iscript ID open their tabs,
  and a graphics or overlay file opens in the Files page.
- DAT-30: A number box takes a decimal number or hex (`0x`). A value above the field's maximum becomes the maximum.
  Enter commits, Esc cancels, Tab goes to the next value box (Shift+Tab to the one before), and leaving the box commits.
  Text that is not a number keeps the old value and the status says "Not a number".
- DAT-31: The arrows of a number box, and the mouse wheel over it, step by 1 (Shift: 10). The numbers that are no .dat
  field (the number of a requirement) are the same boxes, and show their range while one is typed.
- DAT-32: Hit points of units.dat (no flags) are shown and typed in whole hit points, with up to 3 decimals. The stored
  value is 256 times that (`datShownScale`). The note says "stored as n".
- DAT-33: A field with a unit that is difficult to read shows the converted value after the raw value, for example
  "= 15 s (fastest)". At Fastest a frame is 42 ms (`include/stardraft/game_time.h`). The list of conversions is `kRows` in `src/dat_units.cpp`.
  The field's help page says the same.
- DAT-34: The note after a value gives the name of a choice, the name of the entry that a reference points to, the
  icon's name, the iscript's name, a rank's title, or a label's text in quotes ("None" for 0).
- DAT-35: A value that differs from the game has a green label and a green value. A changed entry shows
  "changed · Reset" under its title. Reset puts the whole entry back.
- DAT-36: A field that a map cannot change is read-only: it is gray, a click does nothing, and its tooltip says why.
  These are: the fields marked read-only in the EUD book (the `readOnly` set in `core/data_model.inc`), the fields that
  stop the map (DAT-95), and a field with no known address in the game's memory. Its right-click menu has Copy and
  Reset, not Paste. Pasting a whole entry leaves such fields as they are.
- DAT-37: Right-click on a field opens Copy, Paste and Reset to game value. Paste works for the same field of the
  same .dat.
- DAT-38: The row under the mouse shows a help icon at the label's end. A click on it, and F1, open the field's help
  page (`website/help/<dat>-dat.html`, anchor from the field's name). F1 uses the field under the mouse, else the field
  clicked last. The right-click menu of a field in the form, and of a column's heading or cell in the Table view,
  has "Help for <field>" when the field has a help page; it opens that page at the field.
- DAT-39: A unit, weapon, upgrade, tech and order entry shows Rename (the pencil after the name). After it, the jump
  icon opens the name's string in Strings; its tooltip has the string's number. Rename opens the game text pop-out for
  that stat_txt.tbl string. A unit's name string is its number plus 1. The others take the string from their Label field.
- DAT-110: A unit that the map gives a name of its own (the map's unit settings, as maps from other editors have) shows
  that name in the game. Its Rename changes that name in the map, as one undo step of the map, not the stat_txt.tbl
  string; an empty name gives the game's name again (feedback #349).
- DAT-40: Each change of a value is saved to the project at once. It is one undo step.
- DAT-41: Labels and section names show in sentence case (`datLabel`). The schema's names stay as they are for code,
  CSV files and tests. On a Cosmonarchy map, a weapon's Damage bonus shows as Armor penetration, because the mod uses the
  value for that (`cmbwArmorPen`). Map data has the same name there in place of Bonus. Test: `cmbw-data-labels`.

### The Table view

- DAT-42: The Table view has a row for each entry that is selected in the list (when 2 or more are selected), else for
  each row of the list. Its columns are the name, then each field in the form's order. A flag field is one wide column:
  its value in hex, then a check box for each flag.
- DAT-43: A cell is a number, a dropdown value, a check box, a set of flags or a name. A click selects a cell. Shift+click
  selects a rectangle. Ctrl+click adds one. A column header selects the column and a row number selects the row.
- DAT-44: Typing in the selected cells puts the value into each of them. The value goes through the same rules as the
  form: kept inside the field's range, a dropdown takes its number or the name of a value, a check box takes 1, 0, yes,
  no (and true, false, x, on, off). Empty text changes nothing.
- DAT-45: Typing "+10", "-10", "*1.5" or "/2" changes each selected number by that step. The result is rounded and
  kept from 0 to the field's maximum.
- DAT-46: A cell for a field that the entry does not use, or a read-only field, cannot change.
- DAT-113: A value that crashes the game, or with which the game cannot make the unit, is not set, and the status says
  why. The lists show it only when the entry has it now, a paste and a CSV import leave it out, and the CLI
  refuses it (`DatSchema::badValue`,
  tried in the game test tool): Explosion Type 19, 20, 23 and above 24; Sight Range above 11; an Iscript ID that iscript.bin
  does not have; a Graphics of units.dat, a Sprite or an Image File past the end of its table. An entry's own game value
  is permitted (Mind Control, Feedback). A project that has such a value (from an older version or an import) keeps it
  in the map, and Build's notes name the field and the entries.
- DAT-122: Values that are fine alone, but crash the game or stop a unit together, are set, and the problem shows
  (`DatChecks`). It shows under the changed values that make it, once for each entry: red for a crash, orange for the others. When the open entry
  is not the unit or weapon with the problem, its name comes first. Build's notes, `check` and `project-data-apply` of the CLI
  give the same texts; a crash is an error in `check`. The build does not stop. Only EUD projects have the checks (a mod
  has its own scripts). Values that nobody changed make no report, and the game's own data has no problem. The checks read
  what each script of iscript.bin does; there is no list of IDs. A unit or weapon with a crash shows only that.
- DAT-123: A crash: a script that changes a unit runs where no unit is (before a unit is ready, in a sprite after its first
  tick, in a bullet, where only `sigorder` and `domissiledmg` are fine); a script that needs an overlay file the image does
  not have, or a subunit on an image with no Special Overlay file; the main image of a unit ends in an animation other than
  Death (the checks follow Init, Death, walking, attacks, Cast Spell and the building animations, and only Init of a weapon); `switchul` in an overlay; an overlay that has no Death animation and does not end by itself; draw function 11, and
  draw functions 2, 4, 5 and 7 in a sprite, and 4 and 7 in a bullet. The checks use the game's own GRP and overlay files, because Remastered does
  not take other values for them.
- DAT-124: A warning: a unit that cannot move, attack or cast spells, because its script has no animation for this (or no
  `move` command with Movement Control "iscript.bin control") or Use Full Iscript is off; a unit that stays on the map after its
  death (no Death animation); frames that the image does not have. A unit that could not do it in the game's data has no
  report, except for a new weapon with the usual attack order.
- DAT-47: Delete puts the game's value back into the selected cells, also into a read-only field. Ctrl+D copies
  the top cell down.
- DAT-48: Copy gives tab-separated text, as spreadsheets do. The menu can also copy with a row of column names, or as
  CSV. A paste whose first row names columns puts each column into the column it names.
- DAT-49: Export CSV writes a UTF-8 file with a byte order mark. Import CSV finds the separator (tab, semicolon or
  comma) from the first line, matches the rows by "id" and the columns by name, and leaves empty cells alone. The CSV
  names are the schema's names in lower case with "_" (`hit_points`). They do not change with the language.
- DAT-50: Each paste, typed value and import is one undo step.
- DAT-51: The Name column of the Units table changes the unit's name string. The names of other .dat files cannot be
  edited in the table.
- DAT-52: The table's layout (hidden columns, column order and widths, sort) is stored in the project in
  `dat/table_view.json`, by CSV column name. The name column always shows, first.
- DAT-111: The Map data page of a classic map has the Table view too (Form | Table, Ctrl+E), with the tabs Units,
  Weapons, Upgrades and Technologies. Weapons is in the Table view only. Its rows are the weapons (100 in a map that is
  not Brood War, else 130), and its columns are the values that the map holds for a weapon: Damage Amount and Damage
  Bonus. The game uses the map's values of a weapon only for the units with their own settings, so a change to a weapon
  gives its own settings to a unit that uses it. A weapon that no unit uses cannot change. A row's number opens the
  form of the unit that holds the weapon's values.
- DAT-112: The columns of the Map data tables have the names of the Data workspace's fields for the same values
  (`hit_points`, `shield_amount`, `mineral_cost`, `research_time_base`, `damage_amount`, ...), and hit points are in the
  same unit. Thus a CSV file or a copy with column names from a classic map goes into an EUD project's Data table with
  no column left out, and back (Discord feedback #348). `--check classictable` lists each table's columns and finds
  each in the Data table.

### References

- DAT-53: The References panel at the right lists every entry that points at the open entry, grouped by its .dat, each
  as a link with its picture. A click opens that entry. The panel shows "References" with a count.
- DAT-54: "Used by" lists go only into the References panel, never into a form (UX-16).
- DAT-55: A .dat entry's references are the fields whose reference is that .dat and whose value is that entry. An entry
  does not refer to itself. A sprite's Sel.Circle Image refers to image 561 + its value (DAT-118). Also
  counted: requirement lists that name the entry, and buttons whose condition or action takes it.
- DAT-56: A string's references are the unit that it names, the Label and Target Error Message fields that use it, and
  the buttons that show it.
- DAT-57: The Strings and Buttons tabs of a project also show References. The strings page of a classic map uses the
  same panel (`DataRefsPage`) for the uses of a string.
- DAT-58: The references are made again after each change (`dataRefs` keys its cache on the entry and the edit count).

### Strings

- DAT-59: The Strings tab edits the game's stat_txt.tbl. Only the strings that differ from the game are stored, in
  `dat/strings.json`.
- DAT-60: A string's text is kept as bytes. Control bytes (colors, line ends) show as `<XX>`, and a "<" that could be
  read as a code is `\<`. A text that did not change keeps its bytes.
- DAT-61: The editor is the game text editor: Preview (the text in the game's colors, lines aligned as the game aligns
  them) and Raw (the codes). The palette is the in-game one. The Strings page also has a "Game preview" box.
- DAT-114: In the game text editor a color and an alignment are undo steps as typing is (Ctrl+Z, Ctrl+Y), in Preview and in
  Raw. Undo gives each letter back in its color. A change that makes no difference is no step, and so is a color
  picked for the text typed next. The switch between Preview and Raw starts the steps again.
- DAT-62: A button text has a hotkey and a type as its first two bytes. The Strings page shows them as fields (Hotkey,
  Type: Command, Make unit, Upgrade, Use technology, Research technology, Morph unit) and the editor holds only
  the text after them. A commit writes the old prefix first.
- DAT-63: A bar shows how many bytes all the strings use and how many the game has room for. The game copies the
  rebuilt table over its own copy when it fits. When it is larger, the game points to the new table.
- DAT-64: Build refuses a table of more than 65535 bytes (its offsets are 16 bits). Equal strings share their bytes in
  the rebuilt table, as in the game's file.

### Requirements

- DAT-65: There are five kinds of lists: units (to make), upgrades (to research), tech (to research), tech (to use) and
  orders. The game's lists are built into the program.
- DAT-66: A list is set one of four ways: Default (as the game has it), Always (an empty list), Disabled (no list) or
  Custom (its steps). A click on Custom when the list is Custom does nothing. Custom starts from the game's list, or an
  empty one.
- DAT-67: A step is "Must have" a unit or one of the game's opcodes, with its value where the opcode takes one. A step
  with a value shows the entry's name and picture. The steps after a level's start are indented. Changing a step's
  opcode keeps its value when the new value is of the same kind. The list of steps has sections. A step drags to another
  place by its grip. The row under the mouse has Duplicate and Remove.
- DAT-120: The steps of Upgrade levels are in the list only for an upgrade. The wheel never gives "End of the level's list",
  because a list with a wrong end cannot be saved. The drag of a row ends when its list changes.
- DAT-117: The right button on a requirement list opens Copy requirements and Paste requirements, and on a step also
  Duplicate step, Move up, Move down and Remove step. A list with a step for an upgrade's level can be pasted only on an
  upgrade, and one with a step of a mod only in a mod.
- DAT-68: All five kinds share one block of memory. A kind's lists may run into the room of the kinds after it, never
  into the room before its own start. The entries set to Always share one empty list.
- DAT-69: A bar shows the bytes that all lists use and the room. Build stops when the lists do not fit, and the message
  says that room left by one kind is not room for the kinds before it.

### Buttons

- DAT-70: There are 250 button sets. Sets 0 to 227 are the units' sets and take the unit's name. The others take the name
  of the button that opens them ("Terran SCV: Build Structure").
- DAT-71: A set shows a command card of 3 x 3 places (1 to 9, left to right, top to bottom) and a list of its buttons
  in the order that the game checks them. In one place, the first button whose condition holds shows. The game does not
  show a button that is in the list after one of a later place (tried in Remastered), so in a mod each change of a set
  puts its buttons in the order of their places (`ButtonSets::arrange`). A set that nobody changes stays as it is. The sets of a project keep their
  order, because Replace a button (DAT-75) names a button by its number in the list, and Build writes them in the order of the places (DAT-97).
- DAT-72: A click on a place selects its button (again: the next button in that place). A drag moves the button that
  the place shows to another place, also when another button is selected. A click on an empty place adds a button there. A drag in the list, Move up and Move down
  change the order, in a mod only of the buttons in one place. Duplicate and Remove are also row actions. The right button on a row or a place also has Cut, Copy and Paste. The keys are
  Ctrl+D, Ctrl+X, Ctrl+C, Ctrl+V, Alt+Up, Alt+Down and Del.
- DAT-73: A new button takes the first free place (the ninth when all are taken), and the game's default condition and
  action. A duplicate and a pasted button keep their place when it is free, else they take the first free one. Copy button
  from set adds a copy of a button of another set. A copied button can be pasted in the project or the mod that it is from.
- DAT-74: A button has a place, an icon, a condition and an action (each with a value), and two tooltip strings: the
  one shown when the button can be used and the one when it cannot. Its label is the tooltip's first line, or the action's
  name. The tooltip shows the cost line of the button's type (minerals, gas, supply, energy).
- DAT-75: A trigger's Replace a button uses the same button pop-out and the same text form
  ("place,icon,condition,action,conditionValue,actionValue,tooltip,tooltipNotUsable"). The number of a button is its number in the list of the Buttons tab. The first change of a set copies it,
  with room for 32 buttons, and each change writes the game's list again in the order of the places. Each set has a copy of its own. A unit that got another set's buttons from a trigger keeps them: a later change for it starts from them, with that set's numbers. A project whose triggers name the set with a variable has room for 32 of those.

### Units: Display and Players

- DAT-76: The Display section of a unit gives the button set that the unit uses (its own by default), its status panel
  (one of the kinds that the game's code has, as a pair of functions) and its three wireframes (single, group,
  transport).
- DAT-77: The wireframe row of a unit selects the unit whose wireframe it shows (-1: its own). A preview shows each
  one as the status panel shows it at full health (and full shields when the unit has shields) in the art that View
  selects (SD, HD2 or Carbot). A dash means that the game has no such wireframe for this unit. There are 228 single,
  131 group and 106 transport wireframes.
- DAT-78: The Players section shows the map's own settings for each player: a unit's Can build, an upgrade's levels, a
  tech's Available and Researched. The map stores them, not the project's dat files. Each change is one undo step of
  the map.
- DAT-79: Ctrl+Z in the Data workspace first takes back a Players edit, but only while the map's last step is that
  edit. If a Map edit came after it, the Players steps are dropped from the list.

### Pictures and diagrams

- DAT-80: The pictures use the game's art as the game draws it, in the art that View selects (SD, HD2, HD or Carbot).
  They are made on the CPU and kept as a bitmap until the data or the art change.
- DAT-81: An Images entry has an image player: the animation as its iscript runs it, one step every 42 ms, with
  transport buttons, a facing dial, a list of the animations and a timeline. It shows draw functions (cloak, shadow,
  warp, EMP, glow) as the game does.
- DAT-121: With the SD art, the image player, its timeline and the other pictures of an image follow the classic game's
  rules for each draw function, on the tileset's color tables: an enemy's cloak bends what is under it and the player's
  own cloak mixes with it, Remapping 1 to 7 names the color table of function 9, a selection circle is green, function
  15 shows a green box, and a hallucination is blue. With function 9, the player color does not change an image's
  colors, except with Trans 50%. Where the game reads past a color table, the picture is black. Function 9 with
  Remapping None has no color table: nothing shows.
- DAT-82: An entry of Portraits shows its portrait, a video that plays at 10 frames a second. The files are read on the
  main thread and the videos are decoded on another thread. The last 8 portraits stay decoded.
- DAT-83: An SFX data entry has a sound player (play, pause, a waveform with the part that has played, the time) and
  a play button on each sound reference. All of this sound goes through the program's one playback device (AST-18).
- DAT-84: A Units form has a footprint (unit size, placement box, addon), a direction dial, the narrowest gap that the
  unit passes, and ranges (sight, target acquisition, weapons). A weapon has a damage table, ranges, splash, attack angle
  and start point. A flingy has speed over time and the path of a half turn. A Sprites entry shows its selection circle
  and health bar. An Images entry shows what its script uses, and its code with names.
- DAT-85: The parts of a diagram that set a value (a range, a size edge, a direction) set it while the mouse is held.
  The change is saved, as one undo step, when the mouse is let go.
- DAT-86: A range is measured with the game's distance shape, not a circle (OpenBW's `xy_length`), and between units
  from box to box.
- DAT-87: A part of a diagram lights its fields when the mouse is over it, and a chip beside it names the part.
- DAT-108: The image player has a player color (a click gives the next of the 12 players; players 1 to 8 in the open
  map's colors) and a Ground button that puts the open map's terrain under the image.
- DAT-115: In the image player, an attack of the unit whose graphics the image is fires the bullets of its weapon
  (weapons.dat Graphics) at a target: the ring where the user drags it, else a dim ring ahead of the image. The target is
  64 to 96 pixels away, or up to 160 so that a fast bullet flies for two ticks; the middle of the stage is between the
  image and its target. A bullet runs as in the game (`BulletSim`): its place, its flight and its end by Weapon Behavior,
  the offsets, Launch Spin and Remove After, the speed, acceleration and turn radius of its flingy, two bullets with the
  Damage Factor 2, and its hit effect (its Death animation) with its sounds. The values are the project's. An image that
  a unit's sprite makes (the Archon's body, the Missile Turret's turret) fires as that unit. A melee attack, a spell (the
  script's castspell) and a weapon with no Graphics make no bullet. There is no target unit: a weapon that hits an area
  round its target (8) aims at the target, and a bounce (7) ends at the first hit.
- DAT-116: In the image player and its timeline, an attack repeats at the unit's Weapon Cooldown, counted from the start
  of its animation, as in the game (without the game's random -1 to 2 ticks).
- DAT-109: A changed field that the map view does not show (VIEW-72: GRP File, the overlays, the sizes, the placement
  box, the elevation, the health bar, the construction image) has a dim "not shown on the map" chip at the end of its
  row.

### Storage and Build

- DAT-88: A .dat's edits are stored as a complete .dat file, `dat/<name>.dat` in the project, written only when something
  differs from the game. When nothing differs, the file is removed.
- DAT-89: A project file with the wrong size does not load (the error names both sizes). A file that does not load is
  never saved over or removed: the save refuses until a load succeeds, and the user sees an error box.
- DAT-90: The extras are stored as `dat/strings.json`, `dat/buttons.json`, `dat/requirements.json` and
  `dat/unit_display.json`. Each holds only the changes, with a version. An extra that has no changes has no file.
- DAT-91: Build saves every table's edits again and writes `generated/<name>.eps` for each table that has changes. A
  table with no changes has no generated file and no section. The section is added right after `[main]`, before the
  scripts, so that the scripts run with the changed values.
- DAT-92: The code writes memory at map start (`onPluginStart`). One masked `SetMemoryX` writes each dword that holds
  changed bytes. A write of a whole dword is a plain `SetMemory`. Neighboring values stay alone. The writes are sorted by
  address, so the same edits give the same code.
- DAT-93: The addresses are of StarCraft 1.16.1. euddraft maps them onto Remastered.
- DAT-94: The code is for every computer, never a local block. A .dat edit is data that all players must share.
- DAT-95: StarCraft: Remastered stops a map that reads or writes all fields of sfxdata.dat, or SMK Change and Unknown1
  of portdata.dat (measured in 1.23.10.13515). These fields are read-only, in the CLI too. A project that has changes to
  them (from an older version or an import) builds without them, and Build's notes name the fields and the entries.
  Reset takes the changes out.
- DAT-96: The requirements are written as the whole block one time at map start, and every entry's offset every frame
  (`beforeTriggerExec`). Writing only the changed words, with the offsets one time, made a map that stopped the game
  when a unit was selected (feedback #239).
- DAT-97: The button sets are written as a new array for each changed set, with the set's count and address moved to it.
  The buttons are in the order of their places (`ButtonSets::gameOrder`), because the game does not show one that comes after one of a later place (tried in Remastered).
  A unit that uses another set gets that set's count and pointer, read first so that one moved set does not move another.
- DAT-98: The units' status panel functions are written at `0x5193A0 + 12 x unit`. The wireframes go through eudplib
  (SetWirefram, SetGrpWire, SetTranWire).
- DAT-99: The strings are written as the rebuilt stat_txt.tbl, copied over the game's copy, or as a new table that
  `0x6D5A30` points to when it is larger.
- DAT-100: When the game's table for a .dat does not load and the project has edits for it, Build stops. Without edits,
  nothing is lost and Build goes on.
- DAT-101: The Data workspace shows the project's edits as the game would have them: the sprites and images that the
  pictures draw come from the edited sprites.dat and images.dat.

### Undo

- DAT-102: Each saved change is an undo step: the table's bytes (or an extra's text) before and after. The steps of one
  change (a Rename's string and the table) are one group, and Undo takes the group together.
- DAT-103: At most 200 steps are kept. A new change clears the redo steps.
- DAT-104: Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z work while the Data workspace shows. Undo opens the step's tab and entry, saves
  the file again, and the status bar says "Undo: Change Marine (Units)".

### Help pages and text

- DAT-105: Each .dat has a help page `website/help/<dat>-dat.html`. The descriptions use the wording of the Darkened Fantasies
  DAT page (credited), not ASD-STE100. `website/help/values-and-units.html` explains the units.
- DAT-106: Every field of the ten .dat files has its place on its page (`helpFieldTopic`). A field with a typo in the
  schema ("Resarch Time") finds its heading under the right spelling.
- DAT-107: The game's text has two palettes. The in-game palette (messages, unit names, Strings) has the players' colors.
  The scenario palette (briefings, the map's title and description) has pale blue, green, light green, gray, white and red,
  and a hidden code. Code 12 aligns a line right and 13 centers it.

## Invariants

- DAT-I1: No edit is lost. A project file that did not load is never overwritten or removed (DAT-89). A save error shows
  in the status bar and the edit stays in memory.
- DAT-I2: A value always stays inside what its field can hold (`dataApplyValue`, `dataReadEntry`).
- DAT-I3: A stored .dat has the stock file's size. Only complete files are written.
- DAT-I4: Each change is saved at once and is one undo step (DAT-40, DAT-102).
- DAT-I5: The same project gives the same generated code (DAT-92).
- DAT-I6: Data edits are written for every computer. No Data edit goes into a Run local block (no desync).
- DAT-I7: A read-only field cannot be changed from the form, the table, a paste or a CSV import (DAT-36, DAT-46).
- DAT-I8: A table that does not fit the game's room (strings, requirements) stops Build. The game never gets a table that
  it would read wrong.
- DAT-I9: "Used by" lists show only in the References panel (DAT-54).

## Deliberate tradeoffs

- **Raw value first, converted value after it** (DAT-33). The game keeps frames and 1/256 parts. The form keeps the raw
  box for exact work and shows the unit that a user reads. Hit points are the one exception: the box shows whole hit
  points (DAT-32), because "10240" for a Marine is never what a user means.
- **Values commit in the form's own box, not in a pop-out.** TRD-14 asks pop-outs for values inside a sentence. A form
  field is a row with its own label, with Esc to cancel and Undo to restore. Gave up: the OK/Cancel step for each value.
- **A complete .dat file as the project's edit** (DAT-88). Gave up: a small readable diff. Why: the stock file is the
  base, a value is a masked write, and a complete file is simple to load and compare.
- **The requirements write their offsets every frame** (DAT-96). It costs actions in each cycle. A map that writes them
  once stops the game. EUD Editor 3 does the same.
- **The requirement lists and the button sets are built into the program** (DAT-65, DAT-70). The game keeps them in its
  code and memory, not in a file that StarDraft can read. Gave up: reading them from a mod.
- **The sounds are read-only** (DAT-95). One changed value in sfxdata.dat stops the whole map. Build leaves old changes
  out and says so, and does not stop, because the rest of the project is good.
- **Rules from game data** (TRD-6). Names of entries, icons, wireframes and portraits come from the game's files and
  tables, not from lists written for each case, except where the game's data does not hold them (entry names in
  `src/data/dat_names.inc`).
- **The project's files are fixed from 1.0 on** (TRD-5). `dat/*.json` has a version number; files of alpha builds get no migration.
- **Help pages are not ASD-STE100.** They are the Darkened Fantasies descriptions, credited (DAT-105). The program's own
  labels follow the project's text rules.

## Non-goals

- Editing a mod's own data format (.datex) is not done here (the workspace reads `.dat` files only).
- Writing a project's changed .dat files into the map as files. Only the epScript output exists. (A game mod is its .dat files: game-mods.md.)
- Editing the iscript code (in a game mod: game-mods.md, SCR-72 to SCR-81), the GRP frames, or the tbl files of the other tables (images.tbl, sfxdata.tbl, portdata.tbl).
- A line-by-line diff or history view of the edits.
- The classic map's Map data page. It belongs to the map pages (map-view.md).
- Sounds, music and the map's own strings (assets.md).

## Code map

- Library: `include/stardraft/dat_edit.h`, `src/dat_edit.cpp` (schema, table, masked writes, fields that stop a map),
  `include/stardraft/dat_checks.h`, `src/dat_checks.cpp` (combinations that crash the game, DAT-122),
  `src/data/dat_schema.inc` and `src/data/dat_names.inc` (generated), `include/stardraft/dat_extras.h`,
  `src/dat_extras.cpp` (strings, requirements, button sets, unit looks), `include/stardraft/dat_units.h`,
  `include/stardraft/game_time.h` (frames and seconds),
  `src/dat_units.cpp` (converted values, hit point scale), `include/stardraft/portraits.h`, `src/portraits.cpp`,
  `src/smacker.cpp` (portraits), `include/stardraft/bullet_sim.h`, `src/bullet_sim.cpp` (a weapon's bullet, DAT-115),
  `include/stardraft/wireframes.h`, `src/wireframes.cpp`, `src/hd_preview.cpp`,
  `include/stardraft/hd_assets.h`, `src/project_build.cpp` (`writeDatEdits`, `writeExtrasEdits`),
  `src/eud_project.cpp` (`datFile`, `writeGenerated`, `writeGeneratedScript`).
- Core views and model (portable): `apps/editor/core/data_model.inc`, `data_list.inc`, `data_nav.inc`,
  `data_edits.inc`, `data_table.inc`, `data_pictures.inc`, `views_data.inc`, `views_data_workspace.inc`,
  `views_data_list.inc`, `views_data_form.inc`, `views_data_entry.inc`, `views_data_table.inc`, `views_data_refs.inc`,
  `views_data_strings.inc`, `views_data_requirements.inc`, `views_data_requirements_paint.inc`, `views_data_buttons.inc`,
  `views_data_button_pop.inc`, `views_data_display.inc`, `views_data_players.inc`, `views_data_pictures.inc`,
  `views_data_diagrams.inc`, `game_text_model.inc`, `views_game_text.inc`.
- SDL program: `apps/editor/sdl_data.inc`, `sdl_data_extras.inc`.
- Help: `website/help/*-dat.html`, `website/help/values-and-units.html`, `src/help.cpp` (`helpFieldTopic`).

Other files of this area:

- `apps/editor/sdl_classic_table.inc`: Map data's Table view on this system.
- `src/data/dat_extras.inc`: the .dat extras' data (generated; do not edit).

## Tests

- `tools/tests/dat_test.cpp`: every .dat loads; the Marine's values; masked and full-dword writes; save, load and remove of
  edits; strings, requirements, buttons and unit display (code, save, read back); ranks; wireframes; portdata and sfxdata
  memory runs; the fields that stop a map (no code, a note); project build with euddraft; the edited selection circle and Unit
  Direction; the data checks (none on the game's data; each case of `docs/dev/in-game-checks.md`, "Data checks").
- `tools/tests/dat_preview_test.cpp`: the fields that the map view shows and does not show (DAT-109).
- `tools/tests/editor_test.cpp` (`iscriptPlayerTest`, `bulletTest`): the image player's scripts; the bullets of every
  unit's attacks (DAT-115).
- `tools/tests/help_test.cpp`: the pages, their links, the topic of each .dat field, the converted units.
- `tools/tests/portrait_test.cpp`: SMK and WebM portraits (SD, HD2, HD, Carbot).
- `tools/tests/hd_test.cpp`: HD art decoding.
- Snapshot cases in `tools/sdl_snapshots.py`: `data-units`, `data-images`, `data-strings`, `project-data-open`,
  `project-form-*` (`--check dataform`: the form's columns at 1600 and 2560 px and scales 1.5 and 2),
  `project-player-*` (`--check imageplayer`), `data-form-edits`, `data-requirements-drag`, `data-strings-hotkey`, `data-quick-*`, `data-sfx-double-click`,
  `data-undo-history`, `data-map-undo`, `data-map-undo-history`, `data-help-f1`, `data-help-icon`,
  `data-form-units-converted`, `data-form-flingy-converted`, `data-turn-nohandle`, `data-range-handles`,
  `data-picker-typing`, `data-text-caret`, `project-textpop-*`. `--check datatable` checks the Table view.
  `--check classictable` checks the columns of Map data's Table view (DAT-112).

## Open questions

- The Data workspace reads `arr\<name>.dat` only. No code in it reads the mod's `.datex` tables (they are read in
  `src/mods/cmbw.cpp` for other uses). What a Cosmonarchy BW project shows in the Data workspace depends on which `.dat`
  files its game data gives.
- The generated section is inserted right after `[main]`. The code does not say what happens when the user moves or
  edits the `.eds` section order by hand.
- Rules DAT-84 to DAT-87 describe the diagrams from their comments. The exact set of diagrams for each .dat is in
  `views_data_diagrams.inc` only.
