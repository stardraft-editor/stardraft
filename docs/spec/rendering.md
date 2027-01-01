# Rendering and platforms

This spec covers how StarDraft draws (the map renderer, the shaders, the control kit's canvas, the display scale,
fonts and icons), the speed budgets, and what each system (Windows, macOS, Linux) adds to the one shared program.
The decision behind it is TRD-1 to TRD-3 in `TRADEOFFS.md`.

## Purpose and users

The map view must be fast on every video card, on a high-resolution display and on a computer with no GPU. The
program must look and behave the same on three systems.

- **Classic mappers** edit large maps and need frames that never stutter, and HD art that is true to the game.
- **EUD mappers** need the same on a project's map, and a program that starts quickly and stays small.
- **All users** have different video cards and displays: old cards, Retina displays, Linux desktops.

## Behavior

### The renderer

RND-1: The map renderer uses SDL3's GPU API: Direct3D 12 or Vulkan on Windows, Vulkan on Linux, Metal on macOS. The
renderer is native first. A web backend can come later (TRD-1), so the renderer stays behind a small render model.

RND-2: The renderer draws a `Scene`: a camera, sprite draws, rectangle and line draws, text draws. A `Scene` has only
plain values and no GPU types, so the portable editor code builds overlays without the renderer.

RND-3: The library (`src/`, `include/`) has no window and no GPU, except `src/render/` and `renderer.h`. Building with
`-DSTARDRAFT_RENDERER=OFF` builds the library and the tools without SDL.

RND-4: `Renderer` can draw to a window, to an offscreen target (snapshots, benchmarks), or to a texture of a shell that
has its own UI (`drawTo`).

