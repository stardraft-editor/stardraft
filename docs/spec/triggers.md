# Triggers

Classic triggers, EUD trigger blocks, the generated epScript, the trigger checks, briefings and the imports from EUD
Editor 2 and 3. Rule prefix: TRG. Older detail: `docs/dev/TRIGGERS.md` (types, effects, file format),
`website/help/trigger-checks.html`, `website/help/values-and-units.html`.

## 1. Purpose and users

Triggers are how a map does things while it runs. StarDraft has two trigger systems and keeps them apart:

- **Classic triggers** (TRIG) are StarEdit's triggers, in a classic map. They are edited on the Classic triggers
  page (workspace `classictriggers`). The map file holds them.
- **EUD trigger blocks** are typed blocks in a project (workspace `triggers`). The project's `triggers.json` holds
  them, and Build turns them into epScript.

Users:

- UMS scenario mappers need classic triggers that are fast to edit, also hundreds of them, with no EUD work.
- Melee mappers and campaign makers need the briefing and the unit, upgrade and tech settings of a classic map.
- New EUD mappers need typed blocks in plain sentences, help on each block, and clear errors.
- Experienced EUD mappers need clean, readable, deterministic code, and raw epScript one step away.
- Mappers who come from EUD Editor 2 or 3 need their trigger code to survive an import.

## 2. Behavior

### Classic triggers

- TRG-01: A classic trigger is 2400 bytes: 16 conditions, 64 actions, the flags, and 28 bytes of players (27 groups
  and the index of the action that runs now).
- TRG-02: A TRIG that is read and written back with no change gives the same bytes. Every byte is kept, also the
  entries after the first entry of type 0 and the bytes after the last whole trigger.
- TRG-03: The conditions (actions) that show are those before the first entry of type 0. `conditionCount()` and
  `actionCount()` give that count.
- TRG-04: Each condition and action has a definition (`classicConditionDef`, `classicActionDef`) that says which
  field each parameter is in, what kind of value it holds, and how the sentence reads. A type that the game does not
  have shows as its number and stays as it is.
- TRG-05: A new condition or action gets the values that StarEdit starts with (current player, amount 0, location
  Anywhere) and the flags that StarEdit's maps have for that type.
