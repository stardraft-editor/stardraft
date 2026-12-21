# StarDraft 2 feature showcase: the plan

Updated 2026-12-13 for release 0.9.5 (master 80a1bbdf). The script is SCRIPT.md (17 categories, 198 features, 345
scenes, about 35 minutes of video); the tool is tools/video_cards/showcase.py. Nothing is generated yet, apart from the
01 test render of 2026-12-11 and the feature cards (cards/<id>.png).

What changed on 2026-12-13 (section 6 has the check):

- 04 is "Make new maps": the New page took the place of the Generate map page. 14 features, 9 of them new (the page,
  Terrain fields, Bases, Randomize and go back, Zoom the preview, Remix with a map's tiles, Image as tiles, Start from
  a copy, Seed codes); Generate with rules, Melee/Scenario/RPG and Add features are gone with the old page.
- New features: 05.20 Randomize mineral fields, 05.21 Copy position, 08.05 Measure line, 09.06 Weapons of a map, 09.11
  Map format, 11.05 Timers, 16.06 Drawing areas, 16.07 Recent changes.
- Rewritten: 01.15 Remix brush (no selection needed, Remix fill is gone), 02.09 Tiles list (zoom), 03.03 and 03.07
  (rotation and copy options), 07.04 Display card and 07.13 Map content (View > Display took the place of Overlays),
  08.04 Measure terrain area (brush, rectangle, polygon), 16 (Invite in the top bar, for every build).
- About 60 names follow the program's new texts (commands have no article: Add action, Add heading, Find command,
  Decorate terrain, Convert map to project, Unit list, Allow stacking, Help > Release notes).
- 17.02 New map is gone (04.01 shows the page), so 17.03 to 17.11 are now 17.02 to 17.10.

Goal: show every feature of the program. Each feature gets a short card and a short video of the real program. The
website's Features section shows them by category, in place of the screenshot carousel; the videos of a category
stitch into a category video, and the `tour` features into a tour video for YouTube.

## 1. Format

| Part | What | Size |
|---|---|---|
| Feature card | The feature's name, one line (Card), New or Experimental. In the video it is the first 1.8 s, with no picture. On the page it is HTML: the still, the name, the line, the tags. | name at most 30 characters, line at most 80 |
| Feature video | The card, then 1 to 3 scenes with caption bars. No end card, no sound. Muted loop on the page. | 1600 x 1016, 5 to 20 s, H.264, under 1.5 MB |
| Scene | One thing the feature does, with one caption. | 3 to 6 s, caption at most 48 characters |
| Still | One picture for each feature (named in the script): the result, with no caption. It is the card's picture on the page and the video's poster. | 1600 x 1016 PNG and WebP |
| Category video | The category's title card (its 3 chips), then its feature videos in order. | 1 to 4 min; a short category is not padded |
| Tour video | Intro card, the features tagged `tour` by category and number (55 of them, about 10 min), end card with stardraft.app. | YouTube |

Rules for the texts:

- One feature is one idea that a user would look for by name. A feature that needs more than 3 scenes is two features.
- The Card line says what the user gets, in one or two short sentences. It does not repeat the name, and it promises
  only what the scenes show.
- A caption says what happens on the screen, in the words of the program's menus. Keys are key caps: `[Q]`,
  `[Alt]+click`, `[Ctrl+Shift+E]`. No full stop at the end. No praise.
- Words: "select" (not pick or choose), "custom terrain" (not stamp), the names that the program shows for tools,
  menus, blocks and options. Captions tell what is seen, not what is heard (the videos have no sound).
- No caption or card names a mod (the Mod support category says "the mod").

The look is the release videos' (tools/video_cards: dark #0c0e11, accent #5ce096, Chakra Petch titles, IBM Plex text,
the logo, the isometric grid).

## 2. The script, the tool and the files

SCRIPT.md is the one source: the cards' texts, the captions, what each recording does, the map, the still.

