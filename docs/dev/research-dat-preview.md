# Research: preview a project's .dat edits in the map view (1.0)

Status: research, 2026-12-08. No code changed. Plan for the 1.0 item ".dat edits preview" (feedback #154; the owner
said yes to .dat edits, no to replay preview). Related: #69 player color previewer, #23 extended color table, #91
button set preview.

## 1. Summary

- The map view can already show edited graphics, but only as a side effect of a Build option: Project page > Build >
  "New graphics for preplaced units" (the remake option, R8, PRJ-47 to PRJ-55). With the option off, every map unit
  shows the game's graphics. This is the "preview turned on in project settings" that Milestone remembered.
- With the option on, the view applies the project's units.dat, flingy.dat, sprites.dat and images.dat edits:
  unit -> flingy -> sprite -> image, subunit, Gfx Turns, Draw Function, Remapping and Iscript ID (so the first frame
  and the overlays). It does not apply the selection circle, sizes, placement box or elevation.
- The game makes preplaced units before the .dat edits run. So "what the game shows at start" and "what the edits
  look like" are two different pictures. The view must say which one it shows.
- Recommendation: a View toggle, **View > Graphics > Edited graphics**, apart from the Build option. On: every unit and sprite
  shows the project's edits. A unit that will keep the old graphics in the game (remake option off, or a PRJ-51 case)
  gets a small marker. Off: the game's graphics, as today with the option off.
- Smallest first version (section 10): the toggle, a cache key on graphics bytes only, the selection circle from
  sprites.dat, and a fix for kept units that take the edited draw function. No EUD decoding in v1.
- Static EUD writes at map start (SetMemory, SetDeaths to a .dat address, `act.prop.*` blocks in On map start) can be
  added later with a small decoder. CurrentPlayer, conditions and anything at run time stay out.

## 2. What the map view shows today

### 2.1 The path

- `buildScene` calls `syncMapUnitGraphics()` first (`apps/editor/core/map_scene.inc:701`).
- `syncMapUnitGraphics` (`map_scene.inc:1642-1675`): `on = activeProject() && pr->remakeUnits()`. With it on, it loads
  a second `UnitSprites` with the game's data, saves each unit type's game image and subunit image
  (`gGameUnitImage`, `gGameSubunitImage`), then calls `applyProjectGraphics(sp)` on the editor's own `UnitSprites`.
  With it off (after it was on), it loads the game's data again. Then it clears the animations, calls
  `shellRendererReloadImages()` and bumps `gUnitGraphics` (the Units palette's pictures).
- `applyProjectGraphics` (`apps/editor/core/project_build.inc:62-70`): `UnitSprites::applyEdits(sprites, images)` and
  `UnitSprites::applyUnitEdits(units, flingy)` from the Data workspace's tables.
- `applyEdits` (`src/sprites.cpp:198-210`): sprites.dat Image File; images.dat Gfx Turns, Draw Function, Remapping,
  Iscript ID (scripts loaded again). Only classic .dat sizes (`imageGrp_.size() == kImages`), never a mod.
- `applyUnitEdits` (`src/sprites.cpp:212-220`): units.dat Graphics and Subunit 1, flingy.dat Sprite. It clears the
  cached unit pictures.
- Per unit: `keepsGameGraphics(u)` (`map_scene.inc:184`) is true when the remake plan does not make the unit
  (`remakeMakesUnit`, `project_build.inc:94-122`, the same plan as Build). Such a unit uses the game's image id
  (`mapUnitImage`, `mapSubunitImage`, `map_scene.inc:185-186`).
- `addImage` (`map_scene.inc:130-176`) takes the draw function from `sp.drawFunction(image)` and the overlays from
  `sp.script(image)`: both from the edited `UnitSprites`.
- The renderer draws draw functions 2-7 (cloak), 8 (EMP), 9 (glow), 10 (shadow), 11 (not drawn), 12 (warp texture),
  16 (hallucination), 17 (warp flash) (`include/stardraft/scene.h:36-42`). Glow colors use images.dat Remapping
  (`src/sprites.cpp:1186-1195`).

### 2.2 Field by field (remake option on)

| What | Shows the edit? | Where |
| --- | --- | --- |
| Unit Graphics (flingy), Subunit 1 | Yes | `sprites.cpp:212-216` |
| Flingy Sprite | Yes | `sprites.cpp:217-218` |
| Sprite Image File | Yes | `sprites.cpp:199-200` |
| Image Gfx Turns | Yes | `sprites.cpp:202` |
| Image Draw Function | Yes | `sprites.cpp:203`, `map_scene.inc:136-139` |
| Image Remapping (glow table) | Yes | `sprites.cpp:204` |
| Image Iscript ID (first frame, overlays, idle animation) | Yes | `sprites.cpp:205-209`, `map_scene.inc:212-237` |
| Image GRP File | No, by design: SC:R does not take it (`sprites.h:363-366`) | |
| Sprite Sel.Circle Image and Offset | No | `selectionCircle`, `sprites.cpp:689-697` reads game values |
| Sprite Health Bar | No (the map view draws no health bar) | |
| Units Elevation Level | No | `UnitType::elevation`, `include/stardraft/units.h:122` (game data) |
| Unit Size L/U/R/D, Placement Box | No | `units.h:123-124`; `types_.load` from game data (`src/editor.cpp:93`) |
| Unit Direction | No | `unitDirection_` not in `applyUnitEdits` |
| Construction Animation | No (map units are finished) | |
| Unit name | Yes, always (not tied to the option) | `unitDisplayName`, `apps/editor/core/names.inc:30-37` |
| Player color | Map COLR only | `playerRgba`, `map_scene.inc:105-121` |

With the option off: only the name. The Data workspace's pictures always show sprites.dat and images.dat edits
(`dataSprites`, `apps/editor/core/data_model.inc:342-358`; DAT-101), but not units.dat and flingy.dat edits.

### 2.3 Defects found

- **A kept unit takes the edited draw function and script.** `mapUnitImage` gives the game's image id, but
  `addImage` and `SpriteSim` read the draw function, script and overlays of that id from the edited `UnitSprites`.
  When the edit is on the image itself (Draw Function 10 on the Marine's image), a unit that stays in the map (in a
  transport, an add-on link) shows the new look, but keeps the old one in the game. Same for the selection circle:
  `map_scene.inc:888` uses `sp.selectionCircle(type)`, which follows the edited flingy and sprite.
- **Map sprites (THG2) take the edits too.** `mapSpriteImage` uses the edited `UnitSprites`. The game makes map
  sprites before the .dat edits run, like preplaced units, and nothing remakes them.
- **Each .dat edit resets the graphics.** The key is `dataState().edits` (`map_scene.inc:1651`), so a change of a
  Marine's hit points clears all animations and frees all sprite textures (`Renderer::reloadImages`,
  `src/render/renderer.cpp:1059`). The textures load again within the 30 ms budget (RND-26), but it shows as a flash
  and the units start their idle again.
