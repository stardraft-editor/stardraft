# Campaign outcomes (design)

Names: the program calls a decision a **scenario outcome**, and its outcomes A, B, ... **values** (2026-12-26). This page,
the code, `campaign.json` and the CLI keep `decision` and `outcome`, so that campaigns made before still open.

Status: built. The campaign file (folders, decisions), the build (`src/campaign_build.cpp`), the CLI (`campaign-build`),
the outcome rows and their lists on the Classic triggers page, the Campaign window (decisions, Rename, Build one, Build
campaign), the targets and the checks (docs/spec/projects.md PRJ-87 to PRJ-122). Tested by `campaign_test`, and played in
psi, a program that runs the game logic of StarCraft 1.17 (see "Outcomes set during play"). Not tested in the real game
yet: the folder rule ("Open questions"). Roadmap R25. The sections after "Outcomes set during play" are the first design;
where they differ, this section and the spec win.

## Outcomes set during play

The game does not keep a counter from one map to the next, so each copy sets it again. The mapper works with the counter
as with any variable:

1. In the map that sets the decision, any trigger sets the outcome: "Set the scenario outcome Weapon to Nuke" (Set deaths, set
   to 2). It can change later; the last value counts.
2. One trigger ends the map: "Go to Mission 2 with the values that the triggers set" (Set next scenario, text
   "Mission 2.scx") and Victory.
3. The build makes one trigger for each outcome from that trigger, in the same place. Each has one more condition on the
   counter: the first outcome "at most 1" (so a value that was never set is outcome A), the last "at least n", the others
   "exactly". Their texts are "Mission 2_A.scx", "Mission 2_B.scx". When the same trigger sets the counter itself, the
   outcome is known and one trigger is enough. With two decisions, the triggers are the combinations.
4. Each copy's first trigger sets the counters, so the conditions "The scenario outcome Weapon is Nuke" read them in every map
   after it, for every player.

A trigger with a condition on the counter (exactly 2) makes triggers only for the values that the condition lets in
(`campaignValuesIn`), so a branch ("when Weapon is Nuke, go to Mission 3b") makes only the copies of its values.

**The flow** (`campaignFlow`, campaign_build.h) uses the same plan as the build, from the saved files and without the
game's files: the ways between the maps and between the copies, with their values. The Campaign window's chart and the CLI's
`campaign` show it. **Links and new maps** (campaign_maps.h): `linkCampaignMap` writes the triggers of a branch,
`newCampaignMap` and `copyCampaignParts` make a map and copy settings.

A text with letters ("Mission 2_B.scx") still selects one copy. The build makes only the copies that a map before them can
go to.

**Played in psi (2026-12-26):** three maps, Weapon (2 outcomes, set in map 1) and Ally (3 outcomes, set in map 2), for both
targets. For each of the 12 combinations of set and unset values, the triggers set the values during play, the map ended
in a victory, the next map name in the game's memory was the correct copy, and the triggers of that copy, also a computer
player's, read the correct outcomes. The script loaded each next map by the name that the game gave: psi does not go on
to the next map itself.

## The goal

A decision in one map of a campaign changes the next map. Brood War did this by hand: the Battlecruiser-or-Nuke
choice and the Enslavers campaign are two copies of one map. StarDraft makes the copies. The mapper edits one source
map; the build writes one static map for each outcome. The game sees only normal maps.

First version: basic outcomes ("A, B or C happened").

## What was in the code before

| Part | Where | What it does |
|---|---|---|
| Campaign | `include/stardraft/campaign.h`, `src/campaign.cpp` | `campaign.json`: a name and an ordered list of map paths. No outcomes, no build. |
| Campaign window | `apps/editor/core/views_campaign.inc` | Lists the maps; add, move, take out, open, copy data or terrain. |
| CLI | `apps/cli/tools.inc` | `campaign-new`, `campaign`, `campaign-apply` (add_map, set_name). |
| Classic triggers | `include/stardraft/classic_triggers.h`, `src/classic_triggers.cpp` | `readClassicTriggers(chk)` / `writeClassicTriggers(chk, t)`: TRIG as `ClassicTrigger` (16 conditions, 64 actions, 27 player groups). Every byte round-trips. |
| Trigger page | `apps/editor/core/views_classic_page.inc` and `views_classic_*.inc` | Edits the rows; pickers by `ClassicKind`. |
| Set next scenario | action type 41, one field: `text` (a STR string id) | `classicStringId(strings, text)` gets or adds the string. |
| Set score / Score | action 27 (`unit` = score type, Custom is 7), condition type 21 | One custom score for each player. |
| Death counters | condition 15 (Deaths), action 45 (Set deaths) | A number for each unit type and player. Mappers use the deaths of an unused unit as a variable. |
| Map files | `include/stardraft/map_file.h` | `readMapFiles`, `writeMap(dst, chk, files)`. |
| Export | `Editor::exportFlattened` (`views_layers.inc`) | Writes the map with layers flattened. |
| Project build | `src/project_build.cpp` | EUD projects only (euddraft). Not for classic maps. |

