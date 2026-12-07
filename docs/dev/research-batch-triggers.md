# Research: batch trigger generation for Classic triggers (R23)

Status: research, 2026-12-08. Nothing here is decided. The owner decides the open questions at the end.

Scope: Classic (non-EUD) triggers only. The EUD trigger blocks (`docs/spec/triggers.md`, TRG-36 and later) are a
different system. Some of their parts (the expression parser, the issue list) can be used again.

Claims marked **UNVERIFIED** come from search snippets or from inference, not from a page or a test that was read.

## 1. Summary

- The code from 2026-10 has a good base: block rows in the action list, nesting, a variable per block, write and read
  back with a byte-for-byte check, and a split over 64 actions. It is hidden (`kClassicBatchesOffered = false`).
- It does not do what the 7 requesters ask for. It has no index variable, no number loop, no expressions, no
  variables that live in the game (death counters, switches), no data tables, and no loop that makes whole triggers.
  Most requests ("duplicate X times", "kill loops 20 + 5n") need triggers whose **conditions** change with the loop.
  Today only actions can change.
- The file format (version 1) keeps a full copy of each block's children as disabled actions inside the trigger.
  This uses action slots, so triggers split sooner. The format cannot hold map-level data (variables, tables).
- The split links parts with one global switch for each long trigger. This is correct in most cases, but it can fail
  with a Wait in a later part when the trigger runs for several players (section 3.4). A death counter of "Current
  Player" is safer and uses no switch.
- Recommendation: decide a new format (version 2) once, for all planned features, before the first release. Keep the
  generated triggers as real, enabled triggers (other editors and the game see normal triggers). Keep the source (the
  "program") as text in a map string that a disabled marker Comment in each generated trigger refers to. Check each
  generated trigger with a hash; never lose the mapper's work silently.
- The smallest useful first version: "Repeat for each" on the trigger and on blocks of actions, with index and item,
  number ranges, constant expressions in number, player, location and text fields. Variables (the allocator) and data
  tables come next, in the same format.

## 2. What exists in the code

| Part | Where | What it does |
| --- | --- | --- |
| Model | `include/stardraft/classic_triggers.h` | `ClassicBatch` (name, kind Unit/Player/Location, values). A block is a row of type `kClassicBlockType` (0xFF). Children have `depth`. `ClassicAction::var[4]` binds the location, player, unit or number field to a block (by depth). |
| File form | `src/classic_triggers.cpp`, "Batches (R23)" | Each top-level block becomes a frame of disabled Comment actions: B (begin), D (header data, 14 bytes each), template (the children, disabled, with placeholders 0x80000000 + depth or 0x8000 + depth), expansion (one copy per value, enabled), E (end). Marker string: "Batch Trigger marker - do not remove". Header version 1. |
| Read back | `classicCollapseBatches` | A trigger (or a split group) becomes rows only when expanding the rows again gives the same bytes. Otherwise the triggers stay as they are. Good rule; keep it. |
| Split | `expandTrigger`, `splitSwitches` | Over 64 slots: part 1 ends with "Set switch n", later parts have the condition "Switch n is set" and start with "Clear switch n". One free switch per long trigger. `classicCanExpand` is false when no switch is free (TRG-25). |
| UI | `apps/editor/core/views_classic_page.inc`, `views_classic_batch.inc` | "Blocks" section in the action picker (off), block dialog (name, kind, values with a multi-pick), indent, outdent, unwrap, copy and paste of subtrees. A child's field shows `variable "unit"`. |
| Spec | `docs/spec/triggers.md` | TRG-26 to TRG-30. |
| Tests | `tools/tests/classic_trigger_test.cpp` (around line 162 and the corpus loop around line 402) | Expand and read back, nested blocks, split and read back, altered triggers stay plain, paste, and "a map without batches does not change" over the map corpus. |

Limits of format version 1: at most 255 values per block, a name of at most 24 characters, the disabled children's
places as u8, only three value kinds, and the template costs as many slots as the body.

Slot cost example: a body of 10 actions over 8 values = 1 begin + about 2 data + 10 template + 80 expansion + 1 end =
94 slots, so two triggers. Without the template it is 81 slots plus one marker.

Parts that can be used again:

