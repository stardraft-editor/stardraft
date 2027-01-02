# Developing StarDraft

How the code is laid out, how to run and test it, what is generated, and the rules the code and the program's
texts follow.

## The code

| Folder | What is in it |
|---|---|
| `include/stardraft/`, `src/` | The library, without a window or a GPU: map files (`chk`, `map_file`: scenario.chk and the .scm/.scx archive), game data from the install (`game_data`: CASC), tilesets and ISOM terrain, units, sprites and iscript (`sprites`), doodads, locations, strings, the editor document with undo (`editor`), a classic map's unit, upgrade and tech settings (`classic_settings`) and triggers (`classic_triggers`), .dat editing (`dat_edit`, `dat_extras`), EUD projects and euddraft (`eud_project`, `euddraft`), triggers and their epScript (`triggers`), keys and mouse (`msqc`), briefings, portraits. |
| `src/render/`, `shaders/` | The map view's renderer: SDL3 GPU (Direct3D 12 on Windows, Vulkan on Linux, Metal on macOS). HLSL, compiled to DXIL by `dxc` at build time; the SPIR-V and MSL in `shaders/gen/` are generated (see below). |
| `apps/editor/` | The editor. `main_sdl.cpp` is the program (SDL3 on Windows, macOS and Linux); `shell_sdl.inc` and `shell_sdl_win.inc` (its Windows parts: the crash handler, the file types, the files built into the program) are the host's side of `shell.h`; the `sdl_*.inc` files are the windows, the panes and the dialogs. `core/` is the portable core (`core/core.inc`: the commands, the map's tools and every view, drawn on the Canvas of `apps/common/canvas.h`); `core/core_check.cpp` (target `editor_core_check`) compiles it with no Win32 headers. |
| `src/data/` | Generated tables (see below). Do not edit them by hand. |
| `tools/` | Tools (each a CMake target) and the UI text lint. `tools/tests/`: the test programs; `tools/probes/`: one-off programs from finding out how the game works; `tools/plugins/<plugin>/`: a plugin's scripts, probes and tests (`cmbw`: docs/dev/cmbw-update.md). |
| `docs/` | `dev/`: this guide, the principles, the control kit. `project/`: the roadmap, how feedback is used. `user/`: the changelog. `help/`: the help pages (see "Help pages" below). |

The library knows nothing about Windows; in the editor, only `shell_sdl_win.inc` and `apps/common`'s `*_win32.cpp`
files are Windows-only. Keep it that way.

## Build and run

You need Windows, Visual Studio 2022, CMake 3.20 or newer, and the Windows SDK (for `dxc`, the shader compiler).

    cmake -S . -B build
    cmake --build build --config Release --target stardraft_editor

The target `stardraft_editor` is `StarDraft 2.exe` (`stardraft` on Linux and macOS): the SDL program (`apps/editor/main_sdl.cpp` and its `sdl_*.inc`
files, which draw the portable views in `apps/editor/core`), the same program as on macOS and Linux. Its fonts and
icons are in the program file, so `StarDraft 2.exe` runs alone (a release is that one file); the `res` and `fonts`
folders that the build puts next to it come first when they are there.

To build while you use StarDraft (Windows locks a running .exe), give the build its own name and start the newest
build with `StarDraft-latest.exe` in the repository's root (built with the editor), which runs a copy of it; pin it to
Start or the taskbar. It also makes project.stardraft files open with it:

    cmake -S . -B build -DSTARDRAFT_EXE_NAME=stardraft-testing
    cmake --build build --config Release --target stardraft_editor
    StarDraft-latest.exe [map or project]

The window title shows when the build was made.

**The StarDraft Dev Launcher (Windows), the quick way:** double-click `StarDraft-dev-launcher.cmd` in the repository's root. The first time it sets up the build and makes
`StarDraft-dev-launcher.exe` (pin that one); then it starts it. It takes the newest commits of master (with a merge when the checkout has commits of its own), makes a
quick build of the editor when a source changed (`stardraft_quick`: the editor's own code is not optimized and is compiled in parts, see "CI"; the map library and the
renderer are; about half a minute instead of a minute and a half), and starts a copy of the newest build. A window shows what it
does until StarDraft is there, with a log of the Git commands, the new commits and the build. The bar follows Git's percentages, then the time of the last build. It asks when the checkout is on another branch, when the merge has a conflict, or is stopped by staged files or by
changes in a file that it needs (nothing is merged then), and when the build fails.
These questions have the button "Discard local changes": the checkout becomes `master` as it is on GitHub. It is never done without a click. Changed
and new files go into a stash (`git stash pop` gets them back), and commits that only this checkout has go into a branch `before-discard-<time>`.
"Start last build" starts the newest build as it is; a build that runs goes on. Measure speed (KPIs) and test with `stardraft_editor`, not
with the quick build. Neither is in a release. After a change of the launcher itself (`apps/latest`), delete `StarDraft-dev-launcher.exe`.

**On macOS:** double-click `StarDraft-dev-launcher.command` (it runs in Terminal). The same steps and questions (type `discard` to discard local changes), but it is a
script: it builds `stardraft_editor` (there is no quick build), and starts `build/stardraft.app` next to a StarDraft that is open.

The first build takes long: CMake fetches SDL3, StormLib, CascLib, stb, zstd, libvpx, libwebp, libogg, libvorbis, dr_libs and Dear ImGui, and the fonts.

### Snapshots

A snapshot draws one frame without a window and writes it as a PNG; a snapshot run asks nothing, sends nothing and
changes no settings:

    set SDL_VIDEODRIVER=offscreen
    "build\Release\StarDraft 2.exe" [map] --snapshot out.png
    "build\Release\StarDraft 2.exe" [map] --workspace triggers --snapshot out.png
    "build\Release\StarDraft 2.exe" [map] --dialog options --size 720x820 --snapshot out.png

The comments on the options in `main()` of `main_sdl.cpp` (`--workspace`, `--dialog`, `--data`, ...) say what a
snapshot can show. `tools/sdl_snapshots.py` takes one snapshot of each workspace and dialog and checks each one
(`--help` tells how; `--install`, `--map` and `--project` add the cases that need them):

    python -I tools/sdl_snapshots.py --exe "build\Release\StarDraft 2.exe" --out snapshots

`--jobs <n>` runs n cases at the same time (each case has its own files; the shared input files are written once,
before the runs). With all the data, the 215 cases take about 3.5 minutes one at a time and 1.2 minutes with `--jobs 3`;
use at most `--jobs 3` on a computer with 8 GB of free memory.