What the game does with Set next scenario: it works only in single player. A Victory loads the map that the string
names. The string is the file name with `.scx` ("Mission 2_A.scx"). EUD maps break Set next scenario, so outcomes are
for classic maps only. Not known yet: which folder the game looks in (see "Open questions").

## The mapper's model

### Option 1: Custom score (the proposal)

- Map 1: "Set score: set custom score to 1", then "Set next scenario" with the name of map 2.
- Map 2: "Elapsed time is at least 0 seconds, and custom score is exactly 1" runs the outcome 1 actions.
- The build copies map 2 one time for each outcome, adds a first trigger that sets the custom score, and points the
  Set next scenario of map 1 at the correct copy.

Good: plain game rows; any editor shows them; no new storage.

Problems:

- The custom score does not go to the next map. In map 1 it has no effect; the build reads it as a marker. The rows
  look like a carry-over that the game does not do.
- The custom score belongs to one player. A computer player's triggers read the computer's score (0). With two
  human-side players, each needs the score.
- The custom score shows on the score screen and in leader boards. Many maps use it for points already.
- The outcome is a bare number. The mapper keeps the numbers the same in two maps by hand.

### Option 2: named outcomes (recommended)

The campaign holds **decisions**. Each decision has a name and 2 to 8 **outcomes**, and one map that sets it.

```json
"decisions": [
  {"id": "weapon", "name": "Weapon", "map": "Mission 1.scx", "outcomes": ["Battlecruiser", "Nuke"],
   "counter": {"unit": 181, "player": 8}}
]
```

The mapper uses two rows. Both are plain game rows in the file, so every editor reads them and the map plays as it is:

| The mapper sees | The file has |
|---|---|
| Action "Next map: Mission 2, outcome Nuke" | Set next scenario, text "Mission 2_B.scx" (the variant's file name) |
| Condition "Outcome of Weapon is Nuke" | Deaths: Player 8 has exactly 2 deaths of the decision's unit |

**The counter.** Each decision has one death counter: an unused unit type and a player. Its value is the outcome's
number: 1 for A, 2 for B, ...; 0 is "no outcome". One counter holds all outcomes of a decision. When the mapper adds a
decision, the Campaign window gives it Cantina, or else one of the game's unused unit types, with Player 8: the first
of these that no other decision has and no map of the campaign uses (no placed unit, no trigger row):

| Id | Name (stat_txt.tbl) |
|---|---|
| 181 | Cantina |
| 91 | Unused |
| 119 | Unused Terran Bldg |
| 121 | Unused Terran Bldg |
| 145 | Unused Zerg Bldg |
| 153 | Unused Zerg Bldg 5 |
| 158 | Protoss Unused |
| 161 | Protoss Unused |

Eight decisions fit with these defaults. The mapper can change the unit and the player.

Why a death counter and not the custom score: the condition names one player (Player 8), not the current player, so
every player's triggers read the same value, also the computer players'. It does not show on the score screen.

The editor knows these rows by their values: a Set next scenario text that is a variant name of the campaign, and a
Deaths condition on a decision's unit and player. Nothing new goes into the TRIG bytes.

**Recommendation: Option 2.** It keeps the proposal's mechanism (copies, a first trigger, a pointer), but the values
have names, every player reads them, and the custom score stays free for the map.

## The campaign folder

The mapper sets up the folder when they make the campaign (New campaign). It has two folders:

| Folder | Default value | What is in it |
|---|---|---|
| Source maps | `<campaign folder>/source` | The maps that the mapper edits. One file for each map of the campaign. |
| Output maps | `<campaign folder>/output` | The maps that the build writes: each map, and the variants. The build deletes nothing else. |

The mapper can select another output folder, for example a folder in StarCraft's Maps folder. Then the built maps are
ready to play with no copy.

```json
"source": "source",
"output": "output",
```

Both paths are relative to the campaign folder when they are inside it, as the maps are now. The list of maps holds
only maps in the source folder: "Add a map…" copies a map from another folder into it.

## What the build makes

Command: Campaign window > Build the campaign (CLI: `campaign-build <folder>`). The build reads the source maps and
writes all maps into the output folder (see "The campaign folder").

For each map of the campaign:

1. **The variants.** The map reads some decisions (it has "Outcome of ..." conditions, or a later map reads them and
   they must pass through it; see "Chained missions"). The build makes one file for each combination of their
   outcomes. A map that reads no decision gets one file with its own name.
2. **The names.** `<map name>_X.scx`, where X is the letter of the outcome (A for the first outcome of the decision,
   B for the second, ...). With more decisions, one `_X` for each, in the order of the decisions in `campaign.json`:
   `Mission 2_B.scx`, `Mission 3_B_A.scx`. Set next scenario gets this file name.
3. **The first trigger.** The build adds one trigger at the top of the list: players "All players", condition
   "Always", actions "Set deaths: set the deaths of the decision's unit for Player 8 to 2" (one for each decision
   of the variant), no Preserve trigger.
   The triggers of Player 1 run first in each trigger cycle, and this trigger is first in each player's list, so the
   counter has its value before any other trigger reads it.
4. **Set next scenario.** In a variant, each Set next scenario that names a campaign map gets the name of the correct
   variant: the outcomes that the variant carries plus the outcome that the row sets. Example: in `Mission 2_B.scx`,
   "Next map: Mission 3, outcome Raynor" becomes "Mission 3_B_A.scx".
5. The other archive files (sounds, ...) go into each variant as they are (`writeMap`). Layers are flattened as in
   Export map.

The source maps do not change.

## Chained missions and several carried values

A map **carries** a decision when the decision is set before it and this map or a later map reads it. The variants of
a map are all combinations of the outcomes of the decisions that it carries.

Example: Weapon (2 outcomes) is set in map 1. Ally (3 outcomes) is set in map 2. Map 3 reads Ally. Map 4 reads Weapon.

| Map | Carries | Variants |
|---|---|---|
| Map 1 | — | 1 |
| Map 2 | Weapon (map 4 reads it) | 2 |
| Map 3 | Weapon, Ally | 6 |
| Map 4 | Weapon | 2 |

The build makes only the variants that a Set next scenario of a variant before it names (reachable variants).

**Limit:** at most 8 variants for one map. Above the limit, the build stops with a checker message: "Mission 3 needs
12 variants. A map has at most 8. Read fewer decisions in this map or the maps after it".

## Edge cases

- **Computer players.** The counter is on one player (Player 8), so a computer player's trigger reads the outcome too ("Outcome of Weapon
  is Nuke" for Player 7 gives the computer more Siege Tanks). The first trigger is for All players, so it runs if
  Player 1 has no triggers.
- **An outcome that is never set.** No row of the map that sets the decision names it. The build makes no variant for
  it. Checker warning: "No map goes to outcome "Nuke" of "Weapon"".
- **An outcome that is set two times.** Two Set next scenario rows run before the Victory: the game keeps the last
  string, so the last row wins. The build cannot know the order. Checker warning when two triggers that end in
  Victory set different outcomes for one decision, without a condition that keeps them apart. Advice in the block
  doc: put the "Next map" row in the same trigger as Victory.
- **A map with no Set next scenario.** The last map of the campaign: correct. Another map: the game goes back to the
  menu after the Victory. Checker warning: "Mission 2 has no Next map. The campaign stops after it". A map that sets
  a decision but has no "Next map" row for one of the outcomes gets: "Mission 1 sets no outcome of "Weapon"".
- **A rename.** The Set next scenario text holds the variant's name. When the mapper renames a map or an outcome in
  the Campaign window, the window changes the rows in all campaign maps (one undo step for each open map; the closed
  maps are saved). The build reports a "Next map" that names no variant: "Next map "Mission 2_C.scx" is not a map of
  the campaign".
- **Multiplayer.** Set next scenario does nothing there. The Campaign window says that a campaign is for single
  player.
- **The counter in use.** The build checks that no map of the campaign uses the counter's unit for another thing (a
  placed unit, a Create unit, a Set deaths that is not an outcome row). Checker error: "Weapon uses the deaths of
  <unit>, but Mission 2 also uses this unit. Select another unit for the decision".

## Testing

- **One variant.** In the Campaign window, select a map, then Build the variant… and select the outcomes. The build
  writes only that file into the output folder. Play it from StarCraft's Single player > Custom game with Use map settings.
- **The source map.** The source map plays as it is: the counter is 0, so it plays as "no outcome". To try an outcome
  in the source map, the mapper adds a trigger "Always: set the deaths of <unit> for Player 8 to 2" for a test (the variant build does
  the same).
- **The whole chain.** Build the campaign, play map 1 from the output folder (in StarCraft's Maps folder, or copied
  there).