- `triggerExpression` (`src/triggers.cpp`, around line 825) parses and folds constant expressions for the EUD blocks
  (TRG-60). A Classic expression needs the same grammar with other names in scope.
- `TriggerIssue` (level, place, message; TRG-78) is the model for errors.
- `classicStringId` reuses a string with the same text.
- The switch names (SWNM) and the unit names (UNIx) are edited already (`src/editor.cpp`).

## 3. Classic trigger facts that the design depends on

Sources are in section 9. Most come from the staredit.net wiki and forum threads, which reverse-engineered the game.

### 3.1 Limits

- A trigger is 2400 bytes: 16 conditions, 64 actions, flags, 27 player bytes. The game stops at the first entry of
  type 0. [wiki Scenario.chk]
- No maximum trigger count is documented. [wiki Scenario.chk]
- Conditions cannot be split. A loop that makes more than 16 conditions is an error, not a split.
- STR: u16 string count and u16 offsets, so the section is at most about 64 KB. The exact byte limit is
  **UNVERIFIED**. STRx (Remastered) has u32 counts and offsets. [wiki Scenario.chk; staredit.net/372266]
- Each different text that a loop makes ("Wave 1", "Wave 2", ...) is a new string. Large loops over texts can fill
  STR. The checker must count them.
- The longest Display Text or Comment text is **UNVERIFIED**.

### 3.2 How the game runs triggers

- Triggers run player by player: all of Player 1's triggers in map order, then Player 2's, and so on. Nothing runs at
  the same time, so a later trigger sees what an earlier one did. [staredit.net/328406]
- A trigger owned by a force or All Players is copied at load, one copy per member player. Each copy has its own
  Preserve state and runs in its player's turn. "Current Player" is the player of that copy. [staredit.net/328406]
- The trigger loop runs every 30 frames (about 2 game seconds) unless a Wait or other events make it run sooner.
  "Hyper triggers" (many Wait 0 actions) make it run every 2 frames. [eudtools wiki; wiki Hyper_Triggers]
- Wait: each player has one running Wait. Another Wait in that player's triggers fails and its trigger retries on
  the next loop at the same action ("wait block"). Triggers without Wait keep running. [staredit.net/293071,
  staredit.net/293114]
- After a Wait the trigger continues at its saved action index. The conditions are not checked again. (Inference from
  the flags; **UNVERIFIED** in a test.) [wiki Scenario.chk]
- Preserve Trigger: flag 0x04 or the action. Without it a trigger copy runs once. [wiki Scenario.chk]
- Disabled conditions and actions (flag 0x02) are skipped by the game. [wiki Scenario.chk] They still use slots.
- Comment (action 47) has a text. That it does nothing in the game, and that StarEdit and SCMDraft show it as the
  trigger's name, is **UNVERIFIED** here (the current markers depend on the first; it is in the in-game check list).

### 3.3 Variables in Classic triggers

- Death counters: one u32 per unit type (228) per player. Players 1 to 8 are documented; 9 to 12 are **UNVERIFIED**.
  [wiki Death_Counters]
- Unit types that never appear in a melee or UMS game (Cave, Cantina, unused buildings, beacons, ...) are the usual
  variables. LangUMS's default list has about 415 player/unit pairs of such units.
  [github.com/LangUMS/langums registermap.txt; staredit.net/193162]
- Switches: 256, global (shared by all players). Custom score: one per player.
- Arithmetic in the game: Set Deaths with Set to, Add, Subtract; Deaths condition with At least, At most, Exactly.
  Subtract stops at 0. Comparisons are unsigned. [staredit.net/189121]
- Copy or multiply in one loop needs a "binary countoff": one trigger per power of two. [wiki Death_Counters;
  LangUMS compiler.cpp]

### 3.4 Splitting a trigger over 64 actions

Today: one global switch per split.

Analysis (from the facts in 3.2; needs an in-game check):

- One player: correct. Part 1 sets the switch as its last action, the next trigger in the list is part 2 of the same
  player, it runs in the same pass and clears the switch.
- Several players (a force or All Players): each player's copies run one after the other, so part 2 of Player 1 runs
  before part 1 of Player 2. Correct in most cases.