- TRG-06: Changing the type of an entry keeps the values that both types have (`retypeClassic*`).
- TRG-07: A condition or action that only an EUD editor makes (a player or unit past the game's lists, a mask) is
  marked EUD (`classicEud`) and keeps its raw value. The page shows "(EUD value)" in its chip.
- TRG-08: A mod's unit types past the trigger groups (ids 233 and up, Cosmonarchy BW) are unit types, not EUD values.
  `classicSetUnitTypeCount` sets the limit.
- TRG-09: The page shows the sentence of an entry as words and value chips. Each chip opens the picker of its
  value's kind. A sentence that starts with a value starts with a capital letter.
- TRG-153: A value of several lines (an epScript action's code) is a chip as wide as the sentence, on lines of its
  own: a line of the value on each row, at most 12 rows (more: the 12th row is an ellipsis), a row too long ends in
  an ellipsis. Another chip wider than the sentence is as wide as the sentence, and its text ends in an ellipsis
  (feedback #354).
- TRG-10: The trigger list shows the trigger's comment as its title. Without a comment it shows the first condition
  that tells something (not Always, not "elapsed time at least 0", not turned off). With none, it shows "Always: " and
  the first action that runs and is not a Comment.
- TRG-243: The Classic triggers page has the Triggers workspace's structure: panes with a line between them. The list is as
  wide as that workspace's tree (one saved width) and looks as the tree: a heading is a folder with its number of triggers,
  and its triggers are a level in. A trigger has no icon, because all of them would have the same one. The compact list has one line for a trigger, without its players.
  Conditions and actions are blocks with the Triggers pane's look, and a long sentence takes more lines. Their color is that
  of the EUD block that uses the same game action. A click on the heading Conditions or Actions folds it, and C or A opens
  it again. A drag of a line changes a pane's width.
- TRG-245: After a condition or an action is added (its link, C, A or Quick add), its first value opens. Enter, a click on a choice or
  Tab takes the value and opens the next one of the sentence (in a text of several lines: Ctrl+Enter); Esc stops and keeps the rest as it is. A list that takes a typed value
  has it as its last row, Use value "5"; a number is selected at once. The value that is there is selected first, so Enter keeps it.
  A value that shows as on and off opens as a list. Select on map stops the chain. A block and a paste open nothing.
  Tests: `cmbw-crig-varname`, `map-classictrig-addkeys`.
- TRG-244: Over the list, a field says whose triggers show: All triggers, or the selected players, with the color of one player. It
  opens a menu: All triggers, the players in the game, All players, and the other players and forces that a trigger has, each with
  its number of triggers and a player's color. A click on a row shows only its triggers and closes the menu. Its check box adds or
  removes it, and the menu stays open; the list follows at once. The list shows the triggers of any selected one, as the trigger's
  Players say: a trigger of All players is not under Player 1. A new trigger is for the selected players. No players shows when a
  trigger has none.
- TRG-11: A trigger's comment is the text of its first top-level Comment action (type 47). An empty text takes the
  action away. A new comment is a Comment action at the end of the list; a full list refuses it.
- TRG-12: A heading is a trigger with only Always conditions and one Comment action that has a text. The list shows
  it as a heading with an arrow. The game runs it like any trigger, and it does nothing.
- TRG-13: The arrow of a heading folds the triggers under it, up to the next heading. The fold state is the page's own
  and is kept by the heading's string id. The map does not change.
- TRG-14: A search shows all triggers, also those under a folded heading. A selected trigger under a folded heading
  stays in the list.
- TRG-15: A folded heading moves together with the triggers under it.
- TRG-16: Add heading makes a trigger with only a Comment action. Its text is a new string of its own, so another
  text with the same words does not fold with it.
- TRG-17: A Cosmonarchy BW map has no headings. Its Comment actions hold mod commands (CRIGs) that the mod runs. The
  page shows each command line as its own row, and writes the rows back into Comments.
- TRG-18: Duplicate makes a copy right after the last copied trigger. A copy has not run: the flags that the game sets
  while it runs are cleared, and "preserve trigger" and "disabled" stay. The copy's texts count as shared.
- TRG-19: Turn off sets flag 8 of the trigger, and the map file has a Never condition in it while it is off: the game clears
  the flag when it loads the map, so the flag alone does not stop the trigger. StarDraft does not show this condition, and
  Turn on takes it out. Other editors show it. A trigger that is off with the flag only (from another editor or an older
  StarDraft) gets the condition when a change to the triggers is saved. With several triggers checked, all go off when the first one is on,
  else all go on.
- TRG-20: Ctrl-click checks a trigger or takes its check away (the first one also checks the selected trigger), Shift-click
  checks the rows from the anchor. An action (turn off, duplicate, delete, copy) works on the checked triggers, else on
  the selected one, in the map's order.
- TRG-21: The player filter shows the triggers that run for one group: players 1-8, all players, or forces 1-4. A new
  trigger made under a filter runs for that group.
- TRG-22: Trigger search matches every word of the query against all the trigger's sentences (units, locations and switch
  names too), also those past the start that the list's line shows, and its players, with no case. Ctrl+F goes to the
  search box; in the Triggers workspace, whose list has none, it opens Find in triggers. The fog of war has Ctrl+F only in
  the Map workspace.
- TRG-23: A condition list holds 16 entries and an action list 64 (more with mod command rows). Add refuses when the
  list is full.
- TRG-24: A change on the page is put into the map with Apply as one undo step (`Editor::setClassicTriggers`). Values
  that the page does not know stay as they are.
- TRG-182: The sound list of Play WAV and Transmission has the map's WAV list, then the sound files in the map that
  it does not name (an imported sound need not be in the WAV list), then the game's sounds. A file is listed under
  the string that has its path (any case); picking a file that no string names makes one, and Apply takes it out
  again when no action uses it.
- TRG-183: The value lists of Dynamic triggers and of their For each lists offer the same values: a location that is
  used and has a name of its own, and Anywhere; the unit types and the groups Any unit, Men, Buildings, Factories; the
  map's sound files in staredit\wav\ (any case). A sound's wait time is its length, for a WAV or an OGG file.
- TRG-184: `stardraft-cli check` checks a project's triggers as Build does: with its music tracks, dot images and AI
  scripts (`projectTriggerMapInfo`). An EUD trigger's switch shows the map's switch name.
- TRG-185: Run AI script lists only the AI scripts that need no location (as the game's editor); Run AI script at location
  lists them all. The EUD block Run an AI script warns for a script that needs a location (the game's, by its flags, and the
  project's, AIS-57): a town script without one builds at the map's top-left corner.
  With no StarCraft folder open (only Cosmonarchy BW), the names come from the 1.16.1 MPQs beside the mod (`triggerAiScripts`).
- TRG-188: The triggers pages (Classic triggers, Dynamic triggers, the Triggers workspace) have `</>` at the top right, which shows
  the code pane, and an arrow beside it with the places: Code at right or at bottom (one choice for the three pages) and, on
  Classic triggers, Details at right or at bottom (the selected condition's or action's values). With both at the bottom the
  code is right of the details. With the code at the right of a window too narrow for both (420 px for the code), the details
  column hides; a click on a value in the list still changes it. Classic triggers' code is all triggers as text, to edit
  (TRG-176). A drag of a panel's edge changes its size; the places and the sizes are kept in the
  settings. View > Workspaces > Trigger code pane (Ctrl+K, X) works on the three pages, and has a check while the pane of the page that shows is open. In the Triggers workspace the pane goes to the
  selected trigger's function, with its path and its comment over it, and marks it. Tests: `typed-code-comment`, `typed-code-samename`, `map-classictrig-code`,
  `map-classictrig-layout`, `typed-code-check`, `typed-code-closed`,
  `map-classictrig-code-check`, `map-dyntrig-code-check`.
- TRG-247: The code panes of the Triggers workspace and Dynamic triggers have line numbers left of the code, those of the
  selected trigger brighter. Line numbers in the menu of the arrow beside `</>` turns them off and on. It is one choice with
  Line numbers of Classic triggers (TRG-230), on by default and kept in the settings. A copy of the code has no numbers.
  Tests: `typed-code-comment`, `typed-code-lines-off`, `map-dyntrig-tour-trigger`.
- TRG-252: Ctrl+wheel over a code pane changes the size of its text and its line numbers, 70 to 200 %, 10 % a notch; the line
  at the top stays. It is one size for the code panes of the triggers pages and the text of the IScript tab, apart from the
  zoom of the blocks, and kept in the settings (CodeZoom). Ctrl+0 with the mouse over a code pane resets it; elsewhere on a
  triggers page it resets the zoom of the blocks. Tests: `typed-code-zoom`, `typed-code-zoom-reset`, `map-classictext-zoom`.
- TRG-189: The details of a classic action have its text in place, in a game text box of several lines (Enter makes a line; the
  Preview in the game's colors and Raw, the color swatches, the alignment), not in a one-line field. What is typed goes into the
  map half a second after the last key, as one undo step, or at once when another row or trigger is selected, at Save and
  Undo. Set mission objectives has the lobby's colors (the Briefing's and the map title's), on the EUD triggers and Dynamic
  triggers pages too; the other actions have the colors of the game's messages. A Cosmonarchy map's Comment has its commands
  there, so its text opens in the pop-out. Tests: `map-classictrig-text`, `map-classictrig-objectives`, `cmbw-classictrig-text`,
  `cmbw-classictrig-objectives`.
- TRG-187: Create unit with properties (classic): its properties show by name ("50% hit points, invincible"), and a click on
  them opens the EUD block's list (TRG-156); the change goes into the map when the list closes. The map keeps 64 sets of
  properties (UPRP, UPUS: `UnitPropSlots`) and the action has the number of one: a set with these values is shared, a set
  that only this action uses changes in place, else a free one is taken; with none free the action does not change, and the
  status bar says so. A set that no action has any more is free again. An action pasted into another map takes its properties along. The wheel does not step them.
  Tests: `classic_trigger_test`, `map-classictrig-props`.
- TRG-25: Apply is refused, and the map does not change, when a Cosmonarchy trigger needs more than 64 actions or when
  a long trigger needs a switch and every switch is used.
- TRG-248: The text of a Comment of a mod's commands that changes or goes leaves the map's strings with it, in the same undo step, when nothing
  else uses it (`Editor::setClassicTriggers`). Other texts that the map had stay (test: `editor_test`).
- TRG-26: A batch is a block row in the action list: "For each <variable> in <values>", with the rows after it as
  children one level deeper. The file holds each top-level batch as a frame of disabled Comment actions (begin, data,
  template, expansion, end). The expansion has one copy of the children for each value.
- TRG-27: A map that was edited by a program that does not know batches still plays: the expansion is real, enabled
  actions. The file's marker Comments use the string "Batch Trigger marker - do not remove".
- TRG-28: A batch trigger with more than 64 slots is split into parts. Later parts have the condition "Switch n is
  set" and start with "Set switch n: Clear". Each part before the last ends with "Set switch n: Set". The list shows
  one trigger.
- TRG-29: The linking switch is one that no trigger of the map uses. A split keeps the switch it had when it was read,
  if it is still free.
- TRG-30: New batch blocks are not offered now (`kClassicBatchesOffered` is false). A map's batches still show and can
  be edited.
- TRG-221: A right click on the empty space of the trigger list opens a menu with Paste (Ctrl+V; off when the clipboard
  has no classic triggers) and Add heading. Paste puts the triggers after the selected trigger, else at the end.

- TRG-241: In a map that is a mission of an open mod (`campaign\...\staredit\scenario.chk` in its folder), Add condition and Add action start with the mod's saved values (game-mods.md, SCR-320): "<value>", "Set <value>", and
  "Add to <value>" for a number, and the amounts of SCR-390. Rows: "<value> is at least 5.", "<value> is on.", "Set <value> to 5.", "Add 1 to <value>.", "Subtract 1 from <value>.". The parts are chips as in other rows, with lists, a number box and the wheel. The row is the whole
  editor: the side pane has no fields for it.
- TRG-242: In the map such a row is a plain Deaths condition or Set deaths action for player 9 (SCR-324). Reading the map shows it as the saved value again, and the parts that StarDraft adds (SCR-328, SCR-329) do not show. Without the mod, and in the
  text of the triggers (TRG-176), all rows show as they are in the map. Rows of a value that is deleted show as death counts.

### Classic unit, upgrade and tech settings

- TRG-31: The settings of a classic map are read from the Brood War sections when the map has them, else from the
  original sections, else from the game's values.
- TRG-32: A setting is written into each section of its pair that the map has. Only the fields that changed are
  written. Every other byte stays as it is.
- TRG-33: An entry that does not differ from the game's values uses the defaults. "Use default" is not a switch the
  user sets.

### EUD blocks: model and file

- TRG-34: The trigger set has four fixed categories in this order: Definitions, On map start, On every trigger
  cycle, Before the map's triggers. They hold folders, triggers and (in Definitions) variables. A category cannot be
  moved, renamed or deleted. The file and the tree have Before the map's triggers only when it holds something: an
  import from EUD Editor 2 or 3 puts triggers there.
- TRG-175: A category or folder of the tree that the user closed stays closed when the tree changes (an item added,
  deleted, moved or changed), until the user opens it; the selected item's folders open. Another project's tree is open.
- TRG-35: A new trigger has the condition Always and no actions.
- TRG-36: Every block comes from the block library (`TriggerDef`). A block has an id, a category, a title, a sentence
  with named slots, typed parameters, effects, a tier, a cost, a code template, the eudplib calls it needs, and its
  docs, pitfalls and example.
- TRG-37: A sentence binds its slots by name, never by position.
- TRG-38: Blocks of the tiers `hidden` and `replaced` are not offered in the block picker or the quick picker. The
  timing blocks (After a delay, At intervals, Sequence, Pause) are hidden for now, and Wait too: it holds nothing in an
  EUD trigger (TRG-88).
- TRG-154: A block can have other words that find it in the block picker and Quick add (`blockAliases`): the words
  people type for it that are not in its title. Any of these has "or" and "either"; a block with another title than its
  classic condition or action has the classic name ("bring" finds Units at a location, "play wav" Play a sound). In the block picker the block
  whose other name is the whole typed text is first, and typing selects the first row.
- TRG-206: Compact trigger list (View > Workspaces, or the arrow beside `</>`, Compact list; off by default, kept in the settings) puts
  the rows of a project's trigger close together: a row is 26 px high in place of 40, and the gaps are smaller. The text size
  and what a click does stay the same. Test: `data-triggers-compact`.
- TRG-192: A sound value of a project's trigger has a play button at its right. A click plays the sound; a click while it
  plays stops it. A sound value in the Briefing workspace (Play sound, Transmission) has one too, which shows Stop while the
  sound plays. A trigger's comment and a variable's description can have several lines (Enter makes a line, OK
  applies), and show on as many.
- TRG-193: In the block picker a block that the user never selected or added has a dot, and so has each category with such a
  block. The setting SeenBlocks keeps the others, so the new blocks of an update have a dot.
- TRG-251: In the lists of a block's values, a choice that an update added has the same dot until the user takes it. This is for
  the choices that StarDraft gives (comparisons, player groups, properties and so on), not for the map's or the game's own
  (units, locations, sounds). The setting KnownChoices has the choices that are not new. The first start with it keeps all
  choices of that version, so a new user has no dots. A list that is new itself has none: its block has one. The value that is
  there now has none. Tests: `typed-new-choice`, `typed-new-choice-taken`, `typed-new-choice-none`.
- TRG-235: Favorites is a category of the block picker, after Everything, with the blocks that the user added. A click on a
  block's star, the right-click menu (Add to favorites, Remove from favorites) or Ctrl+D adds or removes the block. The star
  shows on a favorite, and on the row at the mouse and the selected row. The setting FavoriteBlocks keeps them, for all
  projects. A project's own blocks cannot be favorites. Test: `data-triggers-favorite`.
- TRG-236: Unit count is a condition of its own that reads the game's tables: all the units of a type (0x582324) or the
  finished ones (0x584DE4), for one player. Units owned (Command) and Units at a location (Bring) stay as they are.
- TRG-238: The unit blocks have two categories, for conditions, actions and values: Units by type (units by a type, a player or
  a location, and the blocks on locations) and Specific unit (one unit or a unit group: each block with a value of the type
  UnitRef). The other categories keep their order. The names are only in `src/data/trigger_blocks.inc`: replace them there.
- TRG-194: Ctrl+click and Shift+click in the triggers' list choose several triggers, folders and variables. A drag, Copy, Cut,
  Paste, Duplicate, Delete and Turn on or off act on all of them, each as one undo step. They keep their order and go
  one after the other with no gap (2, 3 and 5 dragged before 1: 2, 3, 5, 1, 4).
- TRG-220: A right click on the empty space of the triggers' tree opens the menu of the category that has the selected
  node (On map start when nothing is selected): a new item, and Paste when the clipboard has triggers or variables.
  Paste there puts them at the end of that category. The selection does not change before a menu item is clicked.
- TRG-195: A variable's menu, and that of a trigger in Definitions, has Find in triggers with the number of uses
  (`triggerUsesOf`; a variable in a sum, a text's {value} or an epScript block counts). The list of uses, also a
  location's and a unit's, is at the window's right and stays open after a pick; Esc or a click outside closes it.
- TRG-39: A value has one type. The type decides the picker, the check and the help (`TriggerPicker`). A value with a
  type that has no clear picker shows purple, and the checker gives an Info for it.
- TRG-40: A number value can be a value block instead (a value from the game, such as a unit's hit points). Files with
  value blocks are format version 4.
- TRG-41: Values are saved by name. A missing value takes its default, so a block can gain a value without breaking
  old files.
- TRG-42: Unit types are saved by id (groups 229-232 are Any unit, Men, Buildings, Factories). Locations are saved by
  number (1-255, Anywhere 64). Names in older files are changed to ids when the file opens (`upgradeNames`).
- TRG-43: `triggers.json` is the source of the triggers. `generated/triggers.eps` is output and is never read back.
- TRG-44: A variable has one kind: Number, Flag, PerPlayer, Array, Unit, Constant, Text, UnitGroup, Timer (TRG-207), Menu (TRG-270), Card (TRG-300), Effect (TRG-260) or Code (TRG-44a). New
  kinds go at the end of the list.
- TRG-44a: A variable of the kind Code ("epScript code") holds epScript of the file's own level: imports, variables and
  functions, as an import brings them (TRG-106b). Build writes its import lines with the other imports and the rest
  after the variables, as written: its names are its own (no `v_`). It is not offered for new variables or as a value,
  and its kind does not change. The Triggers workspace shows its first 40 lines.
- TRG-45: A variable name has letters, digits and `_`, does not start with a digit, and is not `counter` or `current`.
  A rename changes every use of the variable in values and expressions, and `v_<name>` in epScript blocks and code items.
- TRG-225: A number, a constant, a list and a player array hold numbers or one type (`TriggerVariable::holds`): a unit type, a
  location, a player, a switch, or an entry of a .dat file (a weapon, an upgrade, a technology, a flingy, a sprite, an image, an
  order, a game sound, a portrait). The kind picker lists a typed number as a kind of its own (`location`). A list, a constant and
  a player array have Holds. The default value has the picker of its type; a unit type can also be no unit type (228), and a
  location no location (0). Another type starts from that type's default value. A file with a typed variable that is not a
  player array, or with a local variable, is format version 7.
- TRG-237: A unit variable holds one unit, or one for each player (`TriggerVariable::unitEachPlayer`, `"per": "player"` in the
  file; Holds in the form). With one for each player its name in a block is the current player's unit, and `hero[2]` is Player
  3's (the pickers list them). Each player has a default unit (`playerValues`). When the choice changes, the default unit goes
  to its owner; back, the first one stays. A file with such a variable is format version 8; other files do not change.
- TRG-249: Each item of a list can have its own default value (`playerValues` from item 0, `values` in the file). The form
  lists all the items after the description: an item without its own value shows the list's default value, dim, and one with
  its own has a green name and Reset. An own value has the picker of the list's type (a location also Select on map), and
  follows a location that moves. Another type or kind of variable takes the items' values away. A smaller size takes away
  the values of the items that go; when a constant gives the size, they stay in the file, are not used, and count again when
  the list grows. A list without own values makes the same file and code as before; a file with one is format version 9.
- TRG-226: A value that is put in a typed variable or list, or compared with a typed number (is exactly), has the variable's type: the
  block shows its name and its picker lists the values of that type, the variables, a number or expression and a value from the
  game. When the block gets a variable of another type, the value starts over. A typed variable of another type is a warning. The
  pickers of a type list its own variables, then the number variables, and no variable of another type.
- TRG-227: New local variable (`act.newvar`) makes a variable that the actions after it in the same list can use, and the blocks
  inside them. It gets its value each time the action runs. In a Sequence, a Pause ends it. Its name is not that of a variable
  in Definitions or of a local variable that it can see. Its uses follow a rename; when another variable that it can see has
  the old name (it is a duplicate of that one), the uses stay with the other one. A new one gets a name that no variable has. The pickers list
  it under Local variables. Conditions of the trigger cannot use it.
- TRG-231: The lists of the trigger values (EUD, classic and dynamic triggers) show the number of a unit type, a .dat entry, a game
  text, a location (from 1) and a switch (from 1) before its name: `0 • Terran Marine` (`numberedLabel`). Anywhere, the groups of
  units, players and variables have no number. The value in the block shows its name only. Each list of units, players, locations,
  switches and .dat entries of the program looks this way (docs/dev/PATTERNS.md, "Menus and pickers").
- TRG-239: A search finds a unit by each of its names: the game's, the project's own (Data) and the custom name of the map's
  unit settings, also those that Program options > Unit names does not show (`unitSearchNames`). The game's color codes in
  a name do not count: "A<04>rcher" is found as Archer (`searchText`). This holds in each list of unit types, the Units
  palette, the unit list, the trigger search (TRG-22) and Find in triggers.
- TRG-234: F1 on a variable opens its kind's place on the help page `website/help/trigger-variables.html` (`trigVariableTopic`).
- TRG-46: Renaming a trigger in Definitions also renames its uses. No two of them have one name.
- TRG-197: A trigger in Definitions is a block of the map's own: an action, a condition or a value (`TriggerNode::own`). Its
  id is `own:` and its name. The pickers list it with the other blocks of its kind, first, in My blocks: an action wherever
  actions go, a condition in a trigger's conditions and in an If, a value in every number value (the number box lists the own values; typing the name takes it). An icon of its kind marks
  it in the tree, in the block picker and before its sentence. The icon is a gray mark, not a button. Run a trigger is hidden: a file that has it opens with the action itself.
- TRG-198: An own block has parameters (`TriggerNode::params`): a number, a player, a unit type, a location or a unit, each with a
  name and a default value. In its blocks a parameter is a variable of that kind. A use gives a value for each. When a parameter
  is renamed, added or removed, the uses keep the values of the others; a parameter with another kind starts from its default.
- TRG-215: A parameter can also be yes or no, a switch, an entry of a .dat file (an upgrade, a technology, a weapon, a flingy, a sprite, an
  image, an order, a game sound or a portrait), a text, or a field: which stat of a .dat file, of a unit in memory (CUnit) or of a player. A set with one of
  these is format version 6.
- TRG-216: A text or a field parameter is known when the map is built. The code has a copy of the block for each different one that
  the uses give, so a block with two of them can have many copies. Such a parameter takes no variable, only a value or the same
  kind of parameter of the block around it. In a block's field value the parameter is saved as `$name`.
- TRG-217: The kind picker lists the fields of a .dat file or of memory under Which field. A field value in the block lists the
  block's own field parameters of that structure first.
- TRG-218: An own block with parameters can have a sentence (`TriggerNode::sentence`): words with each parameter as `{name}`, in any
  order. The uses show it with the values as chips. A parameter that it leaves out comes after it with its name. With no sentence the block
  reads as its name, then each parameter's name and value. A rename of a parameter changes the sentence too.
- TRG-219: The parameters on a block's page have the columns Parameter, Kind, Default and Uses. The default is what a new use starts
  with: the mark at the column's name says so, and a click on it opens the help. Uses counts the places in the block's conditions
  and actions that have the parameter (`TriggerSet::paramUses`), also in a block that is turned off; 0 is amber. The sentence
  does not count.
- TRG-240: With no sentence of its own, a block's parameters move by the grip at the left of their row, as one undo step, and each use
  keeps its values. With a sentence, the parameters are in the order of the sentence, those that it leaves out last
  (`TriggerSet::sentenceOrder`): also after a change of the sentence and when an older file opens. The grip then does not move the
  row, and its tooltip says why.
- TRG-199: An own condition is true when its conditions are true, after its actions ran; Return true or false gives the result
  at once. An own value is what Return a value gives, else 0 (a warning when it has none). Each Return works only in its kind.
- TRG-200: "The current player" in an own block is the current player of the place that uses it. A use outside For each player has the
  warning, not the blocks in Definitions.
- TRG-201: A use of a block that is gone is an error and keeps its values: they are back when the block is.
- TRG-47: A variable's description is its `comment`. The generated code has it as `//` lines above the declaration.
- TRG-48: A trigger's comment is a field of the trigger (`TriggerNode::comment`), shown under its name, and is a `//`
  comment above its function. The Comment block is a separate block that shows between other blocks as a note.
- TRG-49: A block that is folded keeps `folded` in the file. Folding does not change the code.
- TRG-50: What this StarDraft does not know (a block, a value, a list or a field from a newer one) is kept as it was
  and is written back on save.
- TRG-51: A file from a newer format opens as far as it is understood and is never saved over. A file that is not
  valid trigger data is never saved over either. Both stay as they are on disk.
- TRG-52: The file saves in the same text for the same triggers (diff-friendly). Old versions (1, 2, 3) load and are
  saved in the current version: 5 for a set with a timer or a timer block, which an older StarDraft does not save over
  (TRG-51), else 4.
- TRG-53: Every edit saves `triggers.json`, checks the set again, and records an undo step. Undo and redo restore the
  whole set and what was selected.
- TRG-54: Paste puts a block after the selected block of the same kind, else at the end of the trigger's conditions or
  actions. A pasted or duplicated trigger, folder or variable gets a unique name among its siblings.
- TRG-190: In a trigger of a project, Ctrl+click chooses several conditions or actions of one list, and Shift+click all from the
  last click to that block. Delete, turn on or off, copy, cut, paste, duplicate, Alt+Up and Alt+Down and a drag act on all of
  them, as one undo step; they keep their order. A plain click, or the arrow keys, choose one again. The buttons on a row act
  on that row. Tests: `data-triggers-multi-delete`, `data-triggers-multi-drag`, `data-triggers-multi-copy`.
- TRG-191: The name field of a new or renamed trigger, folder or variable stays on its row when the list scrolls, and typing brings
  the row back into view.
- TRG-55: A unit can be picked by a click on the map. The block keeps it as `@<serial>`. A picked unit that is not on
  the map any more is an error.

### EUD blocks: values

- TRG-56: A control agrees with its value. A unit type is a searchable list with pictures, a location is the map's
  list, a switch is 1-256, a sound is the map's and the game's sounds, a trigger is the list of triggers in
  Definitions, a .dat entry is that .dat's list.
- TRG-57: A player value is one of the player choices, or a number from a variable, an expression or a value from the
  game (Player 1 is 0).
- TRG-58: A value pop-out shows the range of a number, what it means in units that people use, and the variables that
  fit. Enter applies, Esc leaves the value as it was. Tab applies the value and opens the next value (Shift+Tab: the
  one before).
- TRG-59: A text with values (Show text) holds `{name}` or `{expression}` for a number, `{#n}` for a value from the game
  that is kept with the block, and `{{` and `}}` for braces. A format code can follow a colon (`{gold:x}`). A text
  has at most two values.
- TRG-60: A number can be an expression: whole numbers, variables, `array[index]`, `perPlayer[player]`, the counter,
  the current player, `+ - * / %` and brackets. A constant expression is calculated in the editor. For EUD maps it can
  also have `EPD(address)`, `bread(address)`, `wread(address)`, `dwread(address)`, `dwread_epd(epd)`, `dwrand()`,
  `rand()`, `bitlshift(a, b)`, `bitrshift(a, b)`, `bitand(a, b)`, `bitor(a, b)` and `bitxor(a, b)`, which Build writes
  as eudplib's functions of these names. A variable of one of these names is the variable.
- TRG-61: A value of the type "one unit" can be only the unit of For each unit, a unit variable or a unit picked on the
  map. It cannot be typed.
- TRG-62: Values and units follow `website/help/values-and-units.html`: the raw value of the game stays the value in the
  box, and a converted value (seconds, tiles, hit points, degrees, supply) shows beside it.
- TRG-63: Quick add (Q) and Find in triggers (Ctrl+Shift+F) use the quick picker. Quick add puts the block in after
  the selected one as the Add menu does. Find lists every trigger and block (also inside other blocks) with its
  trigger under it, and a pick selects it. Find does not change the tree.
- TRG-380: Edit > Triggers > Find EUD error asks for the code in StarCraft: Remastered's message ("EUD ERROR:
  0x6F033967"). 0xFFFFFFFF minus the code is the address that the game refused. The quick picker then lists the blocks
  that can use it, and stays open after a pick. First are the blocks with that address typed in them. Then, for an address
  in the map's own memory (0x19000000 to 0x1FFFFFFF), the blocks that calculate the number of a list item, an address,
  an entry of a game table (a player, a unit type). For any other address: an address, an entry, a list item. These are
  the places that a debug build checks (TRG-72). With no such block, a message says so. The checker warns about a typed
  address outside the memory of the game and the map.

### Generated epScript

- TRG-64: Build writes `generated/triggers.eps` from the set, and the helper functions the code uses to
  `generated/sdlib.eps`. Only the helpers that the triggers use are imported.
- TRG-65: The same triggers always give byte-identical code. The code, not the built map, is what you compare.
- TRG-66: Each trigger is one function named after it (`t_Starting_resources`). A name that is taken gets `_2`, `_3`.
  Triggers run in tree order from `onPluginStart` (On map start), `afterTriggerExec` (On every trigger cycle) or
  `beforeTriggerExec` (Before the map's triggers: every cycle, before the map's own triggers).
- TRG-67: An own block is a function (`act_`, `cond_` or `val_` and its name) before the functions that use it. One that no
  trigger uses gets an Info.
- TRG-68: Disabled triggers, folders, and blocks are not emitted. A trigger with no conditions (or all of them off) runs its
  actions each time, with no `if`, as with Always.
- TRG-69: Conditions join with `&&`. A trigger whose only condition is Always has no `if`.
- TRG-181: A trigger in Definitions or On every trigger cycle has a Run once check box at the right of its name, off for a new trigger (`TriggerNode::once`,
  `"once": true` in the file). Its code is `once (conditions) { ... }` in place of the `if` (`once { ... }` for Always):
  the actions run one time in the game, the first time the conditions are true, for all players together. On map start
  has no check box: its triggers run once anyway (a trigger moved there keeps the setting, and it shows again when the
  trigger moves out). The blocks that need their trigger to run again warn with Run once as in On map start (TRG-86).
- TRG-70: Each block's code has its title as a trailing comment. The code keeps a map from line to trigger and block
  (`TriggerCodeLine`). Build keeps it, and when euddraft reports an error in a line of `triggers.eps`, the Triggers
  workspace selects that block. The marks that make the map are taken out of the returned code.
- TRG-71: Code around the current player saves and restores it: `const cp = getcurpl(); ... setcurpl(cp);`. Only a
  "who sees it" player sets the current player; another "to" (Give units' player, a location, a number) does not. An
  action to the current player does not set it (`setcurpl(CurrentPlayer)` would make it 13, no player). Constants are written by
  name (`AtLeast`, `SetTo`, `P1`).
- TRG-157: Show text as a message to all players with no value in it is `printAll("text")` with single braces: eudplib
  shows that text as it is, not as a format. Every other place, player or text with a value gets the format, where a
  brace is `{{` or `}}`.
- TRG-158: For each player of a kind compares the player's slot as a game has it (0x57EEE0, 36 bytes each): the type
  is 2 for a human and 1 for a computer (the map's 6 and 5 are from before the game starts), 3 rescuable, 7 neutral;
  the race is 0 to 2; the force is 1 for Force 1. The file keeps the map's numbers.
- TRG-159: A direction (between two units, between two locations, a location turned around another) is
  `atan2_256(y, x)`: y before x. 0 is up and 64 is right, as A point at a direction and Shift a location in a
  direction count them.
- TRG-160: Clear the messages prints character 13 (a text that shows nothing) on each of the 11 message lines. The game
  does not show an empty text: the line keeps what it has.
- TRG-161: Give this unit is the helper `sd_giveUnit`: the game's Give units for one unit of the unit's type at the
  unit's place, so the units owned, the supply and the color change too. Location 255 goes onto the unit for the action
  (all elevations) and back after it. Give units runs only when exactly one unit of the type and owner is on the point.
  With more units there, or for a unit in a transport or a bunker, the unit gets the new owner and color only (`cgive`,
  `set_color`): the counts stay. Other units cannot be hidden for that moment with `cgive`: Bring and Give units still
  find them for the old player.
- TRG-162: Transmission has a time in milliseconds (3000 by default) and goes into the code as
  `Transmission(unit, where, sound, Add, time, text, 4)`. eudplib writes the time into the action's own time, and the
  game uses that only with Add: with Set to, the time is the action's amount, which eudplib leaves 0.
- TRG-253: An order to one unit (stop, move, attack, build, morph, train, a hotkey) does nothing when the unit variable is
  not set or the unit is dead or dies: an order brought a dying unit back, and no unit wrote to address 0. The same is
  true for the target. Cloak and Decloak set the unit's secondary order (109, 110), as the buttons do; Decloak changes
  only a unit whose secondary order is Cloak. Cloak does not take the 25 energy. Unit test: `trigger_test`.
- TRG-360: Survive deadly hit is the helper `sd_survive`, once in each cycle. The game sets the order Die (0) and the order
  state 0 in the hit, and removes the unit at the unit's next update (state 1). In between, the helper sets the order Stop and the
  hit points, clears the flag "takes no orders" (0x1000), and takes 1 from the owner's deaths and the attacker's kills. A unit with
  less than 1 hit point is also saved, because Irradiate and fires take small parts in the unit's own update. The unit goes to
  the front of the game's list of units (0x628430): a unit in front of it could hit it and it would die in the same frame. So For
  each new unit has an allowance of 100 known units when a project uses the block (2 without it). A hidden unit stays where it is:
  the game has it in another list. A unit that dies with hit points left (Kill this unit, Kill units, timed life) or with order
  state 1 is not saved. Only one unit can be first, so two such units can still kill each other at close range. An error without EUD Turbo.
  With More units and sprites, eudplib's loop over all players' units passes over a unit with the order Die, so the block in it is
  an error; a loop over one player is not.
- TRG-361: Remove unit collision keeps a list of units (address and generation), and `sd_passAll` goes through it in each cycle
  before the triggers. On the ground, a unit has the status flags 0x200000 (others do not collide with it) and 0x800000 (it does
  not collide with them). In the air, the push away from other units (0x14C, 0x14D) is up in one frame and down in the next, by the
  game's frame counter, so it adds up to nothing. Zeros there leave a crowd in the game's data, which pushes units that
  come later. Off clears the two flags; a burrowed unit keeps 0x200000. A warning without EUD Turbo (flying units).
- TRG-362: Place unit at point is the helper `sd_place`: the order 17 (state 1), which puts the unit on the point at 0xD0 (x and
  y, 2 bytes each) with no check of the ground. StarCraft: Remastered takes a write to 0xD0 only for a unit type with Single entity
  (units.dat 0x664080, 0x800), so the type has the flag for the write only. The unit then has the order 97. The order timer
  (0x85) is 0, so the game carries it out in the same frame. `sd_placeDone`, in the next cycle before the triggers, waits until the order 17 is over, puts the old value of 0xD0 back and gives the order Stop; doors, traps and burrowed units get the order
  they had. An order of `sd_order` in the same cycle, after the placement, waits for it with its target, which
  the order 17 clears. When the target has died by then, or another unit has its place (the generation at 0xA5), the unit gets Stop. The point is moved so that the whole unit is on the map. A building (not a door or a trap), an unfinished unit
  and a unit in a bunker or a transport stay. The three workers and the ghosts (1, 16, 99, 100, 104) do not have the
  point at 0xD0: Move Unit moves them, with the locations 254 and 255 for that moment. (A ghost has its nuke target dot there, which
  the game follows when the ghost dies.) A warning without EUD Turbo.
- TRG-363: Keep unit beside unit and Keep location beside unit work out the point with eudplib's `lengthdir_256` (0 is
  up). "From its front" adds the direction in which the unit looks (`currentDirection1`). The unit is placed as in TRG-362, and only
  when it is not on the point already, so a unit beside one that stands takes orders and attacks. The location keeps its size.
- TRG-364: Unit attack started is the helper `sd_attacks`: the weapon's cooldown (0x55 and 0x56, of the turret at 0x70 if there is
  one) is higher than when the helper last looked at the unit. It keeps the last value for each of the 1700 units with the generation,
  so the first look at a unit is never an attack. A second condition for the same unit in the same cycle gives the same answer (the
  game's frame counter, 0x57F23C). An error without EUD Turbo, and in Run local block (also in an own block that it uses): what the helper keeps must be the same on
  every computer.
- TRG-365: Selection circle color writes the byte of the units' owner at 0x581D6A (12 players): 0 green, 1 yellow, 2 red. Other values
  show black or colors that change, so they are not offered. It is data of the computer that draws (effect `local`). The game writes
  all 12 again when an alliance changes, and reads
  it when a player selects a unit.
- TRG-366: Change player color writes a player's color for the units and the minimap (PRJ-130), for players 1 to 12. It offers
  the colors of More colors (VIEW-58) in the same pop-out. All units of the player change at once, also units that show this
  player's color by Change a unit's color. It is the same on all computers.
- TRG-367: Give this unit and Move this unit can keep a unit's orders. Without it, the game's Give Units and Move Unit give the unit
  its first order. For Give Units, the unit has the flag "in a transport" (0x40 at 0xDC) for that moment only: the game then leaves
  its orders and their queue as they are. Buildings, Carriers and Reavers, and a unit whose target belongs to the new player,
  stop as before. For Move Unit, the flag "finished" (0x01) is off for that moment; then a move or an attack move starts again from
  state 0, which looks for a new path. A Ghost with a nuclear strike stops. Move this unit uses the locations 254 and 255, as TRG-362
  does for workers. When more units of the same type and owner are on the same point, it puts the unit exactly on the center (TRG-362). Workers and ghosts cannot use that, so they stay, with their orders.
- TRG-368: Change a unit's speed keeps a list of units with their percent, and `sd_speedAll` writes the top speed (0x34) in each cycle,
  because the game sets it again after Stim Packs, Ensnare and upgrades. Those still count (the timers at 0x115 and 0x116): half more, or half. A walking unit (flingy.dat
  movement control 2) moves by the steps of its animation, so it gets movement control 1 (0x27) and the most acceleration
  (0x48), and its normal speed comes from a table in the helper: flingy.dat has none. 100% puts the type's own values back. Buildings are left out. At most 32 pixels in a frame.
- TRG-369: Block unit attacks sets the bit 0x02 of the pathing flags (0x105) and clears 0x04, of the unit and its turret, in each
  cycle: the game clears it after burrow, siege mode and other changes. A unit with Hold Position gets the order Guard, because that
  order attacks without the check. A warning without EUD Turbo.
- TRG-370: Push this unit gives the order Hold Position, waits until the unit stands (at most 4 cycles), then writes its speeds on x and
  y with movement state 9 and movement control 3. The game moves it and checks terrain, buildings and units itself; the speed 0 tells of a hit.
  The turn radius is 1, never 0: the game divides by it. At the end the type's own values are back and the unit gets Stop, or goes on with an
  order that it got in the push. A unit that Place unit at point moves in the same cycle is pushed after that. A building, a burrowed or unfinished unit, a unit that cannot move, one in a bunker or a transport, one that builds or gathers
  (orders 33, 83, 87), and one that calls a nuclear strike (125 to 128) stay. An error without EUD Turbo.
- TRG-371: Custom unit color writes the number of Player 9, 10 or 11 into the unit's sprite, and that player's color (0x581D76).
  The helper keeps the three colors; units with the same color share one. A warning for more than 3 colors. Build takes the map's
  CRGB section out, as for Change player color (PRJ-130). This block and Change a unit's color also color a turret.
- TRG-372: The leaderboards of kills, resources, score and greed can be for one player. `sd_board` then writes the board's settings
  (0x58D70C to 0x58D717) on that player's computer only, the type last; each computer makes the values, so a random goal is safe. The leaderboards of units owned are always for all
  players: the game counts the units for them again, in the table that conditions read, and another board on one computer could desync. No difference was found in the
  game (U32), so it is a warning when a map has both kinds: in the project's triggers, in its classic triggers, or with Run local block.
- TRG-373: Set alliance for own units has the words of Set alliance, with the stances enemy and ally. Enemy writes 0 to the player's own place in the table of alliances (0x58D634 + 13 x player), in each cycle, because the alliance
  window writes it back. Ally writes 1 and runs Set alliance of the player to itself: it changes no alliance, and the units
  lose their targets. Only a human player (0x57EEE8): the units of a computer player would attack their own base.
- TRG-374: Single victory writes 3 to the player's result (0x58D700), for Players 1 to 8. The action Victory ends the game for all.
- TRG-375: Computer target priority writes a type's strength for computer players, for attackers in the air (0x6BB210) and on the ground (0x6BB5A0):
  30000 for first, 1 for last, and the game's own value, which the helper keeps before its first change. Never 0: an AI script's search
  for help then does not end.
- TRG-376: Tile state reads a table that Build makes from the map's tiles (MTXM) and tileset, a bit for each tile. Walkable: more than 12 of the 16
  parts of the tile, as in the game's pathing. Buildable: the tile group has no flag 0x80. Remastered does not give maps the game's
  own table (0x6D1260 leads to zeros), so buildings, units and creep do not count.
- TRG-163: A camera block for all players (Center the camera, Center the camera on a unit, Pan, Shake) calls the helper
  `sd_centerViewAll`, not eudplib's `CenterViewAll`: it sets the current player to this computer's player, runs
  `CenterView` as the last action of its own trigger, then sets the current player back in a later trigger. The game
  can hold a trigger at CenterView, and the actions after it in the same trigger then do not run.
- TRG-232: Center the camera on a unit, and on the nearest unit, have a movement: at once, smoothly or very smoothly. Gliding is the
  helper `sd_camGo`: in each frame the camera goes 1/8 (1/20) of the way that is left, at most 48 pixels, in 1/256 pixel. It
  makes up for frames in which no trigger ran, and starts at the unit after 64 frames with no camera block. Each player has a
  place (`getcurpl()`; 8 is all players). It comes from the units and the game's time, never from the screen, so it is the
  same on each computer. A unit that is gone leaves the camera where it is.
- TRG-233: Center the camera on the nearest unit goes through the owner's units and leaves out units that die. When the units are
  measured from the camera's own location and it glides, they are measured from the unit that it went to last (`sd_camGoalX`):
  the location is behind that unit, and another one could be nearer to it.
- TRG-186: The generated code reads a unit's address only with the helper `sd_unitPtr`, never with `.ptr`. eudplib keeps
  one address for each unit variable, but each place that reads `.ptr` checks for itself if the unit changed. With two
  places, the address can be the address of another unit. An order on a unit that is gone crashes the game.
- TRG-255: Change a unit's property does not set the units in or out of a hangar: only the number would change, not the
  units, and the game then crashes when the Carrier or Reaver dies. The list of properties leaves them out. A block that
  already has one stays as it is, gets a warning, and makes no code. Conditions and values read them. Unit test: `trigger_test`.
- TRG-164: Create units, Create units with properties and Create a unit and set a unit variable give a warning for a
  unit type that the game does not create with a trigger: a type without "Unit Listing & Palette" in the Staredit
  Availability Flags of the units.dat that the map runs with: the game's or the mod's, with the project's edits
  (Build, the project check and the editor read the project's dat/units.dat) (larva, eggs, interceptor, scarab, turrets, spells, start location, the
  doors and traps of Installation). The pitfalls say this, that a resource belongs to Player 12, and that a building
  is made only where it can be placed.
- TRG-165: A text block for the chat lines (Show text, Show text on a line, and their variants with values) with an
  empty text prints character 13: an empty line, or an empty line in place of the line's text. With an empty string
  the current player sees no change and all players see another text of the map. A text of values that are all empty
  (an empty text variable) shows nothing.
- TRG-166: An empty text for an action that takes a text of the map's string table (Set mission objectives, a
  Transmission's text or sound, Set the next map, a leaderboard's label) is string 0: no text. For an empty string
  eudplib gives the number of another text of the map.
- TRG-167: Blocks that read or write game data at its address (the layouts are the game's):
  - Finished units owned: 0x584DE4, 4 bytes for each unit type and player (12 players for a type).
  - Player statistic (units and buildings made, owned, lost, killed or razed; factories): one array of 12 players
    (4 bytes each) for each count, from 0x581E14 to 0x582114.
  - Countdown timer (value): 0x58D6F4, in seconds. Start location X and Y: 0x58D720, 2 bytes each, 4 for a player,
    for Player 1 to Player 8.
  - Allow a unit type (condition and action): 0x57F27C, 1 byte for each unit type, 228 for a player.
  - Allied players: 0x58D634, 1 byte for each other player, 12 for a player; 0 is enemy.
  - Shared vision (condition and action): 0x57F1EC, 4 bytes for a player: a bit for each player that its units see for (the giver's entry has the taker's bit). The other player sees the change when the giver's units next update their sight.
  - Selected unit count, Unit selected, For each selected unit: 0x6284E8, 12 unit pointers for a player;
    the first 0 ends the selection. The game has selections for Player 1 to Player 8: another player is an error
    when it is a constant, and has no selection (and a start location of 0, 0) when it comes from a value. The loop's
    unit is "the unit". The loop is a flow block in Run local block (TRG-94): it changes nothing itself.
  - Stars in space: 0x57F1DC (the map's tileset, 2 bytes): 1 (Space Platform) shows the stars, 0 hides them, for all players.
  - Screen brightness: 0x657A9C (0 to 31), local data: for one player it is written on that player's computer only.
  - Damage against a unit size (value and action): 0x515B88, 20 bytes for a damage type and 4 for a size; 256 is all
    of the damage, and the blocks use percent.
- TRG-168: Tile at a location, Tile at a point and Tile under a unit read a copy of the map's tiles
  that Build puts in the map (the MTXM section, 2 bytes for a tile; the width and height from the DIM section).
  They do not read the game's tile memory (the pointer at 0x5993C4): StarCraft: Remastered gives 0 there. So they
  give the tiles of the map file, not a tile that the game changed (creep is not a tile change).
  They give the tile's number or its tile group (the number / 16). A place is in pixels: the center of the location
  or of the unit. A place outside the map gives the tile at the nearest edge.
- TRG-169: Rename a unit type is Change a game text for the text with the unit type's number + 1 (the game's name of
  the unit type in stat_txt.tbl), with the same language choice. Both blocks end a text of plain ASCII letters with
  no values right after its last letter (eudplib fills the last group of 4 bytes with a thin space, which shows as
  stray letters in some fonts). Rename a unit type is allowed in Run local block as that block
  is. Multiplayer game reads the byte at 0x57F0B4. It is the same on every computer.
- TRG-72: A debug build routes every index that is worked out in the game through `sd_idx`. An index out of range shows
  a message once for each place and uses item 0. A constant index is checked in the editor and gets no check in the
  code. The same check is on a player (12), a unit type (228), another .dat entry, an upgrade and a technology that the
  game works out, where a block uses it as an entry of a table. An address or an EPD that the game works out goes
  through `sd_adr` or `sd_adrEpd`: outside 0x400000 to 0x6DFFFF and 0x19000000 to 0x1FFFFFFF, and in the .dat fields
  that stop a map, it shows a message and uses empty memory. The message names the trigger and the block. An address in
  these ranges that StarCraft: Remastered does not permit still stops the map. A comparison gets no check.
- TRG-73: Variables of the kind Text become a `StringBuffer`. Their default text is set in `onPluginStart` as each
  player, on that player's computer. The buffer has 4 bytes for each letter of the maximum length and 4 more: eudplib
  writes each part of a text (a text between values, or a value) in whole groups of 4 bytes and ends it with one more
  group, so a text of the maximum length cannot write past the buffer. Set a text variable and Add to a text variable
  with a text that always has more letters than the variable's maximum length (its words, and 1 for each number) are
  errors. The generator cannot know the length of a text that is put together in the game: such a text can still
  write past the buffer.
- TRG-74: The chat blocks ask the chatEvent plugin for its options in `// chatEventOpt` lines of the code. Build writes
  the `[chatEvent]` section from them, and writes the `[MSQC]` lines for the keys, buttons and chat that the triggers
  read. `[MSQC]` lines written by hand stay. A `[chatEvent]` section whose `__addr__` is not `sd_chat` (written by hand,
  or from an import) stays; Build stops when the triggers have chat blocks too.
- TRG-171: The chat blocks are per player and synced. The chatEvent plugin finds only the lines of the computer's own
  player, so its variables (`sd_chat`, `sd_chatptr`, `sd_chatlen`) differ on each computer and no condition reads them.
  `afterTriggerExec` compares the line with each text and reads the numbers, MSQC sends the results in the next cycle,
  and the triggers read `msqc_Chat<n>` and `msqc_ChatNumNow<n>` (per player). All of them go one cycle later, so a
  condition and its number come in the same cycle, in any order of the plugins. A number is 0 to 1048575 (20 bits: what
  MSQC sends on a 64 x 64 map). The players are 1 to 8.
- TRG-173: A chat line can make more than one chat condition true (the whole line, its start, its end, anywhere, any
  line). A to Z and a to z are the same. A number counts when it starts right after the text or after a space; a block
  reads the first to the fifth. The game shows chat lines only in multiplayer, so the blocks do nothing in single player.
- TRG-384: Chat open reads `msqc_ChatOpenNow` (per player, 1 to 8). The value at 0x68C144 (0: not open) is different on each
  computer, so no synced condition reads it. MSQC's arrays are empty in a cycle in which no command arrives, so a line that
  sends in each cycle would make "not open" true for moments while the player types. In place of that, each computer sends its
  state when it is not the one that arrived last, until it arrives, and each player's last state is kept. A player who
  left the game has no open chat. Chat open on this computer reads 0x68C144 directly, and is marked as different on
  each computer (TRG-98).
- TRG-385: Key held and Mouse button held are kept as in TRG-384: they stay true in the cycles in which no command arrives, and
  become false when the release arrives or the player leaves the game. A computer sends what its player holds when it changes, up
  to 16 keys and buttons in one value. A press that ends before it has arrived is still sent, so each press is true for a
  cycle or more.
- TRG-174: A `[MSQC]` section has `QCDebug : false`, unless it has a `QCDebug` or `QCSafety` line written by hand. The
  plugin's default is on: it then shows "[QCDebug] Respawning QC Units..." to the players as the game starts. Off also
  means that the plugin does not make its hidden units again if they are lost. Remove unit for all players does not
  remove them.
- TRG-172: The variables that MSQC fills are `EUDArray(8)`. With a `PVariable` the plugin stops the build on a map whose
  Player 1 is not a human.
- TRG-75: A music track or dot image block imports `sdmusic` or `sddots`, which Build makes from the Assets workspace.
- TRG-76: A project's AI scripts (`aiscripts.json`) are known to the generator. Run AI script with a four-letter id
  gives the id as a number, and it is an error when the project has no script with that id. (Uncommitted work: see
  Open questions.)

### Trigger checks

- TRG-77: The checker runs `generate()` and reports the issues of that run (`check()`). The editor checks again after
  each edit.
- TRG-78: An issue has a level (Info, Warning, Error), a trigger or variable, a block, a value index, and a message. A
  block with a problem shows a red (error) or amber (warning) mark. The mark's tooltip reads the message, and F1 opens
  the matching part of `website/help/trigger-checks.html`.
- TRG-79: An error stops Build. Build lists the errors in the log, and does not write `triggers.eps`. A warning does
  not stop Build.
- TRG-80: A value is checked for presence and kind: a location on the map, a unit type that exists, a number in the
  field's range, a switch from 1 to 256, a player the block accepts, a sound the map holds (warning), a variable of the
  right kind, a constant that is not changed, a list index in range.
- TRG-81: "The unit" has a value only inside For each unit or For each new unit. "The current player" gives a warning
  outside For each player. Leave the loop is an error outside a loop. Pause is an error outside a Sequence.
- TRG-82: An own block that uses itself, directly or through others, is an error. So is a use of one that is off.
- TRG-83: Two variables with one name, or two triggers in Definitions with one name, are errors.
- TRG-84: A chat text has at most 78 letters (a chat condition) or 74 (starts with and contains), and cannot have `:`,
  `;`, `=`, `[` or `]`.
- TRG-85: A text with values with more than two `{}` is an error.
- TRG-86: Exactly in a time condition gives a warning (triggers can miss the exact value). Blocks that need their
  trigger to run again (After a delay, At intervals, Sequence, Pan the camera, Shake the camera) give a warning in
  On map start.
- TRG-87: A block that acts for the current player (effect `cp`) outside For each player gives a warning.
- TRG-88: A blocking block (Wait, Transmission) gives a warning that the actions after it do not wait for it: eudplib runs
  each action of an EUD trigger in its own classic trigger, so the next actions, and the other triggers, run at once
  (measured in the simulator).
- TRG-89: A block that reads or writes memory gives an Info. The check does not know if Remastered permits the
  address. A typed address in the .dat data that stops a map (DAT-95) gives a warning with the field's name.
- TRG-90: For each unit whose actions cost more than 20 gives a "Slow" warning. Kill, remove or give units in a For each unit loop,
  and a unit that changes owner in a loop over one player's units, give a warning.
- TRG-91: A trigger costs `TriggerSet::cost` triggers each run (a loop multiplies what it holds). Above `kHeavy`
  (500) the tree shows "(slow)" after the name and the pane shows the cost (with the Warning icon) and the cost fixes.
- TRG-92: A cost fix keeps what the trigger does. "Filter in the loop" moves an If on the unit's type or owner into the
  For each unit block. Apply changes the set and records an undo step. The Every-second fix is switched off for now.
- TRG-93: The checker knows blocks from a newer StarDraft as "Unknown action" or "Unknown condition" (an error), and a
  block that is not ready as "this block cannot be built yet" (an error).

### Desync

- TRG-94: Run local block generates `if (IsUserCP()) { ... }`. Inside it the checker allows only actions that change
  what this player sees or hears, and flow blocks that hold them.
- TRG-95: Inside Run local block, a block with the effect `local`, a block in the safe list (comment, do nothing,
  break, stop, unit color, wireframe, image property, player name, button replace, unit buttons, set text, share) and
  the leaderboard blocks (`act.lb.*`) are allowed (with a leaderboard of units owned, see TRG-372).
- TRG-318: Inside Run local block, a message in the middle of the screen is an error: the game desyncs (checked in the game, C16).
- TRG-96: Inside Run local block, a blocking block is an error, and so is a random number, in an action or in a value
  block. Any other action that changes the game is an error.
- TRG-97: Inside Run local block, a variable change is a warning, and the blocks that write memory, raw epScript and an own action are
  warnings ("it is not known what it changes").
- TRG-98: A value that differs on each computer (effect `differs`: the local player, the mouse, the screen) gives a
  warning outside Run local block and outside blocks that only show or play something.

### Briefing

- TRG-99: A briefing is a trigger in the TRIG layout with the one condition Mission Briefing (13) and the briefing's
  own actions (wait, play WAV, text message, objectives, show, hide and speaking portrait, transmission, skip
  tutorial). `readBriefings` and `writeBriefings` read and write MBRF and keep the strings and the WAV list.
- TRG-100: A briefing action that is disabled has no duration. Wait holds the briefing for its time. A transmission
  holds it for its length: the WAV's length set to, plus or minus the amount.
- TRG-101: The triggers of one player run one after another. A wait in one holds the others. The timeline gives each
  action its start time and length.
- TRG-102: A trigger runs for a player when the list has that player, all players, or the player's force.
- TRG-103: The Briefing page lists the map's briefings by their player list, in the order they first come. The page
  holds a briefing's actions as one list, and a trigger holds 64 actions: the rest go to a copy right after it.
- TRG-104: The preview shows the briefing window at the time on the timeline: portraits, objectives, the message, and
  the sounds. A text message shows for its time (0: until the next text), a transmission's text stays until the next
  text.
- TRG-105: A briefing change is one undo step (`Editor::setBriefings`).

### Imports from EUD Editor 2 and 3

- TRG-106: File > Import project turns the classic triggers of EUD Editor 3's main file and of EUD Editor 2's trigger
  editor into the project's triggers (TRG-106a to TRG-106f). The rest of EUD Editor 2's trigger editor, EUD Editor 3's
  block scripts and its other classic trigger files become `.eps` files, and EUD Editor 3's Lua macros are expanded.
- TRG-106a: Each EUD Editor 3 trigger becomes a trigger in Definitions / <file> (its comment as its name, else "Trigger
  N"). A condition or action becomes a block when the block's own code is the same call with the same values (a unit
  type or location by number or by name, a player, a choice by its eudplib name or number, a text, unit properties)
  and the checker finds no problem in it (`ImportBlockMapper`). A block whose code Build makes itself with "who sees
  it" (Minimap ping, Play a sound, ...) maps from `X(value)` (the current player) and `XAll(value)` (all players). Any
  other becomes an epScript block (epScript condition, epScript) that holds the code the old editor's build writes,
  after its Lua macros. A trigger that waits (Wait) is one epScript block. A trigger's code text before its conditions
  is an epScript block, then an If with its conditions.
- TRG-106g: The plain globals of the file (`var X = 5;`, `var X;`, `var A, B;`, `const X = 5;`, `const X = PVariable();`,
  and `const X = [8 numbers];` when each use takes an item) become the project's variables (Number, Constant, Per
  player with its 8 values) in Definitions / <file> / Variables, and each use in the code is renamed to Build's name
  (`v_X`). A global stays in the code when another file of the project names it, a call uses it as a value's name
  (`f(X = 1)`), it is also a field's name (after a "."), or StarDraft keeps the name (`counter`, `current`, `P1` to
  `P8`, the functions of expressions); also when a variable the import makes has its name. In a function of the file
  that has a value or a variable of the same name, the name is the function's and stays as it is. With them, a number value can be an expression of the variables (`+ - * / %`, brackets, `X[i]`, the current
  player), the same tree as the code's (brackets and spaces do not count; constants are worked out); a comparison of
  two numbers is Compare numbers; `X = a`, `X += a`, `X -= a`, `X++` and `X--` are Change a variable. Memory calls are
  the memory blocks (Write a byte, Write 2 bytes, Write 4 bytes, Change memory (EPD), Set memory bits (EPD), Memory
  value (EPD), Memory bits (EPD)), with expressions as addresses and values. A block that maps may have a checker
  warning (advice on the same code, such as the deaths of a unit type); never an error. eudplib's text calls
  (`println`, `printAll`, `eprintf`, `eprintAll`, `printAt`, `printAllAt`) with one text and no values are Display
  text. An AI script given by its name is Run an AI script.
- TRG-106h: An action's code that is more than one statement is a block for each statement, in order: `if (...) {...}
  else {...}` is If / else (If without else; `else if` an If in Else) with a condition for each part of an "and" (only
  "or" at the top: Any of these with a condition for each part; "and" and "or" together: one condition; a condition
  left as epScript keeps its brackets) and its statements as its blocks;
  `once {...}` is Once; a `//` comment line is a Comment block (not counted as a block of its own in the report). Any
  other statement is mapped as one action. The parts of the sections (TRG-106f) are split the same way.
- TRG-106b: Definitions / <file> also has a variable of the kind Code (TRG-44a) with the file's imports, its variables
  (other than those of TRG-106g) and the code after its triggers. When the code reads `cp` (EUD Editor 3: the player
  whose triggers run), the project has a variable `cp` (TRG-106g). When the file has a `cp` of its own, the triggers'
  `cp` is renamed (`cp_2`), as EUD Editor 3's `cp` hides the file's own in its triggers.
- TRG-106c: A trigger in Before the map's triggers, "<file>: each player's triggers", runs them as EUD Editor 3 does:
  For each player with Player 1, its triggers by Run a trigger in their order, then Player 2, and so on (first `cp =
  getcurpl()` when the code reads `cp`: Change a variable, cp set to the current player). The players of a trigger whose copies are the same and keep nothing from one
  run to the next share it; else each player has their own copy, "<name> (Player N)". A trigger that is not preserved
  runs once for each player: Once around its actions, or, when players share it, a player array `<name>_done` that a
  condition tests (EUD Editor 3: the first; EUD Editor 2: the last) and its last action sets. onPluginStart and afterTriggerExec code of the file go to On map start
  and On every trigger cycle as epScript blocks.
- TRG-106d: The file keeps only its imports, and it comes before `generated/triggers.eps` in the build: euddraft finds a
  module in the folder of a file it has loaded. When the marks cannot be read, or the macros are not expanded, the file
  keeps the code of its triggers (TRG-106) as before.
- TRG-106f: EUD Editor 2's classic triggers become triggers in Definitions / TriggerEditor the same way: a block for
  each condition and action that maps, else an epScript block (the conditions are one epScript condition when they are
  not all joined by "and"). For Player 1 to 8 in turn, "TriggerEditor: each player's triggers" runs the player's
  triggers in EUD Editor 2's order. A trigger that is not preserved runs once for each player (TRG-106c; an epScript
  condition is in brackets before the flag's test), also with a PreserveTrigger that is off, as EUD Editor 2's code
  does; a trigger that is off is off. The flags' names are unique. A trigger that waits keeps its actions in the code with their step counters (its conditions are
  blocks, and an epScript block starts it), and the trigger first runs the steps for each player, as EUD Editor 2 does.
  Each part at the top of onPluginStart, of the rest of beforeTriggerExec and of afterTriggerExec (a folder, an If, an
  action) is a trigger in On map start, Before the map's triggers and On every trigger cycle, in
  their order; a folder's name is its name. A part that declares a variable of the section (also in a folder, which
  is no scope) is one trigger with the parts after it. The first part of beforeTriggerExec first makes the last player in the game the current player, as
  EUD Editor 2's run of the triggers leaves it (EUD Editor 3's code after its triggers: the same). The flags of
  TRG-106c are in the folder "Once for each player", after the triggers.
- TRG-106e: The import report says, for each file: the triggers made, the conditions and actions, how many are blocks
  and how many epScript, and the functions most often left as epScript. What came in with a change (a global renamed
  for euddraft, a text place counted in UTF-8) is listed as "Imported with a change", not as not imported.
- TRG-107: The generators write the text that the old editor's own build writes, quirks included (CRLF line ends, the
  same names). They need no build folder.
- TRG-108: What a generator cannot make goes to `problems` (one line each, English) and into the import report. The
  rest is still written. A name or value that is not known gets an epScript comment. A value that EUD Editor 2 lists but its code never uses
  (ChatAnnouncement's Player) is not a problem when it is left unset. An unset value whose place the code uses makes
  the action an epScript comment that is reported, never a placeholder that does not build. A value that names a variable or
  parameter the code declares (a function's `Upgrade`) is that variable, so the action is code.
- TRG-108b: The actions and conditions are those of EUD Editor 2 up to 0.18.1.7: 0.17.8.2's, then those that
  0.18.1.7 adds. The text module beside TriggerEditor.eps (tempcustomText.py) is 0.18.1.7's customText 0.5.2, which
  builds with euddraft 0.11; a location number is written as it is, as 0.18 writes it.
- TRG-108c: The made TriggerEditor.eps builds with euddraft 0.11. It declares `txtPtr, btnPtr, btnPos, oldCP` as 0.18
  does. A global var or const whose name eudplib also has (a variable `Gas`) is renamed in the whole file (`Gas_`),
  and the rename is reported. A player value that is a name (`PlayerID`) is written as it is, not as the value's index.
  ChatWrite, whose function no customText has, is a reported comment, and so is an action whose code has a place that
  none of its values fills. A condition that is left out or has no eudplib function (Briefing) is false (`/* ... */ 0`),
  so its if still builds; it is reported.
- TRG-108a: An EUD Editor 2 text whose number is past the end of stat_txt.tbl is left out and reported; it is never
  silently dropped (StarCraft has no such string).
- TRG-109: When EUD Editor 2's trigger code is only partly made, the importer uses the old build folder's
  `TriggerEditor.eps` if there is one. Without it the import says what is missing.
- TRG-110: A GUIPy block script gives no code (EUD Editor 3 has no Python maker for block scripts). It is reported.
- TRG-111a: When a script's macros are expanded in the import, the report has no "uses the macro X: needs EUD Editor
  3's build" line for it (the code makers say so before the macro step).
- TRG-111: The Lua of an imported project runs in a sandbox: only the base, string, table and math libraries
  (no io, os, package or debug), no loading of binary chunks, a memory limit, an instruction limit and a time limit
  for each script, and a limit on the pattern matcher. Past a limit the block stops with an error and stays as
  written. A call into Lua is protected.

### Dynamic triggers (step 1: the compiler)

- TRG-112: Dynamic triggers are a program in the LangUMS language that StarDraft compiles into classic triggers.
  LangUMS (MIT) is compiled into StarDraft (`third_party/langums`), not run as a separate program. Dynamic triggers
  are for classic maps only: an EUD project's map is refused (`DynamicTriggerOptions::eudProject`, the CLI).
- TRG-113: The generated triggers are one block at the end of TRIG, right after the map's classic triggers. The
  classic triggers before it keep their bytes.
- TRG-114: The block has no mark inside the triggers (no action slot, no string). A compile returns a fingerprint: the
  block's place and count, the CRC-32 of its records, the strings, unit property slots and sound entries that it
  added, and the switches and death counters that it uses. The next compile with that fingerprint removes the block
  first and frees what only the block used. When the last triggers do not match the fingerprint, nothing is removed
  and the compile fails: StarDraft never deletes triggers that it cannot prove it made.
- TRG-115: The same source on the same map gives the same bytes. A compile with the last fingerprint gives the same
  map as a compile on the map without the block.
- TRG-116: An event handler whose actions all have values known when it compiles is direct: it becomes plain classic
  triggers, one for each copy of a repeat template, with its conditions and actions as written, and no program
  runner. It runs once, as a classic trigger does; `preserve();` in the handler gives it Preserve trigger.
  `players(Player1, Force2);` in the handler (Player1 to Player8, AllPlayers, Force1 to Force4) gives its players, as a
  classic trigger's; an action for the current player in it must then name exactly those players (one player or one
  group), else the handler goes to the runner. Without `players`, its owner is the player of a condition that names
  the current player, else the player of its current-player actions (all the same player; an action for all players
  needs the runner), else Player 8 (with the warning of TRG-117). It has
  at most 16 conditions. Actions that do not fit go on in the next trigger, linked by a switch that the map does not
  use. A handler that is not direct goes to the runner, and a warning says why.
- TRG-117: The rest of the program (main, variables, while, Wait, and the functions that they run) goes through
  LangUMS's program runner. Player 8 owns its triggers, and it adds 5 hyper triggers (Always, Preserve trigger, 63 x
  Wait 0). A program with only direct handlers (and a main that only calls `poll_events()`, TRG-147) has no runner;
  functions alone do not need it. When Player 8 is not a computer
  with a unit on the map, the compile warns that the runner does not run (the page's Fix: TRG-151).
- TRG-118: The runner's switches move to switches that the map's classic triggers do not use (Switch conditions, Set
  switch actions) and that have no name. Its registers are death counters of LangUMS's unused unit types for
  players 1-8, without the pairs (player, unit type) that the map uses (Deaths, Command, Bring and Kill conditions;
  Set deaths, Create, Kill, Remove and Give actions; placed units) and those that the program itself uses (its deaths
  conditions, set, add and remove deaths, units it makes, kills, removes or gives). Not enough switches, more than
  237 runner handlers (one switch each), or a runner handler with more than 15 conditions: an error, and nothing
  changes.
- TRG-119: A repeat template takes ranges: `for <I> in (2..25)` is 2, 3, ..., 25 (both ends; downward when the end is
  smaller), mixed with single values and with parallel lists. An event condition's value can be a constant
  expression (`20 + 5 * N`). A repeat template in a handler's body puts its statements in once for each item; one
  in another one's statements is put in for each item of both.
- TRG-120: A program never reads files: `#include` is refused, `#src` and `#dst` are ignored.
- TRG-121: A compile that fails does not change the map. Its error has the message, and the line and column in the
  source when LangUMS gives a place.
- TRG-122: `stardraft-cli dynamic-compile` keeps the fingerprint (`stardraft\dynamic-triggers.txt`) and the source
  (`stardraft\dynamic-triggers.l`) in the new map's archive, and replaces the last output when the map has them.

### Dynamic triggers (step 2: the blocks and the page)

- TRG-123: The blocks are the source of a map's dynamic triggers: `stardraft\dynamic-triggers.json` (version 3) in the
  map's archive. A block is a trigger (its name, comment, players, Preserve trigger, its own For each, conditions and actions),
  On map start, a function, a global variable, a constant, unit properties (TRG-141) or a LangUMS code block (its name
  and its text as it is). An action can be a For each (its lists, its index and its actions), an If (with Else)
  or a While (its condition and its actions), TRG-142. Values are saved by name; a missing value takes its default; a condition or action that this
  StarDraft does not know is kept and written back; a newer version is not read and not saved over. Version 1 is read:
  each trigger of its For each becomes a trigger with a repeat of the same lists around its actions (a condition
  that uses a list's item has an issue then); version 2 is read as it is. An action is in at most 16 repeats, Ifs and
  Whiles, and the repeats around an action make at most 4096 copies of it.
- TRG-124: The LangUMS text is made from the blocks (`generateDynamicText`), the same text for the same blocks on the
  same map: the constants first, then the global variables and unit properties, then the other blocks in their order.
  A trigger's name is a `//` line before it, a block's comment the `//` lines after that. A location is
  written by its name (Anywhere: `AnyLocation`); a unit type by LangUMS's name. A text is one line; a control code,
  `"`, `<` and `/` are `<XX>` codes (also the line ends of a text of more than one line). With no On map start (and no
  `main` in a code block) the text has `fn main()` with its `poll_events()` loop.
- TRG-125: A For each is a repeat template in the handler's body (TRG-119): its lists in order, then its index
  from 1 to the count of items. Each list has a loop variable and a kind: players (also the forces), locations, unit
  types, numbers, texts, resources, score types, comparisons, orders, switches, alliance states, AI scripts, unit values
  (of Modify units), sounds or unit properties (TRG-141). Its lists have the same count of items (a number item can be a
  range `2..25`). A value of an action in it can be a loop variable of its lists or of a repeat around it (of the
  value's kind; a loop variable of numbers is also a switch, one of texts also a sound) or an index, and a number
  can be an expression of them (`20 + 5 * i`). A name is used once in a repeat and the repeats around it. A new list's
  loop variable is a word for its kind (player, location, unitType, number, text, resource, scoreType, comparison,
  unitOrder, switchId, alliance, script, unitValue, sound, properties; LangUMS's own words such as unit, order, score,
  switch and value cannot be names), with 2, 3... when the names in reach have it; a new index is i, then j, k. The
  list of a list's items shows unit types, locations and switches as "number • name" (`0 • Terran Marine`). The build
  puts its actions into the trigger once for each item; more than a trigger holds go on in the next trigger (TRG-116).
- TRG-126: The text keeps each block's place. LangUMS's error goes on the block that has its place, a "line n" warning
  on its trigger; the generator's issues (a location that the map does not have, two locations with one name, a name
  that no repeat around the value has, lists of two counts, a trigger with no condition, a player that cannot run a
  trigger) on their block, condition, action or list.
- TRG-127: A trigger runs once, as a classic trigger does; the Preserve trigger check box gives it Preserve trigger
  (`preserve();`). Its
  players (Player 1 to Player 8, all players, the forces; none: Automatic) are `players(...)` in its text (TRG-116). A
  trigger that goes through the runner shows LangUMS's reason under its name.
- TRG-128: `switch(n, Set | Cleared)` and `set_switch(n, Set | Clear | Toggle | Random)` (n from 1 to 256) use the map's
  own switches, only in a direct trigger (the runner refuses them). The runner does not take a switch that a direct
  trigger uses. A direct trigger also plays a sound (`play_sound`, its owner the player) and shows a leaderboard.
- TRG-129: When StarDraft opens a classic map whose last triggers are those of its fingerprint, it takes them out of
  the map in memory: the Classic triggers page never lists them. When they are not (another program changed them),
  the text changed after the last build here and the map has blocks (also a text with no source CRC, as
  `stardraft-cli` writes it), or the map has no blocks and no text, they stay as classic triggers and a save does not
  build. The page says so; Rebuild (refused while the generated triggers are found in TRIG by their CRC, while the
  changed triggers that the open found at the fingerprint's place are in TRIG unchanged, or when the fingerprint does
  not read), Use blocks or Use text decide.
- TRG-130: Each save (and File > Export) builds the blocks into the saved map, after the classic triggers, and keeps the
  text (`stardraft\dynamic-triggers.l`) and the fingerprint with the text's CRC (`source <crc>`) as files of no undo
  step. Blocks that do not build: the save builds the last text that built, else no dynamic triggers, and says why.
  The map in memory does not change. A save does not build while the last generated triggers are in the map again (an
  undo: found anywhere in TRIG by their CRC); it says so, and the page shows it. The fingerprint
  keeps the CRC of the first generated trigger (`head <crc>`). A save into an EUD project's map (a project made from
  the open map) puts the generated triggers into the map as classic triggers (one undo step, built once more, the
  fingerprint updated), says so, and never builds again, also when the write fails; when they do not build, the save is
  refused with the reason. A later save into that map that does not find them (an undo) says so and adds nothing.
- TRG-131: File > Export keeps the three dynamic triggers files by default ("keep in export").
- TRG-155: The Triggers workspace and the Dynamic triggers page have a splitter (an 8 px gap with a line; 5 px in the
  Triggers workspace) at each edge of the middle: a drag of the left one changes the list's width, a drag of the right
  one the code pane's width (kept in the settings; the middle keeps 240 px).
- TRG-156: Create units with properties: a click on its properties opens a list of them (Hit points, Shields and Energy
  in percent, Resources, Hangar units; the states Cloaked, Burrowed, In transit, Hallucination and Invincible). A click on a
  state turns it on or off, on a value asks for it; the list stays open until Esc. The block shows the properties that are
  not their defaults, and the build puts them into UnitProperty(...) (only these names, values in range).
- TRG-132: The page is Classic triggers | Dynamic triggers as tabs at the top of the Classic triggers page, for a classic map
  only. It has the layout of the Triggers workspace: the blocks as a list at the left in categories (TRG-149; drag to
  move, F2 renames, Delete), the selected block in the middle (a trigger's conditions and actions as blocks; a For each holds its
  actions under it, folds, and takes actions dragged into it or out of it), and `</>` shows the code pane at the right:
  the LangUMS text with the selected block's lines marked, or Generated triggers (n), read-only. Each edit of the
  blocks is one undo step. The page builds the blocks on a copy of the map after each change: what a save makes, and
  the issues on their blocks. A For each reads "For each player in Player 1, Player 2, index i"; a click on a list's items
  opens the picker of its kind (the values of the action fields; numbers and texts are typed), and a list of locations
  has Select on map (TRG-134) in its menu, which adds the location to the list. A new list has the first values of
  its kind, as many as the first list has.
- TRG-246: A condition or action of a Dynamic trigger or a classic trigger has the keys and the menu of each list of blocks (docs/dev/PATTERNS.md,
  "Lists of blocks"): Shift+click and Ctrl+click choose several of one list; Cut, Copy, Paste, Duplicate, Delete, Alt+Up,
  Alt+Down and a drag act on all of them, as one undo step. Conditions paste into conditions, actions into actions. After
  Undo the keys go on with the selected block. Tests: `map-dyntrig-keys`, `map-classictrig-keys`.
- TRG-133: Import a .l file adds the file's parts as blocks after the selected block (TRG-148).

### Dynamic triggers (step 3: LangUMS's language as blocks)

- TRG-141: The definitions are blocks: a function (`fn name<T...>(params) { actions }`; a parameter of a kind (player,
  location, unit type, number, text) is a template parameter, known when the map is built; a Variable parameter is a
  value of the game), a global variable (`global name = value;` with a number, `true`, `false` or a constant; or an
  array `global name[size];`, size 1 to 1024), a constant (`#define NAME value`) and unit properties (`unit Name {
  HitPoints = 50, Invincible = true }`: hit points, shields and energy in percent, resources, hangar, and the flags
  cloaked, burrowed, in transit, hallucinated, invincible; at least one). A definition's name is an identifier that no
  other definition has and that is not a word of LangUMS; a rename changes each use in the program (values,
  expressions, Run function, Set variable, Create units with properties). On map start is `fn main()`: one for each
  program.
- TRG-142: The program's actions: If (a condition; its actions; Else's actions when it has Else), While (a condition;
  its actions), New variable (`var name = value;`, a name that the place does not have), Set variable (a variable of
  the place or an array's value `name[index]`; to `=`, plus, minus, times, divided by: `x = x op (value);`, plus 1
  `x++;`, minus 1 `x--;`), Run function (the function, then a value for each parameter, of the parameter's kind; a
  change of the function's parameters changes each Run function of it), Return (`return;` or `return value;`), Wait
  (`sleep`), Run the waiting triggers (`poll_events()`) and Clear the waiting triggers (`clear_buffered_events()`).
  If, While and For each hold actions; an action is dragged into them and out of them; they fold.
- TRG-143: A value can use the names of its place: the constants, the global variables, the function's parameters,
  the local variables before it in its list and the lists around it, and the items and indexes of the repeats around
  it. A number of a condition, of Wait, of a talking portrait, of a leaderboard's goal, of Modify units' percent and of a template
  parameter takes only the names that are known when the map is built (constants,
  repeat items and indexes, template parameters); a number of the other actions also takes variables, `random()`
  and the program's functions. If's and While's conditions, a variable's value and Return's value also take `<`, `<=`,
  `==`, `!=`, `>=`, `>`, `&&`, `||`, `!` and `is_present(players)`. A repeat's list of numbers takes numbers and
  ranges only. A value that does not fit is refused with the reason; in the file, it is an issue on its block. A
  function that runs itself (also through another function) is an error on it, and nothing builds.
- TRG-144: A trigger can have a For each of its own (next to Preserve trigger): a repeat template around the
  handler, one trigger for each item, with its lists and index as in TRG-125. Its conditions, actions and players can
  use its items (`players(P)`).
- TRG-145: Each built-in function and event condition of LangUMS is a block: also the units' Modify, Move a location,
  doodad state, invincibility, AI scripts (with and without a location), the minimap ping, the talking portrait,
  alliances, shared vision, mission objectives, the countdown timer (set, add, subtract, pause, continue), unit speech,
  pausing the game, the next scenario, the leaderboards with a goal and their computer players, Create units with unit
  properties, the conditions of the least and the most (commands, kills, resources, score) and a global variable's
  value. `random()` and `is_present()` are values (TRG-143). `debugger()` has no block: StarDraft has no debugger.
- TRG-146: A handler that runs a function is direct when the function's actions all have known values: LangUMS puts
  them in the handler's place, also a function's template parameters. A Variable parameter, a variable, Wait, If,
  While or Return in the function (or a function that it runs) makes the handler go to the runner, with the reason. A
  reason that names a variable says so ("it uses the variable "waves""); a current-player mismatch is the reason only
  when no later action needs the runner.
- TRG-147: On map start's actions run once when the map starts, then the program checks the triggers again and again
  (`while (true) { poll_events(); }` at the end), unless its actions run the waiting triggers themselves. When its
  actions before that loop all have known values, they are a direct trigger (Always, runs once, the first generated
  trigger; its owner as TRG-116), and the program needs no runner for them; else On map start goes through the runner
  with a warning on it. Pausing and continuing the countdown timer, unit speech and the game, and the next scenario
  are direct actions too.
- TRG-148: Import (also Use text, TRG-129) reads the file's parts as blocks: `#define` lines (constants), globals,
  unit properties, functions (the template parameters' kinds from their uses in built-in functions), `main` (On map
  start; its `while (true) { poll_events(); }` at the end is not an action, and a `main` with only that loop is no
  block), handlers, and a repeat template around handlers (a trigger with its own repeat for each handler). The `//`
  lines right above a part are a trigger's name and comment, or a definition's comment. Locations are found by their
  names in the map; a list's kind comes from its items. Each part that the blocks cannot have (a call that is not a
  block, a location that the map does not have, `else if`, a local array, a text joined with `+`, `#undef`) is a
  LangUMS code block with its text and its comment lines. `#src` and `#dst` are left out. The text of imported blocks
  read again gives the same text. With an On map start in the program, the file's On map start actions go after its
  actions.
- TRG-149: The list at the left has three categories: Definitions (the functions, global variables, constants and unit
  properties), On map start, and Triggers (the triggers and the code blocks). A block moves only in its category (the
  program keeps the order of the categories' blocks). A category with no block selected shows its New buttons; On map
  start before it has a block shows Add action (the first action makes it). Add definition... in the commands
  adds a function, a global variable, a constant, unit properties or (when there is none) On map start.
- TRG-150: LangUMS's preprocessor replaces a `#define` name as a whole word, not in a string (a constant `P` does not
  change `Player1`); `pause_countdown`, `unpause_countdown`, `mute_unit_speech` and `unmute_unit_speech` are known
  (upstream compared them with `()` in the name). `third_party/langums/README.md` lists the changes.
- TRG-254: The program runner calculates as the text says: + - * / with whole numbers from left to right (* and / first), a
  difference below 0 is 0, a number divided by 0 is 0, comparisons of two expressions, `&&`, `||` and `!` with long
  parts, loops in conditions and loops, and an amount or a unit count from a variable. `random()` has no values in its
  brackets (0 to 255); `random(10)` is an error. Unit test: `dynamic_triggers_test` runs the triggers of such programs.
- TRG-151: The page's status line always shows how many triggers a save puts into the map ("On save: N triggers"):
  also with no blocks (0), and when the blocks do not build or their file does not read: then a save compiles the last
  text that built against the map (Editor::dynamicSave), and the line shows that count ("the last ones that built")
  or 0, then why the blocks do not build. The warning that Player 8 runs triggers but is not in the game (TRG-117)
  has a Fix button: Player 8 becomes a Computer player and, when it owns no unit, gets a start location near the top
  left corner (Editor::makeTriggerRunner), one undo step. Snapshot case `map-dyntrig-fixrunner`.
- TRG-152: Timers: Start a timer (a name and seconds, known when the map is built), Stop a timer, and the conditions
  Timer ends and Timer runs. Each timer name is a death counter of Player 8: LangUMS's unused unit types that the map's
  triggers and units do not use (dynamicTimerCounters), nor the program's own blocks, unit type lists and LangUMS code,
  in the order of first use; none left: an error on the block.
  Start sets it to seconds x 1000 / 84 (to the nearest cycle) + 1, Stop to 0; Timer ends is Exactly 1 and Timer runs At least 2, and these deaths do
  not choose the trigger's players. After the blocks, the text has the timers' triggers (the line `//! Timers: `, which
  no name or comment makes), for each timer
  2 triggers of Player 8 with Preserve trigger: Exactly 1 sets it to 0, At least 2 subtracts 1. A build with timers and
  no runner adds LangUMS's 5 hyper triggers (Always, Preserve trigger, 63 x Wait 0) for Player 8, so a trigger cycle
  is 2 frames (84 ms at Fastest). Wait stays the classic Wait. Unit test `timers`; snapshot case `map-dyntrig-timer`.

### Select on map

- TRG-134: A location value, a one-unit value and a block's point can be selected on the map. The value's pop-out has
  "Select on map...": the first item of a location's list (Classic triggers, the Triggers workspace, a per-player
  location's values, Dynamic triggers, a Cosmonarchy BW area or position) and of a one-unit value's list, and a button
  in the number pop-out of a point's x or y. The page's own list stays. A Repeat's list items are not selected on the
  map.
- TRG-135: The pick shows the Map workspace with the mode that the value needs (Units for a unit, Locations for a
  location or a point), the Units layer and the locations, and the camera at the value's object (a location, a unit, a
  point other than 0, 0). The object under the mouse that a click selects has an outline, and the current value a dim
  one. A click sets the value; Esc, Cancel, a right click, another workspace or another tab leave it as it was. The
  click goes to the pick before the stack list, the pipette and the hidden-layer check. After the pick the workspace,
  the mode, the palette's pick, the tool, View > Show locations and the Units layer are as they were.
