# Map objects

Units, doodads, sprites and locations of a map: how they are placed, picked, moved, copied and deleted, plus map
layers, the overlays panel, pathing and map protection. The terrain is in [terrain.md](terrain.md). The camera, the
mouse and undo are in [map-view.md](map-view.md).

## Purpose and users

The objects are what turns terrain into a playable map. Classic mappers (no EUD) use them all the time and they are
first-class users of this area: placement must be as safe as StarEdit's, and as fast as any editor they know. EUD
mappers use the same tools, and also need to bend the rules (units anywhere, stacked units, linked units, unit order).
Modders need the rules to follow the game data (units.dat, the tileset, a mod's unit table) and not fixed numbers.

The editor keeps every object in the map's own sections (UNIT, DD2, THG2, MRGN), so that StarCraft and other editors
read the same map. Layers, protected tiles and overlays are StarDraft's own and never change what the game reads,
except that layers are flattened into the sections.

## Behavior

### Units: defaults and data

- OBJ-1: A new unit gets the StarEdit defaults from units.dat: hit points, shields and energy 100 percent. A resource
  (minerals, a geyser) gets 1500 if its placement box is 32 pixels high or less, else 5000.
- OBJ-2: The valid-property bits of a new unit come from its type: Owner if the type is Non-Neutral, Shields if it
  has shields, Energy for a spellcaster, Resources for a resource container, Hangar for a Carrier or Reaver attack
  order. Hit points are always valid. A type that is not in the editor palette (Start Location) gets no valid bits.
- OBJ-3: The valid-state bits come from the flags: Invincible always, Hallucinated for non-buildings, Cloaked for
  cloakable, Burrowed for burrowable, In transit (lifted) for flying buildings.
- OBJ-4: A unit gets the smallest serial that no unit has, counting from 0. Many new units in one edit (paste, spray)
  never give one serial twice (`SerialCounter`).
- OBJ-5: A unit's place is its center in pixels, clamped to the map (0 to size minus 1).
- OBJ-6: While Options > Units > Snap buildings to tiles is on (the default value), a building snaps so that its
  placement box lies on the 32-pixel tile grid. Other units, and buildings with it off, keep their place. The snap
  applies to placing, pasting, moving and replacing.

### Units: placement rules

- OBJ-7: A placement check names its problems: out of bounds, bad type, unwalkable, unbuildable, overlaps a
  building, near resources, overlaps a unit, unit limit. The status bar shows the reason when a click places nothing.
- OBJ-8: A building uses its units.dat placement box. Every other unit uses its collision box. A box that leaves the
  map is out of bounds.
- OBJ-9: A ground unit must stand on walkable minitiles (VF4 flag). A building must stand on tiles whose CV5 group is
  buildable. Air units skip the terrain checks. A Terran building that is lifted off (flying building in transit) is
  an air unit.
- OBJ-10: Air units and ground units never block each other. Two air units block each other unless stacking is on.
- OBJ-11: A building may not overlap another building's placement box, also with stacking on. A building may not
  overlap a ground unit's collision box. A ground unit may not overlap another ground unit or a building.
- OBJ-12: Options > Units > Allow stacking (stacking) is off by default. With it on, only the rule that two
  buildings may not overlap stays.
- OBJ-13: Town halls (resource depots, and start locations) and resources keep 3 tiles (96 pixels) between their
  boxes, both ways. Options > Units > Enforce resource distance turns it off; it is on by default. The
  rule is between buildings only. It also holds with "Place anywhere" on, for all that places or moves units: a town hall
  or a resource nearer than that is refused. Shift held places it (OBJ-123). In Cosmonarchy BW maps, the Town Center Marker
  (unit 192) counts as a town hall here (`UnitType::townHall`): StarDraft's own rule, as the mod's data has no resource depot flag for it.
- OBJ-14: A start location blocks no unit and no unit blocks it. Two start locations keep out of each other. A mod's
  marker unit type (`blocksNothing`) blocks nothing and nothing blocks it.
- OBJ-15: With "Place only where valid" (the default value), a click on a place that fails the check places
  nothing. With "Move to nearest valid place", the unit goes to the nearest valid place within 320
  pixels (steps of 8 pixels, buildings 32 pixels, rings of growing distance, nearest first), else it is refused. With
  "Place anywhere", no check runs but the resource distance (OBJ-13), and terrain edits leave units alone.
- OBJ-123: While Shift is held, units and doodads are placed as with Place anywhere, units can be on other units, and the
  resource distance (OBJ-13) does not hold. The
  overlap check of doodads stays. While Ctrl (Cmd on macOS) is held, units, sprites and locations are placed with the
  opposite of their Snap to grid option, and doodads with the opposite of Auto convert to terrain (OBJ-124). Both keys
  together do both. It holds for a click, a drag, a paste, Spray and Fill, and for a drag that moves units, doodads, sprites
  or locations of the map. In such a move the keys count while the drag is under way and at the drop: at the press they
  change the selection (OBJ-21, OBJ-67). A moved doodad stays a doodad unless Ctrl converts it, so Ctrl does nothing there
  with Auto convert to terrain on. A location's new size and the arrow keys (OBJ-25, OBJ-26) do not follow these keys. The
  ghost at the mouse, the mark next to the mouse and the key hints show it. Tests: `map-place-keys-units`,
  `map-place-keys-doodads`, `map-place-keys-locations`, `map-drag-keys`.
- OBJ-16: With "Place anywhere" off, a terrain edit removes the units that it made unplaceable (units that were
  placeable before it). The status bar says how many.
- OBJ-17: The map's unit limit (Program options > Map: 3400 for standard maps and 1700 for EUD projects by default, 0 for none; Cosmonarchy BW sets its own) stops placing,
  spraying, pasting and Place map revealers when the map has that many units. The status bar names the limit.
- OBJ-18: By default (Program options: many start locations off) a player has one start location. Placing another for
  the same player moves the old one. A start location gets no symmetric copies in that case.
- OBJ-19: With symmetry on, placing a unit also places it at each symmetric place. Each copy is corrected or skipped
  by the same rules. The new units are selected.
- OBJ-20: A Terran add-on placed within 3 tiles of a free building of the same player (not lifted) goes on that
  building's add-on spot and is linked to it. An add-on that is moved off the spot is not linked.

### Units: selection, move and edit

- OBJ-21: A click on a unit selects it. Shift adds, Ctrl toggles. A drag on empty ground selects every unit whose box
  touches the rectangle.
- OBJ-22: With a unit type picked in the palette, a click always places (an air unit goes over a ground unit), and a
  drag keeps placing along the way as one undo step. Esc or the Select tool goes back to selecting.
- OBJ-23: Units on top of each other are a stack. A click picks the top one: the smallest box, then the unit placed
  last. A click again within 4 pixels on the selected unit of a stack selects the next one when the button comes up
  with no drag. Alt+click on two or more units opens the list of the stack.
- OBJ-122: Select > Stacked units in the map's menu (Units mode) selects every unit whose center is less than 8 pixels from
  another one's (air and ground units apart, no start locations). The view goes to the first when none of them is in it.
- OBJ-24: Map revealers are not picked while View > Map content > Map revealers is off: not by a click, a box, Select all or
  the list. They leave the selection. The map keeps them.
- OBJ-25: Arrow keys move the selected units (Units mode, not while pasting) by 1 pixel, Shift by 8, Ctrl by 16. With
  Options > Units > Snap units to grid on, a step is a grid cell. A building that snaps to tiles moves at least one
  tile. A move that does not fit is refused as a whole, unless "Place anywhere" is on; the status bar says so.
- OBJ-26: Arrow keys move selected sprites by 1 pixel (Shift: 8) and selected doodads by 1 tile (Shift: 4 tiles).
  With nothing selected, an arrow scrolls the map.
- OBJ-27: A move of selected units keeps their places relative to each other when all of them fit. Otherwise, with
  correction, each unit goes to the nearest valid place and a unit with none stays. A move is one undo step. A
  building's linked add-on moves with it.
- OBJ-28: When a move leaves an add-on off its building's add-on spot, the link is removed on both units.
- OBJ-29: Options > Drag to move objects is on by default. Off, a press selects and a drag moves nothing.
  Options > Units > Return dragged units to valid place is on by default.
- OBJ-30: The number keys give the selected units to that player (1 to 0 are Players 1 to 10, - and = are 11 and 12;
  the keys go by their place on the keyboard). Resources and critters (`staysNeutral`) keep their owner. The owner
  becomes valid. It is one undo step. With nothing selected, the key picks the player for the next placement.
- OBJ-31: Unit properties (double click, Enter) edits owner, hit points, shields, energy (percent), resources, hangar,
  position and the state flags. A field is on only where the unit's type allows it. With several units selected,
  only the values that the user changed go to all of them; the position changes only with one unit. It is one undo
  step.
- OBJ-32: Replace (the Replace tool, or Replace with in the menu) keeps serial, hit points, shields, energy and the
  state that stays valid, and keeps the resources of a resource. The owner stays if the new type is Non-Neutral, else
  it is Player 12 (neutral). A replaced unit that no longer fits is corrected. The whole replace is one undo step.
  With a click on one of several selected units, only the selected units change.
- OBJ-33: Link selected units joins two free units: a Terran add-on and a building of its type for the same owner, or
  two Nydus Canals. Both units point at each other by serial. It is one undo step.
- OBJ-34: The Units list shows the units in the map's UNIT order, with a search by the words of type and owner. The
  index column skips start locations (the game makes no unit for them). Dragging rows changes the UNIT order as one
  undo step; the selection stays on the same units.
- OBJ-35: Tools > Place map revealers puts one Map Revealer (unit 101) for each chosen player (Player 1 to 8) at the
  middle of each square of 8 tiles. A player that has a revealer at that place already is skipped. Revealers follow no
  placement rule except the unit limit. It is one undo step. Remove all map revealers removes those of every player.

### Copy, paste and delete

- OBJ-36: Copy stores the units as offsets from the group's average center. It clears links and related serials.
  The copy is one for all open maps, and a paste in another map skips unit types that map does not have.
- OBJ-37: After Paste, the copy follows the mouse. A click pastes it, another click pastes again, a drag pastes again
  each time the mouse is a whole copy away. A right click or Esc stops. One press with its drag is one undo step.
  With Snap units to grid on, the first copied unit with no snap of its own (OBJ-6) goes on the grid lines, and the other
  units keep their places around it, as in a drag.
- OBJ-38: A pasted unit goes as it is if it fits (or with "Place anywhere"), else to the nearest valid place with
  correction, else it is not pasted. The unit limit stops a paste. Symmetry pastes the copy at each symmetric place.
- OBJ-39: While a copy is on the cursor, R and Shift+R turn it a quarter turn, M and Shift+M mirror it, and the player
  keys give it to a player (units). R and M also act on a doodad or sprite copy on the cursor (`cursorTurnable`).
- OBJ-40: Cut copies the selection and deletes it. In Terrain mode, Cut puts null tiles in place and deletes the copied
  units too when Terrain copy includes units is on; this is one undo step.
- OBJ-41: Duplicate (Ctrl+D) is a copy followed by a paste. In Units and Terrain mode it needs selected units and
  switches to Units mode. In the other modes it copies the mode's selection.
- OBJ-42: Delete removes the selection of the active mode as one undo step. Deleting a unit removes the link of its
  partner.
- OBJ-43: Select all (Ctrl+A) selects every pickable unit, every doodad, every sprite that is not a doodad's overlay,
  every location except Anywhere, or every tile of the map, by mode.
- OBJ-44: Select same type (the right-click menu, also for one player's units) selects in the whole map, in place
  of the selection, and the status bar says how many.
- OBJ-45: In a protected map, Copy, Cut and Duplicate give the status message that the map cannot be copied from.

### Doodads

- OBJ-46: A doodad is a group of tiles in MTXM, an entry in DD2, and when its type has one, an overlay sprite in THG2.
  A doodad is placed centered near the click, snapped to tiles. Its tiles start at its DD2 center minus half its
  size, rounded to the nearest tile, a half tile up (doodadTileStart): SCMDraft writes a doodad 1 tile high at the
  top edge of its row, and its box and tiles are in that row (Discord feedback #342).
- OBJ-47: A doodad is refused when its type is unknown, it is off the map, it overlaps another doodad's footprint, or
  (with the terrain check on) the terrain under it is not the terrain dddata.bin asks for. The status bar gives the
  reason.
- OBJ-48: A doodad cell that puts no tile on the map needs nothing under it. A cell that needs a tile group also fits
  on another variant of the same piece. The top row of a doodad taller than one row is not checked.
- OBJ-49: Options > Doodads has three modes: Place only where valid (the default value), Move to the nearest place
  where it fits (within 8 tiles), Place anywhere. Place anywhere skips the terrain check only: the map edge and the
  overlap check stay.
- OBJ-50: A click places one doodad; a drag keeps placing as one undo step. With several doodads picked in the palette
  (Ctrl or Shift), each placed one is a random pick of them. Symmetric copies go where they fit.
- OBJ-51: Spray and Decorate put a doodad only where its tiles fit, its own terrain is under it, and it overlaps no
  doodad. Decorate puts at most one in each square of the chosen spacing (OBJ-105: its options). It is one undo step.
- OBJ-52: A doodad is picked by the tile under the pixel, and only where the doodad has a tile.
- OBJ-53: Delete removes a doodad's entry and overlay sprite; its tiles give way to the terrain under it (TILE).
  Convert to terrain keeps the tiles as placed tiles and removes the entries; the overlay sprites stay as sprites.
- OBJ-124: With Options > Doodads > Auto convert to terrain on (the default value is off), each doodad that is placed,
  pasted, sprayed or filled becomes placed tiles at once, as Convert to terrain (OBJ-53) makes them, in the same undo step.
  Decorate and a paste of terrain still make doodads. A drag of a doodad converts it only with Ctrl (OBJ-123).
- OBJ-54: Moving doodads is all or none: each moves by the same step, with the same rules as placing. After a move
  the moved doodads are the last ones of the list.
- OBJ-55: Painting terrain over doodads keeps them by default (Options > Doodads > Keep doodads under painted
  terrain): their tiles go back over the new terrain, where the new terrain still fits the doodad (TER-44). Off, they
  are removed. A tile placed over a doodad (Tile, Custom) removes it.
- OBJ-56: A doodad cannot be turned (its tiles face one way). Its mirror image (left and right, top and bottom, or a half
  turn) is the doodad that faces the other way (`DoodadTypes::mirrored`): of the same group and size, walkable and high
  where the mirror image is (90 % of the minitiles or more), the nearest art where several are. A doodad that has no such
  doodad stays as it is. A cell that only one of the two has a tile in does not count (a tenth of the cells at most). A
  pair whose art is a row apart in its frame (left and right) goes a tile lower or higher, so that the ground is the exact
  mirror image. Symmetry copies, the spray, pastes and M use it. M on a terrain copy drops the doodads
  that have none; R on a terrain copy drops all its doodads.
- OBJ-120: The doodad to place shows at the mouse as it would be on the map (its tiles and its overlay sprite). Each of its
  tiles is green where it fits. It is red with a cross where it is off the map, on other terrain than it needs, or on
  another doodad's tile. The box around the doodad is green when all of it fits, else red. Where it fits, each symmetric
  copy that the click places shows the same way. Pasted doodads and doodads that a drag moves show the same tiles.
- OBJ-57: Replace with puts the new doodad where the old one was when it fits there. Else the old one stays.

### Sprites

- OBJ-58: A map sprite is a THG2 entry: a sprites.dat sprite (draw as sprite) or a unit's sprite (flags 0). A place off
  the map is refused. Symmetry places copies. Copy and paste keep the kind (sprite or unit's sprite) and Disabled; so do a
  doodad's copy, a terrain copy with doodads and a resize of the map. Tests: `map-paste-objects-installation`, `map-paste-objects-space`.
- OBJ-118: What Disabled does in the game: a plain sprite (DrawAsSprite) ignores it, so the Inspector and Sprite properties show it
  there only when it is set. A door is open and units walk through it; a trap stays hidden and never attacks (an enabled one is
  hidden too until an enemy is near, so the map shows both in the same way); any other unit cannot move or attack, and units walk
  through it.
  A unit whose script has no animation 15 can stop the game when the map starts: the tooltip says so, and Check
  map lists such sprites and can enable them (one undo step). Test: `map-check-disabled`.
- OBJ-117: The Inspector has Disabled for the selected door and trap doodads (`Editor::setDoodadsDisabled`: the overlay's THG2 flag
  and the DD2 byte, one undo step). A moved doodad keeps the state.
- OBJ-59: A sprite is picked as the nearest within 24 pixels. A doodad's own overlay is not a sprite of its own here:
  it is not picked, not selected by Select all, and not in Select same type.
- OBJ-60: Sprite properties edit owner (player color), X, Y and Disabled. The type stays (use Replace with). With
  several sprites selected, owner and Disabled go to all and the place only to a single sprite. A place off the map is
  not taken. It is one undo step.
- OBJ-61: Sprites play their animations only while View > Graphics > Animate sprites is on (the default value is off).

### Locations

- OBJ-62: A map has as many location slots as its MRGN section has entries: 255 in a new map (64 in a classic map). Location 64
  (slot 63) is Anywhere: it is not in the list, always covers the whole map, and keeps its edges.
- OBJ-63: A drag in empty ground makes a location of at least 8 by 8 pixels in the first free slot, named "Location
  <n>". With no free slot, the status bar says so. With Options > Snap locations to grid on (the default value),
  edges go to the grid.
- OBJ-64: Shift while drawing makes an inverted location: right left of left, or bottom above top. It holds air
  units only and is drawn red. A move or a resize keeps it inverted on the same axes.
- OBJ-65: Location properties takes the edges as typed: left more than right, or top more than bottom, makes the
  location inverted on that axis (the Type list sets it too). An edge below 0 is refused. Without typed edges (an edit
  by a rectangle), right must be more than left and bottom more than top, and edges are clamped to the map. Name, edges
  and elevations are one undo step.
- OBJ-138: A location's ID is its slot from 1, as triggers and scripts give it. The lists of the locations show it before the
  name (`5 • Bridge`), and their filter finds it. Location properties and the Properties panel show it too.
- OBJ-139: A drag of a row in the Locations list (the grip at its left) changes the location's ID: it takes the slot of the row
  where it goes, and the ones between them each go one used slot the other way. The slots in use stay the same, and Anywhere
  stays 64. Everything that has the number follows in the same undo step: classic triggers, dynamic triggers, and hidden locations. In an
  EUD project triggers.json follows too, with each step of its undo history, and numbers in epScript blocks where a known
  function takes a location. The triggers save by themselves, so the map is saved with them, also after Undo. The user's
  own scripts do not change: the status bar names the ones that use one of the numbers. A number that a trigger computes (a loop from
  one ID to another) cannot be found. The drag needs the list in the order of the numbers, with no search. A
  shared map, a protected map and triggers that cannot be saved refuse it. The map's history keeps the order, so a restore
  gives the triggers the numbers of then (`Editor::moveLocation`, `Editor::locationOrder`).
- OBJ-66: The six elevations are checks. A checked elevation is in the location. In the file, a set bit excludes the
  elevation; bits 6 to 15 stay as they are.
- OBJ-67: A click picks the smallest location that holds the point (never Anywhere). Ctrl or Shift on a location toggles
  it in the selection, Alt and a drag selects by a box. The selected locations move, copy and delete together; the
  selected one resizes.
- OBJ-68: Renaming a location changes its name string; in a Cosmonarchy map it also changes the old name in trigger
  comments, in the same undo step. Delete empties the name string and clears the slot.
- OBJ-69: A pasted location is whole (size, inversion, elevations). It keeps its name when no location
  of the map has it, else the name gets " copy" and the lowest number no location has (`pastedLocationName`). The pasted locations are selected; the paste is one undo step.
- OBJ-100: The location's menu has Find in triggers. A unit's menu has Find unit type in triggers, and in an EUD project
  also Find unit in triggers (this one placed unit: a classic trigger cannot name one). Each opens Find in triggers on the
  map's trigger page (the Classic triggers page in a classic map, the Triggers workspace in a project) with only the
  triggers that use the location, the unit type or the unit (TRG-139).
- OBJ-101: The location's menu has Copy edges: "left, top, right, bottom" in pixels.
- OBJ-102: The location's Find in triggers item shows how many triggers use the location: "Find in triggers (3)…".
  It counts the triggers that its Find lists (a classic map's triggers, an EUD project's triggers).
- OBJ-103: With a mineral field among the selected units (Mineral Field Type 1 to 3, units 176 to 178), the map's menu
  has Randomize mineral fields: each selected mineral field gets one of the three types at random (their place and
  resources stay). It is one undo step.

### Layers

- OBJ-70: The map's sections are always the flattened Background and layers. The layers are two files in the map's
  archive (`stardraft\layers.bin`, `stardraft\layers-base.bin`). They are saved with the map and each undo step holds
  them.
- OBJ-71: The active layer takes what the map's tools do: after each edit, the changed corners, placed tiles and objects
  go into it, and the map is flattened again with the terrain fitted to the layers. An edit that changes only tiles (a
  variation, the Tile brush) goes into the layer also where the tile is one that the terrain there can have. Terrain
  painted over a layer's placed tile replaces it.
- OBJ-107: When a map with layers opens, the Background takes the tiles that the map shows where the Background shows
  (`Editor::layerBaseShown`): older versions did not put variations into it.
- OBJ-108: A map whose last layer goes (deleted or merged) has no layers: their files go too. A map that opens with only
  a plain Background in them opens without layers.
- OBJ-109: Map layers (the mode, its side bar tab, its commands and the Layer list) shows for a map that has layers. For
  the other maps it is hidden and off, until Program options > Map > Map layers is on (`mapLayersShown`).
- OBJ-72: A layer has no size: its terrain and objects can be outside the map. They are not in the sections, and the
  camera can go to them. An object outside the map stays in its layer.
- OBJ-73: A locked layer is not changed: the edit is taken back and Redo does not give it. A linked duplicate is always
  locked. The Background cannot be renamed, moved or deleted.
- OBJ-74: A new layer is named "Layer <n>" with the lowest free number. Merge down puts a layer into the one under it.
  Each change of the layers is one undo step.
- OBJ-75: A layer's opacity changes only the view; the map does not change. File > Export flattens the layers and
  leaves out the files that "keep in export" turned off.

### Elements

- The Elements mode of a map in an EUD project puts texts, buttons, icons, boxes and pictures on the map: TRG-346 to TRG-354 in `triggers.md`.

### Map notes

- OBJ-127: Map notes are lines, shapes, texts and images that the user puts over the terrain to plan the map. The Notes mode
  (Shift+D, the pen in the mode bar) makes and changes them; they show over everything on the map in every mode, until
  View > Map content > Notes (also on the Display card and in the Notes panel) hides them. They never change the
  terrain, and the game does not read them.
- OBJ-128: The notes are one file in the map's archive (`stardraft\map-notes.json`, FMT-95). They are saved with the map,
  its images in files next to it, and each change is one undo step (a drag of a slider in the panel is one too). Resize and move of the whole map move them
  with the terrain. An export leaves them out, unless "keep in export" is on for the file.
- OBJ-129: The tools are Select, Brush, Erase, Line, Contour, Polygon, Rectangle, Ellipse and Diamond (each also filled)
  and Text, with the keys and the Shift rules of Terrain's tools. The panel has the color, the thickness, how much of the color is
  inside a closed shape, and a text's size, background and shadow. It shows only those that the selected notes have, or with none
  selected the ones that the tool uses (Select: none). They are for the next note and for the selected ones,
  and stay after StarDraft closes. Alt+click uses the color of a note; Alt+wheel sets the thickness, the Erase brush size or the text size.
- OBJ-130: The lines, the shapes and the Erase brush repeat with the map's symmetry. Each copy is a note of its own. Texts and
  images have no copies.
- OBJ-131: Erase cuts the part of a line that is under it. A closed shape becomes an open line, and loses its fill. A
  text that it touches goes. Images, hidden notes and locked notes do not change.
- OBJ-132: A text is typed at its place on the map: Enter makes a new line; Esc, Ctrl+Enter or a click on the map ends
  it. An empty text is deleted. It has a shadow, or a background in its color with black or white letters. Zoomed out, a new text gets
  a size that is readable at that zoom.
- OBJ-133: Select picks a note by a click or a box; a drag or the arrow keys move the selected notes. Cut, copy, paste,
  duplicate, delete and Select all work on them; the copied notes can be pasted into another map.
- OBJ-134: Notes that a newer version of StarDraft made are kept in the file and not shown or changed.
- OBJ-135: An image comes from the + button in the Notes panel, Add image in the map's menu, or a picture file dropped on the
  window in Notes mode. It goes under all the notes, centered, in the largest size that fits the map, with the last transparency that
  the user set (50% at first; 0% is solid, 100% is invisible). A corner of a selected image changes its size with its
  proportions (Shift: without them); Fit to map gives it the map's size. It can be a PNG, JPEG, BMP or GIF file; a file that
  cannot be added opens the Log with the reason.
- OBJ-136: The Notes list in the panel has a row for each note, the top one first: a click selects (Ctrl and Shift as in
  the other lists), a drag changes the order, F2 renames. Bring to front and Send to back are in the note's menu.
- OBJ-137: The eye in the list hides a note for this user only (map data, FMT-93): no undo step, and the file's notes do not change.
  The lock is a part of the note: a locked note is not picked, moved, resized, erased or deleted. Its look can change when
  the list selects it.

### Overlays

- OBJ-76: Overlays are views only. No overlay changes the map or adds an undo step.
- OBJ-77: The Display card (View > Display > Display options, the eye in the tool bar) lists every overlay as a row
  with an eye, in groups. An overlay that is on shows dots with its colors. The mouse over a row shows the overlay
  at once; a click keeps it. Each eye runs the overlay's own command, so the card, the menu and the keys agree.
  While an overlay is on, the eye in the tool bar has a dot, so that a map that looks wrong (all dark under the fog of
  war) shows the cause (`anyOverlayOn`).
  The first row, with no group heading, is Grid (View > Show grid): while the grid shows, a drop-down under it sets its size (the
  sizes of View > Grid, then Custom...). The grid is not an overlay for Turn off all and the dot.
  Then Map content (VIEW-79): Terrain, Doodads, Sprites, Units, Start locations (under Units) and Locations, each with
  its eye; they are not overlays for Turn off all and the dot. A card taller than the map's area scrolls (the wheel, the
  bar at its right).
- OBJ-78: The terrain views (walkable, height, blocks view, buildable, creep, cover, doodad tiles, tiles outside the
  isometric terrain) show one at a time; a new one replaces the one on.
- OBJ-79: View > Display > Turn off all overlays turns off the town areas, fog of war, resource zones, psi power, unit
  collision boxes, pathing, pathing problems, terrain flags and ranges.
- OBJ-80: The ranges of the selected units (sight, target acquisition, ground weapon, air weapon, detection, psi field)
  are one check each, in Units mode.
- OBJ-81: Blocked town hall areas and Blocked resource areas show the OBJ-13 zones: the box of each resource grown by 3
  tiles, and the box of each town hall and start location grown by 3 tiles
  (in Cosmonarchy BW maps, each Town Center Marker too).
- OBJ-82: Psi power draws a dashed ellipse round each building that needs power: light blue when a Pylon of the same
  player powers it, red when none does. A Pylon's field is 16 by 10 tiles with cut corners. Cosmonarchy BW maps have
  no marks.
- OBJ-83: Unit collision boxes draws each unit's units.dat box. It is off by default.
- OBJ-121: Unit warnings (View > Map content, and the Display card; on by default, kept in the settings) puts a yellow warning
  triangle over each unit that the game leaves out when the map starts ("Unit unplaceable"), and the status bar says why for
  the selected unit. The rule is the game's, not StarEdit's (`unitsNotCreated`): a unit whose box is partly outside the
  map, or a ground unit whose box touches ground that it cannot walk on (the last row of tiles and five tiles at each end of the
  row above count as such), unless it overlaps an earlier unit and its center is walkable. Buildings on any ground, units on units
  and air units have no warning. Traps and doors were not tested and have none, and Cosmonarchy BW maps have none.
  The menu of a unit with a triangle has Hide unit warnings: it turns Unit warnings off for this map (VIEW-131).
  Program options > Map > Unit warnings (on by default, the setting `ShowUnitWarnings`) turns them off on every map, also on
  maps that have them on. View > Map content > Unit warnings is then gray, and each map keeps its own choice for later. The
  status bar still says why for the selected unit.
- OBJ-84: Stars in space (View > Graphics) is on by default and draws the game's parallax stars over tiles that are all space.
- OBJ-85: The Measure tools are read only: their marked tiles are not in the map's undo (TER-121).

### Pathing

- OBJ-86: The walk grid has one cell for each 8 by 8 minitile. A cell is walkable when the tileset's VF4 flag says so
  and no ground building or resource covers the cell's middle. Start locations and mobile units are not obstacles.
- OBJ-87: Path unit size is Small (2 cells, 16 pixels: the Zergling's box), Medium (4 cells, the default: the Dragoon's
  and the Siege Tank's box) or Large (5 cells: the Zerg Ultralisk's box is 38 by 32 pixels). A path goes
  only where a square of that size is walkable. Paths are A* on 8 directions with no cut corners.
- OBJ-88: A town area is the buildable tiles that join the town hall's tiles and that no building or resource covers, at
  most 12 tiles from the town hall.
- OBJ-89: The pathing analysis runs on a worker thread on copies of the map's data when the map's revision changes.
  The map shows the last result until the new one is ready.
- OBJ-90: Pathing regions and connected areas follow the game's regions. Scenario > Check pathing lists nooks and
  crannies; a pick marks the place and suggests a fix for it (OBJ-140).
- OBJ-96: Pathing problems (View > Display > Pathing, Ctrl+Shift+L, V) marks the pathing nodes where a unit's units.dat
  collision box does not fit. A node is the middle pixel of its region's center tile. The box at pixel x covers the
  pixels x - left to x + right; it fits when each minitile under it on the map is walkable. It is a model of the "vortex" (units
  in collision that loop at a node), not a test in the game.
- OBJ-97: A node that the box does not fit is High when the box fits within 4 minitiles of it in its region (or the
  node is not on its region's walkable ground), else Low. Info: the box fits, but a larger box does not. The overlay
  shows High only by default; "Show low-risk nodes" shows Low and Info too.
- OBJ-98: The unit sizes come from units.dat: one entry for each different box of the ground men of a race (not
  buildings, heroes or flyers), largest first, named by the unit with the lowest id. The default is the Zerg
  Ultralisk; "All unit sizes" marks a node by the highest grade of all the boxes. The choice is in the overlay's row of
  the Overlays card while the overlay is on. It is a view setting, not in the map.
- OBJ-99: The nodes are made with the regions on the worker thread (OBJ-89), for all the unit sizes at once. On the
  map's right-click menu, "Select tiles at node" puts the tiles under the unwalkable minitiles of the
  node's box into the terrain selection (Terrain mode). It changes no tile.
- OBJ-140: StarDraft suggests a terrain change for each kind of pathing problem but "too many regions": a pick in Check
  pathing's list, or "Suggest pathing fix" on the map's right-click menu (on a red node of Pathing problems, or on a
  problem that Check pathing marked). The Pathing fix card gives up to 3 suggestions, the least visible first. The map
  shows the suggested tiles, a frame around each, and the pathing after them; Preview off shows the map as it is. Some
  such places are on purpose, so the map changes only with Apply, as one undo step.
- OBJ-141: A suggestion takes its problem away and makes no kind of problem, and no unit size's High nodes, more frequent
  on the map. No start location loses its way to another one or to a resource, or gets one that is more than 64 pixels
  longer. Only a fix for a "small units only" or a closed passage can make a new or shorter way. It uses tiles of the
  tileset that look like the old one and join the tiles beside it, with no new ground level and no new building ground. It never
  changes a tile under a doodad, a ground unit or a start location, or a protected tile. The search runs on a worker
  thread; a change of the map closes the card.

### Map protection

- OBJ-110: Map properties > Import from map takes settings from another open map (with its edits that are not saved) or from a map
  file: the title and description, the players and forces, and for a Cosmonarchy BW map the establishing shot with its
  pictures and fonts (the map's own shot and its files go). A part that the other map does not have is gray. The ticks
  are kept. All in one undo step. A StarCraft map keeps its own race where the other map has one that only the mod
  has. Between a StarCraft and a Cosmonarchy BW map, a color from number 12 stays as it was (the two have other colors
  there). An import with no change takes no undo step. A protected map cannot be the source. Tests: `map-import-settings`, `cmbw-import-settings`, `editor_test`.
- OBJ-111: A change of the title, the description or a force's name changes only that text: a string that another field uses
  too stays, and the field gets one of its own. An empty text takes no string. Test: `editor_test`.
- OBJ-112: A unit's menu on the map has Create location: a new location as large as the unit's collision box, at the
  unit. The mode and the selection stay.
- OBJ-113: Each location has a small + at its center, when the location has room for it on the screen.
- OBJ-114: The eye at the right of a location in the Locations list hides it or shows it again; on a selected location, it does
  so for all the selected ones. The eye shows under the mouse, and always while the location is hidden. It does not select. Hide and Show in a location's menu (on the map, or in the
  list) do the same. The map does not draw a hidden location and a click does not find it. The list keeps it, with its name
  dim. A selected location shows. Anywhere has no eye. View > Map content > Hidden locations shows them all while it is on.
  The map's data keeps which are hidden; hiding is no change of the map and no undo step.
- OBJ-126: A location with an edge more than a map's length outside the map does not show on the map, and a click does not find
  it, as a hidden one: a map protection writes random numbers in the locations, and their fills together hid the map.
  The list keeps it with its eye off; a click on the eye shows it, and the map's data keeps that.
- OBJ-115: The Inspector (View > Panels > Inspector, shown by default) is a panel beside the map with the properties of what is
  selected: units, a location, sprites, doodads, a terrain selection or an element (TRG-350). A changed value applies to every selected thing at
  Enter or when the field loses the keyboard, a list or a check box at once; each change is one undo step. A value that the
  selected things do not share shows as Mixed, and stays as it is in each of them until the user gives one. A row shows
  only when a selected thing can have the value. Over a live game or an earlier state it only shows.
- OBJ-116: With nothing selected, the Inspector shows the map: its name, size and tileset, the players with their number of
  units (a click goes to the start location, or to the first unit), the mineral fields and geysers and what they hold. It
  does not judge the map.
- OBJ-125: Edit properties, under the Inspector's rows, opens the properties of what shows: Unit properties (all selected
  units), Location properties (one location), Sprite properties (all selected sprites), and with nothing selected the Map
  properties page. It stays in view when the rows scroll. It does not show where there is no such window (doodads,
  tiles, several locations), nor over a live game or an earlier state.
- OBJ-91: A map that uses the protection tricks of Chkdraft's rules opens as view only. It cannot be saved, exported or
  copied from, in the program and in stardraft-cli. The log and status bar give the first rule it breaks. Test: `map-protected-open`.
- OBJ-92: Protected terrain (View > Map content > Protected terrain) is a set of tiles that no terrain edit changes. It is
  in the map's data in the map file (FMT-93), not in the sections the game reads. It has undo steps.
- OBJ-104: The doodads pinned to the top of the Doodads palette are in the map's data (FMT-93). A pin, an unpin and a move
  of a pin are each one undo step ("Change the pinned doodads"), and a save keeps them. A `.chk` map and a protected map
  have no pins.
- OBJ-105: The Decorate card (OBJ-106) sets Decorate's doodad filter and placement, and the quick items (A few,
  Some, Many) use them with their own spacing. The filter takes a doodad by the flags of its own tiles: walking (all,
  part or none of its minitiles walkable), buildable (no tile group unbuildable), blocks view, provides cover, an
  overlay, an overlay unit, and a largest size. Each flag is Any, Only or Never. The placement is Anywhere, near the
  edges of walkable ground (at most the edge distance), away from them (all tiles walkable, at least the edge
  distance), or only on unwalkable ground; the edges are those of the terrain before Decorate (a tile is walkable with
  8 or more walkable minitiles). The start locations and the resources keep the chosen tiles clear. The seed is new
  each time, or the same one. The options are in the settings (Decorate/...). Decorate is off while no doodad passes
  the filter. Anywhere places the same doodads as Decorate before the options (the same seed).
- OBJ-106: Tools > Decorate terrain > Options and the map's menu (Terrain: Decorate selection or Decorate map;
  Doodads: Decorate map) open the Decorate card, a floating card over the map. Its numbers (largest size, edge distance,
  spacing, the clear tiles) are sliders. Its list has the doodads that pass the filter, each with a check box; Decorate
  uses only the checked ones (All that pass checks or unchecks them all; the list is for the map's tileset, kept until
  the program ends). The area is the terrain selection, else the whole map, and follows the selection while the card
  is open. While Preview is on (kept in the settings), the doodads are on the map: after each change the last preview
  is taken back (undo) and Decorate runs again with the same seed (New layout: another seed). Decorate keeps the
  preview as one undo step and closes the card; Enter is Decorate. The close button and Esc take the preview back. A
  change of the map from elsewhere leaves the preview as it is. The options are saved when the card closes.

## Invariants

- The UNIT section is a whole number of 36-byte entries, MRGN entries are 20 bytes, and every serial is unique.
- Every edit goes through the Editor and the sections stay valid, so that StarCraft and other editors read the map.
- Add-on and Nydus links are symmetric: both units point at each other, or neither does.
- A selection holds only valid indices. An undo or redo keeps the selection on the same objects where it can.
- A location's edges are on the map and its slot is used only when it has edges or a name.
- A layer, an overlay, a pathing analysis or a hidden revealer never changes UNIT, DD2, THG2 or MRGN by itself.
- A protected map is never written to disk.

## Deliberate tradeoffs

- Placement is strict by default (Place only where valid), as StarEdit is: a refused click with a reason is better than a
  unit in a bad place. EUD mappers can switch to nearest or anywhere in Options.
- The arrow keys refuse a whole move that does not fit, in place of moving each unit to a free place: a one-pixel step
  must not scatter units.
- The top row of a tall doodad is not checked against dddata.bin. With it, 95 percent of Blizzard's doodads fit,
  against 73 percent when it is checked.
- A start location blocks nothing and nothing blocks it, as StarEdit.
- Layers are a prototype: the map's sections are the flattened result, so other editors work, at the cost of
  flattening after each edit.
- Protected terrain is in a file of StarDraft's in the map archive, not in a section: another editor does not see or
  keep it, but it goes with the map file.

## Non-goals

- No terrain rules here (terrain.md) and no trigger logic (triggers.md).
- No simulation of units; the pathing overlay is an analysis for the map maker, not the game's pathfinder.
- No editing of a protected map.

## Code map

- Units: `include/stardraft/units.h`, `src/units.cpp` (types, defaults, placement checks), `src/editor_near.h`, `src/editor_objects.cpp` (placeUnit,
  findValidPosition, replaceUnits, setSelectionOwner, updateUnits, sprayUnits, placeMapRevealers, linkUnits,
  moveUnits), `src/editor_selection.cpp` (selection, move, snap, arrange, copy, paste).
- Unit UI: `apps/editor/core/views_unit_props.inc`, `units_list.inc`, `unit_hitboxes.inc`, `unit_warnings.inc`, `views_revealers_dialog.inc`,
  `map_edit.inc`.
- Doodads: `include/stardraft/doodads.h`, `src/doodads.cpp`, `src/editor_objects.cpp` (placeDoodad, sprayDoodads), `src/editor.cpp` (moveDoodads, pruneDoodads).
- Hidden locations (OBJ-114): `apps/editor/core/hidden_locations.inc`.
- Import from map (OBJ-110): `apps/editor/core/views_import_settings.inc`, `Editor::importSettings` in `src/editor.cpp`.
- Decorate's card (OBJ-105, OBJ-106): `apps/editor/core/views_decorate.inc`, `apps/editor/sdl_decorate_card.inc`.
- Sprites: `include/stardraft/sprites.h`, `src/sprites.cpp`, `apps/editor/core/views_sprite_props.inc`.
- Locations: `include/stardraft/locations.h`, `src/locations.cpp`, `src/editor_settings.cpp` and `src/editor_triggers.cpp` (createLocation, editLocation),
  `apps/editor/core/views_location_props.inc`.
- Mouse and keys: `apps/editor/core/map_input.inc`, `map_edit_commands.inc`.
- Layers: `include/stardraft/layers.h`, `src/layers.cpp`, `apps/editor/core/map_layers.inc`, `views_layers.inc`.
- Map notes: `include/stardraft/map_notes.h`, `src/map_notes.cpp` (the file, the geometry, the eraser),
  `apps/editor/core/notes_tool.inc` (the tools and the paint), `views_notes.inc` (the panel), `apps/editor/sdl_notes.inc`
  (the text field on the map).
- Overlays: `apps/editor/sdl_overlays_panel.inc`, `core/path_overlay.inc`, `pathing_layer.inc`, `resource_zones.inc`,
  `psi_power.inc`, `stars_layer.inc`, `terrain_flags_layer.inc`, `area_measure.inc`, `protected_layer.inc`.
- Pathing: `include/stardraft/pathing.h`, `pathing_regions.h`, `src/pathing.cpp`, `pathing_regions.cpp`,
  `pathing_check.cpp`, `pathing_grid.h` (shared by the check and the fixes), `pathing_nodes.cpp` (the Pathing problems nodes), `pathing_fix.cpp` (the suggested fixes; the card:
  `apps/editor/sdl_pathing_fix.inc`), `src/passages.cpp`,
  `apps/editor/core/views_passages.inc`.
- Protection: `include/stardraft/map_protection.h`, `src/map_protection.cpp`.

Other files of this area:

- `src/area_measurement.cpp`: the area measurement: a tile mask, its totals (Terrain's Measure tool).
- `apps/editor/sdl_area_measure.inc`: the Measure card on this system.
- `apps/editor/core/path_overlay.inc`: the Paths and Town areas overlays (View menu).
- `apps/editor/core/views_map_menu.inc`: the map's right-click menu and a location's menu (Copy position, Copy edges,
  Find in triggers: `shellFindInTriggers` in `apps/editor/sdl_classic_triggers.inc`).
- `apps/editor/core/views_inspector.inc`, `apps/editor/sdl_inspector.inc`: the Inspector (OBJ-115, OBJ-116).
- `apps/editor/sdl_map_dialogs.inc`: Unit properties, Location properties and the text prompt on this system.
- `apps/editor/core/fog_players_pick.inc`: the fog tools' players box.

## Tests

- `tools/tests/editor_test.cpp`: `townHallDistance`, `placementOptions`, `placementRules`, `linkTest`,
  `mapRevealerTest`, `locationGroupTest`, `startLocationTest`, `doodadBackOnUndo`.
- `tools/tests/unit_test.cpp`, `layers_test.cpp`, `pathing_test.cpp`, `pathing_regions_test.cpp`,
  `area_measurement_test.cpp`.
- Snapshot cases (`tools/sdl_snapshots.py`): `map-click-place`, `map-drag-select`, `map-drag-unit`, `map-stack-list`,
  `map-stack-cycle`, `map-inspector-units`, `map-inspector-location`, `map-inspector-doodads`, `map-inspector-edit`, `map-stack-menu`, `map-stack-pipette`, `map-dialog-unitprops`, `map-units-list`,
  `map-units-list-drag`, `map-units-nogo`, `map-paste-ghost`, `map-paste-ghost-red`, `map-paste-snap`, `map-paste-owner`,
  `map-building-snap`, `map-building-nosnap`, `map-revealers-place`, `map-revealers-hidden`, `map-doodad-place`,
  `map-doodad-ghost`, `map-sprite-place`, `map-location-make`, `map-location-inverted`, `map-location-multi`,
  `map-locations-paste`, `map-dialog-locprops`, `map-layers-shot`, `map-layers-hidden`,
  `map-layers-variations`, `map-overlay-toggles`, `map-pathing-layer`,
  `map-pathing-areas`, `map-pathing-check`, `map-pathing-fix`, `map-pathing-fix-node`, `map-pathing-problems`, `map-pathing-problems-select`,
  `map-pathing-problems-card`, `map-view-towns`, `map-protect-terrain`,
  `map-protect-undo`, `map-locmenu-find` (OBJ-100, OBJ-101, OBJ-102), `map-dialog-decorate`, `map-decorate-options`,
  `map-decorate-card`, `map-decorate-cancel` (OBJ-105, OBJ-106).

- Elements mode: `tools/tests/trigger_test.cpp` (the places, the file and the generated code); snapshot cases `map-elements-menu`, `map-elements-edit`, `map-elements-picture`, `map-elements-rclick`,
  `map-elements-no-project`, `map-elements-empty`, `map-elements-empty-help`.
- Map notes: `tools/tests/map_notes_test.cpp`, `collab_test.cpp` (notes in a shared map); snapshot cases `map-notes-draw`, `map-notes-image` (and `-jpeg`, `-photo`, `-dialog`, `-refused`), `map-notes-text`,
  `map-notes-select`.

## Open questions

- Terrain flags has eight views in code (`TerrainFlagsView`); the header comment of `terrain_flags_layer.inc` says "four
  views" and is stale. The code is the source for OBJ-78.
- Whether Place anywhere should also skip the doodad overlap check is a product decision. The code keeps the check (OBJ-49).
- OBJ-96 is not checked in the game: the node's exact pixel and the vortex model need the Phase 0 checks of
  `docs/dev/research-pathing-overlay.md`.
