# Race themes (exploration)

A theme for the whole editor for each race. All of the art is original: `make_themes.py` draws it, and no game graphics
are in this folder or may be added to it.

- `skins/<race>-full`: ornate frames around the map and the panels.
- `skins/<race>-plated`: the same skin with quiet frames.

## Try one

Set `STARDRAFT_SKIN` to a skin's folder, use the dark theme, and start the editor:

    STARDRAFT_SKIN=tools/themes/skins/zerg-full <build folder>/stardraft

`STARDRAFT_SKIN_STATS=1` with `--snapshot` prints the draw calls and the time that a frame takes.

## Change the art

    python3 tools/themes/make_themes.py

It writes the six skins again (numpy and Pillow, about 15 seconds).

## How a skin works

`skin.txt` lists the pieces of `atlas.png` (positions in its pixels; `density` pixels for each logical pixel):

- `token <name> r g b`: a color of the editor's theme. Where the editor paints a box in a token's color, the canvas draws
  the picture of the same name.
- `tile <role> x y w h ...`: a texture that repeats, in one place for the whole window.
  `start` is the start screen's own background; without it the start screen has `bg`.
- `patch <role> x y w h l t r b outset stretch`: a nine-patch. Its middle repeats (0), stretches down (1) or both ways (2).
- `stamp <role> <t|b|l|r> x y w h`: an ornament in the middle of a frame's side.
- `inset <role> l t r b`: the room that the frame takes; the map is placed inside it.

The code is in `apps/kit_sdl/skin.cpp`. Views ask for a role with `Canvas::skin`, and paint as usual when there is none.
