# Moving water and lava (R2)

How the game moves its water, lava and tar, and how StarDraft draws the same (RND-80 to RND-84). "Read" is from the
game's files. "Measured" is from recordings of StarCraft: Remastered on 2026-12-31, in single player at 2560 x 1440, 60
pictures a second and the Fastest speed, on test maps of Jungle, Ashworld and Desert. "Not checked" says what is left.

## SD: palette cycling

- Read, from a table in the game's program file: the ranges of palette indices that turn, each with the number 8.

| Tileset | Ranges |
|---|---|
| Badlands, Jungle | 1-6, 7-13, 248-254 |
| Ashworld | 1-4, 5-8, 9-12 |
| Desert, Ice, Twilight | 1-13, 248-254 |
| Platform, Install | none |

- Measured: a step each 8 pictures of the screen, 0.133 seconds (Jungle 133.3 ms, Ashworld 133.4 ms, Desert 133.7 ms).
- Measured on Jungle: each color moves to the next higher index, and the last color goes to the first index. With this,
  the cycling pixels of StarDraft's picture differ from the game's by 1.6 to 1.9 of 255. The other direction does not fit.
- Measured: the colors stand still while the game is paused.

## HD, HD2 and Carbot

- Read: the game does not animate tiles. It bends the finished terrain picture in a shader: `ShadersHLSL\water.hlsl9` and
  `heat_distortion.hlsl9` (also in `ShadersGLSL`).
- Read: `[HD2\][Carbot\]TileSet\<name>.tmsk` lists the megatiles with the effect: "KSMT", u16 version (1), u16 count, then
  count pairs of u16 megatile and u16 mask frame. The Carbot files have their own lists.
- Read: `[HD2\][Carbot\]TileSet\<name>_mask.dds.grp` has the masks (white: the effect), one DXT1 DDS a frame, 128 px (HD)
  or 64 px (HD2). Header: u32 size, u16 frames, u16. Each frame: u32, u16 width, u16 height, u32 size, then the DDS.
- Read: Platform and Install have no .tmsk.
- Measured: Desert's .tmsk has the black tar, but the tar stands still in HD. Only its bubbles (sprites) move.

### Water

- Read: `effect\water_normal_2.dds.grp` (120 frames, 512 px) and `water_normal_1.dds.grp` (45 frames, 128 px) are the
  ripples' normal maps. `HD2\effect` has them at half the size.
- Read: with t = time / 20, the large ripples move by (-t / 2, t) of their picture, the small ones by (-2t, 1.8t). The small
  ones count 0.6. A pixel moves by normal.x * 0.019 and normal.y * 0.029 of the screen.
- Measured: `water_normal_2` is the large one. One picture of it covers 160 map pixels. One picture of `water_normal_1`
  covers 32 map pixels. Both start at the map's top left corner and are drawn upside down.
- Measured: 10 frames a second for both, each frame blended into the next one.
- Measured: `time` is in seconds, but runs at 0.96 of a real second. That is 16 ms for each 1/60 second, so another screen
  rate can give another speed (not checked).
- Measured: the amounts of the bend are those of the shader, for a screen of 853 x 480 map pixels (the normal zoom).
- With these values, a computed picture and the game's picture agree with a correlation of 0.84 (still water: 0.22).

### Lava

- Read: the noise (`effect\noise.DDS`, 128 px) moves by (cos(time / 10) * 0.3, -time / 10) of its picture. A pixel moves by
  cos(red * 3.14 + time / 2) * 1.9 and sin(green * 3.14 + time / 2) * 0.5 pixels of the screen. Where the red is 0.2 or
  less, nothing moves.
- Measured: the noise covers 64 map pixels, starts at the map's top left corner and is upside down. The clock is the
  water's. The amounts are pixels of the real screen (2560 x 1440: 3 to a map pixel), so the motion is very small. The
  correlation of the change with the game's is 0.65.

## What StarDraft does differently

- The bend is in map pixels at the game's normal zoom, so zooming does not change it.
- The game puts a light on the ripples near the middle of its screen. A map view has no such middle, so the light is the same
  everywhere, with the mean strength of the game's (0.08, computed from the shader). Flat water keeps its color.
- The time is the program's, not the game's: the water does not start at the same place.

## Not checked

- Carbot in the running game: it uses the same values, with its own files. The same goes for HD2.
- The ranges and speed of Badlands, Ice and Twilight in SD, and their water in HD: the table and the shader are the same for
  all tilesets.
- Screens with another size or picture rate, and the ripples while the game is zoomed.
