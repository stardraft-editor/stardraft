# StarDraft 2 feature showcase: the script

One short card and one short video for each feature. The format, the limits, the maps and the recording rules are in
PLAN.md. `python -I tools/video_cards/showcase.py check` checks this file; `list` shows what is recorded.

A feature: `### NN.MM Name`, then Card (the card's one line), Tags, Map, 1 to 3 scenes (`N. "caption" - what the
recording does`) and Still (the picture for the card before its video plays).

## 01 Paint terrain
Chips: Brushes and cliffs | Fill and spray | Shapes and ramps

### 01.01 Brush
Card: Paint high ground and water. Cliffs and shores form for you.
Tags: melee, ums, tour
Map: blank40
1. "Paint high ground: the cliffs follow" - Terrain mode, [Q] "high dirt", size 2, paint a plateau top right.
2. "Water gets its shore" - [Q] "water", size 1, paint a pond in the open ground.
Still: the plateau with its cliffs, the brush outline on it.

### 01.02 Brush shape and size
Card: Paint with a diamond, square or circle, in any size you type.
Tags: melee, ums, tour
Map: plateau40
1. "Brush shapes: diamond, square, circle" - click each shape, one dab of Dirt with each.
2. "[Alt]+wheel changes the size" - Alt+wheel up three steps over the map, one stroke.
Still: three dabs, one of each shape.

### 01.03 Fill
Card: Fill an area in one click. Shift fills every place of that terrain.
Tags: melee, ums, tour
Map: plateau40
1. "Fill an area in one click" - [F], [Q] "high jungle", click the plateau top.
2. "[Shift]+click: every place of that terrain" - Shift+click a Dirt patch; all Dirt becomes Grass.
Still: the filled plateau.

### 01.04 Fill with a mix
Card: Select several terrains. Fill puts them in patches of the size you set.
Tags: melee, ums
Map: plateau40
1. "Select several terrains: Fill mixes them" - Ctrl+click Jungle, Dirt, Mud in the palette, Fill the low ground.
2. "Mix: the patch size" - Mix from 3 to 8, undo, Fill again.
Still: low ground in patches of three terrains.

### 01.05 Spray
Card: Spray terrain in loose patches for ground that looks natural.
Tags: melee, ums, tour
Map: plateau40
1. "Spray terrain in patches" - [A], [Q] "rocky ground", density 25%, spray along the cliff base.
2. "Density: from a few to many" - density to 70%, a second pass.
Still: rocky ground at the cliff base.

### 01.06 Jumble
Card: Mix the terrains that are already under the brush.
Tags: melee, ums
Map: plateau40
1. "Jumble mixes what is under the brush" - [X], drag over the line between Jungle and Dirt.
Still: a soft, mixed border between two terrains.

### 01.07 Shapes
Card: Draw lakes, plateaus and roads with one drag for each shape.
Tags: melee, ums, tour
Map: blank40
1. "Shapes: a lake with the Filled ellipse" - [Shift+C], Water, drag an ellipse in open ground.
2. "A plateau with the Filled diamond" - [Shift+Z], High Dirt, drag a diamond.
3. "Line and Polygon: [Shift] locks the angle" - [I], Dirt, a Shift-locked 2:1 road from the plateau.
Still: the lake, the diamond plateau and the road.

### 01.08 Ramps and bridges
Card: Add a ramp on a cliff, or a bridge over water, in one drag.
Tags: melee, ums, new, tour
Map: plateau40
1. "Ramps along a cliff" - the Ramp tool [J], stroke the plateau's straight south-west edge.
2. "[Shift] turns a ramp back into cliff" - Shift+stroke one end, the cliff comes back.
3. "Bridges across water" - the Bridge tool [H], drag across the lake to the other side.
Still: the ramp close up.

### 01.09 Erase
Card: One key in every mode: terrain goes back to Dirt, objects go away.
Tags: melee, ums, tour
Map: plateau40
1. "[E]: terrain goes back to Dirt" - [E], drag over a corner of the plateau.
2. "In Units mode it deletes units" - [U], [E], drag over four Marines.
Still: the Erase brush over half-erased high ground.

### 01.10 Pipette
Card: Alt+click anything on the map to paint or place more of it.
Tags: melee, ums, tour
Map: plateau40
1. "[Alt]+click selections what is under the mouse" - Alt+click High Jungle, paint with it; Alt+click a unit in Units mode.
Still: the pipette hint at the mouse over High Jungle.

### 01.11 Terrain mask
Card: Paint over only the terrains you choose. The rest stays as it is.
Tags: melee, ums
Map: plateau40
1. "[Alt]+click a terrain: the mask" - Alt+click Dirt in the palette; the chip shows on the map.
2. "Painting changes only the masked terrain" - a large Jungle brush over Dirt and High Dirt; only Dirt changes.
Still: the mask chip and a stroke that stops at the cliff.

### 01.12 Protected terrain
Card: Protect finished terrain. No tool changes it until you unprotect it.
Tags: melee, ums
Map: plateau40
1. "Protect terrain: no edit changes it" - select the ramp, right-click > Protect terrain; it shows yellow.
2. "Paint across it: it stays" - a Water stroke across the ramp.
Still: the yellow protected ramp with water on both sides.

### 01.13 Rectangle and Tile brushes
Card: Paint solid terrain with no edges, or place single tiles from the Tiles list.
Tags: ums
Map: plateau40
1. "Rectangle: solid terrain with no edges" - [Ctrl+Alt+2], High Dirt, a straight block.
2. "Tile: any tile from the Tiles list" - [Ctrl+Alt+3], box-select 2 x 2 tiles in the list, stamp and drag a pattern.
Still: the Tiles list beside a hand-tiled wall.

### 01.14 Tile variations
Card: See every variation of the selected tiles and swap with one click.
Tags: melee, ums
Map: plateau40
1. "Tile variations: point to preview" - select 2 x 2 cliff tiles, move over the Variations strip.
2. "[Alt]+wheel steps through them" - Alt+wheel on one tile.
Still: the Variations strip with a preview on the map.

### 01.15 Remix brush
Card: Paints new terrain like the map's own, or like a part that you select.
Tags: melee, ums, new, tour
Map: ladder
1. "Remix brush: terrain like the map's" - the Remix brush (in the Spray button's group), one stroke over empty ground; the bar counts the tiles.
2. "The result fits the terrain round it" - the cut to the finished stroke: cliffs, ramps and ground like the map's.
3. "Use a part of the map as the reference" - select a base area, right-click > Use as remix reference, one more stroke.
Still: the remixed ground beside the map's own terrain.

## 02 Select, copy and reuse terrain
Chips: Select and move | Copy, turn, mirror | Custom terrain

### 02.01 Select terrain
Card: Select a part of the map to move, copy or fill it.
Tags: melee, ums, tour
Map: plateau40
1. "Select [V], or the Lasso [K]" - [V] drag a selection; [K] draw round the lake.
2. "Magic wand [W]: the whole plateau" - [W], click the plateau; Shift+click adds the ramp.
Still: the plateau selected, its size beside it.

### 02.02 Move terrain
Card: Move a piece of terrain. Its edges fit the new place.
Tags: melee, ums
Map: plateau40
1. "Move [M]: the edges fit again" - select the lake, [M], drag it 8 tiles left.
Still: the lake in its new place, the old place closed.

### 02.03 Copy and paste terrain
Card: Copy terrain with its units and doodads, also into another map.
Tags: melee, ums, tour
Map: plateau40
1. "Copy and paste terrain" - select the plateau, [Ctrl+C], [Ctrl+V], the preview follows the mouse, click.
2. "Paste into another map" - Ctrl+Tab to a second map of the tileset, [Ctrl+V], click.
Still: the paste preview half over the map's edge.

### 02.04 Turn and mirror
Card: Turn or mirror what is on the cursor before you put it down.
Tags: melee, ums, experimental
Map: plateau40
1. "[R] turns, [M] mirrors what you paste" - with a paste on the cursor: [R], [R], [M], click.
Still: the same piece four times, each turned once more.

### 02.05 Create mirrored version
Card: A mirrored copy of the selected terrain, with matching mirrored tiles.
Tags: melee
Map: plateau40
1. "Create mirrored version [Ctrl+Shift+M]" - select the ramp side of the plateau, press the keys.
2. "Paste the mirrored half" - click on the other side of the map.
Still: a base and its mirror image.

### 02.06 Custom terrain
Card: Save any terrain as custom terrain. Use it on every map of the tileset.
Tags: melee, ums, tour
Map: plateau40
1. "Save as custom terrain" - select the ramp, right-click > Save as custom terrain, type "Ramp SW".
2. "Place it anywhere" - [Ctrl+Alt+4], pick it, three clicks along another cliff.
Still: the Custom list as a picture grid.

### 02.07 Custom terrain folders
Card: Sort custom terrain into folders. Find it by name or by picture.
Tags: melee, ums
Map: plateau40
1. "Folders, search and a picture grid" - New folder "Ramps", drag two stamps in, type in the search box.
2. "Hold [Space]: custom terrain in a pie palette" - hold Space in Custom, open a folder ring, let go on a stamp.
Still: the pie palette of custom terrain folders.

### 02.08 Share terrain as text
Card: Copy terrain as text. Paste it from a chat and it is your brush.
Tags: melee, ums
Map: plateau40
1. "Copy as text" - right-click a custom terrain > Copy as text.
2. "[Ctrl+V] of the text makes it the brush" - in a second map, Ctrl+V, stamp it.
Still: the text in a chat window beside the stamped terrain.

### 02.09 Tiles list
Card: Every tile of the tileset in the map's graphics, with filters and favorites.
Tags: ums
Map: plateau40
1. "Every tile of the tileset" - Mode > Terrain tools > Tile, scroll the Tiles list, the filter from All tiles to one terrain.
2. "Add to favorites" - right-click a tile > Add to favorites, the Favorites filter.
3. "[Ctrl]+wheel zooms the tiles" - right-click > Zoom without resizing panel, Ctrl+wheel up twice.
Still: the Tiles list with large tiles.

### 02.10 Resize the map
Card: Make the map larger or smaller on the map. New ground gets your terrain.
Tags: melee, ums
Map: plateau40
1. "Resize map [Ctrl+Shift+R]" - press the keys, drag the right edge 16 tiles out, [Enter].
Still: the resize rectangle with its handles.

## 03 Symmetry
Chips: Mirrors and turns | Rotation scales | Copies for every tool

### 03.01 Mirrors
Card: Paint one side. The other sides paint themselves.
Tags: melee, tour
Map: blank40
1. "One stroke, every copy" - the Symmetry button, Left-right and Top-bottom on, paint a High Dirt main.
2. "[Alt+1] to [Alt+6]: a mirror on or off" - Alt+3 (a diagonal), one more stroke.
Still: a 4-player map with its four copies of a High Dirt main.

### 03.02 Rotations
Card: Up to 64 brushes round the center, for maps with 3, 5 or more players.
Tags: melee
Map: blank40
1. "Brushes: 3 players, one stroke" - Brushes 3 beside the Symmetry button, paint a main and a road to the middle.
2. "8 brushes" - Brushes 8, a ring of small plateaus.
Still: a 3-player map with equal thirds.

### 03.03 Rotation choices
Card: Turn the copies as tiles, as the diamonds do, or in the map's proportions.
Tags: melee, new
Map: blank40
1. "Tile, Isometric or Map rotation" - the ... menu: Tile · 1:1 rotation, Isometric · 2:1 rotation, Map · X:Y rotation; the same plateau with each.
2. "Stable or Precise" - Precise · Rotate the cursor position, one fine stroke.
Still: the ... menu open over two results.

### 03.04 Anchors
Card: Move the center, or add anchors that repeat the pattern elsewhere.
Tags: melee
Map: blank40
1. "Drag the center" - drag the anchor 6 tiles off the middle, paint.
2. "Add symmetry anchor here" - right-click the map > Add symmetry anchor here, paint again.
Still: two anchors, the main one brighter.

### 03.05 Symmetric shapes and Fill
Card: Shapes and Fill copy too. Each copy is drawn again at its place.
Tags: melee, new
Map: blank40
1. "Shapes copy too" - Brushes 4, a Filled ellipse of Water: four lakes.
2. "Fill copies too" - Fill one plateau top with High Jungle: all four change.
Still: four lakes and four plateaus.

### 03.06 Symmetric units
Card: Units, sprites and pasted units get a copy for every side.
Tags: melee
Map: sym40
1. "Place a mineral line once" - Units mode, mineral fields and a geyser; each side gets its own.
2. "Pasted units get their copies" - paste a group of units; the preview shows each copy.
Still: four mineral lines placed with one set of clicks.

### 03.07 Symmetry copies
Card: Turn single copies off, or give a copy another terrain.
Tags: melee, new
Map: sym40
1. "Place this copy: off" - the ... menu > More symmetry options, select copy 3, Place this copy off, paint.
2. "Another terrain for a copy" - select copy 2: High Jungle in place of High Dirt, paint.
Still: the Symmetry options card.

### 03.08 Brush rotation
Card: Turned copies of a tile or custom brush turn their tiles too.
Tags: melee, ums
Map: sym40
1. "The tiles turn with each copy" - Custom, a ramp stamp, Brushes 4, one click (the ... menu: Brush rotation).
Still: one ramp stamp in four directions.

## 04 Make new maps
Chips: Noise, image or remix | Bases for each player | Live preview

### 04.01 New map page
Card: One page makes each new map. The preview shows the map before you create it.
Tags: melee, ums, new, tour
Map: none
1. "New classic map: select what to start from" - the start page's New classic map card; Start from: Blank, then Noise; the preview appears.
2. "The preview follows each setting" - Tileset to Jungle, Map size 96, Height 128.
Still: the New page with a Noise preview.

### 04.02 Terrain fields
Card: Say how much of each terrain the map gets, and how large its shapes are.
Tags: melee, ums, new, tour
Map: none
1. "Terrain fields: amount, size, edges" - Noise: drag High Dirt's Amount up and Water's Size down; the preview follows.
2. "Add field" - Add field, select Grass; the eye hides a field and shows it again.
Still: five terrain fields and their map.

### 04.03 Map symmetry
Card: Mirror or turn the new map so that each player gets the same land.
Tags: melee
Map: none
1. "Symmetry: mirror or turn" - Layout > Symmetry: Mirror left-right, Mirror both, Turn 180°; the preview changes with each.
Still: a Turn 180° preview.

### 04.04 Bases
Card: Add start locations, expansions, minerals and geysers, the same for each player.
Tags: melee, new, tour
Map: none
1. "Add bases: players and expansions" - open Bases, Add bases, Players 4, Expansions 2; a ring for each base on the preview.
2. "Drag a base, or its handle for the size" - drag one ring to open ground (its copies follow), then its handle.
Still: the preview with four start locations and their expansions.

### 04.05 Randomize and go back
Card: Try another map with one key. Go back to a try that you liked.
Tags: melee, ums, new
Map: none
1. "Randomize map [Space]" - Space three times; a new map each time.
2. "Previous generation [Alt+Left]" - Alt+Left twice, Next generation once.
Still: the buttons under the preview.

### 04.06 Zoom the preview
Card: Zoom into the preview and move it, to look at a base before you create.
Tags: melee, ums, new
Map: none
1. "The wheel zooms, a drag moves" - wheel in on a start location, drag to its natural, Ctrl+0.
Still: the preview zoomed in on one base.

### 04.07 Remix a map
Card: Give it a map you like. It makes a new map that looks like that map.
Tags: melee, ums, new, tour
Map: none
1. "Start from Remix: Add map…" - Start from: Remix, Add map…, a game map; its card shows.
2. "A new map like that map" - the bar counts (Remixing… %), then the cut to the finished preview.
Still: the remixed preview beside the source map's card.

### 04.08 Remix with a map's tiles
Card: Remix a hand-tiled map with its own tiles, not only isometric terrain.
Tags: ums, new
Map: none
1. "Tiles: Isometric or Map's tiles" - Tiles: Map's tiles; Layout: Keep, then Mix; the cut to each result.
Still: a remix of a hand-tiled map.

### 04.09 Start from an image
Card: A picture becomes the land: dark parts are water, light parts high ground.
Tags: ums, new
Map: none
1. "Start from Image: Select image…" - Start from: Image, Select image… (a continent); the preview takes its shape.
2. "Water below, High ground above" - drag both values; the shore and the plateaus move.
Still: the image's card beside the map.

### 04.10 Image as tiles
Card: Match a picture with single tiles. Hue and Contrast change the tiles it gives.
Tags: ums, new
Map: none
1. "Make as: Tiles" - Make as from Isometric terrain to Tiles; the preview shows the picture in tiles.
2. "Hue, Saturation, Brightness, Contrast" - drag Hue, then Contrast; other tiles each time.
Still: a picture made of tiles.

### 04.11 Start from a copy
Card: Start a new map from the terrain of another map.
Tags: melee, ums, new
Map: none
1. "Start from: Copy a map" - Copy a map, Browse…, plateau40; the preview shows its terrain.
Still: the copied map in the preview.

### 04.12 Create with doodads
Card: Create opens the map, already decorated with the tileset's doodads.
Tags: melee, ums
Map: none
1. "Doodads: from none to many" - Layout > Doodads from 0 up; trees show on the preview.
2. "Create" - Create; the map opens, zoom in on trees and rocks.
Still: the finished new map.

### 04.13 Seed codes
Card: Copy a map's seed. The same seed gives the same map again.
Tags: melee, ums
Map: none
1. "Advanced: Seed, Copy" - open Advanced, Copy beside Seed; paste it on a second New page: the same map.
Still: the Seed row.

### 04.14 Decorate terrain
Card: Put doodads on a map or a selection, each only where it fits.
Tags: melee, ums
Map: plateau40
1. "Decorate only the selection" - select the plateau, Tools > Decorate terrain > Many doodads.
Still: the plateau full of doodads, the low ground bare.

## 05 Units, doodads and sprites
Chips: Quick picker and pie palette | Place and arrange | Properties

### 05.01 Quick picker
Card: Press Q, type a few letters, place. It works in every mode.
Tags: melee, ums, tour
Map: melee64
1. "Press [Q] and type" - Units mode, [Q] "zeal", Enter, place a row of Zealots.
2. "The same in Doodads and Terrain" - [D], [Q] "tree", place; [T], [Q] "water".
Still: the quick picker over the map.

### 05.02 Pie palette
Card: Hold Space for rings of units, doodads or terrain at the mouse.
Tags: melee, ums, tour
Map: melee64
1. "Hold [Space] for the pie palette" - Units mode, hold Space, move to Terran > Marine, let go, place.
2. "Recent: the items you used last" - hold Space, Recent, let go.
Still: the pie palette with a group's ring open.

### 05.03 Palettes
Card: Search, sort and resize each palette, or make it a floating palette.
Tags: melee, ums
Map: melee64
1. "Search, sort, and [Ctrl]+wheel for size" - type "tank", clear, Ctrl+wheel the items larger.
2. "A floating palette, where you want it" - View > Floating palettes > Unit palette, move it over the map, place a unit from it.
Still: the floating Unit palette over the map.

### 05.04 Players
Card: The number keys set the player of what you place or of the selection.
Tags: melee, ums, tour
Map: melee64
1. "[1] to [8]: the player you place for" - press 2, place Marines; press 3, place more.
2. "Or give the selection to a player" - select the first group, press 4.
Still: three groups in three colors.

### 05.05 Placement rules
Card: Place only where it fits, at the nearest place that fits, or anywhere.
Tags: melee, ums
Map: melee64
1. "Only where it fits: the reason shows" - a Command Center over a cliff; the status bar says why not.
2. "Options > Units > Place anywhere" - the option, place it on the cliff.
Still: the red preview with the reason in the status bar.

### 05.06 Resources and town halls
Card: Keep resources 3 tiles from town halls. A red zone shows where.
Tags: melee
Map: melee64
1. "Resources stay 3 tiles from town halls" - place a mineral field near a Command Center; the red zone (the Display card: Invalid area for resources).
Still: the no-go zone round a mineral line.

### 05.07 Stacked units
Card: Put units on top of each other and select any one from the stack.
Tags: ums
Map: melee64
1. "Options > Units > Allow stacking" - the option, place 6 mineral fields on one spot.
2. "[Alt]+click lists the stack" - Alt+click, pick the third.
Still: the stack list at the mouse.

### 05.08 Unit properties
Card: Change the owner, hit points, energy and states of one unit or many.
Tags: ums, tour
Map: melee64
1. "[Enter]: the unit's properties" - select 5 Marines, Enter, hit points to 50%.
2. "States: cloaked, burrowed, invincible" - select a Lurker, Enter, Burrowed.
Still: the Unit properties window beside the selection.

### 05.09 Move with the keys
Card: Move the selected units to exact places with the arrow keys.
Tags: ums
Map: melee64
1. "Arrows: one pixel. [Shift]: 8 pixels" - select a Zealot, arrow right 4 times, Shift+arrow 3 times.
Still: a unit lined up exactly with a wall.

### 05.10 Arrange
Card: Put the selected units in a row, a grid or a circle, or space them evenly.
Tags: ums
Map: melee64
1. "Edit > Arrange > Arrange in circle" - select 8 Zealots, the menu; they form a circle.
2. "A grid, a row, equal spaces" - Arrange in grid, Arrange in row, then Equal spaces across.
Still: 8 Zealots in a circle round a Pylon.

### 05.11 Replace units
Card: Change every unit of a kind into another kind. The values stay.
Tags: ums
Map: melee64
1. "Select same type" - right-click a Marine > Select same type.
2. "Replace with…: Firebat" - right-click > Replace with…, select Firebat.
Still: the group before and after.

### 05.12 Paste units
Card: Paste to any player, in a line, or into another map.
Tags: ums, tour
Map: melee64
1. "Paste to any player" - copy 4 Marines, [Ctrl+V], press 3, click.
2. "Drag while pasting: copies along the way" - Ctrl+V, drag a line.
Still: a line of pasted groups.

### 05.13 Unit list
Card: Every unit of the map in one list: sort, search, jump to it.
Tags: ums
Map: melee64
1. "View > Unit list" - open it, type "siege", click a row; the map goes to that unit.
Still: the Unit list beside the map.

### 05.14 Linked units
Card: Link an add-on to its building, or two Nydus Canals to each other.
Tags: ums
Map: melee64
1. "Add-ons link to their building" - place a Factory, then a Machine Shop beside it; drag the Factory.
2. "Link two Nydus Canals" - select two, Enter, the Link selected units button.
Still: a Factory with its linked add-on.

### 05.15 Doodads
Card: Place and spray doodads. Each goes only on its own terrain.
Tags: melee, ums, tour
Map: plateau40
1. "Spray doodads where they fit" - Doodads mode, pick 4 trees, [A], spray over Jungle and Dirt.
2. "[Alt]+wheel: the next doodad" - Place, Alt+wheel through rocks, place.
Still: a decorated cliff edge.

### 05.16 Doodads and terrain
Card: Doodads stay when you paint under them. Convert one to terrain.
Tags: melee, ums
Map: plateau40
1. "Doodads stay under painted terrain" - paint Dirt under two trees; they stay.
2. "Convert to terrain" - right-click a doodad > Convert to terrain.
Still: trees on freshly painted ground.

### 05.17 Sprites
Card: Place sprites, heroes too, and set each one's owner and place.
Tags: ums
Map: melee64
1. "Sprites mode: heroes as sprites" - [S], [Q] "raynor", place two.
2. "Sprite properties" - right-click one > Properties…, change the owner, check Disabled.
Still: sprites over the terrain with the properties window.

### 05.18 Map revealers
Card: Fill the map with Map Revealers for the players you choose.
Tags: ums
Map: melee64
1. "Tools > Place map revealers" - the menu, players 1 and 2, Place revealers.
2. "Remove all map revealers" - the Tools item; they go.
Still: the grid of revealers over the map.

### 05.19 Spray and fill units
Card: Spray or fill an area with random units of the kinds you pick.
Tags: ums
Map: melee64
1. "Spray units of the selected kinds" - pick Zergling and Hydralisk, [A], spray over open ground.
2. "Give to player" - select them, right-click > Give to player > Player 3.
Still: a sprayed swarm in two colors.

### 05.20 Randomize mineral fields
Card: Give a mineral line a natural look: each field gets one of the three types.
Tags: melee, new
Map: melee64
1. "Randomize mineral fields" - select a mineral line, right-click > Randomize mineral fields; the fields change, their places stay.
Still: a mineral line with mixed field types.

### 05.21 Copy position
Card: Copy the positions of units, doodads or sprites as numbers for your triggers.
Tags: ums, eud, new
Map: umsmap
1. "Copy position" - select three units, right-click > Copy position; the status bar names what was copied.
2. "One x, y for each line" - paste into a trigger's comment.
Still: the pasted positions beside the units.

## 06 Locations, fog and layers
Chips: Locations | Fog of war | Map layers

### 06.01 Locations
Card: Mark an area of the map and name it for your triggers.
Tags: ums, tour
Map: umsmap
1. "Drag to make a location" - Locations mode, drag over a doorway.
2. "[Enter]: name, edges and elevations" - Enter, type "Gate", uncheck the air elevations.
Still: named locations over a base.

### 06.02 Locations under others
Card: Reach a location under others, and copy any of them.
Tags: ums
Map: umsmap
1. "Select location here" - right-click where three overlap > Select location here, the last one in the list.
2. "Copy, paste and resize" - Ctrl+C, Ctrl+V, click; drag a handle.
Still: the list of locations at the mouse.

### 06.03 Location tools for triggers
Card: From a location's menu: copy its edges, or find the triggers that use it.
Tags: ums, new
Map: umsmap
1. "Find in triggers (3)…" - right-click a location > Find in triggers (3)…; the list, select one.
2. "Copy edges from the location's menu" - right-click > Copy edges.
Still: the location's menu with the trigger count.

### 06.04 Paint fog of war
Card: Paint the fog of war that each player starts with.
Tags: ums
Map: umsmap
1. "Paint fog [Shift+F]" - Shift+F (Paint fog, in the Spray button's group), players 1 and 2, paint fog over the east half.
2. "Erase fog" - Erase fog, a window round the start.
Still: the map half in fog.

### 06.05 Map layers
Card: Paint on layers over the map: hide, lock, move and merge them.
Tags: melee, ums, experimental
Map: plateau40
1. "A new layer over the map" - Map layers [Y], New layer, paint a second plateau on it.
2. "Move, hide, merge down" - the Move layer tool, drag; the eye; Merge down.
Still: the layer list with three layers.

### 06.06 Linked layer copies
Card: A linked copy follows its original: change one, see both.
Tags: melee, experimental
Map: plateau40
1. "Duplicate linked" - right-click the layer > Duplicate linked, move the copy down the map.
2. "Paint the original: the copy follows" - paint on the original.
Still: a layer and its linked copy.

### 06.07 Inverted locations
Card: Hold Shift as you draw for an inverted location: it holds air units only.
Tags: ums
Map: umsmap
1. "[Shift]+drag: an inverted location" - Shift+drag over a doorway; it shows red.
Still: an inverted location in red.

## 07 See the map
Chips: HD, SD and Carbot | Overlays | Zoom and views

### 07.01 Graphics
Card: See the map in HD, SD or Carbot graphics, with the units animated.
Tags: melee, ums, tour
Map: ladder
1. "HD, SD or Carbot" - View > Graphics, each in turn on the same base.
2. "View > Animate units" - turn it on; workers and buildings move.
Still: Carbot and HD side by side.

### 07.02 Zoom and move
Card: Zoom at the mouse up to 1600%. Hold Ctrl+Space to jump anywhere.
Tags: melee, ums, tour
Map: ladder
1. "The wheel zooms at the mouse" - zoom in on a ramp, [Ctrl+H] fits the map.
2. "Hold [Ctrl+Space]: the overview" - hold, aim at another base, let go.
Still: the overview with the outline at the mouse.

### 07.03 Grid
Card: A grid from 2 to 256 pixels, or your own size and offset.
Tags: ums, tour
Map: ladder
1. "[G] shows the grid" - G, then View > Grid > 32 pixels (tile), then 64 pixels (2 tiles).
2. "Snap units to grid" - Options > Units > Snap units to grid, place a row of Bunkers.
Still: buildings on a 32-pixel grid.

### 07.04 Display card
Card: One card for what the map shows: the grid, the map's content and every overlay.
Tags: melee, ums, tour
Map: ladder
1. "Display: point at a row to preview it" - the eye button in the tool bar; move down the rows, the map follows.
2. "Click the eye to keep it on" - Buildable on, close the card; Turn off all later.
Still: the Display card with a preview on the map.

### 07.05 Terrain overlays
Card: See where units walk and build, and the height and cover of the ground.
Tags: melee
Map: ladder
1. "Walkable ground, then Buildable" - the Display card at a natural: Walkable, then Buildable (one at a time).
2. "Height, cover and what blocks vision" - Height, Provides cover, Blocks vision, each in turn.
Still: Height over a main, a ramp and a natural.

### 07.06 Unit ranges
Card: Weapon, sight and detection ranges of the selected units.
Tags: melee, ums
Map: ladder
1. "Ranges of the selected units" - select a Bunker and a Photon Cannon, All ranges on.
2. "Sight, detection and the psi field" - select a Pylon and an Observer.
Still: rings round a wall of cannons.

### 07.07 Fog of war preview
Card: See what a player sees when the game starts.
Tags: melee, ums
Map: ladder
1. "Fog of war of a player [Ctrl+F]" - press 2, Ctrl+F; the map darkens outside Player 2's sight.
Still: the map in Player 2's fog.

### 07.08 Creep and psi power
Card: See the creep of Zerg buildings and which Protoss buildings have power.
Tags: melee
Map: ladder
1. "Creep follows the building" - place a Hatchery, drag it; the creep moves.
2. "Psi power" - the Psi power overlay; move a Gateway out of the Pylon's field.
Still: a Zerg base on creep.

### 07.09 Pathing
Card: The regions that ground units use to find their way.
Tags: melee, ums
Map: ladder
1. "Pathing: regions and the ways between" - View > Display > Pathing > Regions at a choke.
2. "Connected areas" - Connected areas; an island gets its own color.
Still: the region outlines at a ramp.

### 07.10 Collision boxes
Card: See each unit's real size and the tiles that a doodad covers.
Tags: melee, ums
Map: ladder
1. "Unit collision boxes" - the Display card's row, at a mineral line and a wall.
2. "Doodad tiles" - the row, over a group of trees.
Still: a wall-in with its boxes and gaps.

### 07.11 In-game view
Card: The part of the map that the game shows at one time.
Tags: melee, ums, experimental
Map: ladder
1. "In-game view [Ctrl+Shift+G]" - press the keys at a main; the view is the game's screen.
Still: a base at the game's screen size.

### 07.12 Map only
Card: Hide everything but the map.
Tags: melee, ums, tour
Map: ladder
1. "View > Map only [F11]" - F11; [Esc] shows the rest again.
Still: the whole window as map.

### 07.13 Map content
Card: Show or hide terrain, doodads, sprites, units, start locations and locations.
Tags: ums, new
Map: umsmap
1. "Map content: hide what is in the way" - the Display card: Units off, Doodads off; the base shows only its terrain.
2. "Terrain off: only the objects" - Units and Doodads on again, Terrain off.
Still: a base with only terrain and locations.

### 07.14 Minimap
Card: Click the minimap to move the view. Resize it or hide it.
Tags: melee, ums
Map: ladder
1. "Click the minimap to go there" - click two places, then drag in it.
Still: the minimap with the view's outline.

### 07.15 Stars in space
Card: The game's moving stars behind Space Platform maps.
Tags: melee
Map: space40
1. "Stars in space" - scroll over a Space Platform map; the stars move at their own speed.
Still: platforms over the stars.

## 08 Measure and balance
Chips: Town areas | Rush distance and mining | Checks

### 08.01 Town areas
Card: Each base's area in its own color, with its minerals and gas.
Tags: melee, tour
Map: ladder
1. "Town areas and their resources" - Ctrl+K, T; each base with its totals.
Still: the whole map with town areas.

### 08.02 Rush distance
Card: The time and the way from A to B, for any unit.
Tags: melee, experimental
Map: ladder
1. "Rush distance from A to B" - Tools > Simulation (experimental) > Simulate rush distance, Set endpoints, click two mains.
2. "Any unit, with Player vision" - the unit to Zergling; Player vision on.
Still: the route between two mains with its time.

### 08.03 Mining simulation
Card: The minerals a minute of each base, with the workers moving.
Tags: melee, experimental
Map: ladder
1. "Simulate melee mining" - Tools > Simulation (experimental) > Simulate melee mining; workers mine at each base.
2. "Faster, and 2 workers for each field" - speed to 16x; workers Per field to 2.
Still: a mineral line with each field's numbers.

### 08.04 Measure terrain area
Card: The size of a part of the map: all of it, its walkable and its buildable area.
Tags: melee, ums, new
Map: ladder
1. "Measure brush: paint the area" - Tools > Measure terrain area, paint over a main; the Measure card counts All, Walkable and Buildable.
2. "Rectangle and Polygon" - Rectangle: drag over the natural; Polygon: click the corners round the middle, double-click.
3. "[Ctrl] takes tiles out" - Ctrl+paint the ramp out; Buildable shows its area on the map.
Still: the Measure card over a marked main.

### 08.05 Measure line
Card: Drag a line on the map to see its length in tiles.
Tags: melee, ums, new
Map: ladder
1. "Measure line: the length in tiles" - the Measure line tool (the Select button's group), drag from a ramp to the natural's choke.
2. "[Shift] snaps to the grid and fills tiles" - Shift+drag across the choke; the label counts the tiles.
Still: a line across a choke with its length.

### 08.06 Simulate combat
Card: See who wins a fight between the selected units, and the losses.
Tags: melee, eud, experimental
Map: melee64
1. "Select units, then Simulate combat" - 12 Zerglings and 4 Zealots, Tools > Simulation (experimental) > Simulate combat, 4x.
2. "The report" - the winner, the time and the losses.
Still: mid-fight with the simulation bar.

### 08.07 Simulate with your data
Card: In an EUD project, the simulation uses your unit and weapon values.
Tags: eud, experimental
Map: ashen
1. "With your .dat edits" - select the custom hero and 8 Hydralisks, Simulate combat of the selected units.
Still: the custom hero in the fight.

### 08.08 Check pathing
Card: Find the places where units get stuck, and close them from a list.
Tags: melee
Map: ladder
1. "Tools > Check pathing" - Check pathing (nooks and crannies); the list, click a row, the map goes there.
2. "Apply the fix" - the list's row Apply the fix; the pocket closes.
Still: the list with a marked pocket.

### 08.09 Pathing problems
Card: See where a unit is too large to go through, for each unit size.
Tags: melee, new
Map: ladder
1. "Pathing problems on the map" - Ctrl+Shift+L, V; marks at a tight wall.
2. "For one unit's size, or all sizes" - the overlay row's list: a unit's box, then All unit sizes.
Still: marks at a ramp wall-in.

### 08.10 Check that the map can start
Card: What StarCraft needs to start the map, checked before you save.
Tags: melee, ums
Map: plateau40
1. "Tools > Check map" - Tools > Check map; the list names a missing start location.
2. "Place them" - save, the question, Place them.
Still: the check's list.

## 09 Map settings
Chips: Map properties | Players and forces | Unit settings and strings

### 09.01 Map properties
Card: Title and description in the game's colors, with a preview.
Tags: melee, ums, tour
Map: umsmap
1. "Title and description, in color" - Properties, type a title, pick a color swatch; the preview.
Still: the Map properties page.

### 09.02 Tileset and size
Card: Change the tileset or the size. Crop or extend on a picture of the map.
Tags: melee, ums
Map: plateau40
1. "Crop or extend on a picture" - Edit > Resize map: drag the left edge in, Change size.
2. "Change the tileset" - Jungle to Twilight; one undo brings it back.
Still: the Crop or extend picture.

### 09.03 Players and forces
Card: Set each player's type, race and color, and which players are allies.
Tags: melee, ums, tour
Map: umsmap
1. "Players: type, race and color" - Player 3 to Computer, Zerg, a custom color.
2. "Forces: allies and shared vision" - rename Force 1, check Allies and Shared vision.
Still: the Players and forces tab of Properties.

### 09.04 Unit settings of a map
Card: Change hit points, costs and names of units for a classic map.
Tags: ums
Map: umsmap
1. "Data: units, upgrades, technologies" - Data, Marine: hit points 40 to 80; the value turns green.
2. "Changed shows only what you changed" - the Changed filter.
Still: the Data page with changed values in green.

### 09.05 Unit settings table
Card: All unit settings of a map in one table. Change many at once.
Tags: ums
Map: umsmap
1. "Table view [Ctrl+E]" - Ctrl+E, select 6 cells of Build time, type /2, Enter.
Still: the table with a selected column.

### 09.06 Weapons of a map
Card: A classic map's weapon damage in a table, beside its units and upgrades.
Tags: ums, new
Map: umsmap
1. "Weapons, in the Table view" - Data, Ctrl+E, the Weapons tab; change a weapon's damage.
2. "Copy values to a project" - right-click an entry > Copy values; in the project's Data workspace, Paste values.
Still: the Weapons table of a classic map.

### 09.07 Strings
Card: Every text of the map, with where each one is used.
Tags: ums
Map: umsmap
1. "Strings: search, and see each use" - Data > Strings, type "boss"; References lists the triggers.
2. "Not used: delete them" - the Not used filter, delete one.
Still: the Strings list with the References panel.

### 09.08 Game text editor
Card: Colors and alignment of game text, shown as the game shows it.
Tags: ums
Map: umsmap
1. "Color a text as the game shows it" - a string, select a word, a swatch; Preview and Raw.
Still: the editor with a colored two-line text.

### 09.09 Map sounds
Card: Import sounds, play them, or add one of the game's sounds.
Tags: ums
Map: umsmap
1. "Assets: the map's sounds" - Assets, Import sounds, play the new row.
2. "Game sounds: add by reference" - search "nuclear", add it.
Still: the Sounds tab with the two tables.

### 09.10 Export map image
Card: Save a picture of the whole map, the view or the selection.
Tags: melee, ums, tour
Map: ladder
1. "Export map image [Ctrl+Shift+E]" - the window: Whole map, Scale, units excluded, Export; the status line names the file.
Still: the exported picture.

### 09.11 Map format
Card: Save a map for StarCraft: Remastered or for StarCraft 1.16.1.
Tags: melee, ums, new
Map: plateau40
1. "Format: the game that the map is for" - the New page's Format row: StarCraft 1.16.1.
2. "File > Reopen as" - on a map: File > Reopen as > StarCraft 1.16.1 map; Properties shows the Format.
Still: the Format row in Properties.

## 10 Classic triggers
Chips: Three columns | Quick add and find | Briefings

### 10.01 Three columns
Card: The triggers, the trigger, and the selected action, side by side.
Tags: ums, tour
Map: umsmap
1. "Triggers in three columns" - Classic triggers, click a trigger, click an action.
2. "Click a value to change it" - the unit chip to Zealot, the number to 5.
Still: the three columns.

### 10.02 Quick add
Card: Add a condition or an action by its name: press Q and type.
Tags: ums, tour
Map: umsmap
1. "Press [Q] to add" - Q, "create", Enter: Create unit goes in after the selected action.
Still: the Quick add box over the trigger.

### 10.03 Select on map
Card: Click the map to give a trigger its location, unit or point.
Tags: ums, eud, new
Map: umsmap
1. "Select on map…" - the location value > Select on map…; the map shows.
2. "Click the location" - click it; the trigger has it.
Still: the map waiting for a click, the hint at the top.

### 10.04 Comments and headings
Card: A comment names a trigger. A heading folds the triggers under it.
Tags: ums
Map: umsmap
1. "Click a trigger's comment and type" - type "Boss dies".
2. "Headings fold their triggers" - right-click > Add heading "Act 2", fold it.
Still: a trigger list with three headings.

### 10.05 Find in triggers
Card: Search every trigger, condition and action by its words.
Tags: ums, tour
Map: umsmap
1. "Find in triggers [Ctrl+Shift+F]" - type "boss"; pick a row, the editor goes to it.
Still: the search list.

### 10.06 Player filter and on/off
Card: Show one player's or force's triggers. Turn triggers off and on.
Tags: ums
Map: umsmap
1. "Show the triggers of one player or force" - the filter to Force 2.
2. "Turn triggers off" - select three, uncheck; they turn gray.
Still: the list filtered to a force.

### 10.07 Copy and reorder
Card: Copy, duplicate and drag triggers, conditions and actions.
Tags: ums
Map: umsmap
1. "Duplicate [Ctrl+D], then drag" - duplicate a trigger, drag it up 3 rows.
2. "Copy actions to another trigger" - Shift+click 3 actions, Ctrl+C, another trigger, Ctrl+V.
Still: a drag in progress with the drop line.

### 10.08 Briefing timeline
Card: The mission briefing on a timeline: texts, portraits and sounds.
Tags: ums, tour
Map: umsmap
1. "Briefings on a timeline" - the Briefing workspace; click a text action, change its time.
2. "Add a transmission" - Add action, Action: Transmission, pick a portrait and a sound.
Still: the Briefing workspace.

### 10.09 Briefing preview
Card: Play the briefing as the game plays it, with its music.
Tags: ums
Map: umsmap
1. "[Space] plays the briefing" - Space; the portraits talk, the text scrolls, the objectives show.
2. "Preview as a player, with music" - Preview as Player 2; the Music list to Zerg.
Still: the preview mid-briefing.

## 11 Dynamic triggers
Chips: For each | Variables and functions | LangUMS

### 11.01 For each
Card: Write a trigger once. Get one for each player, location or unit type.
Tags: ums, new, tour
Map: probe
1. "One trigger for each player" - Dynamic triggers, Add trigger, For each on its header; a Create unit action with the player.
2. "Generated triggers, at the right" - the right pane's Generated triggers (8).
Still: For each with the generated triggers.

### 11.02 Values that calculate
Card: Use the loop's number in a value, for example 20 + 5 * N.
Tags: ums, new
Map: probe
1. "Values that calculate: 20 + 5 * N" - type it into the minerals value; the generated triggers show 25, 30, 35.
2. "For each number, location or unit type" - For each number 2..6.
Still: the expression in a value's pop-out.

### 11.03 Variables, If and While
Card: Use variables, If and Else, and While in Dynamic triggers.
Tags: ums, new
Map: probe
1. "Variables in a classic map" - Add definition… > Global variable "wave"; Add action > Set variable: wave + 1.
2. "If and Else in a trigger" - Add action > If wave > 5; right-click the If > Add Else.
Still: an If and Else with a variable.

### 11.04 Functions
Card: Give actions a name and parameters. Run them from any trigger.
Tags: ums, new
Map: probe
1. "A function with parameters" - Add definition… > Function "spawn", Add parameter "count", two actions.
2. "Run function" - in a trigger: Add action > Run function, spawn, 6.
Still: a function and the trigger that runs it.

### 11.05 Timers
Card: Start a timer in one trigger. Another trigger runs when the timer ends.
Tags: ums, new
Map: probe
1. "Start a timer" - Add action > Start a timer "wave", 30 seconds.
2. "Timer ends" - a second trigger with the condition Timer ends "wave"; Generated triggers shows the count.
Still: the two triggers and the generated triggers.

### 11.06 Import LangUMS
Card: Import a LangUMS .l file. Its code becomes blocks.
Tags: ums, new
Map: probe
1. "Import a .l file…" - Import a .l file…, select defend-the-probe.l; the list fills with triggers and functions.
2. "The LangUMS text, beside the blocks" - the </> button; the right pane shows LangUMS text.
Still: blocks from an imported .l file.

### 11.07 Save as classic triggers
Card: A save puts plain classic triggers into the map. Any editor opens it.
Tags: ums, new
Map: probe
1. "On save: the triggers that go into the map" - the page's On save: N triggers line; Ctrl+S.
2. "Classic triggers stay as they are" - switch to Classic triggers; the map's own triggers.
Still: the On save line with the count.

## 12 EUD triggers
Chips: Blocks in sentences | epScript beside them | Checks and build

### 12.01 Blocks in sentences
Card: EUD triggers as blocks that read as sentences. No code needed.
Tags: eud, tour
Map: ashen
1. "Triggers as blocks in plain sentences" - Triggers, a trigger: when a hero is near, heal it.
2. "Press a letter to add a block" - type "kill", Enter.
Still: a trigger of six blocks.

### 12.02 Values
Card: Each value shows its range and its meaning: seconds, tiles, hit points.
Tags: eud
Map: ashen
1. "Values with their units" - click a time value; the pop-out shows frames and seconds.
2. "Type an expression" - type kills * 10 + 50.
Still: a value's pop-out.

### 12.03 Variables
Card: Numbers, flags, texts, units and a value for each player.
Tags: eud
Map: ashen
1. "Variables: number, flag, unit, player array" - Definitions > New variable > A player array, "gold".
2. "Rename: every use follows" - F2, "coins"; the blocks change.
Still: the Definitions list.

### 12.04 Loops and conditions
Card: If and Else, For each player, For each unit, with NOT on any condition.
Tags: eud
Map: ashen
1. "For each unit of a player" - Add action > For each unit, Men of the current player; a block inside.
2. "If, Else and NOT" - Add action > If / else; click NOT at the condition.
Still: a loop with an If inside.

### 12.05 Run a trigger
Card: A trigger in Definitions works as a function for the others.
Tags: eud
Map: ashen
1. "Run a trigger" - a Definitions trigger "Reward"; in another: Run a trigger Reward.
Still: the tree with Definitions and two callers.

### 12.06 Display text with values
Card: Show a text with the value of a variable or a calculation in it.
Tags: eud
Map: ashen
1. "Text with {values}" - Add action > Display text: "Gold: {gold}", a color; the preview.
Still: the text block with its game preview.

### 12.07 Keys and mouse
Card: Start a trigger from a key that the player presses.
Tags: eud
Map: ashen
1. "A hero power on [Q]" - a condition: the player presses Q; an action on the hero.
Still: the key condition in a trigger.

### 12.08 Chat commands
Card: Read what a player types: commands, with the number after them.
Tags: eud
Map: ashen
1. "Chat line starts with" - a condition: Chat line starts with "-gold"; the number after it into a variable.
Still: a chat command trigger.

### 12.09 Camera
Card: Pan and shake a player's camera from a trigger.
Tags: eud
Map: ashen
1. "Pan and shake the camera" - Add action > Pan the camera, from Gate to Throne in 3 seconds; Shake the camera.
Still: the camera blocks.

### 12.10 Units and orders
Card: Order a unit to a location. Select the unit on the map.
Tags: eud
Map: ashen
1. "Order one unit to a location" - Add action > Order one unit to a location: attack, Gate.
2. "Select the unit on the map" - the unit value > Select on map…, click the hero.
Still: an order block with a picked unit.

### 12.11 Music and dot images
Card: Blocks play your music tracks and draw pictures from dots.
Tags: eud
Map: ashen
1. "Play music track" - Add action > Play music track, select the track from the project's music.
2. "Draw dot image" - Add action > Draw dot image, select the image; its preview.
Still: the two blocks in a trigger.

### 12.12 Buttons from triggers
Card: Change a unit's command button from a trigger.
Tags: eud
Map: ashen
1. "Replace a button" - Add action > Replace a button; the pop-out shows the command card, pick a slot.
Still: the button pop-out.

### 12.13 Comments and folders
Card: Folders, comments and folded blocks keep large trigger sets in order.
Tags: eud
Map: ashen
1. "Folders and comments" - New folder "Heroes", drag two triggers in; type a comment row.
2. "Fold a block to hide its inside" - fold a For each unit block, then a folder.
Still: the tree with folders.

### 12.14 epScript pane
Card: The epScript of your blocks, beside them, updated with each change.
Tags: eud, tour
Map: ashen
1. "The epScript, beside the blocks" - View > Triggers > Trigger code pane [Ctrl+K, X]; change a value, the code follows.
2. "Click a block: its lines" - click three blocks; the pane marks each one's lines.
Still: blocks and epScript side by side.

### 12.15 Your own epScript
Card: Write epScript in a block, or add your own script files to the project.
Tags: eud
Map: ashen
1. "An epScript block among the blocks" - Add action > epScript, type two lines; sound names complete as you type.
2. "Add script…" - File > Project > Add script…; it shows on the Project page.
Still: an epScript block between sentence blocks.

### 12.16 Trigger checks
Card: Marks on blocks find errors before the build, each with its help.
Tags: eud, tour
Map: ashen
1. "Checks find errors as you work" - set a value out of range; the red mark and its tooltip.
2. "[F1]: the check's help" - F1; Help opens at that check.
Still: a marked block with its tooltip.

### 12.17 Desync checks
Card: Marks the code that can put the players' games out of sync.
Tags: eud
Map: ashen
1. "Run local block: safe for one player" - a local block that displays a text: no mark.
2. "A desync risk is marked" - add Kill units inside; the red mark says the game desyncs.
Still: a local block with a desync mark.

### 12.18 Slow triggers
Card: A warning marks heavy triggers and offers a faster form.
Tags: eud
Map: ashen
1. "About 1700 actions each run" - a loop over all units; the warning with its number, (slow) in the tree.
2. "Apply the fix" - the Apply link: For each unit checks the unit type itself.
Still: the warning with its number.

### 12.19 Build
Card: One key builds the map. An error selects its block.
Tags: eud, tour
Map: ashen
1. "Build [Ctrl+B]" - Ctrl+B; the Log runs, the map file is made.
2. "An error goes to its block" - a build with an error; the block is selected.
Still: the Log after a build.

### 12.20 Debug mode
Card: Debug mode adds checks for bad indexes and a trace of slow code.
Tags: eud
Map: ashen
1. "Debug mode, beside Build" - the bug button on, Build.
2. "Debug build and Trace build" - Project page > Build: the two check boxes.
Still: the bug button on, beside Build.

### 12.21 Trigger templates
Card: Start from a template for a common task, then change its values.
Tags: eud
Map: ashen
1. "From a template..." - a folder's page, From a template..., pick one; its triggers go in.
Still: the template list.

## 13 Game data
Chips: Units and weapons | Table view | Help for each field

### 13.01 Units
Card: Every value of a unit, in units you know: seconds, tiles, hit points.
Tags: eud, mods, tour
Map: ashen
1. "Units: hit points, armor, build time" - Data, [Q] "raynor", hit points to 400; the value turns green.
2. "Values as seconds and tiles" - Build time; the line under it gives seconds.
Still: the unit form.

### 13.02 Diagrams
Card: Size, ranges and splash as diagrams. Drag a handle to set a value.
Tags: eud, mods
Map: ashen
1. "Drag the diagram to set a value" - Weapons, drag the Maximum Range ring out; the number follows.
2. "It shows on the map" - Map; the unit's weapon range ring is larger.
Still: the diagrams of a unit and its weapon.

### 13.03 Weapons
Card: See each weapon's damage for every unit size, its range and its splash.
Tags: eud, mods, tour
Map: ashen
1. "Weapons: damage for each size" - Weapons, Gauss Rifle, damage 6 to 12; the table follows.
2. "Splash and angle" - a splash weapon; the splash diagram.
Still: the weapon's damage table.

### 13.04 Movement
Card: Speed, acceleration and turning, with the speed curve.
Tags: eud, mods
Map: ashen
1. "Movement: speed and turning" - Flingy, Vulture, top speed up; the curve and the turn path change.
Still: the speed curve.

### 13.05 Image player
Card: Play a unit's animations with its cloak, shadow and player color.
Tags: eud, mods
Map: ashen
1. "The image player" - Images, Marine; play Walking, turn the facing dial.
2. "Draw functions and player color" - Cloak, then player color to purple.
Still: the image player with the animation list.

### 13.06 Upgrades and technologies
Card: Costs and research times for each level, and who may research them.
Tags: eud, mods
Map: ashen
1. "Upgrades: cost and time for each level" - Upgrades, Infantry Weapons, the cost factor.
2. "Technologies: cost, time and energy" - Tech data, Stim Packs.
Still: the upgrade form.

### 13.07 Game sounds and portraits
Card: Play the game's sounds and portraits.
Tags: eud, mods
Map: ashen
1. "Play the game's sounds" - SFX data, double-click three rows; the waveform.
2. "Portraits play" - Port data, a portrait plays.
Still: the sound player with its waveform.

### 13.08 Requirements
Card: What a unit, upgrade or technology needs before a player can make it.
Tags: eud
Map: ashen
1. "Requirements: Custom" - a unit's Requirements to Custom, add Must have: Factory; the bar shows the room used.
Still: the requirement steps.

### 13.09 Button sets
Card: The command card of each unit: drag, add and change its buttons.
Tags: eud, tour
Map: ashen
1. "Drag a button on the command card" - Buttons, Marine; drag Stim Packs to another place.
2. "Add a button" - click an empty place; icon, action, tooltip.
Still: the 3 x 3 command card.

### 13.10 Game strings
Card: Names and tooltips of units and buttons, with a game preview.
Tags: eud
Map: ashen
1. "Rename a unit" - a unit's name: "Captain Vey"; the palette and the map use it.
2. "Tooltips with a hotkey" - Strings, a button text, its hotkey field; the game preview.
Still: the Strings tab with the game preview.

### 13.11 Table view
Card: A .dat file as a spreadsheet. Change a column for many units at once.
Tags: eud, mods, tour
Map: ashen
1. "Table view [Ctrl+E]" - select 10 units, Ctrl+E.
2. "Type *1.5: every selected cell" - select the Hit points cells, type *1.5, Enter.
Still: the table with a selected column.

### 13.12 Columns
Card: Show only the columns you need, sorted, with flags as check boxes.
Tags: eud, mods
Map: ashen
1. "Changed: only the columns you changed" - the Changed toggle; type "range" in the filter.
2. "Sort, and flags as check boxes" - double-click a header; click a flag box for 5 rows.
Still: a flag column with its check boxes.

### 13.13 Spreadsheets
Card: Copy cells to a spreadsheet and paste them back. CSV in and out.
Tags: eud, mods
Map: ashen
1. "Copy with headers" - select cells, right-click > Copy with headers.
2. "Paste from a spreadsheet" - Ctrl+V; each column goes to the column it names.
Still: the table beside a spreadsheet.

### 13.14 Field help
Card: A help page for each field: what it does in the game, its type and range.
Tags: eud, mods, new
Map: ashen
1. "[F1] on a field: its help" - click Armor, F1; Help opens at the field.
Still: a field's help page.

### 13.15 References
Card: Everything that uses an entry, one click away.
Tags: eud, mods
Map: ashen
1. "References: what uses this weapon" - Weapons, a weapon; the References panel lists its units, click one.
Still: the References panel.

### 13.16 Copy values
Card: Copy an entry's values to another entry, map or project.
Tags: eud, new
Map: ashen
1. "Copy values" - right-click Marine > Copy values.
2. "Paste values in another project" - Ctrl+Tab, right-click Firebat > Paste values.
Still: the entry's right-click menu.

### 13.17 Reset and pins
Card: Changed values are green. Reset one, or pin the entries you work on.
Tags: eud
Map: ashen
1. "Changed shows what you changed" - the Changed toggle in the list.
2. "Reset to game value, Pin to top" - right-click a field > Reset to game value; an entry > Pin to top.
Still: the list with pins and green values.

### 13.18 Edited graphics on the map
Card: Your graphics edits show on the map, on preplaced units too.
Tags: eud, new
Map: ashen
1. "Edited graphics show on the map" - change a unit's graphics; Map shows the units with it.
Still: preplaced units with new graphics.

## 14 Projects and assets
Chips: EUD projects | Import | Assets and campaigns

### 14.01 New EUD project
Card: A project keeps the map, its data, triggers, scripts and assets together.
Tags: eud, tour
Map: none
1. "New EUD project [Ctrl+Shift+N]" - the keys, a name, Create; the side bar gets Data, Triggers, Project.
Still: the New page for a project.

### 14.02 Convert map to project
Card: Turn the open map into an EUD project. Its unit values come along.
Tags: eud, new
Map: umsmap
1. "Convert map to project…" - File > Project > Convert map to project…, Create.
2. "Its unit values are in Data" - Data, Changed; the map's values are there.
Still: the Data workspace with the map's values.

### 14.03 Import a project
Card: Bring in EUD Editor 2, EUD Editor 3 and euddraft projects.
Tags: eud, experimental
Map: none
1. "File > Import > EUD project" - File > Import > EUD project (experimental)…, select an .e2s file; the steps Project, Map, Parts.
2. "A report of what came in" - Summary; the report.
Still: the Parts step.

### 14.04 Project page
Card: The project's scripts in build order, and its build options.
Tags: eud
Map: ashen
1. "Scripts in their build order" - Project, move a script up.
2. "Build options" - EUD Turbo and More units and sprites on.
Still: the Project page.

### 14.05 Project music and images
Card: Add music tracks and pictures to the project for its triggers.
Tags: eud
Map: ashen
1. "Music in the project" - Assets > Sounds, the Music section, Add music…, play it.
2. "Dot images in the 21 dot colors" - the Dot images section, Add dot images; the preview.
Still: the Dot images preview.

### 14.06 All files
Card: Every file in the map: add, extract, or keep in the export.
Tags: ums, eud
Map: umsmap
1. "All files in the map" - Assets > All files; Extract… one, Add files….
2. "Keep in export" - uncheck it for one file.
Still: the All files tab.

### 14.07 epTrace
Card: Measure the built map in the game. See which triggers take the time.
Tags: eud, windows
Map: ashen
1. "Start epTrace, then Open the report" - Project page: Start epTrace; after a game, Open the report.
2. "Click a line: its block" - the report's top lines; a click selects the block.
Still: the report on the Project page.

### 14.08 Open maps from scmscx.com
Card: Search scmscx.com and open a map in one step.
Tags: melee, ums, network
Map: none
1. "File > Import > Map from SCMSCX…" - type "fighting spirit", pick a row; the map opens.
Still: the search results.

### 14.09 Protected maps
Card: Protected maps open for viewing only.
Tags: ums
Map: none
1. "Protected maps open as view only" - open one; the tab says view only, the status line says why.
Still: a protected map with its tab's name.

## 15 Mod support
Chips: Mod maps | Mod units and terrain | Terrain mapper

### 15.01 Maps for a mod
Card: Load a mod. Its maps open, show and save with the mod's own data.
Tags: mods, needs-mod
Map: none
1. "Program options > Plugins" - Browse to the mod's folder; the start page gets its map card.
2. "A mod map, with the mod's units" - open one; the Units palette has the mod's sections.
Still: a mod map with the mod's unit palette.

### 15.02 Mod terrain
Card: The mod's ramps, caves, bridges and trees as custom terrain.
Tags: mods, needs-mod, tour
Map: modmap
1. "The mod's terrain in Custom" - Mode > Terrain tools > Custom, a folder of ramps, stamp one.
Still: the Custom list with the mod's folders.

### 15.03 Mod triggers
Card: The mod's trigger commands as rows with their own help.
Tags: mods, needs-mod
Map: modmap
1. "The mod's commands as rows" - Classic triggers, a command row, its help; Quick add one.
2. "Check the commands" - the mod's submenu of Tools > Check CRIG commands; the list.
Still: a trigger with command rows.

### 15.04 Recolor preview
Card: See the mod's recolors on the map, then copy the line for the trigger.
Tags: mods, needs-mod
Map: modmap
1. "Recolor preview" - the mod's submenu of Tools > Recolor preview…, move the sliders; the map changes color.
Still: the map in a recolor.

### 15.05 Mod terrain mapper
Card: Make a mod's isometric terrain tile by tile, with match suggestions.
Tags: mods, needs-mod, experimental
Map: modmap
1. "Mod terrain mapper" - the mod's submenu of Tools > Mod terrain mapper…, a terrain, accept three suggested matches.
2. "Paint with the new terrain" - save the rules, paint with the Brush.
Still: the mapper with its checklist.

### 15.06 Reopen as
Card: Each tab is a mod map or a StarCraft map. Reopen as changes it.
Tags: mods, needs-mod
Map: modmap
1. "File > Reopen as" - File > Reopen as > StarCraft: Remastered map; the same map with the game's own terrain and units.
Still: two tabs of the same map.

## 16 Make maps together
Chips: Invite with a link | Edit at the same time | Chat and follow

### 16.01 Invite
Card: Share the open map with a link. Others join from their program.
Tags: melee, ums, network, new, experimental, tour
Map: ladder
1. "Invite: a link for your team" - Invite in the top bar; Copy edit link.
2. "Join session…" - the second program: File > Collaborative editing (experimental) > Join session…, paste; the host selects Accept.
Still: two programs on one map.

### 16.02 Edit at the same time
Card: Paint and place at the same time. Each sees the other's changes at once.
Tags: melee, ums, network, new, experimental, tour
Map: ladder
1. "Edit at the same time" - left: paint terrain; right: place units; both show both, with each person's cursor and name.
2. "Each has their own undo" - left: Ctrl+Z; only the left one's stroke goes.
Still: two cursors with names on one map.

### 16.03 Follow and ping
Card: See where the others are. Click a person to follow their view.
Tags: melee, ums, network, new, experimental
Map: ladder
1. "Click a person to follow" - the person's circle in the top bar > Follow; the view follows the other person.
2. "[Alt]+click the minimap: a ping" - a ping; it shows in both programs.
Still: the minimap with the others' views.

### 16.04 Chat
Card: A chat beside the map for the people in the session.
Tags: melee, ums, network, new, experimental
Map: ladder
1. "Chat beside the map" - Chat, type a line in each program.
Still: the chat column.

### 16.05 Edit or view
Card: Invite people to edit, or only to view. The host can change it later.
Tags: melee, ums, network, new, experimental
Map: ladder
1. "Copy view link: they see, they do not edit" - Copy view link; the joined program shows "Viewing" and its edits are not sent.
2. "Set edit" - the host: the person in the People list > Set edit; the person paints.
Still: the People list of the session.

### 16.06 Drawing areas
Card: Give a part of the map to some people. Only they can change its terrain.
Tags: melee, ums, network, new, experimental
Map: ladder
1. "Drawing area for" - select terrain, right-click > Drawing area for > a person; the area gets a frame in that person's color.
2. "Others cannot paint there" - the other person paints inside (refused), then outside.
Still: two drawing areas with their names.

### 16.07 Recent changes
Card: See who changed what, and go to the place on the map.
Tags: melee, ums, network, new, experimental
Map: ladder
1. "Recent changes" - the session pop-out: Recent changes, a row > Show place on map; the view goes there.
Still: the Recent changes list.

## 17 The program
Chips: Start and files | Find and undo | Your setup

### 17.01 Start page
Card: Recent maps with previews, and one click to a new map, a project or a session.
Tags: melee, ums, eud, tour
Map: none
1. "The start page" - the cards New classic map and New EUD project, Join session…; switch Grid and List; open a recent map.
Still: the start page with a grid of previews.

### 17.02 Tabs and Quick open
Card: Many maps in tabs. Quick open finds a tab or a recent map by name.
Tags: melee, ums, eud
Map: ladder
1. "Quick open [Ctrl+Shift+O]" - type "fight", Enter; the map opens in a tab.
2. "Drag tabs, [Ctrl+Tab] to switch" - drag a tab left, Ctrl+Tab twice.
Still: the Quick open list.

### 17.03 Find command
Card: Every menu command in one searchable list, with its key.
Tags: melee, ums, eud, tour
Map: ladder
1. "Find command [Ctrl+P]" - View > Find command…, type "town"; Enter turns Town areas on.
Still: the command list.

### 17.04 Undo history
Card: Every step has a name. Go back to any of them.
Tags: melee, ums, eud, tour
Map: plateau40
1. "Undo history [Ctrl+Shift+H]" - after five edits, open it, click the second step.
Still: the Undo history list.

### 17.05 Keyboard shortcuts
Card: Change the key of any menu command. Search by name, menu or key.
Tags: melee, ums, eud, new
Map: ladder
1. "Your keys" - Program options > Keyboard shortcuts, search "grid", record a new key.
2. "Two-key shortcuts: [Ctrl+K], [G]" - press them; Buildable ground turns on.
Still: the Keyboard shortcuts page.

### 17.06 Languages
Card: Use StarDraft 2 in your own language, such as Korean or German.
Tags: melee, ums, eud, tour
Map: ladder
1. "Your language" - Program options > General, the language list, 한국어, Restart now.
2. "The program in Korean" - (a second clip, after the restart) the menus and the palette in Korean.
Still: the Korean UI.

### 17.07 Appearance
Card: Dark or light, with the accent color you pick.
Tags: melee, ums, eud
Map: ladder
1. "Dark or light, your accent color" - Program options > Appearance: Theme Light, then three of the Accent color swatches.
Still: the light theme.

### 17.08 Help
Card: Help in the program and on the web. F1 opens the page of what you use.
Tags: melee, ums, eud, tour
Map: ashen
1. "[F1]: help on what you use" - F1 on a Data field, then [Q] searches the help.
Still: the Help workspace.

### 17.09 Report feedback
Card: Right-click a tool or a menu item to send feedback about it.
Tags: melee, ums, eud, network
Map: ladder
1. "Right-click > Report feedback" - right-click the Fill tool > Report feedback on Fill…; the window (not sent).
Still: the feedback window.

### 17.10 Updates
Card: See what is new, and update to the newest version or an alpha build.
Tags: melee, ums, eud, network
Map: none
1. "Help > Release notes" - the release notes page.
2. "Look for updates, Daily alpha builds" - Program options > General: Look for updates and Daily alpha builds.
Still: the Release notes page.