- TRG-136: A value selected on the map is one edit: one undo step in the Triggers workspace and on Dynamic triggers; on
  the Classic triggers page a change that goes into the map at once (one undo step). The page shows the same trigger
  and entry again; when the entry or its type changed, the value does not change and the status bar says so.
- TRG-137: A point is two values of one block: the value data's fifth field `point.x` and `point.y`
  (`TriggerDef::pointX`, `pointY`; Order one unit to a point, Place unit at point, Move a location to a point, Right-click as a player, Ping
  the minimap as a player, Tile at a point). A pick sets both, in pixels (Alt+click: the middle of the location
  there). "x, y" typed or pasted into x or y sets both (one undo step). Shift a location and Grow a location have no
  point (their x and y are distances).
- TRG-345: Move a location to a point has a size (the value type `LocationSize`). Keep its size, the default of a new
  action (`sd_locTo`), moves the four sides by the same distance: the center goes to the point, and the size stays to the
  pixel, also when a part is outside the map. Shrink it to a point is eudplib's `setloc` with two coordinates: the four
  sides go to the point. An action saved without a size, and an imported `setloc`, shrink it to a point, as before.
- TRG-138: A Cosmonarchy BW area or position takes only a location with a name that the mod reads; it gives the name
  (quoted when it has a space). A position takes a point too: "(x y)" (Alt+click: the location there).