- Failure case: part 2 has a Wait and is still waiting (wait block or a long Wait). In the next loop, a preserved
  part 1 of Player 1 sets the switch again, but Player 1's part 2 is still busy and does not clear it. Then Player 2's
  part 2 sees the switch set and runs, although Player 2's part 1 did not run. The global switch leaks to the wrong
  player.
- A Wait in part 1 is safe: the Set is the last action, so it runs after the Wait.

Recommended link: one death counter of "Current Player", allocated once for the whole map (an unused unit type), with
a different value for each split point. Part k ends with "Set deaths: Current Player, <link unit>, set to v". Part k+1
has the condition "Current Player has suffered exactly v deaths of <link unit>" and starts with "set to 0". Each
player has its own counter, so nothing leaks between players. One counter serves all splits (values 1, 2, 3, ...), so
the split uses no switch and cannot run out (TRG-25's second case goes away).

Other split rules (keep from today's code): later parts keep the players; later parts are preserved when the trigger
is preserved; part 1 keeps the conditions and the flags. Generated parts stay next to each other in the list.

Prior art: LangUMS ends a trigger at 62 actions with a jump to the next "address" (a death counter) and continues in a
new trigger. TrigEditPlus and Chkdraft's text triggers refuse more than 64 actions. euddraft splits, but with EUD
pointer links. [LangUMS compiler.cpp; TrigEditPlus TriggerEncode.cpp; eudplib triggerdef.py]

## 4. What other tools do

| Tool | Loops and data | Variables | Over 64 actions |
| --- | --- | --- | --- |
| TrigEditPlus (SCMDraft 2 plugin, Lua) | All of Lua: `for`, tables, `..` concatenation, functions. Each `Trigger{players=..., conditions=..., actions=...}` call is one trigger; nested lists are flattened. | None. Mappers pick death counters by hand. | Error ("max 16", a wrong message). |
| LangUMS (C-like language) | `for X in (Player1, Player2)` is unrolled at compile time; templates `fn f<T,L>()`; static arrays with constant indexes; `while` and `if` compile to a state machine. | About 415 "registers" (unused unit death counters), replaceable with `--reg file`; reserved switches for mutexes and random bits. | Ends a trigger at 62 actions and jumps to the next. |
| Oreo Triggers (PHP) | PHP loops; `$P1->_if(...)->then(Display("Timer is $i."))`. | A list of unused units and a way to reserve used ones; math helpers. | **UNVERIFIED**. |
| TriGen (Python) | Python loops; a player list on an action makes one action per player. | `DC` class takes the next unused Player 8 death counter. | **UNVERIFIED**. |
| LIT (Lua), YATAPI (Python), MacroTriggers | Host-language loops (LIT, YATAPI); MacroTriggers only sequences. | None. | No. |

What mappers write in these tools: a loop over a number range or a list, with the index in an expression (amounts,
`2^i`, `"Wave " .. i`), and triggers made in the loop. Variables are death counters with names. Tables are Lua or PHP
arrays. Armoha's feedback (compile-time expressions, text concatenation, data tables, splitting, per-id patterns,
bookkeeping of the limited counters) matches what LangUMS and TrigEditPlus give together.

Gap that StarDraft can fill: none of these tools keeps the source in the map. A text file next to the map is lost
when the map is shared. None of them reads a map back into the loops.

## 5. Design

### 5.1 Two levels of repeat

1. **Trigger repeat** ("Make a copy for each ..."): a trigger has an optional repeat header. Each binding makes one
   trigger; conditions, actions and players can use the index and the item. This gives "duplicate X times" (Btyb88),
   kill loops "20 + 5n" (iDoodler), one trigger per location (KeithG), per-item drop rates (Oh_Man).
2. **Action block** ("For each ..." in the action list): what exists today, plus an index. It repeats actions inside
   one trigger.

Both use one loop model:

```
Loop
  kind:   numbers (from A to B, step S) | players | locations | unit types | table rows | list of numbers or texts
  values: the list (or the range), in order
  item:   name of the item variable ("location")
  index:  name of the index variable ("i"), counts 1, 2, 3, ... (see open question 1)
```

Nesting: a trigger repeat can hold action blocks; blocks nest as today. Two trigger repeats on one trigger (a grid,
players x waves) are a "for each ... and each ..." header with two loops: the product makes the triggers.

Scope: a name is visible in the block or trigger that binds it and inside its children. An inner name hides an outer
one of the same name (warning).

### 5.2 Values: expressions

Each parameter of a child row is a plain value (as today) or an expression. Expressions are evaluated in the editor,
at write time. Nothing runs in the game except the result.

- Numbers: `20 + 5 * i`, `table.Damage`, `2 ^ i` (needed for countoffs), `min`, `max`, `%`. Reuse the grammar of
  `triggerExpression`; integers only; the result must fit the field (u32, u16 for units, u8 for some modifiers).
- Player fields: the expression gives the player number 1 to 12 (or a group by name: `Current Player`,
  `Force 1`). The editor stores 0-based values, so it subtracts 1. The sentence shows "Player (i + 1)".
- Location fields: the item, a location number, or a name pattern: `"Spawn {i}"` finds the location by name. A name
  that is missing is an error that names the binding ("i = 8: no location Spawn 8").
- Unit fields: the item, a unit id, a unit name, or a table column of unit type.
- Text fields: a template with `{expression}` parts: `"Wave {i}: {table.Name}"`. Same braces as TRG-59 (`{{` for a
  brace). The result is a normal map string (reused when the same).
- A field holds either a value or an expression. A value is still the default (UX-13: the typed control first).

### 5.3 Data tables

A table belongs to the map's program: a name, typed columns (number, text, unit type, location, player), rows. A loop
of kind "table rows" binds the item to a row; `row.Column` reads a cell. `Table[3].Column` reads a fixed row. Rows
can be edited in a grid on the Classic triggers page ("Tables" section, one step away, UX-11). This covers Oh_Man's
items (name, drop rate, stats) and wave lists.

### 5.4 Variables that live in the game

A variable has a name, a kind and a storage slot:

| Kind | Storage | Uses in sentences |
| --- | --- | --- |
| Number for each player | death counter: unit type U, the player of the field | Deaths condition, Set Deaths action, with "Current Player" or a player |
| Number for the map | death counter: unit type U, one fixed player (default Player 8) | same, fixed player |
| Flag | switch n | Switch condition, Set switch action |
| Score | custom score (one per player) | Score condition, Set score (only one; seldom) |

The program assigns the slot. The mapper refers to the variable by name ("Set KillCount of Current Player: add 1").
In the file the action holds the real unit type and player, so the map is a normal map.

Allocator:

- Candidate pool, in order: unit types that cannot appear in the game (start from LangUMS's list: Cave, Cave-in,
  Cantina, unused Zerg, Terran and Protoss buildings, ruins, beacons, flag beacons, power-ups, markers,
  ... ; the list goes in a data table in the code, checked in the game), players 1 to 8; switches 1 to 256.
- A slot is used (not free) when: a trigger that is not generated reads or writes that death counter (Deaths, Set
  Deaths, Kill, Remove, Create, Give, Modify ... with that unit type and a player group that covers that player); the
  map places that unit type (UNIT section); a switch is used by any trigger or has a name in SWNM (a name means the
  mapper owns it); the unit type is used by the mod's data (Cosmonarchy maps: check with the mod's unit list).