RND-5: On Windows, the driver order is Vulkan first, then Direct3D 12, then Direct3D 12 on WARP (the software
device). When every video card has Direct3D 12 at feature level 12_0, Direct3D 12 goes first (it uses about a third of
Vulkan's video memory). Direct3D 11 says the feature level first. Direct3D 12 is not opened on a computer with a card
below 12_0 to ask this, because its driver can stop the whole computer (GeForce GTX 770). When Vulkan stopped a start on
such a computer, WARP goes before Direct3D 12. When the computer's only NVIDIA cards are below 12_0, WARP goes first:
Vulkan stops them too (GTX 750 Ti).

RND-6: The driver that the user chooses (Program options > Graphics) goes first. A driver that stopped an earlier
start, or that a crash was in (SVC-38), (`gpu-skip.txt`) is left out, unless no other is left. `STARDRAFT_GPU_DRIVER` set to `direct3d12`, `vulkan` or
`warp` allows only that driver.

RND-7: A start marks the driver it tries on disk before it tries. The mark is off while the map
loads, after the video card did its first work. It goes when the window has shown frames for 5 seconds or the program ends. A crash in a try keeps the mark, so the next start leaves that driver out. Test runs and
`STARDRAFT_GPU_DRIVER` do not use the mark.

RND-8: The video cards that all have Direct3D 12 at feature level 12_0 are kept (`gpu-cards.txt`). The next start does not
ask the same cards again (about 100 ms) and does not make a device only to see that it can (about 170 ms).

RND-9: On macOS and Linux, SDL picks Metal or Vulkan.

RND-10: The device asks for no optional feature (clip distance, indirect draw first instance, anisotropy) and has debug
mode off, so that older GPUs can run the map view.

RND-11: The window uses the SDR swapchain with vertical sync (always: no option and no other present mode in the code). The map renderer's pipelines are made for the window's
format (B8G8R8A8 on Windows) and made again only when a window has another format.

RND-12: When the GPU cannot sample BC1 and BC3 textures, `hdArt()` is false and all art is SD at every quality.

RND-13: The default graphics quality is HD2. The user can choose SD, HD2 or HD and the Cartooned (Carbot) skin. Switch HD and SD (F5, as in
the game) changes between SD and the other graphics used last (HD2 at first).

RND-14: The terrain is one draw: a full-screen triangle. Each pixel finds its map tile, reads the tile's megatile index
from a 16-bit texture and samples the megatile from an atlas. A pixel outside the map is dark. A tile with the index
0xFFFF is magenta.

RND-15: HD terrain uses the full-resolution atlas when the HD tile is at most 2 texels to a screen pixel. When it is
smaller on the screen, the 32-pixel mipmapped version of the same art is used (the SD atlas in SD mode).

RND-16: The terrain is sampled with the nearest texel while it is magnified and with mipmapped filtering only while it
is minified. A moving liquid in HD art is always filtered, because its pixels come from places between texels. A zoomed-out map shows no tile grid (`terrain_render_test` checks it).

RND-17: A change of the terrain uploads the whole tile index. A tile preview (a doodad about to be placed) uploads only
the box of its cells.

RND-18: A terrain overlay (a map layer's opacity) is a second tile index drawn over the terrain in the given rectangles,
cut with a scissor, at each rectangle's alpha.

RND-19: HD tiles read on a worker thread. Until the HD atlas is made, the SD atlas draws. The HD atlas is made at the
start of a frame.

RND-20: Sprites are instanced quads, one draw for each image. Their order comes from depth, and the depth comes from the
sprite's y position (a sprite may give a sort y of its own). An air sprite is above all ground sprites.

RND-85: A unit whose elevation level in units.dat is 0 to 3 (beacons, start locations, traps, eggs, bunkers) is under all other ground
units, as in the game, and a lower level is under a higher one. The shadows and selection circles of the other units fall on it; its
own are under it. The simulation draws the same levels. Test: `map-image-beacon`.

RND-21: Sprites that are part of the terrain (creep edges) draw first, so that the depth they write does not hide shadows
and circles. A shadow is below every unit. A ground sprite (a selection circle) is above shadows and below units.
Sprites that bend what is under them (cloak, EMP shockwave) draw after the other sprites and read their picture. Glows
draw last in batches of their own (additive, depth-tested, not written to the depth buffer). The rectangles, lines
and text of the scene draw after all sprites.

RND-22: A sprite's origin and box are on the map's pixel grid (a whole-pixel origin and integer halves of the box). A frame's
place in the box is exact and is never rounded: an HD frame's place is in quarters of a map pixel, and each frame is trimmed
on its own, so a rounded place moves the picture between the frames of an animation.

RND-23: Sprites are sampled with the nearest texel unless the view is zoomed out. Sprite textures have no mipmaps.

RND-24: SD art is put on shared atlas pages when a scene first draws a frame, not the whole GRP at once. A frame has a
clear pixel around it. Pixels of the player color are drawn as a grey ramp with a mask, and the shader tints them with the
owner's color. A mod's colors can instead use the exact shades of their own row (`setExactTeamColors`).

RND-25: A change of every color of the SD art (`setColorMap`) looks the colors up again and uploads the pixels. It does
not make the pictures again. The mod's palette recolor pass runs on the GPU in Direct3D 12 only; the other drivers use
`setColorMap` on the CPU.

RND-26: New sprite images load within a budget for each frame (30 ms by default). The first frame of a map draws the
terrain at once and loads sprite images for at most 8 ms. Images that are not loaded wait (`imagesPending`), and the
program paints again for them. A map image export uses no budget and waits for the HD tiles.

RND-27: The camera zoom is from 1/16 to 16 screen pixels for each map pixel.

RND-28: A rectangle or line draw is in map pixels (`world`) or screen pixels. A line has a thickness in screen pixels.

RND-29: Text in a scene is drawn with `stb_easy_font` (the map font). A text's width is in the font's units, and its lines
are 12 units apart. Text has a shadow below it.

RND-30: The renderer frees the tileset's atlases, the terrain and the sprites' images when no map is open
(`releaseMapData`). The video memory does not grow while maps open and close (a KPI).

RND-80: The map view shows moving water, lava and tar while View > Graphics > Animate water and lava is on (the default; the
setting is `AnimateWater`). A scene has the time (`Scene::terrainTime`). Below 0, the terrain stands still, which is the
default: exported pictures and videos, previews, palettes and the minimap do not move. `docs/dev/notes/moving-water.md` says
which values are read from the game's files, measured in the game or not checked.

RND-81: In SD, the colors of the tileset's cycles (`paletteCycles`) move to the next higher palette index each 8/60 second. A
pass on the GPU draws the atlas again from the palette indices at each step, with its mipmaps.

RND-82: In HD, HD2 and Carbot, the pixels of a liquid (the megatile's mask in the game's `.tmsk` and `_mask.dds.grp`) show the
terrain of a place near them. For water, two layers of normal maps say which place, for lava (Ashworld) a noise. A pixel
outside the masks never changes. The tar of Desert stands still in HD, as in the game.

RND-83: The map view paints again for the water only while the map view is on the screen, moving terrain is in it and the program has the
keyboard's focus: at each step in SD, each 42 ms in HD. A map with no such terrain in view paints nothing.

RND-84: The files of the effect are read on a worker thread when a frame first has a time. Until then the terrain is still.

### Shaders

RND-31: The shaders are HLSL in `shaders/`: `terrain`, `sprite`, `solid` (rectangles and lines), `downsample`, `palette` and
`recolor` (Direct3D 12 only).

RND-32: The build compiles the HLSL to DXIL with `dxc` (from the Windows SDK) on Windows. The SPIR-V (Vulkan) and the
MSL (Metal) are made by `tools/gen_shaders.py` and kept in `shaders/gen/`, so a build on Linux or macOS needs no shader
tool. `recolor` has no SPIR-V or MSL.

RND-33: After a change to a shader, `tools/gen_shaders.py` runs and its result is committed. `shaders/gen/sources.txt`
holds the SHA-256 of each shader, and CI fails when it does not match.

RND-34: A shader reads a storage buffer as `ByteAddressBuffer`, never as `StructuredBuffer`. SDL binds a storage buffer as
a raw view, and some drivers (GTX 1080) read one float for each field from a `StructuredBuffer`, so nothing draws.

RND-35: The shaders follow SDL3 GPU's register spaces: for a fragment shader, textures and samplers in space 2 and uniform
buffers in space 3. The uniform blocks are 16-byte aligned like the HLSL cbuffers. The sprite instance is 96 bytes
(`static_assert`), and `sprite.hlsl` reads instances at that distance.

### Speed

RND-36: A single edit on a 256 x 256 map takes less than 50 ms, and a frame takes less than 16 ms. A change that can make
this worse is measured with `perf:` output and `render_bench` before and after it.

RND-37: `tools/kpi.py` measures the speed KPIs with the testing build and no window, on three game maps (96 x 96, 128 x 128
and 256 x 256): start to the first frame, first frame of a map, a paint stroke step, a zoom step, a palette scroll
step, video memory, working set, and heap and video memory growth over repeated opens. Each release meets the targets
in `docs/dev/kpi/targets.json`, and a better number becomes the new target.

RND-38: The host paints only the windows that are marked dirty (`SdlHost::renderDirty`).

RND-39: Large data loads when it is needed: the map's sound files on a thread after the scenario, HD tiles on a worker,
portraits and HD pictures when they first show.

RND-40: `render_bench` renders a 256 x 256 map with thousands of units offscreen at 1920 x 1080 for many frames, at three
zooms (1, 0.5, 0.125) and each quality, and prints the average, the 99th percentile and the CPU time of a frame.

### The kit and the display scale

RND-41: The UI is drawn by the control kit on a `Canvas` (`apps/common/canvas.h`), never through a system API. The SDL
canvas (`apps/kit_sdl/canvas_imgui.cpp`) draws with Dear ImGui's draw lists and its SDL_GPU backend. Every window has a
canvas of its own.

RND-42: The canvas works in the window's pixels (the points of SDL times the window's pixel density). Colors are
`0x00BBGGRR`.

RND-43: The display scale comes from the window's display (`SDL_GetWindowDisplayScale`), or from `--scale`. `kit::theme().dpi`
is 96 times the scale. A size at 100 % is turned into pixels by `kit::px`, rounded half away from zero, as Win32's
MulDiv.

RND-44: Each size in the UI comes from the kit's scale (CONTROLS.md, "Scale"): spacing 4, 8, 12, 16, 24 and 32 px, a
list row 26, a form row 32, a field 24, a button 28 high and at least 88 wide, a dialog's edge 16, every box with a corner
radius of 4. No control has a fixed number of pixels. New UI is checked at 100 % and 200 %, in the dark and the light
theme.

RND-45: Colors come from the theme's tokens. A control has no fixed color.

RND-46: The main window opens at 1600 x 1000 points (at 100 %), at most 90 % of the display's usable area, in the middle.
`--size` gives another size.

RND-47: Fonts are loaded once before the first frame, at 15 px, and each canvas font is drawn at its own size. The UI
text is the system's font:
- Windows: Segoe UI, with Malgun Gothic (Korean) and Microsoft YaHei (Chinese) merged in. The program's Noto Sans is
  used only for a font that is missing.
- macOS: SF Pro, with Noto Sans after it for the characters it does not have, then Korean and Chinese.
- Linux: the desktop's font (fontconfig, `kdeglobals`, GNOME's font name), with Noto Sans after it.
  `STARDRAFT_FONT=noto` keeps Noto Sans.