- TRG-139: Find in triggers can show only the triggers that use one location, one unit type or one placed unit (from the
  map's menus, OBJ-100). A use of a unit type is a unit value with its number, a For each unit block's values, a unit
  argument of a Cosmonarchy BW command, or a per-player unit type's values. A group that has the type (Any unit, Men) is no use.
  Another use is a location value with the location's number (not a field that holds a block's variable), a For each
  location block's values, a Cosmonarchy BW area or position with its name, a per-player location's values, epScript code
  (the epScript blocks) that names it, a one-unit
  value `@<serial>` or a unit variable's default value with its serial. With no use, the status bar says so and the
  list does not open. epScript code names a location by its name in quotes, or by its number where a function of the game
  or of eudplib takes a location (`MoveLocation`, `Bring`, `setloc`, `$L`...). Comments, longer texts and the texts of
  functions that show them (`printAll("Base")`) are no use; a name in quotes in an unknown function is one.
### In a collaborative session

- TRG-140: While the open map is shared (SVC-50), its triggers are read-only for the host and the guests: Classic
  triggers, Dynamic triggers and the Triggers workspace show "Triggers are read-only while this map is shared" in one
  line (a lock before it). Dynamic triggers has no commands then, and its code field is read-only. An edit that gets
  through does not go into the map or into triggers.json: the page shows the triggers as they were, and the status bar
  gives the same line. The Triggers workspace's Undo and Redo do nothing then (TRD-13).
