# Generated terrain

The Generate map page (File > New > Generate map) has three ways to make a map. Select one in **Make from**:

- **Noise**: random shapes of water, high ground and patches of the other terrains. **Layout** sets the plan of the
  map: Melee, Scenario, RPG or None. With Melee, Scenario and RPG, the buttons under the preview add features: bases,
  high ground, lakes and areas.
- **Image**: the light and dark parts, or the colors, of an image.
- **Other maps**: the tile patterns of the game's maps or of maps that you select (**Tile patterns**), or the blocks
  of one map in a new order (**Remix**).

## Noise with no layout

The generator makes random shapes (noise), and cuts them into the terrains: the water, the high ground, and patches of
the other terrains by their shares. All terrain has the correct isometric edges and cliffs.

- **Symmetry**: None, Mirror (Left-right, Top-bottom or Both) or Turn 180°. With a symmetry, the parts of the map are
  the same.
- **Bases**: 0 to 8 bases round the map, each on open ground with a start location (player 1 on the first). A symmetry
  keeps only a number of bases that it can copy: Mirror Both and Turn 180° make an even number.
- **Paths**: when selected, joins each base to the next with ground that has no water and no cliffs.
- **Bases on**: Low ground or High ground, for the bases and the paths.
- **High ground** and **Water**: the shares of the land and of the map.
- **Doodads**: how many doodads Create puts on the map (the preview has none).
- **Land scale**, **Uneven edges**, **Detail** and **Roughness**: the size of the shapes, how uneven their edges are,
  and the size and outlines of the patches.
- **Smallest shape**: Diamond (as the smallest brush of the isometric tool paints) or Half diamond (thin ridges and
  one-step rims are possible).
- **Advanced** > **Terrain mix**: the share of each patch terrain.

## Image

Select **Select image...** and select a PNG, BMP, GIF or JPEG image: a drawing, a photo or a height map.

- **Read as**: **Light and dark**: the parts darker than **Water below** are water, the parts lighter than **High ground
  above** are high ground, and the rest is ground. **Invert** makes dark parts high ground and light parts water.
  **Colors**: blue is water, white or light gray is high ground, and the other colors are ground.
- **Fit**: Stretch uses all of the image, stretched to the square map. Crop uses the middle square of the image.
- **Make as**: **Isometric terrain** makes water, ground and high ground with their edges, and you can edit the map as
  usual. **Tiles** makes each tile the tileset's tile with the nearest colors. It has no edges and no isometric
  terrain, so it looks like the image but the terrain tools do not fit it.
- **Match** (Tiles only): **Colors** uses the tiles nearest to the image's colors. **Light and saturation** uses tiles
  that are as light and as gray or colorful as the image, in any hue. Use it when the tileset has none of the image's
  colors.
- **Doodads**, **Detail**, **Roughness** and **Advanced** > **Terrain mix** (Isometric terrain only): as for Noise. The patches of the other
  terrains go on the ground and the high ground.

Under the preview, the page shows how much of the map is water. With no image, the page tells you to choose one.

## Other maps

**Other maps** makes terrain from other maps. It makes terrain only, with no bases, start locations, ramps or doodad
sprites. **Method** has two choices:

- **Tile patterns** (the default value): terrain from the tile patterns of the game's own maps, or of maps that you
  select.