- A slot is pinned once given and is saved in the program. The allocator never moves a pinned slot. When a pinned
  slot later becomes used by a hand-made trigger, it is an error with the fix "Choose another slot" (one click; Undo
  restores).
- The mapper can choose the slot (a picker of free slots, and "any slot" with a warning when it is used).
- Names in other editors: the allocator can rename the unused unit type (UNIx name) and the switch (SWNM) to the
  variable's name. Then SCMDraft and StarEdit show "KillCount" too. On by default for switches; for unit names it
  changes the unit's in-game name, which is harmless for units that never appear (open question 5).
- Temporary variables (KeithG): a variable can be marked "temporary". Two generated triggers can share a temporary
  slot only when the mapper says so; automatic sharing needs a data-flow analysis that is not worth it in Classic.
  Recommend: no automatic sharing; the pool is large (about 400 death counters).
- The link counter for splits (3.4) is a reserved variable of the program.

Runtime arithmetic (copy one variable into another, multiply) needs countoff triggers. That is a later phase: a block
"Copy A to B" that makes the countoff triggers, with a range the mapper sets (the number of bits).

### 5.5 Saved format (version 2)

Requirements: the map plays in the game and opens in other editors with no StarDraft data needed; StarDraft reads its
loops back; a change made by another editor is found and never lost silently; new features fit without a new format.