| Command | What it does |
|---|---|
| `showcase.py check` | The limits of section 1, the numbering, the tags, the map names. Run it after each change of the script. |
| `showcase.py list [--category NN] [--tag new] [--todo]` | The features with their state: to do, recorded, video, done. |
| `showcase.py demos [id...]` | A demo JSON skeleton for each scene with none (the caption is in, the steps are to write). |
| `showcase.py card <id> <out.png>` | The feature's card. |
| `showcase.py build <id>... \| --all` | The card and the recorded clips become out/<id>.mp4. |
| `showcase.py still <id> <frame.png>` | A frame becomes stills/<id>.png and stills/<id>.webp. |
| `showcase.py category <NN>` | The category's title card and its features' videos become out/NN.mp4. |
| `showcase.py json <out.json>` | The categories and features, with each one's video and still, for the website. |

`--dir <folder>` puts the recordings and the videos in another folder (a test run).

Tags: the audiences `melee`, `ums`, `eud`, `mods`; the states `tour` (in the tour video), `new` (not in a release
yet, or new in the last one), `experimental`, `needs-mod` (the mod must be loaded), `network`, `windows`.

Files. The maps are in tools/video_cards/showcase/maps; the others are under research/showcase (not in git; see
section 10):

| Path | What |
|---|---|
| maps/ | The maps of section 3. |
| `<id>/<n>.json` | The demo of scene n: the steps of tools/demo_video.py (its docstring has the step format; tools/video_cards/showcase/demos/a-brushes.json is a filled example). A step's `text` is the caption from that step on; it is not typed. `"draw_captions": false`. One demo may record all scenes of a feature; then only 1.json is needed. |
| `<id>/<n>.mp4`, `<n>.captions.tsv` | The recording: `python -I tools/demo_video.py <exe> <id>/<n>.json <id>/<n>.mp4`. |
| `out/<id>.mp4`, `out/NN.mp4` | The feature videos and the category videos. |
| `stills/<id>.png`, `.webp` | The stills. |

## 3. Maps

One small set of maps, made once, so that the videos look like one program session. All are made for the showcase or
are the project's own sample maps; none is another author's map, so every frame can be published.

| Name | What it must have |
|---|---|
| blank40 | Jungle, 40 x 40, all Jungle. `stardraft-cli new blank40.scx --size 40,40 --tileset jungle --terrain Jungle` |
| plateau40 | blank40 with a Filled diamond plateau of High Dirt (straight edges), a ramp, a lake, a Dirt road, patches of Dirt, a few trees. A copy of it open in a second tab for 02.03, 02.08 and 17.02. |
| sym40 | blank40 with 4 brushes set and a plateau in each corner. |
| melee64 | A 2-player 64 x 64 map: two mains, naturals, mineral lines; Marines, Zealots and a Lurker of 3 players; 12 Zerglings beside 4 Zealots (08.06). |
| ladder | A 4-player 128 x 128 melee map made for the showcase on the New page (Noise, Mirror both, Bases: 4 players, 2 expansions), then finished by hand. Recorded zoomed in on one main, its ramp and its natural. A tight wall-in and a one-tile pocket for 08.08 and 08.09. |
| space40 | Space Platform, 40 x 40, two platforms. |
| umsmap | The project's sample UMS map: locations (three that overlap, one used by 3 triggers), about 40 triggers with comments and "boss" in some, a briefing with a transmission, sounds, strings (one not used). |
| probe | A classic map for Dynamic triggers, with the LangUMS sample defend-the-probe.l beside it. |
| ashen | The AshenCrown sample EUD project: a custom hero, .dat edits, triggers (one with a loop over all units, one with a value out of range in a copy for 12.16 and 12.19), two music tracks, a dot image, a saved epTrace report. |
| modmap | A map of the mod, opened with the mod loaded. Never in a repository. |
| none | The start page, with only the maps above in its recent list. |