- **Remix**: the blocks of one map in a new order. The result looks like that map. See [Remix](#remix).

### How it works

1. The generator reads the maps that it learns from: the maps in the Maps folder of your StarCraft folder that use the
   tileset you select, or the maps that you add.
2. For each tile on these maps, it records which tiles are above it, below it, at its left and at its right. Empty (null)
   tiles are not recorded, and tiles of doodads are not recorded when Doodads is clear.
3. It fills the new map one tile at a time, column by column (or row by row). A tile is possible when the maps have it
   beside each neighbor that already has a tile. Where the maps have the same three neighbors together, the generator
   uses the tiles that the maps have after them, so the new terrain continues as the maps do.
4. When a place has no possible tile, the generator goes back and tries other tiles.

This method comes from "wave function collapse". The same maps, tileset, map size and seed give the same terrain.

### Controls

- **Tileset**: the tileset of the new map, and of the maps that the generator learns from. A tileset with no maps in
  the Maps folder gives no map.
- **Learn from**: the game's maps of the tileset, or the maps that you add. Select **Add map...** to add a map; add
  more maps one at a time. The first map that you add sets the tileset, and all the maps must have that tileset. One
  map gives terrain that looks much like that map; more maps give more variety. **Use the game's maps** removes the
  maps that you added.
- **Map size**: the side of the map, in tiles.
- **Variety**: at 0, the generator mostly uses the tiles that the maps have most frequently (large areas of the most
  frequent ground). Increase it to see more of the less frequent terrain, such as cliffs, water and roads.
- **Rare tiles**: the generator does not use the tiles that the maps have fewer times than this number. Increase it to
  remove odd single pieces; 0 uses all tiles.
- **Fill**: Columns or Rows. The long shapes of the terrain follow the direction of the fill. Columns usually gives
  better terrain and is faster.
- **Doodads**: when selected, uses the tiles of the doodads on the maps too. The new map gets only the doodads' tiles, not their
  sprites, and a doodad can be incomplete.
- **Seed**: Generate again gives a new seed. Copy copies the seed. **Random settings** gives random values for
  Variety, Rare tiles and Fill, and a new seed.

Under the preview, the page shows how many maps the generator learned from. When the tileset has no maps in the Maps
folder, or when some tiles do not fit their neighbors, the page shows a warning that tells you what to do.

### Limits

- Each pair of neighbors is a pair that the game's maps have, but the map does not always look like a designed map:
  the generator does not know about high ground, ramps or paths.
- The generator does not check that units can walk between the parts of the map.

### Remix

**Remix** cuts one map into square blocks and puts the blocks together again in a new order. Each new block is a block
of the map whose edges fit the blocks that are already there. The result looks like the map, but its parts are in other
places.

- **Remix of**: the map that Remix uses. Select **Add map...** to select it. The new map gets the tileset of this map.
  With no map, the preview is blank and the page tells you to add a map.
- **Map size**: the side of the new map, in tiles. The map that you remix can have any size.
- **Block size**: the side of the blocks, 16 to 32 tiles. Larger blocks keep more of the map's shapes. Smaller blocks
  mix them more.
- **Enforce valid isometric terrain**: when selected, the terrain engine repairs the edges between the blocks, so the new map has
  correct isometric terrain that the brush can edit. The map's own tiles come back where the terrain round them is the
  same as on the map. When clear, the blocks keep the map's own tiles, and the new map has no isometric terrain. Use
  it for a map with tiles that the isometric terrain does not give (a map made tile by tile).
- **Flip** (Isometric terrain only): when selected, blocks can be mirrored. This gives more variety, but fewer of the
  map's own tiles.
- **Seed**: the same map, settings, map size and seed give the same terrain. **Random settings** gives a random Block
  size and Flip, and a new seed.

Under the preview, the page shows the name of the map. When the map has no isometric terrain, or terrain that is not
correct, Remix makes it from the map's tiles first, and the page shows in how many places.

Limits of Remix:

- It makes terrain only: no start locations, units, resources or doodad sprites.
- A block can cut a landmark (a base, a ramp, a bridge or a doodad) into parts.
- With Enforce valid isometric terrain clear, the edges between the blocks can show where the tiles do not fit.

## Sources and credits

Noise: the noise and the cuts into terrain shares come from the map generator of PUDForge
(<https://github.com/pudforge/pudforge>).

Other maps: the method comes from bwterraingen by zzlk (<https://github.com/zzlk/bwterraingen>), which uses wave function collapse
(<https://github.com/mxgmn/WaveFunctionCollapse>) on StarCraft maps. StarDraft does not use bwterraingen's code (its
license is AGPL-3.0): StarDraft has its own implementation of the same method.

Remix: the idea comes from ayylmao, and the method from bwterraingen by zzlk (<https://github.com/zzlk/bwterraingen>):
wave function collapse with the parts of the map that you select.
