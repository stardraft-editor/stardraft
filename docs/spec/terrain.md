# Terrain

Area spec for terrain editing in StarDraft 2: the ISOM terrain engine, tiles and tilesets, brushes and shape tools,
generation, symmetry and mirror, custom terrain, ramps and bridges, creep, fog and the terrain overlays. Rule prefix:
TER. How a spec is used: [README.md](README.md).

## 1. Purpose and users

Terrain is the ground of a StarCraft map. A map stores it twice: the ISOM section (isometric terrain: the terrain at
the corners of diamonds) and the tiles (TILE and MTXM: one tileset tile for each 32 x 32 pixel place). StarDraft edits
both so that they always agree, and it gives the user tools that need no knowledge of either.

Users (STRATEGY.md, "Users"):

- Classic mappers (no EUD) paint terrain every day. For them terrain painting is a first-class job: it must give
  StarEdit's results, but fast and with better tools (shapes, symmetry, fill, custom terrain).
- EUD mappers need the same, and also exact tile control (Rectangle, Tile and Custom tools, protected terrain).
- Modders (later) need the mod's own terrains, ramps and bridges to work like the game's (see
  [mods.md](mods.md); only the part that touches terrain is here).

## 2. Behavior

### The model

- TER-1: The ISOM is a grid of rects 2 x 1 tiles in size, (width / 2 + 1) x (height + 1) of them, 4 u16 slots each.
  Each rect is cut in two diamonds. Diamond centers are on rect-grid points with x + y even. The terrain corners are on
  points with x + y odd and are shared by neighboring diamonds.
- TER-2: A diamond has a shape: the terrain at its four corners (left, top, right, bottom). Shapes below
  `firstTransition` are solid terrains. Above it, each linked terrain pair has 14 consecutive shapes for the corner
  patterns that mix the two. A diamond can mix only two linked terrains. Linked terrains form a tree
  (`IsomTerrainTable`).
- TER-3: Each tileset (all eight: Badlands, Space Platform, Installation, Ash World, Jungle, Desert, Ice, Twilight)
  has a terrain table. A terrain is a brush only if its id has a name (`isTerrain`). Names are StarEdit's.
- TER-4: Every terrain tool ends as "these corners must have these terrains". `IsomGrid::apply` sets them (locked),
  then corrects the corners around them, outward along the terrain tree, so that each diamond is a valid shape. It
  makes transitions wider where the tileset has no tiles for a combination.
- TER-5: `IsomGrid::store` writes the ISOM and makes TILE and MTXM again for the changed rects only (dirty rects). It
  also fixes cliff stacks (a cliff piece must be able to stack under the piece above it).
- TER-6: The tiles of an ISOM rect come from the tileset's CV5 through the terrain core (`IsomTiles`): the tile groups
  StarEdit picks for a rect of two diamond shapes, the stack connections of groups, and which rects can sit side by
  side. No learned tables exist. A rect that no tile group fits keeps its tiles.
- TER-7: A tile value is `group << 4 | index`. The tile list shows 16 tiles in a row, one group for each row. A tile
  can be a terrain's, a doodad's (CV5 type 1) or a null tile (megatile 0).
- TER-8: A map with no ISOM section (or a short one) gets one made from its tiles when it opens
  (`IsomGrid::rebuildFromTiles`; each tile votes for the shapes Blizzard's maps use with it). The tiles stay as they
  are. `Editor::isomRebuilt()` tells that it happened. Tools > Try to repair ISOM makes the ISOM again from the tiles
  as one undo step.
- TER-9: When the ISOM cannot load, the isometric tools do not paint: the status bar says the map has no isometric
  terrain data. The Rectangle, Tile and Custom tools still work.
- TER-10: A protected map (`isProtectedMap`) is view only: no terrain edit, save or copy.

### The terrain core and the old engine

- TER-11: StarEdit's brush is a diamond of whole diamonds, as wide as high. The terrain core (IsomTerrain, MIT, in
  `third_party/IsomTerrain`, not edited) paints it. An even size grows down and left, as StarEdit's does. An odd size
  is centered on the nearest diamond, an even size on the nearest corner, so the brush moves in half-diamond steps.
- TER-12: The core also paints the square and circle brushes, other heights, fill and replace, when the corners they
  set are whole diamonds of one terrain (`paintDiamonds`). An ISOM value past the tileset's table (a damaged or protected
  map) is no terrain for the core: a paint stops there, and the value and its tiles stay as they are where the paint does not set them.