Other files to have ready: a continent picture (04.09, 04.10), a map to remix (04.07: ladder; 04.08: a hand-tiled map
made for the showcase, not another author's), an EUD Editor 2 project (14.03), a protected map (14.09), a text file
with tab-separated cells (13.13: the paste comes from a text editor, not a spreadsheet program).

## 4. Recording rules

The program and the desktop:

- Record a build of master as stardraft-testing.exe. Never close or drive the user's StarDraft 2.exe.
- A recording moves the mouse and types, and it stops when someone uses the mouse or the keyboard. Record only when
  the user says the desktop is free; say before each batch that it starts.
- The program runs with a settings file of its own (the demo tool does this), in English, dark theme, default accent.

What must not show (check every take's contact sheet for it before `build`):

- No personal name or path: the maps are in a folder with a neutral path (for example C:\showcase), file dialogs
  open there, the recent list has only the showcase's maps, tab names and status lines name only those files.
- No address of a local server. Category 16 is recorded against the hosted service (collab.stardraft.app, the
  default of Program options > Collaboration). The second person is tools/collab_demo_peer: it joins from the invite
  link and moves its cursor, chats, pings, paints and places units by a script, so one desktop records both. Give it
  a neutral display name. An invite link in a frame is no secret after the session ends; end the session after each
  take.
- Nothing is sent: Report feedback is opened and closed; the SCMSCX search is the only network use.

What makes a scene good (learned from the 01 test):

- The real program, the real menus, cropped to the window, `draw_captions: false`, short holds.
- Small maps, so that the fit zoom is large: a 40 x 40 map fits the map view at 67%, a 64 x 64 map only at 42% (too
  small to see). On a large map, zoom in on one part first.
- Brush sizes are isometric cells: size 1 is about 4 tiles wide, size 2 about 8. Use size 1 for roads and details,
  size 2 for plateaus.
- Compose each scene as a real map part, not as test strokes: a high-ground main, a ramp, a road away from it, gravel
  only at the cliff base, a lake in open ground. Plan it on a sketch in tile coordinates first.
- Select terrains and units with the Q quick picker (type the name, Enter). A click into the palette's search box
  does not get the keyboard, and the list moves after each selection.
- Remix brush: with no selection it paints like the whole map; a reference selection must be 8 x 8 tiles or more.
  The brush is in the Spray button's group. A stroke takes seconds: cut to its start (the bar) and its result.
- New page (04): every change makes the preview again, and Remix takes about 8 s for 128 x 128. Change one setting
  in a scene, and cut the wait. Bases need a symmetry (Add bases selects one). Use a seed that gives a good map, typed
  into Advanced > Seed before the take, so that a take can be made again.
- Symmetry is in each mode's tool strip (the symmetry button, Brushes, the ... menu); More symmetry options opens
  the Symmetry options card.
- The Display card and the other cards open at the top left of the map: keep the scene's subject right of them.
- Terrain overlays show one at a time: a new one replaces the one that is on.
- Ramps need a straight cliff edge: make the plateau with the Filled diamond (Shift+Z) and put the ramp on one of its
  edges. A hand-painted plateau has no straight edge, and the Ramp tool then places nothing.
- The Ramp tool is in the Bridge button's group: click the Bridge button, click it again, then the second icon.
- No Magic wand move of a plateau: it leaves loose cliff pieces. Move the lake.
- Whole-map Fill is slow (it paints for many seconds): fill only enclosed areas.
- Windows and pages (Data, Triggers, Program options): one change in each scene, with the mouse resting beside the
  value for a moment before and after, so that the eye finds it.
- A scene that waits on the program (a Remix stroke, the mining simulation, a build, the restart for a language) is
  cut to its start and its result, as two clips. Build once before recording 12.19, so that euddraft is there.

## 5. Categories

The audience is the category's main one; a feature's own tags say who else it is for.

| No. | Category | Features | Main audience |
|---|---|---|---|
| 01 | Paint terrain | 15 | melee, UMS |
| 02 | Select, copy and reuse terrain | 10 | melee, UMS |
| 03 | Symmetry | 8 | melee |
| 04 | Make new maps | 14 | melee, UMS |
| 05 | Units, doodads and sprites | 21 | melee, UMS |
| 06 | Locations, fog and layers | 7 | UMS |
| 07 | See the map | 15 | melee, UMS |
| 08 | Measure and balance | 10 | melee |
| 09 | Map settings | 11 | UMS |
| 10 | Classic triggers | 9 | UMS |
| 11 | Dynamic triggers | 7 | UMS |
| 12 | EUD triggers | 21 | EUD |
| 13 | Game data | 18 | EUD, mods |
| 14 | Projects and assets | 9 | EUD, UMS |
| 15 | Mod support | 6 | mods |
| 16 | Make maps together | 7 | melee, UMS |
| 17 | The program | 10 | all |

## 6. How the script was checked, and what is left to check

Checked on 2026-12-12:

- Against the source of master (4b0c3697): each feature for whether the program offers it in public builds, and for
  the names of its menus, tools, options, blocks and keys. About 65 features were corrected (for example: Use as
  remix reference, Brushes and not Turns, File > New > Generated map, Tools > Simulation > ..., one terrain overlay
  at a time, Display text, Debug mode), campaigns were dropped and 7 features were added. Where the help page of the
  keys (docs/help/keyboard-shortcuts.md) and the source differ, the script follows the source. The keys that the
  help page does not list were looked up in keymap.inc: Ctrl+Shift+M, Ctrl+Shift+R, Shift+F, F11, H and J (Bridge
  and Ramp), Alt+Left in the generator, Ctrl+wheel in a palette, Alt+click on the minimap (ping), Shift+drag for an
  inverted location. The help page needs these added (a follow-up, not part of the showcase).
- By a second reader, for the texts: card lines that only listed things or promised more than the scenes show,
  scenes too long for 6 s, features that showed the same thing twice, the words of section 1.
- The tool: every command ran on the 01 test clips (card, build, still, category, list, demos, json).
- Against the running program, off screen (tools/sdl_snapshots.py with the testing build of 2026-12-10, no window):
  the menu dump (`--check menus`) has every menu path and key that the script names, and snapshots of the Generate
  map page, the Assets page, Classic triggers with Quick add, the pie palette, the terrain mask, symmetry, the map's
  right-click menu, Export map image and the project import show the names that the script uses. Use the same
  harness to look at a page before writing its demo: it does not take the desktop.

Checked again on 2026-12-13, after release 0.9.5 (103 commits on master since the first check):

- Against the source of master (80a1bbdf): every category, for the names that changed and for what is new. The
  program's own texts (apps/editor) decide where the spec, the help pages and the changelog differ; several of those
  are behind (the help page of the keys, getting-started, parts of docs/spec/shell.md and docs/dev/CONTROLS.md).
- Against the running program, off screen (the testing build of 2026-12-13): the menu dump has every menu path
  that the script names, and snapshots show the New page (Noise with Bases, Remix), the Measure card and the
  symmetry row of the tool strip as the script describes them.
- Still left out after the check: campaigns (the start page's Campaign project card says "Coming later", and there
  is no File > Campaign).

Not checked: each scene played through with the mouse, and how long it takes. That is the recording itself, and it
needs the desktop. Check these while writing each demo JSON:

- The places of the buttons (the demo steps click window coordinates).
- Not confirmed in the source, so look first: "Drag while pasting" in 05.12, the speed steps of the simulation bar
  (08.03), the Preview and Raw labels of 09.08, the Build time column of 09.05, how 16.05's Set edit and 16.07's
  Recent changes look in the session pop-out.
- 16 Make maps together: see section 4. It is experimental; 16.01 and 16.02 are in the tour.
- 15 Mod support needs the mod installed.
- 14.07 epTrace needs Windows, administrator rights and a game session; the report is made before the recording.

## 7. Left out, with the reason

- Immersive mode: hidden until unlocked in About; a showcase would give it away.
- Campaigns: not offered yet (the Campaign project card is gray, "Coming later"), though 0.9.5's changelog names
  decisions and Build the campaign. Add a category when the card opens.
- The old Generate map page's features (rules for bases and paths, Melee / Scenario / RPG, Add features with pins):
  taken out of the program on 2026-12-12 with the page.
- AI Scripts workspace: not finished.
- Timing blocks (After a delay, Every so often) and classic batch triggers: not offered in the program now.
- Ramp and bridge mapper, Try to repair the ISOM: tools for the mod's team, not for map makers.
- Hyperion plugin: experimental, no demo map.
- Windows, macOS and Linux; stardraft-cli: nothing to record. One line of text each in the Features section.
- Crash reports, the graphics driver choice, file type registration, Quick Look on macOS, overlay colors: settings
  with nothing to show. One line each in the "The program" text, no video.
- Candidates for later features, found in the checks: Symmetry options' Opposite corners and Mirrored rotations,
  layer opacity and Flatten, Table view's Columns and CSV import, mining boost searches, local input blocks; from
  0.9.5: the session's Make host and Reset links, triggers read-only in a shared map, Animate sprites, the key
  conflict's Use here in Keyboard shortcuts, the recent list's right-click menu, a unit's wireframes, Find command
  for options, the Fix of Dynamic triggers' Player 8 warning.
- Not on master yet (other branches on 2026-12-13): the fog of war overlay for each player, the colored flash of
  another person's changes, EUD Editor 3 import. Add them when they are merged.

## 8. Website

The site is in the stardraft repository (website/), published at https://stardraft.app with the help pages.

- Hero: the title and the buttons; a 20 s loop of the best scenes takes the place of the carousel.
- "Features" section after "Who it is for": a tab for each category. A tab shows its features as a grid of cards
  (still, name, one line, tags). A click on a card plays its video in place; the next card's video follows.
- A filter row over the grid: Melee, UMS, EUD, Mods, New. It uses the tags. Experimental shows as a mark on the card.
- A link to each feature: stardraft.app/#feature-01.08, for the release notes, Discord and the help pages.
- Each persona card links to its filter.
- Data: `showcase.py json website/features.json`; website/build.py makes the section from it and copies out/*.mp4
  and stills/*.webp to the site's assets.
- Korean: the page's texts (names, card lines) in Korean from the first day, from a SCRIPT.ko.md with the same ids
  (name and Card only). The videos stay English at first. Korean videos (`<id>.ko.mp4`, the card and the caption
  bars rendered from Korean captions in SCRIPT.ko.md) are a second pass; the recordings are reused.
- Weight: stills as WebP (about 60 KB each, loaded as the tab opens), a video only when its card is clicked.

## 9. Production order

1. The user reads SCRIPT.md: the feature list, the names, the card lines, the `tour` selection.
2. Make the maps of section 3.
3. One feature end to end as the test: 01.08 Ramps and bridges (demo JSON, record, `build`, `still`). Review the
   length and the look, and change section 1's numbers if they are wrong.
4. The `tour` features (55), by category. They make the tour video and fill every tab of the website.
5. The other features, by category: 04, 16, 08 and 11 first (the newest work), then the rest. The 0.9.5 release
   video (docs/user/images/0.9.5/whats-new.mp4) shows the New page, Bases, Remix and a shared session: its demos are
   the model for 04 and 16, with the showcase's maps and captions.
6. Website: the Features section, Korean texts.
7. Category videos and the tour video; the user uploads the tour to YouTube.

A feature is done when: `list` shows it as done (the video and the still exist); the video is 1600 x 1016, 5 to 20 s
and under 1.5 MB; its captions are the script's; the contact sheet of each take was checked for section 4's "must not
show". The user approves each category before its videos go to the website or into a category video.

The 01 test render (research/showcase/01/01-paint-terrain.mp4, 41 s) has usable takes for 01.01, 01.03, 01.05 and
01.07; they need a new cut for each feature, or a new recording on plateau40.

## 10. Where the files live

tools/video_cards/showcase/ (in git) has SCRIPT.md, this plan, the maps made so far (maps/) and a filled example
demo (demos/a-brushes.json). The tool reads the script and the maps from there.

research/showcase (not in git) has what the tool makes: the demos (`<id>/<n>.json`), the recordings, the cards, the
videos, the stills and features.json. A new checkout starts with an empty one; `--dir` names another folder. The
videos and stills go to the website, not into git. A finished demo that is worth keeping goes to demos/.
