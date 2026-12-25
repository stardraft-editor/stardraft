# An interface for agents

`stardraft-cli mcp` is an MCP server: an agent such as Claude Code starts it and works on maps through it. It is in the
command-line program, so it needs nothing else. It offers the program's own commands and a native session in the StarDraft 2
beside it, which runs through StarDraft's own commands and renderer, without injecting desktop input. The rules are in
`docs/spec/services.md` (SVC-113 to SVC-123).

## Setup

Program options > Integrations has the maps folder. Set up Claude Code and Set up Codex add the server with one click (they run `claude mcp add`
or `codex mcp add`), and Manual setup copies the setup, for the way StarDraft is installed. By hand, for Claude Code, on Windows:

    claude mcp add --scope user stardraft "--" "C:\StarDraft\stardraft-cli.exe" mcp --workspace "D:\Maps"

On macOS the program is in the app (move StarDraft to Applications first):

    claude mcp add --scope user stardraft -- /Applications/StarDraft.app/Contents/MacOS/stardraft-cli mcp --workspace ~/Maps

On Linux, with the AppImage, with the Flatpak, and with a package or a build:

    claude mcp add --scope user stardraft -- ~/StarDraft-x86_64.AppImage stardraft-cli mcp --workspace ~/Maps
    claude mcp add --scope user stardraft -- flatpak run --command=stardraft-cli io.github.stardraft_editor.StarDraft mcp --workspace ~/Maps
    claude mcp add --scope user stardraft -- /usr/bin/stardraft-cli mcp --workspace ~/Maps

The Flatpak can use only folders in the home folder. When the AppImage or the program moves, copy the setup again. On macOS, a maps
folder in Documents, Desktop or Downloads needs the user's permission for the program that starts the agent (Terminal, Claude);
a tool's error says so when it is missing. A build with Visual Studio has the server when the target `stardraft_cli` is built too.

For Codex, the same with `codex mcp add stardraft` in place of `claude mcp add --scope user stardraft`. Other agents take the same program and words in their MCP settings (`mcpServers`: `command` and `args`).

| Option | |
| --- | --- |
| `--workspace <folder>` | The only folder that the agent can use, and where relative paths start (the current folder by default). |
| `--editor <program>` | The StarDraft 2 for the editor tools. Without it: `StarDraft 2.exe` beside `stardraft-cli.exe` (`stardraft` beside `stardraft-cli` on macOS and Linux). |
| `--no-editor` | No editor tools. |
| `--allow-build` | Also `project_build`, which runs euddraft and the project's plugins. |
| `--install <folder>` | Another StarCraft folder. |
| `--editor-args <JSON list>`, `--close-editor` | For tests: more words for the editor, and it closes with the server. |