- **The option's tooltip is the only explanation** (`apps/editor/core/views_project.inc:388-393`, 5 lines). Users
  do not find the preview there (feedback #154).

## 3. .dat fields that change how a map looks

Grouped by cost. "Map" is the map view, "Pane" is the unit preview pane (section 6.3).

### 3.1 Done today, only needs the toggle (cost: low)

- units.dat Graphics, Subunit 1; flingy.dat Sprite; sprites.dat Image File.
- images.dat Gfx Turns, Draw Function, Remapping, Iscript ID (first frame, overlays, idle animation, shadow).

### 3.2 Small additions in `UnitSprites` (cost: low)

- sprites.dat Sel.Circle Image and Sel.Circle Offset (sprites 130 to 516): two more arrays in `applyEdits`
  (file offsets 0x997 and 0xB1A, `src/data/dat_schema.inc:103-104`).
- units.dat Unit Direction (offset 0x8C4): the facing of a unit with a fixed direction. One array in
  `applyUnitEdits`.
- images.dat Draw If Cloaked, Clickable: no effect on a still map. Leave out.

### 3.3 Needs an edited `UnitTypes` for drawing only (cost: medium)

- units.dat Unit Size (L/U/R/D) and StarEdit Placement Box: the Unit hitboxes overlay (`core/unit_hitboxes.inc`) and
  the footprint can show the edited box. Placement checks must stay on the game's values: the game places preplaced
  units with them. A second, edited `UnitTypes` copy used only by the overlays.
- units.dat Elevation Level: changes the draw order (ground, air). The view uses `UnitFlag::Flyer` for `d.air`
  (`map_scene.inc:330`). Elevation from the edited table, for drawing only.
- units.dat flags (Flyer, Building) touch placement and snap. Leave them on the game's values.

### 3.4 Not feasible or not worth it

- images.dat GRP File and the overlay files: SC:R does not use a changed GRP (comment at `sprites.h:363-366`).
- Draw function 11 (health bar) crashes the game; 14 is broken in SC:R; remapping is reported as not supported in SC:R
  (EUD documentation thread, https://staredit.net/381029/). The preview must not promise these (section 6.2).
- Weapons, orders, upgrades, techdata, sfxdata, portdata: no effect on a still map.
- Doodads: their sprites come from the tileset's CV5 and sprites.dat. A doodad sprite edit is a map sprite edit (the
  game made it before the edits), so it keeps the old look in the game.

## 4. Static EUD writes at map start (optional, later)

### 4.1 What exists

- `DatField::address(entry)` and `memoryRanges()` (`include/stardraft/dat_edit.h:44-52`, `src/dat_edit.cpp:191`) map
  each .dat field to its 1.16.1 address. A reverse lookup (address -> dat, field, entry, byte) is a sorted list of
  these ranges. There is no other EUD offset table: `src/data/eud_names.inc` holds names only.
- Classic triggers: `ClassicCondition::internal`, `ClassicAction::internal` (0x4353 "SC" = masked memory,
  `include/stardraft/classic_triggers.h:87,104`). `classicEud` (`src/classic_triggers.cpp:822-840`) only detects EUD
  rows. It does not decode the address.
- Block triggers: `act.prop.unittype`, `act.prop.flingy`, `act.prop.sprite`, `act.prop.image`
  (`src/data/trigger_blocks.inc:176-188`), with properties such as `Sprite.image`, `Image.drawingFunction`,
  `Image.iscript`, `Flingy.sprite` (`trigger_blocks.inc:649-662`). `trigPropertyDatField` maps some properties to
  .dat fields (`apps/editor/core/triggers_values.inc:350`). Categories: Definitions, On map start, On every trigger
  cycle (`include/stardraft/triggers.h:261,318`).

### 4.2 Decoding

- SetDeaths / Deaths: address = 0x58A364 + 4 x player + 48 x unit (unit and player wrap as unsigned 32-bit). EPD
  (extended player) uses the player field as the offset. Source: https://havonz.github.io/SCRMapDocs/What-is-EUD and
  https://staredit.net/221094/.
- Masked rows (0x4353): the mask limits the bytes written. Apply the masked bytes only.
- Then look the address up in the field ranges. A hit on a graphics field (section 3) becomes an edit for the
  preview. A miss is ignored.

### 4.3 What can be applied

- A classic trigger with no condition or only Always, owned by one player, with Set To (any number of owners:
  Set To gives the same value each time).
- Add or Subtract only when the trigger runs once: one owner and not preserved.
- A block `act.prop.sprite/image/flingy/unittype` in On map start, at the top level (not in an If, a loop or a
  Sequence), with number literals for the entry and the value.

### 4.4 What cannot

- CurrentPlayer (player 13) addressing: the address depends on who runs it. It can be solved only when one player
  owns the trigger and no Set Current Player came before. An embedded trigger engine is out of scope (Armoha's note).
- Any condition other than Always; Wait; a trigger cycle; values from variables, deaths or memory reads.
- epScript in scripts and linked files: no parser for the effects. Out of scope.
- Writes to non-.dat memory (palette, light level, the screen). "Brightness" in the feedback is likely the light
  level (SetLight-style EUDs); its address is not confirmed here (open question). `Renderer::setColorMap`
  (`include/stardraft/renderer.h:95-99`) could show a palette or light change later.

Each skipped write is listed with its reason (section 6.2), so the user knows that the view is not the whole story.

## 5. Timing in the game

- Preplaced units and map sprites: made before any .dat edit or trigger. They keep the old graphics unless the remake
  option remakes them (PRJ-47, PRJ-51).
- Units made later (by triggers, by training): the edited graphics.
- A static trigger write (section 4) also runs after the preplaced units are made. The same rule applies.

So the toggle shows the edits on every unit, and the marker shows which ones will not have them at start.

## 6. UX

### 6.1 The toggle

- **View > Graphics > Edited graphics** (command `view.editedGraphics`), shown only in an EUD project (UX-11, shown by context).
  Same item in the Units mode's View menu. No new panel (UX-10).
- Default: on in a project whose edits change graphics (`changedUnitGraphics` not empty, or a sprite or image edit);
  stored per project in the user's settings, like the Data pins (not in the project file).
  Note on UX-15: the old default is "game graphics" when the Build option is off. We treat the old behavior as a defect
  (the feature was hidden in a Build option; #154). This needs the owner's decision (open question 1).
- The Build option keeps its job (Build). Its tooltip loses the sentence about the map view.

### 6.2 What the user sees when a value cannot be previewed

- A unit that keeps the old graphics in the game: a small "old graphics" marker icon at its top-right (a new UiIcon,
  RND-54), drawn like the selection outline. Hover: the status bar says "In the game this unit keeps the old graphics.
  Turn on New graphics for preplaced units on the Project page." One line, no dialog (UX-20).
- A field that the view does not show (GRP File, Health Bar, draw function 11, remapping in SC:R): the Data form's
  field shows a dim "not shown on the map" chip at its end. Texts through the ui-text skill.
- Skipped EUD writes (later version): the Log lists them once per change ("Not shown: trigger 12 action 3, current
  player"). Not on the map.

### 6.3 Unit preview pane (In Fact Did's request, #69)

- Not a new window. The Data workspace's image player already plays a sprite with its draw functions over the map's
  ground (`stageGround`, `apps/editor/core/data_pictures.inc:369-402`), but only for draw functions that bend what is
  under them, and always for player 1 (`views_data_pictures.inc:169`, owner 0).
- Add two controls to the stage's bar: a player color picker (12 colors and the map's COLR colors; #23 extended
  colors when that exists) and a ground picker (the open map's spot, or a tileset's typical ground: dirt, grass,
  space, ...). The stage always draws the ground when one is chosen.
- The Units form's picture uses the same stage for the unit (base image, subunit, overlays) with the edits of all four
  tables (`dataSprites` then also applies `applyUnitEdits`).
- #69's minimap colors: one swatch row under the color picker (`UnitSprites::minimapColor`).

## 7. Code changes by file

- `include/stardraft/sprites.h`, `src/sprites.cpp`: `applyEdits` also takes Sel.Circle Image and Offset;
  `applyUnitEdits` takes Unit Direction. New `uint64_t graphicsKey(units, flingy, sprites, images)` (FNV-1a over the
  graphics fields only) and `changedImages(game, edited)` (image ids whose draw function or remapping differ).
- `apps/editor/core/map_scene.inc`: `syncMapUnitGraphics` reads the View toggle, not `remakeUnits()`. Its key is the
  graphics key, not the edit count. Keep the game `UnitSprites` (already loaded) and draw kept units and map sprites
  with it (image id, draw function, script, selection circle): a `UnitSprites& spritesFor(const Unit&)` helper used by
  `addUnitSprites`, `addImage`, `unitAnim` and the selection circle. The "old graphics" marker. `gAnims` cleared only
  for unit types whose look changed.
- `apps/editor/core/project_build.inc`: `applyProjectGraphics` unchanged; `remakeMakesUnit` also used with the remake
  option off (then: no unit is made, so every unit of a changed type gets the marker).
- `src/render/renderer.cpp`, `include/stardraft/renderer.h`: `reloadImages(const std::vector<int>& images)` frees only
  the images whose draw function or remapping changed. The full reload stays for the toggle.
- `apps/editor/core/map_commands.inc`, `menu_model.inc`, `ids.inc`: the command and its menu item;
  `apps/editor/core/app_settings.inc`: the per-project setting.
- `apps/editor/core/views_project.inc`: shorter tooltip for the remake option.
- `apps/editor/core/data_model.inc`: `dataSprites` applies units.dat and flingy.dat edits too.
- `apps/editor/core/data_pictures.inc`, `views_data_pictures.inc`: owner and ground pickers, ground always drawn.
- Later (EUD writes): new `include/stardraft/dat_preview.h`, `src/dat_preview.cpp` (library, no UI): address ->
  field lookup; scans of classic triggers and block triggers; output is edited table bytes plus a list of skipped
  writes with reasons. `stardraft-cli project-data --preview` prints it (for tests).

### Performance

- `applyEdits` with a new Iscript ID reads the scripts of 999 images again (`loadScripts`, no file reads after the
  first). It is fast; measure it in `render_bench` to be sure.
- The cost is the textures: with the graphics key, an edit of hit points does nothing. An edit of one draw function
  reloads one image. A switch of the toggle reloads all (as today).
- RND-36 (an edit under 50 ms, a frame under 16 ms) must hold. Add a KPI line: "Data edit that is not graphics: 0
  image reloads".

### Cache invalidation

- Key: project pointer + graphics key. The Data workspace's undo and redo, CSV import and paste all change the
  table bytes, so the key catches them without hooks.
- The remake plan cache (`remakeMakesUnit`) already keys on map revision, edits and free properties. Keep it.
- A tab switch (`gAnimsFor`) and the HD/SD switch already reset the images.

## 8. Spec rules (proposed)

- PRJ-55 (change): "The map view's Edited graphics (VIEW-72) uses the same plan as Build to mark the units that keep
  the old graphics."
- VIEW-72: In an EUD project, View > Graphics > Edited graphics shows every unit with the project's units.dat, flingy.dat,
  sprites.dat and images.dat edits: image, subunit, facing, draw function, remapping, iscript (first frame, overlays,
  idle) and selection circle.
- VIEW-73: A unit that the game makes before the edits run, and that the remake code does not make, has the "old
  graphics" marker while Edited graphics is on. Its hover text says why.
- VIEW-74: Map sprites (THG2) and doodads always show the game's graphics.
- VIEW-75: Edited graphics changes no placement rule, size check or snap. Placement uses the game's units.dat.
- VIEW-76: An edit of a value that does not change graphics does not reload images or restart animations.
- DAT-108: The image player and the unit picture have a player color and a ground. The ground is the open map's or a
  tileset's.
- DAT-109: A field that the map view does not show has a "not shown on the map" chip.
- Later, PRJ-105: The preview applies static writes at map start (section 4.3) and lists the writes it skips, with the
  reason. Build does not use this list.
- TRADEOFFS: TRD-47 "The preview shows the edits, not the first frame of the game", with the marker as the cost.

## 9. Tests

- `tools/tests/dat_test.cpp`: `applyEdits` with Sel.Circle Image and Offset; `applyUnitEdits` with Unit Direction;
  `graphicsKey` unchanged after a hit point edit, changed after a draw function edit; `changedImages` lists one
  image.
- Later, a new `tools/tests/dat_preview_test.cpp`: SetDeaths address math (player 0 unit 0 = 0x58A364; EPD), masked
  writes, a hit on images.dat Draw Function, a miss; Set To applied; Add in a preserved trigger skipped;
  CurrentPlayer with two owners skipped; a condition skipped; `act.prop.image` in On map start applied, in a loop
  skipped.
- Snapshot cases (`tools/sdl_snapshots.py`): `map-edited-graphics-on`, `map-edited-graphics-off` (a project with a
  Marine on another image and draw function 16), `map-edited-graphics-kept` (a Marine in a Bunker-linked case: the
  marker), `data-images-owner-ground`. `--check` that a hit point edit keeps the image count (no reload).
- `tools/kpi.py`: the new "non-graphics edit: 0 reloads" line.

## 10. Smallest first version

1. View > Graphics > Edited graphics, apart from the Build option, per project; on when the project has graphics edits.
2. The graphics key in place of the edit count (no flash on other edits).
3. Kept units and map sprites drawn with the game's `UnitSprites`; the "old graphics" marker.
4. Selection circle and Unit Direction from the edited tables.
5. Snapshot cases and the `dat_test` checks.

The preview pane controls (section 6.3), sizes and elevation (3.3) and EUD writes (section 4) come after.

## 11. Risks

- Users read the edited view as "this is the game". The marker is the only guard. If they miss it, they ship maps
  where preplaced units look old. Mitigation: the marker, and Build's Log already counts kept units.
- SC:R ignores some edits (remapping, GRP, draw function 14). The view shows remapping today. Check remapping in the
  game before 1.0; if SC:R ignores it, stop applying it.
- HD and Carbot art: draw functions on HD images follow the same renderer path, but the warp texture frames 0-3 are
  invisible in HD (https://staredit.net/381029/). Snapshots in SD and HD2.
- Two `UnitSprites` copies cost memory (the GRPs are per copy). Share the GRP cache, or load GRPs only in the
  editor's copy.
- The EUD decoder can show a write that a later trigger undoes. Keep it to section 4.3.

## 12. Open questions

1. Default of the toggle: on in a project with graphics edits (our pick), or off (UX-15's old behavior)?
2. Should the remake option be on by default in a new project, now that the view marks kept units?
3. Is "brightness" in #154 the light level, a palette write, or the game's gamma? Its address is not confirmed here.
4. Should static trigger writes (section 4) also feed Build's remake plan, so that a unit changed by a start trigger is
   remade too? Today the plan reads only the .dat tables.
5. Does SC:R take images.dat Remapping from EUD at all? The documentation thread says no.

## Sources

- EUD documentation thread (draw functions, remapping, HD notes): https://staredit.net/381029/
- What is EUD (death table, EPD): https://havonz.github.io/SCRMapDocs/What-is-EUD
- EUDs explained (deaths array layout): https://staredit.net/221094/
- images.dat tricks (draw function values): https://staredit.net/357217/
