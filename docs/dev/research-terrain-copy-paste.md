# Research: terrain copy and paste (feedback #267)

Status: research, 2026-12-08. No code changed. Any change of behavior in this note needs the owner's decision.

Not planned (owner decision, 2026-12-08): this item is off the 1.0 list; copy and paste keep their behavior. The note stays as a reference.

## 1. Summary

- Today Terrain mode has two separate clipboards: an **ISOM copy** (Isometric) and a **tile copy** (Tile, Rectangle,
  Custom). The terrain kind that is active when you press Ctrl+C decides which one you get.
- The ISOM copy does not paste the tiles you see. It pastes the ISOM corners again, and the core makes the tiles again
  (new edges, new random variants, no hand-placed tiles). This is the "I cannot copy my terrain" complaint.
- An exact copy needs the Tile kind and the Select tool. A change from Isometric to Tile clears the selection, so the
  user must select again.
- The tile copy has no doodads, no units and no sprites. A doodad's tiles come along as plain tiles without the doodad
  and without its overlay sprite.
- Proposal: one **area copy** that holds the exact tiles, the ISOM corners, and the doodads, sprites and units of the
  area. Ctrl+V pastes the exact copy in every terrain kind. The isometric paste stays as a paste kind that you can
  switch to while the copy is on the cursor (and Ctrl+Shift+V starts in it). R and M on an exact copy switch to the
  isometric paste, because tiles cannot turn.

## 2. Feedback

- #267 (6 people). Minerals could not copy and paste terrain. In Isometric a selection copies ISOM data. An exact tile
  copy needs the old "Rectangle" kind (today: **Tile**) and the Select tool.
- Minerals, Butch and Fatalsoldier: selection + Ctrl+C / Ctrl+V must copy the exact tiles in any kind. The isometric
  copy can be a separate tool.
- Milestone: a copy of valid ISOM that turns and mirrors on paste is a real use case. There is a showcase video, and
  the Magic wand (W) selects a terrain with its edges. Rokkisa finds the ISOM copy powerful.
- A user asked for ScmDraft-style terrain and sprite copy and paste.
- Forum: "easier copy paste", "Should be able to see what I'm copy/pasting (doodads)", "left click and drag to choose a
  selection of tiles", and Custom terrain from a selection.

Note on names: the users' "Rectangle mode" is ScmDraft's and StarEdit's name. In StarDraft that kind is now **Tile**
(`terrainRect`, kind 1). StarDraft's **Rectangle** is the Solid kind (kind 3, TER-17). This name clash is a part of the
confusion.

## 3. Today's behavior

File references are to the current tree.

### 3.1 Selection tools

- Tools: `TSelect` (V), `TLasso` (K), `TWand` (W), `TMoveSel` (M) in `apps/editor/core/modes.inc:13`. The strip group
  with Lasso and Magic wand: `palette_tools.inc:613-615`.
- The selection is a box in map pixels (`app.terrainSel`) and an optional mask of tiles (`app.terrainSelMask`).
  `terrainSelHas` and `terrainSelTiles`: `map_edit.inc:301-321`. `setTerrainSelTiles`: `map_edit.inc:334-345`.
- Select drag box: `terrainSelectRect`, `map_edit.inc:280-297`. Isometric square: every tile the drag touches. Isometric
  diamond and circle: the box as dragged, in pixels. Tile: whole tiles.
- The Select tool's shape is kept per kind (`selectShapes[2]`, `app_state.inc:34`; `selectShape`,
  `palette_tools.inc:49-56`). Default: square in both.
- Release of a Select drag: `map_input.inc:1067-1097`. Shift adds and Ctrl removes (`map_input.inc:521-525`,
  `tiles_edit.inc:788-790`).
- Magic wand: `map_input.inc:486-504`. In Isometric it selects the terrain with its edges and cliffs; in the other kinds
  the connected tiles (`terrainReachable`).
- Lasso: `map_input.inc:480-485`, release at `map_input.inc:912`.
- A change of terrain kind between Isometric and the tile kinds clears the selection: `setTerrainKind`,
  `views_toolstrip.inc:150-152`. It also stops a paste (`views_toolstrip.inc:158`).

### 3.2 Copy (Ctrl+C) in Terrain mode

`copyMapSelection`, `map_edit_commands.inc:291-314`.

