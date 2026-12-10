# Generate map: redesign (Base + Features, terrain layers, experiment first)

Date: 2026-12-10. Status: approved direction (the user skipped questions and asked to build); details marked
"(call)" are the builder's calls, made for the user to check.

## Intent

Mappers should be able to "experiment their way into something that feels right": try, see, nudge, randomize, go
back. Today the Generate map page has many dials whose effect is unclear, some have no effect (terrains cancel each
other out), noise maps look same-ish, and layouts (Melee, Scenario, RPG) belong to Noise only.

## Goals

1. Two steps on one page:
   - **Base** (what the terrain is made from): Noise, Image, Remix, Blank.
   - **Features** (what is put on it): None, Melee, Scenario, RPG.
2. Noise: a short list of **terrain layers** instead of global dials. Each layer is one terrain with its own amount,
   size and edges, so mixes such as "many small islands, a few large mountains, medium grass patches" are easy.
   Every control has a visible effect; a layer that cannot show says why with a symbol on its row.
3. Experiment first: randomize everything (one button), randomize one layer or one control (a dice symbol on hover),
   Back and Forward through tries, a few quick variations to pick from.
4. Modern, compact UI after the approved Overlays card patterns (in-app card, own icons, hover preview, detail only
   when active). Symbols where they say more than words; short labels; no long explanations on the page (tooltips
   only where a symbol needs a name).
5. All the map generator ways work well (Remix: the validated WFC methods, see `remix` in the terrain spec; Image;
   Noise; Blank).

## Non-goals (this round)

- Melee/Scenario/RPG features on Image and Remix bases (their buttons are disabled there, with a tooltip) (call).
- New layout types; 5 to 8 players.
- The Remix brush (separate task; the WFC solver gets fixed cells now).

## Anti-goals

- More text on the page to explain the controls.
- Controls that do nothing in some combinations without showing why.
- A slower preview than today for Noise.

## The page

Left: the preview (as today, the map filling in as it is made). Right: one column of cards.

1. **Header row**: Base segmented control with an icon each (Noise, Image, Remix, Blank) — the "Make from" of today,
   renamed Base (call). Tileset and Map size on one row under it (tileset as today; for Remix: from the map).
2. **Base card** (contents by base):
   - Noise: the layer list (below) and a preset menu (Islands, Highlands, Lakes, Mixed sizes, Flat) (call).
   - Image: as today (select image, colors or light, crop, make as tiles), shorter labels.
   - Remix: map, Enforce valid isometric terrain, Flip (isometric only); Block size is gone (WFC).
   - Blank: one terrain (the ground) — nothing else.
3. **Features card**: None / Melee / Scenario / RPG segmented, then that layout's controls as today (players,
   symmetry, bases, rush, openness...). With Melee/Scenario/RPG the layout owns the high ground and the water: the
   noise layers of the sea and high ground terrains are shown disabled (a lock symbol, tooltip "Set by the layout")
   and the layout's High ground and Water controls are used; the other layers paint on top as patches.
4. **Bottom bar**: seed field, dice (Random settings), Back, Forward, Copy, Create. Variations: a strip of 3 small
   previews of other seeds under the main preview; click one to take it (call: only for Noise and Remix, where a
   preview is fast).

## Terrain layers (Noise)

A layer: `{terrain, amount (0-100 % of the map), size (Tiny, Small, Medium, Large, Huge), edges (Smooth..Rough),
visible}`. Layers apply from top to bottom of the list: a later layer paints over the ones above it, only where its
terrain can go (the terrain tree: a child terrain goes on its parent; the row shows "on Dirt" as a small chip with the
parent's swatch, not a sentence). Several layers of one terrain are allowed (two sizes of high ground).

Row (one line): terrain swatch + name (dropdown), amount slider with the number, size as 5 dots/segments, edges as a
small slider, then hover-only icons: dice (randomize this layer), eye (hide), trash. A drag handle reorders. "Add
layer" adds the next unused terrain with medium size.

Feedback after each preview: each row shows the share it got in faint text at its end (e.g. 11%); when a layer got
nothing or much less than asked (under half), its row gets a warning symbol with a tooltip naming the cause:
covered by a later layer, no parent terrain on the map, or the amount of its parent is too small. Nothing is silent.

Generator (terrain_gen): per layer its own noise (LayeredNoise with the size's base scale, the edges as the weight of
the finer octaves), restricted to the cells where its parent terrain is at that moment; the cut is the quantile that
gives the layer's amount of the whole map (clamped to the room it has; the shortfall is reported). The ISOM
correction engine makes the edges as today. Sizes (feature width in tiles, call): Tiny 6, Small 12, Medium 24,
Large 48, Huge 96. Default layers per tileset: from the tileset's default shares (today's `defaultShare`), sea and
high ground first.

The old Land scale, Uneven edges, Detail, Roughness and the Terrain mix go away (replaced by the layers). Old
settings need no migration (no back-compat yet).

## Randomize

- Dice in the bottom bar: new seed and random layer set (2 to 5 layers, random terrains of the tileset, random sizes
  and amounts within ranges that look good — call: amounts 5-40 %, sizes weighted to Small/Medium/Large) and random
  feature controls within their ranges; pinned things stay.
- Dice on a layer: that layer's size, amount and edges only.
- Every random change is one step of Back/Forward (the seed history today becomes a settings history).

## Constraints

- STE100 texts, translations for every new label (res/lang tsv, ui_lang_gen), ui_text_lint and spec_check clean.
- Icons: the UiIcon atlas only (add new ones with tools/icongen), no glyph fonts.
- The spec (docs/spec/terrain.md TER-98 and after) and the help (docs/help/learned-terrain.md and the generated
  terrain page) change in the same commit.
- Snapshot cases (tools/sdl_snapshots.py genpage-*) updated; tests never drive the desktop.

## Left to the builder

Exact pixel layout, icon shapes, preset contents, the size table, how the variations strip is drawn, the history
structure, code structure in map_gen/terrain_gen.
