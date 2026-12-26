# Themes

A theme for the whole editor: a general one, and one for each race. All of the art is original: `make_themes.py` draws it, and no game graphics
are in this folder or may be added to it.

| Theme | Frames | What is chosen |
| --- | --- | --- |
| `general` | gray gunmetal in steps, a worn bright edge, a thin red wire | red line on dark red |
| `terran` | the same metal in slate, with stripes at the corners and red lamps in the middle | light line on navy |
| `protoss` | smooth yellow plates with black seams, a blue bevel and a cyan line | cyan line on blue |
| `zerg` | dark metal with thin light lines, and one ribbed strand of flesh on it | rose line on dark red-brown |

- `skins/<theme>-full`: ornate frames around the map and the panels. The editor ships these (Program options >
  Appearance > Theme; `CMakeLists.txt` puts them in `res/themes`).
- `skins/<theme>-plated`: the same skin with quiet frames. Not shipped.

The frames have the material. What people read and click is flat: one fill and one sharp line, no bevel, no gradient, and
no picture behind text. A state changes the fill and the line. The tool bars' icons are yellow symbols.

## Try one

`--theme zerg` starts the editor with a theme for one run. To try art that is not built in, set `STARDRAFT_SKIN` to a skin's
folder:

    STARDRAFT_SKIN=tools/themes/skins/zerg-full <build folder>/stardraft

`STARDRAFT_SKIN_STATS=1` with `--snapshot` prints the draw calls and the time that a frame takes.

## Change the art

    python3 tools/themes/make_themes.py

It writes the eight skins again (numpy and Pillow, about 30 seconds). `make_themes.py <out folder> general zerg` writes only
those themes. Terran shares the general theme's outline, edge and
panel frames (`contour`, `lip`, `gunFrame`).

## How a skin works

`skin.txt` lists the pieces of `atlas.png` (positions in its pixels; `density` pixels for each logical pixel):

- `token <name> r g b`: a color of the editor's theme. Where the editor paints a box in a token's color, the canvas draws
  the picture of the same name. `symbol` is the color of the tool bars' icons.
- `tile <role> x y w h ...`: a texture that repeats, in one place for the whole window.
- `patch <role> x y w h l t r b outset stretch`: a nine-patch. Its middle repeats (0), stretches down (1) or both ways (2).
- `stamp <role> <t|b|l|r> x y w h`: an ornament in the middle of a frame's side.
- `inset <role> l t r b`: the room that the frame takes; the map is placed inside it.

The code is in `apps/kit_sdl/skin.cpp`. Views ask for a role with `Canvas::skin`, and paint as usual when there is none.
