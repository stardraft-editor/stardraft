# Research: the Pathing problems overlay (1.0)

Status: research, 2026-12-08; Phase 1 is built (section 9), and Phase 3 (2026-12-29: `src/pathing_fix.cpp`, OBJ-140, OBJ-141). Phase 0 is not done (section 10). Nothing here is tested in a game. "Verified" means: seen in this
repository's code, measured with this repository's library, or read on a primary page. "Unverified" means: a forum
report, a search-result summary, a third-party reimplementation, or a conclusion of this report.

Goal: a new overlay, **Pathing problems**, in View > Overlays and in the Overlays card. It shows:

- (a) **vortex spots**: places where ground units get stuck or stacked and pull other units in, mostly on ramps;
- (b) **the pathing nodes** (the game's region centers) and **the regions**, each with its problems.

The owner decided that it is an overlay. This report says what the game does (rules only, TRD-12), which checks are
possible, how the overlay looks and acts, what it costs, how to test it, and a phased plan.

## Summary

1. **The cause (from the feedback, unverified in a game).** A unit that is in collision ("decolliding") moves toward the
   nearest pathing node over walkable ground. When its collision box does not fit at that node, it never gets out of
   collision, so it loops there. Other units that come near it collide with it and start the same loop. This is the
   "vortex". DarkenedFantasies gave this rule. Any unwalkable minitile near a node can cause it, so there is no exact
   test. A test per unit box at each node is the best approximation (DarkenedFantasies, iDoodler).
2. **The test is cheap and the data is there.** StarDraft already makes the game's regions (`computePathingRegions`)
   with their centers, and units.dat gives each unit's collision box. A box test at each node takes microseconds. A
   "fit field" (for each minitile: does the box fit here) takes at most 6 ms on a 256 x 256 map (measured).
3. **Measured on 145 maps** (the game's own maps and the Blizzard ladder maps): about **11% of the walkable nodes do not
   fit an Ultralisk**, and **17% do not fit a Dragoon** (more than the Ultralisk: its box is off center, see below).
   That is too many marks to show all at one weight. The overlay must rank them. Half of the Ultralisk failures are in
   strips where an Ultralisk never fits at all (low risk); the other half are places where an Ultralisk fits within 1
   to 4 minitiles of the node (high risk: units walk there).
4. **The weakest point is the node's exact pixel.** StarDraft takes the middle of a tile of the region's first
   rectangle. Whether the game uses the same pixel after its merges is **not verified**. The box test depends on the
   exact pixel (8 px move the result). Phase 0 of the plan verifies it.
5. **Correction.** "Select the tiles" (into the terrain selection, so that the Variations side bar and the brushes
   work on them) is simple and safe. "Find a fix" (search tile variations that make the blocking minitiles walkable,
   or that move the node, and recompute the regions for each try on the worker thread) is possible: one recompute is
   2 to 14 ms. Each fix is one undo step, with a preview first.

## 1. What the game does (rules only)

### 1.1 Regions from minitiles (verified in this repository)

The steps are in `include/stardraft/pathing_regions.h` and `src/pathing_regions.cpp`. In short:

- Each 8 x 8 minitile is walkable when its VF4 flag says so. The bottom rows under the game's console are not.
- Each 32 x 32 tile gets a kind from its 16 minitiles: walkable when more than 12 are walkable; low, middle or high
  ground by the level of 12 or more minitiles.
- Regions are rectangles of tiles of one kind (at most 8 x 7 tiles, at most 3 : 1), found by a scan in rows, then
  grown by the tiles of their kind beside them.
- Small regions go into their smallest neighbor of the same kind until fewer than 2500 regions are left.
- Neighbors are tiles beside each other; a diagonal counts only where a 16 x 16 unit gets through the corner. The
  regions that reach each other are a group (a "connected area").
- A tile with walkable and unwalkable minitiles is split between two regions.

The steps follow OpenBW's `regions_create` (https://github.com/OpenBW/openbw). Only the rules are taken; the code is
StarDraft's own (TRD-12). Public descriptions:

- BWAPI's Region interface: a region has a center "in pixels", a group ID ("all accessible regions will have the same
  group ID"), neighbors, a "higher ground" flag and a defense priority
  (https://bwapi.github.io/class_b_w_a_p_i_1_1_region_interface.html). Verified on the page.
- BWEM uses a different model (an "altitude" per minitile: the distance to the nearest unwalkable minitile, then areas
  and choke points from it) (https://bwem.sourceforge.net/faq.html). It is not the game's model, but the altitude
  idea is useful for a "how much room is here" view (see 2.4).

### 1.2 Region centers ("nodes")

- The game's long paths go from region to region. A unit walks toward the next regions' centers. BWAPI calls the center
  the region's position (page above). That the game paths over the centers: from OpenBW and from the simulation's
  notes (`docs/dev/SIMULATION.md`, "Paths"); unverified in a game.
- StarDraft's center: `PathingRegion::centerX/centerY`, the middle tile of the region's first rectangle; the overlay
  draws it at `tile * 32 + 16` (`pathing_layer.inc`, `makePathingShapes`). **Unverified:** whether the game moves the
  center after the growth and the merges (for example to the mean of its tiles, or to the nearest tile that is in the
  region). On the 145 maps only 3 centers are on an unwalkable minitile and 2 are in another region, so the center is
  nearly always in its own walkable ground (measured).

### 1.3 Collision and decollision

- Each unit has a collision box in units.dat: left, up, right and down from its center, in pixels. StarDraft reads it
  (`UnitType::sizeLeft/sizeUp/sizeRight/sizeDown`). Values from the game's data (read with this repository's library,
  Remastered install):

  | Unit | Box (L, U, R, D) | Size (px) |
  | --- | --- | --- |
  | Ultralisk | 19, 16, 18, 15 | 38 x 32 |
  | Dragoon, Lurker | 15, 15, 16, 16 | 32 x 32 |
  | Siege Tank, Archon, Reaver, Goliath | 16, 16, 15, 15 | 32 x 32 |
  | SCV, Probe, Drone | 11, 11, 11, 11 | 23 x 23 |
  | Zealot | 11, 5, 11, 13 | 23 x 19 |
  | Hydralisk | 10, 10, 10, 12 | 21 x 23 |
  | Marine | 8, 9, 8, 10 | 17 x 20 |
  | Zergling | 8, 4, 7, 11 | 16 x 16 |

  The box is taken here as the pixels from x - L to x + R, both in it (BWAPI's left/right bounds are so). At a node at
  a tile's middle (x = 32k + 16), a box with R = 16 reaches the next tile's first minitile. So the Dragoon (R = 16, D =
  16) needs 5 x 5 walkable minitiles there, the Siege Tank (R = 15) only 4 x 4, the Ultralisk 6 x 5.
- Units do not walk into each other's boxes; when they overlap anyway, they move apart before they take new orders.
  Source: a search-result summary of https://liquipedia.net/starcraft/Distance (the page itself returned 403);
  unverified.
- "Unit stacking" and the "Vortex Bug": the Speed Demos Archive glitch list says that the vortex bug happens at certain
  spots on certain maps, "usually on or near a ramp", where units overlap and get stuck; it calls it a "ramp vortex"
  (https://kb.speeddemosarchive.com/StarCraft/Game_Mechanics_and_Glitches). Verified on the page.
- A TeamLiquid thread on old and new maps names a ramp vortex on Fighting Spirit and an "ultra vortex" behind a
  natural's geyser on a ladder map (https://tl.net/forum/brood-war/535029-the-problems-with-old-and-new-maps?view=all;
  the page returned 403, so this is from a search-result summary; unverified).
- The game's own pathing was hard to make work and had special cases for diagonal terrain (Code of Honor,
  https://codeofhonor.com/blog/the-starcraft-path-finding-hack; from a search-result summary; unverified).
- The mechanism of the loop (move to the nearest node, the box does not fit, try again) is from DarkenedFantasies in
  the feedback. The decollision rule is not in the simulation: `tools/sim` has no overlap rule ("Not there: the slide
  and the overlap rule", `SIMULATION.md`). So StarDraft cannot reproduce a vortex today. **Unverified:** whether the
  decollision target is the node of the unit's own region or the nearest node of any region, and whether buildings and
  resources count as blocked for the box.

### 1.4 Why ramps (a conclusion; unverified)

Ramp and cliff tiles have walkable minitiles in odd shapes. Their regions are small or thin, so the first rectangle is
small and the center falls near an edge. Units pass ramps often and in groups, so collisions happen there. Both make
a node that does not fit a box more likely to matter on a ramp. In the measurement, only 154 of the 6301 Ultralisk
failures are in a region beside walkable ground of another level. So "beside another level" is not a good ramp test.
A ramp test from the tiles (ramp tile groups in CV5, or the isom ramp rules) is better; see open questions.

## 2. Checks: what is possible and useful

### 2.1 Node fit (the main check)

For each walkable region (not the console's): put the chosen box at the node's pixel; it fails when a minitile under
the box is not walkable. Cost: at most 2500 nodes x at most 30 minitiles. Microseconds.

Measured (scratch prototype on the library, not in the repository; 145 maps: `Maps`, `Maps/BroodWar`, the ladder maps
of a Remastered install; 56259 walkable nodes):

| Box | Nodes where it does not fit |
| --- | --- |
| Zergling | 665 (1.2%) |
| Siege Tank | 3473 (6.2%) |
| Ultralisk | 6301 (11.2%) |
| Dragoon | 9290 (16.5%) |

Per map, the Ultralisk failures go from 5 (Water's Edge) to 259 (Medusa). The Dragoon fails more than the Ultralisk:
its box reaches one pixel further right and down, into the next tile (see 1.3). This is a strong reason to test the
exact pixel in the game first (Phase 0), and a reason to offer "All unit sizes" besides one size.

**Severity.** For each Ultralisk failure, the prototype measured the walk (in minitiles, in the node's own region) to
the nearest place where the box fits:

| Nearest place where it fits | Nodes |
| --- | --- |
| 1 minitile or less | 1312 |
| 2 | 1395 |
| 3 to 4 | 422 |
| 5 to 12 | 140 |
| none within 12 (a strip that the unit never enters) | 3032 |

Proposal: three grades.

- **High:** the box fits within 4 minitiles of the node, in the same region (units of that size walk past the node).
- **Low:** the box fits nowhere near the node (a strip, a ledge): units of that size do not get there by walking. They
  can still be pushed there; this is unverified.
- **Info:** the node fits the chosen box, but not a larger common box (shown only in "All unit sizes").

A further grade from the map's use: a node on the path between start locations and bases (the existing paths of
`analyzePathing`) is more important. This needs no new data.

### 2.2 Node in an odd place

- The node's own minitile is not walkable, or it is in another region (5 cases in 145 maps). Always High.
- The node is covered by a pre-placed building or resource (the walk grid's `kBlocked`, `pathing.h`). The game's
  regions ignore buildings, so this happens under mineral lines and geysers. Show it as its own kind; the grade is an
  open question (does the decollision test count buildings?).

### 2.3 Narrow gaps for the chosen size

The existing check finds gaps where no unit fits (Gap) and passages for small units only (SmallUnitsOnly, 16 and 24 px)
(`src/pathing_check.cpp`). Add: passages that the **chosen box** does not fit through, between two areas that the
regions join. Same method (`covered()` and `meetings()` with the box's own width and height in place of k x k). One
more pass, about 10 to 20 ms on 256 x 256 (from the existing check's time; estimate).

### 2.4 "Room" view (optional)

A fit field for the chosen box (each minitile: does the box fit with its center here). Summed-area table; at most
6.2 ms on a 256 x 256 map (measured). As a tint, it shows where that unit can stand. Near a High node it shows where
the box would fit, so the user sees which minitiles to change. Could also be a BWEM-like altitude tint. Optional.

### 2.5 Isolated pockets and region centers in odd spots

Pockets, closed passages, small regions and "too many regions" are already in Scenario > Check pathing. The new overlay
shows them too (the same `PathingCheck`), so that one overlay has all pathing problems. Scenario > Check pathing stays
as the list.

### 2.6 Distances between centers (Reaver pathing)

The forum idea asks for distances between region centers (Reavers). The regions overlay already draws the links
between neighbor centers (green: units go across; red: they touch but do not connect). A label with the length in
pixels on each link, at high zoom, is cheap. That Reavers (and Scarabs) follow region centers more strictly than other
units is a forum claim; unverified. Low priority.

## 3. The overlay

### 3.1 Where

- One row **Pathing problems** in the Overlays card, group Movement, under Connected areas
  (`apps/editor/sdl_overlays_panel.inc`, `overlayGroups()`). A command `view.pathing.problems` with its own menu item in
  View > Overlays > Pathing (`apps/editor/core/map_commands.inc`), so that the card, the menu and the keys agree
  (OBJ-77). A key in the Ctrl+K chord (Ctrl+K, P and Ctrl+K, A are taken; for example Ctrl+K, V).
- It can be on with Pathing regions or Connected areas (they are a different command). It is not a terrain view, so it
  does not replace one (OBJ-78).
- View > Overlays > Turn off all overlays turns it off too (OBJ-79).

### 3.2 What it draws

- **Nodes:** at high zoom (a minitile 3 screen px or more, as the borders today), the chosen unit's collision box at
  each failing node, as an outline; the minitiles under the box that block it filled. At low zoom: a dot per node.
- **Colors** (from the theme, as the check's marks today): High = `kBad`; Low = `kWarn`, see-through; a node that fits
  = a small neutral dot only while Pathing regions is on too (else no mark, to keep the map clean). Covered by a
  building: an outline only.
- **Gaps and pockets:** the boxes of the existing check, as today (`addPathingLayer`), in the same colors.
- **Dots in the card:** fixed colors, as the other pathing rows (`fixed = {0xF0505A, 0xE0A020}`).
- **Legend:** the status bar text when it goes on (as `pathingLegendText()`), short: "Pathing problems: red, the unit
  does not fit at a pathing node (units can get stuck here). Orange: the unit never gets near the node." Check with the
  ui-text skill.

### 3.3 Unit size

- Default: **Ultralisk** (the feedback's choice), with a choice of the other boxes. The list comes from units.dat (data,
  not a fixed table): the ground units, one entry per distinct box, named by its most common unit, largest first. A mod
  (Cosmonarchy BW) gets its own boxes the same way.
- **All unit sizes:** each node graded by the largest common box that fits; the color says which sizes fail.
- Where the choice goes: the "detail only when active" pattern of the Overlays card (modernize-from-patterns): while
  the row is on, it shows a small drop-down for the unit under its label. No option window. It is a view setting
  (saved with the program's options, not in the map), as the path unit size is today (`PathUnitSize`).
- Note: the existing Large path size is 5 cells (40 px) and is called "an ultralisk" (`pathing.h`). The real Ultralisk
  box is 38 x 32. The new overlay should use the real box; the paths could later use it too.

### 3.4 Hover

The status bar (as `pathingHover` today), one line, for a node under the mouse:
"Pathing node of region 412: an Ultralisk does not fit (3 unwalkable minitiles in its box). It fits 16 px away."
For "All unit sizes": "Fits: Zergling, Marine, Zealot. Does not fit: Dragoon, Ultralisk." No tooltip window; no extra
text in the card (ui-explore-not-read).

### 3.5 Correction

Order from simple to strong. All change the terrain through the Editor, as one undo step each, never by themselves
(OBJ-76: the overlay alone never changes the map).

1. **Select the tiles.** A click on a node (or a context menu item) puts the tiles under the blocking minitiles into
   the terrain selection (`hasTerrainSel`, `terrainSelTiles()`). The Variations side bar then shows their variations
   with the map preview on hover (`views_variations.inc`), and the brushes work on them. Simple, safe, no new edit
   code. Phase 1.
2. **Mark the variations that fix it.** In the Variations side bar, mark the variations whose minitiles make the box
   fit (a check on the VF4 flags of each megatile of the group). The inverse of `findUnwalkableTile`
   (`pathing_check.cpp`): a tile of the same group, else of a group with the same type and edges, that has the
   blocking minitiles walkable. Phase 2.
3. **Find a fix (automatic).** On the worker thread: for each candidate edit near the node (variations of the 2 to 6
   tiles under the box; "make this cranny unwalkable" as the pocket fix does), recompute the regions on a copy and test
   again. Accept a candidate when this node fits (or moves to a place where it fits), no new High node is made, the
   connected areas and the paths between start locations do not change, and no new Pocket, Gap or ClosedPassage comes.
   A whole recompute is 2 to 14 ms (measured, 256 x 256: 13.6 ms worst), so 20 to 40 candidates take under 0.6 s. Show
   the best one as a preview (ghost tiles, as the terrain preview), then "Apply" = one undo step. The same rule as the
   CLI's `fix_pockets`: never touch a tile under a doodad without saying it; never remove units. Phase 3.
4. **Fix all High nodes** (the CLI first, as `fix_pockets`: an op `fix_nodes` with the unit size). The editor gets it
   only when the single fix is trusted. Phase 4.

The region build is global (a scan in rows, with the "25 more tries" rule), so an edit can move nodes far from it.
The fix search must check the whole map after each try, not only the spot. That is why each try is a whole recompute.

## 4. Performance and updates

Measured with `pathing_regions_test` on the 139 maps of a Remastered install (this repository's Release build):

- Regions: at most 13.3 ms ((8)Octopus, 256 x 256).
- The existing check: at most 92.5 ms ((8)Frozen Sea, 256 x 256).
- Node fit for 4 boxes: well under 1 ms (measured in the prototype as part of the loop; not timed alone).
- Fit field (one box, summed-area table): at most 6.2 ms.

So the new data adds about 10% to the job that runs today. It goes into the same worker job (`pathingLayerPoll`,
`PathingLayerResult`), keyed on the map's revision and on the unit size. The map shows the last result until the new
one is ready (OBJ-89). While the user paints, each new revision starts a job only when the last one is done (as
today), so a drag gives a few updates a second on a 256 x 256 map. That is enough; no incremental region build is
needed. An incremental build is also not exact (the scan in rows makes regions depend on tiles far away).

Two small costs to watch:

- The check's 92 ms is the largest part. When only the Pathing problems overlay is on, the job can skip the parts of
  the check that it does not draw, or run them after the nodes (two results: nodes first).
- The shapes: at most 2500 nodes, each a box and up to 30 minitile fills. Make them on the worker thread, as
  `makePathingShapes`, and cull to the view, as today.

## 5. Tests

- **Library unit tests** (`tools/tests/pathing_regions_test.cpp`, made-up terrain, as `madeChecks()`):
  - open ground: no node fails for any box;
  - a corridor 5 minitiles wide with a node in it: the Ultralisk fails, the Siege Tank fits, the Dragoon follows the
    exact-pixel rule (a test that pins the inclusive box edges);
  - one unwalkable minitile placed under a node's box: that node fails, the grade is High;
  - a 1-tile-wide ledge: its node fails with grade Low;
  - the fix search: on a made-up spot with a variation that frees the minitile, the fix is found, and after it no
    High node and the same connected areas.
- **Real maps** (`pathing_regions_test <install> <maps>`): print the counts per box and grade per map; fail when the
  regions, the check and the nodes together take 200 ms or more on a 256 x 256 map (the current limit). Keep a few
  known counts as the test does for regions today (Bottleneck, Lost Civilization, Island Hop).
- **The editor** (snapshot harness, `tools/sdl_snapshots.py`): `map-pathing-problems` (the overlay on, a "pathing" state
  line with the node counts per grade), `map-pathing-problems-select` (a click on a node selects its tiles: the line
  gives the selection), `map-pathing-problems-fix` (find a fix, apply, undo: the undo steps and the counts). Driven with
  posted messages, off screen (e2e-testing).
- **CLI:** `get <map> pathing` gives the nodes (`nodes: [{region, x, y, grade, fails: [...]}]`), so tests and agents
  can read them without the UI.
- **The game (Phase 0, by hand or with AutoHotkey, only when needed):** a made-up map with a node that fails for the
  Ultralisk and fits for the Zergling. Stack Ultralisks there (unload, or create several with triggers at one place);
  see if they loop. Do the same with the node fixed. This verifies the cause and the exact pixel.

## 6. Phased plan

- **Phase 0: verify (small).** (a) The node's pixel: compare StarDraft's centers with the game's on 3 maps. Ways: a
  BWAPI tool's region dump (BWAPI is a public API; reading its output copies no engine code), or units ordered in the
  game to move into a region and observed. (b) The vortex: the test map above. Result: a note in this file and a spec
  rule.
- **Phase 1: the overlay.** Library: `PathingNode` results (region, pixel, per box: fits, blocking minitiles, nearest
  fit distance, grade) in `pathing_regions.h` / `pathing_check.cpp`. Editor: the command, the menu item, the card row,
  the unit drop-down, the drawing, the hover, "Select the tiles". Spec: new OBJ rules (from OBJ-93). Help: a section in
  the pathing help. Tests as in 5.
- **Phase 2: help for the fix.** The fixing variations marked in the Variations side bar; narrow gaps for the chosen box
  (2.3).
- **Phase 3: Find a fix.** The search on the worker thread, the preview, Apply as one undo step.
- **Phase 4 (later):** the CLI op `fix_nodes`; link lengths (2.6); a room tint (2.4); using the real box for the path
  overlay's sizes.

## 7. Risks

- **The node's pixel is wrong.** Then many marks are wrong (the Dragoon result shows how much 1 px changes). Phase 0
  first. If the game's rule is not found, show a mark when the box fails at any of the pixels in the node's tile
  middle ±8 px, and say "can" in the text.
- **Too many marks.** 11% of the nodes is a lot. Without grades the overlay looks like noise and users stop trusting
  it. Grades, and only High by default.
- **The cause is only a model.** The vortex can also come from other rules (for example buildings, or the target of
  the decollision being another node). The text says "units can get stuck here", not "units get stuck here".
- **A fix that breaks something else.** A tile change moves regions elsewhere. The fix search checks the whole map
  (connected areas, paths, the other checks) and shows a preview.
- **Reverse-engineered logic.** Only rules go in (TRD-12). The decollision rule is from a user's description, which is
  fine; no engine code is read for it.
- **Mods.** Cosmonarchy BW has other units and maybe other pathing rules. The boxes come from its data; the rest is
  assumed the same (unverified).

## 8. Open questions

1. Does the game move a region's center after the growth and the merges? Which pixel is the node: the tile's middle,
   or another point?
2. Is the decollision target the node of the unit's own region, or the nearest node of any region? Are buildings and
   resources obstacles for that box test?
3. Should the default grade filter show Low too? (Proposal: High only; Low in "All unit sizes" or with a check box.)
4. Is a "ramp" test from tile groups wanted (to say "on a ramp" in the hover and to grade ramps higher)? The isom ramp
   rules and CV5 groups can give it, but it needs a rule per tileset.
5. Which units does "All unit sizes" list for a mod with many boxes? (Proposal: the distinct boxes of ground units
   that a player can build, at most 6.)
6. The Roadmap: Now post asks for "automatic correction". Is "Find a fix" with a preview (Phase 3) enough, or does the
   owner want "Fix all" in the editor in 1.0?

## 9. Phase 1 as built (2026-12-08)

- Library: `checkPathingNodes`, `pathingNodeGrade`, `pathingUnitBoxes` (`include/stardraft/pathing_regions.h`,
  `src/pathing_nodes.cpp`). The search for the nearest fit tries each pixel of each minitile (8 px steps alone miss
  the Dragoon's 1 px offset). Spec: OBJ-96 to OBJ-99.
- Measured with `pathing_regions_test` on 141 maps of a Remastered install (all 15 unit boxes of units.dat at once):
  the nodes take at most 5.9 ms on a map; 54246 walkable nodes; the Zerg Ultralisk does not fit at 5381 (9.9%):
  3410 High, 1971 Low. The map's outside does not block a box (the game keeps units on the map); with it as
  unwalkable, nodes at the map's edges were red with no unwalkable minitile in the box.
- The boxes that cover the whole center tile (SCV, Probe, Drone, Hydralisk, High Templar, Broodling: the box reaches
  pixel 5 to 27 of the tile) all fail at the same 3127 nodes: walkable tiles (more than 12 walkable minitiles) with
  1 to 3 unwalkable minitiles. All of them are High (the box fits 1 step away). Phase 0 says if these are real.
- The path overlay's Large size (5 cells, `pathing.h`) is correct: 5 minitiles is the smallest square that the
  Ultralisk's 38 x 32 box fits in. Only its comment changed; `pathing_regions_test` checks the three sizes against
  units.dat.

## 10. Phase 0: the steps in the game

Not done. They need StarCraft: Remastered and move the mouse; run them only when the owner says so.

**(b) The vortex.** One map, three places, about 15 minutes.

1. In StarDraft 2, open `(4)Lost Civilization.scm` of the install. Turn on View > Overlays > Pathing > Pathing
   problems (Ctrl+Shift+L, V). Unit size: Zerg Ultralisk. Zoom in (a minitile 3 screen pixels or more).
2. Put the mouse on a red node near the middle of the map. Write down its region and its pixel (the status bar
   gives the region; the box's middle is the node; the status bar's place gives the pixel). This is place A.
3. Find a node with no mark in open ground: place B (the control). Turn on Pathing regions (Ctrl+K, P) to see its
   node: the green lines meet at it.
4. Options > Units: Place anywhere (Ctrl+J, A) and Can be on top of others (Ctrl+J, T).
5. Units mode, Player 1, Zerg Ultralisk. Place 6 Ultralisks on the node pixel of place A (one click each, at the same
   place). Do the same at place B.
6. Scenario > Players: Player 1 and Player 2 Human; no other players. Save as `vortex-test.scx` in the game's maps
   folder.
7. In the game: Single player, Custom game, `vortex-test.scx`, Use map settings. Do not give orders.
8. Look at each place for 60 seconds (a screenshot each 10 seconds):
   - Expected at B: the Ultralisks move apart and stop in less than 10 seconds.
   - Expected at A (the vortex): the Ultralisks do not stop; they keep moving in a small loop near the node. A
     Zergling that walks near them (order one there) goes into the loop too.
9. The fix: in StarDraft, right-click the node of place A, Select the tiles at this pathing node, and change those
   tiles to a variation whose blocking minitiles are walkable (Variations side bar). The red mark goes. Save, and do
   steps 7 and 8 again: A now acts as B.

Result: a line here ("the vortex is seen at A / is not seen") and, when it is seen, a spec rule.

**(a) The node's pixel.** Do it at place A of (b), with 1 Zergling and 1 Ultralisk.

1. Place one Zerg Ultralisk at the node pixel of place A, and one Zergling 64 pixels away from it.
2. In the game, order the Zergling to move onto the Ultralisk's place (it collides and decollides).
3. Pause the game (F10, Pause) when the Zergling stops. Take a screenshot at 100% (no zoom).
4. In the screenshot, measure the Zergling's center against the tile grid (the terrain tiles' edges are visible).
   Expected: the Zergling stops at a pixel near the node (tile middle: tile * 32 + 16), less than 8 pixels from it.
   A stop near another point of the region (for example the middle of its tiles) says that the game moves the node.

If BWAPI is at hand, its region dump (`Region::getCenter` for each region) gives the pixels directly; compare them
with the nodes of `checkPathingNodes` on the same map. Reading its output copies no engine code (TRD-12).