RND-48: The code font is Cascadia Mono or Consolas (Windows), SF Mono or Menlo (macOS), DejaVu Sans Mono (Linux). Korean and
Chinese are merged into it. Symbols that a font does not have (the line end mark, the pencil) come from the system's
symbol font.

RND-49: On Windows, the UI text is drawn at the size of the system's message font (a factor of 0.9 to 1.1 of the kit's
size); row heights change with the DPI only. On macOS, text has no hinting, sub-pixel positions, and strokes 15 %
heavier, as macOS draws text.

RND-50: The SDL canvas draws a bold request of the UI face with the UI font's bold file (Windows: Segoe UI Bold), with the
same Korean, Chinese and symbol characters after it in their regular weight; with no bold file, regular. An italic
request, and bold code (the mono face), are drawn regular.

RND-51: Icons come from the UI icon atlases: `atlas-16.png`, `atlas-20.png`, `atlas-24.png` and `atlas-32.png`, and
`atlas-40.png`, `atlas-48.png` and `atlas-64.png` for a high scale. `tools/icongen` makes them (`build.mjs`, then
`tools/import_icons.py`). An icon is one shape that the canvas tints with the token's color.

RND-52: An icon drawn at p pixels comes from the smallest atlas whose cell is at least 16 (p below 28), 24 (28 to 31) or
32 (32), or p (33 and more); when no atlas has that, from the largest atlas that has the icon. At scale 2, a 16 px icon is
therefore drawn from the 32 px atlas.

