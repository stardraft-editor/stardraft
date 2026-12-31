# Deliberate tradeoffs

The choices that give up one good thing to get another. Each entry says what we chose, what we gave up, why, and
when to look at it again. The entries have the prefix TRD. A change that goes against an entry is drift: change the
entry first, with the owner's decision, then the code.

## Architecture

- TRD-1: **SDL3 GPU, native only.** The map renderer uses the SDL3 GPU API (Direct3D 12, Metal, Vulkan),
  and the program is a native app on Windows, macOS and Linux. Gave up: a web version, and WebGPU, sokol or bgfx.
  Why: speed is a top priority, and SDL3 GPU is thin and modern. The renderer stays behind a small render model
  (terrain grid, sprite instances, overlays). A web version is out of scope with no date
  (the owner, 2026-12-30). Look again: only when the owner brings it back.
- TRD-2: **The program draws its own controls.** One control kit (`apps/kit/`, `kit_paint.inc`) draws every control
  on every platform, also the menus' content, cards and dialogs. Gave up: the system's native controls and their
  look. Why: one look and one behavior on three platforms, and controls that agree with their value (UX-1). Native
  parts stay where the platform needs them (the macOS menu bar, file dialogs).
- TRD-3: **One shared core, thin platform shells.** The editor logic (`apps/editor/core/`, `src/`) is portable; each
  platform adds only its shell (`shell_sdl*.inc`, `mac_*.mm`, `sdl_xdg.inc`). Gave up: platform-only features that
  the core cannot share.
- TRD-4: **Mods are built in; no plugin system.** Mod support (Cosmonarchy BW) is source code in this repository,
  compiled into the program. Gave up: plugin downloads, a plugin index and third-party binary plugins. Why: a stable
  plugin ABI is a large risk, unsigned downloaded libraries trip antivirus programs, and macOS and the web cannot
  load native plugins easily. The parked work is on branch `dev/plugin-system-ddbcc0`. Look again: when the owner
  brings it back.

## Data and formats

- TRD-5: **StarDraft's own files keep working from 1.0 on.** Projects, triggers, map data, mod data and settings made with
  1.0 open in every later version (formats.md, FMT-87 and FMT-99 to FMT-104). Gave up: free changes of the formats, and small
  readers. Why: people have work in these files. Until 1.0 is out the formats change with no migration, and files of alpha
  builds may stop working. Game formats (CHK, MPQ, .dat, TBL) are not in this entry: they always follow the game. Look
  again: at a 2.0 of the formats.
- TRD-6: **Rules from the game's data, not tables by hand.** Placement, terrain transitions, names and ranges come
  from the game's files or are learned from Blizzard maps and eudplib. Gave up: quick special cases. Why: mods
  replace the game's files, so hand-written rules are wrong for mods.
- TRD-7: **Show only what can be stored.** A text or value on the screen is stored in a file or comes from stored
  data and game data. Gave up: notes and helper texts that have no place in a file.
- TRD-8: **Deterministic, readable epScript.** The block triggers generate the same clean code each time. Gave up:
  output tricks that make smaller or faster code but are hard to read or not stable.

## Product

- TRD-10: **Classic maps stay free of EUDs.** A classic map keeps up to 3,400 units, save and load and replays; EUD
  maps break those and have 1,700 units. Gave up: one project type for all maps. Why: classic mappers are a full
  audience (STR-1).
- TRD-11: **A local block refuses what can desync.** The checker refuses actions in a Run local block that change
  what the game simulates or sends over the network; it does not only warn. Gave up: freedom for experts who know
  the risk. Why: a desync breaks the game for all players, and the cause is hard to find.
- TRD-12: **The simulation matches rules, not the engine.** The simulation (`tools/sim`) matches the game's rules and
  timings; it does not copy the reference engine's internal order (unit update order, target tie-breaks). Gave up:
  an exact replay of every game. Why: limit the reverse-engineered logic that ships. The remaining gaps are
  "approximation".
