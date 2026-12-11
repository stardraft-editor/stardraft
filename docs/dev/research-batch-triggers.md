# Research: batch trigger generation for Classic triggers (R23)

Status: research, 2026-12-08. Owner decisions of 2026-12-08: the program is stored inside TRIG (section 11), the
index counts from 1, and version 1 repeats whole triggers as well as action blocks. The other open questions are at
the end (section 10).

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
- Recommendation: decide a new format (storage format 2) once, for all planned features, before the first release.
  Keep the generated triggers as real, enabled triggers (other editors and the game see normal triggers). Keep the
  source (the "program") inside TRIG (owner decision): compressed, in the unused fields of disabled Comment actions of
  "carrier" triggers that no player owns and that have a Never condition. Each generated trigger has one disabled
  marker Comment with a CRC-32. No map string and no custom section. Details in section 11. Never lose the mapper's
  work silently.
- The first version (owner decision): "Repeat for each" on the trigger and on blocks of actions, with index (from 1)
  and item, number ranges, constant expressions in number, player, location and text fields. Variables (the
  allocator) and data tables come next, in the same format.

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

Sources are in section 12. Most come from the staredit.net wiki and forum threads, which reverse-engineered the game.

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
  No test of this was read; it is in the in-game check list (section 11.8).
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
  index:  name of the index variable ("i"), counts 1, 2, 3, ... (owner decision 2026-12-08)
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

Owner decision (2026-12-08): the program is stored inside TRIG, in fields that the game does not use. Not in a map
string, not in a custom CHK section. The exact byte format is in section 11. In short:

1. **Generated triggers are real triggers.** Each one (each part of a split) ends with one marker action: a disabled
   Comment with no text. Its unused fields hold the magic "SDG2", the group id, the copy number (from 1), the part
   number (from 1), the format version and a CRC-32 of the trigger. One slot per trigger, in place of today's B, D,
   template and E markers.
