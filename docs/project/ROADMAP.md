# Roadmap

The features that StarDraft 2 does not have yet. The simplest items are first in each section.
The *Tag:* of each item names its area: EUD, Terrain, UMS (triggers without EUD), UI (the user
interface and experience), Capability (a new thing StarDraft 2 can do), Mods or Platform.

Each item has a title that names the feature, then one or two short sentences that tell what the feature is. The
website (https://stardraft.app, made by website/build.py, which has their Korean in KO_ROADMAP) shows
only these, and the sentence under each section heading. The next paragraph tells the problem that the feature solves,
and other notes. A push of this file updates the website (the Website workflow).

1.0 is the next large release (2026-12-30). The Now section is what 1.0 needs. Everything in Next and Later comes after
1.0. A web version is out of scope, with no date (TRADEOFFS.md, TRD-1).

1.0 is ready when each item of the Now section is done and these are true:

- No open crash, lost work or map that the game refuses, where we can reproduce it (FEEDBACK.md, order 1 and 2).
- The checks of docs/dev/in-game-checks.md are run and their results are in it, except those of experimental features.
- The KPI targets are met (`tools/kpi.py gate`), on Windows. macOS and Linux start, open, save and build.
- The features of SHL-150 (docs/spec/shell.md) are public in 1.0, and hidden in every public build before it (R77).
- The help, the website and the videos show the program as it is in 1.0.

## Now

What 1.0 needs: a stable program, and no work lost.

- [ ] **R73 Stable on every computer.** *Tag:* Platform.
  StarDraft 2 starts and runs with old and new video cards, on Windows, macOS and Linux, and does not lose work.

  Open reports: the whole computer stops at the start with old GeForce cards (#506; a change is on master and waits for
  the reporters), Vulkan flicker on an AMD card (#240), a crash on Qualcomm Adreno (#308), clicks beside the cursor
  after a game (#507; not reproduced, a safeguard is on master), Korean text that shows wrong (#357; a change is on
  master and waits for the reporter), and EUD Freeze on macOS and Linux (#99, in euddraft).

  Done (2026-12-31): each push makes the program open, edit, save and reopen a map and build an EUD project, on Windows,
  macOS and Linux (`tools/ci/open_save_build.py`). The help, the README and the website's pictures (`website/shots.py`)
  show the program as it is now. The KPI targets for the code are met; the speed is measured on a Windows PC with the
  game just before 1.0 (`tools/kpi.py record 1.0`, then `gate 1.0`).
- [ ] **R74 Triggers you can trust.** *Tag:* EUD, UMS.
  Each condition, action and value does in the game what its text says, in EUD, Classic and Dynamic triggers.

  Most mappers who do not make melee maps use most of their time in triggers, and many blocks are not tested in the game
  yet (feedback #340). Build each block in a small map, run it in the simulator, then run the rest in StarCraft. Fix what
  is wrong, and write what is missing as new items for after 1.0. The items below with "Still to check in the game" are
  part of this.

  Done (2026-12-30): each EUD, Classic and Dynamic block ran in the simulator, and the wrong ones are fixed: orders to a
  dead unit, Cloak, Wait and Transmission in EUD triggers, and calculations, comparisons and loops in Dynamic triggers.
  Open: the parts that only StarCraft shows (T1 to T9 in `docs/dev/in-game-checks.md`), and one error found on 2026-12-31:
  Change a unit's property with "units in its hangar" or "units out of its hangar" changes only the number, not the
  units. In the simulator, the game then stops when that Carrier or Reaver dies.
- [ ] **R75 Reliable Cosmonarchy maps.** *Tag:* Mods, Terrain.
  Cosmonarchy opens every map that StarDraft 2 saves, and the mod's terrain gets the correct blends.

  Done: each save and export of a Cosmonarchy map has the version and the strings that the mod reads (#300, FMT-25). The
  mod's 425 maps, each edited and saved, and a new map of each tileset have every section that the mod's own maps have.
  The ground between a mod's terrain and a third terrain has complete edges (#174, #187, #200, MOD-138): of 7,588 edits that
  paint each terrain onto each other one, 2 still fail.
  Open: the templates of the Mod terrain mapper (#303).
- [ ] **R71 Ramp fixes.** *Tag:* Terrain.
  The ramps that StarDraft 2 makes (the Ramp brush, Terrain > Custom ramps, map generation and symmetry) have the
  correct tiles on each tileset, are walkable from the low ground to the high ground, and have no places where units get
  stuck.

  Mappers report ramps where units get stuck: a ramp is a narrow way, and a single minitile that units cannot walk on
  is enough. A mirrored ramp must face the other way (feedback #165), and a ramp must follow the cliff edge
  (#273).

  Done (2026-12-29): mirrored ramps face the other way, with the Ramp brush too (OBJ-56, TER-133), with the files of
  StarCraft: Remastered, StarCraft 1.16.1 and Cosmonarchy. A ramp that large units get up comes first (TER-73, TER-134);
  the game's own narrow ramps of Space Platform and Installation still stop an Ultralisk where no wider one fits.

  Left for 1.0: the ramps on Cosmonarchy maps (feedback #468, with terrain blends, not only doodads; the owner does it),
  and a look at the new ramps in the game.
- [ ] **R43 Collaborative editing.** *Tag:* Capability.
  Two or more people edit the same map at the same time.

  Only one person can edit a map at a time. Teams send files to each other.

  Status (2026-12-30): in every build since 0.9.5, as experimental. Invited people edit the map only, not the triggers of
  an EUD project (that is for after 1.0). A session of 15 minutes with five people passed, and check C1 (docs/dev/in-game-checks.md).
  C2 passed through collab.stardraft.app. Left for 1.0: C3 (the relay's deploy), then take the word experimental away.
- [x] **R76 Projects that keep working.** *Tag:* Capability.
  Projects, triggers and settings that you make with 1.0 open in every later version.

  Until 1.0, StarDraft's own files change with no migration (TRADEOFFS.md, TRD-5). From 1.0, a change to a format reads
  the old files too. Keep a sample of each file from 1.0 as a test, and open it in each build.

  Done (2026-12-30): the list of the files and the rules (formats.md, FMT-87 and FMT-99 to FMT-104), a sample of each file
  (`tools/tests/data/formats/1.0`), and `formats_test` in each build. Layers, a mod's name and its screens that a newer
  version made are no longer written over. A step of the release: write the samples again just before the release (FMT-104).
- [x] **R77 New themes.** *Tag:* UI.
  Dominion, Templar and Swarm: three themes that give StarDraft 2 the look of the Terran, the Protoss and the Zerg.

  The themes and Immersive mode are in the development builds only (SHL-150). Both are part of 1.0 (the owner,
  2026-12-30). A public build shows them only when its version is 1.0 or higher, so that master can ship at any time.

  Done (2026-12-30): the version flag (`cmake/features.cmake`), the help texts and a check of each workspace. The changelog
  of 1.0 must name them: the earlier ones do not.

## Next

After 1.0: make StarDraft 2 a more powerful creation suite.

- [x] **R70 Unit vision overlay.** *Tag:* Capability.
  Cover the map with fog of war and cut out the area that the units can see. A list in the Overlays card selects the
  player: All players (the default) or one player.

  The Fog of war overlay (R32) shows the sight of the Units palette's player only. To see the vision of all the
  players, or of a different player, mappers must change the palette's player. The overlay can use R32's sight
  calculation (sight circles, Shared vision, ground units do not see higher ground).

  Done (2026-12-13): the Overlays card's Fog of war row has a player drop-down (All players by default). Ground units'
  sight stops at higher ground and at tiles that block vision, and the edges of the sight are soft.
- [x] **R69 Display options for each map.** *Tag:* UI.
  Each map has its own display: the overlays, the grid and Map content of the Display card. A change in one map does
  not change the other open maps, and a map opens again with the display that it had (kept by StarDraft 2, not in the
  map file).

  The display is the same for all maps: an overlay turned on for one map shows in every map's tab, and mappers must
  turn overlays on and off when they go from one map to another.

  Done (2026-12-29): Each tab keeps its display, and the map's file on this computer (map_prefs.inc) keeps it for the next time. A map
  that has none yet starts with the display used last (VIEW-131).
- [ ] **R66 Custom terrain export and import.** *Tag:* Terrain.
  Export custom terrain as .scterrain files to share it, and import the files of other mappers. Import finds the
  duplicates, by the tiles and by the name, and offers to skip, rename or replace them.

  Custom terrain is in the user's folder, one file for each item (TER-60). To share it, mappers must find the files and
  copy them by hand. A second copy of the same tiles, or different tiles with a name that is already used, gives
  duplicates.

  Status (2026-12-31): custom terrain can go to another mapper as text (Copy as text, Import from clipboard, Ctrl+V), an
  import of a name that exists asks Replace?, and files that are added to the folder show at once. Not made: an export and
  an import of files, and a check for the same tiles.
- [x] **R68 Middle button in the Tiles list.** *Tag:* UI.
  Hold the middle button to move the Tiles list, as in the map: the tiles follow the mouse (Drag map) or move toward
  it (Pan map), as Program options > Middle button hold says.

  The Tiles list moves only with the wheel and the scroll bars (Shift+wheel to the side). In a zoomed list, a tile
  far away takes many wheel steps, and the middle button works differently in the map and in the list.

  Done (2026-12-29): The list follows Program options > Middle button hold (TER-132).
- [x] **R67 Ground where moved terrain was.** *Tag:* Terrain.
  A terrain move fills the place that it leaves with the tileset's standard ground (Dirt on most tilesets), not with
  null tiles. An option keeps the null tiles.

  Today a move of tiles leaves null tiles (black) where the tiles were (TER-30), except in Isometric. Mappers must
  paint ground over them by hand.

  Done (2026-12-29): The place gets the most common terrain around it (feedback on the first version, which put
  Dirt there). Options > Terrain move leaves null tiles keeps the null tiles (TER-30).
- [x] **R36 Clickable build errors.** *Tag:* EUD.
  Click a build error in the Log to open its trigger and block in the Triggers workspace.

  euddraft shows an error in the Log with a line of the triggers' code. Mappers must find the trigger by hand.

  Status (2026-10-14): most of it exists. A failed build selects the block of the error (trigShowBuildError), and the
  epTrace rows open their lines. Only a click on a Log line is missing.

  Done (2026-12-29): The error lines of the newest build are links in the Log (PRJ-129). A failed build also selects the block when
  the Triggers workspace was not open yet.
- [x] **R39 Tiles in the map's graphics.** *Tag:* Terrain.
  The Tiles list shows each tile in the graphics of the map: HD, SD or Carbot.

  The Tiles list shows the tiles in SD, also when the map shows HD or Carbot. Mappers cannot find a tile by the look
  that the map shows.

  Done (2026-10-18): the Tiles grid draws each tile in the map's art, SD, HD or Carbot (tilesPixels in views_tiles.inc).
- [x] **R8 Preplaced unit graphics.** *Tag:* EUD.
  Preplaced units show the graphics from the map's data edits.

  The game makes preplaced units before the map's data edits run. These units keep the game's graphics. Make them
  again at map start.

  Done (2026-10-24): released in 0.7. Units of a type above 227 and units on or past the map's edge also stay in the
  map with the old graphics (Create Unit cannot make them as the map does).

  Status (2026-10-23): on main. The Project page option "New graphics for preplaced units" shows the units with the new
  graphics on the map. Build takes these units out of the map that euddraft gets (the project's map does not change),
  and the map's code makes them at the start, in their order, from the map's data: owner, place, hit points, shields,
  energy, resources, hangar, and the states cloaked, burrowed, lifted, hallucination and invincible (one unit property
  for each different set of values). Units in a transport and units linked to an add-on or a Nydus Canal stay in the
  map with the old graphics. Open questions:
  - Check in the game that the units are made with the new graphics, on their places, with their values (also cloaked,
    burrowed, lifted, hallucinations and hangars).
  - Units that the game cannot put on their place (on other units) move near it. Is that acceptable?
- [ ] **R2 Terrain rendering accuracy.** *Tag:* Terrain.
  All tilesets look the same in StarDraft 2 as in the game, in HD, SD and Carbot.

  Some terrain looks different in StarDraft 2 and in the game. Not all tilesets are compared in HD, SD and Carbot.
  Compare each tileset with the game, and fix what differs.

  Status (2026-12-31): the automatic checks compare each tile of the 8 tilesets in HD, HD2 and Carbot with the game's files,
  and look for seams in SD and HD2 (terrain_check, terrain_render_test). No check compares with the game itself. The large
  magenta area of Twilight in Carbot is Carbot's own water: each HD2 tile is the same as in the game's files. Open:
  - Water and lava do not move: the game animates them with palette cycling, and StarDraft 2 has none.
  - terrain_render_test fails, because it reads the picture before the HD tiles are loaded. With a wait, each HD2 tile
    passes, with and without Carbot. The test needs that wait.
- [ ] **R50 More EUD trigger blocks.** *Tag:* EUD.
  Blocks for common mapping tasks: play animations, place sprites, and sprite effects.

  Mappers must write epScript for these tasks, because no block does them yet.

  Done: the camera (R53), and Order one unit to build, Train a unit type and Clear a unit's build queue. No block plays an
  animation, places a sprite or changes one sprite on the map (checked 2026-12-31).
- [ ] **R72 Set the hangar count.** *Tag:* EUD.
  A trigger block sets how many Scarabs or Interceptors a unit has, to any number.

  Mappers can only fill a Reaver or a Carrier, which uses many of the map's units, or write epScript. The Scarabs and
  Interceptors are units inside the Reaver or the Carrier, so the block must add or remove them safely, and at a low cost
  in the game.

  Status (2026-12-31): Change a unit's property sets a Vulture's spider mines. Add to hangars adds real Scarabs and
  Interceptors, up to the unit's limit (tried in the simulator). Not made: an exact number, and fewer than the unit has.
  Change a unit's property must not set a hangar's number (R74).
- [x] **R65 Map history and versions.** *Tag:* Capability.
  Map properties has a Backup option that keeps each change of the map in the map file. Go back to any time, as in a
  time machine, and keep named versions that you can export one at a time or all together.

  To go back to an earlier map, mappers must keep copies of the file by hand, and the undo history is gone when the
  map closes. The history is in the map file (CHK), compressed so that the file stays small, and each map edit is
  deterministic, so that the same changes always make the same map.

  Requirement: no edit can have random or non-deterministic results. A tool that uses random values (Spray, Fill's
  Mix, Jumble, the isometric brush's tile variants, the map generator) must keep its seed in the history, or the map
  cannot be made again from the history. An edit whose result depends on something outside the map (the program's
  version, the settings, the time) must keep its result instead.

  From the feedback (2026-10-17, the "undo-redo" post: ayylmao, TheNitesWhoSay, In Fact Did): keep every edit in one log,
  show the versions as a tree, and when the mapper edits after going back, start a branch instead of deleting the
  later edits; a list of the recent changes to select from. From "Holding onto Bad Map State" (2026-11-16): mappers
  also edit their maps in other editors (SCMDraft 2), so when the map file was changed outside StarDraft 2, the history
  must see it and start again from the map as it is, instead of going back to an old state.
  Immersive mode (placing terrain and units with animations and sounds) can play the history back as a time-lapse of
  how the map was made.

  From #feedback-and-bugs (2026-12-09), two threads that Milestone keeps apart for now but that use the same history:
  "Backup system for Map version management" (김택천): a local backup of the map's earlier versions, as a folder or
  repository, as in git, with no branches necessary; finding an old version of a map is the problem today. "Step by step
  playback" (Btyb88): record each terrain edit and play it back as a replay of how the map was made (Milestone: rewind
  and play, export as a video, together with Immersive mode).

  Done (0.9.9): Map properties > Keep history keeps the edits in the map file. Edit > History > Map history goes back to
  any of them or saves one as a new map, and the Timeline plays them and exports a video. Not made: names for versions,
  and a tree of branches. They go with R47.
- [ ] **R47 Version history.** *Tag:* Capability.
  Compare two versions of a map or project, and merge the changes.

  Mappers cannot see what changed between two versions of a map.

  Status (2026-12-31): Map history (off by default) lists each change with a picture of the map, and can restore a
  version or save it as a new map. Not made: a comparison of two files, a mark on what is different, and a merge.
- [x] **R55 Stacked units.** *Tag:* Capability.
  Place units on top of each other, as in SCMDraft 2, and see a list of all the units under the cursor.

  Mappers use stacked units for dense mineral fields and for buildings that attack very fast. StarDraft 2 does not
  let units overlap, and a click selects only the top unit.

  Done: Options > Units > Can be on top of others; the status bar counts the units under the mouse, and Alt+click
  (Option+click on macOS) lists them to pick one.
- [x] **R37 Terrain decoration tools.** *Tag:* Terrain.
  Tools that put doodads and decoration on the terrain, such as a doodad spray that puts doodads only where they fit.

  The generator makes only terrain. Mappers must place doodads and decoration by hand.

  Done (2026-10-18): Edit > Decorate the terrain puts a few, some or many doodads in the terrain selection (else
  the whole map), each where it fits its tiles and on no other doodad; the doodads chosen in the Doodads palette, else
  all of the tileset's. One undo step. The New page's generator has Decorate with doodads.
- [x] **R40 Floating palettes.** *Tag:* UI.
  Open each palette (terrain, tiles, units, doodads, sprites) as a floating window. Open several at once, each with
  its own filter.

  The palettes are fixed beside the map, and only one of each shows. Mappers with a large screen or two screens
  cannot put them where they want.

  Done (2026-10-18): a mode's whole panel (its tools, its options and its list) pops out into a floating panel, and
  more panels of a palette open, each with its own type, filter, search and sort. Panels belong to their map's tab and
  are kept per map.
- [x] **R38 Checker documentation.** *Tag:* EUD.
  Help for each EUD and desync check: the rule, an example, and what the check does not find. Each mark in the
  Triggers workspace links to its help.

  The Triggers workspace marks EUD errors and desync risks, but mappers cannot see what the checkers look at and what
  they cannot find.

  Done (2026-10-18): the help page Trigger checks has each check's rule, an example and what it does not find. A click
  on a mark in the Triggers workspace, or F1 there, opens the check's part of the page.
- [x] **R54 Built-in help articles.** *Tag:* UI.
  Help articles in a sidebar of StarDraft 2, which are also on the website. Each article has a feedback button and
  names its sources. The first articles explain the fields of the EUD Book.

  Mappers must find help on many websites, and the program does not tell what a value does in the game (for example,
  how build time changes to seconds). Much good help exists in the community (SCRMapDocs, the EUD Book, the euddraft
  wiki, Staredit.net): link to it, with the permission of the authors.

  Done: Help > Documentation (F1) has the pages in a side bar with a search, also on the web: Getting started, Values
  and units, and a page for each .dat file's fields, with sources and Send feedback about this page. F1 in the Data
  workspace opens the field's page. More articles (the checkers: R38) can follow.
- [x] **R33 Unit range overlay.** *Tag:* Capability.
  Show the weapon ranges, sight, detection and psi fields of the selected units on the map.

  The map does not show the ranges of units. Mappers must find the values in the data.

  Done (2026-10-18): View > Overlays > Show ranges of the selected units shows sight, target acquisition, the ground
  and air weapon ranges, the detection range of detectors and the psi field of a Pylon.
- [x] **R34 Terrain flag overlays.** *Tag:* Terrain.
  Show on the map which terrain is walkable, how high it is, and which terrain gives cover or blocks the line of
  sight.

  The map shows terrain only as pictures. The overlays come from the tileset flags (CV5, VF4).

  Done (2026-10-18): View > Overlays has Walkable ground, Ground height (low, middle, high), Ground that blocks the line
  of sight and Buildable ground.
- [x] **R32 Fog of war preview.** *Tag:* Capability.
  Select a player, and see the fog of war of that player at the start of the game.

  Mappers cannot see what each player sees at the start of the game.

  Done (2026-10-18): View > Overlays > Fog of war of the selected player darkens the map where that player sees
  nothing when the game starts: the sight of its units, and of its force's units when the force has Shared vision.
  Ground units do not see higher ground.
- [x] **R53 Camera controls.** *Tag:* EUD.
  Trigger blocks that move a player's camera: center the view on a location or a unit, follow a unit, pan, and shake
  the screen.

  Mappers must make camera effects by hand. The blocks use the game's Center View action: they move a location, then
  center the view on it.

  Done (2026-10-18): Center the camera, Center the camera on a unit, Pan the camera (from one location to another in a
  given time) and Shake the camera (around a location). Still to check in the game: how smooth the pan and the shake
  look.
- [x] **R58 EUD terrain info.** *Tag:* EUD.
  Trigger blocks that read the terrain tile at a location or at a point.

  No trigger reads the terrain. Mappers must find the tile in the game's memory by hand, for example to make units
  that act on the terrain under them.

  Done (2026-10-18): the values Tile at a location and Tile at a point give the tile's number or its tile
  group. Still to check in the game: the memory addresses.
- [x] **R14 Exact timers.** *Tag:* EUD.
  "After N seconds" and "Every N seconds" blocks that stay exact over a long game.

  Wait stops all the triggers of a player. The timer blocks drift over a long game.

  Done (2026-10-18): At intervals counts each next time from the last due time, so it does not drift; after more
  than one interval missed (the trigger was off), it counts from then. Still to check in the game.
- [x] **R23 Batch trigger generation.** *Tag:* UMS.
  In Classic triggers, blocks of actions that repeat for each player, location or unit type ("For each unit in ..."),
  and that can nest.

  Mappers make hundreds of triggers that differ in one value. They must make and change each trigger by hand.

  Status (2026-10-18): the blocks are made, but the action picker does not offer them for now (kClassicBatchesOffered
  is off again); a map's blocks still show and can be edited. Done with them: the Classic triggers page zooms with Ctrl+wheel, puts
  quotes around locations and switches without a name, shows help for the selected condition or action, and selects
  several conditions or actions (Ctrl+click, Shift+click) to delete them. Still to check in the game: a trigger with
  more than 64 actions becomes several triggers, linked by a switch; does it work for a trigger of several players?

  Done (0.9.5): Dynamic triggers do this for classic maps: For each loops, variables, functions and timers, which a save
  makes into classic triggers. The blocks on the Classic triggers page stay hidden. The game check of a trigger with more
  than 64 actions is G4 in docs/dev/in-game-checks.md.
- [x] **R59 Classic trigger organization.** *Tag:* UMS.
  Tools that keep Classic triggers in order: quick find, search, and comments that put the triggers into groups.

  A map can have hundreds of Classic triggers in one long list. Mappers cannot find a trigger fast, and they cannot
  put notes or headings between the triggers to show their structure.

  Done (2026-10-18): a heading (a trigger that has only a comment) folds the triggers under it, up to the next
  heading; Add a heading is in the list's right-click menu. A heading moves with its triggers.
- [x] **R60 Trigger search.** *Tag:* Capability.
  A search pop-up in the Triggers workspace and on the Classic triggers page, as Quick open: type words, and it lists
  the triggers, conditions, actions and blocks whose text or comments contain them, each with the trigger it is in.
  Select one to go to it: the editor shows and selects it. The list of triggers stays as it is (no filter).

  Large maps have many triggers. Mappers cannot find the trigger that changes a value or uses a unit fast. Classic
  triggers can be searched by their text since 0.5.0.8, but not by comments, and the Triggers workspace has no search.

  Done (2026-10-18): Edit > Triggers > Find in triggers (Ctrl+Shift+F) in the Triggers workspace and on the Classic triggers
  page. A folded heading opens to show what was found.
- [x] **R61 Quick add.** *Tag:* Capability.
  Press Q in the Triggers workspace or on the Classic triggers page: a search box opens, and the block, condition or
  action you select goes in after the selected one. On the map, Q opens the quick search already.

  To add a block, mappers now go through the Add menu and its groups. Mappers who know the name of the block they need
  want to type it and keep their hands on the keyboard.

  Done (2026-10-18): Q in the Triggers workspace and on the Classic triggers page.
- [x] **R62 Trigger comments.** *Tag:* Capability.
  Comments are fast to write in the Triggers workspace and on the Classic triggers page. Each trigger has a comment in
  its header: click it and type. In the Triggers workspace, a comment can also go between actions, as a row of its
  own. Search (R60) finds the comments.

  Comments tell other map makers, and the author months later, what a trigger does. The Triggers workspace has a
  Comment action, but it is one more block to find in the Add menu, and it cannot go among the conditions.

  Done (2026-10-18): a trigger's comment in its header (Classic triggers keep it in the game's Comment action, and the
  list shows it as the trigger's title); comment rows among the actions of the Triggers workspace.
- [x] **R25 Campaign projects.** *Tag:* UMS.
  Keep all the maps of a campaign in one project, in their order.

  Removed (2026-12-28): the Campaign window, with scenario outcomes and a copy of the map for each value. It was never in
  a public build. A mod of StarCraft: Remastered does more: its Campaign page has the missions, intros and choices, and its
  saved values go from one mission to the next (docs/spec/game-mods.md SCR-90, SCR-320).
- [x] **R35 Pathfinder region overlay.** *Tag:* Terrain.
  Show the regions that units use to find their paths, to see why units take a path or get stuck.

  The game makes these regions when it loads a map, and mappers cannot see them. Find how the game makes the regions
  (OpenBW may have the code).

  Done: View > Pathing shows the game's pathing regions or the connected areas, and Scenario > Check pathing lists the
  nooks and crannies where units get stuck.
- [x] **R44 Unit replace.** *Tag:* Capability.
  Replace all units of one type with a different type, in the map or in the selection.

  Mappers must delete each unit and place the new unit by hand.
- [x] **R49 Revamped terrain generation.** *Tag:* Terrain.
  Generate maps with a constraint-based method, such as wave function collapse: set rules for the terrain, and get
  maps that obey them.

  The generator makes terrain from amounts and a shape. Mappers cannot give it rules, such as where bases, paths and
  high ground must be.

  Done (2026-10-18), a first version: the New page's generator has Rules. Bases (up to 8, round the map, as the
  symmetry keeps them) are open ground with no water, cliffs or patches, each with a Start Location; Paths between
  the bases are ground that units can walk; Bases on high ground puts the bases and the paths on high ground. The
  preview marks the bases. Not yet: ramps from high ground to low ground, and rules for other places.
- [x] **R52 Compatibility import layer.** *Tag:* Capability.
  Import the projects of other map and EUD editors, such as EUD Editor 2, EUD Editor 3 and euddraft projects, as
  StarDraft 2 projects.

  Mappers who use other programs must make their work again to move to StarDraft 2. The import reads their data
  edits, triggers and scripts, and tells what it could not import.

  Done (2026-10-18), a first version: File > Project > Import a project reads an EUD Editor 2 project (.e2s: the
  map, the .dat edits, the stat_txt texts, the plugins, and TriggerEditor.eps with the modules it imports) or a
  euddraft project (.eds, .edd: the map, the scripts and the plugin sections; EUD Editor 3 builds through one). A list
  shows what did not come in: button sets, requirements and FireGraft's settings.
- [x] **R51 Advanced EUD capabilities.** *Tag:* EUD.
  Blocks for text compare and search for chat commands, text to number, and background music.

  These needed epScript: strcmp, strnstr and memcmp (mainly to parse chat commands), f_parse (text to a number), and
  BGM.

  Done (2026-10-18): the conditions Chat line starts with and Chat line contains, the value The number in the chat
  line after a text, and the actions Play music and Stop the music. Still to check in the game. Drawing, queues and
  byte readers moved to R63 (Later).

## Later

Exploring how to enable the next evolution of StarCraft creations.

- [ ] **R56 Signed program.** *Tag:* Platform.
  StarDraft 2 has a code-signing certificate, so that Windows and antivirus programs trust it.

  Windows shows a warning when users start StarDraft 2 for the first time, and some antivirus programs stop it. Users
  cannot see that the program comes from the StarDraft 2 team.

  Status (2026-12-31): the macOS disk image has its signing and Apple's check in the release's build. Windows has none.
- [ ] **R31 Replay preview.** *Tag:* Capability.
  Make a replay of the map with computer players, and watch it in StarCraft.

  To see a map in the game, a mapper must start a game and play it.
- [x] **R42 Map import from scmscx.com.** *Tag:* Capability.
  Find a map on [scmscx.com](https://scmscx.com), and open it in StarDraft 2.

  To edit a map from scmscx.com, mappers must download it and then open the file.

  Done (0.9.2): File > Import from SCMSCX.
- [ ] **R63 More EUD blocks.** *Tag:* EUD.
  Blocks for queues and deques (with their methods and loops), and byte readers and writers.

  These need epScript today: EUDQueue and EUDDeque with their methods and loops, EUDByteReader and EUDByteWriter.

  Done (0.9.0): drawing. Assets has dot images, and Draw dot image draws one with units.
- [x] **R57 Custom keyboard shortcuts.** *Tag:* UI.
  A menu where users change the keyboard shortcuts of StarDraft 2.

  The keyboard shortcuts are fixed. Users who come from other editors cannot use the keys that they know.

  Done (0.9.5): Program options > Keyboard shortcuts changes the keys of the menu commands.
- [x] **R26 Remastered mod support.** *Tag:* Mods.
  Load a StarCraft: Remastered mod (MPQ or folder) on top of the game's files, and make maps with it.

  StarDraft 2 reads only the game's own files. Mappers cannot use the files of a mod. Modders are not a group in
  README.md yet.

  Done (0.9.9), as experimental: File > Mod makes and edits mods of StarCraft: Remastered, and maps open with a mod. It
  stays experimental in 1.0 (STRATEGY.md, STR-3).
- [x] **R41 Game simulation.** *Tag:* Capability.
  Simulate the game in StarDraft 2, without StarCraft. Move units and tell them to stop or attack, and see who wins a
  fight. See the resources, the supply and the unit counts change over time, with a log of each event and its time.

  To balance custom units and economies, mappers must play test games in StarCraft. It needs a simulation of the game
  itself, so it waits for that.

  Done (2026-10-25), the first version: released in 0.7 as experimental. Tools > Simulate melee mining (each base's
  minerals and gas a minute) and Simulate combat (the selected units fight; who wins, the losses and the trade), shown
  live on the map with speed controls, also with an EUD project's .dat edits. The rest is R64.
- [ ] **R64 Simulation orders and timeline.** *Tag:* Capability.
  Give the simulated units orders by hand (move, stop, attack), and see the resources, the supply and the unit counts
  change over time, with a log of each event and its time.

  The first simulation (R41) plays set situations only: melee mining, and a fight of the selected units. Mappers
  cannot try their own plan, and they see the result only at the end.

  Status (2026-12-31): mining, combat and rush distance each have a report, and mining has a timeline that goes to any
  time. Not made: orders by hand, the numbers over time, and the log.
- [ ] **R45 Map publishing.** *Tag:* Capability.
  Upload a map to [scmscx.com](https://scmscx.com) from StarDraft 2.

  To share a map, mappers must save it and upload it on the website.
- [x] **R46 1.16.1 mod support.** *Tag:* Mods.
  Load a StarCraft 1.16.1 mod, such as [Cosmonarchy](https://cosmonarchy.com/), and make maps with it.

  StarDraft 2 reads only the files of StarCraft: Remastered. The largest mod, Cosmonarchy, has needs of its own (R27
  was its own item).

  Done (2026-11-01): released in 0.8.1 as an early feature preview. Program options > Plugins loads Cosmonarchy BW:
  maps of the mod open, show, edit and save with the mod's own data (units, terrain and triggers). The unit palette
  has the mod's unit sections, Terrain > Custom has its ramps, caves, bridges and trees, and an ISOM terrain editor
  (experimental) makes terrains from the mod's tiles.
- [ ] **R48 Map templates.** *Tag:* UMS.
  Start a map from a template, such as a defense map or an RPG, with its layout and triggers.

  Each new map starts empty. Mappers make the same layout and triggers again for each map.

  Status (2026-12-31): a new map can have a made layout (Melee, Scenario or RPG), or the terrain and doodads of another map
  (Copy a map). Not made: triggers and locations. The made RPG and Scenario maps have none.
- [x] **R28 macOS port.** *Tag:* Platform.
  StarDraft 2 on macOS.

  StarDraft 2 runs only on Windows.

  Done: 0.6.0 has a macOS disk image (Apple silicon).
- [x] **R29 Linux port.** *Tag:* Platform.
  StarDraft 2 on Linux.

  StarDraft 2 runs only on Windows.

  Done: 0.6.0 has a Linux AppImage; CI also builds a Flatpak.