Recommended layout:

1. **Generated triggers are real triggers.** Each one starts with one marker action: a disabled Comment whose text is
   the program string (see 2). Its numeric fields hold: location = magic "SDB2", player = group id, number = part
   index, time = a 32-bit hash (FNV-1a) of the trigger's other bytes, unit = the program's format version. One slot per
   trigger, in place of today's B, D, template and E markers.
2. **The program** (all groups, loops, expressions, variables with their slots, tables) is one text, stored as one map
   string. Every marker refers to the same string id, so other editors keep the string while a marker is left. The
   first line is readable in other editors: `StarDraft trigger program 2 - edit in StarDraft 2`. The rest is JSON
   (the EUD side uses `triggers.json`; one parser). Fields that StarDraft does not know are kept (as TRG-50).
3. **Plain triggers** (no loop) stay plain, with no marker.

Size: a program of many groups can be several KB. STR has about 64 KB in total; STRx has no such limit. The checker
warns at a set size. If it gets too large, the program can be cut over several strings (marker `wav` field holds the
next string id). Design this field now even if not used.

Alternative considered: a custom CHK section (for example "SDTP"). Cleaner, no string limit. But whether SCMDraft 2,
Chkdraft and StarEdit keep unknown sections on save is **UNVERIFIED**; if one drops it, the loops are lost although
the triggers remain. The string form survives every editor that keeps triggers. Test both in phase 0 and choose.