- TER-13: The old engine (`IsomGrid`'s own corner correction) makes the edit when: the brush is size 0.5 (one corner),
  paste, the terrain mask is not empty, protected tiles are within `kProtectMargin` (12 grid steps) of the edit, the
  terrain generator, a resize to another tileset, or the core leaves a rect with no tile group (`untileable`).
- TER-14: In the last case the core's attempt is dropped and the old engine makes the edit. StarEdit's null tiles
  there are glitches. This repair is always on, but for an edit near ISOM values that nothing knows (TER-12): the old engine
  would settle terrain far away there, so a rect with no tile group keeps its tiles.
- TER-15: The variant (subtile) of a tile is the core's: StarEdit's rule. A common variant (the megatiles before the
  first empty one) is the default, and a rare one (after the gap) comes with a chance of 5 percent (`detailedTilePercent`,
  0 to 100; 1 in 20 is the game's). The right tile of a rect has the variant of the left one. A cliff stack repeats the
  variant above it.
- TER-16: `STARDRAFT_TERRAIN_CORE=0` makes the old engine paint everything. This is for comparing only.

### Brushes and tools (Isometric)

- TER-17: Terrain mode has four kinds of terrain tools: Isometric, Rectangle, Tile and Custom. Mode > Terrain tools
  selects them: Ctrl+Alt+1 to Ctrl+Alt+4. Ctrl+Alt+T goes through them in turn. The tool strip shows them in that
  order. In code the Rectangle kind is "Solid" (`TilesView::solid`).
- TER-131: A map keeps its terrain tools: the kind (TER-17), and the brush shape, width and height of Isometric and of the
  other three kinds. Each save writes them into the map's data (`TerrainTools`, FMT-93). A map that opens shows them. This
  computer's own settings for the map (its palette panels) win when they are newer: the map's data is the same as when they were
  written. A new map, and a map with none, starts with the tools that the user used last, in any map (the setting `TerrainTools`).
- TER-18: Tool keys in Terrain mode: V Select, B Brush, A Spray, F Fill, I Line, O Contour, P Polygon, X Jumble
  (Isometric only), E Erase, N Rectangle, C Ellipse, Z Diamond (Shift: filled), K Lasso, W Magic wand, Shift+W Edges, M Move, H Bridge,
  J Ramp, Shift+F Paint fog.
- TER-19: The brush shapes are Diamond, Square and Circle. The size is in diamonds: 0.5, 1 to 16, then every other
  size up to 32. A typed size above the list is kept. The Rectangle, Tile and Custom tools have no 0.5. Alt + wheel
  changes the size one step. A brush of tiles (also a stamp, a line, the fog tools and the Remix brush) has its middle at
  the mouse: the middle tile of an odd size is under it, the middle of an even size is the tile corner nearest to it.
- TER-20: The brush has a height that can differ from its width (GitHub #113). When it is linked, a Diamond brush keeps
  the 2 : 1 shape of the map's diamonds: the height in diamonds is the size; in the tile tools it is half the size,
  rounded up.
- TER-21: A brush stroke is one undo step, with every symmetric copy of it. A press that paints nothing leaves no step.
- TER-22: While a stroke goes on, painting over terrain that is already the brush's terrain gives new variants of the
  tiles (`rerollTerrain`), when the mouse moves at least 16 map pixels or the brush's extent times 32 pixels, whichever is more. The terrain
  mask must be empty. A brush of size 0.5 gives them only to the 2 x 1 tiles under the mouse, and to the rows of a cliff that stack with them.
- TER-23: Erase (E) paints Dirt with the brush, and where the tileset has no Dirt, its first terrain. It paints the
  same ground at every symmetric copy and ignores per-copy terrains.
- TER-24: Spray puts down a share of the brush's corners at random, each once. The density is 1 to 100 percent; the
  default value for terrain is 25 percent. With several terrains selected (Ctrl+click in the list), each corner gets
  one of them in turn.
- TER-25: Jumble gives each corner under the brush one of the terrains under the brush at random, and fits the terrain
  around each dab. With fewer than two terrains under the brush it does nothing.
- TER-26: Fill changes the connected area of one terrain. Shift+click changes every place of that terrain (inside the
  selection, when there is one). With several terrains selected, Fill puts them in patches (Mix). A patch is a diamond
  of 1 to 10 diamonds across (the Mix setting, 1 to 10: Mix 1 gives the largest patches; default value 5).
  Fill (a click without Shift, also Mix) reads the terrain as the tiles show it: where tiles placed by hand (Tile mode, another program) are not the
  ones the ISOM gives, the ISOM corners next to them take the terrain of those tiles first (the tiles stay), so a fill
  on such a patch fills the patch, and a fill round it leaves it. That and the fill are one undo step; a fill that
  changes nothing leaves the ISOM as it was. On a mod's map (Cosmonarchy BW) the same: a mod terrain's tiles count as
  that terrain, the game's tiles as the game's terrain.
- TER-27: Ctrl+click on the map picks the terrain under the mouse (the eyedropper). Alt+click is the pipette (units,
  doodads and tiles too). In Tile mode, Alt+click picks one tile, and Ctrl+click adds the tile to the selected tiles; two
  tiles or more go at random (Brush, Spray, Fill), with no pattern. Selecting a terrain from Select or Erase switches to the Brush.
- TER-28: A pick hidden by the palette filter clears the filter and shows the terrain.
- TER-29: The terrain mask (Alt+click in the terrain list) limits painting to the corners of the masked terrains. The
  tile mask does the same for tile values. An empty mask means all. The mask is not saved in the map.
- TER-30: Select makes a selection in the shape of the Select tool (diamond, square or circle; Isometric and Rectangle
  keep their own shape). In Rectangle, Tile and Custom, and with the square in Isometric, it takes each tile that the drag
  touches. With Options > Snap terrain selection to nearest tile edges, each side goes to the tile edge nearest to it, and
  the selection is at least one tile. Shift adds, Ctrl removes. Lasso and Magic wand select too. Move moves the selection: in
  Isometric with its edges fitted, in the other kinds the tiles as they are. The place that it leaves gets the most common
  terrain around it, each separate piece of the selection its own. Cliffs and edges do not count: where only those are next
  to it, the terrain up to 8 tiles away decides, then the terrain that Erase paints. With Options > Terrain move leaves
  null tiles, the other kinds leave null tiles.
- TER-31: Terrain copy (Ctrl+C) copies the ISOM corners of the selection, and units and doodads when Options > Terrain
  copy includes them. Paste is corrected terrain, one undo step. The middle of the copy is at the mouse, on the nearest
  corner (Isometric) or tile, and each symmetry copy has its middle at its own point. R and Shift+R turn what is on the
  cursor; M mirrors it. Isometric terrain makes its edges again after a turn. Tiles keep their pictures
  in a turn and top to bottom. M left and right also gives each tile its mirrored picture, by the rules of TER-68, so edges
  fit; the status bar tells how many have no exact mirror image, and M again gives the same tiles back. When a symmetry
  pasted copies too, the status bar says so, with the key that turns it off: a copy can be out of the view.

### Shape tools

- TER-32: Line, Contour, Polygon, Rectangle, Ellipse and Diamond (each with a filled form) are shape tools. The map
  changes only at the end, as one undo step. Before that the map view shows a ghost of the result.
- TER-33: Line paints along the straight line from the press to the release, with the brush's size and shape. Contour
  fills the shape of a drag (the release joins last point and first point); its points are 6 screen pixels or more
  apart. Polygon fills the polygon of the clicked points: a double click closes it, Esc stops it without a change.
- TER-34: Shift makes the box tools a square, a circle, or a diamond twice as wide as high. Shift with Line or Polygon
  moves the point to the nearest direction: horizontal, vertical, 45 degrees or the 2 : 1 diamond edge. An ellipse's
  outline has 12 to 180 points, at least 4 map pixels apart.
- TER-35: In Isometric the shape paints on a copy of the map, so the edges are corrected, and the end takes the copy
  as it was previewed. In Rectangle, Tile and Custom the shape gives the tiles (Rectangle: the rects) whose middle is
  in it.

### Rectangle, Tile and Custom tools

- TER-36: Tile places tiles as they are (no ISOM change, no correction). The Tiles list picks one tile or several (box,
  Shift adds, Ctrl removes). Several tiles are placed as a pattern (Brush), at random (Spray, or Shift with the Brush: while
  Shift is held, the preview is the brush's own size and shape, not the pattern).
  Fill repeats the pattern.
- TER-132: The middle button held on the Tiles list moves the list, as Program options > Middle button hold says for the
  map: the tiles follow the mouse (Drag map), or the list moves toward the mouse, faster the farther it is from the press
  (Pan map), on both axes. It selects no tile, and the other buttons do nothing until it is up.
- TER-128: The Tiles list has a second filter box, for walkability. A tile has 16 blocks of 8 x 8 pixels (4 x 4
  minitiles), and the choices go by how many of them are walkable: Any walkability (all tiles, the default), Fully
  walkable (16), Mostly walkable (8 to 15), Partly walkable (1 to 7), Not walkable (0) and Walkable pattern. The list
  shows the tiles that pass both boxes and the search. A null tile passes only with the filter Null tiles.
- TER-129: With Walkable pattern, a box of 4 x 4 blocks shows under the filter box. A click marks a block as walkable
  (a check mark) or takes the mark away, and a drag does the same with the blocks that it goes over. The list shows
  the tiles with exactly these walkable blocks, and "None" when no tile has them. The arrow keys and Space work too.
  A pick on the map of a tile that the boxes hide sets them back to All tiles and Any walkability.
- TER-37: Rectangle places the tiles that the isometric brush puts inside a terrain (its solid rects), in rects of 2 x 1
  tiles, as tiles: the ISOM does not change. It uses the terrain list, not the Tiles list. The brush size is a count of
  rects (2n tiles wide).
- TER-38: The tiles of a Rectangle rect are the core's for a rect with two diamonds of that terrain: a group whose top
  stack connection meets the tile above (else the first), a variant by TER-15, and a stack repeats the variant above. The
  rects of one dab are made from the top row down. Each rect gets its own random number.
- TER-39: A tile placed as it is stays through later isometric edits unless the edit changes the ISOM of its own rect
  (`tileFromIsom`). A brush stroke over placed tiles replaces them where it paints (GitHub #143).
- TER-40: Custom places custom terrain (TER-60 to TER-66) as the Brush's stamp: tiles as they are, null tiles too; tiles
  not in the stamp keep the map's tile. A drag repeats it along the way, as one undo step. Esc or a right click stops.
- TER-126: Ctrl+click and Shift+click in the Custom list select several custom terrains. The Brush then has one of them at
  random, and another one after each stroke. A click on custom terrain while the Spray is on keeps the Spray.
- TER-127: Spray in Custom puts whole custom terrain at random places with their middle in the brush: one of the selected
  ones each time, as many as cover the density's part of the brush, at least one. None overlaps another one that the
  Spray put there, also in an earlier stroke, as long as the map still has its tiles; where there is no room, none is
  placed. Each is whole on the map. The symmetry's copies follow the same rule. A stroke is one undo step.
- TER-41: Tile edits never run the ISOM correction. `Editor::tilesNotFromIsom` finds the tiles the ISOM does not give.
  The Isometric terrain overlay shows them in orange.

### Protected terrain and objects on terrain

- TER-42: Protected tiles keep their tiles through every terrain edit (brush, spray, fill, replace, paste, the tile
  tools, reroll, copy terrain). An ISOM edit keeps the corners of the protected rects as they are and fits the terrain
  around them: the repair does not move them either, so nothing on the other side of a protected edge changes. Test: `cmbw_test`.
  With Options > Paint to protected terrain (also a check on the Terrain tool strip, which shows for Isometric when the map
  has protected tiles; off by default, kept in the settings), an ISOM edit paints the corners up to the protected tiles, and
  leaves out only a corner with protected tiles all around it. The borders then are where the protected tiles are, and
  these keep their tiles, so the edge can be hard. The ISOM under them follows the paint. Where the protected area is
  thinner than the border, the terrain on its other side can change. Test: `layers_test`.
- TER-43: Protecting and unprotecting (right click on a terrain selection) is one undo step. The mask is in the map's
  data in its archive (`ProtectedTerrain`, FMT-93), which each save writes as the mask is then, and comes back when the
  map opens, also in another folder or on another computer. The game and other editors do not read it. A mask of
  another size is not used. A resize moves the mask; a new tileset unprotects all. A `.chk` map does not keep it.
- TER-44: Doodads stay when terrain is painted over them (the default value): the doodad's tiles go back over the new
  terrain, and TILE keeps the new terrain under it. A doodad that fitted the terrain under it (`doodadFits`) stays only
  where the new terrain still fits it: a tree in a painted lake, or a ramp whose cliff is painted away, is removed. A
  doodad that did not fit before the edit (placed with the check off) stays. With the option off, a painted doodad is
  removed. A tile placed in the Tile or Custom tools over a doodad removes it.
- TER-45: A terrain edit removes the units that were placeable before and are not after it (`pruneUnits`). The status
  bar says how many units and doodads an edit removed.
- TER-46: On a mod's map, a game terrain (its borders too) gets the game's tiles, as on a StarCraft map. Only a mod's own terrain has the mod's
  tiles (MOD-54, MOD-59).

### Tile variations

- TER-47: A tile's variations are the other megatiles of its CV5 group. Alt + wheel on a tile (Terrain mode, no brush
  active) steps through them. The Terrain side bar shows the variations of the selected tiles (up to
  `kVariationTiles` = 6 tiles).
- TER-48: A variation goes to the tile, the other half of its rect, and the stack above and under them (StarEdit gives a
  stack one variation). Tiles under a doodad and protected tiles do not change. It is one undo step.

### New map, generation and resize

- TER-49: A new map is StarEdit's: all sections, 8 human players and neutral, 255 locations and Anywhere, unit,
  upgrade and tech defaults from the game's .dat files, MASK all 0xFF, and the whole map filled with the chosen terrain
  (`IsomCore::fill`).
- TER-50: The map sizes of the dropdowns are 64, 96, 128, 192 and 256. The New page also takes a typed size from 16 to
  256 (a size outside is put back in range).
- TER-51: The generator (`generateTerrain`) makes a map from layered simplex noise, cut at quantiles into terrain
  shares, for every tileset. The tileset's tree gives the terrains: the base ground, the sea (unwalkable beside the base,
  largest share), the high ground, and patches in a parent. Walkability, height and default shares come from data (VF4
  flags and Blizzard's maps).
- TER-52: The same seed and settings give the same map. The default seed is 12345. Parameters: land, coastline and detail
  scales, roughness (0 to 1), a share for each terrain, smallest feature (1 or 0.5 brush), symmetry (None, Left-right,
  Top-bottom, Both, Rotate 180), and a level field (the Melee generator's, TER-88): a level for each ISOM corner (low,
  high, water) that takes the place of the noise's sea and high ground, and a lock (no patches; only natural patches
  that can be walked); with no level field, bases and paths (roadmap R49, TER-105). The New page's sources Noise, Image and Remix use the generators (TER-122).
- TER-53: Built terrain (structure, plating, temples) is placed in blocks. Natural terrain has rims of one diamond.
  Smallest feature 1 builds from whole diamonds as StarEdit's smallest brush; 0.5 allows single corners.
- TER-54: Generated terrain goes through the ISOM engine, so it has valid shapes, transitions and cliff stacks. A mirror
  symmetry is repaired by alternating store and mirror, up to 12 passes. For an exact symmetry the map's width / 2 and
  height must be even.
- TER-55: Resize (`resizeMap`) with the same tileset uses ScmDraft's resize through the core: the shift is made even (x)
  and the diamonds' parity is kept; new ground is filled with the fill terrain; the tiles that stay keep theirs. A new
  tileset gives each terrain the one of the same name, else the one of the same role, else the fill terrain. Doodads the new tileset does not have go.

### Symmetry and the mirrored copy

- TER-56: Mirror flags are Left-right 1, Top-bottom 2, Diagonal 4, Anti-diagonal 8, and the 2 : 1 mirrors Iso-diagonal 16
  and Iso-anti-diagonal 32 (the lines of the diamond edges: a diamond mirrors to a diamond). The turns are a number of
  positions, 1 to 64 (1: none). Mirrors and turns combine as a group.
- TER-57: Each edit is repeated at every copy: at most 1024 places in all (`kMaxSymmetricPlaces`). More anchors repeat
  the whole pattern at an offset; at most 32 anchors. The center is the map's middle by default and snaps to the diamond
  grid (64 pixels across, 32 down). A copy that is off the map is not painted.
  With a mod's terrains, the borders round an edit also end the same in all copies (`IsomGrid::evenCopies`), where the
  terrain was the same in all copies before the edit and no copy then has more broken borders. Not at copies that are
  partly off the map, and not with a turn that does not put corners on corners.
- TER-58: Isometric turn: the offset turns with its height counted twice, so a diamond goes to a diamond. Tile turn
  uses the map's proportions. The default value is Tile. Stable turn moves the point to the middle of its cell before it
  turns (diamond, tile or 2-tile pair); Precise (the default value) turns the exact point. The first place is never
  moved.
- TER-59: The Symmetry copies window (Mode > Show symmetry options) gives each copy its own terrain (or tile id in the
  tile tools) and on/off. The source is always placed. At overlaps the source wins. Choices are kept for each source
  terrain and each tileset in the map's local editor settings, never in the map file. The window starts closed.

### Custom terrain (stamps)

- TER-60: Custom terrain is a set of tiles with a name, in one file `<folder>/<tileset>/<folders>/<name>.scterrain`, in
  the user's folder, not in a map. It places on any map of the same tileset.
- TER-61: The file is JSON, `"version": 1`, with no "format" field. Fields: name, tileset, era, created,
  width, height, tiles (MTXM values row by row), mask (one character for each tile: 1 in the stamp, 0 not; it is written only when some tiles are not in the stamp). A reader takes a
  newer version when the fields are there. Files of 0.8 and before (`.sdstamp`) are read and moved.
- TER-62: A name is 1 to 64 characters: letters, digits, spaces and the signs `_ - ( ) [ ] { } . , ' ! + = # @ ~`, no
  space at the start or the end. It has no sign of a path (`/ \ : * ? " < > |`), of an access key (`&`), of a format
  (`%`) or of commands (`$ ^ ; ` and the backtick). A folder's name has the same rule. A stamp
  is at most 256 x 256 tiles. The file name keeps ASCII letters, digits, `_` and `-`; each other byte is `%XX`. The file name is at most 120 characters (`kTerrainStampFileNameMax`). Windows
  device names (CON, NUL, COM1...) get their first letter as `%XX`. Names that differ only in case are the same.
- TER-63: A stamp name is there once for a tileset (in any folder). Saving a name that exists asks Replace?
- TER-64: A stamp is made from a terrain selection (any shape): right click > Save as custom terrain, Copy as text, or
  Import from clipboard. Ctrl+V pastes text of custom terrain as the Brush's stamp.
- TER-65: Folders group custom terrain (New folder, drag into a folder). The name parts between `_` are groups
  (`Jungle_Bridges_Left`). A folder is deleted only when empty. Deleting a stamp is not undone.
- TER-66: The list orders by name, by newest first or by largest first (width x height; the same size: by name), and shows a list or a grid of pictures. View > Names (also in
  the right click's menu) shows or hides the names in every Custom list, in the settings; a hidden name is the picture's
  tooltip. A grid of the normal size has no names. The quick picker (Q) lists the
  custom terrain by name.
- TER-130: While the Custom list shows, it looks at its folder every 1.5 s: files and folders that another program added,
  changed or took away show in it (`terrainStampsMark`, `stampsLook`).

### Mirrored terrain version

- TER-67: Select terrain, then right click > Create mirrored version, or Ctrl+Shift+M (Cmd+Shift+M on macOS). It puts a
  left-right reflection into the raw tile clipboard; the paste preview follows the mouse with its middle; a click places
  it as one undo step. The source is not changed. The selection's shape and holes stay.
- TER-68: The mirror is direct tile mapping (`TileMirrorMatcher`): for each tile, the tile of the same tileset whose
  artwork is the reflection. Exact artwork is first. Else the nearest of the best 24 candidates by pixel distance is used
  (approximate). Of several tiles with the same exact artwork, the one that is walkable where the reflection is. A tile of a
  doodad that has one facing the other way (OBJ-56, a ramp) is that doodad's tile, so a ramp stays a whole ramp; a tile of
  a ramp of the Ramp brush is the opposite ramp's at the mirrored place (`rampMirror`). It does
  not run the ISOM and does not check other CV5 or VF4 flags. Terrain is never replaced by doodad
  artwork. A tile with no artwork stays as it is (unmatched).
- TER-69: The search runs on a background thread. Esc, a new copy or paste, a changed selection or tool, a map edit or
  a map switch drops an old result. Panning does not. The status bar tells how many tiles are approximate and
  unmatched.

### Ramps and bridges

- TER-70: The Bridge (H) and Ramp (J) tools are on the tool strip only where the map's tileset has kits (the game's or a
  mod's passages). Both tools, and Tools > Cosmonarchy > Ramp and bridge mapper, are in every build.
- TER-71: A bridge is a drag from land over water to land on the other side, along one of the map's two 2 : 1 diagonals.
  It is as long as the water is wide. The Size is its width in middle pieces (0.5: the two end pieces only). The shore
  (river rows straight under it, a bank at each side) is painted first, then the tiles. The preview shows why there is
  no bridge (short, ends on water, starts on water, too narrow, off the map).
- TER-72: A bridge's tile variants are chosen so that its tiles meet the tiles around best (a pair the game's maps
  have, else the least pixel difference at the edge).
- TER-73: A ramp is cut into a cliff edge that faces one of 8 ways (N to NW). The width is a count of slopes (0: the two
  walls only). A stroke along an edge gives the ramps of the kit that fit: where a piece fits is learned from the game's
  maps. A stroke round a plateau's corner gives several ramps; one that overlaps an earlier one is left out. The two walls
  only are too narrow for an Ultralisk (5 minitiles) on some edges: there the brush makes one slope where it fits. Size 0.5
  gives the two walls only. The same stroke on the same map gives the same ramps, so the release places what the preview
  shows. Before the press, the ramp that a click makes shows on the map; the brush's outline is white where a ramp fits and red
  where none does.
- TER-133: With symmetry on, the Ramp brush repeats the stroke at each copy (`planRampCopies`): each gets the
  same ramp, as wide, facing the way the copy does, where it fits at all the copies (with the files of StarCraft:
  Remastered, StarCraft 1.16.1 and a mod's). The place is exact, or the nearest that the cliff there takes (3 tiles or
  nearer; a ramp doodad's: 1): the game's art of some opposite cliffs is a tile or two out of step. Where the same ramp
  does not fit, each copy gets the ramp of its own cliff edge; a copy with no cliff edge gets none. Shift makes the ramps
  under each copy the cliff again.
- TER-134: With the files of StarCraft 1.16.1 (and a mod's made from them) the ramps are the game's ramp doodads: the one
  that fits nearest the stroke. Where a square of 5 minitiles (an Ultralisk) does not get up that one, the nearest that
  goes up the same way and that it gets up, 3 tiles or nearer.
- TER-74: Where the stroke has no ramp, the cliff changes a little (at most 4 corners) so that a ramp fits. Never on
  protected tiles and never by other ramps. Where no ramp of the kit fits after that either, a ramp doodad of the tileset
  that fits there is placed: a place that takes a ramp doodad always takes a ramp.
- TER-75: After a terrain edit, each ramp whose tiles the edit changed, or whose ground no longer fits, is fitted again
  to the cliffs (`refitRamps`), as part of the edit's undo step. It works while `rampRefitOn` is true (the default value).
  Shift with the Ramp brush makes the ramp the cliff again, a ramp doodad too.
- TER-76: A mod's ramps and bridges come from `.scpass` files (Tools > Cosmonarchy > Ramp and bridge mapper): JSON
  version 2; a canvas of 64 x 48 cells; each cell has a tile, a role (ramp: wall A, slope, wall B; bridge: start,
  deck, end) and a mark (ramp: cliff or ground; bridge: water or coast).

### Melee generator

- TER-85: The New page (TER-122) with the features Melee makes a Melee map for
  2 to 4 players. Tileset (a dropdown); Symmetry (joined segmented choices); each other value, Players (2 to 4) too, is a row with a
  number box (type a number: Enter or leaving the box sets it, a number out of the range is refused; the arrows and the
  mouse wheel step it), its unit and a slider (a click, a drag or the wheel). Map size (96 to 256 tiles, steps of 16).
  Bases: Bases per player (2 to 8, with the main and the natural), Rush distance (0 to 100; the box shows the target in
  tiles, and a typed number of tiles takes the nearest value). Terrain: Openness (0 to 100), High ground (0 to 100; the
  box shows the share in percent), Water (0 to 25% of the map; above 0, Lakes or Coast), Doodads (0 to 100). Land shape:
  Land scale (50 to 200%), Uneven edges (0 to 100); then Terrain layers (TER-114: the patches). For rush, openness and high ground, 0, 50 and 100
  are the corpus' Short, Medium and Long (Tight, Normal, Open; Little, Some, Lots), and a value between is between them.
  Advanced (closed by default): Main size (500 to 1200 tiles, steps of 50), Ramp width (1 to 4 slopes), Choke width (2 to
  8 tiles), fields (5 to 10) and a geyser (a check box) for the main, the natural and the other bases. Default values: 4 players, Mirror both, 128, 4 bases, rush 50,
  openness 50, high ground 50 (42%), water 0, doodads 67, land scale 100%, uneven edges 35, the tileset's default layers (TER-114); main
  800 tiles, ramp 2 slopes, choke 4 tiles, main 9 fields and 1 geyser, natural and other bases 7 and 1. Random
  settings gives random values (players, symmetry, 3 to 6 bases, rush 10 to 90, openness 15 to 85, high ground 20 to
  90, water none or 4 to 15%, doodads 40 to 90, the land shape, random layers as TER-114) and a new seed; the tileset and the map size stay, the
  pins go.
- TER-86: Symmetry: 2 players Turn 180 degrees (default), Mirror left and right, Mirror top and bottom; 3 players Turn; 4
  players Mirror both (default), Turn (Turn 180 degrees would make only opposite players the same). Mirrors and the half turn are exact (the map's side is a
  multiple of 4). Turn turns on the map's square (a place keeps its distance from the middle, measured as the larger of
  across and down): the layout is turned, the terrain is not exactly the same for each player.
- TER-87: The layout: player 0's part, copied to each player by the symmetry. The mains are on a square ring round the
  middle (the corners first; rush 0, 50 and 100 take 84, 92 (3 players 100) and 100% of the ring); the natural is beside its main
  (4 to 5 tiles more than their two radii apart), toward the middle, at least 37 degrees off the
  row (the main's cliff toward it is then a diagonal: the ramp kits fit diagonal cliffs; an east or west cliff is a
  zigzag). With Turn, each natural keeps player 0's distance from its own main. The other bases are placed by
  best-candidate sampling in the player's part, spaced by 0.87 x sqrt(map area / bases). A base keeps 5 tiles (2 from a
  main) more than the two radii from every other base, 4 tiles more than twice its radius (at least 9) from its own copies, and every
  copy is on the map. Where no place is left, a base is smaller (radius 7), else there is one base fewer.
- TER-88: High ground: each main's plateau, with an arc round its natural (open at the choke and at the ramp's landing);
  with high ground 25 to 74 every second other base, with 75 and more all of them, on a plateau of their own where it
  keeps 4 tiles of low ground from the mains' plateaus and the naturals' arcs; and round plateaus (radius 7 to 9 by
  Openness, times Land scale, 5 to 18) placed like the bases, off the bases, the paths, the chokes' ways out, each other
  and the map's edge (their middle 2 tiles plus 0.4 of their radius in), smaller (radius 5) where a normal one finds no
  room, as many as the high ground's share asks for (20, 42 or 55% of the walkable ground at 0, 50 and 100) where they
  fit. Where they are not enough, each main's plateau grows into the free low ground round it, a layer of points at a
  time, until the share is reached: at most 1.6 times the main's radius from its middle, nearer to the main than to its
  natural, not into the bases, the paths or the chokes' ways out, not within 9 points of its ramp, 2 of water or 4 of
  other high ground; a layer that parts the low bases or the paths' places (ground 5 points wide) goes, and the growth
  ends. Uneven edges sets how much noise bends the plateaus' edges and the coast (the bases'
  plateaus keep theirs). Everything else is low ground. Low ground that no base reaches becomes high ground; a base that
  plateaus cut off gets a path. Water is lakes (their size by Land scale) or a coast, the Water share of the map. The
  terrain layers (TER-114) put the patches of the other terrains. Bases, paths, chokes and the ground round each ramp have no patches; the rest has only
  natural patches that can be walked.
- TER-89: Ramps: each main gets one toward its natural, from the game's ramp kits (planRamps, then reshapeForRamps): the
  stretches of its edge near its site first (a ramp with slopes, then one of the two walls only), then the stretches 15
  to 45 degrees round. A main's ramp is on the main's own edge, inside the natural's arc, and joins the main to its
  natural; else it is taken back and the next stretch is tried. A plateau gets one ramp toward its nearest base, a base on
  high ground toward the place its path joins, or 45 or 90 degrees round; a plateau that gets none is low ground in another pass of the same try
  (two more passes at most).
- TER-90: Resources: each base has a town hall place (a main's is its start location, a little back from its ramp)
  with a column or a row of fields (1500 each) and a geyser (5000) on the side away from its way out (a main's ramp, a
  natural's choke, else the middle of the map). Each resource passes the game's placement rule, and the hall keeps 3
  tiles from each resource (NearResources).
- TER-91: The check after each try: every base in one ground area, a path wide enough for a dragoon between every two
  starts, each natural at most twice the Rush step's natural distance from its main by ground, and every base of the
  layout with its town hall place and resources. A walkable area of 64 tiles or more with no base (ground that the
  cliffs closed in) changes in another pass of the same try (two at most): its high ground becomes low ground, its low
  ground high ground (a main's plateau stays). A failed check takes the next sub-seed (at most `kMeleeTries`, 6); where a
  main's ramp did not fit, the next try turns the mains' ramps a little round their edge (where not pinned). After the
  last try, its map stays and the page says that the check found a problem.
- TER-92: The same settings, seed and pins give the same map bytes: the tile variants come from the seed and the tile's
  place, not from the ISOM core's random picks. The preview has no doodads; Create adds them after the check (one cell
  of the Doodads spacing at a time, up to 48 doodads tried in each), away from each base's middle (a main: 0.75 of its
  radius), the ramps, the chokes and the paths' middles, and takes them away when they part two bases or two starts.
- TER-93: Pins: a widget that is moved or set (a base, a main's size, a ramp or a choke and their width) is pinned, in
  player 0's part, and kept across seeds and control changes. Right-click unpins it (a base that is not pinned: removes
  it; a base added by a double-click goes when it is unpinned); Unpin all unpins every widget. A pin that breaks a rule
  of TER-87 snaps to the nearest valid place and the page says why (the map's edge, another base, its own copy, its main).
- TER-94: The seed code is the seed and the pins as text (for example `12345 n1=40.0,30.0,0.0 l0=0.50,2.0`). Copy puts it
  on the clipboard; a code typed in the seed field is used at Enter or when the field is left. Randomize map takes a new
  seed (the settings and the pins stay); Back and Forward go through the page's last 20 seeds with their pins.
- TER-95: (The Melee layout, which the New page no longer offers; the page's read-out with bases is TER-123.) The read-out under the preview: the rush distance (each start's nearest other start by ground, the median), the
  natural distance, the bases, the ramps and the water, in tiles and percent. The preview is made on a worker thread, one
  at a time; a change while one is made stops it and asks for one for the new choices (none when the last preview is
  for them already). The layout (the bases, ramps and chokes) shows at once after each change and while a widget is
  dragged: the copies of the other players follow, and the snap's reason shows. 60 ms after the drag stops moving, a
  preview of the drag's place is made; a preview that comes during a drag does not end it. While a preview is made, its
  level field shows first as a sketch (low ground, high ground and water in the tiles' mean colors, their edges darker),
  until its tiles come.
- TER-98: Layout Scenario (TER-101; Melee is the default value): no symmetry. Controls: Start
  locations (1 to 8, default 2), Bases (2 to 16 with the start locations, default 8), Choke width (2 to 8 tiles,
  default 4), and Map size, Openness, High ground, Water, Doodads and Land shape as Melee; Advanced: Start fields and
  geysers, Other fields and geysers. The bases are spread over the map by best-candidate sampling; the
  start locations are the bases farthest apart, from the one nearest the map's edge. Paths join the bases: the shortest
  tree, then loops (up to a third of the bases) no longer than 1.5 times its longest edge that pass no other base;
  corridors 1 tile narrower than Melee's (4 at least). On a path 2 plateau radii plus 24 tiles long or more, two
  plateaus beside its middle make a choke the Choke width wide, their ramps beside the choke; then more plateaus, as
  many as the high ground's share asks for (0.85 of it), each the farthest from the other high ground, its ramp toward
  the nearest path; a base is on high ground with 0.7 times the high ground's share as chance. A plateau's ramp is
  tried in eight ways round it (Melee: five; added high ground: eight). A base is of its nearest start's player (its color); a start location
  is not removed by a right-click; its size handle sets its open ground (9 to 22 tiles; a base's 7 to 16). The pinned
  places snap among all the bases (TER-93), then the others keep off them. A choke's plateaus are apart by the Choke
  width plus the noise of their edges and a tile and a half. The read-out has no natural distance. Changing the features
  or the base unpins everything and starts the seeds' list again. Random settings in a scenario: Start locations 1 to 4, Bases
  the larger of 4 and the starts plus 2 to 12, Choke width 3 to 6.
- TER-99: Layout RPG: no symmetry. Controls: World (Fields: water between the areas; Islands: each area land in the
  sea), Start locations (1 to 8, default 2), Areas (3 to 24, default 10), Towns (1 to 8, default 3), Corridor width (3 to
  8 tiles, default 4), Resources (a check box, clear by default: each town's minerals and gas), and Map size, High
  ground, Water, Doodads and Land shape as Melee. The areas' middles are spread by best-candidate sampling; the towns
  are the areas farthest apart, from the one nearest the map's edge (the start town: player 1's start location, the
  others beside it). Each area's room is half the
  way to its nearest other area; an area that is not a town is a highland (a plateau of 0.7 of its room, 5 to 16 tiles,
  its ramp toward its first corridor) with 0.6 times the high ground's share as chance, else (Fields) a lake (water in
  0.75 of its room, a causeway on each corridor) with Water / 50 as chance, else a field. Corridors join the areas: the
  shortest tree, then loops (a quarter of the areas, no longer than 1.4 times its longest edge, passing no other area's
  0.8 room). The water: between two areas where the second nearest middle is less than 5 + 2 x Uneven edges / 100
  tiles farther than the nearest (Islands: also past 1.25 times the nearest area's room), the places bent by noise; not
  on the corridors, the towns or the areas' middles. An area's middle is a widget (drag it; right-click removes it) in
  the neutral color; the general water share does not apply (Water is the lakes' chance; with Islands it does not
  show, nor Water place in an RPG). Only an area at a dead end (one corridor) is a highland; the water keeps off the
  towns (the start town too), not off the areas' middles. The other start locations go in 3 rows of 6 round the first
  (5 tiles by 4 apart); where they do not all fit, the try fails ("no room for the start locations beside the
  first"). The read-out has no rush distance; the other towns are in the neutral color. Random settings in an RPG:
  Start locations 1 to 6, Areas 6 to 16, Towns 1 to 4, Corridor width 3 to 7, Islands 1 time in 4. CLI: --template
  rpg, --world, --areas, --towns, --corridor, --resources.
- TER-100: (The New page no longer has these buttons: they are part of the Melee layout, TER-123.) Under the preview, a button for each feature to add (each with its own icon): Base (an RPG: Town), High
  ground, Lake, and in an RPG Area. A click on a button waits for a click on the preview (the button is lit; Esc or
  the button again: none); the feature goes there, in player 0's part of the player whose main is nearest, and each
  player gets a copy by the symmetry. A base, a town or an area is a pinned node (TER-93; an area's pin is `a`). High
  ground (radius 8) and a lake (radius 7) are features of the pins, in the seed code as `h<i>=x,y,r` and `w<i>=x,y,r`
  (at most 32, also from a seed code; radius 4 to 24): high ground is a plateau with its ramp toward the nearest base
  that is not a main (dropped like the others when no ramp fits), off the kept places (bases, paths, chokes' ways out)
  and the 4 points round the mains' plateaus; a lake is water in its circle, its edge a little uneven, off the kept places and the mains'
  plateaus. On the preview each is a ring with its icon: drag it by its middle, the wheel sets its size, right-click
  removes it (the other widgets win a click where they meet). Added high ground whose middle got no high ground (it
  covers a kept place, or no ramp fit) is named under the preview, with a hint to drag it to open ground. Esc, a change of the features or of the base, Random settings and Unpin
  all end the wait for a place; a click on the preview while waiting places the feature even on a widget.
  A double-click on the preview adds a base, as before.
- TER-101: (The page's layout is now TER-122; the kinds and the keys of this rule stay.) Make from (step 1, the base: joined segments beside the page's title, each with its icon) selects what the map is made
  from: Noise (the default value: terrain layers, TER-114), Image (kind 5), Remix (kind 3: other maps) or Blank (the
  ground alone: MeleeSettings::blank, no layers). Noise and Blank have Features (step 2: the first row of the controls,
  above Tileset): Melee (kind 0, the default value), Scenario (kind 1), RPG (kind 2) or None (kind 4); Noise or Blank
  selects the features used last. The feature buttons and the preview's widgets show only with the features Melee,
  Scenario and RPG; Advanced shows only with them. The subtitle names the base and the features ("Noise: Melee",
  "Noise", "Blank: Scenario", "Blank", "From an image", "From other maps"). The seed row had Random settings (with the
  dice icon; now Randomize settings under the preview, with the shuffle icon) at the right of the seed field, and Unpin all (N) at its left while something is pinned. Keys, when no
  field has the keyboard: Space is Randomize map, Alt+Left and Alt+Right are Back and Forward. Back and Forward go
  through the tries: each try keeps its seed, its pins and its settings (at most 20 tries).
  Make from Remix (terrain_learn.h): terrain only, no units, no symmetry, always by the Remix method (TER-110; the page
  has no Method row). Tile patterns (wave function collapse from the tile pairs of the game's maps or of added maps,
  the method of bwterraingen by zzlk, our own code; MeleeSettings::learnRemix false, with learnFrom, learnVariety,
  learnRare, learnColumns and learnDoodads) is in the generator only (generateMelee, TER-102 to TER-104); the page does
  not offer it. With no sample maps of the tileset, it gives an error.
- TER-102: The rules: for each sample tile and each of the 4 directions, the tiles next to it in that direction, with
  how often. Null tiles (group 0) are not learned, nor doodad tiles (group 1024 and up) when Doodads is Off, nor pairs
  with them. The tiles that pairs join make groups; the main group is the one with the most sample tiles, and only its
  tiles are used (a sample with parts boxed in by null tiles, such as a sheet of terrain swatches, has other groups).
  The rules of a list of maps, a tileset and Doodads are made once for each program run.
- TER-103: The fill goes in rows, left to right. A tile is possible when the left and the upper neighbors have it as a
  learned pair (right of the left one, under the upper one), it has a learned right neighbor (not in the last column)
  and a learned lower neighbor (not in the last row), the samples have it at least Rare tiles times (when no tile has
  that many: all tiles), it is in the main group (TER-102), and the next cell in the row keeps a possible tile. When the
  samples have the cell's 3 filled neighbors (left, upper, upper right) together, the candidates are the possible tiles
  that the samples have after them, weighted by how often (a context); else, or when none of those is possible, each
  possible tile, weighted by the product of its pair counts with the two neighbors (the first cell: by its sample
  count). The weight is to the power 1 - 0.25 x Variety / 100, and a tile the same as its left or upper neighbor has
  1 - 0.95 x Variety / 100 of it. Fill Columns: the same down the columns (right and down change places; the contexts
  are turned too). With no possible tile, the fill goes back one cell and tries another tile there; after 24 fails at
  one cell, it goes back 1 to 2 rows. After 20 steps per cell (tries with contexts) or 60 (tries without), the cells
  left get a tile that their left and upper neighbors allow (else the main group's most frequent tile) and the try is
  not ok. At most 4 tries (the seed, then seeds made from it; tries 1 and 2 with contexts, 3 and 4 without): the first
  that is ok, else the one with the fewest cells left. The same rules, size and seed give the same tiles.
- TER-104: The map has the tiles as MTXM and TILE and no ISOM (made from the tiles when the isometric brush needs it).
  Under the preview: "Made from <n> <tileset> maps"; a warning when a tile breaks a learned pair ("Some tiles do not
  fit their neighbors. Select Randomize map.").
  `learned_gen_test` checks the rules and the fill, a 128 x 128 map of each tileset that has maps in the install's Maps
  folder, the settings, one map, and a cancel. A cancelled preview stops while the maps are read or learned too.
- TER-105: Noise with Layout None (terrain_gen.h, the first generator): the noise and the shares, with no level field.
  Controls: Symmetry (None, Mirror, Turn 180°; Mirror: Left-right (the default value), Top-bottom, Both), Bases 0 or 2 to 8
  (default 0; from 0 the up step gives 2, from 2 the down step 0), Paths On (the default value) or Off and Bases on Low ground (the default value) or High ground (with
  Bases above 0), Doodads, Smallest shape Diamond (the default value) or Half diamond. The terrain layers (TER-114, above
  Symmetry) put the sea, the high ground and the patches.
  The bases (roadmap R49): evenly round the map, as many as the symmetry keeps the same, each on open ground with a
  Start Location (player k on base k); paths join each base to the next. The paths keep off water, cliffs and built blocks (walkable patches of the path's level only). Doodads on Create only,
  away from the bases and the paths.
  Random settings: any Symmetry, Bases 0 one time in 2 (else 2 to 8), Paths Off one time in 4, Bases on High ground one
  time in 3, Half diamond one time in 4. Under the preview: the number of bases.
- TER-106: Make from Image: Select image... (PNG, BMP, GIF or JPEG); the image shows in a card above the button. Each
  point of the tile grid ((size + 1) x (size + 1)) is the average of the image's pixels round it (transparent pixels
  are middle gray); Fit Stretch (the default value: all of the image) or Crop (the middle part of the image that has the map's proportions). Read as Light and
  dark (the default value): the light (0.299 R + 0.587 G + 0.114 B) in percent below Water below (default 25) is water,
  above High ground above (default 65) is high ground, else ground; the two values do not cross (a change pushes the
  other); Invert On uses 100 - light. Contrast (0 to 100, default 50: as the image is) moves the light away from the
  middle (0.5 + (light - 0.5) x 2^((contrast - 50) / 25)) before the two values are used. Colors has Colors as, the
  way the colors are read (MeleeSettings::imageColorRule): Own colors (the default value: the image's three main color
  groups, by k-means from its dark, middle and light pixels; Order 1 to 6 sets which of the dark, middle and light
  group is water, ground and high ground; order 1 is water, ground, high ground); Map (blue (B > R + 24 and B >= G) is
  water, white or light gray (light above 72%, the channels within 48) is high ground, else ground); Satellite (blue is
  water, green is ground, the other colors lighter than 35% are high ground); Heat map (by the hue: 170° to 290° is
  water, 70° to 170° is ground, the rest is high ground; a gray by its light); RGB (the strongest of red, green and
  blue is high ground, ground or water; a gray is ground). Transparent (shown when the image has pixels with alpha
  below 128): Ground (the default value) or Null: the map's tiles under the transparent parts are null tiles (tile 0),
  in Isometric terrain and in Tiles. The levels are a level field (TER-52) with no locks: the
  patches (the terrain layers, TER-114, without the sea's and the high ground's) go anywhere on the ground and the high ground. Doodads: on the page's preview and on Create (TER-122).
  With no image the preview is a blank map with "Select an image." and Create gives an error; a file that does not
  decode: "Could not read the image. Select a PNG, BMP, GIF or JPEG image.". Under the preview: the water's share (none in a tileset with no sea: there the dark parts are low ground).
  Random settings: Water below 10 to 40, High ground above 55 to 85, a random Colors as and Order.
  `melee_gen_test` checks Shapes (the same seed gives the same tiles, 4 bases with 4 start locations, another seed other
  tiles) and Image (the same seed, the water of a dark third, Invert, no image).
- TER-107: Image, Make as: Isometric terrain (the default value: TER-106) or Tiles. Tiles makes each map tile the
  tileset's tile whose 4 quarters (16 x 16 pixels each) are nearest to the 4 quarters of the image's part for that
  tile (squared distance): the tiles of the terrain groups (2 to 1023, not the doodads' groups), each megatile once.
  Match: Colors (the default value: R, G and B) or Light and saturation (the light and 0.6 times the saturation of each
  quarter, the hue left out). Under Match, four values change the image's colors before the match (imageAdjust), so
  the same image gives other tiles: Hue (-180 to 180 degrees, 0 as the image is: a turn round the gray axis), Saturation
  (0 to 200%, 100 as it is, 0 gray), Brightness (-50 to 50, 0 as it is: 2.55 a step on each channel) and Contrast (0 to
  100, 50 as it is: TER-106's value and formula, on each channel round 128). The order: brightness, contrast, saturation,
  hue. They are part of the page's choices (the preview is made again; the state line has them). A map of tiles has no ISOM, no doodads and no patches: Read as, the light rows, Invert,
  the Terrain rows and Advanced do not show. Fit is in both. The preview shows the map that Create makes. `melee_gen_test`
  checks that a black part gets darker tiles than a white part, in both Match ways, in less than 4 s for 96 x 96.
- TER-108: (The columns are now TER-122's.) The Generate map page fills the workspace (not the map view's room between the side columns). The preview is
  as high as the page lets it be, less two text rows under it; the controls column at its right is 440 to 640 wide (the
  rest stays empty at the right). The types share their rows: Doodads, High ground and Water, Land shape (Land scale,
  Uneven edges), Terrain layers and Symmetry with Mirror are the same rows, with the same tips, in
  each type that has them.
- TER-109: A value that is on or off (Paths, Invert, Resources, Doodads of Maps, the main's, the natural's and the other
  bases' geyser) is a check box; a click on its row changes it. The Image type's rows (Fit, Make as, Read as or Match,
  Water below, High ground above, Invert) show only when there is an image.
- TER-110: Make from Remix (MeleeSettings::learnRemix, true: the default value, and the page sets it with Make from Remix;
  remixGenerate in terrain_learn.h): a new map made by
  wave function collapse from the patterns of ONE map (the first map of Learn from), so the result looks like that map. The section label
  is "Remix of" and shows that map's name; no map is read that the user did not add. Add map... adds the map to
  remix (the first card, with the accent border), and the map's tileset is the tileset of the new map (the Tileset row
  does not show while there is a map). Then the button is Add reference map...: each next map is a reference map. A
  reference map of another tileset stays in the list, dimmed, with "Not used: other tileset", and is not used. With Tiles Isometric, the reference maps are dimmed with
  "Not used with Isometric": only Map's tiles uses them. Remove
  (the x of a card) of the first map makes the next map the map to remix, and its tileset the new map's. With no map, the preview is blank with the warning "Add a map to remix." and Create
  gives an error. Controls:
  Tiles (a segmented choice, Isometric | Map's tiles, default Isometric; it replaces the former check box Enforce valid
  isometric terrain). Isometric shows Symmetry (TER-112) and Upside-down parts (check box, default clear: the parts can
  also be mirrored top to bottom; it was Flip). Map's tiles shows Layout (Keep or Mix, default Keep: TER-113); the tile pairs of the
  reference maps of the tileset are allowed too (TER-113; RemixParams::corpus). The check boxes Use Maps folder and
  Tiles of other maps, which read every map of <StarCraft folder>/Maps, are removed. Contradictions is a row with a chevron, folded by default (remixMore_): open, it shows
  the settings of TER-117 (Isometric) or TER-119 (Map's tiles). Map size works with a source of any size. Terrain only: no start locations,
  units, resources or doodad sprites. Under the preview: "Remix of <map name>". Random settings: Upside-down parts, the symmetry
  and Layout random, a new seed. The same map, settings, size and seed give the same tiles (the
  solver's limits count steps, not time). A change of a setting stops the remix being made (cancel).
- TER-111: Remix's solver: the cell with the fewest possible values first (a random one of those), a value by its
  weight among those that keep each open neighbor possible; the choice propagates to the cells round it. A cell with
  no possible value clears a square round it (larger each time that place fails again, at most 6) and is made again
  (local repair, no backtracking). No seams: every cell is made with all of its neighbors. About every 100 ms the
  preview shows the cells made so far. The largest area that is a straight copy of the source is less than 5% of the
  map (learned_gen_test).
- TER-112: Remix with Tiles: Isometric: the patterns are 3 x 3 points of the source's ISOM corners
  (overlapping model; left-right mirrors always, Upside-down parts adds top-bottom mirrors). A source whose ISOM is missing or
  has diamonds with no shape gets its corners from its tiles (IsomGrid::rebuildFromTiles) where that gives fewer such
  diamonds; corners round the diamonds that still have no shape are not used. A source whose ISOM could give fewer than
  9 in 10 of its tiles (tileFromIsom: tiles placed over an ISOM of other terrain, such as all dirt) gets its corners
  from its tiles when their ISOM gives 1 in 10 of the tiles more. The terrain engine (IsomGrid::apply)
  makes the tiles from the new corners. The terrains keep the source's shares: a pattern weighs more when its
  terrains are below their share of the corners placed so far, and less when they are above it. Areas of one terrain
  (corners next to each other) are kept at most 2 times the source's largest area of that terrain (at least 4
  corners; the most frequent terrain has no limit): a pattern that makes an area larger weighs 0.002 times as much,
  and an area that is larger after the solve is made again (its corners and those next to them; the other corners
  fixed, their areas counted), up to 2 times; an area that is still larger after that stays. So a bridge or a narrow
  raised strip of the source does not become a straight line across the map. With Symmetry, the limit is for the
  remixed part (an area at the axis can be 2 times as large after the copy). Symmetry (None, Mirror
  left-right, top-bottom or both, Turn 180°; Isometric only): each corner of the copied part gets
  its mirror corner's terrain, and the terrain engine makes the tiles at the axis. When some diamonds stay invalid, the try is not ok and the page shows the
  warning of TER-104. The map has its ISOM. A source larger than 256 x 256 (a damaged DIM) is not read; a source whose tileset changed after
  it was added gives an error ("Add the map again"). Under the
  preview, when the source's corners came from its tiles: "Isometric terrain rebuilt in N places" (N: the source's
  diamonds with no shape).
- TER-113: Remix with Tiles: Map's tiles: the values are the source's own tiles (no null tiles, no
  Upside-down parts). Two tiles may be neighbors when the source or a reference map of the same tileset has them so
  (the reference pairs are read once per list of maps and tileset while the program runs). A tile's weight is the product of
  how often the source has it beside each placed neighbor. The start: Layout Keep (RemixParams::layout): a quilt of
  the source's 16 x 16 parts that agree best with the source (scaled to the map size: the nearest tile), so that
  cliffs and shores keep the source's widths and the result is not a copy of the source. Layout Mix: a quilt of the source's
  32 x 32 parts at random places (each part agrees with the parts round it and keeps the shares of low, middle and
  high ground, water and other ground near the source's). Then a checkerboard of 16 x 16 blocks is made again in two
  passes (one color with the other color's tiles fixed round it, then the other color), each tile's weight times the
  share of its class in the start's 5 x 5 tiles round it, so that the water, the levels and the cliffs (also those
  inside a block) are where the start has them and the tiles are new; pairs not in the rules after that are made again
  with a square round them (3 tiles, then 3 more each time, up to 5 times). At 256 x 256, no long straight lines or
  stripes and no runaway area of one class. The map has the tiles as MTXM and TILE and no ISOM (as TER-104); pairs that are not in
  the rules make the try not ok. A place where the solver fails again and again (12 times) gets the tile that most of
  its placed neighbors allow; then the solve continues (some pairs not in the rules, no stop). A result whose low,
  middle and high ground, water and other ground are far from the source's (the sum of the share differences above
  0.35) is made again with another seed: up to 4 tries (2 above 128 x 128 tiles); the nearest is kept.
- TER-115: Remix brush (TRemix), Terrain mode (apps/editor/core/remix_tool.inc): in the group's button of Spray and
  Jumble (group 1), after Jumble, in every kind; its icon (remix: two arrows that cross, both to the right) is also the
  Generate map page's Remix base. The remix reference is the bounding box (in tiles, 8 x 8
  at the least: Isometric learns windows of 3 x 3 corners) of the terrain selection: picking the Remix brush with a
  selection, or the map's menu item "Use as remix reference" on a selection (it also picks the Remix brush), makes it
  the reference and clears the selection (a selection too small: a message, and the
  reference does not change); a blue box shows it while the Remix brush is on. One reference per map (by the open,
  Editor::openMark), kept while the program runs. With no reference (none set on the map), the reference is the whole
  map, and no box shows. The brush collects the tiles of its footprint (the brush's size and
  shape) along the press. At the release a thread makes the new terrain (the area shows in gray;
  Esc, another edit or another map stops it, and the terrain does not change); the result goes on the map when no other
  press or stroke is on, as one undo step; the status bar says how many tiles changed. Isometric (the kind; the map needs its ISOM): remixFillIsom: the ISOM corners of the area's rects get terrains
  by TER-112's overlapping model, from the reference's 3 x 3 windows (left-right mirrors) and the whole map's windows
  at 2% of their weight (for the joins); the corners round the area stay fixed and the fill fits them; when no fill
  fits them (40 tries), a fill that does not, and the terrain engine fits the join. When the ISOM could give fewer than
  9 in 10 of the reference's tiles (remixIsomShowsTiles; the game's terrains), the reference's windows are from the
  corners made from the map's tiles (remixTileCorners). When it could give fewer than 9 in 10 of the tiles round the
  area (its bounds and 2 tiles more), the area gets new tiles as in the other kinds (an isometric fill would make the
  tiles there again from that ISOM). Other kinds: remixFill (TER-113's
  tile model on the reference's tiles; pairs of the reference and the whole map, no other maps; the tiles round the
  area stay). A new seed each time. No symmetry copies (the Remix brush does not use the top bar's symmetry). At
  exit the thread stops before main returns (remixShutdown). `learned_gen_test` checks the isometric fill on two maps: new
  terrain in the area, no new invalid diamonds, the corners round it stay, the same seed gives the same terrain.
  `--check remix-brush` (on the open map): in Isometric and in Rectangle, a stroke with no reference and no selection
  (the reference is the whole map), then a stroke after a selection (the reference is the selection), each change the
  area as one undo step and nothing else (Isometric: but the tiles up to 4 across and 3 up or down from it, which the
  terrain engine fits), and Esc stops a remix with no change. `--check remix-brush-shot:before` and `:after` make the help's pictures.
  TER-116 has the remix's progress bar.
- TER-116: The Remix brush's progress bar (apps/editor/core/remix_tool.inc, remixBarPaint). While the
  thread of TER-115 makes the terrain, a bar shows at the top middle of the map view (over the map, 400 px wide at
  the most; none in a view too small for it): "Remixing… 1234 of 2000 tiles", a track along its bottom edge with the
  same part filled, and Stop. The total is the area's tiles; the tiles done are the solver's cells that have their
  value (RemixProgress, terrain_learn.h; Tiles: the area's open tiles; Isometric: the windows of the corner lattice, as
  the same part of the area's tiles). The number goes back when the solver steps back (a dead end clears tiles) or
  starts a new try (TER-117: a contradiction goes back to a checkpoint); from the second try (Isometric) the text
  adds ", try 3". Before the solver starts, the text is "Remixing…" and the track is empty. Stop is as Esc: the thread stops and the terrain does
  not change. A press on the bar does not go to the map. The bar goes when the result is on the map or the remix
  stops. `--check remix-brush` checks that the progress is at its total when a remix is done, and that a press and a
  release on Stop stop a remix with no change and the bar goes. On the Generate page, Remix (kind 3) has the same bar at
  the bottom of the preview while it runs (NewPageView::paintProgress): "Reading the map…" until the solver
  starts, then "Remixing… N%" (", try N" from the second try), the time in seconds from 1 s on, a track and Stop.
  Stop keeps the tiles so far in the preview, and no new preview starts by itself until a setting changes or Generate
  is selected again. The line under the preview shows "Made in X s" when the remix is done (", N tries" when it made more than one try), and "Stopped.
  Select Randomize map or change a setting." after Stop.
- TER-118: Create on the Generate page with Remix uses the preview's map when the preview is done for the page's
  choices (the same seed gives the same map): it makes no new remix. While the preview is not done, Create makes the map.
- TER-124: Remix terrain, the map's menu on a terrain selection (Terrain mode, every kind; the item shows only with a
  selection; remixSelection, apps/editor/core/remix_tool.inc). The area is the selection's tiles (its shape or mask,
  as Protect terrain's) that are not protected. The rest is as a release of the Remix brush (TER-115): the same
  reference (the one set on the map, else the whole map), thread, bar (TER-116) and Stop, a new seed each time, and one
  undo step. Protected tiles stay (TER-42), and the new terrain fits them. The selection stays, so the same item makes
  another result. The tool does not change. No options. A selection of only protected tiles: a message, and no remix.
  `--check remix-brush` checks, in Isometric and in Rectangle, that the area is the selection's tiles that are not
  protected, that nothing else changes (Isometric: but the tiles near the area, as TER-115), that the protected tiles
  and the selection stay, and that one undo step gives the tiles back.
- TER-125: Select terrain, the map's menu in Terrain mode: the terrain selection becomes every tile of the map of a
  kind, and the Select tool is on. The kinds: each isometric terrain on the map (the tiles round each of its corners, as
  the Magic wand takes them, so its cliffs and edges too); Same terrain as here (the terrain of the corner at the click;
  a map with no isometric grid: the tiles of the same tile or terrain, as the wand's Rectangle rule); then by the tiles'
  flags (also the commands select.terrain.*): Low, Middle and High ground (walkable tiles by the game's height of a
  whole tile, sightHeightKind), Unwalkable (fewer than 8 of 16 minitiles walkable), Buildable, Unbuildable, Blocks
  vision and Provides cover. No tile of the kind: a message, and no selection. Tests: `map-select-ground`,
  `map-select-terrain-menu`.
- TER-135: The edges of terrain, and changes to the terrain selection.
  - An edge tile (Editor::edgeTiles) is a tile that the isometric rules, or a mod terrain's set, have for the rects of two
    terrains: a cliff, a shore or another border. A tile of the inside of a terrain is none, and neither is a null tile
    or a tile of no isometric terrain. The tiles under doodads count, not the doodads.
  - Edges (Shift+W, in the group of Select): a click selects the edge tiles of the area that the Magic wand takes in
    Isometric (in every kind), with all the rows of a cliff that the area has a part of (Editor::edgesOf). Shift adds,
    Ctrl removes, as with the wand.
  - Change selection, in the map's menu on a terrain selection (also the commands select.change.*): Edges only, Without
    edges, Invert (every other tile of the map), Grow and Shrink (one tile on each side, corners too; Shrink takes
    nothing off at the map's border). The Select tool is on after it. A change that leaves no tile: a message, and the
    selection stays.
  - The outline of such a selection (and of Select terrain, TER-125) is on its tiles, also in Isometric.
  - Tests: `map-select-edges`, `map-select-change`.
- TER-122: The New page is the one page that makes a map (docs/dev/new-map-page-plan.md; SHL-74). It takes the place of
  the New page of before and of the Generate map page; File > New > Generated map and the Generate map card are gone.
  - **Start from** (the left column, a list row each with its icon): Blank (the default value), Noise, Image, Remix, Copy
    a map. They are TER-101's bases (Blank: MeleeSettings::blank; Noise: layers; Image: kind 5; Remix: kind 3) and Copy
    a map: a new map with the size, tileset, terrain and doodads of a map file (Editor::newMapFromTerrain; the file does
    not change). A Cosmonarchy map's page has the same sources and features: its generators use the game's terrains
    with the mod's data (the mod's own terrains are not generated yet).
  - There is no Features choice (Scenario or Melee: taken out 2026-12-12, the owner's decision): Blank and Noise are
    kind 4, and the Bases section (TER-123) adds the bases. The page does not offer the kinds 0 (the Melee layout,
    TER-85), 1 (TER-98) and 2 (TER-99). The generator still has them.
  - **Blank** with no bases is a flat map: Width and Height (16 to 256 tiles; the slider, the arrows and the wheel go to
    the sizes of TER-50, a typed number can be between them) and Terrain (a dropdown of the tileset's terrains: the
    terrain on the whole map). It uses no generator and has no seed. The preview shows its tiles at once.
  - **The preview** is a square in the middle, as large as the page's height lets it be. It is made again after each
    change, on a worker thread: the map and its picture are made there, so the page's controls answer while it works.
    A preview that takes more than half a second shows one status, "Generating…", on the preview (Remix shows its
    progress bar, TER-113); no other text says that the page works. Zoom out and Zoom in (buttons at its bottom right)
    and the wheel on the preview zoom it as the map's view (VIEW-21 to VIEW-26), from 1 to 8 times: the wheel 1.2 times a
    notch with the place under the mouse staying; the buttons, Ctrl++ and Ctrl+- 1.25 and 0.8 times round the middle;
    Ctrl+0 is 1; with Smooth zoom on the zoom glides to its goal. A drag of the zoomed map moves it, with the left
    button; the middle button does what Program options > Middle button hold says: Drag map (the map follows the
    mouse) or Pan map (the map moves toward the mouse, faster the farther the mouse is from where the button went
    down, as in the map view).
    The preview's map has the doodads that Create puts on the map (MeleeSettings::previewDoodads). There is no larger preview in a dialog (taken out 2026-12-12). Copy a map
    shows the map's picture.
  - **Under the preview**, for a source with a seed (not Blank with no bases, not Copy a map): Previous generation and Next generation at the left; Randomize map
    (Space; "New seed" before 2026-12-13) and Randomize settings at the right, each with the shuffle icon; the read-out and the problem (with bases: TER-123). The buttons that
    add a feature (Base, High ground, Lake: TER-100) are gone with the Melee layout. Copy a map shows the map's details
    there.
  - **The right column** scrolls; the preview and the left column stay. The shared settings: an EUD project's Name,
    Location and Output file; Tileset (not for Remix with a map, not for Copy a map); Width, Height and Terrain (Blank
    with no bases) or Map size and Height in one row (the width and the height, each 64 to 256 tiles in steps of 16:
    Noise, Image and Remix make maps of any two sides, MeleeSettings::size and sizeH; the preview shows the map in its
    proportions); Format (SHL-143). Then the source's main settings:
    - Noise: the Terrain fields, then Layout (Symmetry: a row of the pictures of the map editor's symmetry tools, the
      mirror line and the turn dots, for None, Mirror left-right, Mirror top-bottom, Mirror both and Turn 180°;
      Doodads). The generator's own bases and paths (shapeBases) are not used.
    - Blank and Noise: the Bases section (TER-123), above Advanced.
    - Image: the image's card (its picture, name and size in pixels, as a Remix map's card) with Select image..., then
      Fit, Make as, and Read as or Match; with Read as Light and dark: Contrast, Water below, High ground above and
      Invert; with Read as Colors: Colors as, and Order for Own colors; Transparent (Ground or Null) when the image has
      transparent pixels (TER-106).
    - Remix: the map's card, Add map..., Tiles, and Symmetry (Isometric) or Layout (Map's tiles).
    - Copy a map: Map (a field with Browse...).
  - **Advanced** (closed by default; only for a source with a seed) has the other settings: Melee: Water place, Land
    scale, Uneven edges, Main size, Ramp width, Choke width, the minerals and geysers (Main minerals, Natural
    minerals, Other minerals). Noise with Scenario: Smallest shape. Image: Doodads, the Terrain fields. Remix: Upside-down parts
    and the Contradictions rows (TER-117, TER-119). Then Seed: the seed code's field with Copy,
    Unpin all (N) while something is pinned (TER-93, TER-94), and Retry with new seeds (a checkbox, off by default; not
    for Image): a generation that fails (an error, or a Melee map whose check found a problem in every attempt) is
    made again with a new seed, up to 5 times in a row; the message line names the attempt. Each retry is a generation
    of the list (Previous generation goes back to it).
  - **Terrain fields** (TER-114's layers; the page calls them fields) start with a bar of the fields' amounts in their
    terrains' colors (the rest is the ground), and the names of the rows' columns: Terrain, Amount, Size, Edges. Each
    part of the bar has a handle at its right end (the width cursor): a drag, or the wheel on it, makes the field's
    amount larger or smaller (1 to 60). Fields that the features set (the sea and the high ground with Melee and
    Image) have no handle. A field's terrain dropdown shows each terrain with a picture of its tiles. Add field adds one.
  - **Number rows**: the wheel anywhere on a number's row steps it (SHL-142), the box, the label and the unit too.
  - **Report feedback** (the right-click menu, the top bar) from the page carries the page's choices: the kind of map,
    the format, Start from, the features and the settings' state line (SHL-39).
  - **The bottom bar** has Cancel and Create, and at its left the problem that keeps Create off (SHL-75). Create with a
    seed makes the generator's map (TER-118 for Remix); the Format row applies to each source. Create after the
    Remix bar's Stop makes the map of the tiles made so far, with null tiles where the remix made none (no new
    remix runs; the map's isometric terrain is not that of the tiles).
- TER-123: Bases (the New page's section for Blank and Noise, above Advanced; closed and off by default). Its header
  opens it; Add bases (MeleeSettings::addBases) puts bases on the terrain that the source makes, and then shows
  Players (2 to 8 start locations), Expansions (0 to 7 for each player: basesPerPlayer less the main), Rush distance,
  Main minerals (9 by default) and Expansion minerals (5 to 10; naturalFields and otherFields). An expansion is no
  player's base. Each base has a geyser (no switch: the owner's decision of 2026-12-12). The bases need a symmetry (the owner's decision of
  2026-12-12): Add bases with Symmetry None selects Mirror left-right (2 players) or Mirror both; Symmetry None sets
  Add bases off; Blank with bases shows the Symmetry row in the section. The places: walkable ground of the largest
  walkable area (the middle tile open, and 25% or more of a box of 17 x 13 tiles round it walkable on one level; more
  open ground counts for a place), picked by the seed. Each base makes the ground that it needs: the terrain at its
  middle fills an area of 20 x 16 tiles with 8 corners round it (Editor::fillTerrainPolygon: the ISOM fits the
  terrain round it), so water, cliffs and other levels in it go. The rest of the terrain is the same with and without
  the bases for the same seed and settings (the doodads keep off the bases). The mains are as far apart as the rush distance
  asks (0.8 of its tiles in a straight line, 24 tiles or more), each gets a natural 14 to 34 tiles from it, and the
  other bases go far from all bases (16 tiles or more). The terrain's symmetry (Layout > Symmetry) copies each place,
  so the map has the same bases for each player. The bases have no symmetry of their own. Each base gets its minerals, geyser and town hall place as the Melee
  generator's bases (the fields on the side away from the middle of the map); a main gets a start location. A copy
  of a place gets the units of the orbit's first place, mirrored exactly (where they do not fit, its own). The town
  hall places of the naturals and the other bases stay free of other bases' resources. There
  are no cliffs round the bases and no ramps are made. Fewer players than the symmetry's copies (2 players with
  Mirror both): the start locations are at the copies opposite each other, the other copies get no base, and Rush distance is the distance between those two. The preview shows the bases as a Melee preview did: a ring for
  each base's ground (the player's color for a main, the neutral gray for an expansion), with a size handle at its
  right, a dot in
  the player's color for a start location, and small dots for the mineral fields and the geysers
  (MeleeResult::rings, dots). A drag of a ring moves that base (and its copies, by the symmetry): its place is a
  pin (MeleePins::Node, slot: the place's number; in the seed code as n<number>), the map is made again, and the base
  makes its ground at the new place, on water or cliffs too (not open ground there: the terrain of the nearest open
  ground, joined to it). The drop also pins the other bases at their places, so they stay. A drag of a ring's handle sets the size of the base's ground (the
  pin's radius, 6 to 20 tiles; 9 with no pin: an area of 20 x 16 tiles, larger and smaller in proportion). The mouse
  pointer over a ring is the move pointer, over a handle the size pointer. A right-click on a ring takes its pin away. Another number of Players takes all pins away. The check: each start location is joined to the others by
  ground and a path joins each pair (analyzePathing). No ground is made to join them (a path between the bases is not wanted): the page shows the warning. No room for a start location is a problem too. A problem shows
  under the preview, and Retry with new seeds makes the map again. The read-out: the rush distance (TER-95's) and the
  bases. Blank with bases is a flat map of the first terrain, of Map size by Height (each 64 to 256), made by the generator
  (it has a seed). Image and Remix have no Bases section: the same placing fits their maps of isometric terrain, but
  it is not offered yet.
- TER-121: Measure (the ruler) is in the Select group of the Terrain tool strip, after Select, Lasso and Magic wand, in
  every terrain kind. It is Measure line: a drag draws a line on the map (free, in pixels, in the map), with its length in
  tiles (32 pixels, one decimal) at its end, in the locations' names' font, while it is drawn and after. With Shift
  its two ends go on the lines of View > Grid (32 x 32 at first), the tiles it goes through fill (one in each step of
  the longer axis, as the Line tool's in Rectangle terrain), and the label is their number; the line stays until the next drag or Esc, and
  Measure line has no card. The area's Measure tools are in Tools > Measure terrain area (area.draw: the area's tool
  used last, Measure brush at first). Their Measure card
  has its shape (Brush, Rectangle, Polygon), which is the Measure tool in use: Measure
  brush (a drag marks tiles with a brush of W x H tiles, the strip's size; Alt+wheel: its size), Measure rectangle (a
  drag marks the tiles in a box, at the release) and Measure polygon (clicks put corners on tile corners; a click on the
  first corner, a double click or Enter closes it and marks the tiles in it; a right click takes the last corner away).
  Ctrl (Ctrl+drag; Ctrl+click on a polygon's first corner) takes tiles out. While a Measure tool is in use, the Measure
  card (a floating card, top left of the map's area at first) shows the marked area in Nexus areas (12 tiles): All,
  Walkable, Buildable (terrain only), and Clear. The mouse on a result shows that area on the map; a click keeps it. The
  card does not take the keyboard; its x closes it until a Measure tool is picked again. Ctrl+Z takes back a step (a
  corner, a stroke, a clear; 20 steps) while a Measure tool is in use and there are marks, never the map's steps. Esc
  takes the polygon's corners away, else clears the marks (Esc with neither: as in the other tools; a running remix
  stops first). The marks never change the map and are not in its undo history. Another tool hides them; a change of
  the map (an edit, a new selection) or another map tab clears them. The command area.draw picks the Measure tool used
  last (Terrain mode); area.clear clears the marks.
- TER-120: The tile grid's right-click menu (on a tile or an empty place) has Zoom without resizing panel (off by
  default; the settings file keeps it). On: Ctrl+wheel in the side bar's grid makes the tiles bigger or smaller (100% to
  400%, the tile under the pointer stays) and the panel keeps its width, as in a floating panel. Tiles wider than the
  panel: a horizontal scroll bar above the footer, and Shift+wheel or a horizontal scroll moves the grid to the side.
  Off: Ctrl+wheel makes the side bar wider or narrower, and the side bar's grid fits its width.
- TER-119: Contradictions in a Remix of the map's own tiles (Tiles: Map's tiles; RemixParams::tileRepairs,
  tileFixes, tileTries; terrain_learn.cpp RemixTileSolver). It does not start again: when no tile fits a place, it makes
  the area round it again; after Repairs before forcing a tile (1 to 1000; the default value 12) at one place, it puts a
  tile there that does not fit. Then Fix passes (0 to 50; the default value 5) make the areas with such tiles again.
  When the result's terrain shares are far from the source's, it makes the map again, up to Tries (1 to 100; the
  default value 4), and keeps the best. The Generate page shows the three under Contradictions (folded) when Tiles is Map's tiles.
- TER-117: Contradictions in an isometric Remix (RemixParams::attempts, goBack, restarts; terrain_learn.cpp RemixWave).
  When no pattern fits a place, the solve goes back to its last checkpoint (one each 4% of the map's places) and tries
  again with other picks; a checkpoint that fails 4 times goes, and the one before it is used. It keeps up to Go back
  checkpoints (1 to 10, 4% to 40% of the map; at most about 192 MB). After Attempts before restarting (0 to 10000; the
  default value 400) in one try, or with no checkpoint left, the map starts again; after Restarts tries (1 to 1000;
  the default value 100) it stops with "The remix did not finish. Try another seed". The Generate page shows the three
  under Contradictions (folded) when Tiles is Isometric. The Remix brush uses the default values.
  `learned_gen_test <install> remixtries <size> <seeds> <maps...>` gives each seed's tries and attempts.
- TER-114: Terrain layers (MeleeSettings::layers; GenLayer in terrain_gen.h). A layer is a terrain (any of the
  tileset's generator terrains but the base ground), an amount (0 to 60% of the map), a size (Tiny, Small, Medium, Large,
  Huge: shapes of about 6, 12, 24, 48 and 96 tiles) and edges (0 smooth to 100 rough), on or off. Each layer has its own
  noise: one octave at its size and two finer ones, weighted by its edges. A terrain's amount is the sum of its layers'
  amounts that are on; its layers share it by their amounts, so two layers of one terrain at two sizes give mixed shapes.
  The order of the layers has no effect. A terrain goes only on its parent terrain (the ISOM rules), so a terrain with
  little parent ground gets less than its amount; a parent with no layer (High Dirt under a High Grass layer) gets one
  of its own, 3/4 of the amount at 1.5 times the size. A terrain with no layer that is on gets none (it can still show
  as a border). All layers off: the ground alone. Default layers (a new page, and a tileset whose terrains the layers do not
  have): the sea and the high ground at Large, then the tileset's largest patches that are not blocky, 5 layers in all.
  Random settings (Noise, and Image as isometric terrain): 2 to 5 layers of random terrains, amount 4 to 30%, size mostly
  Small to Large, edges 5 to 85.
  A row each: a dropdown of the terrains with their colors, the amount (a slider and the number), the size (five dots
  of growing size), the edges (a small slider), then the share that the terrain got in the last preview (on its last
  layer's row; with the warning icon and its reason when it got less than half of its amount), Show or hide (the eye),
  and, when the pointer is on the row, Randomize (the dice: a new amount, size and edges, the terrain stays; a new
  preview) and Remove (the last layer is hidden, not removed). Add layer (a terrain with no layer yet, Medium, 10%). With features (Melee, Scenario, RPG), High
  ground and Water put the high ground and the sea, so their layers do not show and the dropdowns do not have them; with Image, their rows show dim with a
  lock. Blank has no layers. `gen_test` checks each tileset: a valid ISOM, a 15% sea layer gives 8 to 24% sea, two high
  ground layers and a patch layer give their terrains, a terrain with no layer gets at most 1%, the same seed gives the
  same map, Blank gives the base ground only, a layer on the high ground with no high ground layer gives its shapes and
  less than 60% high ground.
- TER-97: A base that no player owns (its nearest other player's main is less than 1.15 times as far as its own player's
  main) has the neutral color (gray) on the preview; the mains, naturals and the other bases have their player's color.
- TER-96: Distances are ground distances in tiles (not seconds). The values 0, 50 and 100 stand for the corpus' percentiles (docs/dev/
  research-terrain-generation.md, sections 3, 3b, 6b); `melee_gen_test` checks presets against them.

### Creep and fog

- TER-77: Creep (View > Map content > Creep) shows the creep at the start of a game. Makers are Hatchery, Lair, Hive, Creep
  Colony, Sunken Colony and Spore Colony (by type); a Hatchery and a Creep Colony make creep only when complete. A maker's
  area has half axes 320 x 200 pixels. A tile can carry creep when it is not unbuildable, not partly walkable, and the
  tile south of it is not unbuildable. The bottom row and five tiles at each end of the row above are unbuildable.
- TER-78: Start creep is each maker's footprint plus the tiles of its area that 8-neighbor steps reach over carriers that no
  other building stands on. A building that requires creep gets its footprint's carrier tiles. Creep tiles the map's
  terrain has are kept.
- TER-79: A creep tile is a tile of CV5 group 1 (the creep group), variant 0 to 5, with a chance of 4 percent for 6 to
  12, drawn once for each session. A tile with no creep next to creep gets an edge frame (37 frames, the tileset's creep
  GRP) from its neighbors. A creep-group tile the map has in its own terrain keeps its picture. A live game shows its
  own creep.
- TER-80: Fog at the start is the CHK MASK section: one byte for each tile, bit p set means unexplored (black) for player
  p + 1. Tiles that MASK does not have are 0xFF.
- TER-81: Paint fog and Erase fog (Shift+F; in the Spray group of the tool strip, after Spray, Jumble and the Remix
  brush) change MASK for the players selected under the tools (1 to 8; at
  least one), with the brush, a rectangle or a fill. One edit is one undo step, "Change the fog of war". While a fog tool
  is on, the overlay shows the MASK of those players only: dark where all have fog, gray where some have it.
- TER-82: View > Display > Fog of war shows what the players see at the start. The Overlays card's Fog of war row has a
  drop-down: All players (the default: what any of players 1 to 8 sees; unexplored where all of them have it unexplored)
  or one of players 1 to 8 (with the shared vision of its force). Units' sight: the project's units.dat Sight Range, else
  the game's. The sight is in 8-pixel cells (the minitiles): the unit's tile and the 8 tiles round it, and a circle of
  radius range + 1 tiles and a half round the unit; a ground unit's sight goes in straight lines out from the minitile it
  stands on and stops at a minitile higher than that one or one that blocks vision (VF4), which is not seen; a flying unit
  sees all of the circle; start locations see nothing. The fog is smooth: each cell's darkness (seen 0, else its tile's
  explored gray or unexplored dark) is blurred over 5 by 5 cells; zoomed out, whole tiles (a tile with a seen cell is
  seen). The fog tools' view (TER-81) stays in whole tiles.

### Terrain overlays

- TER-83: View > Display > Terrain flags has these views: Walkable ground, Ground height, Sight height, Sight-blocking ground,
  Buildable ground, Creep ground, Cover ground, Doodad tiles, Not isometric terrain. The Display options card takes each
  name from its menu command, so the two are always the same. They come from the tileset (VF4 and CV5 flags) and the map's tiles. The colors are in
  Program options > Overlays. The shapes are made again when the terrain, tileset or view changes.

### Mod terrains

- TER-84: A mod's terrains (`Tileset::modTerrains`) have ids from 64. The ISOM keeps the shapes of a stand-in game terrain
  with the same border to the ground; the brush puts the mod's pieces in place of the stand-in's tiles. Variants of a mod
  terrain are not in the terrain list. The Rectangle tools use a mod terrain's fill pieces. See [mods.md](mods.md).

## 3. Invariants

- TER-I1: After every terrain edit the ISOM has no invalid diamond (`invalidDiamonds() == 0`; border diamonds are
  skipped, as StarEdit does not keep them consistent).
- TER-I2: ISOM, TILE and MTXM change together in one edit and one undo step. A stroke with symmetry is one step.
- TER-I3: Protected tiles never change by a terrain edit (TER-42).
- TER-I4: Doodads keep their tiles under a terrain edit when `keepDoodads` is on.
- TER-I5: The same seed and settings give the same generated terrain (TER-52); the Melee generator gives the same map
  bytes for the same settings, seed and pins (TER-92).
- TER-I6: The core's tiles match StarEdit's: the 10 reference brush tests are exact, and a map's tiles made again from
  its ISOM match the original on Blizzard's maps (isom_test fails below 0.99 for a tileset).
- TER-I7: The core in `third_party/IsomTerrain` is not edited. A fix goes in the adapter (`isom_core.cpp`) or is offered
  upstream.
- TER-I8: A mirrored version and a custom terrain never change the source map or the map file. The tiles of a stamp are in
  the user's folder only.

## 4. Deliberate tradeoffs

- The core stays as StarEdit makes it (exact reference results, 4 to 8 times faster) and StarDraft's own features are
  on top of it (repair, 0.5 brush, shapes). Where the core would give StarEdit's null tile on a map StarEdit would not
  make, the repair step wins over exactness (TER-14).
- The tile variants are StarEdit's random rule, not a learned choice (the learned one only imitated it). The learned
  tables are gone; every answer comes from the CV5.
- Rectangle (Solid) and Tile do not change the ISOM. A hand-placed tile is a "tile not from ISOM", and a later isometric
  stroke may replace it (TER-39). This keeps tile control exact and the ISOM valid.
- The mirrored version is direct artwork mapping, not ISOM mirroring: reflected cliffs are not always valid terrain
  (TER-68), so the user checks the joins.
- Doodads stay under terrain edits where the new terrain fits them (TER-44); a terrain edit can remove doodads that no
  longer fit and units (TER-45), and says so.
- Ramps and bridges are learned from the game's maps and approved examples, not drawn by a general rule; the Bridge tool
  is hidden in public builds until reviewed (TER-70).
- The Melee generator makes a plateau that no ramp fits low ground rather than leave it cut off (TER-89), and places
  plateaus only where they keep away from the bases and paths (TER-88): a map can have less high ground than its Height
  step asks. Ramps are as wide as the cliff takes (the Ramp width is asked for,
  not promised).
- Custom terrain files have an open name and format so other editors can read them, and they live outside the map (TER-60).
- Symmetry choices live in local editor settings and not in the map file (TER-59).
- The generator uses data derived from Blizzard's maps and the tileset (shares, walkability, height), never hand-set per
  tileset rules.

## 5. Non-goals

- No editing of tileset art or flags (CV5, VF4, VX4 are read only).
- No terrain outside the eight Blizzard tilesets and a mod's terrains.
- No raw ISOM editing in the terrain tools (a mod's rules have their own tool: [mods.md](mods.md)).
- No StarEdit-compatible doodad checks inside the ISOM core (the editor does them).
- No exact StarEdit reproduction of the glitches on maps whose ISOM StarEdit would not make.

## 6. Code map

- ISOM and tiles: `include/stardraft/isom.h`, `isom_core.h`, `src/isom.cpp`, `src/isom_core.cpp`,
  `third_party/IsomTerrain/`, `tileset.h`, `src/tileset.cpp`, `terrain.h`, `src/terrain.cpp`.
- Editor terrain edits: `src/editor.cpp` (`paintBrush`, `applyCore`, `applyTerrain`, `resizeMap`, protected tiles,
  symmetry), `include/stardraft/editor.h`.
- Tools and input: `apps/editor/core/palette_tools.inc`, `map_input.inc`, `map_edit.inc`, `map_edit_commands.inc`,
  `terrain_shapes.inc`, `tiles_edit.inc`, `tiles_walk.inc`, `tile_variations.inc`, `views_tiles.inc`, `views_toolstrip.inc`,
  `remix_tool.inc` (the Remix brush and fill).
- Generation and new map: `src/terrain_gen.cpp`, `src/new_map.cpp`, `apps/editor/core/views_new_page.inc`.
- Melee generator: `src/map_gen.cpp`, `src/map_gen_image.cpp` (maps from a picture), `src/map_gen_parts.h`, `include/stardraft/map_gen.h`, `apps/editor/core/views_new_page.inc`, `views_new_page_rows.inc`, `views_new_page_paint.inc`,
  `apps/editor/sdl_new_page.inc`, `tools/tests/melee_gen_test.cpp`.
- Learned terrain (Make from Remix; Tile patterns in the generator only): `src/terrain_learn.cpp`, `include/stardraft/terrain_learn.h`,
  `tools/tests/learned_gen_test.cpp`.
- Mirror: `src/terrain_mirror.cpp`, `apps/editor/core/mirrored_copy.inc`, `website/help/terrain-mirror.html`.
- Custom terrain: `src/terrain_stamp.cpp`, `apps/editor/core/stamps.inc`, `views_stamps.inc`.
- Symmetry copies: `src/symmetry_copies.cpp`, `apps/editor/core/views_symmetry_copies.inc`,
  `website/help/symmetry-copies.html`, `docs/superpowers/specs/2026-11-23-symmetry-rotation-design.md`.
- Ramps and bridges: `src/ramps.cpp`, `src/bridges.cpp`, `src/passages.cpp`, `src/data/ramp_kits.inc`,
  `src/data/bridge_kits.inc`, `apps/editor/core/views_passages.inc`.
- Creep, fog and overlays: `src/creep.cpp`, `apps/editor/core/creep_layer.inc`, `fog_layer.inc`,
  `terrain_flags_layer.inc`, `protected_layer.inc`.
- Older docs: `docs/dev/isom-terrain-plan.md`, `docs/dev/solid-terrain-brush.md`.

Other files of this area:

- `src/data/terrain_shares.inc`: the average share of each ISOM terrain in Blizzard maps, for the generator (generated).

## 7. Tests

- `tools/tests/isomterrain_test.cpp` (10 StarEdit reference brush and resize tests), `isom_test.cpp` (all maps: store
  without edits keeps data, valid diamonds, tiles made again from the ISOM, random paints), `editor_test.cpp`.
- `tools/tests/gen_test.cpp`: valid ISOM for every tileset, 256 x 256 in under 1.5 s, non-square maps, 0.5 features,
  determinism, shares, exact symmetry, `Editor::generateMap`. `new_map_test.cpp`: the new map's sections and sizes.
- `tools/tests/ramp_test.cpp`, `bridge_test.cpp`: example ramps and bridges are found again.
- `tools/tests/creep_test.cpp` (Hatchery 200 tiles, Colony 196, carriers, edge frames, variants about 4 percent),
  `terrain_mirror_test.cpp`, `symmetry_copies_test.cpp`, `symmetry_editor_test.cpp`, `terrain_render_test.cpp`.
- Snapshot cases (`tools/sdl_snapshots.py`): `map-terrain-brush`, `map-terrain-brush-sizes`, `map-brush-diamond-height`,
  `map-terrain-select-*`, `map-terrain-paste*`, `map-terrain-mask*`, `map-protect-terrain`, `map-terrain-rect*`,
  `map-solid-brush`, `map-solid-size3`, `map-solid-mirror`, `map-rect-variants*`, `map-terrain-kind-keys`,
  `map-custom-terrain`, `map-rect-copy-stamp`, `map-terrain-mirror`, `map-terrain-turns`, `map-symmetry-menu`,
  `map-symmetry-strip`, `map-creep`, `map-terrain-fog`, `map-view-fog`, `map-terrain-flags-*`, `map-terrain-off-map`,
  `cmbw-solid-brush`, `cmbw-rect-variants`.

## 8. Open questions

- The Alt+click pipette and the Ctrl+click eyedropper both pick the terrain under the mouse in `map_input.inc`
  (Isometric and Rectangle; in Tile mode Ctrl+click adds the tile, TER-27). Both work in the code. Whether Ctrl+click stays is a product decision.
- The Replace tool (`TReplace`) is in the tool enum and `Editor::replaceTerrain` exists, but no strip button uses it.
  Whether it is a user feature is not clear.
- `docs/dev/isom-terrain-plan.md` still has measured numbers from 2026-10-17. They are history, not rules.