- TRD-13: **Collaborative editing shares the map, not its triggers.** Its entry points (Invite, Join session, the File
  menu items) show for all users (until December 2026 they showed only after the About window's easter egg). While a
  map is shared, Classic triggers, Dynamic triggers and the Triggers workspace are read-only for all, and each says why
  in one line (TRG-140). Gave up: trigger edits in a session. Why: triggers are not shared, and a trigger edit changes
  the map's strings, which go to all members whole; a trigger edit of one person could undo another person's location
  name. Look again: when a session shares triggers (one record for each trigger, as units).
- TRD-14: **Pop-outs, not inline edits, for values in sentences.** Gave up: one-click edits. Why: inline edits cause
  edits that the user did not want (UX-6).
- TRD-15: **Explore, do not read.** A surface gets easier with fewer and contextual controls, not with hint texts
  (UX-20). Gave up: explanatory labels. Why: users do not read; they explore and click.
- TRD-16: **Icons from one atlas.** All symbols come from `tools/icongen`. Gave up: system glyph fonts and quick
  hand-drawn icons. Why: glyph fonts are missing on macOS and Linux, and hand-drawn icons do not match.
- TRD-17: **Vanilla first for terrain tools.** Each terrain tool works on vanilla maps; a mod may add more. Gave up:
  mod-only tools.
- TRD-18: **Mod terrain gaps stay black.** Where a mod has no exact art for a terrain shape, the null tile stays.
  Gave up: approximate fills. Why: the black tiles show the mod team what they still have to draw.

## Releases

- TRD-20: **Releases only when the owner asks.** Scheduled feedback rounds release only with at least 5 changes of
  note. A daily alpha build is an opt-in track (Program options > General > Daily alpha builds). Gave up: a release
  for each fix. Why: fewer, larger releases are easier to test and to announce.
- TRD-21: **Quality as numbers.** Performance and consistency have KPI targets; a release meets them or names the
  accepted miss (`docs/dev/KPI.md`). Gave up: quick releases that skip the measurement.

## From the area specs

The area specs list the tradeoffs of each area in their section "Deliberate tradeoffs". The ones below have an effect
on more than one area.

- TRD-30: **StarEdit's terrain core, with a repair step.** The ISOM core (`third_party/IsomTerrain`) stays unedited and
  gives StarEdit's exact tiles; StarDraft's tools sit on top, and a repair step keeps the ISOM valid. Where the core
  would give a null tile, repair wins over exactness (terrain.md).
- TRD-31: **Tile tools do not change the ISOM.** Rectangle, Tile and Custom place tiles as they are, so tile control
  stays exact; a later isometric stroke may replace them (terrain.md).
- TRD-32: **Strict placement by default.** Units go only where they fit, as in StarEdit; Nearest and Anywhere are
  options. A move that does not fit is refused as a whole, not scattered (map-objects.md).
- TRD-33: **One undo step per edit, shared sections.** Each undo step shares the sections that did not change, so the
  history can be long (map-view.md).
- TRD-34: **Only the middle button moves the map.** The right button is for the menu and stop; Alt+wheel is the
  brush's key and never zooms (map-view.md).
- TRD-35: **A protected map is view only everywhere.** No save, export or copy, also in the CLI (map-objects.md,
  formats.md).
- TRD-36: **Safe saves and byte-for-byte round trips.** A map is written to a new file and then renamed over the old
  one; a scenario that was not edited writes back byte for byte, and unknown sections stay (formats.md).
- TRD-37: **`triggers.json` is the source.** The generated epScript is never read back; unknown blocks are kept, and a
  newer or invalid file is never saved over (triggers.md).
- TRD-38: **Imports make triggers and blocks, with epScript where no block is the same.** A project's classic
  triggers from EUD Editor 2 and 3 (and EUD Editor 2's section code, part by part) become the project's triggers: a
  block where the block's code is the same call, else an epScript block with the code that its old editor's build
  would write; the old order stays. The problems are reported (triggers.md).
- TRD-39: **A project's .dat edits are whole .dat files.** Build turns the differences into masked memory writes at map
  start, in address order, so the output is the same each time (data-editor.md).
- TRD-40: **Build uses StarDraft's own euddraft.** One folder for each version; other editors' copies are not used.
  `generated/` can always be made again and never holds user data; a linked script is never written to (projects.md).
- TRD-41: **The game's aiscript.bin stays byte for byte.** New AI code goes after it, within the game's limits
  (ai-scripts.md).
- TRD-42: **Mod detection is a guess; the user's choice is kept.** A map is detected as a mod map by tests that can be
  wrong; only the user's choice (Reopen as, a save) is remembered (mods.md).
- TRD-43: **Tests never touch the user.** A test run never takes the focus, never plays sound, and never reads or
  writes the user's settings, recent files or panes (services.md).
- TRD-44: **Reports carry no map and no name.** Crash reports and feedback never carry a map or a user name; the
  user's folder shows as "~" (services.md).
- TRD-45: **Releases from tested builds.** A release uses the build that CI already tested for that commit; a release
  that people have is never moved (services.md).
- TRD-46: **One shader source.** HLSL is the source; the other shader languages are generated, committed and checked
  in CI. Storage buffers are read as `ByteAddressBuffer` only, because some drivers fail with `StructuredBuffer`
  (rendering.md).
- TRD-47: **The preview shows the edits, not the first frame of the game.** View > Graphics > Edited graphics draws every unit with
  the project's .dat edits; a unit that keeps the old graphics in the game gets a marker. The marker is the cost: a user
  who misses it can think that the game shows the new graphics at the start (map-view.md).