- **Tests.** `tools/tests/`: a campaign of three small maps; check the variant files, their first trigger, and each
  Set next scenario text. No game needed.

## UI sketch

Dialog "New campaign": labels "Name", "Folder", "Source maps", "Output maps" (each folder with "Browse…"). The
cue banners show the default values ("source", "output"). Buttons "Make", "Cancel".

Campaign window (`views_campaign.inc`): the two folders at the top (links that open them), a new section under the map
list:

```
Decisions                                  [Add a decision…]
  Weapon      Mission 1    Battlecruiser, Nuke
  Ally        Mission 2    Raynor, Fenix, Kerrigan
                                           [Edit…] [Remove]

[Build the variant…]  [Build the campaign]
```

- Dialog "Add a decision": labels "Name", "Map", "Outcomes" (a list: "Add an outcome", "Remove"). Buttons "Add",
  "Cancel".
- Trigger page, new action in the Game category: title "Next map", sentence "Go to {map} with outcome {outcome} after
  the victory". Pickers: the campaign maps; the outcomes of the decision that this map sets.
- New condition: title "Outcome", sentence "The outcome of {decision} is {outcome}". The pickers show the decisions
  set before this map.
- Outside a campaign, these rows show as the game rows ("Set the next map", "Deaths").
- Status: "Built 9 maps of the campaign". Progress: "Building the campaign…".
- Errors: "Could not build the campaign. <cause>".
- Tooltip of Build the campaign: "Make one map for each outcome in the output folder".

Run `python -I tools/ui_text_lint.py` on the new texts.

## The first version

The smallest version that works: **one decision, set in one map, read by the next map only.** No chains, no
rename tool, no reachability: 2 to 8 variants of one map. The checker has only "no Next map" and "outcome never
set".

Implementation plan (in this order):

1. **Find the folder rule** (open question 1). Make two test maps, play them in StarCraft, record the result in
   this doc.
2. `include/stardraft/campaign.h`, `src/campaign.cpp`: add `source` and `output` folders and `Decision {id, name,
   map, outcomes, counter}` to `Campaign`; `create` makes the two folders;
   `campaign.json` version 2 (no migration needed now). Helpers: `variantName(map, outcomes)`, `outcomeValue(decision,
   outcome)` (1 for A).
3. New `include/stardraft/campaign_build.h`, `src/campaign_build.cpp`: `buildCampaign(const Campaign&, out folder,
   report)` and `buildVariant(...)`. For each file: `readMapFiles`, `Chk`, `readClassicTriggers`; insert the first trigger
   (`ClassicTrigger::make()`, Set deaths rows), rewrite the Set next scenario strings
   (`classicStringId`), `writeClassicTriggers`, `writeMap`. Layers: the flattened chk, as `Editor::exportFlattened`.
4. `apps/cli/tools.inc`: `campaign-new` takes `--source` and `--output`; `campaign-apply` ops `add_decision`,
   `remove_decision`, `set_output`; new `campaign-build <folder>
   [--map M --outcome O]`. E2E tests drive this first.
5. `tools/tests/`: a campaign test (three maps from `new_map`), checks of item 3's output.
6. `src/classic_triggers.cpp` and `views_classic_value.inc`: show the two row kinds by name in a campaign map
   ("Next map", "Outcome") and their pickers. `src/data/trigger_blocks.inc`: block docs.
7. `apps/editor/core/views_campaign.inc`: the New campaign dialog with the two folders, the Decisions section, the
   decision dialog, the two build buttons.
8. `apps/editor/core/menu_model.inc`, `views_start.inc`: show File > Campaign and the Campaign project card (when the
   rest of R25 is ready; the user decides).

Then: chains and several decisions (carry sets, the limit), the rename tool, the checker warnings, the reachable
variants.

## Decisions (the user, 2026-11-23)

1. **Set next scenario text:** the file name with `.scx`.
2. **Custom score:** no special form. The game's Score condition and Set score action already do it; a mapper who
   wants it uses them.
3. **Variant names:** the map name plus `_X` (the outcome's letter): `Mission 2_B.scx`.
4. **Limit:** 8 variants for one map.
5. **Classic maps only.** EUD maps break Set next scenario.
6. **Storage:** a death counter of an unused unit, one for each decision (not switches, which are only on or off).
   The default unit is Cantina, then the game's unused unit types.
7. **Folders:** the mapper sets up the campaign folder, with a source maps folder and an output maps folder.

## Open questions

1. **The folder.** Does the game look for the next map in the folder of the current map, or in the Maps folder? If it
   is the Maps folder, the output folder must be the Maps folder itself, not a folder in it. To find with a test in the game (item 1 of the plan).