2. **The program** (all groups, loops, expressions, variables with their slots, tables) is JSON (one parser with the
   EUD side's `triggers.json`), compressed with deflate, and cut into chunks of 1008 bytes. Each chunk goes into one
   **carrier trigger**: no player owns it, its only condition is Never, and its 64 actions are disabled Comments whose
   unused fields hold the bytes. Fields that StarDraft does not know are kept (as TRG-50).
3. **Plain triggers** (no loop) stay plain, with no marker.

Size: a carrier is 2400 bytes and holds 1008 bytes of compressed program. A program of 8 KB of JSON is about 2 KB
compressed (**UNVERIFIED** ratio; JSON usually compresses 3 to 5 times), so 2 carriers. No STR space is used.

Versioning: the format version is in each carrier and in each marker. A newer version than StarDraft knows: the
triggers show as plain triggers with a banner "made with a newer StarDraft", and the carriers stay unchanged on save.
Format 1 maps (today's frames): no back-compat is needed yet (project rule); the format 1 reader can go.

### 5.6 Expand (write)

1. Parse the program; resolve names; check types.
2. For each group in list order: evaluate the trigger repeat (the product of its loops). For each binding, build the
   trigger: players, conditions (evaluate expressions), actions (walk the rows; a block repeats its children for each
   of its values, depth first, as `emitRange` does now).
3. Check each trigger: at most 16 conditions; each value in its range; strings made.
4. Add the marker as the last action; if more than 64 slots, split with the link counter (3.4).
5. Compute each part's CRC-32 (11.5); write. Triggers that the program does not make are written as they are, in
   their places. Write the carriers at the end of TRIG (unchanged bytes and places when the program did not change).
6. Any error: Apply is refused and the map does not change (TRG-25 style). The errors list each place (section 5.8).

### 5.7 Collapse (read)

1. Find the carrier triggers (section 11.4), join their chunks, check the CRC-32, inflate, parse. Take the carriers
   out of the working copy's trigger list.
2. Find the marker actions with magic "SDG2". For each group id, collect its triggers in list order. They must be
   next to each other, in copy and part order.
3. Check each trigger against the CRC-32 in its marker. Then expand the group again from the program and compare the
   bytes with the map's triggers (as today). Same: show the group as one editable item. CRC good but the expansion
   differs (for example a location was renamed in another editor): the group is "out of date"; Apply makes it again.
   CRC bad, or a trigger moved or deleted: show the triggers as plain triggers, keep the group's source as "changed
   outside StarDraft" with two commands: "Make again from the source" (replaces the triggers; Undo restores) and
   "Keep these triggers" (drops the source).
4. Markers but no valid program (carriers deleted or damaged): the triggers are plain; a warning says the source is
   lost. Damaged carriers stay in the map unchanged until the mapper removes them.
5. The CRC lets step 3 point at the changed trigger without a full compare (useful for the message).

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
- Changed outside: change one byte of one generated trigger, move one, delete one, delete a carrier, zero a carrier's
  payload fields (as a text-form editor does), renumber a string: the group becomes "changed outside StarDraft" (or
  "source lost"; a string renumbering is not a change), no data is lost, the map bytes do not change on save.
- Carriers: 0, 1, 2 and 200 chunks; chunks in a shuffled order; a missing chunk; a bad CRC; an unknown newer
  version. A map with carriers that is read and written without a change gives the same bytes.
- Split: 63, 64, 65, 128, 200 slots; several splits in one map use one link counter with different values; a split
  trigger for All Players.
- Allocator: used death counters (condition, action, placed unit, player groups such as Force 1 and All Players),
  SWNM names, pinned slot that becomes used, a full pool.
- Errors: each message above, with its binding.
- Corpus: today's test "a map without batches does not change" stays. Add: each corpus map's triggers, wrapped into
  one trivial group, round-trip.
- Fuzz the collapse with random action bytes after a marker (no crash, no false collapse).
- Cosmonarchy maps: markers and carriers are not read as mod commands. The CRIG reader already skips Comments that
  are disabled or have no text (`src/mods/cmbw.cpp`, the checks `a.type != 47 || !a.text || (a.flags & 2)`); a test
  keeps it so.

UI tests: the snapshot harness for the block pop-out, the variable section, the preview card, the error marks
(100 % and 200 %, dark and light, UX-34), and an E2E test that builds the section 6 example with posted messages.

In-game checks (StarCraft with AutoHotkey, only for these; project rule):

1. The carrier and marker checks G1 to G5 of section 11.8 (1.16.1 and Remastered).
2. Split over 64: one player; All Players; a force; preserved and not preserved; with a Wait in part 1 and in part 2
   (the leak case in 3.4, for both the switch link and the death counter link).
3. A trigger repeat of 100 copies runs in the expected order.
4. Renamed unused units (UNIx) do not change the game for the other units.
5. Other editors: the checks E1 to E9 of section 11.8.

## 8. Phased plan

Phase 0 (format, no UI): write the version 2 format and the rules into `docs/spec/triggers.md` for all phases
(trigger repeat, blocks with index, expressions, variables, tables, link counter, carriers and markers of section
11). Run the in-game and other-editor checks 1, 2 and 5. Replace the switch link with the death counter link. Remove
the format 1 frames (B, D, template, E).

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
- Text-form trigger editors (Chkdraft's text triggers, TrigEditPlus, probably SCMDraft's TrigEdit) write every
  trigger again from its text. Then the carriers' payload and the markers are lost (the triggers stay and play).
  TrigEditPlus drops triggers that no player owns (section 11.3).
- STR size: loops over texts can reach the 64 KB limit on maps without STRx. The program uses no STR space.
- Hidden cost: 100 copies of a trigger is 240 KB of TRIG and more trigger work for the game in each loop. Show the
  counts; consider a warning over a set number.
- A mapper edits generated triggers in another editor and expects the change to stay. The "changed outside"
  state must make the choice clear, and must never overwrite without Undo.
- Cosmonarchy maps read Comments as commands; the markers must not reach the mod's reader.
- Scope creep into a language. Keep it blocks with expressions; no `if` or `while` in the program (those are EUD or
  runtime work).

## 10. Open questions for the owner

Decided 2026-12-08: the index counts from 1; storage is inside TRIG (section 11); version 1 repeats whole triggers as
well as action blocks.

Still open:

1. Split link: replace the global switch with a "Current Player" death counter (recommended)?
2. May the allocator rename unused unit types (UNIx) and switches (SWNM) to the variable's names?
3. Which unit types are in the variable pool by default, and do players 9 to 12 count?
4. What happens to a group changed in another editor: the commands in 5.7, or something else?
5. Phase 4 (runtime arithmetic, tick to increment): in scope for R23, or a separate roadmap item?
6. Carrier label: may the first carrier's header Comment have a short text ("StarDraft trigger program - do not
   edit") so that a mapper who sees it in another editor does not delete it? This is one map string of a few bytes,
   not storage. Recommend yes. Without it the carriers use no string at all.
7. Text-form editors (TrigEditPlus, Chkdraft text triggers) lose the program (11.3). Is "the triggers stay, the loops
   are lost, StarDraft says so" acceptable? The only way to survive Chkdraft's text form is an action type that the
   game does not have (11.6, option d); not recommended.
8. If check E1 or E8 shows that an editor drops triggers that no player owns: give the carriers an owner the game
   never runs (for example Player 12 only, **UNVERIFIED** that the game never runs it), or accept the loss?

## 11. Storage in the map's triggers (owner decision, 2026-12-08)

The program is stored inside TRIG, in fields that the game does not use. Milestone's proof of concept kept its data in
the number fields of hidden comment triggers; this section makes that exact.

Marks: **[V]** a source says it (cited); **[C]** read in a tool's source code (cited); **[I]** inference;
**UNVERIFIED** where noted. Section 11.8 lists the tests that turn [I] into facts.

### 11.1 TRIG layout

A trigger is 2400 bytes. [V wiki Scenario.chk] Offsets below are as `src/classic_triggers.cpp` reads them (`decode`,
`encode`; byte-exact over the corpus).

Condition (20 bytes, 16 of them at 0):

| Offset | Size | Field | Notes |
| --- | --- | --- | --- |
| 0 | u32 | L location | 1-based. For Deaths with mask "SC": the bit mask (Remastered EUD). [V wiki] |
| 4 | u32 | P player/group | |
| 8 | u32 | A amount | |
| 12 | u16 | U unit | |
| 14 | u8 | C comparison / switch state | |
| 15 | u8 | type | 0 ends the list. |
| 16 | u8 | R resource / score / switch | |
| 17 | u8 | flags | bit 1 (2): disabled. bit 2 (4): always display. bit 3 (8): unit properties used. bit 4 (16): unit type used. Bits 0, 5-7: unknown/unused. [V wiki] |
| 18 | u16 | mask flag | "SC" (0x53 0x43) turns on the bit mask for Deaths (Remastered); else 0. [V wiki] |

Action (32 bytes, 64 of them at 320):

| Offset | Size | Field | Notes |
| --- | --- | --- | --- |
| 0 | u32 | L location | Source (Order, Move unit), destination (Move location). Mask for Set deaths with "SC". [V wiki] |
| 4 | u32 | S text | String id. |
| 8 | u32 | W sound | String id of the WAV. |
| 12 | u32 | T time | Seconds or milliseconds. |
| 16 | u32 | P player | First group. |
| 20 | u32 | N number | Second group, second location, CUWP slot, amount, AI script, switch. |
| 24 | u16 | U unit | Unit, score, resource or alliance type. |
| 26 | u8 | type | 0 ends the list. [V wiki: the game stops at type 0 or at 64] |
| 27 | u8 | M modifier | Count (0: all), state, order, number modifier. |
| 28 | u8 | flags | bit 0: a Wait is running (the game sets and clears it). bit 1 (2): disabled. bit 2 (4): always display. bit 3 (8): unit properties used. bit 4 (16): unit type used. Bits 5-7: unknown/unused. [V wiki; V staredit.net/293114] |
| 29 | u8 | padding | Unused. [V wiki; V staredit.net/293114] |
| 30 | u16 | mask flag | As for conditions. |

Trigger tail (32 bytes at 2368): u32 execution flags, 27 player bytes, 1 byte "current action". [V wiki]

- Execution flags: bit 0 actions running (runtime), bit 1 ignore Defeat and Draw, bit 2 preserve, bit 3 "ignore
  execution" (the editors' "disabled"), bit 4 ignore some actions until the next loop (runtime), bit 5 has paused
  the game (runtime), bit 6 no wait skipping (runtime). Bits 7-31 unknown/unused. [V wiki; V staredit.net/293114]
- Heinermann (staredit.net/293114) writes that the game copies the whole trigger into memory, and the only changes
  it makes are to clear flags 0x08 and 0x01 and to set the current action to 0. If the game really clears 0x08 at
  load, "Turn off" (TRG-19) does not stop a trigger in the game. This conflicts with Chkdraft and TrigEditPlus, which
  call 0x08 "disabled". **UNVERIFIED**; check G4.
- Player bytes: 0 = not run for that group, 1 = run. [V wiki] Index 0-7 players 1-8, 17 all players, 18-21 forces.
  The game makes one copy for each player that the bytes name (staredit.net/328406). A trigger with all 27 bytes 0
  is in no player's list, so the game never runs it. [I; TrigEditPlus stores data in such triggers, 11.3]
- The 28th byte (current action) is runtime state; the game sets it to 0. [V staredit.net/293114] Not usable.

### 11.2 The bytes that each type does not use

Letters as in 11.1. Sources: StarDraft's tables (`makeConditions`, `makeActions` in `src/classic_triggers.cpp`,
checked on the corpus) and Chkdraft's argument tables (`classicArguments` in `src/mapping_core/chk.cpp`) [C]; they
agree. That the game does not read a field that the type does not use is [I] (no disassembly was read).

Conditions (fields L P A U C R):

| Type | Uses | Does not use |
| --- | --- | --- |
| 1 Countdown timer, 12 Elapsed time | C A | L P U R |
| 2 Command, 5 Kill | P C A U | L R |
| 3 Bring | P C A U L | R |
| 4 Accumulate | P C A R | L U |
| 6, 8, 16, 18 (most/least, kills) | U | L P A C R |
| 7, 17 (command most/least at) | U L | P A C R |
| 9, 19 (score), 10, 20 (resources) | R | L P A U C |
| 11 Switch | R C | L P A U |
| 13 Mission briefing, 22 Always, 23 Never | nothing | L P A U C R |
| 14 Opponents | P C A | L U R |
| 15 Deaths | P C A U (L with mask "SC") | R (L without the mask) |
| 21 Score | P R C A | L U |

Actions (fields L S W T P N U M):

| Type | Uses | Does not use |
| --- | --- | --- |
| 1-3, 5, 6, 30, 31, 54-56, 58, 59 (no values) | nothing | all eight |
| 4 Wait | T | L S W P N U M |
| 7 Transmission | U L W M N S, T (sound length, written by StarEdit [I]) | P |
| 8 Play WAV | W, T (sound length [I]) | L S P N U M |
| 9 Display text, 12 Objectives, 41 Next scenario | S | L W T P N U M |
| 10 Center view, 28 Minimap ping | L | S W T P N U M |
| 11 Create unit with properties | M U L P N | S W T |
| 13 Set switch | M N | L S W T P U |
| 14 Set countdown timer | M T | L S W P N U |
| 15 Run AI script | N | L S W T P U M |
| 16 Run AI script at location | N L | S W T P U M |
| 17, 19, 20, 21 Leader board | U S | L W T P N M |
| 18 Leader board at location | U L S | W T P N M |
| 22, 24 Kill, Remove | U P | L S W T N M |
| 23, 25 Kill, Remove at location | M U P L | S W T N |
| 26, 27 Set resources, Set score | P M N U | L S W T |
| 29 Talking portrait | U T | L S W P N M |
| 32 Leader board computer players | M | L S W T P N U |
| 33, 35, 36, 37 Leader board goal | N U S | L W T P M |
| 34 Leader board goal at location | N U L S | W T P M |
| 38 Move location | N U P L | S W T M |
| 39 Move unit, 46 Order, 48 Give, 49-51 Modify HP, energy, shields | M U P L N | S W T |
| 40 Greed | N | L S W T P U M |
| 42, 43 Doodad state, Invincibility; 44 Create unit | M U P L | S W T N |
| 45 Set deaths | U P M N (L with mask "SC") | S W T (L without the mask) |
| 47 Comment | S | L W T P N U M |
| 52 Modify resource amount | M P L N | S W T U |
| 53 Modify hangar count | N M U L P | S W T |
| 57 Set alliance status | P U | L S W T N M |

Always unused in every type: the action padding byte [V]; condition flag bits 0 and 5-7, action flag bits 5-7 [V
"unknown/unused"]; execution flag bits 7-31 [V "unknown/unused"]. The mask flag is unused except for Deaths and Set
deaths, but Remastered gives the value "SC" a meaning, so StarDraft never writes data there.

### 11.3 What other editors keep

Two kinds of editors: those that keep a trigger's 2400 bytes and change single fields (GUI editors), and those that
write every trigger again from a text form (text editors). Text editors lose every field that their text does not
show.

| Editor | Keeps unused fields? | Keeps triggers that no player owns? | Evidence |
| --- | --- | --- | --- |
| StarDraft | Yes, byte-exact | Yes | [C] `decode`/`encode`, corpus test |
| SCMDraft 2 (GUI) | Probably, for triggers not edited | Probably | [I] TrigEditPlus, a SCMDraft plugin, replaces SCMDraft's raw TRIG chunk (`Triggers->ChunkData`) and writes its own data triggers with no owner; SCMDraft saves them. Not tested. |
| SCMDraft 2 TrigEdit (text) | **UNVERIFIED**; probably no | **UNVERIFIED** | closed source |
| TrigEditPlus (SCMDraft plugin, Lua text) | No. Each trigger starts as zeros; Comment is written as `Action(0, text, 0, 0, 0, 0, 0, 47, 0, 4)`. Only types over 57 keep all fields (`Action(...)`), but not padding and mask. | No: a trigger with no owner is dropped, except its own data triggers (magic `D8 58 0A 9B` or `4A 8D 97 10`). | [C] TriggerDecode.cpp, SpecialDataDec.cpp, TriggerEncode.cpp, stockact.lua |
| Chkdraft (GUI) | Probably | Probably | [I] it keeps `Chk::Trigger` as raw bytes. [C] Its location and string clean-ups look only at the fields that the type uses (`actionUsesLocationArg`, `actionUsesStringArg`), so they do not touch a Comment's unused fields. |
| Chkdraft text triggers | No. A known type keeps only its arguments; flags become the type's default (plus disabled). Unknown types (over 59) keep all 32 bytes ("Custom"). | Yes (an empty player list; byte values other than 0 and 1 are kept) | [C] text_trig_generator.cpp, text_trig_compiler.cpp |
| StarEdit (Blizzard) | **UNVERIFIED** | **UNVERIFIED** | closed source |
| EUD Editor 3 | **UNVERIFIED** | **UNVERIFIED** | not read |

Prior art: TrigEditPlus already stores data inside TRIG. Its "special data" trigger has all 28 tail bytes 0, condition
0 and action 0 of type 0, and 2320 bytes of data after them (a magic, then text). It uses this for TEPComment and for
`inline_eudplib` code that euddraft reads. [C SpecialDataDec.cpp]

Result: the program survives GUI editors and the game. It is lost in text editors. When it is lost, the markers are
lost too (they are Comments), so the generated triggers are plain triggers that play as before. StarDraft must find
this and say so; it must never crash or guess.

### 11.4 Choice of carrier

The options:

- (a) Data in the unused fields of disabled actions of any type. Other types have fewer unused fields than Comment,
  and editors clean up their used fields (locations, strings). No gain. Rejected.
- (b) Data in the unused fields of disabled Comment actions. Comment uses only S [C, V]; a Comment does nothing in the
  game, even if someone turns it on [I; check G2]. Chosen.
- (c) Disabled actions with every field used. The wiki says the game skips disabled actions [V], but S, W and L would
  hold data: editors that renumber strings or locations would change the data, and the game may read sound fields at
  load to load the WAVs [I, **UNVERIFIED**]. Rejected.
- (d) Variants: an action type that the game does not have (Chkdraft's text form keeps it whole), or TrigEditPlus's
  layout (data after a type-0 entry, 2320 bytes per trigger). The first is a crash risk if the game ever runs it;
  the second shows as random conditions in Chkdraft (its text generator skips type-0 entries and prints the rest
  [C]). Rejected.

Fields that carry data in (b): T, P, N (4 bytes each), U (2), M (1), padding (1) = **16 bytes per action**. Not used:
S (string clean-ups; holds the optional label in the header only), W (sound loading and string clean-ups), L
(location clean-ups), type, flags, mask. L and W of a Comment may prove safe after checks E2 and E6; a later format
version can add them (24 bytes per action).

Capacity: action 0 is the header, actions 1 to 63 carry 63 x 16 = **1008 bytes per carrier**. Conditions carry no
data (the carrier has one Never condition and nothing else).

### 11.5 Byte format (storage format 2)

All numbers little-endian. Magic values are four ASCII bytes read as u32.

Carrier trigger:

- Players: all 27 bytes 0. Current action: 0.
- Execution flags: 0x08 (disabled in the editors' sense; the game may clear it, 11.1).
- Condition 0: type 23 (Never), flags 0, all fields 0. Conditions 1-15: all 0.
- Action 0, the header: type 47, flags 0x02, L = 0, W = 0, mask = 0, S = the label string id or 0 (question 6),
  T = magic "SDP2", P = payload length in bytes (all carriers together), N = CRC-32 (zlib) of the whole payload,
  U = this carrier's number (1, 2, 3, ...), M = format version (2), padding = encoding (1: deflate; 0: none).
- Actions 1 to k: type 47, flags 0x02, S = 0, W = 0, L = 0, mask = 0; the chunk's bytes in the order T, P, N, U, M,
  padding (16 bytes per action). The last action of the last carrier is padded with zeros. Actions after k: all 0.
- Carrier j holds payload bytes from (j - 1) x 1008 to j x 1008. The count of carriers is ceil(length / 1008).

Payload: the program as UTF-8 JSON (one object with `"format": 2`, the groups with their ids, loops, rows and
expressions, the variables with their pinned slots, the tables), deflated with zlib (StarDraft has StormLib's zlib).

Marker in each generated trigger (each part):

- The last action of the trigger: type 47, flags 0x02, S = 0, W = 0, L = 0, mask = 0.
- T = magic "SDG2", P = CRC-32 of the trigger (below), N = group id (low 16 bits) and copy number from 1 (high 16
  bits), U = part number from 1, M = format version (2), padding = 0.
- The CRC-32 is over the 2400 bytes with these changes: the marker's P is 0; the execution flags keep only 0x04 and
  0x08; the current action byte is 0; action flag bit 0 is 0; each S or W field that the type uses holds the CRC-32 of
  the string's bytes (0 for no string). So a string renumbering in another editor is not a change.

How StarDraft finds them: a carrier is a trigger with no player, condition 0 Never, and an action 0 that is a
disabled Comment with T = "SDP2". It may be anywhere in TRIG. StarDraft sorts carriers by U, needs 1 to n each once,
the same P, N and M in each, joins and cuts the chunks to the length, checks the CRC, and inflates. Two programs
(two different CRCs) or a gap: "the trigger program is damaged"; the carriers stay unchanged.

How the list hides them: the working copy keeps the carriers out of the trigger list (as it keeps a block's frame
out now). They do not count in the list's counts or the player filter. On Apply, StarDraft writes the carriers at the
end of TRIG, in number order. When the program did not change, the carriers keep their bytes and places, so a read and
write without a change gives the same TRIG (the existing rule).

Effect on limits: no trigger count limit is documented [V wiki]. Each carrier adds 2400 bytes to TRIG and one trigger
in other editors' lists (where they show triggers with no owner). The game puts no carrier in a player's list, so the
game does no work for it [I]. Each generated trigger loses one action slot to its marker (as today).

### 11.6 Safety in the game

Four guards, each enough alone if its fact holds:

1. No player owns a carrier: the game never copies it into a player's list [I; TrigEditPlus prior art]. Check G1.
2. Condition 0 is Never: if another editor gives it a player, the actions still never run [V Never is never true].
3. Every carrier action and every marker is disabled (flag 0x02): the game skips them [V wiki]. Check G2.
4. Every carrier action and every marker is a Comment: if all else fails, a Comment does nothing [I]. Check G2.

The trigger's flag 0x08 is not a guard (the game may clear it). No data goes into the mask flag, so Remastered's "SC"
masks cannot turn on. No sound or location field holds data.

If another editor turns a carrier on (adds a player, removes Never, turns on the Comments): the Comments still do
nothing. The CRC of the payload does not cover the flags, so the program still reads. StarDraft writes the carrier
back in its own form on the next Apply that changes the program.

Changes outside StarDraft: the marker's CRC finds a changed generated trigger; the group id, copy and part numbers
find a moved or deleted one; the payload CRC finds a damaged program (11.5, 5.7).

### 11.7 Spec rules to add (docs/spec/triggers.md)

Replace TRG-26 to TRG-29 with rules for: the carrier layout, the marker layout and its CRC, "a read and write without
a change gives the same TRIG", "a damaged or newer program is never overwritten", "the list hides carriers", "markers
are not trigger titles" (TRG-10 and TRG-11 skip a disabled Comment with T = "SDG2"), and the CRIG reader skipping
markers and carriers (TRG-17).

### 11.8 Checks to run

Game (1.16.1 and Remastered; StarCraft with AutoHotkey, project rule). Map: Player 1 human; trigger X "Player 1,
Always: Display text 'tick', Wait 2000, Preserve".

- G1: Add 3 carriers (a test build writes them). Play 60 seconds. Expect: no crash, no error, "tick" each 2 seconds.
- G2: A carrier owned by Player 1 with the Never condition disabled and every Comment enabled. Play 60 seconds.
  Expect: as G1. Then a trigger "Player 1, Always: Display 'A'; marker; Display 'B'": both texts show once.
- G3: A generated trigger with its marker as the last action, and one with the marker first, Preserve, a Wait: same
  behavior as without the marker.
- G4: Trigger "Player 1, Always: Display 'off'" with execution flag 0x08. Does 'off' show? (Tests the claim in 11.1
  and TRG-19.)
- G5: Remastered loads the map in a lobby and in single player with no warning; a saved replay plays back.

Editors. For each: open the G1 map with 3 carriers and 5 generated triggers, do the step, save, then compare TRIG
bytes with StarDraft's test tool and open the map in StarDraft.

- E1 SCMDraft 2: open and save, no edit. Expect: TRIG the same.
- E2 SCMDraft 2: change one number in a plain trigger; delete an unused location; run its string clean-up if it has
  one. Expect: carriers and markers the same.
- E3 SCMDraft 2 TrigEdit: open the text, Compile/OK. Record what is lost.
- E4 TrigEditPlus: open and save. Expected from the source: carriers dropped, markers zeroed. Confirm.
- E5 Chkdraft: open and save, no edit. Expect: TRIG the same.
- E6 Chkdraft: as E2 (location delete, string compression).
- E7 Chkdraft text triggers: compile. Expected from the source: payload and markers zeroed. Confirm.
- E8 StarEdit (1.16.1): open, look at the trigger list, save. Record what is lost.
- E9 EUD Editor 3: open, save, compile. Record what is lost.

After each: StarDraft shows the groups, or "changed outside", or "source lost", with no crash and no change to the
map bytes on save unless the mapper acts.

## 12. Sources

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
- Trigger memory, runtime flag changes, padding unused (Heinermann): https://staredit.net/293114/
- Chkdraft argument tables and type-aware clean-ups:
  https://github.com/TheNitesWhoSay/Chkdraft/blob/master/src/mapping_core/chk.cpp ,
  https://github.com/TheNitesWhoSay/Chkdraft/blob/master/src/mapping_core/chk.h
- Chkdraft text triggers (rebuild, default flags, Custom form):
  https://github.com/TheNitesWhoSay/Chkdraft/blob/master/src/mapping_core/text_trig_generator.cpp ,
  https://github.com/TheNitesWhoSay/Chkdraft/blob/master/src/mapping_core/text_trig_compiler.cpp
- TrigEditPlus (drops ownerless triggers, special data triggers, Comment encoding):
  https://github.com/phu54321/TrigEditPlus/blob/master/TrigEditPlus/Editor/Decoder/TriggerDecode.cpp ,
  https://github.com/phu54321/TrigEditPlus/blob/master/TrigEditPlus/Editor/Decoder/SpecialDataDec.cpp ,
  https://github.com/phu54321/TrigEditPlus/blob/master/TrigEditPlus/Editor/Decoder/TriggerDecodeAction.cpp ,
  https://github.com/phu54321/TrigEditPlus/blob/master/TrigEditPlus/Editor/Encoder/TriggerEncode.cpp ,
  https://github.com/phu54321/TrigEditPlus/blob/master/TrigEditPlus/Editor/Lua/basescript/stockact.lua
- Remastered "SC" mask on Deaths and Set deaths: https://wiki.staredit.net/wiki/Scenario.chk ,
  https://havonz.github.io/SCRMapDocs/What-is-EUD
