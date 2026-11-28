# Symmetry copies

Open **Mode > Show symmetry options** for one movable window that stays open
while you edit the map. Select a copy from the colored list or use the previous
and next buttons. Use the terrain preview grids for the default and the selected
copy. **Place this copy** controls whether the selected copy appears. The source
brush is always placed.

Click **Copy geometry** to set mirrors and rotations in the same window. The
diagram shows the resulting copies. **Place all** and **Source only** act on the
whole pattern. Rotations support 2–64 copies and optional mirrored rotations.
In Custom copies mode, **Include combinations** combines the selected mirrors
and rotations. Clear it to use each selected transformation on its own.
Click **Terrain options** to return to the grids. Geometry and terrain choices
apply as you change them. Closing the window turns off the visibility toggle.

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

## Sources and credits

Uses StarDraft's existing map data and editing APIs.
