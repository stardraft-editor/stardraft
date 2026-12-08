# UI smells audit (2026-12-08)

A check of StarDraft's UI against the "LLM UI Smells" list (a public checklist of signs of generated UI): Motivation,
eyebrows, fake telemetry, context leakage, generic palettes, cards in cards, icon decoration, performative copy and the
"tasteful AI" over-correction. The check read all English UI strings (the keys of `apps/editor/res/lang/*.tsv`, 4297
texts) and looked at the snapshots of all cases of `tools/sdl_snapshots.py` that run with the game data and a map (459
cases). The project cases (`project-*`, they need `--project`) did not run; `untitled-project` and the `data-*` cases
show the project pages.

Severity: **high** (seen often, or it tells the user something that is not about their task), **medium** (seen in a
usual task), **low** (seen seldom, or polish). The case is the snapshot case that shows the place.

## Fixed

| # | Smell | Where | Case | Severity | Change |
|---|---|---|---|---|---|
| 1 | Leakage | The loading view of each map open, new map and new project (`core/views_loading.inc`, `documents.inc`, `cmbw.inc`, `project_page.inc`, `sdl_new_page.inc`) | `map-ws-map` (the loading steps in its output), `newpage-create` | high | The steps named file formats and chunk names: "Extracting scenario.chk from the MPQ…", "Parsing CHK sections…", "Loading tileset (CV5, VX4, VR4) and terrain (MTXM, ISOM, UNIT, DD2)…", "Creating MTXM and ISOM…", "Creating tab and minimap…". Now: "Opening the map file…", "Reading the map…", "Loading the units and sprites…", "Loading the terrain…", "Making the terrain…", "Copying the terrain…", "Showing the map…", "Loading the game data…". |
| 2 | Fake telemetry | The Log's bar (the status line above the status bar) after each start | `start`, `map-ws-map`, all cases | high | "Graphics: Direct3D 12, NVIDIA GeForce RTX 3070 Ti" stayed on the bar until the first message: a hardware fact, not news for the user. The line goes only into the open Log now (for reports); Program options > General shows the driver as before. SHL-118 says so now. |
| 3 | Leakage, decoration | The Data pictures (unit direction, size, attack angle, offsets, selection circle, the image player and its timeline) | `data-images`, `data-units` | medium | A violet "* Needs verification" (a fixed color, not a theme token) on each picture, with tooltips about OpenBW: the developer's open checks, on each entry. Removed. The open checks are now V1 to V7 in `docs/dev/in-game-checks.md`. |
| 4 | Icon decoration | The Triggers workspace (EUD project): the tree's row labels and the trigger's cost line; the block docs' pitfalls | (project cases) | medium | Symbol characters of the font as icons (U+26A0, U+23F1), against PATTERNS.md "A symbol is an icon, never a font". The tree says "(2 errors)" and "(slow)" in words (translated, as "(off)" now is too); the cost line and the pitfalls have the atlas Warning icon. TRG-91 changed with it. |
| 5 | Leakage | Generate map page: Unpin all's tooltip and the check's warning | `map-genpage`, `genpage-pin` | medium | "widgets" (the code's word) is now "bases, ramps and chokes" ("that you moved or set" for Unpin all, TER-93). |
| 6 | Telemetry | Generate map page under the seed row | `map-genpage` | low | A faint "Nothing is pinned" showed always, as the state of a feature that is not in use. The row stays empty until a pin; then Unpin all (N) shows there. The row keeps its height, so Advanced does not move. |
| 7 | Leakage | Triggers (EUD project): status and Log when the triggers file is from a newer version | - | medium | "triggers.json is from a newer version" is now "a newer version of StarDraft saved them". |
| 8 | Leakage | Map strings: the status when the strings get larger than STR | - | low | "the map keeps them in STRx" is now the result: "only StarCraft: Remastered can open the map". |
| 9 | Performative copy | About | `dialog-about` | low | The subtitle "A map creation tool for EUD-powered maps for StarCraft: Remastered" is now "Edit StarCraft maps and EUD projects" (the text that already describes the program elsewhere). The line "StarDraft 2 aims to be its spiritual successor." is removed; the thanks to Camelot Systems stay. |
| 10 | Telemetry | Program options > Plugins | `dialog-options` (Plugins tab) | low | The permanent line "Early feature preview: report the issues that you find" is removed: the Report feedback button is on each page. |
| 11 | Leakage | Assets: Add music's tooltip | `assets-media-lists` | low | "Build makes Ogg Vorbis parts of 2.28 seconds." removed; the tooltip says which files and where they go. |

All changed texts have their translations in the 7 tables.

Kept after the review: the read-only tooltip "The address of this value in the game memory is not known" looked like the developer's state, but DAT-36 asks each read-only tooltip to say why, and this is the reason.

## Proposed (not changed)

- **The start page's "Coming later" cards** (`start`, medium; SHL-65). Campaign project and Mod project are gray
  cards with a "Coming later" chip: a badge for a perpetual state and the roadmap on the first screen. Proposal: show
  only the cards that work (Classic map, EUD project; Cosmonarchy map when the mod is set up), centered in the same
  column, and keep the roadmap on the website. Not changed: SHL-65 asks for these cards, so it is a product decision.
- **Dynamic triggers** (`map-dyntrig`, `map-dyntrig-repeat`; another session changes these files, so only listed):
  - Leakage: "Add LangUMS code", the "LangUMS text" tab, "Import a .l file…", "a // line in the LangUMS text",
    "not a word of LangUMS": the compiler's name where "Code" or "Text" is the user's word (keep it only where the user
    imports a LangUMS file). The generated text starts with "// Dynamic triggers: StarDraft makes this text from the
    blocks (stardraft\dyn…)": the program talks about itself and a file name. "The blocks file could not be read.
    StarDraft does not save over it" (the file, not the triggers). "A block of a newer StarDraft (kept as it is)".
    The status "…, N of them for the program runner".
  - Cards in cards: each action is a bordered box, in a bordered Repeat box, and the empty "Add an action" and "Add a
    condition" rows are bordered boxes too. Classic triggers shows the same add rows as a plus and a text with no
    box (`map-ws-classictriggers`). Proposal: the add rows as in Classic triggers; a box only for the selected row.
  - Telemetry: "On save: 1 trigger" in the header shows always; it can show only when the count is not what the user
    expects (0, or a warning).
- **Join Discord** (`start`): the only filled button of the start page is in Discord's violet. The code says why (new
  users must see it), so it is a decision, not a smell; if the start page gets the first task more weight, it can be a
  quiet link as the website and Report feedback are.
