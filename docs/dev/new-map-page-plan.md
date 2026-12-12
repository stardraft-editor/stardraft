# New map page: one page, "Start from"

Decided by the owner on 2026-12-12. The New page (`apps/editor/core/views_new_page.inc`, `views_new_page_paint.inc`)
and the Generate map page (`apps/editor/core/views_gen_page.inc`) become one New map page. This is a reorganization
only: no new generator features.

## Layout

- **Left column.** Start from: Blank, Noise, Image, Remix, Copy a map. Below it, Features: None, Melee, Scenario,
  RPG.
- **Middle.** A large live preview, made again after each change. Back and Forward through the tries, and New seed
  (Space), stay.
- **Right column.** The shared settings once (size, tileset, players). Then the main settings of the selected source
  (4 or 5 at most). Then the feature settings (bases, chokes, areas). All other settings are under Advanced (closed
  by default), also the terrain layers and the pins.
- **Bottom.** Cancel, Create.

## Sources

- **Blank:** the size, the tileset and the starting terrain only (the New page of before); a flat preview.
- **Copy a map:** replaces "the map whose terrain to use".
- **Noise, Image, Remix:** the generator's sources of before.

## Entry points

The start page's New cards and File > New open this page. The separate Generate map entry goes.

## Open questions (answered before the build)

1. Map type (classic map, EUD project, Cosmonarchy BW) and game version (Remastered or 1.16.1): a line at the top of
   this page, or a separate choice before it?
2. Map name: asked at the first save, or on this page as before?

The answers are in "Decisions" below.

## Decisions

Answered by the owner on 2026-12-12:

1. **The start page's cards select the map type** before the page (classic map, EUD project, Cosmonarchy BW), as
   before. The game version (StarCraft: Remastered or 1.16.1, or Cosmonarchy BW where the mod is installed) is one
   row of the shared settings in the right column.
2. **The map name is as before.** A classic map and a Cosmonarchy map get their names at the first save; the page has
   no Name field for them. An EUD project keeps Name, Location and Output file on the page (in the shared settings),
   because Create makes its folder.

### Changes asked for during the build (2026-12-12)

- Features are Scenario (no player parts) and Melee. The Scenario and RPG kinds of before, and a Scenario's bases and
  paths, are not on the page.
- The terrain layers are called fields; their bar has a handle per field; the terrain dropdown shows the tiles.
- Symmetry uses the map editor's symmetry pictures.
- The preview zooms in small steps (1 to 8 times); the larger preview dialog is gone.
- One "Generating…" status on the preview; the preview and its picture are made off the UI thread.
- Image: a card for the image; Contrast for Light and dark; Colors as (Own colors with Order, Map, Satellite, Heat
  map, RGB) for Colors; Transparent can be null tiles.
- A Cosmonarchy map has all sources, with the game's terrains for now.
- Report feedback from the page carries the page's choices.
