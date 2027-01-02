# AI scripts

Status: in progress. The files of this area are new and not committed yet (another session's work). This spec
describes what the code does now. Check it again when that work lands.

## Purpose and users

The game's computer players run AI scripts from `scripts\aiscript.bin`. A map cannot carry that file. An EUD map can copy a
file of its own over the game's copy in memory when it starts. This area lets an EUD project make its own AI scripts as
blocks, and builds them into one `aiscript.bin` that the map copies over the game's file.

Users: EUD mappers who want computer players that do something other than the game's scripts. Classic mappers do not use it:
the workspace is only for a project.

## Behavior

### The game's file and its commands

- AIS-1: The command table has the game's commands from 0x00 to 0x70, each with its name (the community name, as in PyMS), a
  sentence with `{name}` places for its values, its parameters, a help text and a group.
- AIS-2: A parameter has a type that sets its size in the file and its control: Byte, Word, Dword, Block, Unit, Building,
  Military, Upgrade, Tech, Compare, Player, Priority, Percent, Frames and Text.
- AIS-3: A parameter's size: 1 byte for Byte, Compare, Player, Priority and Percent; 4 bytes for Dword; the length plus one
  for Text; 2 bytes for all others.
- AIS-4: The largest value of a parameter is 255 for 1-byte types, 1 for Compare, 65,535 for 2-byte types and 4,294,967,295
  for Dword.
- AIS-5: A command that ends the flow (goto, stop, return, race_jump, debug) has no next command. kill_thread stops the threads that ran killable, not its own: the script goes on after it.
- AIS-6: A script's entry in the header table has 16 bytes: the id (4 characters), the offset of its code, a string number
  in `stat_txt.tbl` (1-based) and its flags. The first 4 bytes of the file are the offset of the header table. The table ends
  with an id of 0.
- AIS-7: A script entry with offset 0 has its code in `bwscript.bin`. The offset comes from the table of that file, matched
  by id.
- AIS-8: The game's scripts with their names come from `aiscript.bin`, `bwscript.bin` and `stat_txt.tbl` of the game
  data. A script with no name in the table is named by its id.
- AIS-9: Decoding a script reads each command that the script reaches from its start, following the jumps. A command
  that the table does not know, or a jump out of the file, makes the decode fail with the script's id and the place.
- AIS-10: A decoded script is a list of blocks. A new block starts at the script's start, at each jump target and after
  each command that ends the flow. The first block is named "start" and the others "block N". A block that runs into a block
  that is not the next one gets a `goto` to it.
- AIS-11: A script's flags are: 1 needs a location, 2 not shown in editors, 4 Brood War.

### The checks and the file that is built

- AIS-12: `check` finds the problems that stop a build. Each problem names the script's id: an id that is not 4
  characters; an id with a character outside printable ASCII; an id used twice; a script with no blocks; two blocks with
  one name; an unknown command; the wrong number of values; a jump to no block; a value that is too large.
- AIS-13: `build` makes the complete file: the base file's code kept byte for byte (up to the header table), the new scripts'
  code after it, then the header table, then the end mark.
- AIS-14: The header table has the base file's entries (those whose id the new scripts do not use), then the new scripts.
  A new script with the id of a base script replaces it, and keeps its string number.
- AIS-15: A new script's string number is the first base script's, or 1 when there is no base. Only editors show it.
- AIS-16: The code can be at most 65,535 bytes, because a jump is a 16-bit offset and aise reads a larger file as its long form (game-mods.md, SCR-150). A build that is larger fails with the
  script's id.
- AIS-17: With a `limit`, the whole file (the code, 16 bytes for each script, and 4 bytes for the end) must be at most the
  limit, else the build fails. The project's limit is the game's file size (`kGameBufferExtra` 0): dataDumper's `copy`
  writes the file into the buffer that 0x68C104 points to, with no size check, and that buffer is as large as the file
  that the game loaded (Hyperion serves it so to EUD maps; a larger room in Remastered is not known).
- AIS-18: `spaceLeft` is the smaller of the room within 65,535 bytes of code and the room within the limit. A mod with aise has no limit.
- AIS-19: A script's code size is 1 byte for each command plus the size of each of its parameters.
- AIS-20: The text form (`toText`, `fromText`) is one file of scripts: `script "ID" flags N "Name"`, then `block "label"`, then
  one command per line with its values. A block parameter is the block's label in quotes. `#` starts a comment. The text of a
  game script reads back to the same text.
- AIS-21: `fromText` reports the line of the first problem: a text with no end quote, a command before the first script or
  block, an unknown command, the wrong number of values, a value that is not a number, a jump to a block that is not there.
- AIS-22: The `dataDumper` line that loads the file is `<file> : 0x68C104, copy`.

### Blocks

- AIS-23: A script in the project is a list of nodes (`Doc`: id, name, flags, body). A node is a game command or a block that
  holds lists of nodes: If (Then, Else), Repeat (Do), Repeat every (Do), In parallel (Do), By enemy race (Terran, Zerg, Protoss),
  Attack (Units, Before the attack), Build order (Steps), Start town, Build step, and Label.
- AIS-24: A node can be turned off. A node that is off is not built.
- AIS-25: A new command node has default values: 0 for numbers, 1 for counts, levels, numbers and minutes, unit 0 (Terran
  Marine), 24 frames for a wait, 128 for a chance. A new Build is 1 Supply Depot, priority 80.
- AIS-26: If takes one of 12 conditions (the jump commands: it has a unit, it has no unit, own resources, the enemy has a
  unit, the enemy's resources, game minutes passed, a random chance, reachable by ground, expansions, town regions, a rush,
  difficulty). Its default is "the AI has a Terran Marine".
- AIS-27: If builds as: the condition's jump to a new place, the Else list, a `goto` to the end, the new place, the Then list, the end.
- AIS-28: Repeat builds as a place, its list, and a `goto` back to the place. Repeat every does the same with a wait of its
  time before the `goto`. The default time of Repeat every is 24 x 60 frames (60 seconds).
- AIS-29: In parallel builds as `multirun` to a place. The thread's blocks go after the rest of the script, and end with
  `stop` when the flow does not end there already.
- AIS-30: By enemy race builds as `race_jump`, a place for each race, and a `goto` to the end after the Terran and Zerg lists.
- AIS-31: Attack builds as `attack_clear`, its Units list (the `attack_add` blocks), `attack_prepare`, its Before the attack list
  (for example a `wait`), and `attack_do`.
- AIS-32: Start town builds as `wait 1`, `start_town`, `defaultbuild_off`, `default_min 0`, `wait 1`.
- AIS-33: A script ends with `stop` when its last command does not end the flow.
- AIS-33a: Build step (count, unit, priority, then) reads "Build <count> <unit> in this town, priority <priority>, then
  <then>" and builds as `build count unit priority`, then by its Then choice: wait until started (`wait_buildstart count
  unit`, the default), wait until done (`wait_build count unit`) or continue (nothing more). The count is the total that the
  town has, the ones it has included, not more of them. A new Build step is 1 Supply Depot, priority 80, wait until started.
- AIS-33b: Build order builds as its Steps list, as it is. It only groups the blocks of a build order.
- AIS-34: A jump command names its target by the name of a Label. A Label name that is empty, that starts with `@`, or that
  another Label has is a problem. A jump to a name that no Label has is a problem and names the jump command and the name.
- AIS-35: A Repeat needs a wait in it. A wait is `wait` with a value above 0, Repeat every, Start town, or a Repeat or
  Attack whose list has one. An If or By enemy race counts only when each of its lists has a wait. The `wait_*` commands do
  not count. Without a wait, the build fails ("the AI never lets the game go on").
- AIS-35a: After a compile, the built commands are checked for a loop with no wait (`waitlessLoops`): a circle of commands,
  through the next command and the jumps, with no `wait` above 0, no `wait_*` command, no `train` (it waits until the
  units are there) and no `attack_do` (it waits until the group attacks) in it. A `call` goes on to the next command only when the part it runs can reach `return` with no wait. A command that waits for something counts as a wait
  also when that is there already, so a loop with only `train` is not found: scripts of released mods have such loops. Each loop is a problem that
  names the loop's label ("the loop at "again" has no Wait"). This finds a Label and a Go to with nothing that waits between
  them. No game script has such a loop.
- AIS-36: A game script as blocks (`fromScript`) puts a Label at each block after the first, and at the first block when a jump
  goes to it. Then it shows the usual shapes as blocks: the 5 commands of Start town; `build` then `wait_buildstart` or `wait_build` of
  the same count and unit as a Build step (wait until started or done); `attack_clear`, commands, `attack_prepare`, commands, `attack_do` as an Attack (the
  commands: no jumps, nothing that ends the flow); and a run of 3 or more Build steps with the build, research and defense
  commands between them as a Build order. Every game script, as blocks, builds to the same bytes as the decoded script.
- AIS-37: `aiscripts.json` has `version` (1), `keep` and `scripts`. Each node is saved with its kind key, the command's
  name, its values, its labels, its text, its lists and `off` when it is off.
- AIS-38: A missing `aiscripts.json` is a project with no scripts. A file from a newer version does not load. A node with an
  unknown kind or command makes the file not load, with the script's id.
- AIS-39: `keep` says which of the game's scripts go in the file: `auto` (the default: the game scripts that the map's
  triggers run, then the trigger action scripts, the melee scripts and the rest in the file's order, each while it fits
  with the project's scripts in the limit), `used` (only the game scripts that the map's triggers run, AIS-39b),
  (a Brood War game script, whose code is in bwscript.bin, is kept as its header entry only: 16 bytes, no code),
  `melee` (the 34 trigger action scripts and the 6 melee
  scripts), `actions` (the 34 trigger action scripts: shared vision, Set Player to Enemy, ...), or `none`. With `melee` or
  `actions`, the kept scripts are decoded and built again after one another, before the project's. A project script with
  the id of a kept game script replaces it. `all` and `keepGame` true (the first files) read as `auto`, `keepGame` false
  as `none`; a file with neither reads as `auto`.
- AIS-39b: The game scripts that the map's triggers run (`gameAiScriptsRun`): the 4 characters of each classic Run AI
  script (at location) action, the id of each game script name in the project triggers' Run AI script blocks, and each
  game script name in quotes in a project `.eps` or `.py` file that has `RunAIScript`.
- AIS-39c: The room left with `auto` is the room with `used` (the other game scripts fill what is left). A size problem
  says how many bytes are too many.
- AIS-39a: With the game's file of today (62,050 bytes), the room left is about 39,200 bytes with `melee`, 61,300 with
  `actions` and 62,000 with `none`.

### Build

- AIS-40: Build writes `generated/aiscript.bin` and the `dataDumper` line when the project has at least one script. With no
  scripts, it removes the file and the line.
- AIS-41: The step is named "aiscripts" in the build report. A problem in a script stops the build with `AI scripts:` and the
  problem. The build reads the game's `aiscript.bin` for this; when it cannot, the build stops.
- AIS-42: Other `[dataDumper]` lines stay when Build changes its AI scripts line.
- AIS-43: The trigger action Run AI script (and Run AI script at location) lists "This project's AI scripts" with their names
  and ids. The code uses the id as a number (the four characters as a 32-bit value).
- AIS-44: A Run AI script with an id that the project does not have is an error in the triggers' checker: "The project has no AI
  script with the ID ...".
- AIS-44a: When the project has AI scripts and `keep` is not `auto` or `used`, a Run AI script with a game script that the file leaves out
  (by its name, as the trigger has it) is an error: "The map's AI scripts leave out the game's script ...". A project script
  with that game script's id replaces it, so it is no error.

### The AI Scripts workspace

- AIS-45: The workspace is only for an EUD project. In a classic map it is gray, and with no project the page says it needs one.
  It is the last item on the left side bar.
- AIS-46: Left: the project's scripts (name and id; "has problems" in red). New script, Copy a game script, Import from a file,
  "Game scripts: automatic", "run by triggers (N)", "trigger actions and melee AI", "trigger actions" or "none", and "Room left: N bytes" (red below 512). Right: the script's name, id and settings, its blocks, then what the
  selected block does.
- AIS-47: New script lists Empty and the ready-made groups (AIS-51). Empty makes a script with a Start town block, the
  name "New script" and a free id. A group makes a script with the group's title as its name and a free id: a group at
  the location gets its blocks and Needs a location; another group gets a Start town block, then its blocks. A free id is the first
  `S001`, `S002`, ... that neither the project nor the game uses.
- AIS-48: Copy a game script lists the game's scripts, with the name and id, and makes a copy as blocks with a new free id.
- AIS-48a: Import from a file asks for an `aiscript.bin` (a mod's, another map's), lists its scripts that have code in it (with
  the game's name for an id of the game), and makes a copy as blocks. The copy keeps its id when no project script has it,
  else it gets a free id. Its name is "<id> from <file>".
- AIS-49: Delete a script asks first; Undo brings it back.
- AIS-50: Each block is a sentence with its values as chips. A click on a chip picks or types the value. A unit value shows the
  unit's name; a frame value shows seconds at Fastest speed (a frame is 42 ms); a player shows as "Player N". Players, unit
  lists and the options of an idle order come from lists with check boxes. A map point has a chip for x and one for y. Each condition of an idle
  order has its own chips, with + to add one and × to remove one. The list of places has the locations of the open map by name.
- AIS-68: The mouse wheel over a chip changes its value (SHL-142); steps within one second of each other are one undo step. Tab in
  a list opens the list or the box of the next value. The right button on a unit, upgrade, technology or order has Open in Data, and on
  a label Go to label.
- AIS-69: The list of scripts scrolls when it is longer than its room, and the rows that add a script stay under it. With more than 8 scripts it has a
  search box, which finds a script by its name or its ID.
- AIS-70: Find a block (the button with the magnifying glass, or Ctrl+F) lists the script's labels, then its blocks as sentences, in the order
  of the script, each with the label that it is under. The search finds a block by its words, its values, its label and its command's
  name. A pick selects the block, and the page scrolls to it. Nothing in the script changes.
- AIS-51: The block's Add row picks a block kind, a ready-made group of blocks or a command from a list. The ready-made groups
  (`templates`): for each race, attack waves in parallel every 90 seconds of units that its opening makes (Marines; Zerglings and Hydralisks; Zealots), and for each race the opening (one Build order: from the first Build order on, the way the script goes when no condition jumps, to the first Attack, expansion or block of another kind; AIS-58), an attack
  wave, the defense and the army limits of the game's melee AI (TMCx, ZMCx, PMCx, as blocks, from the game's files);
  and 7 groups at the location (Nuke here, Recall here, Recall then nuke here, Nuke here every 3 minutes, Harass here, Defend
  here, Disruption Web here). Adding a group that uses the location (`usesLocation`) sets Needs a location. Blocks can be moved by a drag,
  also into or out of a block that holds blocks, but not into itself. Alt+Up and Alt+Down move the selected block,
  Up and Down select the one before or after as they show, also in and out of a block that holds blocks, Tab and Enter edit
  its values, Delete removes it. Shift+click, Ctrl+click and Shift+Up or Down choose several blocks of one list; each of
  these acts on all of them, as one undo step.
- AIS-52: Copy, Cut and Paste work on the chosen blocks. Duplicate puts a copy after them. A block can be turned on or off. The
  right button on a block has these commands, Move up, Move down and Delete; on a script Duplicate (with a free id) and Delete.
- AIS-53: Each change is saved to `aiscripts.json` at once, and is one undo step with a name. Undo and Redo are in the Edit
  menu and in Undo history.
- AIS-54: When `aiscripts.json` does not read, the workspace does not change the file. The status bar says so.
- AIS-55: The problems of all scripts show in red on the script and the side list. Build stops while a problem is there (AIS-41).
- AIS-56: The workspace keeps the scripts of the active project, and reads them again when another project is active. It forgets
  a project that closes.

## Invariants

- AIS-57: A script with Start town (or start_town) needs a location (`usesLocation`, turned-off blocks left out): Build
  sets its Needs a location flag, and the workspace shows "Run with Run AI script at location" under its name. The flags
  are not options in the workspace: a new script has Needs a location and Brood War, a script's
  blocks can add Needs a location, and a game script's copy keeps its own flags. Run AI script gives the AI's town no place, so its center is the map's top-left corner and the
  computer builds there; Run AI script at location centers the town on the location. Checked in the game test tool.
- AIS-58: The melee openings follow random_jump and the other tests as not taken, and race_jump and goto to their first place
  (the opening against Terran): Zerg and Protoss have their whole opening, not only the steps before the first jump.
- AIS-59: Blocks after a Repeat, a Repeat every or a block that jumps or stops, in the same list, never run: a problem, up to
  the next Label (a jump can go there).
- AIS-60: Warnings by rules of thumb (`adviseScript`; Build still builds): Check for issues opens a panel under the script's
  name with them, read each time it shows. Its player (default: the first computer player) is the one whose map units
  count, since a script runs for any player. A click on a warning selects its block; the tooltip says why; Add buildings
  is the fix. `stardraft-cli check` lists them with the AI scripts' problems, with the units of all computer players. They stay warnings: a trigger may make the building. The
  blocks are read in order, each list as if it runs (an In parallel after the rest of its list: it waits on its own), from a
  town that has a town hall, workers, Overlords and Larvae, and the map units of that player:
  - a unit that a block makes (Build step, build, train, wait_force, Add to the attack) before the script has made what the
    game's requirements need for it (the building that makes it, the buildings it needs, an add-on, a tech): the computer
    stops at that block;
  - a unit that costs gas before a Refinery, Extractor or Assimilator;
  - a building that needs power (units.dat Requires Psi) before a Pylon.
  No rule for supply: checked in the game test tool, a town builds its supply buildings with no block for them.
  One warning for each unit and kind; the requirements are the game's (not a project's edited ones).
- AIS-62: A warning's Add buildings puts a Build step (1, priority 80) before the block for each missing building, with what it
  needs first in order (Mutalisks: Extractor, Spawning Pool, Lair, Spire); the race's gas building first when one of them
  costs gas (the race from units.dat: Infested Terran gets an Extractor), and a Pylon before the first Protoss building
  that needs power (Carriers: Assimilator, Pylon, Gateway, Cybernetics Core, Stargate, Fleet Beacon). One undo step.
- AIS-63: Ready-made armies (Add a block > Ready-made, New script): Terran bio, mech and air, Zerg Hydralisk and Mutalisk,
  Protoss Gateway and air: Build steps for the buildings they need (gas and tech first), then Train blocks. Each has no
  warning after a Start town.
- AIS-64: (Off for now: kModMapScripts in documents.inc is false until the mod runs map scripts again; a mod tab
  has no AI Scripts workspace.) When on: a Cosmonarchy BW map (a mod tab) with no project has the AI Scripts workspace too. The map keeps the scripts in
  its archive: the blocks in stardraft\aiscripts.json and the scripts in scripts\mapscript.bin, which the mod loads
  beside the game's aiscript.bin and bwscript.bin (only the map's scripts; an ID may be a game script's too). Each change
  is a step of the map (Save writes it; a map undo reads the files again). A map with a mapscript.bin and no blocks file
  shows its scripts as blocks. The script header says to run it with run_aiscript in a trigger Comment
  (`run_aiscript <ID> <player> <area>`, the player as the game numbers it: Player 1 is 0); the CRIG list has the command.
  No game-scripts setting (the game's scripts stay in the game's files). A StarCraft map still needs a project.
- AIS-65: The panel under the blocks shows the selected block's doc (`ai::blockDoc`, from
  tools/ai_help/ai_block_docs.json): what it does, a "Waits:" line and a "Watch out:" line, wrapped. Its Help link opens
  the AI script blocks help page at the block: a command's section (its name with _ as -), `block-<key>` for a block,
  and an If's condition command's section. tools/ai_help_pages.py makes the page and src/data/ai_block_docs.inc from
  the same file; `--check` fails when either is old.
- AIS-66: The </> button at the right of the script's settings shows or hides the code pane (the setting
  Layout/AiScriptCode). It shows the script as the game reads it (`ai::listing`): under each block's label ("start",
  the user's labels, "L<n>" for the places that compile makes), one line per command with its offset from the script's
  start (hex), its first 6 bytes (then "…"), its name and its values (a jump: its label). A jump's bytes are its target's
  offset in this listing, not in the built file. The commands of the selected block of the top list are marked (In
  parallel: its thread's too, `compile`'s CommandRanges); the problems are under the lines. The listing is made again
  only after an edit or another script. Same for EUD projects and Cosmonarchy maps. Test: `ai_script_test` (each game
  script's listing and ranges).
- AIS-61: A new Attack block has a Wait of 500 frames in Before the attack, as the game's scripts have between attack_prepare and
  attack_do, so the units gather first (a game script's Attack keeps its own blocks).
- AIS-67: A mod with the aise plugin (game-mods.md, SCR-43) has 44 commands more, in the groups "aise: ...". 13 of them are conditions of
  If too. The commands of aise that are old or do nothing in Remastered are not offered, but a mod's file with them reads (game-mods.md, SCR-156). Without the plugin the lists do not have them, and a
  script that uses one has a problem. An EUD project and a Cosmonarchy BW map never have them.
- AIS-I1: The base file's code is kept byte for byte. The game's scripts still work after a build with `keepGame`.
- AIS-I2: A built file for a map never has more than 65,535 bytes of code, and never more than the game's buffer.
- AIS-I3: Each game script decodes, writes back and decodes to the same text. Each, as blocks, compiles to the same bytes.
- AIS-I4: An id is 4 printable characters and appears once in a built file.
- AIS-I5: The same project gives the same bytes each time.
- AIS-I6: A file that did not read is never saved over.

## Deliberate tradeoffs

- AIS-T1: A script is blocks, not text, so that a unit is a unit list and a time is in seconds (PRINCIPLES.md, "a control
  agrees with its value"). The cost: there are two forms (the blocks and the game's flat commands), and Build compiles one to
  the other.
- AIS-T2: The blocks that hold blocks (If, Repeat, ...) are fixed shapes that compile to jumps. A script that needs another shape
  uses Label and the jump commands.
- AIS-T3: A Repeat with no wait stops the build, because an AI script that never waits stops the game. The check is on the
  blocks, so it can refuse some scripts that would work (a wait inside a called block).
- AIS-T4: `keep` is `auto` by default: the triggers' game scripts are always there, and the project's scripts take the
  room before the other game scripts. A game script that no trigger runs can be left out with no effect on the map.
- AIS-T7: The loop check counts the `wait_*` commands as a wait, because they wait while what they wait for is not there. So
  it does not find a loop whose only wait is a `wait_*` that is already met.
- AIS-T5: The game's file is a base that is never rewritten. The new code goes after it, so there is no relocation.
- AIS-T6: The workspace has its own undo (the file's text after each step), not the map's undo history.

## Non-goals

- No debugging of a running script, and no simulation of what the game's AI does.
- No editor for the game's flat commands as text in the program (the text form is for tests and files).
- No AI scripts in a classic map.
- No change to the game's own scripts: a copy is changed, never the original.

## Code map

- `include/stardraft/ai_script.h`, `src/ai_script.cpp`: the commands, decode, check, build, the text form.
- `include/stardraft/ai_blocks.h`, `src/ai_blocks.cpp`: the blocks, compile, `aiscripts.json`, `buildProject`.
- `src/project_build.cpp` (`writeAiScripts`): Build's step; `src/triggers.cpp` (the `AIScript` picker).
- `apps/editor/core/views_ai_scripts.inc`: the workspace's model and view.
- `apps/editor/sdl_ai_scripts.inc`: the SDL host and the `--aiscripts` demo.
- `website/help/ai-scripts.html`: the help page.
- `tools/ai_help/ai_block_docs.json`, `tools/ai_help_pages.py`: the block docs; they make
  `website/help/ai-script-blocks.html` and `src/data/ai_block_docs.inc`.

## Tests

- `tools/tests/ai_script_test.cpp` (target `ai_script_test <install>|- [--mod <folder>]...`; `-`: only the data made up in the test): the game has 293 scripts; each decodes, builds, decodes
  again to the same text; the text reads back; a build on the game's file keeps its bytes and adds the new script; an id
  of the game is replaced; `spaceLeft`; `check` finds 4 problems; each game script as blocks compiles to the same bytes; each kind
  of block compiles and has its commands; a jump to no label is a problem; `aiscripts.json` reads back the same;
  the project builds; no game script has a loop with no wait, and a Label and Go to with none is a problem; the game's
  scripts as blocks have build orders, build steps, attacks and start towns; a Build step is build and wait_buildstart;
  each `keep` choice has its scripts and more room than the one before, and a kept game script decodes the same; the
  triggers' names of kept scripts; each ready-made group compiles; the rules of thumb (Firebats with no Academy, a Factory
  with no gas; In parallel read after the blocks after it; each warning on its block's row; the map's units of computer
  players count; the fixes (Academy; Refinery; Extractor, Spawning Pool, Lair, Spire); the 7 armies give no warning; none when the script builds what is needed). `ai_script_test <install> --dump <file>` writes every
  game script as text.
- `tools/tests/trigger_test.cpp`: Run AI script with a game script that the file leaves out is an error.
- The snapshot case `mod-ai-big` opens a generated script of more than 7000 blocks and scrolls it: a step takes less than 60 ms.
- Snapshots: the workspaces list in `tools/sdl_snapshots.py` has `aiscripts`; `--aiscripts demo[bad][:<block>]` and
  `--aiscripts game:<id>` or, in a mod, `--aiscripts open:<id>[:<block>]` set up the workspace for a snapshot. With `--popclick`, the workspace's lists (Add a block, Game
  scripts, Import) show in the picture; `--pick <file>` answers Import's file dialog.

## Open questions

- The header of `include/stardraft/ai_script.h` names `docs/dev/aiscript.md` for the format and the commands. That file is not
  in the repository now.
- The help page says that all AI scripts of a map run as campaign scripts, that they do not desync, and that the game may
  keep the copied file for the next game. The code does not show these. The help page says the last one is not tested.