- **Stale translation rows**: about 20 rows in the .tsv files have no text in the code now ("Hello from StarDraft 2",
  "View ▾", "If ▾", the old Cosmonarchy plugin texts). ui_lang_gen.py could report a key that no source has.

## Passed

- **Marketing words**: none of elevate, supercharge, unleash, seamless, powerful, easy, smart, simply in any string.
- **Eyebrows**: no monospace or uppercase labels over headings. The mono face is used for numbers in tables and code.
- **Palette**: the theme tokens are neutral grays with one blue accent; no gradients, glows or blur in the UI. The
  game's own colors (player colors, the text color codes) are data, not decoration.
- **Motivated motion**: no pulsing or always-moving UI. The animations are the game's (units, the image player),
  the About logo's pop on a click, Immersive mode (an opt-in mode), and the blinking frame of the selected slot in the
  terrain rules editor (it shows where the arrow keys go).
- **Badges**: the status bar shows the selection, the zoom and the counts; the tab counts in Data are real sizes;
  "EUD project · not built yet" is real state. The FPS and memory show only with the opt-in diagnostics.
- **Icons**: from the UiIcon atlas everywhere else; no emoji. "→ loops" under the image timeline and "Label → type"
  in the pickers are punctuation (PATTERNS.md).
- **Empty states**: "None", or one line that says how to add the first item.
- **Disabled buttons**: none has an instruction as its label; a gray command's tooltip says why.
- **Hints that repeat their control**: none found; tooltips add the shortcut or the effect.
- **Errors that name a file**: they name a file that the user can find or fix (units.dat with Program options,
  mpq\arr\units.datex, epTrace.exe, media.json).
- **Cards**: the start page cards, the Overlays card and the floating cards follow PATTERNS.md; pages use section
  headings with a line, not boxes.

