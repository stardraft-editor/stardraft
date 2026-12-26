# Themes

A theme for the whole editor: a general one, and one for each race. All of the art is original: `make_themes.py` draws it, and no game graphics
are in this folder or may be added to it.

| Theme | Frames | What is chosen |
| --- | --- | --- |
| `general` | flat black metal with a thin bright edge, clamps at the corners, a few slanted slots and short red lines | red line on dark red, cut corners |
| `terran` | navy steel with soft bevels, worn stripes at the corners, a plate in three parts, two small red lamps | light line on navy |
| `protoss` | smooth yellow plates with black seams, a slate bevel, a few small blue lights | cyan line on blue |
| `zerg` | muted, ribbed strands of flesh that wind over a dark rail | rose line on dark red-brown |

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

It writes the eight skins again (numpy and Pillow, about a minute). `make_themes.py <out folder> general zerg` writes only
those themes. 

Each theme has a few accent colors (`ACCENTS`, its own first). A color made with `A(...)` and the tokens in `ACCENTED` follow
the accent; the frames keep their material and have only a little of it.

## How a skin works

`skin.txt` lists the pieces of `atlas.png` (positions in its pixels; `density` pixels for each logical pixel):

- `token <name> r g b`: a color of the editor's theme. Where the editor paints a box in a token's color, the canvas draws
  the picture of the same name. `symbol` is the color of the tool bars' icons.
- `accent <name> r g b`: an accent color that the user can choose, and its swatch. The first is the theme's own.
- `accentToken <n> <name> r g b`: a token's color with accent `n`. `accent<n>.png` has the pixels that accent `n` changes in
  the atlas; the others are clear.
- `tile <role> x y w h ...`: a texture that repeats, in one place for the whole window.
- `patch <role> x y w h l t r b outset stretch`: a nine-patch. Its middle repeats (0), stretches down (1) or both ways (2).
- `stamp <role> <t|b|l|r> x y w h`: an ornament in the middle of a frame's side.
- `inset <role> l t r b`: the room that the frame takes; the map is placed inside it.

The code is in `apps/kit_sdl/skin.cpp`. Views ask for a role with `Canvas::skin`, and paint as usual when there is none.
