# Research: select trigger values on the map

Status: research, 2026-12-08. No code is changed. Topic: feedback #116 (4 people), for 1.0.

## 0. The requests

- **#116 (Armoha and 3 more):** WC3 and SC2 editor style. Select a location argument by a click on the map's location
  layer. Select a preplaced unit for a CUnit argument. Helpers: the middle of a location or a unit, a rectangle from a
  location. Select points and areas on the map, not from dropdowns.
- **In Fact Did:** placed nuke dots in ScmDraft to read coordinates for texts and shapes, then typed them again. Wants
  to copy map coordinates into triggers.
- **GitHub #171:** a field that takes coordinates also gives a list of the map's locations. Done in v0.8.1 for
  Cosmonarchy BW (CMBW) commands: "a position can be a location of the map".
- **Related:** "Triggers linked to location" (Roadmap: Now). "Interactions between map editor and trigger editor for
  area/points/entities". A right-click on a preplaced unit makes a trigger that creates it. "Pop out the trigger
  editor" (#299 in the request; GitHub issue 299 is about the brush size, so this is the forum post, not that issue).

Word rule: UX-62 says "select (not pick)". The UI text is "Select on the map…". This report uses "map pick" only as
the name in code.

## 1. Today's flow, with file:line

### 1.1 Classic triggers page (classic maps, and CMBW)

- A value chip in the sentence: `CtPageHost`'s list calls `chipClick` (`apps/editor/core/views_classic_page.inc:960`),
  then `ctValueClick` (`views_classic_page.inc:571`).
- A list kind (unit, location, switch, ...) opens `ctPickValue` (`views_classic_page.inc:516`). It is a modal
  searchable list (`h.pickOne`, the SDL host `apps/editor/sdl_classic_triggers.inc:86`, `runListPick`).
- The location choices: `ctKindChoices`, `case ClassicKind::Location` (`views_classic_page.inc:89-92`). It lists the
  used locations and Anywhere, as `id + 1` with the name.
- The pick goes in with `ctSetValue` (`views_classic_page.inc:197`) and `h.buildEditor()`. `ctPickValue` reads the
  result with `std::stoul(picked)` (`views_classic_page.inc:533`). A text sentinel there would throw.
- The check of a location value: `ctIsChoiceOf` (`apps/editor/core/views_classic_triggers.inc:647-650`).
- The page edits a working copy (`SdlClassicTrigCopy`, `apps/editor/sdl_map_pages.inc:46`). Apply puts it into the
  map as one undo step (TRG-24). A copy with changes stays when the map changes. A copy with no changes is read again
  (`sdl_map_pages.inc:1214`).
- Classic triggers have no "one preplaced unit" value. Units are unit types. Points are locations only.

### 1.2 Cosmonarchy BW commands (CRIG lines in Comment actions)

- A value of a command: `ctCrigArgClick` (`apps/editor/core/views_crigs.inc:164`), then `crigEditValue`
  (`views_crigs.inc:47`).
- `area` and `position`: a list of the named locations, with "Type a value…" first (`views_crigs.inc:109-122`). Only
  locations that the mod can find by name are offered (`crigMapInfo(...).locations`). A name with spaces is quoted.
- A typed position is `(x y)` in pixels; a location means its middle (`src/mods/cmbw_crig_docs.inc:58`). The default
  value of a position is `(0 0)` (`src/mods/cmbw.cpp:2766`); of an area, `Anywhere` (`cmbw.cpp:2756`).

### 1.3 Triggers workspace (EUD blocks, projects)

- A value click: `trigEditParam` (`apps/editor/core/triggers_values.inc:96`). The value's type decides the picker
  (TRG-39).
- `TriggerPicker::Location`: a list of the used locations and the per-player location variables
  (`triggers_values.inc:256-263`). The value is `id + 1` as text (TRG-42).
- `TriggerPicker::UnitRef` ("one unit"): "the unit" (in For each unit), "the next created unit", unit variables, and
  **"Select on the map…"** (`triggers_values.inc:326-335`). This is the one map pick that exists today.
