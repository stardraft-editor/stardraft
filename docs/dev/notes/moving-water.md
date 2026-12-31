# Moving water and lava (R2): what was found, before any code

Research only, 2026-12-31. No code is made. "Read" is from the game's files; "guess" is not checked in the game.

## HD, HD2 and Carbot

- Read: the game does not animate tiles. It bends the finished terrain picture in a shader: `ShadersGLSL\water.glsl` and
  `ShadersHLSL\water.hlsl9` (water), `heat_distortion.*` (heat). The amounts are there: the UV offset is normal.x * 0.019 and
  normal.y * 0.029 of the screen, the drift uses t = time / 20, and a highlight is fixed near the middle of the screen.
- Read: `[HD2\][Carbot\]TileSet\<name>.tmsk` lists the megatiles with the effect: "KSMT", u16 version (1), u16 count, then
  count pairs of u16 megatile and u16 mask frame. All 18 files that were read (HD, HD2, HD2 Carbot) fit this.
- Read: `[HD2\][Carbot\]TileSet\<name>_mask.dds.grp` has the masks (white: the effect), one DXT1 DDS a frame, 128 px (HD) or
  64 px (HD2). Header: u32 size, u16 frames, u16. Each frame: u32, u16 width, u16 height, u32 size, then the DDS. AshWorld and
  Desert have one frame, all white.
- Read: `effect\water_normal_1.dds.grp` (45 frames, 128 px) and `water_normal_2.dds.grp` (120 frames, 512 px) are the ripples'
  normal maps. `HD2\effect` has them at half the size. `effect\noise.DDS` exists.
- Read: Platform and Install have no .tmsk. Desert's has megatiles 51 to 58, the black tar.
- Not in the files that were read: the ripples' size on the map (mapCoord, mapCoord2), the normal maps' frame rate, the unit
  of `time`, the noise's scale, and which normal map is the large one. Measure them in the game.
- Guess: AshWorld has the heat and the other tilesets the water; `noise.DDS` is the heat's noise.

## SD: palette cycling

- Not checked: a step each 8 game frames (from the documentation of scm-js, docs/game-data.md).
- Guess, from which palette indices touch each other in the tiles' pictures:

| Tileset | Ranges |
|---|---|
| Ice, Twilight | 1-13, 248-254 (clear closed rings) |
| Badlands, Jungle | 1-6, 7-13, 248-254 (6 is not used and has the color of 1; the last range is less clear) |
| Desert | 1-13 (a chain; no wrap in the pictures) |
| AshWorld | 1-5, 6-10, and one from 11, maybe 11-15 |

- The direction is not known. A weak guess: the colors move to the lower index.
- The game's own table (1.16.1): `g_tileset_cycle_specs` at 0x005127DC in Cosmonarchy-GPTP's `BW/bwdata.h`: 8 pointers; a flag
  at +8, the first and last index at +9 and +10, the next entry 8 bytes on, the end at a flag of 0. The function at 004C99C0
  walks it. The program or its memory gives the ranges, the speed and the direction; no StarCraft.exe was there to read.

## A possible design

- In `shaders/terrain.hlsl`, with no new pass: a texture from megatile to mask frame, a mask atlas, the normal maps as
  texture arrays, and a second sample of the terrain at the bent place. The offsets are in map pixels, so the zoom does not
  change them.
- SD: the cycling color's number in the SD atlas's alpha (now always 255), the colors of the step in the uniforms. Below 100 %
  zoom the mipmapped atlas needs another way.
- An animation time in `render::Scene`, still by default, so pictures and previews do not change.
- An option in View > Graphics beside Animate units and Animate sprites. `sdlFrameClockOwn` (`apps/editor/main_sdl.cpp`) asks
  for frames only while such terrain is in view.
- `shaders/gen/` must be made again after the shader's change (`tools/gen_shaders.py`, with shadercross).
- `terrain_render_test` reads the picture before the HD tiles are loaded. It needs a wait.