- **Isometric** (`!terrainRect`): `copySelectedTerrain` -> `Editor::copyTerrain` (`map_edit_commands.inc:286-290`,
  `src/editor.cpp:2969-2998`).
  - It copies the ISOM corners in the selection's shape (`copyCorners`, `editor.cpp:2957-2967`). With a mask (wand,
    lasso, Shift/Ctrl), only corners whose four rects' tiles are all selected.
  - It copies units and doodads whose position is in the area, when Edit > "Terrain copy includes units" and
    "includes doodads" are on (`menu_model.inc:437-438`). Both are on by default (`app_state.inc:52`).
  - No sprites. No tiles. Hand-placed tiles (Tile, Rectangle, Custom, ramps, mod pieces) are not in the copy.
  - The clipboard: `Editor::TerrainClip` (corners, units, doodads, box size), `include/stardraft/editor.h:998-1003`.
  - Fallback: when the selection has no whole diamond, it copies the tiles instead and switches the kind to Rectangle
    (Solid), keeping the selection (`map_edit_commands.inc:304-312`, GitHub #235).
- **Tile, Rectangle (Solid), Custom** (`terrainRect`): `copySelectedTiles` -> `Editor::copyTiles`
  (`map_edit_commands.inc:263-277`, `editor.cpp:2550-2564`).
  - MTXM values of the box. Tiles outside the shape or mask are 0xFFFF (not pasted).
  - No units, no doodads, no sprites. A doodad's tiles are copied as plain tiles.
  - The clipboard: `Editor::TileClip` (`editor.h:1004-1007`).
  - In Tile and Custom the copy also becomes the Brush's stamp (`tilesStampFromCopy`, Discord #49). In Rectangle
    (Solid) it does not.
- Both clipboards are shared by all open maps of one tileset: `shareTerrainCopy` / `takeTerrainCopy`
  (`map_edit_commands.inc:125-137`, GitHub #146).
- Cut (Ctrl+X): copy, then null tiles in place; in Isometric with "includes units" the units go too
  (`map_edit_commands.inc:349-383`).
- Duplicate (Ctrl+D) is off in Terrain mode (`views_map_menu.inc:297`).

### 3.3 Paste (Ctrl+V) in Terrain mode

`pasteMapCopy`, `map_edit_commands.inc:229-250`.

- Text of custom terrain on the system clipboard wins first: it becomes the Brush's stamp (`map_edit_commands.inc:228`).
- Then the kind picks the clipboard. If the active kind's clipboard is empty and the other one is not, the kind
  switches (GitHub #83). The tool becomes Select and `terrainPasting` is on.
- **Stale copy problem**: there is no record of which clipboard is newer. In Isometric with an old ISOM copy, Ctrl+V
  pastes that old copy even after a newer tile copy (`map_edit_commands.inc:233`). The same holds the other way.
- **ISOM paste** (`map_input.inc:544-572`, `editor.cpp:3053-3130`):
  - `pasteTerrain` snaps to the corner lattice, writes the corners, and the core makes the tiles with edges fitted
    (correction, TER-31). Random variants (TER-15).
  - It repeats at each symmetric place, mirrored for left-right and top-bottom mirrors (`editor.cpp:3058-3077`).
  - Doodads go after the terrain, with `placeDoodad` (tiles, DD2 and the overlay sprite), skipped over protected
    tiles (`editor.cpp:3093-3106`). Units follow placement rules and correction (`editor.cpp:3108`).
  - A click pastes, a drag pastes along the way, one undo step for the press (`map_input.inc:563-568`,
    `Drag::PasteStroke` at `map_input.inc:850-853`).
  - On a map layer with no symmetry: one paste, then the tool is Move on what was pasted
    (`map_input.inc:549-562`, `terrainPastedOnLayer` at `map_edit.inc:324-332`).
- **Tile paste** (`tiles_edit.inc:755-787`, `editor.cpp:2566-2573`):
  - `pasteTiles` -> `placeTileValues` with `keepDoodads = false`: tiles as they are, no ISOM change, no correction,
    no symmetry. A pasted tile over a doodad removes the doodad (TER-44, `editor.cpp:2545`).
  - A drag pastes again on a grid of the copy's size; one undo step (GitHub #237).
  - On a layer: one paste, then Move (`tiles_edit.inc:765-778`).

### 3.4 Preview

- ISOM paste: the real result on a copy of the map (`shapeCopy`), the changed tiles drawn as ghosts, and a green outline
  of the diamonds (`map_scene.inc:1186-1229`, GitHub #238). The ghost includes doodads' tiles, but not their overlay
  sprites and not the copied units. Nothing names the paste kind.
- Tile paste: the copied tiles as ghosts at the mouse; null tiles black (`tilesScene`, `map_scene.inc:1706-1717`).
  No doodads, units or sprites (there are none in the copy).
- Units paste has its own ghost (`map_scene.inc:1009`); the terrain paste does not use it.

### 3.5 Turn and mirror (R, M)

`cursorTurnable` and `mapTurnOrMirror`, `map_input.inc:1301-1375`.

- ISOM copy: `rotateTerrainClipboard` and `mirrorTerrainClipboard` (`editor.cpp:3000-3039`). The corner grid turns and
  mirrors onto itself, so the ISOM stays valid and the edges are made again. Units turn with it. **Doodads are
  dropped** (OBJ-56), and the status bar says how many.
- Tile copy: `turnTileBox` (`map_input.inc:1312-1325`) moves tiles to new places; each picture stays as it is, so
  edges and cliffs do not fit. The message says so.
- Create mirrored version (Ctrl+Shift+M, TER-67, TER-68, `mirrored_copy.inc`, `src/terrain_mirror.cpp`) puts a
  left-right mirror into the tile clipboard with artwork matching (exact first, else approximate).

### 3.6 Undo, protection, layers, symmetry

- A paste press with its drag is one undo step (VIEW-39, TER-I2). Cut is one step.
- Protected tiles keep their tiles through both pastes (TER-42).
- Layers: a paste on a layer is one copy, then Move. Units and doodads are split by the copy options
  (`map_layers.inc:559-560`).
- Symmetry: the ISOM paste repeats at each place. The tile paste does not (`editor.h:359`). The Tile Brush's stamp
  does (`tilesMirrored`, `tiles_edit.inc:294-302`). So the same tiles behave in two ways.

### 3.7 Specs today

- TER-30: Select, Lasso, Magic wand, Move.
- TER-31: "Terrain copy (Ctrl+C) copies the ISOM corners of the selection" and units and doodads with the options.
  It does not describe the tile copy, the kind switch on paste (#83), or the fallback (#235).
- TER-36, TER-40: tile placement and Custom stamps. TER-44: tiles over a doodad remove it.
- TER-64: a stamp from a selection. TER-67 to TER-69: mirrored version.
- OBJ-36 to OBJ-41: unit copy, paste, turn, cut, duplicate. OBJ-56: doodads cannot turn; a terrain copy's turn drops
  them.
- VIEW-12, VIEW-15: right click and Esc stop a paste. VIEW-39: a stroke is one undo step.

## 4. Why users get confused

1. **The kind decides the copy.** The same selection and the same Ctrl+C give two different things. Nothing on screen
   says which. In Isometric (the default kind) the user gets the ISOM copy.
2. **The ISOM paste is not what you see.** Edges are made again, variants change, and hand-placed tiles (ramps,
   Tile work, mod pieces, decorations) are gone. Users expect a copy to be a copy.
3. **The exact copy is hidden.** It needs the Tile kind. The users' word for it ("Rectangle") is a different kind in
   StarDraft.
4. **A kind change clears the selection** (`views_toolstrip.inc:152`). The user selects, sees the wrong result,
   switches the kind, and must select again.
5. **Stale clipboard.** Ctrl+V in Isometric pastes an old ISOM copy even after a newer tile copy
   (`map_edit_commands.inc:233`).
6. **Objects are not consistent.** The ISOM copy takes units and doodads (options on). The tile copy takes none, and a
   doodad's tiles come without the doodad. No copy takes sprites. A turn drops doodads.
7. **The preview does not show everything.** Units and overlay sprites on the clipboard do not show (forum: "see what I'm
   copy/pasting (doodads)").
8. **Symmetry differs** between the tile paste (none) and the Tile Brush stamp (yes).

## 5. ScmDraft 2 (for comparison)

- Copy and paste is its own terrain mode: a drag selects tiles, Shift adds rectangles (any shape), Ctrl selects single
  tiles; Ctrl+C, Ctrl+V, and a click places the copy, again and again. No brush size in that mode.
  Source: [Tux Tutorial 1 - SCMDraft 2 (Staredit Network)](https://staredit.net/176509/).
- The copy is per layer: the selected layer (terrain, units, doodads) decides what is copied, cut and pasted
  (Edit menu; Ctrl+T, Ctrl+U, Ctrl+D select the layer). Source:
  [SCMdraft2 help please (Blizzard forums)](https://us.forums.blizzard.com/en/starcraft/t/scmdraft2-help-please/3204).
- Version 0.7.0 added "Copy / Cut / Paste units, doodads, sprites, terrain, and multilayers". Source:
  [New version of ScmDraft released (GosuGamers)](https://www.gosugamers.net/starcraft/news/5284-new-version-of-scmdraft-released).
- Doodads > Convert to terrain flattens a doodad into tiles and sprites, which then copy as tiles (tutorial above).
  StarDraft has the same item (`ID_MAPMENU_TOTERRAIN`).
- The sources do not say that ScmDraft has an isometric (fitted) paste. Its terrain copy is the exact tiles. This is
  what the ScmDraft users in #267 expect.

## 6. Proposed model

### 6.1 One area copy

Ctrl+C in Terrain mode, in every kind, makes one **area copy** of the selection:

- **Tiles**: the MTXM values of the selected tiles, exactly (0xFFFF outside the shape or mask). Also TILE, so that the
  StarEdit view keeps its own tiles under doodads.
- **ISOM corners**: as `copyCorners` takes them today (whole diamonds in the selection). Empty when there are none.
- **Doodads** whose position is in the selection (option "Terrain copy includes doodads", on by default).
- **Sprites** in the selection that are not a doodad's overlay (new option "Terrain copy includes sprites", default
  value: on). A doodad's overlay goes with its doodad.
- **Units** in the selection (option "Terrain copy includes units", on by default).

The copy names its parts in the status bar: "Copied 12 x 8 tiles, 3 doodads, 2 units".

### 6.2 Two paste kinds

- **Exact** (Ctrl+V, the default value in every kind): the tiles as they are, on the tile grid. No correction. The ISOM
  does not change (TER-39: the tiles are "not from ISOM" and show orange in the Isometric overlay). Then the doodads
  (with `keepDoodads`), sprites and units.
- **Isometric** (Ctrl+Shift+V, or a key while the copy is on the cursor): today's `pasteTerrain`. Corners on the
  diamond grid, edges fitted, units and doodads as today.
- While the copy is on the cursor, one key switches the kind (proposal: Tab, or I for Isometric). The cursor's mark
  (`map_mod_mark.inc`) shows an icon for the kind, so no extra text is needed.
- **R and M on an exact copy** switch to the Isometric kind and turn or mirror the ISOM corners. Reason: tile pictures
  cannot turn (`turnTileBox` gives broken edges). With no ISOM corners in the copy, R and M act as today
  (`turnTileBox`), with today's warning. Shift+M with Ctrl (or the existing Ctrl+Shift+M) gives the artwork mirror
  (TER-67) for an exact left-right mirror.
- Isometric when the copy has no ISOM corners: not possible; the key says why in the status bar.

Option for the owner: an exact paste that lands at an offset that keeps the corner parity (an even tile x, and
dx / 2 + dy even) could also write the copied interior ISOM corners, so later isometric strokes keep the copy. This
needs a check that the border diamonds stay valid (TER-I1). Not in the first version.

### 6.3 Preview

- Exact: the copied tiles as ghosts (today's `tilesScene` code), the doodads' tiles and overlays, the sprites and the
  units as ghosts (reuse the units' paste ghost, `map_scene.inc:1009`, green or red by fit).
- Isometric: today's ghost (`map_scene.inc:1186-1229`) plus the units and the doodads' overlays.
- One outline of the copy's box, in the kind's color (exact: white, isometric: green as today).

### 6.4 Doodads, sprites and units

- Exact paste places each doodad with `placeDoodad` after the tiles, so it is a real doodad again (DD2 and overlay),
  not loose tiles. Doodads over protected tiles are skipped (as `pasteTerrain`).
- Sprites go with their flags. Units follow OBJ-38 (fit, correction, unit limit).
- Units mode, Doodads mode and Sprites mode keep their own copies (OBJ-36). Only Terrain mode copies the area.

### 6.5 Rotate and flip

| Copy on the cursor | R / Shift+R | M / Shift+M | Ctrl+Shift+M |
|---|---|---|---|
| Exact, with ISOM corners | switch to Isometric, turn | switch to Isometric, mirror | artwork mirror (TER-67) |
| Exact, no ISOM corners | `turnTileBox` (warning) | `turnTileBox` (warning) | artwork mirror |
| Isometric | turn corners (today) | mirror corners (today) | artwork mirror of the tiles |

Units turn and mirror with the copy. Doodads are dropped by a turn or mirror, with the count in the status bar
(OBJ-56). Sprites move to their mirrored places (as a sprite copy today).

### 6.6 Layers and symmetry

- On a map layer: as today, one paste, then Move on the pasted tiles. Objects go to the layer by the copy options
  (`map_layers.inc:559`).
- Symmetry, exact paste: repeat at each symmetric place with `tilesMirrored` (the Tile Brush's rule: places mirrored,
  pictures as they are; with Rotate brush on, turned). This makes the exact paste match the Tile Brush stamp. Owner's
  decision: some users may want no symmetry for an exact paste.
- Symmetry, isometric paste: as today (`pasteTerrain` with flips).

### 6.7 Selection

- A kind change keeps the selection as tiles (`setTerrainSelTiles(terrainSelTiles())`) in place of clearing it
  (`views_toolstrip.inc:152`). The Isometric diamond and circle become their tiles.
- With one area copy, the fallback of #235 (switch to Rectangle) is not needed.

## 7. Code changes

- `include/stardraft/editor.h`, `src/editor.cpp`:
  - New `AreaClip` (tiles, TILE values, corners, doodads, sprites, units, size) in place of `TerrainClip` and `TileClip`,
    or `TerrainClip` with the tile values and sprites added. `TerrainCopies` carries it (cross-map copy stays).
  - `copyArea(const Rect&, SelectShape, tileIn, AreaParts)` builds it.
  - `pasteExact(tx, ty, const std::vector<TileAt>& extraCells)` places the tiles (`placeTileValues(..., keepDoodads)`),
    then doodads, sprites, units, in one undo step; `pasteTerrain` stays for Isometric.
  - `rotateTerrainClipboard` / `mirrorTerrainClipboard` also move sprites.
- `apps/editor/core/map_edit_commands.inc`: `copyMapSelection` (one path for every kind), `pasteMapCopy` (paste kind,
  no kind switch, no stale copy), `cutMapSelection`, `terrainMoveApply` / `moveSelectedTerrain` (Move uses the exact
  copy in every kind, or keeps Isometric's fitted move: owner's decision), `shareTerrainCopy`.
- `apps/editor/core/app_state.inc`, `documents.inc`, `views_tabs.inc`: `terrainPasteKind` (exact, isometric) next to
  `terrainPasting`; `copySpritesWithTerrain` and its setting (`app_settings.inc`).
- `apps/editor/core/map_input.inc`: paste press for the exact kind in Isometric (today only `tiles_edit.inc` has it);
  the kind key; `cursorTurnable` / `mapTurnOrMirror` (R and M switch to Isometric).
- `apps/editor/core/tiles_edit.inc`: `tilesMouseDown` paste calls `pasteExact`; symmetry with `tilesMirrored`.
- `apps/editor/core/map_scene.inc`: exact ghost in every kind; doodad overlays, sprites and units in both ghosts.
- `apps/editor/core/map_mod_mark.inc`: the kind's icon at the cursor.
- `apps/editor/core/views_toolstrip.inc`: `setTerrainKind` keeps the selection.
- `apps/editor/core/menu_model.inc`, `views_map_menu.inc`, `ids.inc`: Edit > Paste as isometric terrain
  (Ctrl+Shift+V); "Terrain copy includes sprites".
- `apps/editor/core/map_layers.inc`: sprites in the layer split; exact paste on a layer.
- `apps/editor/core/mirrored_copy.inc`: the mirrored version writes the area copy's tiles.
- `apps/editor/core/stamps.inc`: Save as custom terrain and the Brush stamp read the area copy's tiles.
- `docs/help/keyboard-shortcuts.md`, a new help page for copy and paste, and the release notes.

## 8. Spec changes

- TER-30: add "A change of terrain kind keeps the selection's tiles."
- TER-31 (rewrite): "Copy (Ctrl+C) in Terrain mode copies the selection's tiles as they are, its ISOM corners, and the
  doodads, sprites and units in it (each with its option in Edit). Paste (Ctrl+V) places the tiles as they are, then the
  objects, as one undo step. Paste as isometric terrain (Ctrl+Shift+V, or the kind key while pasting) places the ISOM
  corners with the edges fitted."
- New TER rule: "R and M on an exact copy with ISOM corners switch to the isometric paste and turn or mirror it. With no
  ISOM corners, the tiles move and their pictures stay."
- New TER rule: "The paste preview shows the tiles, doodads, sprites and units that a click places, and the cursor
  shows the paste kind."
- New TER rule: "An exact paste repeats at each symmetric place as the Tile Brush stamp does."
- TER-44: the exact paste keeps doodads under it and places the copied doodads after its tiles.
- OBJ-40 (Cut) and OBJ-56 (turn drops doodads): name the area copy.
- VIEW (keys): Ctrl+Shift+V and the kind key.
- `docs/spec/terrain.md` section 7: the new snapshot cases.

## 9. Tests

Unit tests (`tools/tests/editor_test.cpp`):

- `copyArea` + `pasteExact`: the pasted tiles equal the source tiles (MTXM and TILE), the ISOM does not change, one
  undo step, the doodads are whole (DD2 and overlay), units and sprites at the right offsets.
- Exact paste over protected tiles and over doodads.
- Isometric paste from the area copy equals today's `pasteTerrain` result.
- Cross-map copy of one tileset; refused for another tileset.

Snapshot cases (`tools/sdl_snapshots.py`, next to `map-terrain-paste` at line 682):

- `map-terrain-copy-exact`: Isometric kind, V, a drag over an edge with a doodad, Ctrl+C, Ctrl+V, move: the exact
  ghost with the doodad. Check: ghost tiles equal the source tiles.
- `map-terrain-copy-exact-placed`: the same and a click; check the map's tiles at the place equal the source, and
  Ctrl+Z restores.
- `map-terrain-paste-iso-key`: Ctrl+Shift+V (or the kind key): the isometric ghost and the green outline.
- `map-terrain-paste-turn-switch`: an exact copy, R: the kind is Isometric and the ghost is turned.
- `map-terrain-paste-objects-ghost`: units, a sprite and a doodad in the selection; the ghost shows all of them.
- `map-terrain-kind-keeps-selection`: select in Isometric, Ctrl+Alt+3 (Tile): the selection is still there.
- `map-terrain-paste-symmetry`: left-right mirror on, exact paste: both places.
- `map-terrain-paste-layer`: exact paste on a layer, then Move.
- Update `map-terrain-paste`, `map-terrain-paste-ghost`, `map-rect-copy-stamp`, `map-terrain-paste-other-map` and
  `map-terrain-turns` to the new defaults.

## 10. Smallest first version

1. Ctrl+C in Isometric also fills the tile clipboard (both copies from one selection). One "newest copy" flag fixes
   the stale paste.
2. Ctrl+V pastes the exact tiles in every kind (today's tile paste, also from the Isometric kind). Ctrl+Shift+V pastes
   the ISOM copy. R or M on the exact copy switches to the ISOM copy.
3. The exact paste places the copied doodads after the tiles (with `placeDoodad`), so doodads are whole.
4. A kind change keeps the selection.
5. The cursor shows the paste kind.

Left for later: sprites in the copy, units in the exact paste, symmetry for the exact paste, the ISOM-with-exact-tiles
option, one merged clipboard type.

## 11. Risks

- A default change: users who use the ISOM copy (Milestone, Rokkisa, the showcase video) must learn Ctrl+Shift+V or the
  kind key. The release notes and the video must say so.
- Exact tiles are "not from ISOM". A later isometric stroke over them makes them again (TER-39). Users may see their
  pasted cliffs change.
- An exact paste can put edges that do not fit the ground around it. This is what the users ask for, but it can make
  invalid-looking terrain.
- Doodads in an exact paste: `placeDoodad` may refuse a doodad that does not fit (`doodadFits`); the count must show.
- Units on unwalkable pasted tiles: correction moves or drops them (OBJ-38).
- Layers keep their own terrain and objects; sprites are not in the layer split today.
- More copied data means more memory for large selections (256 x 256 is small: about 260 KB of tiles).

## 12. Open questions (owner's decisions)

1. Default of Ctrl+V in the Isometric kind: exact (the #267 request) or isometric (today)?
2. The key for the paste kind while pasting: Tab, I, or only Ctrl+Shift+V?
3. Do R and M on an exact copy switch to isometric, or turn the tiles as today?
4. Does the exact paste repeat at symmetric places?
5. Does Ctrl+C in Terrain mode copy sprites (new option) and units by default?
6. Does Move (M tool) in Isometric keep its fitted move, or move the exact tiles?
7. Should the "Tile" kind be renamed in the strip (users call it Rectangle), or the help say the ScmDraft name?
8. Is the exact paste with ISOM corners at a matching offset (section 6.2) worth the work?