- A unit variable's default value: "Select another unit on the map…" (`triggers_values.inc:610-618`).
- Points have no type. The blocks with a point use two plain `Number` values named `x` and `y`
  (`research/data/trigger_blocks.json`): `act.unitorderxy`, `act.setloc`, `act.qgc.rightclick`, `act.qgc.ping`.
  `act.addloc` and `act.dilateloc` also have `x` and `y`, but these are distances, not points. All are typed in the
  value pop-out (`trigEditText`, `triggers_values.inc:383`; `ValuePopSpec`, `apps/editor/core/views_value_pop.inc:12`).

### 1.4 The map pick that exists (one unit)

- State: `TrigUnitPick gUnitPick` (`apps/editor/core/triggers_model.inc:677-684`).
- Start: `trigStartUnitPick` (`triggers_model.inc:686`). It goes to the Map workspace, sets Units mode, clears the
  palette pick, and says "Click the unit to use. Esc goes back to the triggers."
- Click: `trigUnitPickClick` (`triggers_model.inc:698`), called from the map's mouse down
  (`apps/editor/core/map_input.inc:341`). It uses `Editor::unitAt` (`include/stardraft/editor.h:466`) and writes
  `@<serial>` into the value (TRG-55), then goes back to the Triggers workspace.
- Cancel: `trigCancelUnitPick` (`triggers_model.inc:723`). Esc reaches it from the SDL view
  (`apps/editor/sdl_main_view.inc:788`), from `mapCancelStep` (`map_input.inc:1251`) and from cancelStep
  (`apps/editor/sdl_map_dialogs.inc:240`). VIEW-15 puts it first in Esc's steps.
- While it runs: no fill cursor (`map_input.inc:1165`), the arrow cursor (`map_input.inc:1205`), no mod mark
  (`apps/editor/core/map_mod_mark.inc:159`), no resize keys (`sdl_main_view.inc:780`).
- The build finds a picked unit at map start by type, owner and position (`src/triggers.cpp:3511`). Two units with
  the same three are an error (`src/triggers.cpp:1921`).

Gaps in the existing pick:

- The mode stays Units after the pick. The user's mode, tool and palette pick are lost.
- The checks before the pick in the mouse down run first: the stack list, Alt+click pipette, a hidden layer
  (`modeLayerHidden()`, `map_input.inc:339`), Terrain's off-map block. With Units hidden, the pick does not work.
- The keys still act on the map during the pick (Del deletes the selection, player keys, tools).
- The pick has no test.

### 1.5 Where the map and the triggers are

- One workspace shows at a time (`setWorkspace`, `apps/editor/sdl_pending.inc:20`). Triggers and the Classic page
  replace the map. The map shows only in the Map workspace (SHL-25, SHL-116).
- There is no split view and no own window for the triggers. Own windows exist only for palettes
  (View > Panels > Floating palettes, SHL-5, `apps/editor/sdl_palette_float.inc`).
- Floating cards (SHL-122, `apps/editor/sdl_floating_card.inc`) float over the map with a title, a close button and
  Esc. Overlays, Symmetry options, Mining simulation and Measure area use them.
- Locations draw only with View > Show locations or in Locations mode (`apps/editor/core/map_scene.inc:831`).
  Show locations is off by default (VIEW-6).
- The status bar shows the mouse's place as `x, y  (tile x, y)` (`apps/editor/core/palette_tools.inc:226`).
  There is no command to copy it.

### 1.6 The reverse direction (from the map to the triggers)

- No map object shows which triggers use it. The location menu (`apps/editor/core/views_map_menu.inc:31`) and the
  map menu (`views_map_menu.inc:236`) have no trigger items.
- Find in triggers (Ctrl+Shift+F, `apps/editor/core/views_trigger_quick.inc:122`) finds blocks by the words of their
  sentence, on both trigger pages. A location's name finds blocks that name it, but also other words.
- The References panel exists only in the Data workspace (`dataRefs`, `apps/editor/core/data_model.inc:418`;
  `views_data_refs.inc`; DAT-53, DAT-54). Rule: "Used by" lists go only in a References panel.

## 2. How WC3 and SC2 do it