Versioning: the version number is in the program's first line and in each marker. A newer version than StarDraft
knows: the triggers show as plain triggers with a banner "made with a newer StarDraft" and stay unchanged on save.
Version 1 maps (today's frames): no back-compat is needed yet (project rule), but the version 1 reader exists and can
stay for one release to convert.

### 5.6 Expand (write)

1. Parse the program; resolve names; check types.
2. For each group in list order: evaluate the trigger repeat (the product of its loops). For each binding, build the
   trigger: players, conditions (evaluate expressions), actions (walk the rows; a block repeats its children for each
   of its values, depth first, as `emitRange` does now).
3. Check each trigger: at most 16 conditions; each value in its range; strings made.
4. Prefix the marker; if more than 64 slots, split with the link counter (3.4).
5. Hash each part; write. Triggers that the program does not make are written as they are, in their places.
6. Any error: Apply is refused and the map does not change (TRG-25 style). The errors list each place (section 5.8).

### 5.7 Collapse (read)

1. Find marker actions with magic "SDB2"; read the program string once.
2. For each group id, collect its triggers in list order. They must be next to each other and in part order.
3. Expand the group again from the program and compare the bytes with the map's triggers (as today). Same: show the
   group as one editable item. Different (another editor changed a trigger, moved one, or deleted one): show the
   triggers as plain triggers, keep the group's source as "changed outside StarDraft" with two commands: "Make again
   from the source" (replaces the triggers; Undo restores) and "Keep these triggers" (drops the source).
4. A marker with no program string (the string was deleted): the triggers are plain; a warning says the source is
   lost.
5. The hash lets step 3 point at the changed trigger without a full compare (useful for the message).

### 5.8 Errors

Use the `TriggerIssue` model: level, group, row, field, and the binding ("i = 7, location = Spawn 7"). Examples:

- "Condition list is full: the copy for i = 3 has 17 conditions."
- "No location named Spawn 9 (i = 9)."
- "Player 13 is not a player (i = 12: i + 1 = 13)."
- "KillCount's death counter (Cave, Player 8) is used by trigger 14. Choose another slot."
- "The map has 64 900 bytes of texts; STR holds about 65 000."

The page shows the count of made triggers and actions on the group (by context, not a hint line): "8 triggers",
"72 actions: 2 parts".

## 6. UX: one example

Goal: "for each location L in Spawn 1 to Spawn 8, with index i: Create 1 Marine at L for Player i".

With the existing page patterns (picker with sections, value pop-outs with OK and Cancel, UX-6):

1. In the trigger's action list, "+ action". The picker has the section "Blocks" first: "For each location",
   "For each player", "For each unit type", "For each number", "For each table row" (today's three plus two).
2. The block pop-out: Values (the multi-pick of locations; Shift+click checks a range, so Spawn 1 to Spawn 8 is two
   clicks), Item name ("location"), Index name ("i"). OK.
3. The block row reads: `For each location in Spawn 1 ... Spawn 8 (i = 1 to 8)`.
4. Select the block, "+ action", Create unit. The new row goes inside the block (as now).
5. Click the location chip. The location list has a section "Variables" on top with `location`. Select it. The chip
   shows `location` in the variable color.
6. Click the player chip. The player list has the section "Variables" (`i` fits a player). Select `i`, or type
   `i + 1` in the list's search box: a typed text that is an expression becomes the item "Expression: i + 1"
   (one step away, UX-13; no extra field).
7. Hover the block: a preview card shows the first three copies with real values ("Create 1 Terran Marine at
   Spawn 1 for Player 1", ...) and "8 copies". This is the "preview under the mouse" pattern (UX-31).
8. Apply. The trigger is one item in the list.

Trigger repeat: on the trigger header's right-click menu (and the menu bar), "Make a copy for each ...". The header
then reads "For each i from 1 to 10: (trigger)". The list shows the group as one item with a count badge.

Rules to keep: no hint lines (UX-20); a variable chip has a text and a color (UX-33); a command that cannot run is
gray with a reason (UX-41: "Add block" is gray when the list is full); each edit is one undo step (UX-46); words in
STE (UX-60): "For each", "copy", "variable".

## 7. Testing

Unit tests (`tools/tests/classic_trigger_test.cpp`):

- Golden expansions: each loop kind, nesting, trigger repeat, expressions, text templates, tables.
- Round trip: expand, write, read, collapse, expand again: the same bytes (keep today's rule).
- Changed outside: change one byte of one generated trigger, move one, delete one, delete the program string: the
  group becomes "changed outside StarDraft", no data is lost, the map bytes do not change on save.
- Split: 63, 64, 65, 128, 200 slots; several splits in one map use one link counter with different values; a split
  trigger for All Players.
- Allocator: used death counters (condition, action, placed unit, player groups such as Force 1 and All Players),
  SWNM names, pinned slot that becomes used, a full pool.
- Errors: each message above, with its binding.
- Corpus: today's test "a map without batches does not change" stays. Add: each corpus map's triggers, wrapped into
  one trivial group, round-trip.
- Fuzz the collapse with random action bytes after a marker (no crash, no false collapse).
- Cosmonarchy maps: the marker Comment is not read as a mod command (the CRIG reader skips disabled Comments with the
  magic; check `src/mods/cmbw.cpp` crigCollapseOne).

UI tests: the snapshot harness for the block pop-out, the variable section, the preview card, the error marks
(100 % and 200 %, dark and light, UX-34), and an E2E test that builds the section 6 example with posted messages.

In-game checks (StarCraft with AutoHotkey, only for these; project rule):

1. A disabled Comment does nothing; a marker at slot 0 does not change the trigger's behavior.
2. Split over 64: one player; All Players; a force; preserved and not preserved; with a Wait in part 1 and in part 2
   (the leak case in 3.4, for both the switch link and the death counter link).
3. A trigger repeat of 100 copies runs in the expected order.
4. Renamed unused units (UNIx) do not change the game for the other units.
5. Other editors: SCMDraft 2, Chkdraft and (if available) StarEdit open the map, show the triggers, save, and
   StarDraft reads the groups back (or marks them as changed). Test also a custom CHK section's survival (5.5).

## 8. Phased plan

Phase 0 (format, no UI): write the version 2 format and the rules into `docs/spec/triggers.md` for all phases
(trigger repeat, blocks with index, expressions, variables, tables, link counter). Run the in-game and other-editor
checks 1, 2 and 5. Choose string or section storage. Replace the switch link with the death counter link.

Phase 1 (smallest useful version): trigger repeat and action blocks with item and index; loop kinds numbers,
players, locations, unit types; constant expressions in number, player, location (name pattern) and text fields;
preview card; counts; errors; `kClassicBatchesOffered` on. This covers "duplicate X times", kill loops, for-each
location, and the owner's example.

Phase 2: named variables with the allocator (death counters, switches), pinned slots, rename in UNIx and SWNM, the
conflict error and its fix.

Phase 3: data tables (grid editor, table-row loops, `row.Column`, `Table[n].Column`).

Phase 4 (only if asked): runtime helpers that make countoff triggers (copy, add one variable to another, multiply by
a constant), "tick to increment" (a variable that a generated trigger raises each trigger cycle; Btyb88).

## 9. Risks

- The leak in the switch split (3.4) is an inference. It needs the in-game check before the format is fixed.
- Other editors may drop unreferenced strings or unknown sections; then the loops are lost (the triggers stay).
- STR size: loops over texts and a large program string can reach the 64 KB limit on maps without STRx.
- Hidden cost: 100 copies of a trigger is 240 KB of TRIG and more trigger work for the game in each loop. Show the
  counts; consider a warning over a set number.
- A mapper edits generated triggers in another editor and expects the change to stay. The "changed outside"
  state must make the choice clear, and must never overwrite without Undo.
- Cosmonarchy maps read Comments as commands; the markers must not reach the mod's reader.
- Scope creep into a language. Keep it blocks with expressions; no `if` or `while` in the program (those are EUD or
  runtime work).

## 10. Open questions for the owner

1. Index base: does the index count from 1 ("Player i", "Spawn i") or from 0 (the example "Player i + 1")? Recommend
   from 1, as the game's names count from 1.
2. Storage of the program: a map string (recommended, survives other editors) or a custom CHK section? Decide after
   the phase 0 test.
3. Split link: replace the global switch with a "Current Player" death counter (recommended)?
4. Is the trigger repeat (whole triggers) in the first version? Recommend yes: most requests need it.
5. May the allocator rename unused unit types (UNIx) and switches (SWNM) to the variable's names?
6. Which unit types are in the variable pool by default, and do players 9 to 12 count?
7. What happens to a group changed in another editor: the two commands in 5.7, or something else?
8. Phase 4 (runtime arithmetic, tick to increment): in scope for R23, or a separate roadmap item?

## 11. Sources

- Scenario.chk format (trigger layout, flags, players, STR, STRx, comparisons, modifiers):
  https://wiki.staredit.net/wiki/Scenario.chk
- Trigger order and force/All Players copies: https://staredit.net/328406/
- Current player, Wait and wait blocks: https://staredit.net/293071/ , https://staredit.net/293114/ ,
  https://staredit.net/53923/
- Hyper triggers: https://wiki.staredit.net/wiki/Hyper_Triggers ,
  https://github.com/Ar3sgice/eudtools/wiki/EUD-Tutorial:-Hyper-and-Antihyper-Triggers , https://staredit.net/326510/
- Death counters and countoffs: https://wiki.staredit.net/wiki/Death_Counters , https://staredit.net/236010/ ,
  https://staredit.net/169275/ , https://staredit.net/193162/
- Signed and unsigned values: https://staredit.net/189121/
- STR limits: https://staredit.net/372266/ , https://staredit.net/139921/
- Old Blizzard trigger FAQ (order claim, disputed): https://classic.battle.net/scc/faq/triggers.shtml
- TrigEditPlus: https://github.com/phu54321/TrigEditPlus ,
  https://raw.githubusercontent.com/phu54321/TrigEditPlus/master/Package/triggersyntax.txt
- LangUMS: https://raw.githubusercontent.com/LangUMS/langums/master/README.md ,
  https://raw.githubusercontent.com/LangUMS/langums/master/registermap.txt , https://staredit.net/365229/
- Oreo Triggers: https://staredit.net/331918/
- TriGen: https://staredit.net/364806/
- LIT: https://staredit.net/353866/
- YATAPI: https://github.com/sethmachine/yatapi , https://staredit.net/371485/
- MacroTriggers: https://staredit.net/155006/
- Chkdraft (text triggers, no split): https://github.com/TheNitesWhoSay/Chkdraft
- eudplib Trigger split (EUD links): https://raw.githubusercontent.com/armoha/eudplib/main/src/eudplib/trigger/triggerdef.py