RND-53: A new icon goes at the end of the list in `ui-icons.html`, so the values of the other `UiIcon` ids do not
change. An icon is never drawn into an atlas by another tool or in code.

RND-54: A symbol does not come from a glyph font: an icon of the atlas is the rule. The KPI "Symbols from a font" counts
the arrows, shapes and private-use glyphs in UI strings. A private-use glyph that the font does not have is not drawn.

RND-55: The program's own picture (the app icon) is drawn from an `.ico` or a PNG file, resampled to the size asked.

RND-56: `StarDraft 2.exe` runs alone: its fonts, icon atlases and app icon are built in (resources). A `res` or `fonts`
folder next to the program comes first when it exists. On macOS and Linux the `res` and `fonts` folders stay with the
program (on macOS in the app, on Linux in `share/stardraft`).

RND-57: The editor's portable core (`apps/editor/core/`) compiles with no Win32 headers. The target `editor_core_check`
checks it on Linux and macOS in CI. Only `shell_sdl_win.inc` and the `*_win32.cpp` files are Windows-only.

RND-58: The main editor file `main_sdl.cpp` is one translation unit that includes the `sdl_*.inc` files. It is not split,
because its parts share internal functions and state. Only the quick development build cuts it (`tools/split_editor.py`).

### Windows

RND-59: The program is `StarDraft 2.exe` (the target `stardraft_editor`). A build while the user runs StarDraft uses
another name (`-DSTARDRAFT_EXE_NAME=stardraft-testing`), and `StarDraft-latest.exe` starts a copy of the newest build.
The command-line program is `stardraft-cli.exe`.

RND-60: The manifest asks for per-monitor DPI awareness (v2), UTF-8 as the code page of the narrow file functions, and
long paths.

RND-61: The program uses the Windows SDK's `dxc`, Visual Studio 2022 and CMake 3.20 or newer to build. GitHub builds it
with MSVC and Ninja.