- **WC3 World Editor.** A unit value in a GUI trigger has a "Select a Unit" button. It shows the terrain view, and a
  click on the unit sets the value. "Position of Unit" with that button gives a point from a preplaced unit.
  Sources: [Hive Workshop: Full menus and buttons tutorial](https://www.hiveworkshop.com/threads/full-menus-and-buttons-toturial.66096/),
  [TheHelper: Making starting wisps](https://www.thehelper.net/threads/making-starting-wisps-need-help-with-end-of-trigger.14652/).
- **WC3 references.** A preplaced object that a GUI trigger uses becomes a generated global, such as
  `gg_unit_hfoo_0013`. When no trigger uses it any more, the global goes, and code that still names it does not
  compile. Source: [Hive Workshop: gg generated global variables](https://www.hiveworkshop.com/threads/when-does-editor-create-or-remove-gg-generated-global-variables.324467/).
  StarDraft's `@<serial>` with the TRG-55 error is the same model.
- **SC2 Galaxy Editor.** A region value has a "Choose" button that finds and selects the region in the Terrain
  Editor. A value has a source: Value (the map's objects), Function, Variable, Preset. A point from a unit is the
  function "Position of Unit" with a unit value from the map. Source:
  [s2editor-guides: Trigger Module part 2](https://s2editor-guides.readthedocs.io/Classic_Tutorials/02_Trigger_Module/2/).
- **SC2 points.** Points are map objects that the user places in a Points layer; triggers use them by name. A point
  can be attached to a unit ("Attach To", Choose). Source:
  [s2editor-guides: Points layer](https://s2editor-guides.readthedocs.io/New_Tutorials/02_Terrain_Editor/023_Points_Layer/).
  Functions such as Center of Region make a point from a region
  ([Hive wiki: Regions and Points](https://wiki.hiveworkshop.com/index.php/Point)).

What to take:

1. The pick starts from the value's own control, and the map shows only for the pick (WC3, SC2).
2. The value keeps the object, not a copy of its numbers (a preplaced unit, a location). Derived values (the middle of
   a location, a unit's place) are functions of the object (SC2).
3. The link goes both ways: SC2's Choose also finds the region on the map.
4. A reference to an object that is gone is an error at build (WC3). StarDraft has this for units (TRG-55).

## 3. Design

### 3.1 One map pick with a kind

Make the existing unit pick general. Replace `TrigUnitPick` with a `MapPick` in a new core file:

```cpp
enum class MapPickKind { Unit, Location, Point, Area };  // Area: a location, or a new one drawn by a drag
struct MapPick {
    bool active = false;
    MapPickKind kind;
    std::wstring what;                       // the card's title: the value's label and its block
    std::function<void(const MapPickResult&)> done;  // fills the value (the caller's target)
    std::function<bool(int loc)> locationOk; // CMBW: only named locations
    // to put back after the pick:
    Workspace from; Mode mode; int tool, palette; bool showLocations;
};
```

- The caller gives the target as a callback. The EUD pane keeps its `{node, ref, param, inner}`. The Classic page keeps
  `{trigger index, kind, entry, param}` and checks that the entry and its type are the same when the pick ends.
- `MapPickResult` holds the kind, a unit serial, a location index, or a point `(x, y)` in pixels.

### 3.2 Where it starts (the value's pop-out)

The pick starts only from the value's own pop-out (TRD-14, UX-6): no new button in the sentence.

| Value | Where | Kinds offered |
| --- | --- | --- |
| Classic location | first item "Select on the map…" in the location list (`ctPickValue`) | Location, Area |
| CMBW `area` | first item in `crigEditValue`'s list, under "Type a value…" | Location (named only), Area |
| CMBW `position` | same place | Point, or a location (the mod takes its middle) |
| EUD Location | first item in the Location list (`trigEditParam`) | Location, Area |
| EUD per-player location default | the same item | Location |
| EUD one unit (UnitRef) | exists | Unit |
| EUD point (`x` and `y` of one block) | a "Select on the map" button in the value pop-out, as `wantsGame` does | Point; fills x and y |

Which number pairs are points comes from the data, not from the value names: a new block field in
`research/data/trigger_blocks.json`, `"point": ["x", "y"]`, on `act.unitorderxy`, `act.setloc`,
`act.qgc.rightclick`, `act.qgc.ping`. Not on `act.addloc` and `act.dilateloc` (distances). The value types stay
`Number` (TRG-I9: no change in saved files).

### 3.3 The pick on the map

- The workspace changes to Map. The mode that the kind needs is set for the pick: Units for a unit, Locations for a
  location or an area. Locations show for every kind (a point pick shows them too, so a click can see them).
- A floating card (SHL-122) at the top of the map: the card's title is the value and its block ("Location: Create
  units"), with Cancel. No help text in it (UX-20, TRD-15).
- The camera goes to the current value (its location or unit) and the current value has an outline. If the value is
  not on the map, the camera stays.
- The thing under the mouse that can be selected has a highlight (the smallest location under it, OBJ-67; the top
  unit, `unitAt`). A thing that cannot be selected (an unnamed location in CMBW, Anywhere) has no highlight, and the
  cursor is No.
- The status bar shows the mouse's place as always (`palette_tools.inc:226`).
- A click:
  - Unit: the unit under the mouse (`@<serial>`, as today).
  - Location: the smallest used location under the mouse (OBJ-67, never Anywhere).
  - Point: the map point under the mouse. With Options > Locations > Snap to the grid on, the point snaps to the grid.
    A click on a unit gives the unit's middle. Alt+click gives the middle of the location under the mouse.
  - Area: a click on a location selects it. A drag on empty ground draws a new location by OBJ-63's rules (first free
    slot, name "Location <n>", snap) and selects it. That is one map undo step.
- Esc, Cancel, a click on the rail or a tab, or a change of map tab: the pick stops and nothing changes.
- After the pick: the old workspace, mode, tool, palette pick and Show locations come back. The value is set as a
  normal edit (EUD: `trigChanged`, one undo step, TRG-53; Classic: `ctSetValue` into the working copy). The status
  bar says what was set ("Location: Base").
- During the pick the map's edit keys and tools do nothing. Only the camera (wheel, middle button, minimap, keys that
  move the view) and Esc work. The click goes to the pick before the stack list, the pipette and the hidden-layer
  check.

### 3.4 Triggers and map in different workspaces

Three ways:

- **A. Go to the Map workspace for the pick, then come back** (as the unit pick does now). Small. The user loses the
  view of the trigger for a moment, but the card names the value. Recommended for 1.0.
- **B. A map view inside the trigger pages (split).** Changes `computeLayout` (SHL-3) and needs a second map view
  with its own camera. Large. It also helps "see the trigger's locations while you edit". Later.
- **C. The trigger pages in their own window** (the "pop out the trigger editor" request). The map stays in the main
  window. Then the pick needs no change of workspace: the map in the main window takes the click. Floating palettes
  show that own windows work (`sdl_palette_float.inc`). Large, and it changes focus, menus and undo routing. Later.

The `MapPick` of A works for B and C too: only "go to the Map workspace" and "come back" change.

### 3.5 The reverse link (map to triggers)

- A location's right-click menu and a unit's right-click menu get **"Find in triggers"**. It opens Find in triggers
  (Ctrl+Shift+F) on the page of this map's triggers (Classic page in a classic map, Triggers workspace in a project),
  with only the triggers and blocks that use this object. A pick goes there (as Find does now).
- "Uses" means:
  - Classic: a condition or action value of kind Location equal to `index + 1`.
  - CMBW: a command value of kind `area` or `position` that names the location.
  - EUD: a `Location` value equal to `index + 1` (also a per-player location's values), a `UnitRef` value equal to
    `@<serial>`, a unit variable's default value.
- One pure function gives the uses: `trigUsesOf(const MapObjectRef&)` over the classic triggers, the EUD set and
  the CMBW lines. It has a unit test.
- Later: a References panel in the Map workspace's side column for the selected location or unit, with the same view
  as the Data workspace's (`DataRefsPage`), so that "Used by" stays in a References panel (DAT-54). The rows come from
  `trigUsesOf`.
- Later: on Delete of a location that triggers use, the status bar says how many triggers use it. The checker already
  gives the error for a missing unit (TRG-55). A location that is gone needs the same check (TRG-80 covers "a
  location on the map").

### 3.6 Copy coordinates

- The map's right-click menu gets **"Copy position"** in every mode. It copies `x, y` in pixels of the click point
  (the place where the menu opened). On a unit, it copies the unit's middle.
- The location menu gets **"Copy edges"**: `left, top, right, bottom`.
- Pasting `x, y` into the `x` value of a point (3.2) sets `x` and `y`. A CMBW position takes `(x y)`: the paste of
  `x, y` into its typed value makes `(x y)`.
- This answers In Fact Did's case without nuke dots. The pick (3.3, Point) is the faster way for one point; Copy
  position helps when the numbers go into a text, a shape, or an `.eps` file.

### 3.7 A trigger that creates a preplaced unit (later)

A unit's menu: "New trigger that creates this unit". EUD: a new trigger in On map start with Create units at a new
location around the unit. Classic: the same with a new location. It needs a new location for each unit, so the
location limit (255, or 64 in a classic map, OBJ-62) is a risk. Leave it for after 1.0, or make it a choice in the
first version only for EUD projects.

## 4. Code changes by file

Core (portable):

- `apps/editor/core/map_pick.inc` (new): `MapPickKind`, `MapPick`, `mapPickStart`, `mapPickClick`, `mapPickDrag`,
  `mapPickCancel`, `mapPickActive`, `mapPickHover`. Remembers and puts back workspace, mode, tool, palette, Show
  locations. Include it from `core.inc` before `map_input.inc`.
- `apps/editor/core/triggers_model.inc:674-728`: `TrigUnitPick` goes. `trigStartUnitPick` calls `mapPickStart` with
  kind Unit and a callback that writes `@<serial>`. Add `trigStartLocationPick` and `trigStartPointPick`.
- `apps/editor/core/triggers_values.inc`:
  - Location (`:256`): add "Select on the map…" (sentinel `"\x01map"`), call `trigStartLocationPick`.
  - Per-player location default (`:596`): the same.
  - `trigEditText` (`:383`): when the block has `point` and the value is its x or y, set `spec.wantsMap`. On it,
    `trigStartPointPick` writes both values (one undo step).
- `apps/editor/core/views_value_pop.inc:12`: `bool* wantsMap` in `ValuePopSpec`, a "Select on the map" button (as
  "From the game…"). Paste of `x, y` into a point value fills both.
- `apps/editor/core/views_classic_page.inc`:
  - `ctPickValue` (`:516`): for `ClassicKind::Location`, the first item "Select on the map…". Test the sentinel before
    `std::stoul` (`:533`).
  - New `ctStartLocationPick(h, pi)`: keeps the trigger index, kind, entry and param, and the def type. The callback
    checks them, then `ctSetValue` and `h.buildEditor()`.
- `apps/editor/core/views_crigs.inc:109-122`: "Select on the map…" for `area` and `position`. Location: the name
  (quoted with spaces); only named locations can be selected (`locationOk`). Point: `(x y)`.
- `apps/editor/core/map_input.inc`: in the mouse down, `mapPickClick` before the stack list, the pipette and
  `modeLayerHidden()` (`:330-341`). Mouse move and up for the Area drag. Cursor (`:1160-1206`): crosshair over a thing
  that can be selected, No over one that cannot. `mapCancelStep` (`:1251`) calls `mapPickCancel`. While
  `mapPickActive()`, the map's edit keys and tool keys do nothing.
- `apps/editor/core/map_scene.inc:831`: draw locations while a pick runs. Draw the hover highlight and the current
  value's outline.
- `apps/editor/core/map_mod_mark.inc:159`, `apps/editor/core/views_map_menu.inc`: `trigUnitPickActive` becomes
  `mapPickActive`. Map menu: "Copy position" (all modes), "Find in triggers" (unit, location), "Copy edges"
  (location menu, `:31`). No right-click menu during a pick.
- `apps/editor/core/views_trigger_quick.inc:122`: `trigFindRows` takes an optional filter (`MapObjectRef`) and shows
  only the rows that use it. The same for the Classic page's Find.
- `apps/editor/core/palette_tools.inc:226`: no change (the place text is reused).
- A new pure function `trigUsesOf` (core, with the trigger set, the classic triggers and the CMBW parser): in
  `apps/editor/core/triggers_model.inc` or a small `trigger_uses.inc`. If it can be free of the app state, put it in
  `src/triggers.cpp` and `src/classic_triggers.cpp` so that the tests can use it.

SDL program:

- `apps/editor/sdl_main_view.inc:780, 788`: Esc and the resize keys use `mapPickActive` / `mapPickCancel`.
- `apps/editor/sdl_map_dialogs.inc:240`: the same.
- `apps/editor/sdl_floating_card.inc`: the pick's card (title and Cancel), shown by `mapPickStart`, closed by the end
  of the pick.
- `apps/editor/sdl_pending.inc:20`: `setWorkspace` to another workspace or a tab change cancels a pick that runs
  (except the pick's own return).
- `apps/editor/sdl_shot_state.inc`: the shot state says when a pick runs, its kind and what it picked.

Data:

- `research/data/trigger_blocks.json`: `"point": ["x", "y"]` on the four point blocks.
- `research/gen_trigger_blocks.py`, `src/data/trigger_blocks.inc`, `include/stardraft/triggers.h`: the field in
  `TriggerDef` (`pointX`, `pointY`, or `-1`). Regenerate.

Docs:

- `docs/spec/triggers.md`, `docs/spec/map-view.md`, `docs/spec/map-objects.md`: rules below; code maps.
- `docs/dev/CONTROLS.md`: the pick's mouse and keys.
- `docs/help/` trigger pages: one sentence per value kind ("Select on the map…").
- `docs/user/CHANGELOG.md`.

## 5. Spec rules (proposals)

`docs/spec/triggers.md` (after TRG-111; or put TRG-112 next to TRG-55):

- TRG-112: A location value, a one-unit value and a point value can be selected on the map. Its pop-out has
  "Select on the map…". The page's own value list stays.
- TRG-113: During a selection on the map, the map shows only what the value can take. A click sets the value. Esc
  or Cancel leaves the value as it was. The workspace, the mode, the tool and the palette pick come back after it.
- TRG-114: A value selected on the map is one edit: one undo step in the Triggers workspace, a change of the working
  copy on the Classic triggers page (Apply puts it into the map, TRG-24).
- TRG-115: A point is two values of one block (the block's `point` in the data). A selection on the map sets both.
  The values are pixels. A click on a unit gives its middle.
- TRG-116: A Cosmonarchy BW area or position can be selected on the map. A location gives its name; a point gives
  `(x y)`. Only a location with a name that the mod reads can be selected.
- TRG-117: Find in triggers can show only the triggers that use one location or one preplaced unit. A use is a
  location value with its number, a one-unit value or a unit variable's default value with its serial, or a
  Cosmonarchy BW value with the location's name.

`docs/spec/map-view.md`:

- VIEW-72: While a trigger's value is selected on the map, a card over the map names the value and has Cancel. Only
  the camera and Esc work; the tools and the edit keys do nothing.
- VIEW-15 (change): "First it stops a selection of a trigger value on the map" (not only a unit).
- VIEW-73: The map's menu has Copy position: the map point of the menu in pixels as `x, y` (a unit: its middle).

`docs/spec/map-objects.md`:

- OBJ-93: The location menu and the unit menu have Find in triggers. It opens Find in triggers with the triggers
  that use the location or the unit (TRG-117).
- OBJ-94: The location menu has Copy edges: `left, top, right, bottom` in pixels.
- OBJ-95: In a selection of an area for a trigger, a drag on empty ground makes a new location by OBJ-63's rules
  and sets the value to it (one map undo step).

`docs/spec/UX.md` needs no new rule. It is UX-6 and UX-11 (one step away, in the pop-out).

## 6. Tests

Unit tests (no window):

- `tools/tests/trigger_test.cpp`: `trigUsesOf` finds a location in a block value, a per-player location's values and
  a CRIG-free set; a `@serial` in a UnitRef value and in a unit variable's default value. No false hit on a number
  value that has the same digits. The `point` field reads for the four blocks and for no other block.
- `tools/tests/classic_trigger_test.cpp`: the classic uses of a location (conditions, actions, `dest`), and none in
  a disabled entry's other values. A CMBW `area` and `position` with a quoted name.
- A test of the point text: `x, y` and `(x y)` parse and format, also with spaces and negative values (refused).

E2E (`tools/sdl_snapshots.py`, the testing exe, off screen; no sound, no focus, no user input):

- `map-classictrig-pickloc`: `--workspace classictriggers --classictrig <t:1:e>`, `--click` on the location chip,
  `--key Home --key Enter` (the first item), `--click` on a location of the map. The shot state
  (`shotClassicState`) has the new location in the entry, the workspace is classictriggers again, and the mode is
  what it was.
- `map-classictrig-pickloc-esc`: the same with `--key Escape`: the value is the old one, the mode is the old one.
- `project-trig-pickloc` and `project-trig-pickpoint`: `--workspace triggers --trigsel ... --trigpop n`, the item or
  the button, a click on the map. The shot state has the value(s); one undo step (Ctrl+Z gives the old values).
- `project-trig-pickunit-hidden`: Units hidden (View > Modes), then the unit pick: it still works (the defect in 1.4).
- `map-pick-keys`: Del during a pick does not delete the selected unit.
- `map-pick-area-draw`: `--drag` on empty ground: a new location, selected as the value; Ctrl+Z on the map removes it.
- `map-menu-copypos`: `--rclick` on the map, Copy position: `--clipboard` has `x, y`.
- `map-locmenu-find`: the location menu, Find in triggers: the quick picker shows only the triggers that use it.
- Picture checks of the card and the highlight (snapshot harness) for the usability check (UX-80).

## 7. Smallest first version

1. Generalize the unit pick into `MapPick` (Unit, Location). Put back the mode and workspace after it. Fix the order
   in the mouse down (hidden layer, stack list, pipette). Block the edit keys during a pick.
2. "Select on the map…" for locations: Classic page, EUD Location, CMBW `area`/`position` (location only).
3. Copy position in the map's menu.
4. Find in triggers from the location and unit menus (with `trigUsesOf`).
5. Tests: the unit tests of `trigUsesOf`, and the E2E cases for the classic location pick, Esc, and Copy position.

Then: the Point kind with the `point` data field (EUD and CMBW `(x y)`), the Area drag that makes a location, the
card's highlight polish, the References panel in the Map workspace, and the trigger that creates a unit.

## 8. Risks

- **Two undo stacks.** The Area drag makes a map undo step; the value is a trigger undo step (EUD) or a working-copy
  change (Classic). An undo of one leaves the other. Keep the Area drag for later, or make the trigger value point to
  a location that may be gone (the checker says so).
- **Classic working copy.** The page's indices must still point to the same entry after the pick. A copy without
  changes is read again when the map changes (`sdl_map_pages.inc:1214`). The callback must check the entry and its
  type, and drop the value if they changed.
- **State that comes back.** Workspace, mode, tool, palette pick, Show locations, a floating palette. A missed part
  changes the user's tools without a reason. The existing pick already does this (it leaves Units mode on).
- **Click order in `map_input.inc`.** Many checks run before the pick. A new check later can take the click before
  the pick. A test for each kind protects it.
- **Picked units move.** `@<serial>` is found at map start by type, owner and position (`src/triggers.cpp:3511`). A
  unit moved after the pick still works (the serial is kept); a deleted one is an error (TRG-55). Two units with the
  same type, owner and place are an error (`src/triggers.cpp:1921`).
- **CMBW names.** A location with no name, or with a name that the mod does not read, cannot be used. A rename later
  changes the trigger text (OBJ-68 does this for CMBW).
- **Words.** UX-62: "Select", not "Pick", in all texts. The existing label "Select on the map…" is correct.
- **Scope creep.** Split view and own windows (3.4 B and C) are large. They are not needed for the pick.

## 9. Open questions

1. A point click: snap to the location grid (Options > Locations > Snap to the grid), or always a whole pixel? Should
   a click on a unit give its middle, or only with a key?
2. Should the pick open the value's pop-out again after the click, so that the user sees the value and can press
   Cancel? Or set it at once (as the unit pick does)?
3. For the reverse link in 1.0: only the menu item "Find in triggers", or also the References panel in the Map
   workspace?
4. Should Delete of a location that triggers use ask first, or only say it in the status bar?
5. "Triggers linked to location" (Roadmap: Now): is it this reverse link, or a trigger that belongs to a location
   (made from the location's menu)? Ask the user which one.
6. The trigger that creates a preplaced unit: EUD only, or classic too (it uses a location for each unit)?
7. Is "pop out the trigger editor" (own window) a 1.0 goal? If yes, design the pick for it now (3.4 C).
