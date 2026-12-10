# Symmetry copies

Open **Mode > Symmetry > More symmetry options** for one movable window that stays open
while you edit the map. Select a copy from the colored list or use the previous
and next buttons. Use the terrain preview grids for the default and the selected
copy. **Place this copy** controls whether the selected copy appears. The source
brush is always placed.

Use **Copy geometry** beside the terrain grids to set mirrors and rotations. The
diagram shows the resulting copies. **Place all** and **Source only** act on the
whole pattern. Rotations support 2–64 copies and optional mirrored rotations.
In Custom copies mode, **Include combinations** combines the selected mirrors
and rotations. Clear it to use each selected transformation on its own.
Geometry and terrain choices apply as you change them. The window starts closed
each time you launch StarDraft.

For Rectangle and custom tile brushes, enter a default or per-copy raw tile ID
and click **Apply tile IDs**. A blank field inherits its existing brush or default
tile. At overlaps, the source brush takes priority. Each map placement is one
undo step. Erase uses the same ground at all placed copies.

Copy terrain and placement choices are remembered for each source terrain in the
current map. For example, High Dirt can keep two different mirrored terrains;
selecting Water restores Water's setup. A source with no saved setup uses the
source brush for every copy. Mirror axes and copy count stay as selected.

These choices follow stable transforms when counts change. They are saved in the
map's local editor settings and restored when the map is reopened, with separate
profiles for each tileset. No extra data is written into the map file. An older
single configuration is assigned only to the source that was selected when saved.

## Rotation

Click the **...** button after the symmetry row of the tool strip to set how the
copies turn around the anchor. You can set it before you turn on a symmetry.

- **Tile · 1:1 rotation** (the default): the copies turn on a circle.
- **Isometric · 2:1 rotation**: the copies turn on an ellipse that is two times
  as wide as it is high, as the diamonds of the map are.
- **Map · X:Y rotation**: the copies turn on an ellipse with the proportions of
  the map.

Two choices set which point turns:

- **Stable · Rotate the brush position**: the brush goes to its grid first, then
  its position turns. The copies keep the brush's shape and stay mirror images.
- **Precise · Rotate the cursor position**: the exact cursor position turns,
  then each copy goes to its grid.

**Brush rotation** (Tile, Custom and Rectangle modes) turns the brush with each
copy and flips it across the mirrors. It applies to Brush, Erase, Spray and
Jumble. When it is off, each copy keeps the brush as it is.

### The Isometric brush

The Isometric brush does not turn: each copy has the brush's shape. With Stable,
the brush goes to the nearest corner or diamond middle before the copies are
made.

### Shapes and Fill

Line, Rectangle, Ellipse and Diamond draw each copy again from the turned points
of the shape. With the Isometric brush, a rectangle or a straight line goes to
the brush's own grid, so its edges stay straight. With Tile rotation, a turned
copy can move up to 32 pixels from its exact turned position, because the brush
cannot be there.

Fill fills again at each turned click point. Replace (Shift) does not use the
symmetry. Each copy of Jumble mixes only the terrain under its own area.

## Sources and credits

Uses StarDraft's existing map data and editing APIs.