RND-62: A crash writes `crash.dmp` and `report.txt` into `%LOCALAPPDATA%\StarDraft\crashes\<time>\`. Each CI run keeps
`StarDraft 2.pdb`, and a release keeps it in the draft release `symbols-v<version>`.

RND-63: GitHub's Windows machines have no GPU. Their snapshots use Direct3D 12 on WARP.

RND-64: The file types `.scm`, `.scx` and `project.stardraft` are registered in the registry, and one running program
takes the maps that Explorer opens.

### macOS

RND-65: The macOS download is `StarDraft-<version>-macos-arm64.dmg` (Apple silicon, deployment target 11.0): `StarDraft.app` in
a disk image with a background and a link to Applications. A release has it only when the repository variable
`RELEASE_MAC` is `on` (the default is off).

RND-66: The app exports the `.scm` and `.scx` types (`io.github.stardraft-editor.map-scm`, `-scx`) and has two Quick Look
extensions (a thumbnail and a preview). The extensions are in a sandbox and read the tile colors that the editor
writes when a map opens. A map opened is added to Spotlight.

RND-67: The app and its extensions have the hardened runtime and their entitlements. The app is not in a sandbox (it reads the
StarCraft install and runs euddraft). Metal needs no entitlement.

RND-68: With the Apple secrets, the app and the disk image are signed with the Developer ID, and the disk image is
notarized and stapled. Without them (a fork, a pull request) the app is signed ad hoc, and the log says "Signing
skipped".

RND-69: The window is a document window (the proxy icon, the edited dot, full screen, Split View). The menu bar is the
system's (`mac_menus.mm`), and its Cmd+C and Cmd+V go to the focused view. The trackpad gestures that SDL does not give (smart
zoom, three-finger swipes between tabs) come from `mac_input.mm`.

RND-70: The window's size is in points. On a Retina display, one point is 2 pixels, and the scale is 2.

### Linux

RND-71: The Linux program is `stardraft`. Its application id is `io.github.stardraft_editor.StarDraft` (the .desktop name, the
Wayland id, X11's WM_CLASS, the Flatpak id and the icon name).

RND-72: The settings are in `$XDG_CONFIG_HOME/StarDraft` (`~/.config`), the data in `$XDG_DATA_HOME/StarDraft`, and the
thumbnailer's tile colors in `$XDG_CACHE_HOME/StarDraft`. A relative value of a variable is not used.

RND-73: The file dialogs are SDL's: the desktop portal, else zenity. The theme and accent come from the portal
(`org.freedesktop.appearance`), else from SDL, else dark.

RND-74: A Linux release is the AppImage (built on Ubuntu 22.04 with GCC 12 and a static libstdc++). The AppImage does not
update itself: Check for updates opens the new AppImage's address. In a Flatpak, Check for updates says to use the
software center.

RND-75: A crash on macOS, Linux and the BSDs writes `report.txt` only (no minidump), from a signal handler that runs on a stack
of its own.

### Across systems

RND-76: euddraft has no Linux arm64 build, its macOS build compiles `.eps` scripts only on an arm64 Mac, and epTrace is a
Windows program. CascLib needs the install's file names in their exact case on a case-sensitive file system.

RND-77: CI (`.github/workflows/build.yml`) builds every push with these jobs: windows (MSVC, UI text and help checks,
snapshots), windows-targets, linux (GCC), linux-clang (with AddressSanitizer and UndefinedBehaviorSanitizer for the
kit), linux-appimage, macos, and the extras (AppImage run, Flatpak, Wine) on releases and changes of the renderer,
shaders, packaging or CMake. A push that changes only docs starts no run.

RND-78: A release takes the files that `build.yml` built and tested for the tagged commit. Only when there is no such
run, `release.yml` builds and tests the commit itself.

RND-79: Tests and snapshots draw without a window (`SDL_VIDEODRIVER=offscreen`), never take the focus, never move the mouse,
play no sound, and leave the user's settings alone.

## Invariants

- A single edit on a 256 x 256 map takes less than 50 ms, and a frame less than 16 ms (RND-36).
- A shader reads storage buffers as `ByteAddressBuffer` (RND-34).
- `shaders/gen/` matches `shaders/*.hlsl` (RND-33).
- The library has no window and no GPU code, and the portable core has no Win32 headers (RND-3, RND-57).
- Each size comes from the kit's scale and each color from a token (RND-44, RND-45).
- An icon comes from the atlas, never from a glyph font or a stretched bitmap (RND-51, RND-54).
- The GPU's terrain in SD at 100 % is the same picture as the CPU reference (`renderTerrain`, `render_map`), and every
  megatile of the HD, HD2 and Carbot atlases is the HD tile of its index (`terrain_render_test`).
- A start that a driver stopped does not try that driver again (RND-7).
- No test or snapshot takes the focus or changes the user's settings (RND-79).

## Deliberate tradeoffs

- **SDL3 GPU, native only** (TRD-1). The renderer is thin and fast. A web version, WebGPU, sokol and bgfx are
  not used now.
- **Own controls on every system** (TRD-2). One look and behavior on three systems. Native parts remain only where the
  system needs them: the macOS menu bar, file dialogs, the dark title bar on Windows.
- **HLSL once, three formats.** The SPIR-V and MSL are generated and committed, so a build on Linux or macOS needs no
  shader compiler. The cost is a manual step after a shader change (RND-33).
- **The terrain is one full-screen draw.** It is simple and fast, and it needs the whole tile index in a texture.
- **The host paints only dirty windows** (RND-38).
- **Direct3D 12 on a video card of feature level 12_0 only.** A card below it uses Vulkan first, because an old
  card's Direct3D 12 stopped the whole computer (0.8.5). The price is a probe at the first start.
- **One translation unit for the editor** (RND-58). A build costs one core's time; there is no header layer to keep.
- **Windows releases first.** macOS and Linux files are built by CI on each push, and a release has them only when the
  repository variables are on.
- **Fonts are the system's** (RND-47), so text looks like the system's own programs. The text differs from system to
  system.

## Non-goals

- A software renderer for the map view (WARP is the only software path, on Windows).
- A web build (TRD-1).

## Code map

- Renderer: `src/render/renderer.cpp`, `src/render/d3d12_probe.cpp`, `include/stardraft/renderer.h`,
  `include/stardraft/scene.h`, `cmake/patch_sdl.cmake`
- Shaders: `shaders/`, `shaders/gen/`, `tools/gen_shaders.py`
- Map scene and images: `apps/editor/core/map_scene.inc`, `apps/editor/core/map_image.inc`,
  `apps/editor/sdl_map_image.inc`, `apps/editor/sdl_main_view.inc`, `apps/editor/core/map_input.inc` (zoom)
- Tools: `tools/render_bench.cpp`, `tools/render_map.cpp`, `tools/kpi.py`, `docs/dev/KPI.md`, `docs/dev/kpi/`
- Kit and canvas: `apps/kit/`, `apps/kit_sdl/`, `apps/common/canvas.h`, `apps/common/view.h`, `apps/editor/core/layout.inc`,
  `apps/editor/core/kit_paint.inc`, `apps/editor/core/kit_surface.inc`, `apps/editor/core/colors.inc`,
  `apps/editor/theme.inc`, `docs/dev/CONTROLS.md`
- Icons and fonts: `tools/icongen/`, `tools/import_icons.py`, `apps/editor/res/`, `apps/editor/res/ui_icons.h`,
  `apps/editor/res/stardraft_sdl.rc`
- Windows: `apps/editor/main_sdl.cpp`, `apps/editor/shell_sdl.inc`, `apps/editor/shell_sdl_win.inc`,
  `apps/editor/stardraft_sdl.manifest`, `apps/common/crash_win32.cpp`, `apps/common/file_types_win32.cpp`,
  `apps/common/install_win32.cpp`, `apps/common/instance_win32.cpp`, `apps/common/http_win32.cpp`,
  `apps/common/update_win32.cpp`, `apps/common/websocket_win32.cpp`, `apps/latest/`
- macOS: `apps/editor/mac_app_delegate.mm`, `apps/editor/mac_dist.mm`, `apps/editor/mac_dock.mm`,
  `apps/editor/mac_input.mm`, `apps/editor/mac_menus.mm`, `apps/editor/mac_window.mm`, `apps/editor/Info.plist.in`,
  `apps/editor/stardraft.entitlements`, `apps/quicklook/`, `apps/common/websocket_mac.mm`, `tools/ci/mac_dist.sh`,
  `tools/make_dmg_background.py`, `tools/make_icns.py`
- Linux: `apps/editor/sdl_xdg.inc`, `apps/common/desktop_xdg.cpp`, `apps/common/crash_posix.cpp`,
  `apps/common/update_posix.cpp`, `apps/common/http_curl.cpp`, `apps/common/websocket_posix.cpp`,
  `packaging/`, `cmake/linux_desktop.cmake`, `docs/dev/linux-packaging.md`, `tools/make_linux_icons.py`
- The next shell: `apps/next/`
- CI: `.github/workflows/`, `tools/ci/`, `docs/dev/DEVELOPING.md`
- Platform check: `apps/editor/core/core_check.cpp`

Other files of this area:

- `shaders/terrain.hlsl`: the whole map's terrain in one draw.
- `shaders/sprite.hlsl`: instanced sprites (units, doodad overlays).
- `shaders/solid.hlsl`: solid rectangles, lines and text glyph quads.
- `shaders/recolor.hlsl`: a mod's palette recolor over the drawn map.
- `shaders/downsample.hlsl`: box filter of a block-compressed atlas into an RGBA target.
- `shaders/palette.hlsl`: the SD tiles in the palette's colors, for the water and lava that move.
- `apps/common/wintypes.h`: the plain Win32 value types that the portable code uses.
- `apps/common/desktop_xdg.h`: the XDG desktop parts (Linux and the BSDs).
- `apps/editor/mac_app_delegate.h`: macOS: the app delegate.
- `apps/editor/mac_dist.h`: macOS: distribution (Quick Look, recent documents).
- `apps/editor/mac_dock.h`: macOS: the Dock.
- `apps/editor/mac_input.h`: macOS: input.
- `apps/editor/mac_menus.h`: macOS: the menu bar.
- `apps/editor/mac_window.h`: macOS: the document window.

## Tests

- `tools/tests/render_smoke_test.cpp` (device, pipelines, rectangles, lines and text offscreen; CI runs it on Linux with
  Vulkan on lavapipe), `tools/tests/terrain_render_test.cpp` (no tile grid zoomed out, every megatile in HD, HD2 and
  Carbot, each map in SD the same as the CPU, moving water and lava), `tools/tests/shadow_test.cpp`.
- `tools/render_bench.cpp` (speed), `tools/kpi.py` (the KPIs and their targets).
- `tools/tests/kit/` (each control and `text_codec_test`, `wintypes_test`), `tools/tests/map_preview_test.cpp` (Quick Look
  and thumbnailer picture), `tools/tests/platform_test.cpp` (self-update parts, the crash report's title).
- `tools/sdl_snapshots.py`: `start-scale2`, `map-tiles-grid-480-scale15`, `project-form-1600-scale2`,
  `project-form-2560-scale15`, `project-form-2560-scale2`, `assets-media-lists-scale2` (scale, and the icons' atlas cells in
  its output), `check-window`, `check-window-system`, `check-bundle`, `map-check-desktop`, `map-check-preview`, `map-water-moves`, `map-water-still` (RND-80). The output lines `stardraft_editor: icons ...` and `fonts ...` show the atlas and the fonts that a
  run used.
- `tools/sdl_window_test.py` and the CI job `linux-appimage-run` (a real window and the packaged program).

## Open questions

- `Face::Glyphs` still exists in `canvas.h`. On Windows the canvas loads Segoe MDL2 for it, and `icon_button.h` and the
  message box still mention glyph code points. RND-54 says no new symbol comes from a glyph font. The code does not say
  whether the old uses must go.
- The target of the KPI "Symbols from a font in the code" is 30, not 0. It is not clear whether 30 is the old count to
  reduce or an accepted number.
- `PRINCIPLES.md` gives 16 ms for a frame, and `targets.json` gives the targets of a step (a paint stroke step 8.5 ms, a
  zoom step 7 ms). No test fails when a single frame passes 16 ms.