The code: `apps/cli/mcp.inc` (the protocol and the tools), `mcp_files.inc` (paths, downloads, the editor's session),
`mcp_repair.inc`, `mcp_system.cpp`, and the tools' list `mcp_tools.json`.

## Security

The server gives an agent only what the user gave it:

- **The workspace.** Every file or folder an agent names, also in an operation (`copy_players`, `link_script`,
  `set_output`, `add_map`, `add_script`, `set_section`), is inside `--workspace` after `..` and links resolve. Network and device
  paths and file streams are refused. Put the maps the agent may read in the workspace.
- **Downloads.** HTTPS only, no credentials in the address, a direct connection (a system proxy is not used) to public
  addresses only (also after a redirect), at most 64 MiB, and never over a different file.
- **Code.** `project_build` runs euddraft and the project's plugins, so it is offered only with `--allow-build`.
- **The editor session.** The server makes a new private folder and a random key, and gives the key and the workspace
  in the editor's environment, not on its command line. Each request carries the key; three wrong keys end the
  session. The editor reads and writes a request's files only in the session folder, opens and saves maps only in the
  workspace, never writes over another file, and runs only listed commands. It waits while you use a dialog, drag or
  paint.
- **Your settings.** The managed editor reads your settings but writes none, keeps no recent files or last session,
  does not open your last session or project, and does not check for updates or send feedback.
- **No desktop input.** No tool clicks, types, moves the mouse, takes the focus or captures the screen.

Run `tools/mcp/smoke_test.py --cli <stardraft-cli>` to test the server; add `--editor-api-exe <program>` for the editor session
and its attack cases. It needs Python and `tools/mcp/requirements.txt`; the server does not.

| Workflow | MCP tools |
| --- | --- |
| Work on files autonomously | `map_search`, `map_download`, `map_new` or `map_generate`, then `map_open`, `map_get`, `map_apply`, `map_render`, and `map_save` |
| Work on the active editor map | `editor_map_open`, `editor_map_get`, `editor_map_apply`, `editor_map_render`, and `editor_map_save` |
| Repair starting-base mining regions | Review the map with `map_render`, then use `map_repair_pathing` |
| Explore the editor | `editor_state`, `editor_commands`, `editor_command`, `editor_view`, and `editor_select` |

`map_operations` lists the batch operations and their parameters. `editor_map_get` inspects the active map as the
user sees it, including unsaved edits, and returns a revision. Pass that revision as `expect` to a live batch, a
selection, or a save. The batch runs through the same operation dispatcher as `map_apply`, against a private
snapshot. The editor checks the revision again at commit and records the result as one undo step. Invalid batches,
dry runs, and stale commits do not change the live document. After a successful commit, use the returned revision
for the next action. Use `editor_command` with `edit.undo` and the current revision to undo one batch.

`editor_map_render` makes a PNG of the whole live map, its current viewport, or its selection. The Map workspace
uses map pixels for camera centers and terrain selection. `editor_commands` lists available menus and indicates
which commands have a direct native path. Settings with a check mark can take `checked` so a retry does not toggle
the setting back. Commands that need a dialog or a separate workflow are listed without this native path.

Live batches currently target standard, non-shared maps without an editable layer stack. The headless workflow
supports ordinary file-based editing of layered maps with the CLI's documented save behavior. See
[CLI operations and layer behavior](CLI.md).

## Starting-base pathing repair

`map_repair_pathing` takes a saved `.scx` or `.scm` and a new output folder. Use a CLI build with
`pathing-repair` support. Relative paths are resolved from the server workspace.

The tool finds covered candidate tiles for the resources within 350 pixels of each placed start.
Use `map_render` to check the inferred formations and review terrain before adding optional
`exposed_areas`. These and `protected_areas` use inclusive zero-based `[left, top, right, bottom]`
tile rectangles. Keep ramps, bridges, narrow crossings, and their approaches outside the exposed
rectangles. The tool excludes explicit protected rectangles and StarDraft-protected tiles from
all edits. New blocked minitiles within 15 tiles of a spawn must be under a resource collision
footprint.

The native search recomputes whole-map regions and uses one SCV/Command Center profile. It tries
covered edits first, searches combinations, and prunes removable tiles and pairs while keeping the
modeled scores. The search is bounded. Review the reported scores for unresolved splits. Treat the
result as a model check until the mining behavior is tested in-game.

The server checks the saved map and compares ground distances, reachable bases, and pathing problems
against the source. It publishes only a validated copy, the tile plan, verification JSON, and
two PNGs. Both PNGs are also returned as MCP image content. Display them inline in the handoff.
Allow at least 270 seconds in the MCP client's tool timeout for larger searches. The native search itself
has a 240-second deadline when called through MCP.

To test a real-map handoff, pass `--repair-request path/to/request.json` to `tools/mcp/smoke_test.py`.
The request supplies `map` and any reviewed rectangles. The test makes its own temporary output folder.

## Original design

## The goal

An AI agent (or a script) can do everything that a user can do in StarDraft 2, on Windows, macOS and Linux, with the
same rules as the UI: the same checks, the same undo steps, the same saved files.

## The design

Use the pattern of the Google Docs API, not the UI:

- **Get**: the open map, project or trigger set as JSON: the units, doodads, sprites, locations, a summary of the
  terrain, the players and forces, the triggers, the briefings, the Data edits, the project's scripts.
- **Batch update**: a list of named operations that apply together as one undo step, for example
  `place_unit {type, player, x, y}`, `move_units {ids, dx, dy}`, `paint_terrain {terrain, points, brush}`,
  `set_location {id, left, top, right, bottom}`, `set_dat_field {table, entry, field, value}`,
  `add_trigger_block {trigger, block, args}`, `set_player {player, controller, race, force, color}`, `save {path}`,
  `build`. Each operation names its target by id and its positions in map units: no mouse and no screen pixels.
- **Concurrency**: an update can give the change number that it expects; when the document changed in between, the
  update is refused.
- **One layer for the UI and the agents**: the UI's edits go through the same named operations. A click and an agent's
  operation then have the same checks, undo and results.
- **The transport**: `stardraft --serve` reads one JSON request for each line on stdin and writes one JSON answer for
  each line on stdout. A small MCP server (Python, in tools/) starts it and gives its operations to agents as tools.
  No window and no GPU: the map and project library (src/, include/stardraft/) runs without them.

## What is there already

- The library has about 200 edit functions with no UI (`include/stardraft/editor.h`, `triggers.h`, `dat_edit.h`,
  `dat_extras.h`, `eud_project.h`, `euddraft.h`). Tests use them with no window (`tools/tests/editor_test.cpp`,
  `save_check.cpp`, `trigger_test.cpp`, `dat_test.cpp`).
- The command layer: about 130 command ids (`apps/editor/core/ids.inc`), 21 of them with names
  (`registerMapCommands` in `core/map_commands.inc`), and the gray rules (`sdlEnabled` in `sdl_menus.inc`).
- The snapshot test harness (`main_sdl.cpp`, `sdl_menus.inc`, `sdl_shot_state.inc`, `sdl_soak.inc`,
  `tools/sdl_snapshots.py`) drives the real UI with keys, clicks, commands and dialog answers, and prints the state
  after each input. It is a good test aid for the new layer, but it is one-shot, its state is text, and it needs a GPU.

## The work

1. The operation layer: the list of operations for each area (map objects, terrain, locations, players and forces,
   map properties, triggers, classic triggers, briefings, Data tables, strings, buttons, requirements, the project,
   Build), each a function on the library or the core with one undo step. Some edits are applied today only in page
   code of the SDL program (`sdl_map_pages.inc`, `sdl_briefing.inc`, `sdl_data.inc`): move them into the core first.
2. Get: the JSON form of each document, with stable ids for units, doodads, sprites, locations and triggers.
3. `--serve`: the request loop, the JSON answers, the errors, and the wait for work that runs on a thread (Build, the
   pathing analysis).
4. The MCP server and its tool list.
5. Move the UI's edits onto the operations, area by area, and test that the UI and an operation give the same map.

Size, rough: a first version (get, save, the map objects, locations, terrain, players, `--serve` and MCP) is about a
day of work; all the areas are a few days.

## Risks

- The program's state is one session with globals (`gState`, `gDocs`, `gActive`, `gWorkspace`, `gTE`, the Data
  state). The operation layer must work on a document by its id, not on what the UI shows.
- Some commands mean different things in each workspace and mode (Paste in the map waits for a click). The operations
  must be explicit.
- Game data: the library needs a StarCraft install (CASC) to open maps.
