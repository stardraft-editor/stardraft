# Remix brush and Remix fill

The Remix tools paint new terrain that looks like an area of the same map. The new terrain fits the terrain round it.
It is not a copy: its shapes are new each time.

1. Select the terrain to copy from, with **Select**, the **Lasso** or the **Magic wand** (8 x 8 tiles or more).
2. Click **Remix brush** or **Remix fill** (in the group of the **Spray** button: click its arrow, or right-click it). The selection becomes the remix reference,
   and a blue box shows it. You can also right-click the selection and select **Use as remix reference**.
3. Paint with the Remix brush, or click terrain with the Remix fill.

- **Remix brush**: drag over the area to change. When you release the mouse button, the area gets new terrain.
  **Alt+wheel** changes the brush size.
- **Remix fill**: click terrain. The connected area of that terrain gets new terrain.

The kind of terrain above the tools sets what Remix changes:

- **Isometric**: the isometric terrain (the corners of the diamonds). The terrain engine makes the tiles, so the edges
  and cliffs join correctly. The map must have isometric terrain data. Where the map's tiles were placed over
  isometric terrain data that does not show them (for example, data of all dirt under the tiles), Remix changes the
  tiles there, as in **Rectangle**.
- **Rectangle**, **Tile** and **Custom**: the tiles. Remix uses the tiles of the reference. Each pair of neighbor tiles
  is a pair that the map, or a map of the same tileset in the sample maps, has.

Each try gives a different result. To try again, undo (**Ctrl+Z**) and paint again: a remix is one undo step. **Esc**
stops a remix while it is made, and the terrain does not change. To change the reference, select other terrain and
click the tool again.

Limits:

- Symmetry copies do not apply: Remix changes only the area that you paint.
- Isometric: where the reference and the map have no terrain that joins the edge of the area, the terrain engine also
  changes the terrain next to the area.
- An edit while Remix makes the terrain stops the remix.

## Sources and credits

Remix: the idea comes from ayylmao, and the method from bwterraingen by zzlk (<https://github.com/zzlk/bwterraingen>),
which uses wave function collapse (<https://github.com/mxgmn/WaveFunctionCollapse>). StarDraft has its own
implementation of the method. See also [Generated terrain](learned-terrain.md).