GitHub builds `StarDraft 2.exe` on each push (the job windows), runs `sdl_snapshots.py` on it, takes a snapshot of it
alone in a folder (as a release has it), and keeps the snapshots (with no game data: no map) and the program with the
run. GitHub's Windows machines have no GPU: there Direct3D 12 draws on the CPU (WARP).

### Linux and macOS

The library, the tools and the tests also build on Linux (GCC or Clang) and macOS (Xcode's Clang); GitHub builds
them on each push. The SDL program builds there as `stardraft` (target `stardraft_editor`). The renderer and its tests use Vulkan on Linux and Metal on macOS.
On Linux, SDL needs the X11 or Wayland headers (SDL's `docs/README-linux.md`), or `-DSDL_UNIX_CONSOLE_BUILD=ON`
for the tools only; `-DSTARDRAFT_RENDERER=OFF` builds without SDL.

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build

To run the SDL program and take its snapshots (the same options as on Windows):

    build/stardraft [map]                                        # Linux
    open build/stardraft.app --args [map]                        # macOS
    python3 -I tools/sdl_snapshots.py --exe build/stardraft --out snapshots
    python3 -I tools/sdl_snapshots.py --exe build/stardraft.app/Contents/MacOS/stardraft --out snapshots   # macOS

The `res` and `fonts` folders next to `stardraft` (on macOS, in the app) must stay with it.

The renderer's tools render offscreen; with no display, set `SDL_VIDEODRIVER=offscreen`. On Windows, the renderer
tries Direct3D 12 on the video card, then Vulkan, then Direct3D 12 on WARP (the software device of Windows; SDL is
changed for it in `cmake/patch_sdl.cmake`). `STARDRAFT_GPU_DRIVER` (an environment variable) set to `direct3d12`,
`vulkan` or `warp` makes it use only that one.

What does not work there:

- euddraft has no Linux arm64 build, and its macOS build compiles `.eps` scripts only on an arm64 Mac. On Linux,
  installing euddraft needs `unzip` and `curl`.
- epTrace is a Windows program: `eptrace::exe()` is always empty on other systems.
- CascLib needs the install's file names in their exact case on a case-sensitive file system (`Data/data`, ...).

StarDraft needs StarCraft: Remastered or StarCraft 1.16.1 (its MPQs: SD art only); it reads the game's files from the install. It finds the usual install
folder, or asks for it; Options > Program options > StarCraft folder changes it. EUD projects download euddraft on their first build.

### The macOS app: the disk image, signing and notarizing

The macOS download is `StarDraft-<version>-macos-arm64.dmg` (Apple silicon): `StarDraft.app` in a disk image with a
background and a link to Applications. The `macos` job of CI makes it on each push (`tools/ci/mac_dist.sh`, an
artifact of the run). For a tag `v<version>`, the job `macos-release` attaches it to the release that the `windows` job
made, but only when the repository variable `RELEASE_MAC` is `on` (default: off; a release has only the Windows build
for now). To make it on a Mac:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
    cmake --build build
    bash tools/ci/mac_dist.sh build/stardraft.app StarDraft.dmg

What is in the app for the system:

- Info.plist (`apps/editor/Info.plist.in`) exports the types of `.scm` and `.scx` maps
  (`io.github.stardraft-editor.map-scm`, `-scx`). StarDraft is their owner, so Finder opens them with it. Their icons
  are made by the system from the app's icon and the extension. The type's name ("StarCraft map") is translated in
  `<language>.lproj/InfoPlist.strings`, which CMake makes from the line `StarCraft map` of `res/lang/*.tsv`.
- Two Quick Look extensions in `Contents/PlugIns` (`apps/quicklook`, built by CMake): `StarDraftThumbnail.appex` is a
  map's icon in Finder, `StarDraftPreview.appex` is the space bar's preview (the picture, the name, the size, the
  description). Both draw the map with `map_preview.cpp` (the minimap's colors, no GPU). An extension is in a sandbox
  and cannot read the game data: when a map opens, the editor writes its tileset's colors to
  `~/Library/Application Support/StarDraft/quicklook/tile-colors-<era>.bin`, which the extensions can read
  (`quicklook.entitlements`). Before that, a map is drawn in the tileset's base color.
- Spotlight: when a map opens, the editor adds its name, its description and its picture to Spotlight (CoreSpotlight,
  `mac_dist.mm`). A Spotlight result opens the map in StarDraft.

Test runs: `--check bundle` prints the app's types, extensions and signatures, `--check spotlight` makes the open map's
Spotlight entry and removes it, `--check preview:<folder>` draws the open map's Quick Look picture (on every system).
`tools/sdl_snapshots.py` runs them (`check-bundle`, `map-check-spotlight`, `map-check-preview`); `map_preview_test`
tests the picture with no game data.

**Signing.** The app and its extensions get the hardened runtime and their entitlements
(`apps/editor/stardraft.entitlements`: the network for updates and feedback, the files that the user picks;
`apps/quicklook/quicklook.entitlements`: the sandbox, the map that Quick Look gives, the tile colors' folder). Metal
(the GPU) needs no entitlement. The app itself is not in a sandbox: it reads the StarCraft install and runs euddraft.
`mac_dist.sh` signs each extension first, then the app, then the disk image. These repository secrets (Settings >
Secrets and variables > Actions) give it the Developer ID:

| Secret | What it is |
|---|---|
| `APPLE_CERT_P12` | The "Developer ID Application" certificate with its private key, exported from Keychain Access as a `.p12` file, in base64 (`base64 -i cert.p12 \| pbcopy`). |
| `APPLE_CERT_PASSWORD` | The password of that `.p12` file. |
| `APPLE_ID` | The Apple ID (an e-mail address) of the developer account, for `notarytool`. |
| `APPLE_TEAM_ID` | The team ID of the account (10 characters: developer.apple.com > Account > Membership). |
| `APPLE_APP_PASSWORD` | An app-specific password of that Apple ID (account.apple.com > Sign-In and Security > App-Specific Passwords). |

All five need an Apple Developer Program membership (paid, each year). With the first two, the app and the disk image
are signed with the Developer ID and a timestamp; with all five, Apple notarizes the disk image (`xcrun notarytool
submit --wait`, a few minutes) and its ticket is stapled (`xcrun stapler staple`), so macOS opens the app with no
warning, also with no network. Without the secrets (a fork, a pull request, or no account yet), the app is signed ad
hoc and the log says "Signing skipped". macOS then shows a warning the first time: the user right-clicks the app and
selects Open, or allows it in System Settings > Privacy & Security.

## Tests

Most tests need the StarCraft install, so GitHub does not run them (it runs `trigger_test` without a map and
`render_smoke_test`). In the commands, `<install>` is the folder with
`.build.info` (usually `C:\Program Files (x86)\Starcraft Remastered\StarCraft`) and maps come from its `Maps` folder.
Give each test a new, empty scratch folder.

| Test | Command | What it checks |
|---|---|---|
| `sdl_snapshots.py` | `python -I tools/sdl_snapshots.py --exe <StarDraft 2.exe> --out <dir> --install <install> --map <map> [--project <project>] [--jobs 3]` | The real program, with no window: each workspace, mode and dialog, and the cases that drive it with the mouse and the keys (place, select, paste, undo, save, the Data form, the triggers) and check what its output says. Use `(2)Bottleneck.scm`. See "Snapshots" above. Before a push to master: `--install <install> --compare --jobs 4` uses the repository's own map and project and says only what fails now and did not before (about 5 minutes). CI runs `--no-game-files`. |
| `trigger_test` | `trigger_test <dir> <install> <map.scx> [--update-lock]` (a Brood War map, e.g. `Maps\BroodWar\(2)Binary Burghs.scx`) | The block library, the checker, the generated epScript, and that euddraft builds a map with it. Linked .eps files (R5): saved relative, built with what they import, a missing one stops Build, an error names the file and line. |
| `unit_looks_test` | `unit_looks_test [<install>]`, `unit_looks_test eps <file.eps>` | Units that show any frame in any color (`trigger_looks.h`): the recipes and the generated code. With an install: each row of `src/data/unit_looks.inc`, run on iscript.bin. `eps` writes the plugin of the check in the game (in-game-checks.md, "Unit looks"). |
| `dat_test` | `dat_test <install> <map.scx> <dir>` | .dat editing, strings, requirements, buttons, unit display; euddraft builds a map with them. New graphics for preplaced units (R8): the plan, the code that makes the units, and the built map without them. |
| `game_mod_test` | `game_mod_test <dir> [<install>]` | A StarCraft: Remastered mod's folder: each value of each .dat changed, saved and read back; the files that stay; the export. No game files needed; with `<install>`, also with the game's own .dat files. |
| `mod_languages_test` | `mod_languages_test <new folder>` | The files of a mod that count in each language, and changes for one language and for all: lists of texts, story texts and maps. No game files needed. |
| `mod_changes_test` | `mod_changes_test <new folder> [<StarCraft folder>]` | What a mod changes, and what a map uses of the data. With a StarCraft folder: the units of each mission of the game. |
| `collab_test` | `node tools/collab-relay/relay.mjs --port 18787`, then `collab_test <install> http://localhost:18787` (a new relay for each run: it takes 3 rooms for an address) | Collaborative editing through a real relay: joining, edits both ways, roles, undo, links, handover, the object limits, the welcome in compressed parts (a map of more than 1 MB), keep-alive pings and programs of another protocol. `collab_test crowd <install> <relay> [<lag>]`: a host and three editors change the map at the same moment, and each one's work must stay. `collab_test stress <install> <relay> <members> <seconds> [<map size>] [<seed>] [<units>] [<drops>] [<lag>]` edits at random and checks that all maps are the same (`drops`: a connection is lost every so many seconds; `lag`: the network's delay in ms). |
| `websocket_test` | `websocket_test [<relay address>]` or `websocket_test --open <wss URL>` | The WebSocket client: the protocol's parts with no network; with a relay, this system's client through it (a ping, a room, messages of each frame length). CI's Linux job runs it through `relay.mjs` (the Linux client, `websocket_posix.cpp`). |
| `editor_test` | `editor_test <install> <map> <dir> [sounds\|dynamic]` | The editor document: placement, selection, copy and paste, undo, save and reopen. |
| `map_history_test` | `map_history_test <install> <dir> [edits [round]]` | The map's history: random edits with each map tool, back to each entry and forward byte for byte, undo and redo between, save and open, a map that another program changed, export; the same map seed gives the same edits. |
| `import_test` | `import_test <install> <map.scx> <dir> [samples folder]` | File > Import a project: the .NET BinaryFormatter reader on streams it writes (also cut and damaged ones), then imports of an EUD Editor 3 project that it writes (each part, the script folders, macros from a build folder), an EUD Editor 2 project and a euddraft project. With a samples folder (real .e3s and .e2s files, not in the repository), each one scans and imports. |
| `import_ee2_test` | `import_ee2_test [<install> <samples folder> [<out folder>]]` | Without arguments, no game data: EUD Editor 2's trigger editor trees (written by the test) to TriggerEditor.eps, line by line, and damaged trees. With a samples folder: each .e2s makes code (its problems printed; the out folder gets each .eps). |
| `media_test` | `media_test <dir> [<install> <map.scx>]` | A WebP picture read (`stardraft/webp_image.h`). The project's music tracks and dot images (`stardraft/media.h`): the lists saved and loaded, a WAV decoded, encoded to Ogg Vorbis and cut into parts of 2.28 seconds, the dot colors, the generated modules, the blocks' code and checks. With the game: euddraft builds a project with tracks, a dot image and the blocks, also with EUD Editor 3's BGMPlayer and dotTool. |
| `import_ee3_classic_test` | `import_ee3_classic_test` | Without game data: EUD Editor 3's classic triggers (BinaryFormatter graphs written by the test) to epScript, the whole text and the problems, with and without the map's forces. |
| `import_ee3_blocks_test` | `import_ee3_blocks_test` | Without game data: EUD Editor 3's block scripts (graphs written by the test) to epScript: each block kind, values, EUD Editor 3's own faults as problems, shared and cyclic graphs. |
| `tools_test` | `tools_test <install> <badlands map> <dir>` | The terrain, doodad and unit tools. |
| `dynamic_blocks_test` | `dynamic_blocks_test` | Dynamic triggers' blocks: JSON and back, the LangUMS text, the build on a map made in the test, the issues on their blocks. No game data. |
| `dynamic_triggers_test` | `dynamic_triggers_test [data dir]` | Dynamic triggers: LangUMS's 32 test programs (`tools/tests/data/langums`) compile against a map made in the test, with LangUMS's IR (`*.ir`); the same bytes twice; a compile again replaces the last output; the classic triggers before it stay; no switch or death counter of the map's triggers; direct handlers, ranges, the examples, errors with lines. No game data. |
| `classic_trigger_test` | `classic_trigger_test <install> <maps folder>... [--survey]`; `classic_trigger_test <install> --migrate <map> <dir>` | Classic triggers (L.2): every map's TRIG and MBRF read and write back byte-identical; the block kind table (one row per kind) and the turned-off flag (bit 8) read and write back; `--survey`: the flags of each condition and action type. `--migrate` (L.4): the map made a project and built by euddraft. |
| `briefing_test` | `briefing_test <install> [campaign folder]` | Briefings read and write back the same (campaign maps). |
| `portrait_test`, `hd_test`, `new_map_test` | `<install> ...` (see the usage line in each) | Portrait videos, HD graphics, new maps. |
| `paint_stress` | | Terrain correction: no cliff-stack breaks. |
| `terrain_sim` | `python tools/terrain_sim.py --exe <terrain_sim> --mod <Cosmonarchy install> [--game <install>] [--seconds 60]`, or `terrain_sim <install> --game\|--mod pairs\|random\|cases\|old\|show ...` | The terrain fitting against the tileset's own rules: each terrain painted onto each other one, random edits, and the cases in `tools/tests/data/terrain_sim_cases.txt`. Each edit must leave valid terrain, keep what was painted, stay near, be the same in all copies of a symmetry, undo exactly and open again the same. A failure is a short line that `cases` and `show` (pictures) run again. |
| `terrain_check` | `terrain_check <install> <maps folder>...` | Without the GPU: the HD, HD2 and Carbot tiles of each tileset against the SD megatiles; each map's MTXM tiles resolve; each map sprite (THG2) has graphics and the frame and images the game starts it with. |
| `commands_test` | `commands_test` | Without game data: the command table (shortcuts, run by id, enabled, checked, menus), the key texts and the keymap (two-key shortcuts, the user's changes, conflicts, fixed keys). |
| `help_test` | `help_test` | Without game data: the help pages built into the program (`stardraft/help.h`), their links, the place of each .dat field (F1), the search, and the converted values of the Data form (`stardraft/dat_units.h`). |
| `sim_test` | `sim_test [<install>]` (build with `-DSTARDRAFT_RENDERER=OFF` if you have no SDL) | The simulation (`tools/sim`, see `SIMULATION.md`): mining and three fights on `(2)Bottleneck.scm`, beside the reference results. |
| `mining_workbench_test` | `mining_workbench_test <install> <map> [--finite-only]` | The mining adapter: all races, finite state/income/image fingerprints, delivered per-field income totals, continuous runs, independent searches and ghost identity. |
| `platform_test` | `platform_test <dir>` | Without game data or network: `apps/common`'s self-update parts (unpacking, replacing a program file) and the crash report's title. |
| `formats_test` | `formats_test <new folder>`; `formats_test --write <folder>` | Without game data: StarDraft's own files (formats.md, FMT-87). The samples of each release in `tools/tests/data/formats` open with all that they have, the program writes the newest ones byte for byte, and a file of a newer version is not written over. `--write`: the samples of this version (FMT-104 says when). |
| `settings_test` | `settings_test <dir>` | Without game data: the settings file (each kind of value written and read again). |
| `render_smoke_test` | `render_smoke_test [out.png]` | Without game data: the renderer's device and pipelines (each shader in the GPU API's format), and rectangles, lines and text in an offscreen frame. GitHub runs it on Linux (Vulkan on lavapipe). |
| `terrain_render_test` | `terrain_render_test <install> [<maps folder>...]` | The map view's renderer, offscreen: no tile grid when zoomed out (mipmaps), every megatile in the HD, HD2 and Carbot atlases, and each map in SD at 100% the same as `render_map`. |
| `unit_test` | `unit_test <install> <maps folder>` | Each map's UNIT section writes back byte-identical (it fails only on this); a survey of the default flags against the maps, of the resource amounts and of `checkPlacement` on the maps' own units. |
| `creep_test` | `creep_test` | Without game data: the creep rules (`src/creep.cpp`) on synthetic maps: the start shapes of the creep makers, a Spawning Pool's footprint, unbuildable tiles, makers that overlap, the edge frames and the variants. |
| `gen_test` | `gen_test <install> <dir> [era]` | The terrain generator for each tileset: valid ISOM, the same map from the same seed, exact symmetry, the terrain shares, the speed. Writes the generated maps (.chk and .png). |
| `shadow_test` | `shadow_test <install> <out prefix>` | The renderer, offscreen: a few units with and without their shadows (`<prefix>_plain.png`, `<prefix>_shadows.png`; look at them). It fails only when the renderer does not start. |

Known failures (they come from before 0.5 and are on the list to fix): `editor_test` fails checks that depend on the
map (on Terran01: 2 about pasting; more on other maps); `tools_test` fails "2.1 sprayed doodads fit" and "2.3 every sprayed unit passes
checkPlacement". `gen_test` fails "every terrain with a default share of 0.5% or more appears" on Installation
(Substructure Plating and Substructure Panels do not appear).

Run the tests that a change needs; the whole set when the owner asks for it.

### Help pages

The help pages are HTML files in `website/help/`, one page per topic (`website/` is what https://stardraft.app serves;
the help is at https://stardraft.app/help/). `index.html` links to each page, in the order of the help window's list.

- **The format.** A page is only the body of an HTML page (no `<html>`, `<head>` or `<body>`). It starts with its title,
  `<h1 id="...">`. Each `<h1>`, `<h2>` and `<h3>` has an `id`: the heading's text in lower case with a "-" for each run
  of other characters ("Rank/sublabel": `id="rank-sublabel"`). Links between pages are `page.html#id` (`#id` on the
  same page). The help window shows `<p>`, `<ul>`/`<ol>` with `<li>`, `<table>` with `<tr>`, `<th>` and `<td>`,
  `<pre><code>`, `<blockquote>`, `<hr>`, and in a line `<code>`, `<strong>`, `<em>` and `<a>`; escape `<`, `>` and `&`
  in text (`&lt;`, `&gt;`, `&amp;`). The side bar (web and help window) shows the `<h2>` and `<h3>` headings as a tree
  that opens and closes; `<h2 class="sub">` is a group under the `<h2>` before it (units.dat: Fields > topic > field).
- **The rules.** Each page other than the index has a heading "Sources and credits" (`id="sources-and-credits"`) at
  the end, with the sources of the page. Each field of the .dat files has a heading on its page,
  `<dat>-dat.html`, with the id that F1 opens (the field's name as an id, for example `id="hit-points"`). Write the
  pages in the program's own words (ASD-STE100, as the UI texts).
- **Translations:** `website/help/lang/<page>.tsv` has a line for each text of the page: English, then ko, es, ru, zh, fr,
  pt and de. When you change an English text on a page, change it in its line too (else that text shows in English in the
  other languages) and correct the translations. `python -I tools/help_build.py --todo <page>` lists the texts with no line.
- **Check:** `python -I tools/help_build.py --check`. It stops on a link to a page or a place that is not there, a
  page that the index does not link to, a page without "Sources and credits" and a .dat field without its heading.
  The build runs it to put the pages into the program (`generated/help_pages.cpp`: Help > Documentation and F1 work
  offline), so a broken link stops the build; GitHub runs it before the build too.
- **Preview:** `python -I tools/help_build.py --site <new temp folder>`, then open `<folder>/index.html` (the web pages,
  with the list of pages and the search). The whole site: `python -I website/build.py --out <dir>` and then
  `python -I tools/help_build.py --site <dir>/help`.
- **Publish:** `.github/workflows/website.yml` publishes the site and the help after a push to master.
- **Old Markdown pages.** The pages were Markdown (`docs/help/<page>.md`) before. If you have changes to an old
  `.md` page (not committed, or not pushed), make it HTML with one command:
  `python -I tools/help_build.py --convert docs/help/<page>.md` (more than one file is OK). It writes
  `website/help/<page>.html` (the same HTML that the build made from it) and removes the `.md`. After a pull:
  - a leftover `docs/help/<page>.md` (yours, not in git): run the command;
  - a modify/delete conflict on `docs/help/<page>.md` (you changed a page that is now HTML; also after
    `git pull --rebase` of commits that are not pushed): your file stays in the working folder. Run the command, then
    `git add website/help/<page>.html`, `git rm docs/help/<page>.md` and continue the merge or rebase.
  The command replaces the page's `.html` with your page: check with `git diff website/help/<page>.html` that changes
  of others to the page stay. Until it is converted, a leftover `.md` page still builds (with a note from `--check`); a page that is both `.md`
  and `.html` stops the check (run the command, or remove the `.md`).

A .dat field whose raw value is in a unit that is difficult to read gets its converted value in `src/dat_units.cpp`
(the Data form shows it after the value), and its page says the same.

### UI text

Each text that a user sees (menu, button, label, tooltip, status text, error, question) follows the nine criteria in
`docs/dev/PRINCIPLES.md`, section "Text". A UI text is plain English: a name (no article, no clause: "Add condition",
"Allow stacking") or a sentence in its word budget with one idea. ASD-STE100 is for docs, help pages and comments. Do
not apply it to UI text.

A text that names a control uses the control's words. When you change a label, change these in the same commit:

- the other texts that name it (status texts, tooltips, questions),
- the translations (`apps/editor/res/lang/*.tsv`: the key is the English text; then `python -I tools/ui_lang_gen.py`;
  a message of `src/` with values in it has the marks `<1>` and `<t1>`: see that script and `trMessage` in `ui_lang.h`),
- the spec rules (`docs/spec/`) and the help pages (`website/help/`) that name it,
- the snapshot cases and the tests that look for it (`tools/sdl_snapshots.py`, `tools/tests/`).

`python -I tools/ui_text_lint.py` checks the texts that users see against the rules in `docs/dev/PRINCIPLES.md` ("Text"). It
extracts the strings of `apps/editor/main_sdl.cpp`, the `.inc` files of the editor, the checker messages and the
values' names and choices in `src/triggers.cpp`, `src/triggers_gen.h` and `src/triggers_gen.cpp`, and the block texts (in `src/data/trigger_blocks.inc`), and it reads `README.md` and
`docs/user/CHANGELOG.md`. It needs only Python, and GitHub runs it before the build. A new violation makes it exit with
1. An accepted exception goes into `tools/ui_text_lint_baseline.txt`, one per line with its reason.

- A name over its budget, with an article or a clause, a semicolon, two colons, and a text with no line in a translation
  table are violations. The baseline has the texts from before 2026-12-31 that break these rules. Do not add a new text to
  them: correct the text, or add its translations.
- `--warnings` also shows the heuristic checks (passive voice, lists of three). They do not change the exit code.
- `--dump <file>` writes all the extracted strings (file, line, surface, text) to a JSON file.

The tool does not see the kit gallery, log lines and the theme code.

### Captures and measurements

Captures are snapshots (see "Snapshots" above): `--snapshot <png>` with the options of `main()` in `main_sdl.cpp`
(`--workspace`, `--mode`, `--dialog`, `--data`, `--trig`, `--classictrig`, `--key`, `--click`, `--drag`, `--lostdrag`, `--type`,
...), which open a state or drive the program with the mouse and the keys before the picture. Each case of
`tools/sdl_snapshots.py` is one such run (`--list` shows them); a case's check reads what the run prints. The release
pictures are cases too (`tools/shots/README.md`).

A long session is `--script <file>[:<times>]` (`apps/editor/sdl_soak.inc`): the inputs of a file, one a line
(`click 700,650`, `key Ctrl+Z`, `mode terrain`, `workspace data`, `open <map>`), that many times over. `undocheck`
undoes and redoes the undo steps and compares the map at each step, `roundtrip <file>` saves the map and opens it again
(`{n}` in a value: the time over), and `stats` prints the memory (the working set, the GPU's, the bitmaps with a
texture), the undo steps and the frame times since the last `stats`; `open` prints the open's time and the first
frame's. The cases `map-script-session`, `map-script-dialogs` and `project-script-reopen` use it.

Test runs never play sound and never take the focus or move the mouse: they draw with no window
(`SDL_VIDEODRIVER=offscreen`), and the user may be at the computer. They also leave the user's settings (recent files, options, panes) alone. Keep it so
for new tests.

## Generated files

The tables in `src/data/` are generated, and the scripts that generate them are not in the repository. Do not edit
the tables by hand.

| File | From |
|---|---|
| `src/data/trigger_blocks.inc` | the block library |
| `src/data/dat_schema.inc` | EUD Editor 2's .def files and the EUD book's offset table |
| `src/data/dat_names.inc` | EUD Editor 2's name lists (entries, icons, iscript IDs) |
| `src/data/dat_extras.inc` | EUD Editor 3's memory dumps |
| `src/data/eud_names.inc` | eudplib's name tables (in euddraft) |
| `src/data/unit_looks.inc` | iscript.bin: `python -I tools/gen_unit_looks.py <iscript.bin> src/data/unit_looks.inc` (this script is in the repository) |
| `apps/editor/res/` (icons, UI icon atlases, `ui_icons.h`) | the icon tool (`python tools/import_icons.py`) |
| `generated/help_pages.cpp` (in the build folder, not in the repository) | `website/help/*.html`, by `tools/help_build.py` at build time |
| `shaders/gen/` (SPIR-V and MSL) | `shaders/*.hlsl`, by `python -I tools/gen_shaders.py --shadercross <program>` (its text says which SDL_shadercross). After a change to a shader, run it and commit the result: GitHub checks that `shaders/gen/sources.txt` matches the shaders. |

EUD Editor 2 and 3 are MIT licensed (LeeJungHun); `NOTICE.md` has the credits.

## Rules

The principles for the product, the UI and the text (game data, no desync, speed, undo, the control kit, ASD-STE100)
are in `docs/dev/PRINCIPLES.md`. Read them before a change. The rules here are for the code only.

**Specs.** `docs/spec/` has a spec for each area of the program, with numbered rules and a code map. Check a
change against the specs of the files that it touches. A change that breaks a rule fixes the change or changes the
rule in the same commit, with the reason. `python -I tools/spec_check.py --changed` lists the specs for the files of a
change; with no argument it checks that each rule number is used once and that each source file is in a spec's code
map (CI runs it). A new source file goes into the code map of its area.

**Triggers.** The block library is data (`src/data/trigger_blocks.inc`); a block's code is generated in
`src/triggers_gen.h`.

**Game time.** At Fastest a frame is 42 ms, so a second is 1000/42 frames (about 23.81). Never use 24 frames for a
second, in code or in a text. Use `include/stardraft/game_time.h`; generated code compares times in ms (the game tick
x 42).

**Storage buffers in shaders.** SDL binds every storage buffer as a raw view. Read it as `ByteAddressBuffer`, never as
`StructuredBuffer`: some drivers (GTX 1080) then read one float per field, and no sprite or rectangle draws.

## Settings

The program keeps its settings (options, layout, recent files) in `%APPDATA%\StarDraft\settings.json`
(`stardraft::Settings`, `apps/editor/core/prefs.inc`). A value the file does not have yet is read from the registry
(`HKCU\Software\StarDraft`), where builds before the file kept it; the registry is not written. The environment
variable `STARDRAFT_SETTINGS` gives another file (and then the registry is not read: a test never reads the user's).
File associations stay in the registry. A snapshot reads a settings file as a start does with `--settings <file>`, and
on Windows the registry of the builds before the file from a registry file of its own with `--legacyhive <file>`;
`--check settings` prints what it read (`tools/sdl_snapshots.py`: the `update-*` cases).

The user's custom terrain (Terrain mode's Custom: `apps/editor/core/stamps.inc`) is one file each, in
`stamps\<tileset>\` beside the settings file (Linux: `$XDG_DATA_HOME/StarDraft/stamps`); `include/stardraft/terrain_stamp.h`
has the file's format. `STARDRAFT_STAMPS_DIR` or `--stamps <folder>` gives another folder; a test or snapshot run without
them uses a new folder in the temporary folder, never the user's.

## Crash reports, feedback and updates

All three use GitHub, with the token in the repository secret `STARDRAFT_ISSUES_TOKEN`: a fine-grained token for
this repository only, with **Issues: read and write** and **Contents: read**. CI builds it into the program. A build made here reads the token from `.issues-token` in the
repository's root (one line; not in git); without it, reports and feedback stay on disk and go when a build with a
token starts. The environment variable `STARDRAFT_ISSUES_TOKEN` also gives one, at build time or when StarDraft runs. All three send their requests through `apps/common/http.h` (WinHTTP on Windows, curl elsewhere; `http_get <url>` tries one by hand); a feedback file stays when GitHub's reply cannot be read.

- **Crash reports** (`apps/editor/shell_sdl_win.inc` and `core/releases.inc`; the crash handler and the sending in `apps/common/crash_report.h`): a crash writes `crash.dmp` and `report.txt` (version, commit, Windows,
  video card, the exception, the stack, the last log lines) into `%LOCALAPPDATA%\StarDraft\crashes\<time>\` and
  sends it as Program options > Updates > Crash reports says: Ask (the default value) asks at the next start, Send
  sends it at once (an issue with the label `crash`, or a comment on the open issue for the same place), and Do not
  send keeps it on disk only. Reports that could not go are sent at the next start. `StarDraft 2.exe --crash-test` crashes on
  purpose (a test run: the report stays on disk; `--crash-test stack`: with a stack overflow, the report is written by
  a thread of its own); `--check crashes` prints the reports and what the next start does
  with them. On macOS, Linux and the BSDs a signal handler (`apps/common/crash_posix.cpp`) writes `report.txt` only (no
  minidump) into `~/Library/Application Support/StarDraft/crashes/<time>/` (macOS) or
  `$XDG_STATE_HOME/StarDraft/crashes/<time>/` (Linux and the BSDs); the question, the sending and `--check crashes` are
  the same as on Windows (`apps/editor/shell_sdl_win.inc`). Each CI run keeps the build's `StarDraft 2.pdb` (artifact `stardraft-symbols-<commit>`, 90 days), and each
  release keeps it for good in the draft release `symbols-v<version>`: open `crash.dmp` with it to get function names
  and lines.
- **Feedback** (`core/views_feedback.inc`, `core/feedback_send.inc`, `sdl_options.inc`): a right click on almost
  anything gives "Report feedback on <the thing>...", and Help > Report feedback. Every context menu adds the item;
  where a right click opens no menu, one opens with only that item. A view names what is under the mouse
  (`feedbackName`). Send
  makes an issue with the label `feedback` (no user name); feedback that could not go waits in
  `%LOCALAPPDATA%\StarDraft\feedback\`. The glyph and its color (`kFeedback`, yellow) are the same everywhere.
- **Updates** (`apps/editor/sdl_updates.inc` and `core/releases.inc`; unpacking and replacing the program in `apps/common/update.h`): Help > Check for updates compares the newest release's title ("... (build
  <commit>)") with the build's commit, downloads the zip, puts its `StarDraft 2.exe` in place of the running one (that
  one becomes `StarDraft 2.exe.old`) and starts it with `--restart <pid>` and the open maps and projects (as Restart
  now); the new program waits for the old one to end and deletes `StarDraft 2.exe.old`. A new program that does not
  start (a damaged download) goes, and the old one is in its place again. A release build also checks at start and
  says so in the status bar. A program file named `stardraft.exe` (the name up to 0.7) updates in the same way and
  keeps its name; the releases up to 0.7 cannot take a zip without `stardraft.exe`, so their update opens the release
  page. The zip also has
  `stardraft-cli.exe`, which an update puts beside the program (`placeReleaseCli`). `StarDraft 2.exe --update-test <zip>
  [options]` does the install with a zip on this computer (no network) in a copy of the program in a temporary
  folder: the zip's program starts with the options after the zip (`--snapshot <png> --check update`).

## CI

`.github/workflows/build.yml` builds and tests each push and pull request; `.github/workflows/release.yml` makes the
release of a tag. The jobs of build.yml:

| Job | What it does |
|---|---|
| windows | The UI text and translation table checks; `StarDraft 2.exe` with MSVC and Ninja (Ninja Multi-Config: the files go to `build/Release/`, as with Visual Studio's generator); the check that `StarDraft 2.pdb` matches the exe (`tools/ci/pdb_check.py`); the check that the programs need no Visual C++ Redistributable (`tools/ci/imports_check.py`); the snapshots (also of the exe alone in a folder) and `sdl_snapshots.py --jobs 3`. Its `StarDraft 2.exe` and `StarDraft 2.pdb` are the release's files. |
| windows-targets | All the other targets with MSVC (compiled, not run), beside the job windows, so that they do not wait for its snapshots. A release needs it to pass. |
| linux | GCC: all targets, the desktop files and the thumbnailer, the tests that need no game data, the snapshots of stardraft-next, the kit demo and the editor. |
| linux-clang | Clang: all targets; the kit's tests with AddressSanitizer and UndefinedBehaviorSanitizer. |
| linux-appimage | The AppImage (Ubuntu 22.04, GCC 12). |
| commit-rules (a workflow of its own) | No new commit is signed as Claude (author, committer, `Co-Authored-By`, `Claude-Session`), and no private name is in one: `tools/ci/commit_rules.py`. Run it before a push: `python -I tools/ci/commit_rules.py`. |
| macos | The app (macOS 26 SDK, for macOS 11 and later; `UIDesignRequiresCompatibility` in its Info.plist keeps the look of its window and menus), its checks and tests, the snapshots and the disk image (signed when the secrets are there; notarized too for a release's commit, a tag or a run by hand). |
| extras | Whether the three below run: on `port/kit`, tags and runs by hand (Actions > Build > Run workflow), and on a push to `master` only for a commit pushed with its release tag (or a `ci-test-*` tag) or a change to `packaging/`, `cmake/`, `CMakeLists.txt`, `tools/ci/linux_appimage.sh`, `src/render/`, `shaders/` or `build.yml`. |
| linux-appimage-run, flatpak, wine | Only when the job extras says so. Each night `.github/workflows/nightly.yml` starts build.yml on `master` (a run by hand) when no run had them for its newest commit. |
| release-test-macos | Only on `port/kit`, the `port/t-*` branches and runs by hand. |

On Windows, macOS and Linux, `tools/ci/open_save_build.py` runs the real program: it opens a map, edits it, saves it and
opens the saved map again, then it builds a project with the newest euddraft. The game folder for it is made up
(`tools/ci/fake_game.py`): the right formats, and nothing of the game.

The other tests with the game data do not run on GitHub: each job is on a runner of GitHub, and no runner has the game
data. Run them on a PC that has the game. `tools/ci/linux_data_tests.sh <build dir> <install dir> <scratch dir>` runs
them all on Linux.

- A push that changes only docs (`docs/`, `*.md`) starts no run. `README.md`, `docs/user/CHANGELOG.md` (the UI text
  check reads them), `docs/user/images/` and `tools/preview_notes.md` (a release reads them) still start one.
- A newer push to a branch stops the older run of that branch. Runs of `master` and of tags always go to their end.
- Each push to `master` starts its Windows and Linux jobs at once, beside the runs before it. The job macos has a queue
  on `master`: one runs, and one waits. A newer push takes the place of the one that waits (that job is cancelled), but
  not of one with the heavy extras (a release's commit).
- Compiler caches: sccache on Windows (the editor has `/Z7`: the debug information is in each .obj, so sccache can keep
  it; the linker still writes `StarDraft 2.pdb`), ccache on Linux, macOS and the AppImage. Each job keeps its cache with
  actions/cache (`sccache-windows-`, `sccache-wintargets-` (it can also start from `sccache-windows-`), `ccache-linux-gcc-`, `ccache-linux-clang-`, `ccache-appimage-`, `ccache-macos-`
  and the run's id). A run takes the newest cache that GitHub lets it see: its own branch's, else `master`'s. Only the
  pushes to `master`, `port/kit` and the `port/ci-*` branches save a cache, and after their run
  `.github/workflows/caches.yml` removes the branch's older ones of each kind, also of the dependency caches (`deps-`
  and the hashes of `cmake/patch_sdl.cmake` and `CMakeLists.txt`). A run reads the dependency cache of its own
  files, else the newest one with the same `patch_sdl.cmake` (FetchContent then fetches only what changed). GitHub keeps 10 GB for each repository and removes
  the oldest. The step "The compiler cache" shows the hits and misses. The
  build's commit (`build_info.h`) and time (`__DATE__`, `__TIME__`) are only in `apps/common/build_stamp.cpp` and
  `apps/editor/build_time.cpp`, so the cache keeps `main_sdl.cpp` when none of its files changed.
  The version name and whether the build is public are only in `build_stamp.cpp` too, so an alpha's build takes
  `main_sdl.cpp` from the cache of `master`'s build of the same commit.
- `main_sdl.cpp` is one translation unit (it includes the editor's 45,000 lines of .inc files into one anonymous
  namespace). The sources are not split: the parts share internal functions and state, and a split needs headers for all of
  them. The quick build of the Dev Launcher (`stardraft_quick`) cuts the file itself: `tools/split_editor.py` writes
  2 to 8 parts into `build/generated/quick`, which compile at the same time. Each part has all the types and
  variables, and the declaration of each function; a function's body is in one part. After a change in a function's body
  only its part compiles again. Errors name the `.inc` file. When code compiles in `stardraft_editor` but not in
  `stardraft_quick`, the script does not know a construct: change the script (the job `windows-targets` builds both).

**Releases from the tested build.** A tagged commit's push builds as that version (`tools/ci/version_name.sh`:
`release.py publish` pushes `master` and the tag together, so the push run sees the tag, and its job extras runs the
heavy extras). The job `tested` of
release.yml finds build.yml's push run of the tag's commit (`tools/ci/tested_run.py`: the run's `head_sha` is the
tag's commit, all its jobs passed, and its `build-version-windows-<commit>` and `build-version-macos-<commit>` files
name the tag's version). It waits while that run is not done. Then the job `release` downloads that run's files (their
artifact names have the commit too; the job checks that `StarDraft 2.exe` names the commit and that the pdb matches it)
and only packs, attaches and posts (`tools/ci/release_make.ps1`). With no such run (a tag on a commit that was pushed
before the tag, a preview tag pushed after its branch, a run of `master` without the heavy extras, a run that failed or
was stopped), release.yml builds and tests
the commit itself (build.yml as a called workflow) and releases those files. For a fast preview, push the branch and
its tag together: `git push --atomic origin port/kit v<version>-preview.<n>`.

A test of the release path: a tag `ci-test-<n>` (or `ci-test-<n>-preview`) on a commit with a passed push run (on
`master`: push the branch and the tag together, `git push --atomic origin master ci-test-<n>`, so that the run has the
heavy extras) makes the same release as a draft (the version is the changelog's newest), with the macOS and Linux files and no Discord post.
Check its files, then delete it and its symbols: `gh release delete ci-test-<n> --yes --cleanup-tag` and
`gh release delete symbols-ci-test-<n> --yes`.

**Larger runners (not used).** GitHub's larger runners (more cores: 8, 16 or more vCPUs) need a paid plan with billing
on the organization; their minutes are not free, also for a public repository. To use them: Settings > Actions >
Runners > New GitHub-hosted runner (for example Windows 8 cores, Ubuntu 8 cores), then `runs-on: <the runner's name>`
in the jobs windows, linux, linux-clang and linux-appimage. The gain: the cold builds (5 to 6 minutes on 4 vCPUs) would
take about half; with a warm compiler cache the gain is small, as most of the time is then `main_sdl.cpp` alone (one
translation unit: one core) and the steps that are not builds. macOS: the `macos-15-xlarge` runner (M-series, more
cores) has the same billing.

## Commits and releases

Commit messages say what changed for the user, in a few lines. Every push builds `StarDraft 2.exe` on GitHub (an
artifact of the run). A push never makes a release: push when the work is done. Build before you push; run the tests
that a change needs.

A release is a tag `v<version>`. The owner says when, and approves the scope and the release notes. Then
`tools/release.py` does the rest (`python -I tools/release.py` lists its commands):

1. `release.py pending`: the newest release, the commits after it (`*`: not pushed) and the next version number. The
   release notes come from this list.
2. A `## <version>` section at the top of `docs/user/CHANGELOG.md`, in the groups the file uses (New, Map, Data,
   Triggers, Fixes, Known problems). Each line names a feature that users get, as a short fact: "New language support:
   Russian and Chinese (simplified)." No changes for developers only (CI, build, tests), no label renames, no
   implementation details; the program is not an actor ("asks", "shows its ...").
3. Screenshots, one for each visible change, at most 10: write `tools/shots/<version>.json` (see
   `tools/shots/README.md`) and run `release.py shots <version>`. Put each `![...](images/<version>/...)` line that it
   writes under its group.
4. `release.py check <version>` changes nothing. It checks that the version comes after the newest tag, the push
   account works, nothing else is open, the section and its pictures are good, the UI text and the translation tables
   pass, and all targets build (in `build`, the testing build).
5. `release.py publish <version> --yes` checks again, then commits "Changelog <version>" (the section and its
   pictures). The preflight: it pushes that commit to the branch `release-check/<version>` and waits for its build.yml
   run's Windows job; a failure stops the release with its errors before any tag (`--no-preflight` skips it), and the
   run's other jobs are cancelled. Then it tags `v<version>`, and pushes `master` and the tag together as
   `milestone-dev` (gh's active account stays as it is). Windows ships first: `RELEASE_MAC` and `RELEASE_LINUX` are
   off for the tag's run of `.github/workflows/release.yml` (it waits for the Windows build of master's push, then
   releases in a few minutes), and publish confirms the release. Then the other systems: master's run of the commit;
   its failed macOS and Linux jobs run again up to `--platform-tries` tries (default 3; a job that waits 30 minutes
   for a runner is cancelled); each system that passed is turned on and its release run runs again, which adds the
   .dmg or the AppImage (the zip stays, no second Discord post). Both variables are on again at the end. `--dry-run`
   shows the commands only.
6. Tell the users who reported what the release fixes: run a feedback round (the stardraft-feedback skill, step 1
   gets the latest), then for each item that the release fixed, reply in its #feedback thread (and comment on its
   GitHub issue) that the fix is in `v<version>` and to get it (Help > Check for updates, or the release link), and
   tag the post `Implemented`. Only items that the release really fixed; one short reply each.

CI (`.github/workflows/release.yml`) checks the tag first (`release.py ci-check`: a version, its section, its pictures,
a commit on `main`). Then it takes the files that build.yml built and tested for that commit as that version (see
"CI": releases from the tested build) and makes the release "StarDraft 2 - v<version> (build <commit>)" with `StarDraft-<version>-win64.zip` (`StarDraft 2.exe` and `stardraft-cli.exe`), marked Latest. Its text is the version's
section, then the changelog's last section (what StarDraft is), with the pictures as addresses at the tag
(`release.py notes <version>` shows the text). In Discord (`release.py discord`), each channel gets the release's name
and link, then the version's section as Discord text (`release.py discord-text <version>` shows the messages), then
each picture as a message of its own with its text, so that the notes and the pictures show in the channel (a link
alone shows neither; the owner's requirement). The symbols (`StarDraft 2.pdb`)
go to the draft release `symbols-v<version>`, which only the repository's members see, for crash reports. For now the
release has only the Windows build. The repository variable `RELEASE_MAC` (Settings > Secrets and variables > Actions >
Variables), default off, = `on` attaches the macOS disk image `StarDraft-<version>-macos-arm64.dmg` (see "The macOS
app"); off, it is only an artifact of the run. `RELEASE_LINUX` = `on` attaches the AppImage
`StarDraft-<version>-x86_64.AppImage` in the same way. A preview tag (`v<version>-preview.<n>`, from `port/kit`) is a
pre-release with the files of all three systems, never Latest and not posted in Discord. The linux job's
`stardraft-linux.tar.gz` is never put on a release (it needs Ubuntu 24.04's glibc and has no desktop files). Check for
updates finds the release. Each release keeps its own download count: `gh api repos/stardraft-editor/stardraft/releases
--jq '.[] | "\(.tag_name)  \([.assets[].download_count] | add)"'` lists them.

**When a release run fails.**

- Before the release is there (the tag check, the build): fix it on `main`, then `release.py untag <version>` (it
  deletes the tag here and on GitHub) and `release.py publish <version> --yes` again. Nobody has the release.
- The push stops (main moved on GitHub, or no network): publish deletes the tag here and keeps the "Changelog" commit.
  `git pull --rebase`, then publish again.
- After the release is there (a Discord post did not go; the run is red): post again in that channel with Actions >
  Post screenshots to Discord (What: all for the whole post again; screenshots, when only the pictures did not go). A re-run of the run changes nothing in a release that has its zip.
- A release that people have is never moved, and only the newest version is released (CI refuses an older tag): fix
  it in a new version.

The website (https://stardraft.app, made in `website/`: see `website/README.md`) needs no release step: its download
button gets the newest release. A change to `docs/project/ROADMAP.md` or `website/` (help pages included) builds it again
(`.github/workflows/website.yml`).