- TRG-170: The help has a page for the classic triggers (`classic-triggers.html`) and one for the EUD blocks
  (`eud-triggers.html`). Each condition, action and value block that the editor offers has a section there: its sentence, what
  it does, each value (its kind, range and default, and what it is for in this block), an example and what to watch out
  for. `tools/trigger_help_pages.py` makes both pages from the program (`stardraft-cli trigger-types` and
  `trigger-blocks`) and the texts in `tools/trigger_help/`; it stops when a trigger or a value has no text.

### Classic triggers as text

- TRG-176: The Classic triggers page's code pane (TRG-188) has all classic triggers of the map as text that can be edited
  or replaced. Edit > Triggers > Edit triggers as text opens it at the selected trigger; Edit as text in the trigger list's menu at
  that trigger. The syntax is SCMDraft 2's: `Trigger("players"){`, `Conditions:`, `Actions:`, an optional
  `Flags:` line of 32 binary digits, `}` and SCMDraft's separator line. Each entry is `Name(values);`, with the names,
  value words and argument order of SCMDraft (Chkdraft's TextTrigCompiler is the reference). A disabled entry starts
  with `;`. The line numbers are left of the text (the caret's line brighter), as the errors give them. The selected
  trigger's lines are tinted, and a trigger selected in the list comes into view.
  The text has the colors of the epScript code: headings, names of conditions and actions, texts, numbers, other values and
  comments each have their own. A disabled entry is faint.
- TRG-177: The text writes a location, switch, force, unit or AI script by its quoted name; a name that an earlier one
  has, and a value with no name, is a number. A Deaths condition or Set Deaths action for a player above 28 is
  `Memory(...)` or `Set Memory(...)` (with `Masked` when it has a mask); a type that has no name is `Custom(...)` with
  all its fields. A string is quoted with the escapes `\n \r \t \" \\` and `\xHH` for bytes that are not UTF-8.
- TRG-178: Reading is lenient as SCMDraft's: any case, spaces in names ignored, `//` comments, numbers in place of
  names, StarEdit's longer unit names, and the old names of renamed actions. A trigger has at most 16 conditions and 64
  actions.
- TRG-179: While the text is typed, the line under it says what is wrong and where (300 ms after the last key; that line is
  tinted), or "No errors" and the number of triggers. Revert and Apply (Ctrl+Enter) show while the text is changed. Apply
  reads the whole text. An error changes nothing, and the caret goes to its line. Read with no error, the text sets the
  map's triggers in one undo step; a trigger (or an entry) whose text did not change keeps its bytes, also when triggers
  or entries before it were added or deleted. A string that an earlier Apply made and no trigger uses now is emptied. The
  map's text read again changes nothing. Triggers changed on the page after the typing started: Apply says so first.
- TRG-180: Import file reads a text file (UTF-8, else Korean or Western, as map texts are read) into the pane;
  Export file saves the pane's text as UTF-8 with Windows line ends. Neither changes the map until Apply. A shared map's
  triggers (TRG-140) are read-only there. A file in the other syntax (TRG-230) sets the pane to that syntax.
- TRG-230: The More menu over the text has Syntax colors and Line numbers, on or off, and the syntax of the text, all kept
  in the settings: TrigEdit (TRG-176) or TrigEdit+, which is
  TrigEditPlus's: `Trigger { players = {P1}, conditions = {...}, actions = {...}, flag = {...}, starting_action = N }`, with that
  program's names, argument order, constants and AI script names. TRG-177 to TRG-180 and TRG-196 hold for both. Only
  triggers with their values are read: Lua code (variables, loops, `..`, sums, functions of its own) is an error that says so.
  `Disabled(...)` turns an entry off. An address is `Memory` or `SetMemory`. What that syntax does not have: a mask is the last value of
  `MemoryX`, `SetMemoryX`, `DeathsX` and `SetDeathsX`, and a sound's length comes last in Transmission and PlayWAV. Unit properties
  are a table (`{hitpoint = 50}`), read into a set of the map (TRG-187; a set that no
  trigger uses after Apply is free again; not in TrigEdit, whose text has only its number). A type with no name is `Condition(...)` or `Action(...)`.
  A change of the syntax converts a changed text. If the text does not read, has unit properties that the map does not have
  yet, or has a change that the other syntax cannot show (starting_action, a player's value), it stays as it is and the line under it says why. Text in the other syntax is an error that names the menu's choice.
- TRG-196: A changed text stays in the pane, for its map, while another trigger, workspace or tab shows. Save and
  the close of the map apply it when it reads and the triggers are as they were when the typing started. Else it stays: the
  status bar says so after a Save, and a close asks before the text is discarded. Undo, a tab switch and the page's own
  changes do not touch it. The caret, the scroll and the keyboard stay in the pane after Apply.
- TRG-202: A set with random blocks starts the random numbers anew in each game (`randomize()` in `onPluginStart`): without it
  they are the same each time. Set the random seed after it keeps its number.
- TRG-228: A list's item or a player array's value in a text has Item number, or Which player, first in its menu, in the text box and
  on the block. Insert value asks for it when the variable is a list or a player array.
- TRG-205: A unit type or a location can also be a number variable or an item of a list (`types[wave]`), checked as in a number. The
  picker lists the lists, then asks for the item.
- TRG-355: Each place that asks for an item of a list asks in the same way (`askListItem`): Change a variable, Change a list item, Check a list
  item, List item, a unit type or a location from a list, and a value in a text. A list: the pop-out "Item of scores 0-7", as for the other
  values. It suggests the project's variables, and `current player` for a list of 8 items or more, also outside For each player
  (`ValuePopSpec::listItem`). A player array: a list with the current player, Player 1 to Player 8, and Type number or expression. A typed
  value suggests `current player` between the [ ] of a list. Cancel keeps the value of before. A typed `the current player` is the same as
  `current player`. Tests: `typed-list-item-set`, `typed-item-*`, trigger_test.
- TRG-203: A leaderboard's label is a text, or one text variable alone (it follows the variable). A sum or a value in it is an error.
- TRG-204: Set to of a map building's hit points above its maximum (units.dat in use) is a warning: the game can stop when it is hit.

### Timers

- TRG-207: A timer is a kind of variable: a length in seconds (up to 3 decimals) or frames, or a constant; what happens when it
  ends (repeats or stops); when it starts (at map start or by a trigger); one for the whole game or one for each player (all 8).
  A new one has 30 seconds, repeats, starts at map start and is one for the whole game. An unknown setting in a file loads as
  the default.
- TRG-208: A timer is stopped, running or paused. "Ends" is no state: it is true in one trigger cycle, the first at or after
  the end, for all triggers of that cycle. A timer that repeats is running in that cycle, one that stops is stopped.
- TRG-209: The time is exact: a frame is 42 ms, and the ms that whole frames leave over go into the next round, so a timer that repeats
  does not drift. When several rounds end in one cycle, each later cycle has one end until it has caught up: no round is lost.
- TRG-210: Start begins a round with the full length, also for a timer that runs. A length in Start is for that round only. A pause keeps
  the time left. The time left can be changed while the timer runs or is paused, and at 0 the timer ends.
- TRG-211: Frames passed is 0 in the cycle in which a round starts and goes up with each frame while the timer runs. Only a timer
  whose frames or seconds passed a block reads has a counter for them.
- TRG-212: In a number, a timer is its seconds left, rounded up. In a text, `{name:m}` shows it as minutes and seconds
  (1:05). A timer for each player takes a player: `name[player]`, or the current player.
- TRG-213: The timers are counted after all the triggers of a cycle, so each trigger of one cycle sees the same time and state,
  except for what the triggers change in it. A timer that waits costs almost nothing. A set with no timer has no code for them.
- TRG-214: Warnings: a timer that starts by a trigger with no Start that is on (epScript with its name can start it); a timer
  condition in a While loop; Ends in On map start; and without EUD Turbo a length below 31 frames, or frames passed. EUD Turbo changes
  the problems only, never the code. In Run local block a timer action has the warning of the variables (TRG-97).

### Effects

An effect is images of the game, blended in layers and shown at a place. What the game draws was looked at in Remastered
1.23.10 (`docs/dev/in-game-checks.md`, "Effects"); a rule that was not has "not checked" there.

- TRG-256: An effect is a kind of variable: up to 8 layers from the lowest to the top one, and whether it repeats. A layer has an
  image, its frames (one, or a range that plays in a loop, each for the same number of game frames), a look, a place from the
  effect's place, how far it moves while it shows, when it starts and how long it shows, and whether it is visible. A value out
  of range in a file loads as the nearest one, an unknown look as Original. A set with an effect saves as version 11.
- TRG-257: An effect lasts until its last visible layer ends, with all copies of its pattern (an area in an effect that repeats: its cycle, TRG-264). It takes one sprite for each
  frame of each visible layer, and of each copy, for the whole game. A frame that two layers show counts twice.
- TRG-258: Show an effect starts it at the middle of a location, also when it shows already. Move an effect changes its place and not its
  time. Hide an effect hides it at once. An effect that does not repeat hides itself at its end. An effect is in one place at a time.
- TRG-259: No animation script of an image runs, because an attack or death script deals damage, makes sprites or deletes its image.
  Each picture is a sprite with no unit, so Kill, Remove, Bring and the unit loops never reach it. At map start a unit is made
  with the script 193 (flat colors) or 203 (the other looks), its sprite is taken, and the unit dies with a spare sprite. One
  invisible Scourge moves the pictures: For each unit passes over it, and it is made again when a trigger removes it. Each .dat
  value that a picture needs is put back before the triggers go on, and the two locations used for the moves too. The
  units are made for the last player slot that nobody plays (Player 8 when all play), and each one is given to Player 12 in the same cycle, also the Scourge that stays: no
  trigger for the units of Players 1 to 8 counts or removes it. When a trigger gives it to another player, it comes back in the next frame. The pictures keep the color of the player slot. After each move it gets no order again: Move Unit gives a computer's unit
  an order that stops the game. Hidden pictures wait in the map's bottom left corner, behind the minimap
  panel: a very large one shows its edge there.
- TRG-260: Errors: an effect without EUD Turbo; a frame that the image does not have; a flat color with a frame past 16 (the frame
  is the unit's direction); all effects and the map's units together over 2500 sprites; an effect block in Run local block
  (a desync). Warnings: an effect with no image; more than half of the 2500 sprites (not when units have sprites of their own: TRG-381). The totals are for the pictures too (TRG-321), also with no effects. The frames are those of the project's images.dat.
- TRG-261: An effect has its own page in the Elements workspace (TRG-340). The stage shows it on the map's terrain, in the map view's
  graphics (SD, HD2, HD or Carbot), as it plays; an effect that does not repeat plays again after a short pause. A click selects the top
  layer there, a drag moves the selected layer (or, when it is not under the mouse, the top layer there), and the handle sets where it moves. A drag is one undo step, and Esc cancels it. Other keys do nothing during a drag.
  The page is compact, so that the stage gets the room: a layer is one line (its tooltip has the color, the frames and the copies;
  a small drawing shows that it has a pattern), all colors are in one row, and Add image is the + in the heading of the layers (a
  button with its name while the effect has no layer).
- TRG-262: A new layer of an image that does not turn plays its frames (at most 24). Another one is a still picture. A flat color
  limits the frames to 0 to 16, on the page too. An effect with no layer shows the ready-made effects.
  Five of them are scenery: Pond, Wake (up is the way of the boat), Rain, Snow and Shade. Their images look nearly the same in HD and SD.
- TRG-263: A flat color keeps how see-through a glowing image is. The preview draws an image as the .dat files say, with the project's
  edits, and in the color of the player that the pictures belong to.
- TRG-264: A layer can have a pattern: 2 to 32 copies of it round its place. Its size (1 to 1024 pixels) and its angle (0 is up,
  90 is right) say how far it reaches and where to. Ring: evenly on a circle, the first copy at the angle. Cross: four arms from
  the middle out, so a multiple of 4 copies. Fan: on a quarter of a circle, its middle at the angle. Spiral: each copy 45 degrees
  further and farther out. Trail: a line from the layer's place. Each copy starts the delay (0 to 60 game frames) after the one
  before; on a cross, all four arms go on together. Area: over a square, its size is from the middle to a side, and it has no angle;
  the copies are even but not in rows, and each is far from the ones before it. In an effect that repeats, an area
  has a cycle of its own: copies times delay, or one copy if that is longer. It goes on over the effect's end, also when another
  layer or a sound makes the effect longer, so as many copies show at each time. A copy has the layer's frames, look, movement and length. Copies are at one
  height, and the lower one on the screen is on top.
- TRG-265: The page shows nothing of patterns until a layer has one. The layer's right-click menu gives the patterns and their
  keys: 0 for none, 1 to 6 for a pattern, + and - for more and fewer copies. Each pattern in the menu has a
  small drawing of its shape. With a pattern, the stage draws the shape with a dot for each copy (a full one while the copy shows)
  and has a handle for its size and angle (it snaps to each 45 degrees, and waits at the stage's edge when the pattern reaches
  farther). The right side then has the patterns as tiles, 32 dots that set the copies with a click or a drag, and the fields
  Copies and Delay. On the timeline a handle after the layer's bar sets the delay; a cross with one copy on each arm has none. The
  mouse on a color or a pattern tile shows it on the stage, and only a click changes the layer. In a number field these keys type. When the right side is higher than the page, the wheel scrolls it.
- TRG-266: Show an effect in a direction turns it: 0 is up (as the effect is made), 64 right, 128 down, 192 left, in 32 steps. The
  places and the movement of every layer and copy turn. An image that the game turns (Gfx Turns in the project's images.dat, from 17
  frames on) turns too, mirrored to the left; it then takes sprites for all 32 directions, in this effect only. Other images change
  only their place. Show an effect shows it as it is made. The page can show another direction (the right-click menu, or the
  keys , and .; while the stage is turned, it has a dial that turns it further): this is a preview and is not in the project, and a drag on the turned stage changes the effect as it is made.
- TRG-267: An effect can have up to 8 sounds, each with a game frame at which it plays, for all players, each time the effect
  shows or repeats. An effect lasts at least until its last sound starts. Move and hide do not play or stop a sound. A sound that neither the map nor the
  game has is a warning. The page shows nothing of sounds until the effect has one: Add sound is in the right-click menu (the
  key S), at the playhead or where the timeline was clicked. With sounds, the timeline has a row for them: a drag changes the time,
  a click plays the sound. The preview plays the sounds after the user pressed Play, not when the page opens.
- TRG-268: Effects are made in the Elements workspace (TRG-340), and the blocks take them by name. They are in
  the trigger set's Definitions, but the tree of the Triggers workspace does not show them, and Effect is not a kind of New
  variable. The list of a block's effects ends with New effect: it makes one, the block takes it, and the workspace shows it. Go to
  definition in a block's menu, and a problem of an effect, show the effect there. Rename also changes the blocks that name it.
- TRG-321: Show a picture (`act.pictureshow`) shows a picture of the project (AST-67) with its middle at a location: in a
  loop, once and it stays, or once and it hides. Hide a picture (`act.picturehide`) hides it. Every player sees it. A picture has one place at a time: Show
  picture again moves it and starts it again. Without EUD Turbo it is an error: the dots get their colors in the first game frames.
- TRG-322: The dots of all pictures are made at map start, up to 30 in each frame, by units of the effects' player (TRG-259), which
  the unit loops pass over. A picture that a trigger shows
  before its dots are made comes when they are ready (2400 dots take about 80 frames).

### Elements: texts, icons and menus

In the code and the files, an element of these kinds is a "drawing". The program's texts say element, text, icon or menu.

- TRG-330: A drawing is a kind of variable (`drawing`) of the trigger set. It is made in the Elements workspace (TRG-340). Its parts are blocks that only a drawing can have, in the order of
  the list: a text (`act.drawtext`), a command icon (`act.drawicon`), a frame or a filled box (`act.drawbox`), and a button (`act.drawbutton`). A text and a button have a name, which no other part of the drawing has: a new part, also a pasted one, gets a free one. Each part has its place
  in the drawing, its color and its outline. The game draws them with sprites of one map pixel.
  The outline is off, a shadow (one dark pixel at the lower right of each pixel, as StarCraft's small letters have; the default of a new text or icon), thin (on all four sides) or strong (thin, twice as dark).
  A text with a shadow needs about a third fewer pixels than one with a thin outline.
- TRG-331: Show an element on the screen (`act.drawshow`), Show an element on the map (`act.drawshowat`) and Hide an element
  (`act.drawhide`) set which players see it. On the screen, X and Y are from the upper left corner of the game view, and the drawing
  stays there when the player scrolls. On the map, its middle is in the middle of the location, and it moves with the location. A
  shown drawing computes its values again in each frame, for the player who sees it. A player has each drawing one time: showing it
  again moves it. A drawing that no block shows, or with no parts, is a warning. A box is 1 to 200 pixels wide and 1 to 100 high, and only
  numbers can set its size. A file with a drawing is format version 13.
- TRG-332: Every computer has the same pixels, made at map start before the pictures' dots (TRG-322), and uses them for its own
  player's drawings. So of each color, the map makes the pixels of the player who has the most, not of all players together. Which pixels are
  in use, and where, can differ between the computers. These things keep the game the same on all of them: the unit that moves the
  pixels has no sight and a negative size while it moves, its path flag (0x40000) is cleared after the moves, and the pixels' sprite type is 0.
  After the moves, the unit goes back with a spare sprite of type 0, never with its own, and its flags, order, place and movement are as before the moves. So a player can press F5 (HD or SD) at any time.
- TRG-333: The map makes exactly the pixels that its slots need at the same time (TRG-338), with at most 2400 sprites. When one pixel in each sprite is not enough, some sprites have two (TRG-383). When that is not enough, it is a warning.
  A part on the map that is more than 48 map pixels outside the view of this computer's player has no pixels, and gets them again when the view comes near. So slots whose
  drawings all stay at their places on the map count with the most that one view (853 x 480, and the 48 on each side) can show. A drawing that a trigger shows on the screen or at a location counts in full, also one that has a part with a variable as its X or Y.
  At map start, while units that make pixels or the images of effects are on the map, and for 2 frames after, no computer moves its pixels: the game moves these
  units apart with random numbers, and the players would lose each other. The unit that moves the pixels goes back to its place in each frame on all
  computers, also on one that moved no pixel.
  Of each color, a slot needs what its largest drawing needs. A number in a text counts with the digits of its sample, each as the digit with the most pixels. A drawing that
  gets too few pixels loses its outline first, then its last pixels. When others give pixels back, the game draws it again in full.
- TRG-334: "Show element errors" (`drawerrors: 1`) shows a message in the game for a part of a drawing with too few pixels: the drawing's name, the
  pixels that it needs and the free ones, only on the screen of the player who should see the drawing. It is off in a new project. In debug
  mode (PRJ-64) the messages always show, and the setting is on and cannot change. It shows on the Project page only when the
  project has a drawing, and it does not go into the .eds.
- TRG-335: The icons and letters come from the game's files when the map is built, and the map has only the ones that it uses,
  packed: run lengths for an icon, one bit a pixel for a letter. An icon has its bright pixels, or all of them (the dark ones
  in gray). All icons have a frame of the same size, and the bright pixels of each are in its middle, so another icon changes neither the
  size nor the place. A few icons lose dark pixels at their edge, which are outside that frame. The letters are the codes 33 to 126 of the fonts 8, 10, 12, 14 and 16, without their shadow and smooth edges. Color codes do not show.
  Two letters that have more room between them than usual are up to 2 pixels nearer; digits keep their places.
  A text has room for 10 digits of a number and 32 letters of a text value; more than that does not show.
- TRG-336: The page of a drawing shows it as the game does. A drag
  moves a part, as long as its place is a number. The selected block that shows a drawing has the same picture.
- TRG-337: A button of a drawing has a name, a text in the middle of its box, brackets, a frame with round corners or no frame, and a hotkey. It can also have
  a command icon (`icon`) at the left of the text or over it (`iconat`), or an icon and no text. The icon has the color of the text, its brightest pixels are white (all of it in a white button), and its dark
  pixels are not drawn. An icon that is larger than the button is a warning. A file with such an icon is format version 15. A button has
  no conditions and no actions: Button clicked (`cond.drawclick`) is true in one trigger cycle for the player who clicked it. More than one
  trigger can use the same click. Turn a button on or off (`act.drawturn`) sets it for the selected players; all buttons are on at map start. Under the mouse, its frame is
  white (green when it is white), and a button with no frame gets brackets. A button that is off is dark blue with no
  frame. The first letter of the text that is the hotkey is white (green in a white text). The hotkey works while the player sees the drawing
  and does not type in the chat, and a key that is held counts once. The player's computer finds the click, and MSQC sends it to all computers
  (M4). It counts in the same frame on all of them, if the player still sees the drawing and the button is on. A click below 346 of the
  game's 480 lines does nothing, because the console is there. A button that no trigger uses, or with a text that is wider than it, is a warning.
- TRG-338: A drawing can have a slot (`slot`). A player sees one drawing of a slot at a time: to show one hides the others of the slot for
  this player. So they share their pixels, as a menu and its submenus do. A drawing without a slot has its own pixels.
- TRG-339: Set the text of a label (`act.drawsettext`) changes the text of a label or a button for the selected players, with the values of that
  moment. The text stays until a trigger sets another one, also while the drawing is hidden. The text with the most pixels counts for the slot. A label that a trigger sets
  has room for 95 bytes.

### The Elements workspace

- TRG-340: An EUD project has the workspace Elements. Its list has the drawings (texts, icons and menus), the pictures (AST-67) and the effects of
  the project, each with its number of sprites. New element makes one: Text, Icon and Menu are drawings that start with other parts, Picture adds
  files, Effect starts with the ready-made effects. At the right is the page of the open one. An element has only its look: triggers show it and say what a click does.
  A right click gives Rename (F2), Duplicate (not for a picture) and Delete (Del). Rename also changes the blocks that name it. Up and Down go through the list. An
  element with an error has an icon in place of its number. The tree of the Triggers workspace shows no elements.
- TRG-381: Units get sprites of their own when the project has More units and sprites, or by themselves when the elements' pixels, the pictures' dots and
  the units on the map need more than half of the game's 2500 sprites. Then what never changes of the elements is fixed. It is looked at in each drawing with a place on the map
  that shows from map start, has no slot, and that no block names: each icon, box and text, but not a button, a part that a block names, or a value in a text. Of a text with a value, the words before
  the value are fixed (up to the last space). The map makes these pixels at their place, once, and they take none of the 2400 (TRG-333). Of two fixed pixels at one place, only the one of the later part is made (as the page shows it), and the
  pixels that change are over them: the game gives the units' sprites no order. So a picture is never fixed (its dots lie over each other). Everything else works as before, also in a map with fewer sprites. It does not come on by itself when the project has own epScript files, when code in a block names a sprite, or when the map uses Survive deadly hit, Give this unit, Set unit color or Custom unit color:
  no trigger can use a unit's own sprite. A map can have 10,000 fixed pixels (StarCraft: Remastered stops at about 13,400), and a player can see 4000 pixels at once (at about 5,000, F5 stops the game; with 40 units that fight in the view, at less than 3,800, and with 650 units at 2,900, so more than 2600 with the pictures and effects is a warning):
  more is an error, and with the pictures and effects a warning. A pixel less than 64 pixels from the map's edge is made inside and moved there (a unit made at the edge can stop the game). When a trigger removes the unit that moves the pixels or effects, a new one gets a sprite that the map kept from before: there are up to 40, fewer in a map that is nearly full (100 stay free), and after that the elements no longer change. `sd_moreCycle` gives the game the longer lists of sprites and images after the movable pixels and effects are made, and with the option also bullets and orders: euddraft's `[unlimiter]` does it
  at the start, which stops a map with elements, so the `.eds` leaves it out and `generated/sdmore.py` sets its flag only.
- TRG-382: Show an element permanently (`act.drawstay`) and Show an element permanently at its place (`act.drawstayhere`) make the pixels of an element fixed (TRG-381) when they run: for all players, with the values of that moment, in the
  middle of a location or at the element's own place. Nothing can change or hide them, and they take none of the 2400. The blocks turn on TRG-381's sprites for the units. At one place, an element is made once, so the block can be in a loop (the map keeps up to 3500 places).
  The pixels are units and sprites of the game, so each computer must make the same ones: a text variable or a value that can be different on each computer is an error in such an element, also in a text that a trigger or a button gives one of its labels. A variable, list or timer that a Run local block changes is such a value, in a text and as the place of a part. (A value that an own value block reads is not seen.) A label's text is the one of the current player, or else of the first player that has one.
  A block, code or an own script file of the project, which can work with the sprite that a unit had (TRG-381), gives a warning.
  The pixels of all fixed elements together are 10,000 at most, and with the element, no view may have more than 3000 (with the pool, the dots of all pictures and the sprites of all effects, wherever they are): an element with no room does not show at all, and Show drawing errors in the game says so. Where its parts are over each other, the later part shows. Its buttons do not show (a warning). An element that only
  these blocks show takes no pixels of the pool. The order: sddraw.eps draws the parts as always, and each pixel goes to the list of fixed ones (`sd_pcStayDot`). Format version 18.
- TRG-383: When the pixels that the slots need and the dots of the pictures are more than 2400, a pixel takes the one right below it into its sprite, when both have one color or the lower one is a shadow.
  A part with a value takes single ones only, because its digits are not known. The pool has the pixels of each color and the pairs of each kind. When a part finds no free pair (only when the plan does not fit), it takes two
  single pixels. At most 4000 pixels can be in the pool (fewer on a map with more than about 260 units or with pictures: the game has 5000 images before TRG-381; and with the fixed pixels of one view), and with more than 2600 in view there is the warning of TRG-381. A map with Show an element permanently (TRG-382) has no pairs: its blocks need room in the view. A map whose
  pixels all fit has none of this. A pair is made by three orders (185, 186, 181) that its unit gets in three frames in a row, behind the minimap, and never in the frames where the game
  spreads the orders of all units (8, 158, and so on). The .dat values for it are there from the end of the triggers of a frame to the start of those of the next. All computers make them in the same frames, before one of them moves a pixel alone. In such a map the 4 pixels at the left edge of the map stay empty.
  No trigger can give those units orders. When one of them is removed or its order is left out, the pair is made again (500 times at most).
- TRG-341: Over the page, a bar shows the game's 2500 sprites: a part for each slot, picture and effect, for the largest extra of a button under the mouse,
  one for all drawings that stay on the map when one screen cannot show them all (TRG-333; a click on it does nothing),
  and for the units on the map. A click on a part opens its element. The text at its right says how many are left for the game. It is amber when half are used, and red when none are left.
  When units have sprites of their own (TRG-381), the text says how many fixed pixels there are, and half is no limit.
- TRG-342: A drag of a text, icon or menu on another one in the list gives both the same slot (TRG-338), and a drag to the empty part of the list gives it its own again. The
  right-click menu has the same: Share sprites with, Stop sharing sprites. Rows of one slot are together, with a line at their left. A slot with one element left is removed. Pictures
  and effects cannot share.
- TRG-343: Add triggers, for an element that no trigger uses, makes the triggers of it in one undo step: Show <name> in On map start, and for each
  button <name>: <button> in On every trigger cycle, with For each player and Button clicked, ready for the actions. When triggers use the element, the button says
  Triggers and their number. Its menu opens one of them, and adds those that are missing.
- TRG-344: Undo and Redo in Elements take the steps of the triggers while a drawing or an effect is open, and the steps of the lists (AST-70) while a picture is
  open. When a step changes only the elements or only the triggers, the workspace that has the change shows.

### Elements mode of the map

- TRG-346: An element can have a place on the map: a drawing its upper left corner, a picture and an effect their middle, in map pixels. `triggers.json` has it
  as `mapX` and `mapY` of the variable, and for a picture in the list `pictures` (its name, `mapX`, `mapY` and `play`). A drawing has `mapStart: false` when it does not
  show at map start. A file with a place, or with the block of TRG-347, is format version 14.
- TRG-356: A drawing can be fixed to the player's screen in place of the map (`mapScreen: true`, format version 16): `mapX` and `mapY` are then from the upper left corner of the game view, as in Show an element on the screen (TRG-331).
  It goes back there in each game step (24 a second), from map start and with Show an element at its place. The game scrolls on its own clock, so the element lags a little while the player scrolls, most at a start, a stop or a turn. The setting is Fixed to in the Inspector, and Fix to player's screen or Fix to map in the right-click menu; the element stays where it shows.
  While an element is fixed to the screen, the map shows the player's screen as a frame: in the middle of the view, or, when it is larger than the view, where the view goes over it. Its size is the game's: 640 x 480, or with HD graphics 853 x 480,
  with a line at 640, because a player with SD graphics or a narrow screen sees only that part. The part below line 346, where the console takes the clicks, is dark. The element stays in the frame, and a drag snaps to its edges and its middle.
  Pictures and effects are always on the map.
- TRG-357: A drawing with a place shows at map start (the default), at a location (`mapLocation`: the location's number, format version 17), or only from a trigger. At a location, each player sees it from when a unit of theirs comes to the
  location (`Bring` with any unit, for each player, once in each trigger cycle) until the last one leaves. When a button or a trigger hides it before that, it shows again when a unit comes back. It needs no trigger. The location's uses list
  the element, and it follows a location whose number changes; a location that is not on the map is an error. The setting is Shows in the Inspector. At a location uses the first location of the map until the user selects another one.
- TRG-358: The Inspector shows what a click on the selected button does (On click): the actions of each Button clicked condition for it, as their sentences. A click on one opens its trigger. Add action asks for a block and puts it at the end of them,
  for the player who clicks; when the button has no trigger, this makes the one of Add triggers in the same undo step. When an element has triggers, its button is Triggers with their number: a list that opens each one and can add what is missing.
- TRG-359: A part's name follows its text while the program made the name: a new part's (Button, Label, Item, with or without a number), or one from the text before. The name is the text up to a colon, without values and color codes, at most 30 bytes; a text
  with no letters keeps the name. The blocks that use the part and the trigger with the button's name follow. A name that the user typed stays.
- TRG-347: At map start, each element with a place shows there for all players, before the map's own triggers: a drawing that Shows at map start, and each picture
  and effect. Triggers can hide it. Show an element at its place (`act.drawshowhere`) shows a drawing at its place for the selected players; a drawing with no place is an error.
- TRG-348: A map of an EUD project has the mode Elements (Shift+E). It has the tools Select, Menu, Text, Button, Icon, Box and Picture. Menu adds a drawing with a frame, a title and three buttons. New element in the
  panel has the ready-made elements (Menu, Question, Shop, Icon buttons, Resources, Title) and the tools for one part; the next click on the map puts the element there. A ready-made element starts fixed to the player's screen (TRG-356), and the frame of that screen shows before the click. A classic map has no Elements mode: no tab, menu item or message, and Shift+E does nothing. The mouse shows what a click adds. A click adds an element there
  and a drag gives a button or a box its size. The new element is selected, with its name ready to type; Enter goes on to its text. A tool that starts in a drawing adds a part to it, and the map shows the
  drawing that gets the part. Shift adds the part to the selected drawing from any place, and Alt makes a new element. The text of a new part is ready to type. Picture asks for a file, and a picture file dropped on the
  map goes there. A new element sets the zoom to 100% when it was under 75%. The elements show on the map only in this mode, as the game draws them: one map pixel for each sprite.
- TRG-349: Select picks elements by a click or a box. A drag or the arrow keys move them (Ctrl: to a grid of 8 pixels). A drag stops
  at the edges and the middle of the other elements (of a part: of the other parts) and shows that line; Alt: it does not. A click on the selected drawing selects the part there, which then moves alone;
  a double-click also goes to its text, or opens the list of icons for an icon. The element or the part under the mouse has an outline. Duplicate with a part selected puts a copy under it, at the distance that it has from the part above it, with no hotkey.
  The copy goes under the other parts of its column, a number at the end of its text goes on (Button 3, Button 4), and the box around it grows with it, up to its limit of 100 pixels.
  The corners size a button and a box, set the font of a text, and size a picture. Cut, copy, paste, duplicate, delete, rename and Select all work. A picture cannot be copied: a map shows each one once.
- TRG-350: The Elements panel has the order of the other modes' panels: the preview (TRG-351), a search box with New element, all elements of the project with their sprites (gray: not on the map), and
  the sum and what is left for the game at the bottom. The Inspector (OBJ-115) has the values of the selected one (of a selected part: the part's): its picture, its name, its place, when it shows (TRG-357), how a picture plays, its look,
  Add triggers and Open element. A button with no icon shows None as its icon; to select one puts it at the left of the text, makes the button as large as the two need, moves the parts below it down and makes the box around it larger (up to 100 pixels high). The parts of the selected drawing are rows under it. A change shows at once. In the Elements workspace, Show on map (Put on map) goes to the element in this mode. Of a slot (TRG-338), only one element shows at map start.
- TRG-351: The preview has four states: all elements (those that do not show at map start are dim), at map start, with the buttons off, and with the mouse over the buttons. In the last three, nothing is
  selected on the map and a button lights up under the mouse.
- TRG-379: With half or more of the game's sprites in use and two or more elements with buttons that do not share, the Elements panel has Show one menu at a time (not when units have sprites of their own, TRG-381): it puts them all in one slot (TRG-338), and one of them stays at map start.
  The right-click menu has the same for the selected elements (Share sprites), and Use its own sprites.
- TRG-352: Undo and Redo in this mode take the steps of the triggers, and the steps that this mode made in the project's lists (a picture's file, name and size). A step that changes only other triggers shows the Triggers workspace.
- TRG-353: While a project has no elements, the Elements panel and the Elements workspace show a short text on how elements work, the link "Help on elements" to the help page (UX-22), and a card with the picture of each ready-made element. A click on a card selects it for the next click on the map, or in the workspace makes it.
- TRG-354: New element in the Elements workspace has the same ready-made elements. Add triggers makes the trigger of a button with the name Close hide the element for the player who clicks.

### Text menus

- TRG-270: A text menu is a kind of variable (`menu`) in Definitions with up to 11 lines, its children: the game's message lines, the first
  one at the top. A line (`line` in the file) has a text as Display text has it (colors, values, a player's color), conditions and
  actions. A file with a text menu, or with one of its blocks, has version 10. A line goes only into a text menu, and nothing else does.
- TRG-271: A line with an action can be clicked while its conditions are true. A line with no action only shows its text. A line that
  is off shows nothing, and so does an empty line. There is no other setting.
- TRG-272: In the game the line under the mouse is green (white when its text is green), and a line whose conditions are false is
  gray (05). In both the line has one color; its alignment and a player's name stay. The line that can be clicked is a whole row of the text, a little
  wider than its letters, because the letters have other widths in HD and in SD (`menuSpan`).
- TRG-273: A click is the left button going down on the line. That computer sends the menu's number and the line's (MSQC); then every
  computer checks the conditions again and runs the actions, with the clicker as the current player. The mouse and the hover color are read only
  on the player's own computer and change nothing else (TRG-I2).
- TRG-280: A line works with the variables of the whole game and with those of each player, in its text, conditions and actions. A
  number, flag, list or timer of the whole game is the same for all: a line that one player's click makes false goes gray for each player in the next
  cycle. A player array, a timer or unit for each player, and a text variable are those of the player who sees the menu and clicks;
  `gold[0]` is Player 1's. The clicks of one cycle run one after the other, each with its conditions checked, so two players cannot both buy the last one.
- TRG-274: A player sees one text menu at a time. Show a text menu puts it in the place of the one before; showing the one that is
  open does nothing. Hide the text menu clears the message lines. Each player has their own menu, and so their own page.
- TRG-275: A text menu needs EUD Turbo (an error without it): the lines are written in each trigger cycle.
- TRG-276: Warnings: no trigger that is on shows the menu; no line has an action; a line with an action has no text.
- TRG-277: The page of a text menu has the lines over a piece of the map, where the game shows them. A click on a row puts the caret there, also under
  the last line: typing makes the lines up to it. Enter makes a line of the text after the caret, a pasted text gives a line for each of
  its lines, Up and Down go to the next row, and Backspace in an empty line with no blocks deletes it. The colors, the
  alignment and Insert value are for the selected line, and show only while one is selected.
- TRG-278: Under the lines are the selected line's conditions ("Click conditions") and actions ("Click actions"), as a trigger
  has them. A name for the line does not exist: the tree, Find in triggers and the code use its text without the colors.
- TRG-279: Typing goes into the set at once. It is saved, checked and made one step of the undo after 0.7 seconds without typing, and before
  anything else saves, undoes or builds. Ctrl+Z in a line is the program's undo (a new line and a deleted one are its steps), and the
  caret goes to the line that it changed.

### Texts with an effect

- TRG-290: Show text with an effect (`act.textfx`) runs once and plays by itself on one of the 11 message lines: the text comes, stays for its
  time, and goes or stays on the screen. It comes by fading in, fading in from the left, letter by letter, letter by letter with a cursor, word by
  word, by decoding (random letters change into the text, from the left), by flashing three times, or at once. It goes in the same ways, from the
  right, in the same time as it came.
- TRG-291: While it shows, the text can shine (a light of three letters runs over it), pulse (its color goes darker and back, one time a second),
  blink (one time a second), or have a gradient of four colors, a gradient that moves to the right or a rainbow that moves to the right. The gradients and
  the rainbow color the letters from the first one that comes to the last one that goes. One choice of colors sets the letters that come or go, the
  shine, the pulse and the gradients; the rainbow has its own. Without a gradient or a rainbow, the text keeps its own colors. It always keeps its alignment,
  and a centered text does not move while its letters come: code 0B hides letters and keeps their place. Decode is the exception: its random
  letters have other widths, so a centered text moves a little until it is complete.
- TRG-377: The cursor is `_`, after the last letter that shows. After a text that came with a cursor, it blinks one time a second until the text goes. A
  text that has a cursor only when it goes keeps the cursor's place from the start, so a centered text does not move. The place stays when Hide text with an effect takes the text away in
  another way. Only when Hide deletes a text with a cursor and the text had none does a centered text move, by half the cursor.
- TRG-378: The random letters of decode are the same number of letters as the text, keep its spaces and come from the game's time, not from the
  game's random numbers, which the computers share.
- TRG-292: The values in the text are those of the moment the block runs, with the current player's. Every computer calculates them; what
  a line shows is on each player's own computer only and changes nothing in the game (TRG-I2).
- TRG-293: The last text on a line has it. A Display text on the line, Clear the messages, or another text with an effect stops the one before. An
  open text menu covers the lines that it writes. When chat moves the lines up, the text stays on its line.
- TRG-294: Hide text with an effect (`act.textfxhide`) makes the text go now, with its own way and time. A text that was still coming goes from where it was. A line without such a text is cleared
  at once.
- TRG-295: The blocks need EUD Turbo (an error without it). A line has room for 196 bytes; a longer text ends at a whole letter. A file
  with one of the blocks has version 10. A set with none has no code for them.
- TRG-296: The selected block plays its text with the effect below its sentence, again and again, by the same steps as the game (`textFxFrame`). A value shows
  as its name, and the text stays for at most 4 seconds.

### Command cards

- TRG-300: A command card is a kind of variable (`card`) in Definitions with up to 9 buttons, its children, one for each place (1 to 3 is the
  top row). A button (`button` in the file) has a tooltip as Display text has a text (colors, values, more than one line), an icon, a hotkey (a
  letter, Esc or none), conditions and actions. A file with a command card, or with one of its blocks, has version 10. A button goes only into a
  command card, and nothing else does; a button that is pasted or moved to a place that is taken goes to the first free one, or stays.
- TRG-301: The card's unit types (`values`) show it from map start, for every player. A unit type has one card. Set a unit type's command card and Reset a
  unit type's command card change it later, for some players or for all.
- TRG-302: A button can be clicked while its conditions are true. While they are false it is gray, or hidden (Disabled). A button that is off is not on the card.
- TRG-303: A button can be one of the game's own (Move, Stop, a train button): the game runs its action, with the game's own condition too, and it has the
  game's tooltip and hotkey until the button has a tooltip of its own. Where a unit type has more than one button in a place (Burrow and Unburrow), the
  card's button has them all, and the game shows one of them.
- TRG-304: A click, or the hotkey, goes to every computer (MSQC); then every computer checks the conditions again and runs the actions, with the player who
  clicked as the current player. The buttons, their icons and their tooltips are written only on the player's own computer and change nothing else (TRG-I2).
- TRG-305: Variables work as in a text menu (TRG-280): those of the whole game, and the player's own, in the tooltip, the conditions and the actions.
- TRG-306: Show a command card opens another card for the units that the player has selected: a second page. Close the command card closes it, and
  so does another selection. The player sees a card while all the selected units are their own and have the same buttons.
- TRG-307: The clicks use the button sets 210 to 227, of units that have no buttons (traps, the start location, the flag, crystals), so these unit types cannot
  show a card. The tooltips use the strings 1346 to 1507 of `stat_txt.tbl`. A tooltip has at most 480 letters.
- TRG-312: Replace a button and Change a unit type's button set change a unit type's own buttons, also while it shows a command card. They come back with
  those changes.
- TRG-313: The map's own button can cost minerals, gas and energy: numbers or variables, also the player's own. The tooltip shows minerals and gas as the
  game does, and energy as a line of text. A click takes the costs on every computer, then the actions run. When the player has too little, nothing runs and the
  game's own message shows. The energy is of the first of the selected units that has it.
- TRG-314: The tooltip's minerals and gas are those of the unit types 210 to 227, written only on the player's own computer. No unit of these types is made,
  so each computer can have other numbers (TRG-I2). A real unit type's costs must be the same on all computers.
- TRG-315: The map's own button can have a target: a place or a unit. After the click the player selects it on the map or the minimap, and then the
  actions run; Esc or a right click cancels. The button is the game's Move order (for a building Set rally point), which the game sends to every
  computer. The units do not go there: one that moved, attack moved or followed goes on, one that held its position holds it, a patrol ends at the
  end of its way, and any other unit stops. A rally point stays as it was. The units of a group get points around the one that the player
  clicked: the place is their average. A unit that shoots takes the order later, so the button waits for it for 24 cycles, and for
  the other units of the group for 10 more cycles at most. A target that the player clicks with Shift down does not count when the units move already. A building that
  trains nothing and a sieged tank cannot select a target.
- TRG-316: In the actions of a button whose target is a unit, "the unit" is the target; a click on the ground gives the game's message "Must target units".
  Move a location to the target, Target X and Target Y give the place that the player selected last.
- TRG-317: The player's computer finds which button started the selection of the target: by the hotkey that is down, else by the mouse's place on the card.
- TRG-308: A command card needs EUD Turbo (an error without it). Errors: two cards for a unit type, a unit type from 210 (also in Set a unit type's command card), a tooltip that is too long, a
  game button that cannot be read. Warnings: nothing shows the card; a card with no buttons; a button with no action.
- TRG-309: The page of a command card has the 9 places as the game shows them. A click on a free place makes a button there, with the caret in its tooltip; a click
  on a button selects it. A drag moves a button; the button that is there takes its place. Del deletes it. The unit types are above
  the places. An empty card can take the buttons of a unit type.
- TRG-310: Beside the places are the selected button's fields: Button (its own, or one of the game's), Icon, Hotkey, Disabled (only when the button has conditions),
  Target and Cost (only for the map's own button) and the tooltip. Under them are its conditions ("Click conditions") and actions ("Click actions"). One of the game's buttons has no actions.
- TRG-311: The tree, Find in triggers and the code name a button by the first line of its tooltip, without the colors. Typing is saved as in a text menu (TRG-279).

## 3. Invariants

- TRG-I1: The same triggers always generate byte-identical epScript.
- TRG-I2: No desync. Inside Run local block, only what a player sees or hears may change (TRG-94 to TRG-98). The
  checker refuses the rest with an error that stops Build.
- TRG-I3: A block that StarDraft does not know is never lost. It is kept and written back (TRG-50). A file that
  cannot be understood or is from a newer format is never saved over (TRG-51).
- TRG-I4: What files may contain is locked. The schema lock (`research/data/trigger_schema.lock.txt`) lists block ids,
  value names and types, list keys, list value codes, properties, variable kinds and categories. A line is never
  removed. To rename, the old name stays readable (a migration in `migrate()`). `trigger_test` fails if a fact goes
  or changes, and until a new one is added with `--update-lock`.
- TRG-I5: `version` of `triggers.json` goes up only when an older StarDraft could misread the file.
- TRG-I6: A classic TRIG, MBRF and settings section that is read and written without a change gives the same bytes.
- TRG-I7: An error in the triggers stops Build before euddraft runs, and `triggers.eps` is not written (TRG-79).
- TRG-I8: Every value has one type, and its control accepts only values of that type (PRINCIPLES.md: a control
  agrees with its value).
- TRG-I9: Block and code ids that people may have saved are stable. Ids of games things in a file are ids and numbers,
  not names (TRG-42).

## 4. Deliberate tradeoffs

- **triggers.json is the source, not epScript.** EUD Editor's research stored epScript with comment marks. It
  round-tripped 99% of a simple project and 6-50% of real ones, because what was not modeled became opaque. A typed
  model keeps types, ids and picked units. Experienced mappers get their own `.eps` files and the Raw epScript block
  instead (TRG-43, `docs/dev/TRIGGERS.md`).
- **A curated library, not eudplib in bulk.** eudplib calls are added one at a time with types that a person chose
  (`docs/dev/TRIGGERS.md`, "The block library"). The library has fewer calls than eudplib on purpose, and each has
  help text.
- **The checker is a check of the triggers, not a run of the map.** Each check says in its help what it does not find
  (`website/help/trigger-checks.html`). Game memory that raw epScript or Set memory changes inside Run local block is not
  checked.
- **A variable in Run local block is a warning, not an error.** A local variable is safe until a synced trigger reads
  it, and the checker does not follow that read (TRG-97).
- **Timing blocks are hidden for now.** After a delay, At intervals, Sequence and Pause are tier `hidden` "until
  timing is precise" (T.6 in the code). The code and the checks for them stay in place.
- **Classic batches are not offered for new blocks.** The editor reads and edits the batches that a map has, and hides
  the way to add new ones (since 2026-10-18).
- **The classic page uses the map's file layout as the model.** Batches, headings and comments live in the TRIG
  itself (marker Comments, a Comment action), so that other editors and the game see a valid map. The cost: a batch
  trigger needs a free switch to split, and Apply refuses when none is free (TRG-25).
- **Headings are not available in a Cosmonarchy BW map.** Its Comment actions are mod commands (TRG-17).
- **Imports make triggers and blocks, with epScript where no block is the same** (the user's decision of
  2026-12-13). An import does not guess a block for an old editor's action: a block only when its code is the same
  call, else an epScript block with the code that the old editor would build. The triggers keep the old editor's order
  (Before the map's triggers, Run a trigger for each player), so the map does what the old build did.
- **Cost numbers are rough.** A unit loop counts 1,700 units, a type filter a sixteenth of them, a loop over one
  player's units an eighth. The numbers feed a warning, not a proof.

## 5. Non-goals

- Running or simulating triggers in the editor. The checks look at the triggers only.
- Editing a classic map's triggers as EUD blocks, or the other way. The two systems stay apart.
- A bulk import of eudplib's calls into the library.
- Converting an imported `.eps` file back into blocks.
- Timing precision across computers (`ElapsedTime(Exactly, n)` can miss: only a warning).
- Python (GUIPy) code from EUD Editor 3 block scripts (TRG-110).

## 6. Code map

Classic triggers and settings:
- `include/stardraft/classic_triggers.h`, `src/classic_triggers.cpp`: TRIG model, definitions, sentences, batches,
  splits, EUD marks.
- `include/stardraft/classic_settings.h`, `src/classic_settings.cpp`: UNIx/UNIS, PUNI, UPGx/UPGS, PUPx/UPGR, TECx/TECS,
  PTEx/PTEC.
- `apps/editor/core/views_classic_triggers.inc`: the page's model (sentences, list, filter, headings, comments,
  apply).
- `apps/editor/core/views_classic_page.inc`, `views_classic_value.inc`, `views_classic_batch.inc`: the page, number
  pop-out, batch dialog, headings and comment editing.
- `apps/editor/core/views_classic_settings.inc`, `classic_table.inc`: the Map data page and its table view.
- `apps/editor/core/views_crigs.inc`: Cosmonarchy command rows (see `mods.md`).

EUD blocks:
- `include/stardraft/trigger_effects.h`, `src/trigger_effects.cpp`: the code of the effects, the looks and the ready-made effects.
- `include/stardraft/trigger_looks.h`, `src/trigger_looks.cpp`, `src/data/unit_looks.inc`: units that show any frame of any image, still or
  moving, in their own or one flat color. No block uses it yet.
- `apps/editor/core/views_elements.inc`: the Elements workspace (ElementsView); `apps/editor/core/views_effect.inc`: the page of an effect (EffectPageView) and its pictures.
- `apps/editor/core/elements_tool.inc`: Elements mode of the map; `apps/editor/core/views_elements_panel.inc`: its panel.
- `include/stardraft/trigger_text_fx.h`, `src/trigger_text_fx.cpp`: the texts with an effect: the game's code and the preview's steps (TRG-290 to TRG-296);
  cases `textfx-play`, `textfx-play-light`, `textfx-play-small`.
- `include/stardraft/drawing.h`, `src/drawing.cpp`: the drawings (texts, icons and menus of Elements): their pixels, their preview and their code in the map.
- `include/stardraft/trigger_menus.h`, `src/trigger_menus.cpp`: the code of the text menus; `apps/editor/core/views_text_menu.inc`: their page.
- `include/stardraft/trigger_cards.h`, `src/trigger_cards.cpp`: the code of the command cards; `apps/editor/core/views_command_card.inc`: their page.
- `include/stardraft/trigger_timers.h`, `src/trigger_timers.cpp`: the code of the timer variables (tables, helper functions, the lines of each
  cycle); `tools/timer_check.py` runs that code against an exact model (Python 3.12 and eudplib, by hand)
- `include/stardraft/triggers.h`, `src/triggers.cpp`: types, properties, block library access, model, file, expressions.
  `src/triggers_gen.cpp`, `src/triggers_gen.h`: checker, generator (each block's code), cost, helper library.
  `src/triggers_uses.cpp`: the uses of a map object, cost fixes, templates. `src/triggers_parts.h`: what these share.
- `src/data/trigger_blocks.inc`: the block library (generated by `research/gen_trigger_blocks.py`: do not edit).
- `apps/editor/core/triggers_model.inc`: load, save, undo, tree commands, clipboard, values selected on the map
  (`trigStartUnitPick`, `trigStartLocationPick`, `trigStartPointPick`).
- `apps/editor/core/map_pick.inc`, `apps/editor/sdl_map_pick.inc`: Select on map (the pick, its card, what comes
  back after it); `triggerUsesOf`, `parseMapPoint` (`src/triggers_uses.cpp`), `classicUsesOfLocation`
  (`src/classic_triggers.cpp`) and `cmbw::crigLineUsesLocation` (`src/mods/cmbw.cpp`): the uses of a map object.
- `apps/editor/core/triggers_values.inc`, `views_value_pop.inc`: value pickers and the value pop-out.
- `apps/editor/core/views_triggers_pane.inc`, `views_block_rows.inc` (the look of a block, also for a mod's choices and the steps of its animation scripts), `views_triggers_tree.inc`, `views_triggers_pick.inc`,
  `views_triggers_help.inc`, `views_trigger_quick.inc`: pane, tree, block picker, help pages, quick add and Find.
- `src/project_build.cpp`: `writeTriggerCode` (generate, errors stop Build, `triggers.eps`, MSQC and chatEvent lines).

Briefing:
- `include/stardraft/briefing.h`, `src/briefing.cpp`: MBRF model, timeline, state at a time.
- `apps/editor/core/views_briefing.inc`, `views_briefing_page.inc`: the edit model and the page.

Imports:
- `include/stardraft/import_codegen.h`, `src/import_ee2_triggers.cpp`, `src/import_ee3_classic.cpp`, `src/import_blocks.cpp`, `src/data/eudplib_globals.inc`,
  `src/import_ee3_blocks.cpp`, `src/import_ee3_macros.cpp`, `src/import_ee3_media.cpp`,
  `include/stardraft/import_ee3_extras.h`, `src/project_import.cpp`.

Dynamic triggers:
- `include/stardraft/dynamic_triggers.h`, `src/dynamic_triggers.cpp`: the compile against the map (strings,
  locations, unit property slots, sounds), direct handlers, the switch and death counter pools, the fingerprint,
  the trigger text.
- `third_party/langums/`: LangUMS's parser and compiler, StarDraft's stand-in for libchk (`chk/`), its README with
  every change.
- `apps/cli/dynamic.inc`: `stardraft-cli dynamic-compile` and `dynamic-text`.
- `include/stardraft/dynamic_blocks.h`, `src/dynamic_blocks.cpp`: the blocks, their file, their LangUMS text with each
  block's place, the build with the issues on their blocks.
- `src/editor_triggers.cpp` (`dynamicOpen`, `dynamicSave`, `dynamicBuildAgain`): the open and the save of a map's dynamic
  triggers.
- `apps/editor/sdl_dynamic_triggers.inc`: the Dynamic triggers page; `apps/editor/sdl_map_pages.inc` and
  `core/views_map_pages.inc`: Classic triggers | Dynamic triggers, the page's tabs.

Help pages: `website/help/trigger-checks.html`, `website/help/values-and-units.html`, `website/help/classic-triggers.html`
and `website/help/eud-triggers.html` (made by `tools/trigger_help_pages.py`; their texts are in `tools/trigger_help/`).

Other files of this area:

- `apps/editor/sdl_triggers.inc`: the Triggers workspace on this system.
- `apps/editor/core/unit_props_pick.inc`: the list of unit properties for Create unit with properties.
- `apps/editor/sdl_classic_triggers.inc`: the Classic triggers page on this system.
- `apps/editor/sdl_briefing.inc`: the Briefing workspace on this system.
- `apps/editor/sdl_popshot.inc`: a value's pop-out in a snapshot run.
- `src/data/ee2_triggers.inc`: EUD Editor 2's trigger data for the import (made by tools/gen_ee2_triggers.py; do not edit).
- `src/data/ee3_classic_functions.inc`: EUD Editor 3's classic functions for the import (made by tools/gen_ee3_classic.py).
- `src/data/ee3_lua.inc`: EUD Editor 3's Lua for the import (made by tools/gen_ee3_lua.py).
- `src/data/eud_editor3.inc`: EUD Editor 3's data for the import (made by tools/gen_eud_editor3.py).
- `src/data/eud_names.inc`: eudplib's names of the game's data entries.
- `src/classic_text.cpp`, `include/stardraft/classic_text.h`: the classic triggers as SCMDraft's text (TRG-176 to
  TRG-180), `src/classic_text_plus.inc`: TrigEdit+ (TRG-230); `src/data/classic_text_units.inc`: the unit names of the
  text (from Chkdraft, MIT); `src/data/classic_text_ai.inc`: TrigEdit+'s AI script names (from TrigEditPlus, MIT). The window:
  `apps/editor/core/views_classic_text.inc`, opened by `sdl_classic_triggers.inc`.

## 7. Tests

- `tools/tests/trigger_test.cpp`: the library (types, categories, sentences), the schema lock, expressions, generated
  code for each tier, checker samples (one for each check, T.5), picked units (T.10), cost and fixes (T.8), the line
  map (T.1), the debug build (T.5), container effects (T.11), templates (T.9), renames, the file round trip, older
  versions, unknown content, MSQC lines, the blocks' points, the uses of a location or a unit and the point's text
  (TRG-137, TRG-139), the effects (TRG-256 to TRG-260, TRG-264, TRG-266 to TRG-268). With an install and a map it builds with euddraft.
- `tools/tests/classic_trigger_test.cpp`: every map of a corpus reads and writes back the same bytes, every entry has a
  sentence, list operations, batches (R23), the uses of a location (TRG-139), and the project migration (L.4).
- `tools/tests/dynamic_triggers_test.cpp`: LangUMS's test programs (`tools/tests/data/langums`) with LangUMS's IR,
  the same bytes twice, a compile again, the classic triggers kept, the map's switches and death counters avoided,
  direct handlers, ranges, the examples of `docs/dev/dynamic-triggers-examples.md`, errors (TRG-112 to TRG-122).
- `tools/tests/dynamic_blocks_test.cpp`: blocks to JSON and back (also version 1), the LangUMS text, the build (repeat
  items, index, expressions, repeats in repeats, more than 64 actions, the trigger's players, switches, sounds, texts),
  the issues on their blocks (TRG-116, TRG-119, TRG-123 to TRG-128); the language as blocks: each kind of block to
  JSON, text and build, direct functions and On map start, a trigger's own repeat, values and their issues, names at a
  place, renames, each built-in block, LangUMS's Defend the Probe imported with no code block, built, and read again to
  the same text, and the whole-word `#define` (TRG-141 to TRG-150).
- `tools/tests/editor_test.cpp` (`dynamic`): a save builds, the map opened again has its blocks and no generated
  triggers in memory, a save again gives the same bytes, the last text that built, changed triggers and texts stay,
  undo, export (TRG-129 to TRG-131).
- `tools/tests/classic_text_test.cpp`: SCMDraft's exact lines, the same bytes read back, a lenient text, the errors and
  their lines; with map folders, every trigger of every map to text and back to the same trigger, in both syntaxes (TRG-176 to TRG-179, TRG-230).
- `tools/tests/briefing_test.cpp`: round trip and timeline of a campaign briefing.
- `tools/tests/import_ee2_test.cpp`, `import_ee3_classic_test.cpp`, `import_ee3_blocks_test.cpp`,
  `import_ee3_macros_test.cpp`, `import_ee3_media_test.cpp`, `import_test.cpp`: the importers.
- Snapshot cases in `tools/sdl_snapshots.py`: `map-classictrig`, `map-classictrig-value`, `map-classictrig-find`, `map-classictext`, `map-classictext-check` (TRG-179, TRG-230),
  `map-classictext-menu`, `map-classictext-plus`, `map-classictext-plain` (TRG-230),
  `map-classictrig-comment`, `map-classictrig-quickadd`, `map-classictrig-edits`, `map-classictrig-shot`,
  `project-trig-gametext`, `project-trig-icons`, `project-trigpop-text`, `project-trigpop-colors`,
  `project-trigpop-number`, `project-trigpop-unit`, `project-varpop-kind`, `project-varpop-holds`, `timers-*` (TRG-207 to TRG-214), `menus-*` (TRG-270 to TRG-279), `cards-*` (TRG-300 to TRG-317),
  `project-varpop-player`, `project-rclick-code`, `data-triggers-edits`, `data-triggers-quickadd`,
  `data-triggers-check-help`, `data-triggers-not`, `data-triggers-undo-history`, `data-value-insert`,
  `data-tree-typeahead`, `map-briefing-add`, `map-briefing-text-shot`, `project-briefing`, `map-briefing-quit`,
  `cmbw-crig-words`, `cmbw-crig-quickadd`, `map-dyntrig` (a trigger's repeat built on Save as, the map opened again, the
  code pane), `map-dyntrig-repeat` (an action dragged into a repeat), `map-dyntrig-import` (TRG-132, TRG-133),
  `map-dyntrig-tour-trigger`, `map-dyntrig-tour-function`, `map-dyntrig-tour-main`, `map-dyntrig-tour-units` (the
  example `tools/tests/data/langums/examples/e_blocks_tour.l` imported, a block of each kind with the code pane),
  `map-dyntrig-adddef` (New function, Run function) (TRG-141 to TRG-149); Select on map (TRG-134 to TRG-139): `map-classictrig-pickloc`,
  `map-classictrig-pickloc-esc`, `map-locmenu-find`, `data-trig-pickloc`, `data-trig-pickpoint`,
  `data-trig-pickunit-hidden`, `map-dyntrig-pickloc`, `cmbw-crig-pickarea`. `cmbw_test` checks
  `crigLineUsesLocation`. Shared maps (TRG-140): `map-classictrig-shared`, `map-dyntrig-shared`, `project-trig-shared`
  (`--collablock` locks the triggers as a session does).

## 8. Open questions

- Dynamic triggers (TRG-112 to TRG-122), step 1: the runner's owner is always Player 8 (LangUMS's
  `--triggers-owner` never worked); the 5 hyper triggers stay; the fingerprint lives in the map's archive only for
  the CLI and the editor; a sound's file must be in the archive (the compile adds only its WAV entry); the campaign
  town AI scripts have no four letters yet; whether direct handlers should be preserved by default (now: run once,
  Preserve trigger or `preserve();` to repeat; LangUMS's own handlers run again while their conditions are true).
- Dynamic triggers, step 2: a direct trigger with Automatic players whose conditions name no current player (Always)
  is Player 8's; the page warns when Player 8 is not a computer with a unit. A trigger's players do not go to the
  runner (its triggers are Player 8's). An action for the current player in a repeat of players names a different
  player in each copy, so its trigger goes to the runner. The page's commands are not in the menu bar yet (UX-12). The runner's owner
  cannot be set. Step 3: a text joined with `+` in a repeat, local arrays, `else if` and `#undef` have no blocks (a
  code block keeps them); an If's or While's condition is a text with names, not condition blocks. A project's map keeps its dynamic triggers files, and a save into it does not build.
- In-progress work by another session (uncommitted at the time of writing): `TriggerMapInfo::aiScripts`, the AIScript
  picker that lists the project's AI scripts first, the check "The project has no AI script with the ID", and the
  `aiscripts.json` read in `writeTriggerCode` (TRG-76). The format of this part may change.
- The chat condition allows 78 letters and the starts-with and contains conditions 74 (TRG-84, checked in
  `src/triggers_gen.h`). The code does not say why the limits differ.
- `TriggerSet::kHeavy` (500) and the cost numbers: are they measured, or a rough guess? The code does not say.
- The schema lock (`research/data/`) is ignored by git, and `trigger_test` skips the lock check when the file is
  missing, so CI does not enforce TRG-I4. Is that on purpose?
- Select on map (TRG-134 to TRG-139): a point is the exact pixel of the click (no snap to the grid; a click on a
  unit does not give the unit's middle). An area pick cannot draw a new location yet. The point field is in
  `src/data/trigger_blocks.inc` only: the generator's data (`research/data/trigger_blocks.json`, not in git) needs it
  too before the next generate.
- The text of Game time in frames (a second is about 23.81 frames, not 24) is corrected in `src/data/trigger_blocks.inc`
  only: the generator's data needs the correction too before the next generate.
- The value blocks `val.prop.upgrade`, `.tech`, `.flingy`, `.sprite`, `.image` and `.order` are in `src/data/trigger_blocks.inc` only: the
  generator's data needs them too before the next generate.
- Fields of a sprite and an image in memory (CSprite, CImage) are no parameter kind yet.
- Which classic action types (Cosmonarchy excluded) have no batch variable field? `classicVarAllowed` decides, and this
  spec does not list them.
- Change a player's kind is hidden: it writes the byte at 0x57EEE8 + 36 x player, which other blocks only read (TRG-167). Not checked in
  StarCraft: Remastered yet: does the write pass, and does an AI script run for a neutral player that it made a computer?
