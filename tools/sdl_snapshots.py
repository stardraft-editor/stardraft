#!/usr/bin/env python3
"""Snapshots of the SDL program (apps/editor/main_sdl.cpp): one run for each workspace and dialog, with no window.

usage: python3 -I tools/sdl_snapshots.py --exe <stardraft> --out <folder> [--install <folder>] [--map <map>]
                                          [--project <project>] [--only <name>,...] [--scale <s>] [--jobs <n>] [--list]

Each run is `<exe> [map] --snapshot <out>/<name>.png <args>`, with SDL_VIDEODRIVER=offscreen when it is not set
(not on macOS: there the offscreen driver gives no GPU device).
A run passes when it exits with 0 and writes a PNG that is not empty and not one flat color. The PNGs, each run's
output (<name>.txt) and a summary (summary.txt) go into the --out folder. The script exits with 1 when a run fails.
--jobs <n>: n runs at the same time (default 1). Each run has its own files in --out (its PNG, its output, its new
folders); the files that runs share ({wav}, {release}, the settings files) are written once, before the runs start.
Each run prints its output when it ends; summary.txt has the cases in their order.

A case that needs the game data runs only with --install; one that needs a map, only with --map (and --install);
one that needs a project, only with --project. The others run everywhere (CI has no game data).

Did a change break something? With the game's files (about 5 minutes):
  python3 -I tools/sdl_snapshots.py --exe <stardraft> --out <empty folder> --install <install> --compare --jobs 4
--compare: the map and the project of tools/tests/data/snapshots (made with stardraft-cli: no game content), and the list
known_failures.txt there: the cases that fail on that map without a change (most need a map that comes with the game). A
known failure does not count; a new one runs once more alone, and the script exits with 1 when it fails again. The end
says which cases are new failures and which known ones pass now (take those out of the list). --write-list writes the list again.
--no-game-files: the cases of no_game_files.txt there, which pass with that map and project and no game files (CI).

To add a case: add a line to CASES. Pass only options that main_sdl.cpp reads (its argument loop in main()). In a
case's options, {map}, {project}, {install} (the --install folder), {maps} (the game's maps folder in it), {root} (the repository), {out} (the --out folder),
{newdir} (a new empty folder in --out), {kodir} (a new empty folder in --out with Korean letters and spaces in its
name), {wav} (a short sound that the script writes in --out), {musicwav} and {dotpng} (a music track and a dot image for the Assets cases), {wirepng} (a picture for a wireframe), {photojpg} and {photopng} (a JPEG, and an opaque PNG like a photo), {e2s} (an EUD Editor 2 project of --map: IMPORT_E2S), {timers} (a project of --map with timers and no EUD Turbo: write_timer_project), {buttons} (one with a trigger that replaces a button: write_button_project), {snapmap} (the map of --compare), {release} (GitHub's answer for the newest release, with a
download for each system: RELEASE_JSON), {htmlpage} (the HTML view's test page HTML_PAGE, with its image), {oldsettings} (the settings file of an older release), {keyssettings} (saved keys, two of them fixed keys), {nosnapsettings} (a settings file with
Options > Units > Snap buildings to tiles off), {setting:<name>=<number>,...} (a settings file with only those settings),
{knownchoices:<type>=<codes, with commas>} (a settings file of a version whose list of that type has only these choices)
and {legacyhive} (Windows: a registry file with the settings of the releases before the settings file) are paths, and
{script:<name>} is the path of the input script SCRIPTS[name] (main_sdl.cpp's --script), written into --out with the
same paths in it. A run also fails when its output has "(WRONG)", or when the
case's function in CHECKS finds a problem in its output.
"""

import argparse
import base64
import hashlib
import json
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import zlib
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The map, the project and the lists of --compare and --no-game-files.
TEST_DATA = os.path.join(ROOT, "tools", "tests", "data", "snapshots")
KNOWN_FAILURES, NO_GAME_FILES = os.path.join(TEST_DATA, "known_failures.txt"), os.path.join(TEST_DATA, "no_game_files.txt")


def made_folder(path):
    os.makedirs(path, exist_ok=True)
    return os.path.abspath(path)


def read_list(path):
    """The case names in a list file (one on each line; # starts a comment)."""
    if not os.path.exists(path):
        return set()
    with open(path, encoding="utf-8") as f:
        return {line.split("#")[0].strip() for line in f} - {""}


def write_list(path, names):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Written by tools/sdl_snapshots.py --write-list.\n" + "".join(n + "\n" for n in names))


def needs_of(name):
    return next(n for c, _, n in CASES if c == name)


# The Screens page of a new mod, with the main menu and its pictures there.
NO_LOADER = {"mod-effects-change-start", "mod-screens-start", "mod-screens-start-anyway"}
SCREENS_PAGE = ["--gamemod", "{newdir}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4

# (name, arguments, needs): needs is "" (nothing), "data" (--install), "map" (--map and --install) or "project".
# Dialog sizes are those of the dialogs on Windows at scale 1 (a map's dialog sets its own size).
WORKSPACES = ["map", "data", "triggers", "assets", "project", "briefing", "files", "aiscripts", "props", "players",
              "classictriggers", "classic"]  # main_sdl.cpp, kWorkspaceNames
MODES = ["units", "terrain", "doodads", "sprites", "locations"]  # main_sdl.cpp, --mode
CRIGNEW = ["--cmbw", "--size", "1600x1000", "--workspace", "classictriggers", "--key", "T", "--key", "Esc", "--key", "Q"]  # a new map's trigger, and Quick add

# Dynamic triggers: the tour example imported (Import a .l file).
DYN_TOUR = ["--workspace", "classictriggers", "--click", "240,114", "--click", "400,154",
            "--pick", "{root}/tools/tests/data/langums/examples/e_blocks_tour.l", "--wait", "300"]
# The Campaign page of a new mod, and time for its pictures (a worker reads them).
FILES = ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type"]
STORY = ["--gamemod", "{newdir}", "--workspace", "briefing", "--size", "1900x1150", "--wait", "1500", "--wait", "500"]
LONG = ["--wait", "3000", "--wait", "2000"]
INTRO = STORY + ["--click", "585,157"]  # the tab Intro
# A mod that changes the marine's hit points and build time and the hydralisk's armor, then its Campaign page.
LENS = ["--gamemod", "{newdir}", "--data", "units:0", "--box", "0", "--click", "620,259", "--type", "50", "--key", "Enter", "--click", "620,809", "--type", "300", "--key", "Enter",
        "--click", "240,153", "--type", "hydralisk", "--click", "240,188", "--click", "620,337", "--type", "3", "--key", "Enter", "--click", "31,191"] + LONG
LENSPICS = ["--gamemod", "{effectmod}", "--data", "interface:0", "--box", "0", "--wait", "500", "--drop", "{wirepng}", "--wait", "500", "--click", "31,191"] + LONG + ["--click", "250,159"] + LONG
LENSSCREEN = ["{screenmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0", "--click", "250,159"] + LONG
LENSEXT = ["--gamemod", "{newdir}", "--data", "weapons:0", "--box", "0", "--size", "1500x2600", "--click", "200,188:Menu4", "--click", "95,116", "--wheel", "1000,2000,0,-40",
           "--wheel", "640,904,0,-1", "--click", "640,930", "--type", "Ghost", "--key", "Enter", "--click", "31,191"] + LONG + ["--click", "250,159"] + LONG
LENSFULL = LENS[:12] + ["--click", "240,188"] + ["--key", "Down"] * 205 + ["--click", "31,191"] + LONG + ["--click", "250,211", "--click", "788,157"] + LONG + ["--click", "900,229", "--wait", "500", "--click", "240,250", "--wait", "500"]
# The same page of a mod with a mission list of its own; a question gets its first button.
AICE = ["--gamemod", "{aicemod}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150"]
SOUNDKO = ["--gamemod", "{newdir}", "--data", "sfxdata:5", "--box", "0", "--size", "1500x900", "--click", "776,158:Pick8", "--click", "602,305", "--type", "9", "--key", "Enter"]
LANGMOD = ["{langmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0"]
LISTMOD = ["{listmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0"]
# The Settings tab of the first Terran mission, in a mod with settings of every kind: the mission has none, or some of its own.
MISSET = ["{setmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0", "--click", "250,211", "--click", "717,157", "--wait", "500"]
EFFECTS = ["--gamemod", "{effectmod}", "--workspace", "project", "--size", "1300x1250", "--click", "243,196"]
CHANGE = ["{changemod}" if x == "{effectmod}" else x for x in EFFECTS]
VALEFF = ["{valuesmod}" if x == "{effectmod}" else x for x in EFFECTS]  # unit effects that ask for saved values (SCR-334)
VALMIS = ["{valuesmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0", "--click", "250,211", "--click", "717,157", "--wait", "500"]
MISOWN = ["{missionmod}" if x == "{setmod}" else x for x in MISSET]
# The tab Saved values of the Mod page, with two of them: a number, and an on/off value. Then the Campaign page.
VALUESTAB = ["project" if x == "briefing" else x for x in STORY] + ["--box", "0", "--click", "483,196"] + LONG
VALUES = VALUESTAB + ["--click", "243,246", "--type", "Marines rescued", "--key", "Enter", "--click", "243,276", "--type", "Easy mode", "--key", "Enter"]
VALUESON = ["--click", "199,271:Pick1", "--click", "303,271", "--wheel", "323,241,0,1"] + LONG
VALUESGO = VALUES + VALUESON + ["--click", "31,191"] + LONG
FITMOD = ["{fitmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0"]

# A new EUD project, its map in Elements mode at about 150%.
ELEMENTS_MAP = ["--newproject", "{newdir}", "--mode", "elements"] + ["--key", "+"] * 9
# A menu at 100%: a ready-made element starts fixed to the player's screen.
ELEMENTS_SCREEN = ["--newproject", "{newdir}", "--mode", "elements", "--key", "+", "--key", "+", "--key", "+", "--click", "285,498:Pick0", "--click", "900,480", "--type", "main", "--key", "Enter"]
CASES = [("start", [], "")]
# No StarCraft install found (--noinstall: no search): the start page's banner asks for the folder. --pickinstall gives
# Browse's folder dialog an answer: a folder with no game data (the banner says so and stays), or the install (the game
# data opens and the banner goes; a snapshot saves no setting). "found": the folder that the search finds.
CASES += [
    ("start-noinstall", ["--noinstall"], ""),
    ("start-noinstall-nodata", ["--noinstall", "--pickinstall", "{root}"], ""),
    ("start-noinstall-pick", ["--noinstall", "--pickinstall", "found"], "data"),
    # The banner's Modded StarCraft folder (--pickmod: its folder dialog's answer): a mod's folder (Cosmonarchy's, or its
    # Starcraft folder) makes the mod ready (its map card first, the banner goes); StarCraft's own folder opens the game
    # data; a folder with neither: the banner says so and stays. The StarCraft folder button takes a mod's folder too.
    ("start-noinstall-mod", ["--noinstall", "--pickmod", "{cmbwinstall}"], "cmbw"),
    ("start-noinstall-mod-sub", ["--noinstall", "--pickmod", "{cmbwinstall}/Starcraft"], "cmbw"),
    ("start-noinstall-mod-game", ["--noinstall", "--pickmod", "{install}"], "data"),
    ("start-noinstall-mod-none", ["--noinstall", "--pickmod", "{root}"], ""),
    ("start-noinstall-pick-mod", ["--noinstall", "--pickinstall", "{cmbwinstall}/Prerelease"], "cmbw"),
    # The banner's Browse is a Tab stop: Tab comes to the page after the window's bars (the menu bar, the top bar, the
    # tabs, the rail), goes through Browse and the cards and on to the Log's bar; Shift+Tab back; Left and Right from
    # Browse go to a card (each --key line says where the page's keys are).
    ("start-noinstall-keys", ["--noinstall"] + [a for k in ["Tab"] * 11 + ["Shift+Tab"] * 4 + ["Tab", "Right", "Shift+Tab", "Left"]
                                                for a in ("--key", k)], ""),
    # Scale 2 (a Retina display of macOS, or 200 % on Windows): the small text (the rail's labels, captions, table
    # headers) is two thirds of the UI text, as at scale 1.
    ("start-scale2", ["--scale", "2", "--size", "3200x2000"], ""),
    # The recent maps as a grid of up to 4 rows ({recentgrid:<rows>}: a settings file with 12 of the game's maps as the
    # recent maps and that many rows; 1: one row that pages sideways).
    ("start-recent-grid", ["--settings", "{recentgrid:4}"], "data"),
    # The start page's scmscx.com search box (SHL-146, network): the words as typed, the suggestions in the pop-out.
    ("start-scmscx-search", ["--settings", "{recentgrid:1}", "--check", "startsearch:bottleneck"], "data"),
    # MOD-25: with only the mod set up, a StarCraft map from the search opens with the mod's files (GitHub 375).
    # A click in the box, or on its icon, gives it the keyboard: the keys go in it, and its suggestions show (network).
    ("start-scmscx-click", ["--settings", "{recentgrid:1}", "--size", "1600x1000", "--script", "{script:startsearchclick}"], "data"),
    ("start-scmscx-click-tab", ["--settings", "{recentgrid:1}", "--size", "1600x1000", "--script", "{script:startsearchtab}"], "data"),
    ("start-scmscx-click-icon", ["--settings", "{recentgrid:1}", "--size", "1600x1000", "--script", "{script:startsearchicon}"], "data"),
    ("start-scmscx-modonly", ["--noinstall", "--pickmod", "{cmbwinstall}", "--check", "startsearch:bottleneck|0"], "cmbw"),
    ("start-recent-row", ["--settings", "{recentgrid:1}"], "data"),
    # A trackpad's scroll as macOS gives it (--wheel ...:precise:mac: in tenths of points, on any system): the start page
    # moves by its exact distance (3 tenths of 10 points: 30 px), not by notches; the momentum after the fingers lift
    # comes as more such events.
    ("start-trackpad-scroll", ["--noinstall", "--size", "1000x500", "--wheel", "500,300,0,-3:precise:mac"], ""),
]
CASES += [("ws-" + w, ["--workspace", w], "") for w in WORKSPACES]
# The main window as the system's document window (sdl_window.inc; a native window and a sheet are not in a picture):
# --check window prints what the window has. macOS: a hidden window with the picture as its file, with changes (the
# proxy icon, the edited dot), full screen and Split View, the system's appearance, accent color and sidebar color. Each
# system: the accent that each of macOS's accent colors gives, and the sheet of the save question (its buttons in the
# system's order, with their keys). -system: the theme and the accent color are the system's (macOS's Automatic).
CASES += [
    ("check-window", ["--check", "window", "--lang", "en"], ""),
    ("check-window-system", ["--check", "window", "--lang", "en", "--theme", "system", "--accent", "system"], ""),
    ("dialog-options-system", ["--dialog", "options", "--size", "720x480", "--theme", "system", "--accent", "system"], ""),
]
CASES += [
    ("newpage-classic", ["--newpage", "classic"], "data"),
    ("newpage-eud", ["--newpage", "eud"], "data"),
    ("newpage-mod", ["--newpage", "mod", "--click", "130,261"], "data"),  # (Copy a mod with no folder: the problem beside Create)
    ("dialog-options", ["--dialog", "options", "--size", "720x480"], ""),
    ("dialog-feedback", ["--dialog", "feedback", "--size", "592x370"], ""),
    # Report feedback with a screenshot attached (its picture, Take again and Remove left of Send), and the screenshot
    # dialog (core/views_screenshot.inc) on a test picture: three strokes of the marker, then Undo (a click) and Ctrl+Z
    # (with the keyboard still on Undo) take the last two back (CHECKS: one stroke stays, its pixels are red, Undo is on).
    ("dialog-feedback-shot", ["--dialog", "feedback:shot", "--size", "592x370"], ""),
    # The StarDraft window's picture that Add screenshot takes (the start page drawn again off the screen): not one flat color.
    ("feedback-window-picture", ["--check", "windowpicture"], ""),
    ("dialog-screenshot", ["--dialog", "screenshot", "--drag", "100,100-300,200", "--drag", "400,300-600,350", "--drag", "100,350-300,380",
                           "--click", "60,480", "--key", "Ctrl+Z", "--check", "screenshot"], ""),
    ("dialog-newproject", ["--dialog", "newproject", "--size", "688x394"], ""),
    # File > Import project (core/views_import_project.inc), each of its four steps with an EUD Editor 2 project of the
    # map ({e2s}: data edits, a text, a button set, requirements, a wireframe, plugins, its trigger editor (made into
    # TriggerEditor.eps), GRP pictures (not a StarCraft: Remastered feature)), then the import with the recommended choices: the project opens.
    ("dialog-import-1", ["--dialog", "import:{e2s}|1"], "map"),
    ("dialog-import-2", ["--dialog", "import:{e2s}|2"], "map"),
    ("dialog-import-3", ["--dialog", "import:{e2s}|3"], "map"),
    ("dialog-import-4", ["--dialog", "import:{e2s}|4"], "map"),
    ("import-project", ["--importproject", "{e2s}|{newdir}", "--workspace", "data", "--data", "units:0"], "map"),
    # View > Control kit at its badges, card and stepper (apps/kit: badge.h, card.h, stepper.h; the import's controls).
    ("dialog-kitgallery-steps", ["--dialog", "kitgallery:1850", "--size", "1000x800"], ""),
    ("dialog-prompt", ["--dialog", "prompt", "--size", "385x105"], ""),
    ("dialog-listpick", ["--dialog", "listpick", "--size", "378x494"], ""),
    ("dialog-message", ["--dialog", "message"], ""),  # the message box (msgbox::ask: questions, updates, crash reports)
    # Convert map to project, for a map with its own unit values: move them to the Data workspace? (PRJ-85)
    ("dialog-message-projectvalues", ["--dialog", "message:projectvalues"], ""),
    ("dialog-error", ["--dialog", "error"], ""),
    # The game data, no map.
    # (the Data workspace needs a project: a new unsaved one; with no tab the start page shows)
    ("data-units", ["--untitled", "--workspace", "data", "--data", "units:0"], "data"),
    ("data-images", ["--untitled", "--workspace", "data", "--data", "images:239"], "data"),
    ("data-strings", ["--untitled", "--workspace", "data", "--data", "strings:5"], "data"),
]
# A map open.
CASES += [("map-ws-" + w, ["--workspace", w], "map") for w in WORKSPACES]
CASES += [("map-mode-" + m, ["--mode", m], "map") for m in MODES]
CASES += [
    ("map-terrain-rect", ["--rect"], "map"),
    # A narrow window at 300 %: the modes are one button; a click opens the menu of the modes under it (SHL-58).
    ("map-topbar-narrow", ["--scale", "3", "--size", "2000x1100", "--click", "1480,234"], "map"),
    # The terrain brush with a top and bottom mirror (the mirror row's second button; feedback #134): two strokes, each
    # with its copy, and the mirror's axis across the map.
    # Several locations (feedback #135): two made by a drag, both picked (a click, then Shift+click) and moved together by
    # a drag from the first one; the list shows them.
    ("map-locations-group", ["--mode", "locations", "--drag", "480,280-560,340", "--drag", "620,260-700,320", "--click", "520,310",
                             "--click", "660,290:Shift", "--drag", "520,310-560,350", "--wait", "300"], "map"),
    # The Turns number (feedback #111): 3 turns (the wheel on its list, twice) with a top and bottom mirror, two strokes.
    ("map-terrain-turns", ["--mode", "terrain", "--click", "146,521", "--wheel", "284,521,0,1", "--wheel", "284,521,0,1", "--click", "118,459",
                           "--click", "195,697", "--click", "830,300", "--click", "1000,600", "--wait", "300"], "map"),
    # The mask: Space on Platform only (Alt+click in the list; the rest under the brush stays); its row has an outline.
    ("map-terrain-mask", ["--mode", "terrain", "--wheel", "145,491,0,6", "--click", "120,622", "--click", "120,668:Alt", "--click", "830,450", "--wait", "300"], "map"),
    # What it paints with is always in the mask: a second dab next to the first has no stripes between them.
    ("map-terrain-mask-own", ["--mode", "terrain", "--wheel", "145,491,0,6", "--click", "120,622", "--click", "120,668:Alt", "--click", "830,450", "--click", "900,470", "--wait", "300"], "map"),
    ("map-terrain-mirror", ["--mode", "terrain", "--click", "146,521", "--click", "118,459", "--click", "120,667",
                           "--click", "830,300", "--click", "1000,600", "--wait", "500"], "map"),
    # The terrain list's Fog of war (the search finds it): Player 3 picked in the Units palette (its list: Down, Down,
    # Enter), back to Terrain; Erase (size 10) takes the fog away along three sides (gray: explored at the start), the
    # Brush puts it back on part of the top. The overlay shows while the entry is picked; the output counts the tiles.
    # Terrain's fog tools: Paint fog (Shift+F); keys 3 and 1 make Player 3 the only player; Erase fog (the button's
    # tools) with a Rectangle, then Paint fog with the Brush.
    ("map-terrain-fog", ["--mode", "terrain", "--key", "Shift+F", "--key", "3", "--key", "1", "--click", "187,459", "--wait", "200",
                         "--click", "307,493", "--click", "203,521", "--drag", "480,180-1180,860", "--key", "Shift+F", "--click", "113,521",
                         "--drag", "600,400-1000,400", "--wait", "200"], "map"),
    ("map-classictrig", ["--workspace", "classictriggers", "--classictrig", "1:1:0"], "map"),
    # Edit as text: the Classic triggers in SCMDraft's text, the caret at the selected trigger (core/views_classic_text.inc)
    # TRG-239: a unit is found by each of its names, a color code in the custom name too; in a project also by its own name.
    ("map-unitsearch", ["--mode", "units", "--check", "unitsearch"], "map"),
    ("project-unitsearch", ["--workspace", "triggers", "--check", "unitsearch"], "project"),
    ("map-classictext", ["--workspace", "classictriggers", "--classictrig", "2:1:0", "--classictext"], "map"),
    # TRG-179, TRG-196: the code pane's text replaced by one trigger and applied (Ctrl+Enter); an error, which stays in the
    # pane while another workspace shows and does not go into the map; Undo with the text applied.
    ("map-classictext-apply", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext", "--click", "1300,478", "--key", "Ctrl+A",
                               "--type", 'Trigger("Player 2"){{Conditions: Always(); Actions: Victory();}}', "--wait", "400", "--key", "Ctrl+Enter", "--wait", "400", "--check", "classicrows"], "map"),
    ("map-classictext-error", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext", "--click", "1300,478", "--key", "Ctrl+A",
                               "--type", 'Trigger("Player 2"){{Conditions: Alwys(); Actions: Victory();}}', "--wait", "400", "--script", "{script:awayandback}", "--check", "classicrows"], "map"),
    # The pane keeps the keyboard and the caret after Apply (the page is made again); a Save in another workspace takes the
    # text along; Undo leaves the typed text alone.
    ("map-classictext-focus", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext", "--script", "{script:classictextfocus}", "--check", "classicrows"], "map"),
    ("map-classictext-save", ["--workspace", "classictriggers", "--size", "1600x950", "--script", "{script:classictextsave}", "{watchmap}"], "map"),  # (it saves: a copy, never the installed map)
    ("map-classictext-undo", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext", "--script", "{script:classictextundo}", "--check", "classicrows"], "map"),
    # Too narrow for the details beside the code: the details hide; the code at the bottom: they show.
    ("map-classictext-narrow", ["--workspace", "classictriggers", "--size", "1280x720", "--classictext", "--check", "classicrows"], "map"),
    # The More menu open; the TrigEdit+ syntax; no colors and no line numbers (TRG-230; map-classictext-check runs the items).
    ("map-classictext-menu", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext", "--click", "1566,154", "--wait", "300"], "map"),
    ("map-classictext-plain", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext-plain"], "map"),
    ("map-classictext-plus", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext-plus", "--check", "classicrows"], "map"),
    # TRG-252: Ctrl+wheel over the text, and over its line numbers: one size.
    ("map-classictext-zoom", ["--workspace", "classictriggers", "--size", "1600x950", "--classictext", "--wheel", "1300,478,0,3:Ctrl", "--wheel", "1190,478,0,1:Ctrl"], "map"),
    ("map-classictext-check", ["--workspace", "classictriggers", "--check", "classictext"], "map"),
    ("map-dialog-unitprops", ["--dialog", "unitprops"], "map"),
    ("map-dialog-locprops", ["--dialog", "locprops"], "map"),
    ("map-dialog-mapimage", ["--dialog", "mapimage"], "map"),  # File > Export map image (core/map_image.inc)
    ("map-dialog-mapimage-progress", ["--dialog", "mapimage-progress"], "map"),  # ... its progress window, at part 3 of 16
    ("map-dialog-prompt", ["--dialog", "prompt"], "map"),
    ("map-dialog-quick", ["--dialog", "quick", "--mode", "units"], "map"),
    ("map-newpage-classic", ["--newpage", "classic"], "map"),
    # The Generate map page over an open map (File > New > Generated map): the preview with its widgets, a wide window.
    ("map-genpage", ["--size", "2400x1300", "--newpage", "generate", "--wait", "3000"], "map"),
    ("map-dialog-message-build", ["--dialog", "message:build"], "map"),  # Build's question (shellAskYesNo)
    ("map-dialog-message-delete", ["--dialog", "message:delete"], "map"),  # the Triggers' question before Delete
    # A project open.
    ("project-scriptpreview", ["--workspace", "project", "--scriptpreview"], "project"),
    # The top tool bar of a project's map: the icons, the modes, Build and Debug mode, Report feedback.
    ("project-topbar", ["--workspace", "map"], "project"),
    # The game's text codes (colors) in a block's text: drawn without boxes (the first trigger of the second category).
    ("project-trig-gametext", ["--workspace", "triggers", "--trig", "1:0"], "project"),
    # The Triggers workspace of a shared map's project (--collablock, TRG-140): the read-only line over the tree and the pane.
    ("project-trig-shared", ["--collablock", "--workspace", "triggers", "--trig", "1:0", "--check", "triggerslocked"], "project"),
    ("project-briefing", ["--workspace", "briefing", "--briefing", "0"], "project"),
    # A file dropped on the window (on macOS also a file that Finder opens): a file that is no map says so in the status
    # bar; a map and a project open. {map}, {project} and {root} (the repository) are the paths; the case's map or
    # project is then not also given before the options.
    ("drop-other", ["--drop", "{root}/README.md"], ""),
    ("drop-map", ["--drop", "{map}"], "map"),
    ("drop-project", ["--drop", "{project}"], "project"),
    # In the Assets workspace a dropped sound imports into the map (as Add sounds...); another file says so.
    ("drop-sound-assets", ["--workspace", "files", "--drop", "{wav}"], "map"),
    ("drop-image-assets", ["--workspace", "files", "--drop", "{root}/apps/editor/res/atlas-16.png"], ""),
    # macOS: what the Dock and Finder parts set up (the Dock menu, Build's bar and badge), as text;
    # elsewhere one line says that they are macOS only. A second --check (another part's name) adds nothing to the
    # Dock's lines. Program options' tabs, each in its own picture.
    ("check-dock", ["--check", "dock", "--check", "bundle"], ""),
    ("dialog-options-tab-general", ["--dialog", "options:0", "--size", "720x480"], ""),
    ("dialog-options-tab-appearance", ["--dialog", "options:1", "--size", "720x480"], ""),
    ("dialog-options-theme-dominion", ["--dialog", "options:1", "--size", "720x480", "--theme", "dominion"], ""),
    ("start-theme-swarm", ["--theme", "swarm"], ""),
    ("dialog-options-theme-accent", ["--dialog", "options:1", "--size", "720x480", "--theme", "swarm", "--accent", "2"], ""),
    ("dialog-options-theme-pick", ["--dialog", "options:1", "--size", "720x480", "--click", "515,71", "--key", "Down", "--key", "Down", "--key", "Enter"], ""),
    ("dialog-options-immersive", ["--dialog", "options:1", "--size", "720x480", "--immersive", "2"], ""),
    ("dialog-options-tab-shortcuts", ["--dialog", "options:2", "--size", "720x480"], ""),
    ("dialog-options-tab-map", ["--dialog", "options:3", "--size", "720x480"], ""),
    ("dialog-options-tab-overlays", ["--dialog", "options:4", "--size", "720x480"], ""),
    ("dialog-options-tab-plugins", ["--dialog", "options:5", "--size", "720x480"], ""),
    ("dialog-options-tab-agents", ["--dialog", "options:8", "--size", "720x480", "--click", "484,193"], ""),
    ("dialog-options-agents-set-up", ["--dialog", "options:8", "--size", "720x480", "--click", "290,159", "--click", "500,159", "--check", "agentsetup:{agents}"], ""),
    ("dialog-options-tab-folders", ["--dialog", "options:7", "--size", "720x480", "--theme", "light"], ""),
    # What the program sets up for the system (--check, sdl_dist.inc). bundle: on macOS the app's document types,
    # exported types, Quick Look extensions and signatures (elsewhere "not macOS"). preview: the map's Quick Look
    # picture (every system), its terrain the same as the minimap's. spotlight: on macOS the map's Spotlight entry,
    # indexed and removed again.
    ("check-bundle", ["--check", "bundle"], ""),
    ("map-check-preview", ["--check", "preview:{newdir}"], "map"),
    ("map-check-spotlight", ["--check", "spotlight"], "map"),
    # View > Layers > Creep: a Hatchery near the map's middle gets the creep of the creep rules, the map view's terrain has
    # its creep tiles and its scene the creep edges, one on each tile next to creep (core/creep_layer.inc).
    ("map-creep", ["--check", "creep"], "map"),
    # The images.dat draw functions on the map (renderer.cpp, shaders/sprite.hlsl): a Dragoon with each of 0 to 17 over the
    # map's terrain, in SD, HD2 and HD; each line says how it looks against the usual Dragoon and the bare terrain, and the
    # pictures go to {newdir}/drawfuncs-<sd|hd2|hd>.png (apps/editor/sdl_map_image.inc: sdlDrawFuncsCheck).
    ("map-drawfuncs", ["--check", "drawfuncs:{newdir}"], "map"),
    # The same functions in the Data workspace's SD pictures, and each remapping (apps/editor/sdl_data.inc: sdlImageLooksCheck):
    # each line says how many of the image's pixels change; the pictures go to {newdir}/imagelooks.png.
    ("map-imagelooks", ["--settings", "{sdsettings}", "--check", "imagelooks:{newdir}"], "map"),
    # The free desktops (Linux, sdl_xdg.inc): the app id (the .desktop file's name, also SDL's), the XDG folders, what
    # the desktop has (the session bus, the portal, the notification server) and the recently used files' entry of the
    # map, written two times into {newdir} (one entry, its count 2). Elsewhere one line says that it is Linux only.
    ("map-check-desktop", ["--check", "desktop:{newdir}"], "map"),
    # The classic page with the pop-out of the selected action's value (trigger:kind:entry:value): the first action of
    # the first trigger, its value 3 (a map whose first trigger has an action, as Set deaths: the number pop-out).
    ("map-classictrig-value", ["--workspace", "classictriggers", "--classictrig", "1:1:0:3"], "map"),
    # Quick add (roadmap R61, core/views_trigger_quick.inc): Q opens the quick picker with the conditions and actions;
    # "play wav" and Enter add Play WAV after the selected action.
    # Find in triggers (roadmap R60): a search that hides the trigger, then Ctrl+Shift+F, "always" and Enter: the search
    # is emptied and the trigger is selected.
    ("map-classictrig-find", ["--workspace", "classictriggers", "--click", "150,152", "--type", "zzz", "--click", "300,878", "--key", "Ctrl+Shift+F",
                              "--type", "always", "--key", "Enter"], "map"),
    # Ctrl+F goes to the search box (Discord feedback #271): the words typed after it hide the trigger, and the fog stays off.
    ("map-classictrig-searchkey", ["--workspace", "classictriggers", "--click", "300,878", "--key", "Ctrl+F", "--type", "zzz"], "map"),
    # The trigger's comment (roadmap R62): Add comment in the head, a text, Ctrl+Enter: a Comment action with it.
    ("map-classictrig-comment", ["--workspace", "classictriggers", "--click", "440,188", "--type", "Base defense", "--key", "Ctrl+Enter"], "map"),
    ("map-classictrig-quickadd", ["--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q", "--type", "play wav", "--key", "Enter", "--key", "Esc"], "map"),
    # The Triggers workspace with a value's pop-out open (--trigpop n: value n of the block --trigsel selects; text: its text's words). The
    # trigger and block numbers are the first trigger of "On map start" (a text with values, the objectives' colors,
    # Set resources) and the third one (Create a unit: the unit types with their icons).
    ("project-trigpop-text", ["--workspace", "triggers", "--trig", "1:0", "--trigsel", "0", "--trigpop", "text"], "project"),
    ("project-trigpop-colors", ["--workspace", "triggers", "--trig", "1:0", "--trigsel", "1", "--trigpop", "0"], "project"),
    ("project-trigpop-number", ["--workspace", "triggers", "--trig", "1:0", "--trigsel", "2", "--trigpop", "1"], "project"),
    ("project-trigpop-unit", ["--workspace", "triggers", "--trig", "1:2", "--trigsel", "0", "--trigpop", "0"], "project"),
    # The variable form's pop-outs (--trigpop var:<field>: 0 kind, 4 holds, 10 player 1's default value) of the first
    # variables of Definitions (a unit, then a value for each player).
    ("project-varpop-kind", ["--workspace", "triggers", "--trig", "0:0", "--trigpop", "var:0"], "project"),
    # F1 on a variable: its kind's place on the help page Variables in triggers.
    ("project-variable-help", ["--workspace", "triggers", "--trig", "0:0", "--key", "F1"], "project"),
    ("project-varpop-holds", ["--workspace", "triggers", "--trig", "0:1", "--trigpop", "var:4"], "project"),
    ("project-varpop-player", ["--workspace", "triggers", "--trig", "0:1", "--trigpop", "var:10"], "project"),
    # The game text pop-out (its colors, Preview and Raw) of the Data form's Rename and of a button's tooltip.
    ("project-textpop-rename", ["--workspace", "data", "--data", "units:0", "--textpop", "rename"], "project"),
    ("project-textpop-tooltip", ["--workspace", "data", "--data", "buttons:0", "--textpop", "tooltip"], "project"),
    # The read-only fields of a sound: typing and pasting leave them, Delete puts an old change back (DAT-36, DAT-47).
    ("project-data-locked", ["--workspace", "data", "--data", "sfxdata:5", "--check", "datalocked"], "project"),
    # A pick box's open button (go to the value's entry): the requirements' values of Stim Packs (the form's end).
    ("project-data-open", ["--workspace", "data", "--data", "techdata:0:99999"], "project"),
    # The image player with Play on (--check imageplayer:<animation>:<ticks>: what the stage draws in each tick). The
    # Missile Turret base idle (Init): its shadow follows the base, and nothing makes the images again (its shadow showed
    # its first frame for a tick once a second). The Scourge's Air attack repeats on the same images, its shadow under
    # it. The base's Death: one explosion over it (the images there get Death once each; it made 63).
    ("project-player-turret-idle", ["--workspace", "data", "--data", "images:296", "--check", "imageplayer:0:72"], "project"),
    ("project-player-scourge-air", ["--workspace", "data", "--data", "images:0", "--check", "imageplayer:3:72"], "project"),
    ("project-player-turret-death", ["--workspace", "data", "--data", "images:296", "--check", "imageplayer:1:6"], "project"),
    # The Data form's columns (--check dataform: its parts and buttons with their rectangles): on a wide form the fields
    # on the left and each section's pictures beside them (2560 x 1600 at scale 1, 1.5 and 2, 1600 x 1000; DAT-25); on a
    # narrow one (1600 x 1000 at scale 2) the pictures under the fields. No parts and no buttons go over each other.
    ("project-form-2560", ["--workspace", "data", "--data", "units:0", "--size", "2560x1600", "--check", "dataform"], "project"),
    ("project-form-2560-scale15", ["--workspace", "data", "--data", "units:0", "--size", "2560x1600", "--scale", "1.5", "--check", "dataform"], "project"),
    ("project-form-1600", ["--workspace", "data", "--data", "units:0", "--size", "1600x1000", "--check", "dataform"], "project"),
    ("project-form-1600-weapon", ["--workspace", "data", "--data", "weapons:0", "--size", "1600x1000", "--check", "dataform"], "project"),
    ("project-form-1600-image", ["--workspace", "data", "--data", "images:0", "--size", "1600x1000", "--check", "dataform"], "project"),
    ("project-form-2560-scale2", ["--workspace", "data", "--data", "images:0", "--size", "2560x1600", "--scale", "2", "--check", "dataform"], "project"),
    ("project-form-1600-scale2", ["--workspace", "data", "--data", "units:0", "--size", "1600x1000", "--scale", "2", "--check", "dataform"], "project"),
    # Keys pressed in the window (--key): Select all and Copy of the doodads (the status bar says how many); Ctrl+2,
    # the rail's second item (Map data in a classic map, as on Windows).
    ("map-key-copy", ["--mode", "doodads", "--key", "Ctrl+A", "--key", "Ctrl+C"], "map"),
    ("map-key-rail", ["--key", "Ctrl+2"], "map"),
    # The map's scene (core/map_scene.inc): the grid (G), and the selection circles of all units zoomed in (+).
    ("map-scene-grid", ["--key", "G"], "map"),
    ("map-scene-select", ["--mode", "units", "--key", "Ctrl+A", "--key", "+", "--key", "+", "--key", "+", "--key", "+"], "map"),
    # The map's own keys (core/map_input.inc): Esc clears the selection; the arrows move the view (zoomed in).
    ("map-key-esc", ["--mode", "units", "--key", "Ctrl+A", "--key", "Esc"], "map"),
    ("map-key-arrows", ["--key", "+", "--key", "+", "--key", "Right", "--key", "Right", "--key", "Down"], "map"),
    # Right clicks (--rclick x,y[:n]: the menu's items go to the output, item n runs; with no n the menu shows in the
    # picture): the minimap's and the tool strip's dock menus (the minimap to the right, the Units toolbar to the left),
    # the map's menu, a right click on empty space (only Report feedback) and the palette's search box (the text
    # field's edit menu).
    ("map-rclick-minimap", ["--rclick", "200,200:3"], "map"),
    ("map-rclick-tools", ["--rclick", "1450,148:2"], "map"),
    ("map-rclick-map", ["--mode", "units", "--rclick", "800,400"], "map"),
    ("map-rclick-feedback", ["--rclick", "30,600"], "map"),
    # The palette's views (core/palette_view.inc, --palview): the Units palette as a grid of icons, and as a large grid of
    # sprites; a right click on it (the View menu: List, Grid, Normal, Large, the sections; item 1 is Grid: icons).
    ("map-palette-grid", ["--mode", "units", "--palview", "icons"], "map"),
    ("map-palette-sprites", ["--mode", "units", "--palview", "sprites,large"], "map"),
    ("map-palette-menu", ["--mode", "units", "--rclick", "1500,400:1"], "map"),
    # The pie palette (hold Space in Terrain mode): the ring of the tileset's terrains, the mouse at a slice; the output
    # says the slices, the hot one and whether letting go paints with it.
    ("map-pie", ["--pie"], "map"),
    ("map-rclick-search", ["--mode", "units", "--rclick", "1420,280"], "map"),
    # Help on <section> in a right click's menu: the section of what was clicked, not of the tool in use (a terrain of
    # the palette: the tool kind's section; the minimap; the tool strip's button; on the map: the mode's section).
    # (The panels: the side bar on the left under the minimap, the mode in use; a Units panel on the right. The menu
    # shows the clicked panel's section, not the section of the tool in use.)
    ("map-help-palette", ["--mode", "terrain", "--rclick", "200,693"], "map"),
    ("map-help-units-palette", ["--mode", "terrain", "--rclick", "1500,400"], "map"),
    ("map-help-minimap", ["--rclick", "200,200"], "map"),
    ("map-help-tools", ["--mode", "terrain", "--rclick", "1443,155"], "map"),
    ("map-help-terrain-tools", ["--mode", "terrain", "--rclick", "184,427"], "map"),
    ("map-help-map", ["--mode", "units", "--rclick", "800,400"], "map"),
    # (more parts, at the places that tools/help_rclick sweep found: a panel tab, the Symmetry and Brushes fields,
    # the brush size, the top bar's Overlays; and Report feedback's name of a list on the Players page)
    ("map-help-panel-tab", ["--mode", "terrain", "--rclick", "170,390:99"], "map"),  # (:99: no item; this menu waits for a pick)
    ("map-help-symmetry", ["--mode", "terrain", "--rclick", "88,526"], "map"),
    ("map-help-brushes", ["--mode", "terrain", "--rclick", "132,526"], "map"),
    ("map-help-brush-size", ["--mode", "terrain", "--rclick", "150,490"], "map"),
    ("map-help-overlays", ["--rclick", "430,80"], "map"),
    ("map-help-players-page", ["--workspace", "players", "--rclick", "800,438"], "map"),
    # The tabs of the Triggers page (Classic triggers | Dynamic triggers): the page's help, not the window's file tabs.
    ("map-help-triggers-tabs", ["--workspace", "classictriggers", "--rclick", "120,114"], "map"),
    # The Triggers code pane's menu (Copy all, Select all), and Report feedback in a dialog (Program options, a block's
    # help page): a right click that no view takes there.
    ("project-rclick-code", ["--workspace", "triggers", "--trig", "1:0", "--trigcode", "--rclick", "1300,700"], "project"),
    ("dialog-options-rclick", ["--dialog", "options", "--size", "720x480", "--rclick", "600,80"], ""),
    ("dialog-blockhelp-rclick", ["--dialog", "blockhelp:act.createunit", "--size", "460x600", "--rclick", "200,300"], "data"),
    # A project open.
    # A trigger whose blocks name units: the units' pictures in the values (the second trigger of the second group).
    ("project-trig-icons", ["--workspace", "triggers", "--trig", "1:1"], "project"),
    # The Doodads palette's menu (on the left) on a doodad of a project: Pin to top first (the menu's items go to the output).
    ("project-palette-pin", ["--mode", "doodads", "--rclick", "200,600"], "project"),
]
# A right click's menu has "Help on <title>" just before its Report feedback item.
def check_help_on(title):
    def check(o):
        if re.search(r"^menu: Help on %s\r?\nmenu: Report feedback on " % re.escape(title), o, re.M):
            return None
        got = re.findall(r"^menu: (Help on .*)$", o, re.M)
        return "the menu has no Help on %s just before Report feedback (it has: %s)" % (title, ", ".join(got) or "none")
    return check


# What Report feedback names (sdl_feedback_name.inc): a list of a table (its column and row), a text box with no text of
# its own (its label, after the edit menu's items), an empty part of a page (its section), an option of a dialog and
# a condition of a trigger. (tools/feedback_names.py lists the names everywhere.)
FEEDBACK_NAMES = {
    "map-feedback-list": (["--workspace", "players", "--rclick", "820,310:99"], "Color (Player 3)"),
    "map-feedback-field": (["--workspace", "props", "--rclick", "500,480:99"], "Notes"),
    "map-feedback-empty": (["--workspace", "files", "--rclick", "700,700:99"], "Game sounds"),
    "map-feedback-condition": (["--workspace", "classictriggers", "--rclick", "700,372:99"], "Conditions"),
    "map-feedback-minimap": (["--rclick", "200,200:99"], "the minimap"),
    "start-feedback": (["--rclick", "1450,700:99"], "the start page"),
}
CASES += [(n, a, "" if n.startswith("start") else "map") for n, (a, _) in FEEDBACK_NAMES.items()]


def check_feedback_name(name):
    def check(o):
        got = re.findall(r"^menu: Report feedback on (.*?)(?:\u2026|\.\.\.)?\r?$", o, re.M)
        return None if got == [name] else "Report feedback names %s, not %s" % (", ".join(got) or "nothing", name)
    return check


# Map properties > Players and forces in a project: More colors at Player 4 (the last item), and the first color.
CASES += [("project-players-color", ["--size", "1400x900", "--workspace", "props", "--click", "238,116", "--click", "820,320", "--key", "End", "--key", "Enter",
                                     "--key", "Home", "--key", "Enter", "--wait", "600"], "project")]
# The Map data page's unit Rename: the game text pop-out.
CASES += [("map-textpop-unitname", ["--workspace", "classic", "--textpop", "unitname"], "map")]
# The Map data page's list, as the Data workspace's (GitHub #146): the Changed filter, pins, and an entry's menu (Copy
# values, Paste values, Reset to game values, Pin to top: --click x,y:Menu<n> runs item n). Copy the Marine's
# values, paste them onto the Vulture (one undo step), Ctrl+V onto the Ghost, pin the Vulture, the Changed filter, Reset
# the Ghost, then Undo (the Ghost has the Marine's values again).
CASES += [("map-mapdata", ["--workspace", "classic"], "map"),
          ("map-mapdata-edits", ["--workspace", "classic", "--click", "150,195:Menu0", "--click", "150,251:Menu1", "--click", "150,223",
                                 "--key", "Ctrl+V", "--click", "150,251:Menu5", "--click", "318,160", "--click", "150,223:Menu3",
                                 "--key", "Ctrl+Z", "--wait", "700"], "map")]
# The cursors (the system's cursor is not in a picture): --cursors writes the map view's and a text field's cursors at
# some points to the case's .txt (lines "cursor: ...", each with "(yes)" or "(WRONG)").
CASES += [("map-cursors", ["--mode", "units", "--cursors"], "map")]
# Locations: Copy, Paste: the copy follows the mouse and each click puts one, with a name of its own (" copy1", then
# " copy2"); the paste stays on (Discord #dev feedback #151, #152).
CASES += [("map-locations-paste", ["--mode", "locations", "--drag", "480,280-560,340", "--key", "Ctrl+C", "--key", "Ctrl+V",
                                   "--click", "700,300", "--click", "700,450", "--move", "850,600"], "map")]
# Options > Middle button hold: --midpan writes to the .txt whether Pan map moves the map toward the mouse while
# the button is held and Drag map makes it follow the mouse ("(WRONG)" when not).
CASES += [("map-midpan", ["--midpan"], "map")]
# A drag at the edge of the map view scrolls the map (VIEW-132): --edgedrag writes to the .txt ("(WRONG)" when not).
CASES += [("map-edge-drag", ["--edgedrag"], "map")]
# Shift and Ctrl pressed while objects of the map are dragged (OBJ-123): --check dragkeys writes to the .txt.
CASES += [("map-drag-keys", ["--check", "dragkeys"], "map")]
# Copy and Paste keep every sprite, door and trap as it is (OBJ-58): --check pasteobjects writes to the .txt. Installation has the
# doors and traps as doodads; Space Platform has them only as sprites.
NEW_MAPS = "{root}/third_party/IsomTerrain/Map Testing Pack/Clean New Maps/"
CASES += [("map-paste-objects-installation", [NEW_MAPS + "Installation/Substructure.scm", "--check", "pasteobjects"], "data"),
          ("map-paste-objects-space", [NEW_MAPS + "Space/Space.scm", "--check", "pasteobjects"], "data")]
# The menu bar (a system menu is not in a picture): --check menus writes its items and keys to the .txt (lines
# "menubar: File > Save [cmd+S]"). On macOS it is the system's menu bar (the application menu, the program's menus,
# the Window menu; Cmd keys), and the window has no menu bar of its own (the picture); elsewhere the window's.
CASES += [("start-menubar", ["--check", "menus"], "")]
# A new project that is not saved yet (core/documents.inc: newUntitledProject), as the Win32 program's screenshot run
# starts; its folder goes after the picture.
CASES += [("untitled-project", ["--untitled", "--workspace", "project"], "data")]
# The dialogs that take their own sizes (About, a tooltip, the value pop-out) and Add action's block picker.
CASES += [
    ("dialog-about", ["--dialog", "about"], ""),
    ("dialog-tip", ["--dialog", "tip"], ""),
    ("dialog-valuepop", ["--dialog", "valuepop"], ""),
    ("dialog-valuepop-number", ["--dialog", "valuepop:number"], ""),
    ("dialog-blockpick", ["--dialog", "blockpick", "--size", "1266x861"], "data"),
    ("dialog-steppick", ["--dialog", "blockpick:step", "--size", "1266x861"], "data"),  # Add step of an animation script
    ("dialog-options-light", ["--dialog", "options", "--size", "720x480", "--theme", "light"], ""),
    ("map-log", ["--log"], "map"),
    # The Log in a narrow window: a long line wraps, its following lines start right of the time. Then its Clear button.
    ("map-log-wrap", ["--log", "--size", "900x800", "--scale", "2"], "map"),
    ("map-log-clear", ["--log", "--size", "700x600", "--click", "593,368"], "map"),
]
# Edits, Undo and the save (the Windows self-test's steps): each key's line in the output says the units, the doodads,
# the selection and the status bar (CHECKS reads them). --saveas saves the map into the --out folder ({out}) as File >
# Save as does, opens that file again and compares it with the open map ("(WRONG)" when a part is different).
CASES += [
    ("map-key-undo", ["--mode", "units", "--key", "Ctrl+A", "--key", "Del", "--key", "Ctrl+Z", "--key", "Ctrl+Y", "--key", "Ctrl+Z"], "map"),
    ("map-save-roundtrip", ["--saveas", "{out}/roundtrip.scx"], "map"),
    ("map-save-edited", ["--mode", "units", "--key", "Ctrl+A", "--key", "Del", "--saveas", "{out}/edited.scx"], "map"),
    # Save as with a format filter (FMT-92): the open map's format is the first filter; filter 1 (the other format) makes
    # it the map's format, and the next Save as lists it first.
    ("map-saveas-format", ["--key", "Ctrl+Shift+S", "--pick", "filter1:{out}/saveas-format-a.scx", "--key", "Ctrl+Shift+S",
                           "--pick", "filter1:{out}/saveas-format-b.scx"], "map"),
    # Save as with the filter Scenario data: a .chk, also with the suggested .scx name; then its own filter is first, and a map filter gives .scx again.
    ("map-saveas-chk", ["--key", "Ctrl+Shift+S", "--pick", "filter2:{out}/saveas-chk.scx", "--key", "Ctrl+Shift+S",
                        "--pick", "filter1:{out}/saveas-chk.chk", "--key", "Ctrl+Shift+S", "--pick", "filter2:{out}/saveas-chk.scx", "--box", "1"], "map"),
    # File > Reopen as > StarCraft: Remastered map (SHL-144): (2)Bottleneck (a StarCraft 1.16.1 map) opens again as a
    # Remastered map.
    ("map-reopen-format", ["--command", "file.reopenRemastered"], "map"),
    # The File menu's Reopen as submenu: StarCraft: Remastered map and StarCraft 1.16.1 map (gray: the map's format), no
    # Cosmonarchy map without the mod.
    ("map-reopen-menu", ["--public", "--check", "menus"], "map"),
    # A menu command by its name (--command): View > Show town areas (the item is not gray, the areas show).
    ("map-view-towns", ["--command", "view.towns"], "map"),
    # The Measure card with its shape choice (Measure is in the Select group of the tool strip), and the Options menu.
    ("map-measure-card", ["--size", "1400x900", "--command", "area.draw", "--check", "area-measure-controls"], "map"),
    ("map-options-menu", ["--size", "1400x900", "--click", "257,14"], "map"),
    # View > Layers > Pathing (core/pathing_layer.inc): the game's pathing regions, each in its own tint with its borders;
    # Pathing shows the connected areas: each area that ground units can walk across in its own tint.
    ("map-pathing-layer", ["--command", "view.layer.pathing", "--key", "+", "--key", "+"], "map"),
    ("map-pathing-areas", ["--command", "view.pathing.areas"], "map"),
    # View > Layers > Terrain flags (core/terrain_flags_layer.inc): walkable ground, the ground's height, the ground
    # that blocks the line of sight, buildable ground; the status bar tells what the colors are.
    # View > Display > Fog of war (core/fog_layer.inc, roadmap R32): the map is dark where the
    # Units palette's player sees nothing when the game starts (here: only a start location, which sees nothing).
    # View > Graphics > Animate water and lava (RND-80): the water after 3 seconds, still with the option off, the menu.
    ("map-water-moves", ["--wait", "3000"], "map"),
    ("map-water-still", ["--settings", "{setting:Settings/AnimateWater=0}", "--wait", "3000"], "map"),
    ("map-view-fog", ["--mode", "units", "--command", "view.fog"], "map"),
    # View > Ranges > Sight with all units selected: what they reveal in the game, the rest dark with soft edges (OBJ-107).
    ("map-ranges-sight", ["--mode", "units", "--key", "Ctrl+A", "--command", "view.ranges.sight"], "map"),
    ("map-terrain-flags-walkable", ["--command", "view.flags.walkable"], "map"),
    # VIEW-82: the overlays at 0% (solid: the two colors of Buildable as they are), at 100% (invisible), and 0.9.7's
    # setting at its end (90% more see-through than now: 95% of the new scale); then its middle in the options.
    ("map-overlay-solid", ["--settings", "{setting:OverlayTransparencyPercent=0}", "--command", "view.flags.buildable"], "map"),
    ("map-overlay-invisible", ["--settings", "{setting:OverlayTransparencyPercent=100}", "--command", "view.flags.buildable"], "map"),
    # The same solid overlay with the color Not buildable at Clear (0x1000000): only the green tiles have a color.
    ("map-overlay-clear", ["--settings", "{setting:OverlayTransparencyPercent=0,OverlayColorUnbuildable=16777216}", "--command", "view.flags.buildable"], "map"),
    # The overlay invisible, but the color Buildable solid (its own transparency): only the green tiles have a color.
    ("map-overlay-own-transparency", ["--settings", "{setting:OverlayTransparencyPercent=100,OverlayTransparencyBuildable=0}", "--command", "view.flags.buildable"], "map"),
    ("dialog-options-overlays-own-transparency", ["--settings", "{setting:OverlayTransparencyBuildable=20}", "--dialog", "options:4", "--size", "720x480"], ""),
    ("dialog-options-overlays-clear", ["--settings", "{setting:OverlayColorUnwalkable=16777216}", "--dialog", "options:4", "--size", "720x480"], ""),
    ("map-overlay-old-setting", ["--settings", "{setting:OverlayTransparency=90}", "--command", "view.flags.buildable"], "map"),
    ("dialog-options-overlays-old-setting", ["--settings", "{setting:OverlayTransparency=20}", "--dialog", "options:4", "--size", "720x480"], ""),
    ("map-terrain-flags-height", ["--command", "view.flags.height"], "map"),
    ("map-terrain-flags-sightHeight", ["--command", "view.flags.sightHeight"], "map"),
    ("map-terrain-flags-blocksview", ["--command", "view.flags.blocksview", "--key", "+", "--key", "+"], "map"),
    ("map-terrain-flags-buildable", ["--command", "view.flags.buildable"], "map"),
    # Tools > Place map revealers (the players' dialog, as it is shown), then the revealers placed for All players
    # (they show on the map), then View > Layers > Map revealers: the layer is hidden and the revealers are not drawn.
    ("map-dialog-revealers", ["--dialog", "revealers"], "map"),
    # Tools > Decorate terrain > Options (the default options: every doodad passes the filter), then the dialog run
    # from its command: Enter presses Decorate, and the doodads show on the map.
    ("map-dialog-decorate", ["--dialog", "decorate"], "map"),
    ("map-decorate-options", ["--script", "{script:decorateOptions}"], "map"),
    # The Decorate card over the map with its preview (OBJ-106); Esc takes the preview back.
    ("map-decorate-card", ["--script", "{script:decorateCard}"], "map"),
    ("map-decorate-cancel", ["--script", "{script:decorateCancel}"], "map"),
    # Select terrain (TER-125): every high ground tile of the map is the terrain selection, from the command and from
    # the map's menu (its Select terrain submenu, as a click picks it).
    ("map-select-ground", ["--script", "{script:selectGround}"], "map"),
    ("map-select-terrain-menu", ["--mode", "terrain", "--rclick", "800,400", "--rclick", "800,400:7.9"], "map"),
    ("map-revealers-place", ["--script", "{script:revealers}"], "map"),
    ("map-terrain-brush-sizes", ["--script", "{script:brushsizes}"], "map"),
    # Terrain is edited on the map only: off the map a Terrain tool's cursor is No, and a press there changes nothing
    # and says why (core/map_input.inc: terrainEditBlockedAt).
    ("map-terrain-off-map", ["--script", "{script:terrainoffmap}"], "map"),
    ("map-terrain-paste-other-map", ["--script", "{script:terraincrossmap}"], "map"),
    ("map-units-paste-other-map", ["--script", "{script:unitscrossmap}"], "map"),
    ("map-revealers-hidden", ["--script", "{script:revealersHidden}"], "map"),
    # View > Panels > Unit list: the Unit properties window with the list in its left column (the first unit, its picture and fields
    # on the right), and the pick, Delete and undo of the list (the script).
    ("map-units-list", ["--dialog", "unitslist"], "map"),
    # The same window sorted by a header (a click gives the same order): by owner, and by index descending.
    ("map-units-list-owner", ["--dialog", "unitslist:owner"], "map"),
    ("map-units-list-index-desc", ["--dialog", "unitslist:index:desc"], "map"),
    # A drag of a row in the Units list (index order): the first unit goes before the fourth row; the list shows the new order.
    ("map-units-list-drag", ["--script", "{script:unitsdrag}"], "map"),
    # The window after the drop's move (unit 0 before unit 4): the list shows 1, 2, 3, 0, 4 in its index column.
    ("map-units-list-moved", ["--dialog", "unitslist:move=0:4"], "map"),
    # The links: two Nydus canals selected (Link selected units is on), and the same two linked (Jump to linked unit is on).
    ("map-units-list-nydus", ["--dialog", "unitslist:nydus"], "map"),
    ("map-units-list-nydus-linked", ["--dialog", "unitslist:nydus:linked"], "map"),
    ("map-units-list-pick", ["--script", "{script:unitslist}"], "map"),
    # Scenario > Check pathing: the list of the problems (each "pathing" line says the layer, the regions and the check);
    # Enter picks the first one: the layer shows, the problem has its mark in the middle of the view.
    ("map-pathing-check", ["--script", "{script:pathingcheck}"], "map"),
    # The map of the repository has one pocket: a pick in the list suggests a fix (the card, the preview on the map), Enter
    # applies it (one undo step, no pocket left), Ctrl+Z gives the pocket back. -shown: the preview.
    ("map-pathing-fix-shown", ["--script", "{script:pathingfixshown}"], "map"),
    ("map-pathing-fix", ["--script", "{script:pathingfix}"], "map"),
    # View > Display > Pathing > Pathing problems (core/pathing_layer.inc): the pathing nodes where the Zerg Ultralisk's
    # box does not fit (High only), zoomed in (each box with its unwalkable minitiles); the mouse on the first one gives
    # its text in the status bar. The card shows the row's drop-down (the unit) while the overlay is on.
    ("map-pathing-problems", ["--script", "{script:pathingproblems}"], "map"),
    # The map's menu on a marked node: Select the tiles (the terrain selection); Ctrl+Shift+L, V turns the overlay off and
    # on; Turn off all overlays turns it off.
    ("map-pathing-problems-select", ["--script", "{script:pathingselect}"], "map"),
    # The map's menu on a marked node: Suggest pathing fix; the search ends with the card and its state (a fix or none), the
    # map as it was; Esc closes the card.
    ("map-pathing-fix-node", ["--script", "{script:pathingfixnode}"], "map"),
    ("map-pathing-problems-card", ["--command", "view.pathing.problems", "--dialog", "overlays"], "map"),
    # The graphics (View > Standard definition, Carbot), zoomed in on the units.
    ("map-view-sd", ["--command", "view.sd", "--key", "+", "--key", "+", "--key", "+"], "map"),
    ("map-view-f5", ["--key", "F5", "--key", "+", "--key", "+", "--key", "+"], "map"),
    ("map-view-f5-back", ["--key", "F5", "--wait", "300", "--key", "F5", "--key", "+", "--key", "+", "--key", "+"], "map"),
    ("map-view-carbot", ["--command", "view.carbot", "--key", "+", "--key", "+", "--key", "+"], "map"),
    # File > Project > New EUD map (--newproject: the project Sample with a new map, in a new folder {newdir}), then
    # Build (Ctrl+B) when this computer has euddraft (else the output says that the build is skipped); the Log shows
    # euddraft's lines. (--box 0: the build's question for the new map, which has no start locations: Place them. A map
    # with none does not build.)
    ("data-newproject-build", ["--newproject", "{newdir}", "--workspace", "project", "--box", "0", "--build", "--log"], "data"),
]
# The left mouse button (--click x,y[:mods], --drag x0,y0-x1,y1[:mods], in the window's pixels at scale 1, in their order
# with the --key options): each goes the host's way for a window's events (down, moves, up) and writes the same line as
# a key (with the first selected unit's place). The points are those of the map (4)Bottleneck at the fitted zoom: the
# Units palette's Marine at 1386,429, open ground at 700,650, the mineral fields at the top at 780..880,110..150 (the
# first unit at 825,128) and at the right at 1225..1260,560..600.
CASES += [
    # Units mode: a palette pick (Marine), a click on the map places it, Undo removes it.
    # Ctrl+Z held (VIEW-103): seven units placed; a short hold takes one step, 1000 ms takes four (at the press, then
    # after 500 ms one step every 150 ms or more). Ctrl+Y held gives them back, and stops at the last one.
    ("map-undo-hold", ["--mode", "units", "--click", "1386,429"] + [v for x in (500, 600, 700, 720, 1000, 1050, 1100) for v in ("--click", f"{x},650")]
     + ["--key", "Ctrl+Z:hold400", "--key", "Ctrl+Z:hold1000", "--key", "Ctrl+Y:hold3000"], "map"),
    ("map-click-place", ["--mode", "units", "--click", "1386,429", "--click", "700,650", "--key", "Ctrl+Z"], "map"),
    # The selected units are let go when another mode starts (GitHub #145): a box selects the mineral fields at the top,
    # T (Terrain) lets them go, U (Units) gives no selection back.
    ("map-mode-unselect", ["--mode", "units", "--drag", "780,110-880,150", "--key", "T", "--key", "U"], "map"),
    # A box selects the units in it; Shift and a box adds the units of the second box; Undo changes no unit.
    ("map-drag-select", ["--mode", "units", "--drag", "780,110-880,150", "--drag", "1225,560-1260,600:Shift", "--key", "Ctrl+Z"], "map"),
    # A click selects the unit; a drag moves it 40 px down (192 map pixels); Undo puts it back.
    ("map-drag-unit", ["--mode", "units", "--click", "825,128", "--drag", "825,128-825,168", "--key", "Ctrl+Z"], "map"),
    # Notes mode (OBJ-127): with a mirror on, a line of the Brush and a polygon (three clicks, Enter), each with its copy; Undo takes the polygon back. The text
    # of the Text tool on two lines goes on the map with Esc. Select: a click and a drag move the line, Delete deletes it.
    ("map-notes-draw", ["--mode", "notes", "--key", "Alt+4", "--key", "B", "--drag", "480,250-700,400", "--key", "P", "--click", "600,500", "--click", "700,500",
                        "--click", "750,600", "--key", "Enter", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "map"),
    ("map-notes-text", ["--mode", "notes", "--key", "Shift+T", "--click", "600,300", "--type", "Third base", "--key", "Enter", "--type", "watch the cliff", "--key", "Esc"], "map"),
    ("map-notes-select", ["--mode", "notes", "--key", "B", "--drag", "480,250-700,400", "--key", "V", "--drag", "590,325-690,425", "--key", "Ctrl+C", "--key", "Ctrl+V",
                          "--key", "Del"], "map"),
    # Elements mode (TRG-346): a menu drawn on the map (a box, and with Shift a text and two buttons in it), an icon and a text; each has the name that
    # was typed. A drag moves, a drag of a corner changes the size, Duplicate, Copy and Paste, Delete; Undo gives the element back.
    ("map-elements-menu", ELEMENTS_MAP + ["--click", "259,433", "--drag", "560,250-869,404", "--type", "shopMenu", "--key", "Enter", "--click", "157,433", "--click", "690,258:Shift",
                           "--click", "191,433", "--drag", "580,290-850,335:Shift", "--click", "191,433", "--drag", "580,345-850,390:Shift",
                           "--click", "225,433", "--click", "1000,270", "--type", "coin", "--key", "Enter", "--key", "Esc",
                           "--click", "157,433", "--click", "1000,360", "--type", "score", "--key", "Enter", "--click", "750,300"], "data"),
    ("map-elements-edit", ELEMENTS_MAP + ["--click", "191,433", "--drag", "560,250-760,300", "--type", "buy", "--key", "Enter", "--drag", "757,298-850,360",
                           "--drag", "660,275-760,475", "--key", "Ctrl+D", "--key", "Ctrl+C", "--move", "900,700", "--key", "Ctrl+V", "--key", "Del", "--key", "Ctrl+Z"], "data"),
    ("map-elements-picture", ELEMENTS_MAP + ["--pick", "{dotpng}", "--click", "293,433", "--click", "800,400", "--wait", "1500"], "data"),
    ("map-elements-rclick", ELEMENTS_MAP + ["--click", "191,433", "--drag", "560,250-760,300", "--type", "buy", "--key", "Enter", "--rclick", "660,275"], "data"),
    # The Menu tool; a click on the selected menu selects the button there, Duplicate puts a copy under it. A button that starts in a menu is a part of it,
    # with no Shift; Alt makes a new element. Its text is typed at once.
    ("map-elements-menu-tool", ELEMENTS_MAP + ["--click", "123,433", "--click", "560,250", "--type", "shopMenu", "--key", "Enter", "--click", "630,345", "--key", "Ctrl+D", "--key", "Ctrl+D"], "data"),
    # New element in the panel: its list, the shop at the mouse before the click, and a question put on a map that is small on the screen.
    # The card of the shop puts it on the map, the Inspector has the values of its first button, and the search box leaves one element.
    ("map-elements-card", ELEMENTS_MAP + ["--click", "136,750", "--click", "560,250", "--type", "buy", "--key", "Enter"], "data"),
    ("map-elements-inspector", ELEMENTS_MAP + ["--click", "136,750", "--click", "560,250", "--type", "buy", "--key", "Enter", "--click", "630,300"], "data"),
    ("map-elements-search", ELEMENTS_MAP + ["--click", "136,750", "--click", "560,250", "--type", "buy", "--key", "Enter", "--click", "191,433", "--click", "900,600", "--type", "other", "--key", "Enter",
                                            "--click", "150,498", "--type", "oth"], "data"),
    ("map-elements-new", ELEMENTS_MAP + ["--click", "285,498"], "data"),
    ("map-elements-new-mouse", ELEMENTS_MAP + ["--click", "285,498:Pick2", "--move", "560,350"], "data"),
    ("map-elements-new-zoom", ["--newproject", "{newdir}", "--mode", "elements", "--click", "285,498:Pick1", "--click", "800,500"], "data"),
    ("map-elements-new-title", ELEMENTS_MAP + ["--click", "285,498:Pick4", "--click", "560,250", "--type", "res", "--key", "Enter", "--click", "285,498:Pick5", "--click", "560,350", "--type", "intro", "--key", "Enter"], "data"),
    ("map-elements-icon-buttons", ELEMENTS_MAP + ["--click", "285,498:Pick3", "--click", "560,250", "--type", "buy", "--key", "Enter", "--click", "630,345"], "data"),
    ("map-elements-button-icon", ELEMENTS_MAP + ["--click", "285,498:Pick0", "--click", "560,250", "--type", "main", "--key", "Enter", "--click", "660,300", "--click", "1498,783", "--key", "Enter"], "data"),
    # The wheel over the icon and its place.
    ("map-elements-icon-wheel", ELEMENTS_MAP + ["--click", "285,498:Pick0", "--click", "560,250", "--type", "main", "--key", "Enter", "--click", "660,300", "--click", "1498,783", "--key", "Enter", "--hover", "1498,783", "--wait", "400", "--wheel", "1498,783,0,-3"], "data"),
    ("map-elements-icon-wheel-none", ELEMENTS_MAP + ["--click", "285,498:Pick0", "--click", "560,250", "--type", "main", "--key", "Enter", "--click", "660,300", "--hover", "1498,783", "--wait", "400", "--wheel", "1498,783,0,-1"], "data"),
    ("map-elements-icon-keys", ELEMENTS_MAP + ["--click", "285,498:Pick0", "--click", "560,250", "--type", "main", "--key", "Enter", "--click", "660,300", "--click", "1498,752", "--key", "Tab", "--key", "Down", "--wait", "100", "--key", "Down", "--wait", "100", "--key", "Down"], "data"),
    ("map-elements-button-icon-list", ELEMENTS_MAP + ["--click", "285,498:Pick0", "--click", "560,250", "--type", "main", "--key", "Enter", "--click", "660,300", "--popclick", "1498,783"], "data"),
    ("map-elements-screen", ELEMENTS_SCREEN + ["--drag", "1050,425-462,300", "--click", "183,260"], "data"),
    ("map-elements-screen-zoom", ELEMENTS_SCREEN + ["--key", "+", "--key", "+", "--key", "+", "--key", "+", "--key", "+", "--key", "+", "--click", "1505,782", "--key", "Up", "--key", "Enter",
                                                    "--click", "1505,782", "--key", "Down", "--key", "Enter"], "data"),
    # When it shows (TRG-357): at a location of the map; from a trigger. A click (TRG-358): Add triggers counts them, a new text gives the button its name, and the action of a click opens its trigger.
    ("map-elements-shows-none", ELEMENTS_SCREEN + ["--click", "1505,846", "--key", "Down", "--key", "Enter"], "data"),
    ("map-elements-shows-trigger", ELEMENTS_SCREEN + ["--click", "1505,846", "--key", "Down", "--key", "Down", "--key", "Enter"], "data"),
    ("map-elements-triggers", ELEMENTS_SCREEN + ["--click", "1397,920", "--popclick", "1397,920"], "data"),
    ("map-elements-click-name", ELEMENTS_SCREEN + ["--click", "1397,920", "--click", "1040,445", "--click", "1505,750", "--key", "Ctrl+A", "--type", "Buy: 50", "--key", "Enter", "--click", "1397,920:Pick0"], "data"),
    # Add action puts a block in the trigger of the click, and its sentence is in the Inspector. Shows at the location of the map, then Select on map.
    ("map-elements-action", ELEMENTS_SCREEN + ["--click", "1040,445", "--listpick", "act.setresources", "--popclick", "1459,868"], "data"),
    ("map-elements-location", ["--newproject", "{newdir}", "--mode", "locations", "--drag", "700,300-900,450", "--key", "Shift+E", "--key", "+", "--key", "+", "--key", "+",
                               "--click", "285,498:Pick0", "--click", "900,480", "--type", "main", "--key", "Enter", "--click", "1505,846", "--key", "Down", "--key", "Enter"], "data"),
    ("map-elements-turns", ELEMENTS_SCREEN + ["--click", "285,498:Pick2", "--click", "600,480", "--type", "shop", "--key", "Enter", "--click", "204,884"], "data"),
    ("map-elements-inside", ELEMENTS_MAP + ["--click", "259,433", "--drag", "560,250-869,404", "--type", "shop", "--key", "Enter", "--click", "191,433", "--drag", "580,290-850,335",
                             "--type", "Buy", "--click", "157,433", "--move", "700,270"], "data"),
    # A drag stops at the lines of other elements; with Alt it does not.
    ("map-elements-align", ELEMENTS_MAP + ["--click", "191,433", "--drag", "560,250-760,300", "--type", "one", "--key", "Enter", "--click", "191,433", "--drag", "900,500-1100,550", "--type", "two",
                            "--key", "Enter", "--drag", "1000,525-664,485"], "data"),
    ("elements-show-on-map", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick0", "--click", "1440,115"], "data"),
    # No elements yet: the panel and the Elements workspace say how elements work (UX-22). The link opens the help page.
    ("map-elements-empty", ["--newproject", "{newdir}", "--mode", "elements"], "data"),
    ("map-elements-empty-help", ["--newproject", "{newdir}", "--mode", "elements", "--click", "110,584"], "data"),
    ("elements-empty", ["--newproject", "{newdir}", "--workspace", "elements"], "data"),
    ("elements-empty-help", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "300,230"], "data"),
    # A map with no EUD project has no Elements mode: its key does nothing, and no text names it.
    ("map-elements-no-project", ["--mode", "units", "--key", "Shift+E", "--wait", "300"], "map"),
    # OBJ-135: a picture dropped in Notes mode goes on the map (the drop comes before the other inputs), a line is drawn over it;
    # Select: a drag moves the image, Undo puts it back.
    ("map-notes-image", ["--mode", "notes", "--drop", "{wirepng}", "--key", "B", "--drag", "480,250-700,400", "--key", "V",
                         "--drag", "800,450-840,480", "--key", "Ctrl+Z", "--check", "noteimages"], "map"),
    # A JPEG, a PNG that the map keeps as a JPEG (it is smaller), and one from the file dialog (the panel's + button): each shows.
    ("map-notes-image-jpeg", ["--mode", "notes", "--drop", "{photojpg}", "--check", "noteimages"], "map"),
    ("map-notes-image-photo", ["--mode", "notes", "--drop", "{photopng}", "--check", "noteimages"], "map"),
    ("map-notes-image-dialog", ["--mode", "notes", "--pick", "{photojpg}", "--click", "293,498", "--check", "noteimages"], "map"),
    # A file that is not a picture: the Log opens and says why.
    ("map-notes-image-refused", ["--mode", "notes", "--pick", "{root}/README.md", "--click", "293,498"], "map"),
    # A stack of units (Options > Units > Allow stacking): three Marines placed at one point of open ground
    # (700,650); the status bar counts the three under the mouse. Alt+click there: the list of the three, Down and
    # Enter select the second; Alt+click again, Down and Shift+Enter add the third. A click again at the same point
    # selects the next unit of the stack (the top one after the last); a drag moves the selected unit (under the top
    # one). The map's right-click menu has "Select unit here..." (in Select): its list, Down and Enter select the second.
    ("map-stack-list", ["--mode", "units", "--script", "{script:stacklist}"], "map"),
    # OBJ-121: a Marine in the map's last row of tiles has a warning, one in the middle has none;
    # the status bar says why. OBJ-122: three Marines on one place, then Select > Stacked units (item 10.5) selects them.
    ("map-unit-warnings", ["--mode", "units", "--script", "{script:unitwarnings}"], "map"),
    # The menu of the unit with the warning has Hide unit warnings; the other unit's has not, and theirs has it only while they show.
    ("map-hide-unit-warnings", ["--mode", "units", "--script", "{script:hidewarnings}"], "map"),
    # Program options > Map > Unit warnings off: a map that has them on shows none, and the menu of a unit has no Hide unit warnings.
    # The switch hides them at once, and gives them back.
    ("map-unit-warnings-off", ["--settings", "{setting:Settings/ShowUnitWarnings=0}", "--mode", "units", "--script", "{script:warningsoff}"], "map"),
    ("map-unit-warnings-switch", ["--mode", "units", "--script", "{script:warningsswitch}"], "map"),
    ("map-select-stacked", ["--mode", "units", "--script", "{script:selectstacked}"], "map"),
    ("map-stack-cycle", ["--mode", "units", "--script", "{script:stackcycle}"], "map"),
    # OBJ-114: Hide in a new location's menu (item 11).
    ("map-location-hide", ["--mode", "locations", "--drag", "500,300-900,700", "--rclick", "600,400:11", "--check", "hiddenlocs"], "map"),
    # The eye in the Locations list: of a location that is not selected (the other stays selected), again (it shows), and of
    # one of two selected ones (both hide).
    ("map-location-eye", ["--mode", "locations", "--drag", "500,300-700,500", "--drag", "800,300-1000,500", "--click", "loceye=1", "--check", "hiddenlocs"], "map"),
    ("map-location-eye-again", ["--mode", "locations", "--drag", "500,300-700,500", "--drag", "800,300-1000,500", "--click", "loceye=1",
                                "--click", "loceye=1", "--check", "hiddenlocs"], "map"),
    ("map-location-eye-selected", ["--mode", "locations", "--drag", "500,300-700,500", "--drag", "800,300-1000,500", "--click", "550,480:Shift",
                                   "--click", "loceye=selected", "--check", "hiddenlocs"], "map"),
    # OBJ-138: a location's ID, in its row and in Location properties (Enter); the filter finds it.
    ("map-location-ids", ["--mode", "locations", "--drag", "500,300-700,500", "--drag", "800,300-1000,500", "--key", "Enter", "--key", "Esc"], "map"),
    # OBJ-139: a row's drag gives the location another ID, and Undo takes it back.
    ("map-location-drag-id", ["--mode", "locations", "--drag", "500,300-700,500", "--drag", "800,300-1000,500", "--drag", "90,528-90,488", "--key", "Ctrl+1", "--key", "Ctrl+Z"], "map"),
    # In an EUD project the triggers follow, also after Undo and Redo (Ctrl+3: the Triggers workspace), and the map is saved.
    ("project-location-drag-id", ["--workspace", "triggers", "--trig", "2:0", "--key", "Ctrl+1", "--mode", "locations", "--drag", "500,300-700,500", "--drag", "800,300-1000,500",
                                  "--drag", "90,528-90,488", "--key", "Ctrl+3", "--key", "Ctrl+1", "--key", "Ctrl+Z", "--key", "Ctrl+3", "--key", "Ctrl+1", "--key", "Ctrl+Y",
                                  "--key", "Ctrl+3", "{typedlocs}"], "map"),
    # OBJ-112: the same unit's menu, Create location.
    ("map-unit-create-location", ["--mode", "units", "--script", "{script:unitlocation}", "--check", "ui"], "map"),
    ("map-stack-menu", ["--mode", "units", "--script", "{script:stackmenu}"], "map"),
    # While the Marine is picked for placing, Alt+click on the stack is the pipette (no list, no new unit).
    ("map-stack-pipette", ["--mode", "units", "--script", "{script:stackpipette}"], "map"),
    # Cosmonarchy BW maps (--cmbwmap: a map of the mod; {crigmap}: the mod's map whose trigger 1 has a Comment with CRIGs,
    # Butcher's Ballad's "01. Clenched Fist.scx", found from --cmbwmap; the mod's install is found as the program finds it). The Players
    # page's race list has Askosi (the mod's race 69) last, after the game's races 0-7; player 1's race set to it is the map's.
    ("cmbw-players-askosi", ["--cmbw", "--size", "1400x1100", "--workspace", "props", "--click", "240,114", "--click", "420,225"] + ["--key", "Up"] * 9 +
                            ["--key", "Down"] * 8 + ["--key", "Enter", "--check", "players", "{cmbwmap}"], "cmbw"),
    # MOD-100, MOD-101: the establishing shot's pages (a page is added, then page 1 is picked), a change of page 2 (its
    # text's place) that leaves page 2 shown, a page dragged over the other, a page deleted and brought back with Undo.
    ("cmbw-est-pages", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370", "--click", "150,283",
                        "--click", "150,228", "--check", "est", "{cmbwmap}"], "cmbw"),
    # OBJ-110: Import from map takes the establishing shot with its picture and font from the mod's campaign map.
    ("cmbw-import-settings", ["--cmbw", "--size", "1600x1000", "--script", "{script:cmbwimportsettings}", "--check", "mapsettings", "{crigmap}"], "cmbw"),
    ("cmbw-est-page-kept", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370", "--click", "150,283",
                            "--click", "150,228", "--click", "150,308", "--click", "1048,419", "--check", "est", "{cmbwmap}"], "cmbw"),
    ("cmbw-est-page-move", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370", "--click", "150,283",
                            "--drag", "150,228-150,318", "--check", "est", "{cmbwmap}"], "cmbw"),
    # (the keys go on after the page was made again: Alt+Up twice)
    ("cmbw-est-page-keys", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370", "--click", "150,283",
                            "--click", "150,363", "--click", "150,388", "--key", "Alt+Up", "--wait", "700", "--key", "Alt+Up", "--check", "est", "{cmbwmap}"], "cmbw"),
    ("cmbw-est-page-delete", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370", "--click", "150,283",
                              "--click", "195,203", "--check", "est", "{cmbwmap}"], "cmbw"),
    ("cmbw-est-page-undo", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370", "--click", "150,283",
                            "--click", "195,203", "--key", "Ctrl+Z", "--check", "est", "{cmbwmap}"], "cmbw"),
    # MOD-105: a picture imported for page 1: the page gets a font file made for it, and the text colors are near the game's.
    ("cmbw-est-colors", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--pick", "{shotpcx}", "--click", "400,370",
                         "--click", "600,378", "--wait", "500", "--check", "est", "{cmbwmap}"], "cmbw"),
    # The mod's campaign map has a font of its own (est\\tfont.pcx): a change of the text's place keeps it.
    ("cmbw-est-own-font", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "1048,419",
                           "--wait", "500", "--check", "est", "{crigmap}"], "cmbw"),
    # MOD-104: the page's text typed in its box goes into the map when the box loses the keys (the first line of page 1).
    ("cmbw-est-text", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370",
                       "--click", "1320,268", "--key", "End", "--type", " X", "--click", "600,698", "--wait", "500", "--check", "est", "{cmbwmap}"], "cmbw"),
    # (Undo while the box has the keys: the typed text goes in first, as its own step, and Undo takes it back)
    ("cmbw-est-text-undo", ["--cmbw", "--size", "1400x900", "--workspace", "props", "--click", "399,114", "--click", "400,370",
                            "--click", "1320,268", "--key", "End", "--type", " X", "--key", "Ctrl+Z", "--wait", "500", "--check", "est", "{cmbwmap}"], "cmbw"),
    # Solid on a new Cosmonarchy map (Badlands): Asphalt (Grass), a mod terrain, puts its fill pieces.
    ("cmbw-solid-brush", ["--cmbw", "--solid", "--key", "Q", "--type", "asphalt (grass)", "--key", "Enter", "--key", "B",
                          "--click", "560,690", "--move", "560,690"], "cmbw"),
    # MOD-141: the Isometric list's menu, Hide border variants (off: High Dirt (Dynamic) and each High Dirt; on: High Dirt alone), and
    # the pipette on High Dirt (Dirt), which takes the dynamic one in both.
    ("cmbw-dynamic-menu", ["--cmbw", "--mode", "terrain", "--rclick", "150,800"], "cmbw"),
    ("cmbw-dynamic-only", ["--cmbw", "--mode", "terrain", "--key", "Q", "--type", "high dirt (dirt)", "--key", "Enter", "--rclick", "150,800:2", "--rclick", "150,800:99"], "cmbw"),
    ("cmbw-dynamic-pipette", ["--cmbw", "--mode", "terrain", "--key", "Q", "--type", "high dirt (dirt)", "--key", "Enter", "--key", "B",
                              "--drag", "700,450-1000,600", "--click", "850,525:Alt"], "cmbw"),
    # ... the pick stays through Tile and back (Ctrl+Alt+3, 1); a pick and a mask of Rectangle's list become the dynamic one.
    ("cmbw-dynamic-kinds", ["--cmbw", "--mode", "terrain", "--key", "Q", "--type", "high dirt (dynamic)", "--key", "Enter", "--key", "Ctrl+Alt+3", "--key", "Ctrl+Alt+1"], "cmbw"),
    ("cmbw-dynamic-kinds-only", ["--cmbw", "--settings", "{setting:Settings/HideBorderVariants=1}", "--mode", "terrain", "--key", "Ctrl+Alt+2", "--key", "Q",
                                 "--type", "high dirt (dirt)", "--key", "Enter", "--click", "pal=High Dirt (Dirt):Alt", "--key", "Ctrl+Alt+1"], "cmbw"),
    ("cmbw-dynamic-pipette-only", ["--cmbw", "--settings", "{setting:Settings/HideBorderVariants=1}", "--mode", "terrain", "--key", "Q", "--type", "high dirt",
                                   "--key", "Enter", "--key", "B", "--drag", "700,450-1000,600", "--key", "V", "--click", "850,525:Ctrl"], "cmbw"),
    # Rectangle's variants of a Cosmonarchy terrain's fill (Structure (Dirt), the game's Structure tiles), as the mod's maps
    # have them: subtiles 0 to 8 all as often, 10 to 14 seldom (the game's rule).
    ("cmbw-rect-variants", ["--cmbw", "--histbox", "8,8,119,119", "--solid", "--key", "Q", "--type", "structure (dirt)", "--key", "Enter",
                            "--click", "221,459", "--click", "800,500:Shift"], "cmbw"),
    # Tools > Cosmonarchy > Mod terrain mapper: a new terrain of archetype 1 on Badlands, and the mod author's terrain rules
    # (the program's, as a file): each opens with its terrain and its canvas (CHECKS: the "isom rules:" line).
    ("cmbw-terrain-mapper-new", ["--cmbw", "--dialog", "terrainmapper:0/+1", "--size", "1500x900"], "cmbw"),
    # Duplicate with offset on a border whose ground is not the template's (Asphalt (Dirt) on High Dirt, Compound on Lava), and a
    # new terrain with a stand-in (Badlands Asphalt on Ice World's Dirt): no other ground's tiles in the canvas, and the map brush
    # puts the rects that the canvas shows (CHECKS: the "canvas:" and "map:" lines).
    # MOD-107: a rect that repeats its tiles: each template tile keeps the mod tile that was clicked for it. Four tiles again and
    # again, as in the report; mixed: each row repeats after a different number of tiles, 1 to 16.
    ("cmbw-terrain-mapper-repeat", ["--cmbw", "--dialog", "terrainmapper:5/Asphalt (Dirt)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-badlands", ["--cmbw", "--dialog", "terrainmapper:0/High Dirt (Mud)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-platform", ["--cmbw", "--dialog", "terrainmapper:1/Dirt (Space)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-ash", ["--cmbw", "--dialog", "terrainmapper:3/Structure (Dirt)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-jungle", ["--cmbw", "--dialog", "terrainmapper:4/Grass (Dirt)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-mixed", ["--cmbw", "--dialog", "terrainmapper:4/Grass (Dirt)!repeat=100,mixed@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-new", ["--cmbw", "--dialog", "terrainmapper:4/newon=4:Water:Dirt:Jungle!repeat=3264@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-mixed-new", ["--cmbw", "--dialog", "terrainmapper:4/newon=4:Water:Dirt:Jungle!repeat=3264,mixed@{mapperfile}", "--size", "1500x900"], "cmbw"),
    # MOD-108: a new terrain from 19 clicks with the fill; a plain Ctrl+click changes its tile only. A finished terrain's rects,
    # each from one tile (MOD-109).
    ("cmbw-terrain-mapper-fill-clicks", ["--cmbw", "--dialog", "terrainmapper:4/newon=4:Water:Dirt:Jungle!clicks=108:3267.2,110:3266.2,116:3264.2,118:3265.2,-1:3274.0,120:3274.0,132:3274.0,128:3268.0,130:3269.0,140:3270.2,142:3271.2,148:3266.2,152:3266.2,156:3266.2,160:3268.0,164:3272.2,168:3272.2,172:3272.0,176:3272.2@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-eyes", ["--cmbw", "--dialog", "terrainmapper:5/Asphalt (Dirt)!eyes@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-eyes-preview", ["--cmbw", "--dialog", "terrainmapper:5/Asphalt (Dirt)!eyes=4@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-detailed", ["--cmbw", "--dialog", "terrainmapper:3/High Hot Lava (High Dirt)!detailed@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-fill", ["--cmbw", "--dialog", "terrainmapper:4/Temple (Mud)!fill@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-unmapped", ["--cmbw", "--dialog", "terrainmapper:7/Asphalt (Dirt)@{mapperfile}", "--size", "1500x900", "--key", "Ctrl+U", "--wait", "1000", "--key", "Down", "--key", "Enter", "--wait", "300"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-ice", ["--cmbw", "--dialog", "terrainmapper:6/Ice (Dirt)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-repeat-twilight", ["--cmbw", "--dialog", "terrainmapper:7/Structure (Dirt)!repeat@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-copy", ["--cmbw", "--dialog", "terrainmapper:5/Asphalt (Dirt)!dupon=High Dirt@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-copy-mod", ["--cmbw", "--dialog", "terrainmapper:5/Compound (Dirt)!dupon=Lava (Dirt)@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-stand-in", ["--cmbw", "--dialog", "terrainmapper:6/newon=0:Asphalt:Dirt:Dirt@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-any-level", ["--cmbw", "--dialog", "terrainmapper:0/newon=0:Water:Dirt:High Grass@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-ash-cliff", ["--cmbw", "--dialog", "terrainmapper:3/newon=3:High Dirt:Dirt:Dirt@{mapperfile}", "--size", "1500x900"], "cmbw"),
    ("cmbw-terrain-mapper-file", ["--cmbw", "--dialog", "terrainmapper:0@{mapperfile}", "--size", "1500x900"], "cmbw"),
    # Program options > Plugins with the mod: the Terrain rules override (on or off, its file under it)
    ("cmbw-options-plugins", ["--cmbw", "--dialog", "options:5", "--size", "720x900"], "cmbw"),
    # The mod installed: the start page's first card is Cosmonarchy map, then the projects (core/views_start.inc).
    # A side panel too narrow for all the modes' names: the chosen tab has its name, the others their icons.
    ("map-panel-tabs-narrow", ["--size", "1400x900"], "map"),
    # The symmetry in the Terrain tool strip: with a mirror on, the ... button after the brushes (the rotation and the copies).
    ("map-symmetry-strip", ["--size", "1400x900", "--mode", "terrain", "--key", "Alt+1"], "map"),
    # Its menu with two brushes: the rotation first (Isometric or Tile, around the cell or the pointer), then the copies.
    ("map-symmetry-menu", ["--size", "1400x900", "--mode", "terrain", "--key", "Alt+1", "--click", "159,516", "--click", "186,521"], "map"),
    # Its menu with 64 brushes (127 copies) in a small window: the menu is as high as the window, only the copies' list
    # is shorter, with a scroll bar; the rotation above it and the choices for all copies under it show (kit_test
    # menu_list_scrolls_in_a_short_menu scrolls it).
    ("map-symmetry-menu-many", ["--size", "1000x600", "--mode", "terrain", "--key", "Alt+1", "--click", "127,481", "--type", "64", "--key", "Enter",
                                "--click", "185,481"], "map"),
    ("cmbw-start-card", ["--cmbwstart", "--size", "1400x900"], "cmbw"),
    ("cmbw-start-card-narrow", ["--cmbwstart", "--size", "1000x700"], "cmbw"),
    ("cmbw-start-card-themed", ["--cmbwstart", "--theme", "dominion", "--size", "1000x700"], "cmbw"),
    ("cmbw-start-card-public", ["--public", "--cmbwstart", "--size", "1400x900"], "cmbw"),
    # The mod installed: File > New has Cosmonarchy map first.
    ("cmbw-file-menu", ["--cmbwstart", "--size", "1400x900", "--click", "18,14"], "cmbw"),
    # File > Reopen as > Classic map: the Cosmonarchy map's tab opens again with the game's data (its palette, no mod units).
    # The Data workspace of a mod map (MOD-121): hit points, Undo and Redo, a weapon, Reset; then the trigger with the changes.
    ("cmbw-data-edit", ["--cmbw", "--size", "1600x1000", "--workspace", "data", "--data", "units:300", "--click", "670,245", "--key", "Ctrl+A", "--type", "100", "--key", "Enter",
                        "--key", "Ctrl+Z", "--wait", "200", "--key", "Ctrl+Y", "--wait", "200", "--click", "776,375:Pick0", "--click", "30,308", "--wait", "300",
                        "--click", "200,265", "--check", "classicrows", "{cmbwmap}"], "cmbw"),
    # A unit's Sprite (MOD-127): it is a unit_sprite line of the same trigger.
    ("cmbw-data-sprite", ["--cmbw", "--size", "1500x2000", "--workspace", "data", "--data", "units:300", "--click", "776,1481:Pick151", "--wait", "200",
                          "--click", "30,308", "--wait", "300", "--check", "classicrows", "{cmbwmap}"], "cmbw"),
    # A unit's new name (MOD-129): the pencil, then a set_player_unit_name line of the same trigger; the palette has it too.
    ("cmbw-data-rename", ["--cmbw", "--size", "1600x1000", "--workspace", "data", "--data", "units:524", "--textpop", "rename", "--check", "dataunitname", "{cmbwmap}"], "cmbw"),
    # A weapon's Label has the texts of the mod's stat.txt, also those past the end of its stat_txt.tbl.
    ("cmbw-data-labels", ["--cmbw", "--size", "1600x1000", "--workspace", "data", "--data", "weapons:0", "--click", "776,793:Pick2001", "--click", "776,793:Pick2000", "{cmbwmap}"], "cmbw"),
    ("cmbw-reopen-starcraft", ["--cmbwstart", "--command", "file.reopenRemastered", "--size", "1400x900", "{cmbwmap}"], "cmbw"),
    # The pictures of 0.8.1 (tools/shots/0.8.1.json): the Tiles list's terrain flags, a briefing text in the preview
    # (it wraps as the game's).
    ("map-tiles-flags-shot", ["--mode", "terrain", "--click", "246,427", "--command", "view.flags.height"], "map"),
    ("map-briefing-text-shot", ["--workspace", "briefing", "--size", "1600x1000", "--click", "543,166", "--type", "Text message", "--key", "Enter",
                                "--click", "510,830", "--type", "Welcome to Mar Sara, Magistrate. The equipment demonstration you requested is prepared-",
                                "--click", "1400,600"], "map"),
    # A briefing's sound has a play button: a game sound picked for Play sound, then its button.
    ("map-briefing-listen", ["--workspace", "briefing", "--size", "1600x1000", "--briefing", "demo:7", "--click", "415,535", "--type", "Select game sound", "--key", "Enter",
                             "--wait", "200", "--type", "blastcan", "--key", "Enter", "--wait", "100", "--click", "552,534"], "map"),
    # A classic map's race list is the game's (no Askosi).
    ("map-players-races", ["--workspace", "props", "--check", "players"], "map"),
    # The CRIG editor: the Add command search for "set_race" (a command with a word value, its race) finds it first,
    # and Enter adds it to the comment (its word lists: cmbw_test).
    # CRIGs as conditions and actions: trigger 1's Comment of commands is a row for each line; Add action lists the
    # mod's commands too (a section of their own): "set race" finds Set race, Enter adds it as a row at the end, written back into
    # a Comment (after the trigger's Set next scenario: a Comment of its own; the first Comment stays as it was).
    ("cmbw-crig-words", ["--cmbw", "--size", "1500x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--click", "700,624",
                         "--type", "set race", "--key", "Enter", "--key", "Esc", "--check", "classicrows", "{crigmap}"], "cmbw"),
    # Quick add (Q) lists the mod's commands too: "set race" then Enter adds Set race after the selected action (row 1).
    ("cmbw-crig-quickadd", ["--cmbw", "--size", "1500x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q",
                            "--type", "set race", "--key", "Enter", "--key", "Esc", "--check", "classicrows", "{crigmap}"], "cmbw"),
    # MOD-126: format has a place for its values. var's operation from its list: +== keeps the value, toggle takes it away.
    ("cmbw-crig-operation", ["--cmbw", "--size", "1600x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q",
                             "--type", "format", "--key", "Enter", "--key", "Esc", "--key", "Q", "--type", "var", "--key", "Down", "--key", "Enter", "--key", "Esc",
                             "--click", "1270,302", "--type", "add, from", "--key", "Enter", "--wait", "300",
                             "--click", "1275,302", "--type", "switch", "--key", "Enter", "--check", "classicrows", "{crigmap}"], "cmbw"),
    # MOD-126: the name of a new format row: "my score" typed in the search adds my_score; the name of a new var row: my_score from the list.
    ("cmbw-crig-varname", ["--cmbw", "--size", "1600x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q",
                           "--type", "format", "--key", "Enter", "--type", "my score", "--key", "Enter", "--key", "Esc",
                           "--key", "Q", "--type", "var", "--key", "Down", "--key", "Enter", "--type", "my_sc", "--key", "Enter",
                           "--type", "add, from", "--key", "Enter", "--type", "25", "--key", "Enter",
                           "--key", "Q", "--type", "bank link var", "--key", "Enter", "--type", "my bank", "--key", "Enter", "--key", "Esc",
                           "--check", "classicrows", "{crigmap}"], "cmbw"),
    # MOD-126: the value of a var row from the values of the game, "Player gas", then its player (Player 2).
    ("cmbw-crig-getter", ["--cmbw", "--size", "1600x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q",
                          "--type", "var", "--key", "Down", "--key", "Enter", "--key", "Esc", "--click", "1270,334", "--type", "player gas", "--key", "Enter",
                          "--type", "player 2", "--key", "Enter", "--check", "classicrows", "{crigmap}"], "cmbw"),
    # MOD-140: the value of a var row as a calculation: 10, then the add button's 5, its operator to multiply, the 5 in parentheses with 1.
    ("cmbw-crig-parts", ["--cmbw", "--size", "1600x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q",
                         "--type", "var", "--key", "Down", "--key", "Enter", "--key", "Esc", "--click", "1270,334", "--type", "10", "--key", "Enter",
                         "--click", "1302,334", "--type", "5", "--key", "Enter", "--click", "1297,334", "--type", "multiply", "--key", "Enter",
                         "--click", "1322,334", "--type", "parentheses", "--key", "Enter", "--check", "classicrows", "{crigmap}"], "cmbw"),
    # SHL-142: the mouse wheel over the values of a command's row on a new map: Set race's player (one on) and race (two on),
    # Deaths' numbers (three on and one back, one on) with their operators and the unit of time.
    ("cmbw-crig-wheel", CRIGNEW + ["--type", "set race", "--key", "Enter", "--key", "Esc", "--wait", "300", "--wheel", "501,433,0,-1",
                                   "--wheel", "556,433,0,-2", "--check", "classicrows"], "cmbw"),
    ("cmbw-crig-wheel-number", CRIGNEW + ["--type", "deaths", "--key", "Down", "--key", "Enter", "--key", "Esc", "--wait", "300", "--wheel", "659,347,0,-4",
                                          "--wheel", "659,347,0,1", "--wheel", "710,347,0,-1", "--check", "classicrows"], "cmbw"),
    # MOD-126: an operator picked for a quota stays when Esc closes the number's window; the number stays too.
    ("cmbw-crig-operator-kept", CRIGNEW + ["--type", "deaths", "--key", "Down", "--key", "Enter", "--key", "Esc", "--wait", "300", "--click", "659,347",
                                           "--type", "at most", "--key", "Enter", "--key", "Esc", "--check", "classicrows"], "cmbw"),
    # MOD-38: a condition added with Add command to a new Comment after the last action: the line goes to the conditions
    # and the Comment is gone (GitHub 370: the program crashed).
    ("cmbw-crig-comment-condition", ["--cmbw", "--size", "1500x1000", "--workspace", "classictriggers", "--classictrig", "1:1:3", "--key", "Q",
                                     "--type", "comment", "--key", "Enter", "--key", "Esc", "--click", "1200,360", "--type", "deaths", "--key", "Enter",
                                     "--check", "classicrows", "{crigmap}"], "cmbw"),
    # Select on map for a Cosmonarchy area (TRG-138): Layouts assign (Quick add), its area's list, Select on map...,
    # a click on the named location Enemy Terran: the line has its name, quoted (it has a space).
    ("cmbw-crig-pickarea", ["--cmbw", "--size", "1500x1000", "--workspace", "classictriggers", "--classictrig", "1:1:0", "--key", "Q",
                            "--type", "layouts assign", "--key", "Enter", "--key", "Esc", "--click", "1219,272", "--type", "select on", "--key", "Enter",
                            "--move", "688,902", "--click", "688,902", "{crigmap}"], "cmbw"),
]
# The floating palettes (Roadmap R40; sdl_palette_float.inc): View > Panels > Floating palettes > Terrain palette puts the
# Terrain palette in a window of its own over the map (a snapshot shows it there); a pick in it paints with that
# terrain; the map's keys (U, T) work while it has the keyboard, and it closes in another mode (whose palette is docked)
# and opens again in Terrain mode; the close box of its strip (core/views_palette_float.inc: its title bar of its own,
# over the mode's tools and the palette's rows: the whole panel floats) and its window's close puts it back in the side
# bar; in Rectangle mode it has the
# Tiles list. After each input a line "  palette: ..." says the active mode's palette's state. -docked: on and off again
# (the side bar has the palette). -settings: the settings file keeps the terrain palette floating at 320 x 480 and the
# unit palette at 300 x 420 (each window opens in its mode with its own size; the doodad palette is docked), and --check
# floatpalette writes two palettes' states into a new settings file and reads them back, with the rule of the kept
# place on the screens. -units: the unit palette in its window, with the owner and section boxes; a pick in it places
# that unit type on the map; then the location list floats too, and each mode shows only its own window.
# 0.8.5's pictures: a classic map's strings (Data > Strings: the side bar's Data, then the Strings tab), the Players
# of Map properties (all 12).
CASES += [
    ("map-data-strings", ["--size", "1400x700", "--click", "31,190", "--click", "422,175"], "map"),
    ("map-props-players", ["--size", "1400x1300", "--workspace", "props", "--click", "240,114"], "map"),
    # Map properties in a narrow window: Terrain under Map; in a wide one, Forces beside the players.
    ("map-props-narrow", ["--size", "1000x900", "--workspace", "props"], "map"),
    ("map-props-players-wide", ["--size", "1900x900", "--workspace", "props", "--click", "240,114"], "map"),
    # Assets > All files: the map's files, what File > Export keeps.
    ("map-assets-allfiles", ["--workspace", "files", "--click", "177,124"], "map"),
    # A floating Terrain palette moved over the right side bar's tabs: the outline and the tab's place show (no release).
    ("map-panel-dock-shot", ["--mode", "terrain", "--script", "{script:floatdockshot}"], "map"),
    # A custom terrain saved, then a right click on it in the Custom list: Copy as text, Import from text.
    ("map-custom-copy-shot", ["--custom", "--stamps", "{newdir}", "--wheel", "90,491,0,1", "--key", "V", "--drag", "520,640-560,660",
                              "--click", "540,655:Menu8", "--type", "Plain", "--key", "Enter", "--key", "Esc",
                              "--rclick", "200,624"], "map"),
]
CASES += [
    ("map-palette-float", ["--mode", "terrain", "--script", "{script:floatpal}"], "map"),
    ("map-palette-docked", ["--mode", "terrain", "--script", "{script:floatpaldock}"], "map"),
    # -keys: a pick after typing in the window's search box gives the keyboard to the map (F chooses Fill, the search
    # keeps "dirt"); the window moved to a screen of 150 % does not change the program's scale.
    ("map-palette-float-keys", ["--mode", "terrain", "--script", "{script:floatpalkeys}"], "map"),
    ("map-palette-float-settings", ["--settings", "{floatpalsettings}", "--mode", "terrain", "--check", "floatpalette:{newdir}",
                                    "--script", "{script:floatpaltwo}"], "map"),
    ("map-palette-float-units", ["--mode", "units", "--script", "{script:floatpalunits}"], "map"),
    # Several units in the floating unit palette, as in the side bar's: Ctrl+click adds the SCV to the Marine, Shift+click
    # picks every unit from the SCV to the Siege Tank (Tank Mode).
    ("map-palette-float-multi", ["--mode", "units", "--script", "{script:floatpalmulti}"], "map"),
    # A mode's floating palette is the side bar's palette in a window: the search typed in the side bar is the window's
    # when it floats, and the window's comes back to the side bar when it docks.
    ("map-palette-float-shared", ["--mode", "units", "--script", "{script:floatpalshared}"], "map"),
]
# The second palette (GitHub #151, Discord #122): in the default layout Units is active and the left side shows the Terrain
# list (the other side's, the second palette). A pick in that list (Platform, 196,640, under that mode's tools) goes to Terrain, which becomes the
# active mode, and the map click (700,500) paints with it. The pick used to be undone at once, so the map click changed
# nothing. (--rclick runs after the inputs, so it cannot set this up.)
CASES += [
    ("map-palette-second-pick", ["--click", "196,640", "--click", "700,500"], "map"),
    # Each docked side shows its mode's tools (Terrain left, Units right): in Units mode, a click on the Terrain side's
    # Spray (187,459) makes Terrain the mode with Spray as its tool.
    ("map-strip-other-side", ["--mode", "units", "--click", "187,459"], "map"),
    # Several locations: three made; a click selects one, Ctrl+click and Shift+click add two; a drag moves the three; Ctrl+C,
    # Ctrl+V pastes three copies (selected); Del deletes them (one undo step: Ctrl+Z gives them back); Ctrl+A selects
    # every location, Esc none; in the list a click selects one and Ctrl+click adds one.
    ("map-location-multi", ["--script", "{script:locmulti}"], "map"),
    # Each panel is its own (its pick, tools, brush, Isometric or Rectangle): a new Terrain panel's Rectangle (1144,196)
    # and its bigger brush (1157,254) are its own (the side bar's Terrain stays Isometric, size 2); a pick in the side bar's
    # list (Space) makes the side bar's panel the active one and is its own; the window's + makes the window the
    # active one again; U, then T, goes back to the Terrain panel used last (the window).
    ("map-panels-own", ["--script", "{script:panelsown}"], "map"),
    # Floating moves the side bar's panel into its window (its Rectangle and size 3), and docking moves the window's back
    # (its Isometric).
    ("map-panels-float", ["--script", "{script:panelsfloat}"], "map"),
    # Release pictures (0.6.1.3): a Tiles stamp over the map; Rectangle mode's left-right mirror; a taller minimap.
    ("map-tiles-stamp-shot", ["--mode", "terrain", "--click", "246,427", "--wait", "300", "--drag", "75,700-160,760", "--move", "700,400",
                              "--wait", "200"], "map"),
    ("map-rect-mirror-shot", ["--mode", "terrain", "--click", "246,427", "--wait", "300", "--click", "115,521", "--click", "100,720",
                              "--move", "600,400", "--wait", "200"], "map"),
    ("map-minimap-taller", ["--drag", "200,374-200,540", "--wait", "200"], "map"),
    # The palette's Extra large view (GitHub #150): Doodads mode, two big pictures in a row.
    ("map-palette-xlarge", ["--mode", "doodads", "--palview", "xlarge"], "map"),
]
# The map steps of the old Windows self-test with the mouse and the keys. After each input line a second
# line ("  state: map: <tileset> <size>; name=value ...") says the mode, the player, the sprites, the selected doodad,
# the locations, the paste, the terrain (a hash of its tiles, the tile under the mouse, the terrain selection) and the
# tabs: CHECKS reads them. --move x,y moves the mouse only (a paste's copy follows it). More points of the map at the fitted zoom: open ground at 520..640,640..720 and 900,800, space (no
# ground) at 450,450, a place where the first doodad (Dark Platform #0) fits at 559,590 and at 535,590; the Doodads
# and Sprites palettes' first item at 115,600; an item of a palette by its name: --click pal=<name> (the Terrain
# palette's Solar Array: pal=Solar Array; the first palette that shows it); a tile of the Tiles list (Rectangle): --click tile<k>, the middle of the list's k-th slot (with All tiles,
# slot k is tile value k: group k / 16, tile k % 16).
CASES += [
    # Doodads: a palette pick, a click places the doodad, Esc lets go of the pick, a click selects the doodad, a drag
    # moves it, Undo puts it back, Delete removes it, Undo gives it back.
    ("map-doodad-place", ["--mode", "doodads", "--click", "115,600", "--click", "559,590", "--key", "Esc", "--click", "559,590",
                          "--drag", "559,590-535,590", "--key", "Ctrl+Z", "--key", "Del", "--key", "Ctrl+Z"], "map"),
    # The doodad's ghost at the mouse before the click, zoomed in (+ twice, about the middle of the map view: 559,590 of
    # the fitted zoom is at 405,627): where it does not fit (red), then where it fits (green).
    ("map-doodad-ghost", ["--mode", "doodads", "--click", "115,600", "--key", "+", "--key", "+", "--move", "830,520",
                          "--move", "405,627"], "map"),
    # The same place with a symmetry (Alt+1): the doodad shows at its mirrored place too.
    ("map-doodad-ghost-copies", ["--mode", "doodads", "--click", "115,600", "--move", "559,590", "--key", "Alt+1", "--move", "559,590"], "map"),
    # Sprites: a palette pick, a click places the sprite, Esc, a click selects it, Undo removes it.
    ("map-sprite-place", ["--mode", "sprites", "--click", "115,661", "--click", "560,690", "--key", "Esc", "--click", "560,690",
                          "--key", "Ctrl+Z"], "map"),
    # Locations: a drag makes one, a drag of its right edge makes it wider, F2 opens the prompt (Rename location): the
    # name typed over the old one (selected when the prompt opens) and Enter rename it; three Undos take the name, the
    # size and the location back. The prompt's inputs' lines come before F2's line.
    ("map-location-make", ["--mode", "locations", "--drag", "520,640-600,700", "--drag", "600,670-640,670", "--key", "F2",
                           "--type", "Selftest Spot", "--key", "Enter", "--key", "Ctrl+Z", "--key", "Ctrl+Z", "--key", "Ctrl+Z"], "map"),
    # Terrain: a palette pick (Solar Array), the brush (B) and a drag paints; Undo takes the paint back.
    ("map-terrain-brush", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "B", "--drag", "520,650-640,690", "--key", "Ctrl+Z"], "map"),
    # The window loses the focus during a stroke (--lostdrag: Alt+Tab before the release, which does not come): the
    # stroke with Solar Array ends at once, as the Windows program's WM_CAPTURECHANGED: the mouse that moves after it
    # paints nothing, the pick stays, and one Undo takes the stroke back.
    ("map-terrain-lostdrag", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "B", "--lostdrag", "520,650-640,690",
                              "--move", "700,650", "--key", "Ctrl+Z"], "map"),
    # Rectangle: a tile of the Tiles list, the brush and a click puts the tile there; Undo takes it back.
    ("map-terrain-rect-paint", ["--rect", "--click", "tile16", "--key", "B", "--click", "560,690", "--key", "Ctrl+Z"], "map"),
    # The Tiles list scrolled to its end and back to its start with the wheel (GitHub #148: a crash at the end of the
    # list): a frame after each notch, each with new tiles. No picture that a frame drew goes before the GPU has drawn
    # that frame (freedinframe), and the list keeps the pictures of a few tile groups, not of all.
    ("map-terrain-rect-scroll", ["--rect"] + ["--wheel", "200,750,0,-20"] * 100 + ["--wheel", "200,750,0,200"] * 10, "map"),
    # The isometric brush over tiles placed in Rectangle mode (GitHub #143): a click paints Solar Array, a tile of the
    # Tiles list is placed there (Tile at 246,427), then the same click paints Solar Array again (Isometric at
    # 135,427; the ISOM does not change): a tile of the brush's group is there again, not the placed one.
    ("map-terrain-brush-over-tiles", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "B", "--click", "560,690",
                                      "--move", "560,690", "--click", "246,427", "--click", "tile16", "--key", "B",
                                      "--click", "560,690", "--click", "135,427", "--click", "pal=Solar Array", "--key", "B",
                                      "--click", "560,690"], "map"),
    # The quick picker (Q) in Rectangle mode (GitHub #141): its rows are the tile groups, found as the Tiles list's
    # search finds them; Enter picks the first one's tile, as a click in the list does.
    ("map-terrain-rect-quick", ["--rect", "--key", "Q", "--type", "solar array", "--key", "Enter"], "map"),
    # The quick picker (Q) in Rectangle mode scrolled to its end with the wheel, notch by notch with only the picker's
    # window painting (as when it scrolls; the Tiles list does not paint): it keeps the pictures of a few tile groups,
    # not of each group it showed (each is 16 tiles). The last notch shows that it is at its end: the list stays.
    ("map-terrain-rect-quick-scroll", ["--rect", "--key", "Q", "--wheel", "832,500,0,-1:Repeat200", "--wheel", "832,500,0,-1"], "map"),
    # The Tiles list at the side bar's widths that give it 240, 320 and 480 px ({leftwidth:<n>}: a settings file with
    # that side width; the list is the side less 10 px at each side, and less its scroll bar), and 480 px at the scale 1.5 (GitHub #128, #139):
    # 16 tiles in a row, the tiles scaled to fill the width with 1 px between them; a click at the middle of slot 37
    # (group 2, tile 5) and of slot 63 (group 3, tile 15, the last column) picks that tile.
    ("map-tiles-grid-240", ["--settings", "{leftwidth:252}", "--rect", "--click", "tile37", "--click", "tile63"], "map"),
    ("map-tiles-grid-320", ["--settings", "{leftwidth:332}", "--rect", "--click", "tile37", "--click", "tile63"], "map"),
    ("map-tiles-grid-480", ["--settings", "{leftwidth:492}", "--rect", "--click", "tile37", "--click", "tile63"], "map"),
    ("map-tiles-grid-480-scale15", ["--settings", "{leftwidth:332}", "--scale", "1.5", "--size", "2400x1500", "--rect",
                                    "--click", "tile37", "--click", "tile63"], "map"),
    # The Diamond's height (#dev, 2026-10-27): two clicks on the height's up arrow make it 2 x 4 (no longer linked), the
    # size's up arrow makes it 3 x 4 (diamonds, Isometric); Rectangle keeps its own brush (GitHub #155): 2 x 1 tiles,
    # its up arrow makes it 3 x 1.
    ("map-brush-diamond-height", ["--mode", "terrain", "--click", "326,491", "--click", "293,489:Repeat2", "--click", "198,489",
                                  "--click", "246,431", "--click", "198,491"], "map"),
    # The Circle's and the Diamond's brush in Rectangle mode drawn as their outline on the tile edges, not as tiles
    # (GitHub #135, #136): size 7 (five clicks on the size's up arrow) with the height linked (330,487: the link; the
    # Rectangle brush is 2 x 1 at first), the mouse over the map. The Square (Rectangle's first shape) stays as it
    # was: its tiles and a box.
    ("map-tiles-brush-diamond", ["--rect", "--click", "tile16", "--key", "B", "--wheel", "90,491,0,-1", "--click", "330,487",
                                 "--click", "296,487:Repeat5", "--move", "700,600"], "map"),
    ("map-tiles-brush-circle", ["--rect", "--click", "tile16", "--key", "B", "--wheel", "90,491,0,1", "--click", "330,487", "--click", "296,487:Repeat5",
                                "--move", "700,600"], "map"),
    ("map-tiles-brush-square", ["--rect", "--click", "tile16", "--key", "B", "--click", "330,487", "--click", "296,487:Repeat5",
                                "--move", "700,600"], "map"),
    # Rect (the code's Solid, docs/dev/solid-terrain-brush.md): Solar Array from the terrain list (the quick picker), the
    # Brush at size 1 (1 x 1: the brush is in tiles) puts one tile of Solar Array's own; Undo takes it back; Ctrl+Alt+T
    # goes to Tile, Custom, then Isometric (the strip's order), whose list has the same terrains.
    ("map-solid-brush", ["--solid", "--key", "Q", "--type", "solar array", "--key", "Enter", "--key", "B", "--wheel", "560,690,0,-1:Alt",
                         "--click", "560,690", "--key", "Ctrl+Z", "--key", "Ctrl+Alt+T", "--key", "Ctrl+Alt+T", "--key", "Ctrl+Alt+T"], "map"),
    # Solid at size 3 (3 x 1 tiles: the Rectangle brush's height is 1 at first) in one click.
    ("map-solid-size3", ["--solid", "--key", "Q", "--type", "solar array", "--key", "Enter", "--key", "B",
                         "--wheel", "560,690,0,1:Alt", "--click", "560,690", "--move", "560,690"], "map"),
    # Rectangle's variants as the game's maps have them (the game's rule: the common variants all as often, the variants
    # after the group's first empty megatile 1 time in 20): Road War's Asphalt filled with Rectangle (Shift+Fill: every
    # tile of that terrain), the tiles counted (--histbox: tilehist=).
    ("map-rect-variants", ["{maps}/(2)Road War.scm", "--histbox", "0,0,255,255", "--solid", "--click", "800,500:Ctrl", "--click", "221,459",
                           "--click", "800,500:Shift"], "data"),
    # Rectangle painted over its own tiles again and again (60 clicks at one place, brush 4 x 4: the height linked at 330,487;
    # one row takes the tiles above it, the map's: the same ones each time): the rare variants stay
    # rare (the tiles in the brush counted after each click: --histbox mouse,2,1).
    ("map-rect-variants-repeat", ["{maps}/(2)Road War.scm", "--histbox", "mouse,2,1", "--solid", "--click", "800,500:Ctrl", "--key", "B",
                                  "--wheel", "800,500,0,1:Alt", "--wheel", "800,500,0,1:Alt", "--click", "330,487"] + ["--click", "800,500"] * 60, "data"),
    # Mode > Terrain tools' keys: from Units mode, Ctrl+Alt+3 is Terrain mode with Tile, then Ctrl+Alt+2 Rectangle, Ctrl+Alt+4
    # Custom and Ctrl+Alt+1 Isometric; the picture: Find command (Ctrl+P) with the items, their keys and the one on.
    # The terrain tools go with the map (TER-131): a map saved with Tile and a brush of its own opens with them, after the
    # tab before changed to Isometric (no settings: only the map's data has them). With settings: a new map starts with the
    # ones used last, and a map that this computer showed later with other tools opens with those.
    ("map-terrain-tools-file", ["--pick", "{out}/tools-a.scx", "--pick", "{out}/tools-b.scx", "--script", "{script:toolsfile}"], "map"),
    ("map-terrain-tools-new", ["--settings", "{setting:SmoothPan=0}", "--script", "{script:toolsnew}"], "map"),
    ("map-terrain-tools-computer", ["--settings", "{setting:SmoothPan=1}", "--pick", "{out}/tools-c.scx", "--script", "{script:toolscomputer}"], "map"),
    ("map-terrain-kind-keys", ["--mode", "units", "--key", "Ctrl+Alt+3", "--key", "Ctrl+Alt+2", "--key", "Ctrl+Alt+4", "--key", "Ctrl+Alt+1",
                               "--key", "Ctrl+Alt+2", "--key", "Ctrl+P", "--type", "terrain tools"], "map"),
    # Solid with the left-right mirror: the same stroke without it, Undo, then with it puts twice the tiles.
    ("map-solid-mirror", ["--solid", "--key", "Q", "--type", "solar array", "--key", "Enter", "--key", "B", "--wheel", "560,690,0,-1:Alt",
                          "--drag", "520,650-600,650", "--key", "Ctrl+Z", "--key", "Alt+1", "--drag", "520,650-600,650",
                          "--move", "560,600"], "map"),
    # The terrain selection (V) of the Diamond and of the Circle: its outline (Isometric: on the diamonds' edges;
    # Rectangle: on the tile edges), as the rectangle's (GitHub #135, #136).
    ("map-terrain-select-square", ["--mode", "terrain", "--key", "V", "--drag", "520,600-700,720"], "map"),
    ("map-terrain-select-diamond", ["--mode", "terrain", "--key", "V", "--wheel", "90,485,0,-1", "--drag", "520,600-700,720"], "map"),
    ("map-terrain-select-circle", ["--mode", "terrain", "--key", "V", "--wheel", "90,485,0,1", "--drag", "520,600-700,720"], "map"),
    ("map-tiles-select-circle", ["--rect", "--key", "V", "--wheel", "90,491,0,1", "--drag", "520,600-700,720"], "map"),  # (Select's own shape: Square, then Circle)
    # Isometric: the outline of the diamonds that a copy takes, also while the Square is dragged (bright: the box as
    # dragged), with Shift (the result and the added part), after Shift, and after the Lasso.
    ("map-terrain-select-square-drag", ["--mode", "terrain", "--key", "V", "--drag", "520,600-700,720:Hold"], "map"),
    ("map-terrain-select-add-drag", ["--mode", "terrain", "--key", "V", "--drag", "520,600-700,720", "--drag", "640,680-820,780:Shift+Hold"], "map"),
    ("map-terrain-select-added", ["--mode", "terrain", "--key", "V", "--drag", "520,600-700,720", "--drag", "640,680-820,780:Shift"], "map"),
    ("map-terrain-select-lasso", ["--mode", "terrain", "--key", "K", "--drag", "520,600-720,580-760,760-540,740-520,600"], "map"),
    # Rectangle's Diamond: a diamond of whole tiles, its rows in steps of 2 tiles, as the map's diamonds.
    ("map-tiles-select-diamond", ["--rect", "--key", "V", "--wheel", "90,491,0,-1", "--drag", "520,600-680,680"], "map"),
    # Rectangle: Ctrl+C of a box makes the copied tiles the Brush's stamp (Discord feedback #49): a click places them there.
    # TER-31: a paste of tiles has its middle at the mouse. The tiles round the mouse (--histbox) at the middle of 5 x 3 tiles, at
    # another place before the paste, and there after it; then 4 x 2 tiles, with the mouse beside their middle.
    ("map-tiles-paste-center", ["--rect", "--histbox", "mouse,2,1", "--key", "V", "--drag", "809,301-835,315", "--move", "822,308",
                                "--move", "542,502", "--key", "Ctrl+C", "--key", "Ctrl+V", "--click", "542,502"], "map"),
    ("map-tiles-paste-center-even", ["--rect", "--histbox", "mouse,1,0", "--key", "V", "--drag", "809,301-829,308", "--move", "820,306",
                                     "--move", "540,500", "--key", "Ctrl+C", "--key", "Ctrl+V", "--click", "540,500"], "map"),
    # The same with a symmetry on: the status bar says that its copies were pasted too (TER-31).
    ("map-tiles-paste-symmetry", ["--rect", "--key", "V", "--drag", "809,301-835,315", "--key", "Alt+1", "--key", "Ctrl+C", "--key", "Ctrl+V",
                                  "--click", "542,502"], "map"),
    # M on copied tiles (TER-31): their pictures mirror too, and M again gives the same tiles back.
    ("map-tiles-paste-mirror", ["--rect", "--key", "V", "--drag", "520,300-900,500", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "700,600", "--key", "M"], "map"),
    ("map-tiles-paste-mirror-twice", ["--rect", "--key", "V", "--drag", "520,300-900,500", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "700,600", "--key", "M", "--key", "M"], "map"),
    ("map-terrain-paste-symmetry", ["--mode", "terrain", "--key", "V", "--drag", "520,640-600,700", "--key", "Alt+1", "--key", "Ctrl+C",
                                    "--key", "Ctrl+V", "--click", "900,800"], "map"),
    ("map-rect-copy-stamp", ["--mode", "terrain", "--click", "246,427", "--wait", "300", "--key", "V", "--drag", "520,640-600,700",
                             "--key", "Ctrl+C", "--click", "900,800", "--move", "1000,850", "--wait", "200"], "map"),
    # Custom terrain (Terrain's Custom; the files in a new folder: --stamps, never the user's): the square shape, Select
    # (V), a drag selects 7 x 4 tiles, Shift+click adds a tile apart from them, Ctrl+click takes one out of them; a right
    # click on the selection > Save as custom terrain (item 10) and the name typed; the same name again: Replace? (--box
    # 0: Replace); three more (the Custom list's headings are real folders: the names' '_' makes none, so the rows are
    # the four names, sorted); Cut makes null tiles where a click on Test_Bridges_Left in the Custom list then places it
    # (exactly its 28 tiles: its box is 13 x 10), Ctrl+Z takes it back; Q finds "bridges right"; Rename (item 0) of Plain; Delete (item 1) of Test_Ramp (--box 0: Delete): its file is gone.
    ("map-custom-terrain", ["--custom", "--stamps", "{newdir}", "--wheel", "90,491,0,1", "--key", "V", "--drag", "520,640-560,660",
                            "--click", "600,700:Shift", "--click", "540,650:Ctrl",
                            "--click", "540,655:Menu8", "--type", "Test_Bridges_Left", "--key", "Enter",
                            "--click", "540,655:Menu8", "--type", "Test_Bridges_Left", "--key", "Enter", "--box", "0",
                            "--click", "540,655:Menu8", "--type", "Test_Bridges_Right", "--key", "Enter",
                            "--click", "540,655:Menu8", "--type", "Test_Ramp", "--key", "Enter",
                            "--click", "540,655:Menu8", "--type", "Plain", "--key", "Enter",
                            "--drag", "840,760-960,850", "--key", "Ctrl+X", "--click", "custom=Test_Bridges_Left", "--click", "900,800",
                            "--key", "Ctrl+Z", "--key", "Esc", "--key", "Q", "--type", "bridges right", "--key", "Enter",
                            "--click", "custom=Plain:Menu0", "--type", "Renamed", "--key", "Enter",
                            "--click", "custom=Test_Ramp:Menu1", "--box", "0", "--move", "700,500", "--wait", "200"], "map"),
    # Release picture: a selection of any shape (a drag, a Shift+drag apart from it, a Ctrl+drag out of it) and its menu
    # with Save as custom terrain.
    ("map-custom-select-shot", ["--custom", "--stamps", "{newdir}", "--wheel", "90,491,0,1", "--key", "V", "--drag", "600,440-690,500",
                                "--drag", "540,470-590,530:Shift", "--drag", "630,460-650,480:Ctrl", "--rclick", "685,445"], "map"),
    # The Custom list shows only the custom terrain of the map's tileset: saved on Bottleneck (Space Platform), none in
    # Volcanis (Ash World) after Ctrl+O; with none, the list says how to make it.
    ("map-custom-other-tileset", ["--custom", "--stamps", "{newdir}", "--key", "V", "--drag", "520,640-560,660",
                                  "--click", "540,655:Menu8", "--type", "Platform_Piece", "--key", "Enter",
                                  "--key", "Ctrl+O", "--pick", "{maps}/(2)Volcanis.scm", "--click", "299,427"], "map"),
    # Units: the placement preview at the left-right mirror image too (Discord feedback #133).
    ("map-units-mirror-ghost", ["--mode", "units", "--click", "1371,187", "--click", "1386,579", "--wheel", "831,525,0,-4", "--move", "700,500",
                                "--wait", "200"], "map"),
    # Sprites: the mirror row and Turns as Units have them; a placed sprite has its mirror image (one undo step) and the
    # preview shows it there too (Discord feedback #132).
    ("map-sprites-mirror", ["--mode", "sprites", "--click", "115,461", "--click", "115,661", "--click", "700,500",
                            "--wheel", "831,525,0,-4", "--move", "700,500", "--wait", "200"], "map"),
    # Terrain select (V): a drag selects, Copy, Paste: the copy follows the mouse; a click puts it; Undo; Cut; Undo.
    ("map-terrain-paste", ["--mode", "terrain", "--key", "V", "--drag", "520,640-600,700", "--key", "Ctrl+C", "--key", "Ctrl+V",
                           "--move", "900,800", "--click", "900,800", "--key", "Ctrl+Z", "--key", "Esc", "--key", "V",
                           "--drag", "520,640-600,700", "--key", "Ctrl+X", "--key", "Ctrl+Z"], "map"),
    # The terrain paste's ghost at the mouse.
    ("map-terrain-paste-ghost", ["--mode", "terrain", "--key", "V", "--drag", "520,640-600,700", "--key", "Ctrl+C", "--key", "Ctrl+V",
                                 "--move", "900,800"], "map"),
    # The units' paste: a box selects the mineral fields at the top, Copy, Paste: the copy follows the mouse (on ground:
    # green; over space: red); a click on ground places it; Undo.
    ("map-paste-ghost", ["--mode", "units", "--drag", "780,110-880,150", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "700,650"], "map"),
    ("map-paste-ghost-red", ["--mode", "units", "--drag", "780,110-880,150", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "450,450"], "map"),
    # Two marines, placed off the grid lines, then copied.
    ("map-paste-snap", ["--mode", "units", "--click", "1386,429", "--click", "790,560:Shift", "--click", "811,571:Shift", "--key", "Esc",
                        "--drag", "775,545-825,585", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "782,540", "--key", "Ctrl+J",
                        "--key", "1", "--move", "783,541", "--click", "783,541", "--key", "Esc",
                        "--drag", "755,522-805,554"], "map"),
    ("map-paste-placed", ["--mode", "units", "--drag", "780,110-880,150", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "700,650",
                          "--click", "700,650", "--key", "Ctrl+Z"], "map"),
    # Paste: Ctrl+V lets the selection go; 3 gives the copy to Player 3 before it is placed.
    ("map-paste-owner", ["--mode", "units", "--drag", "780,110-880,150", "--key", "Ctrl+C", "--key", "Ctrl+V", "--key", "3",
                         "--move", "700,650", "--click", "700,650"], "map"),
    # The player keys: 3 picks the placement's player; a Marine placed is player 3's; Esc and a click select it; 5 gives
    # it to player 5 and 0 to player 10 (the placement's player stays 3); with the Marine picked again, 7 is the
    # placement's player and the selected Marine stays player 10's.
    ("map-player-keys", ["--mode", "units", "--key", "3", "--click", "1386,429", "--click", "700,650", "--key", "Esc",
                         "--click", "700,650", "--key", "5", "--key", "0", "--click", "1386,429", "--key", "7"], "map"),
    # In Terrain mode the keys pick the palette's terrains: 1 the first, 3 the third, 0 the tenth (the player stays 1).
    ("map-terrain-keys", ["--mode", "terrain", "--key", "1", "--key", "3", "--key", "0"], "map"),
    # Tabs: a new project (--newproject, its map in a second tab), Ctrl+Shift+Tab goes back to the map, Ctrl+Tab to the
    # project, Ctrl+W closes it (the map's tab is active).
    ("map-tabs", ["--newproject", "{newdir}", "--key", "Ctrl+Shift+Tab", "--key", "Ctrl+Tab", "--key", "Ctrl+W"], "map"),
    # The quick picker (Q), a pop-out over the map that is not modal (at 522,182-1142,782): "marine" typed, a click on
    # its first row picks the Marine and closes it; Q opens it again, and a click on the map outside it closes it and
    # places a Marine there, as the press of a user's mouse does.
    ("map-quick-click", ["--mode", "units", "--key", "Q", "--type", "marine", "--click", "832,280", "--key", "Q",
                         "--click", "1200,850"], "map"),
    # The quick picker's keys and typed text as Windows gives them (--keysfromopener: from the main window under the
    # pop-out): "marine" filters its rows and Enter picks the Marine (GitHub #153).
    ("map-quick-typing", ["--keysfromopener", "--mode", "units", "--key", "Q", "--type", "marine", "--key", "Enter"], "map"),
]
# The wheel and a trackpad on the map (--wheel x,y,dx,dy[:precise][:mods], --pinch x,y,scale; in the window's pixels):
# a wheel's notch zooms at the mouse (1.2 times). Only macOS tells a trackpad's two-finger scroll (precise) from a
# wheel's: there it moves the map with the fingers, and Cmd and a trackpad's scroll zoom (1.2 times each 4 of its
# notches). On Windows and Linux a scroll with fractions is a smooth wheel's (a Logitech MX: 0.25 a step), and it
# zooms as the wheel (1.2 times a notch); Ctrl too. A pinch zooms around the mouse on each system. Each line says the
# point in the map view and the camera before and after: CHECKS reads them.
CASES += [
    ("map-script-session", ["--script", "{script:session}:3"], "map"),
    ("map-script-dialogs", ["--mode", "locations", "--drag", "520,640-600,700", "--script", "{script:dialogs}:300"], "map"),
    ("project-script-reopen", ["--script", "{script:reopen}:6"], "project"),
    ("script-nodata", ["--noinstall", "--script", "{script:nodata}:3"], ""),
]
CASES += [
    ("map-wheel-zoom", ["--wheel", "700,500,0,1"], "map"),
    ("map-wheel-smooth", ["--wheel", "700,500,0,0.25:precise"], "map"),
    ("map-trackpad-pan", ["--wheel", "700,500,1,-1.5:precise"], "map"),
    ("map-trackpad-ctrl-zoom", ["--wheel", "700,500,0,2:precise:Ctrl"], "map"),
    ("map-pinch", ["--pinch", "700,500,1.5"], "map"),
    # Alt + pinch with a brush (the terrain brush, B): the brush's size up (fingers apart), then down; the zoom stays.
    ("map-brush-pinch", ["--mode", "terrain", "--key", "B", "--pinch", "700,500,1.5:Alt", "--pinch", "700,500,0.6:Alt"], "map"),
    # macOS's smart zoom (a double tap with two fingers; --smartzoom feeds the event that mac_input.mm gives): in two
    # times at the mouse, then back to the zoom before.
    ("map-smartzoom", ["--smartzoom", "700,500", "--smartzoom", "700,500"], "map"),
    # Swipes between the tabs (a new project gives the second tab): three fingers to the right (the tab before: the
    # map's) and to the left (the next: the project's), as macOS's monitor gives them (--swipe); then two fingers to
    # the right on the tabs' strip (a scroll as macOS gives it), the map's tab again.
    ("map-swipe", ["--newproject", "{newdir}", "--swipe", "800,500,right", "--swipe", "800,500,left",
                   "--wheel", "100,43,-8,0:precise:mac"], "map"),
]
# The workspaces' edits with the mouse and the keys (the Windows self-test's steps off the map). --type types text into
# the view with the focus; --wait ms lets the program's timers run. A dialog or pop-out that an input opened (a list
# picker, the block picker, a value's pop-out, a text prompt) takes the next keys and text, and closes when there are no
# more. The mouse's points are the main window's, as on the screen: a pop-out takes a click on it, and a click outside
# it closes it; a dialog takes the clicks in its own pixels. A modal window's inputs' lines come before the line of the
# input that opened it. After each input's line, a line "  state: ..." says what the workspace holds (sdl_shot_state.inc).
# File > Export map image (Ctrl+Shift+E): the dialog (--mapimage: its first options; Enter: Export), the save dialog's
# answer (--pick), then the PNG. Each case exports twice, with the units and without them: the PNGs have the size of
# the area at the scale, and the pixel at a unit's place is not the same in the two (CHECKS: check_map_image).
# quarter: the whole map at 1/4 (8 pixels a tile); region: a terrain selection of 32 x 24 tiles at full size.
MAP_IMAGE = "--mapimage", "--key", "Ctrl+Shift+E", "--key", "Enter", "--pick"
CASES += [
    ("map-image-quarter", [MAP_IMAGE[0], "8,whole,units", *MAP_IMAGE[1:], "{out}/map-image-quarter-units.png",
                           MAP_IMAGE[0], "8,whole,nounits", *MAP_IMAGE[1:], "{out}/map-image-quarter-nounits.png"], "map"),
    ("map-image-region", [MAP_IMAGE[0], "32,selection,units,sel=50:0:82:24", *MAP_IMAGE[1:], "{out}/map-image-region-units.png",
                          MAP_IMAGE[0], "32,selection,nounits,sel=50:0:82:24", *MAP_IMAGE[1:], "{out}/map-image-region-nounits.png"], "map"),
    # parts: the whole map at 1/2 (16 pixels a tile: 2048 x 2048, 4 parts in 2 bands; each band goes into the PNG on a
    # thread while the next is drawn). cancel: the same file at 1/4, then again at 1/2 with cancel=2 (the export stops
    # after 2 parts, as the progress window's Cancel does): the file of the first export stays, and no .part file.
    # RND-85: a Marine at the back of a beacon is over the beacon, as in the game.
    ("map-image-beacon", [MAP_IMAGE[0], "32,whole,units", *MAP_IMAGE[1:], "{out}/map-image-beacon-map.png", "{beaconmap}"], "map"),
    ("map-image-parts", [MAP_IMAGE[0], "16,whole,units", *MAP_IMAGE[1:], "{out}/map-image-parts-map.png"], "map"),
    ("map-image-cancel", [MAP_IMAGE[0], "8,whole,units", *MAP_IMAGE[1:], "{out}/map-image-cancel-map.png",
                          MAP_IMAGE[0], "16,whole,units,cancel=2", *MAP_IMAGE[1:], "{out}/map-image-cancel-map.png"], "map"),
]
CASES += [
    # The New map page's Format row (SHL-143): StarCraft: Remastered of 2 choices (no Cosmonarchy BW without the mod); a
    # click opens its list.
    ("newpage-format", ["--newpage", "classic", "--click", "1338,360"], "data"),
    # The New map page (TER-122): Create with the first choices makes a blank Badlands map (128 x 128).
    ("newpage-create", ["--newpage", "classic", "--click", "1444,922"], "data"),
    # Start from Noise: a preview of the terrain fields with no bases (the Bases section is off).
    ("newpage-noise", ["--newpage", "classic", "--click", "130,261", "--wait", "2500", "--wait", "500"], "data"),
    # Noise with bases (TER-123): Create makes the generator's map.
    ("newpage-melee-create", ["--newpage", "generate", "--wait", "3000", "--click", "1444,922", "--wait", "500"], "data"),
    # Copy a map: Browse... with Crescent Moon, then Create makes a map of its terrain.
    ("newpage-copy", ["--newpage", "classic", "--click", "130,363", "--click", "1493,302", "--pick", "{maps}/BroodWar/(4)Crescent Moon.scx",
                      "--click", "1444,922", "--wait", "500"], "data"),
    # The preview's zoom: the wheel over the preview zooms in one notch (1.2, as the map's).
    ("newpage-zoom", ["--newpage", "generate", "--wait", "3000", "--wheel", "567,461,0,1"], "data"),
    # The zoomed preview: a drag with the middle button moves the map (the pan changes).
    ("newpage-zoom-middle", ["--newpage", "generate", "--wait", "3000", "--wheel", "567,461,0,1", "--wheel", "567,461,0,1", "--wheel", "567,461,0,1",
                             "--drag", "600,500-500,420:Middle"], "data"),
    # Create's map has doodads (Noise with Scenario; the preview shows them too).
    ("newpage-noise-doodads", ["--newpage", "classic", "--click", "130,261", "--wait", "2500", "--click", "1444,922", "--wait", "500"], "data"),
    # The wheel over a number's box steps it (Players 4 to 3, in the Bases section).
    ("newpage-number-wheel", ["--newpage", "generate", "--wait", "3000", "--move", "1095,808", "--wheel", "1095,808,0,-1", "--wait", "2000"], "data"),
    # TER-123: Noise with no doodads, then Bases > Add bases: a symmetry is selected, the map has start locations and
    # bases on ground made for them (other tiles than with no bases), and the check passes (each start reaches the others).
    ("newpage-bases", ["--newpage", "classic", "--click", "130,261", "--wait", "500", "--click", "1095,704", "--key", "Ctrl+A", "--type", "0", "--key", "Enter",
                       "--wait", "2500", "--wait", "300", "--click", "946,744", "--click", "1078,776", "--wait", "3500", "--wait", "300"], "data"),
    # TER-123: a drag of a base on the preview pins it (the seed code has n2); the map is made again and the check passes.
    ("newpage-base-drag", ["--newpage", "generate", "--wait", "4000", "--drag", "493,547-555,505", "--wait", "4000", "--wait", "300"], "data"),
    # TER-123: a drag of a base's size handle makes its ground larger (the pin n2 has a radius of 10 or more).
    ("newpage-base-size", ["--newpage", "generate", "--wait", "4000", "--drag", "535,547-562,547", "--wait", "4000", "--wait", "300"], "data"),
    # TER-122, TER-123: Noise with bases, Height 192, 2 players and no expansions: a map of 128 x 192 with 2 bases.
    ("newpage-tall", ["--newpage", "generate", "--wait", "2000", "--click", "1095,296", "--key", "Ctrl+A", "--type", "192", "--key", "Enter", "--wait", "500",
                      "--click", "1095,808", "--key", "Ctrl+A", "--type", "2", "--key", "Enter", "--wait", "500", "--click", "1095,840", "--key", "Ctrl+A",
                      "--type", "0", "--key", "Enter", "--wait", "4500", "--wait", "300"], "data"),
    # TER-123: Blank with Bases > Add bases is a flat map with start locations and bases.
    ("newpage-blank-bases", ["--newpage", "classic", "--click", "1014,400", "--click", "1146,432", "--wait", "3500", "--wait", "300"], "data"),
    # The terrain fields' bar: a drag of the first part's handle makes the field larger.
    ("newpage-field-handle", ["--newpage", "classic", "--click", "130,261", "--wait", "2000", "--drag", "1005,392-1080,392", "--wait", "2000"], "data"),
    # A field's Amount dragged to 0 and up again in one drag: at 0 the field has no handle in the bar, so the page has one
    # control less while the button is down, and the drag still belongs to the same slider (GitHub #388: a crash).
    ("newpage-field-zero", ["--size", "1600x950", "--newpage", "classic", "--click", "130,261", "--wait", "2000", "--drag", "1031,570-1010,570:Hold", "--wait", "500",
                            "--move", "1070,570", "--wait", "2000"], "data"),
    # Start from Remix (TER-110 to TER-113): Add map... with Crescent Moon; its patterns in a new order.
    ("genpage-remix", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,329", "--wait", "500",
                       "--click", "949,398", "--pick", "{maps}/BroodWar/(4)Crescent Moon.scx",
                       "--wait", "8000"], "data"),
    # Noise with Scenario (TER-105): Symmetry Mirror left and right (the second picture of the row).
    # Two waits: a --wait runs the finished previews' work only at its end.
    ("genpage-shapes", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,261", "--wait", "2000",
                        "--click", "1190,672", "--wait", "2000", "--wait", "3000"], "data"),
    # Start from Image (TER-106): Select image... with a screenshot of the program.
    ("genpage-image", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,295",
                       "--wait", "500", "--click", "918,398", "--pick", "{root}/docs/user/images/0.5.0.3/korean_map.png", "--wait", "5000"], "data"),
    # The same image, Make as Tiles (TER-107): each tile the tileset's tile nearest in color; then Match Light and saturation.
    ("genpage-image-tiles", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,295",
                             "--wait", "500", "--click", "918,398", "--pick", "{root}/docs/user/images/0.5.0.3/korean_map.png", "--wait", "2000",
                             "--click", "1368,644", "--wait", "4000"], "data"),
    ("genpage-image-light", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,295",
                             "--wait", "500", "--click", "918,398", "--pick", "{root}/docs/user/images/0.5.0.3/korean_map.png", "--wait", "2000",
                             "--click", "1368,644", "--wait", "1500", "--click", "1368,676", "--wait", "4000"], "data"),
    # The same image as tiles, then Hue 120 typed (TER-107): other tiles than with Hue 0.
    ("genpage-image-hue", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,295",
                           "--wait", "500", "--click", "918,398", "--pick", "{root}/docs/user/images/0.5.0.3/korean_map.png", "--wait", "2000",
                           "--click", "1368,644", "--wait", "3000", "--wait", "300", "--click", "1095,708", "--key", "Ctrl+A", "--type", "120", "--key", "Enter",
                           "--wait", "3000", "--wait", "300"], "data"),
    # The same image, Read as Colors (TER-106), then Colors as Satellite (the third way).
    ("genpage-image-colors", ["--size", "1600x1000", "--newpage", "classic", "--click", "130,295",
                              "--wait", "500", "--click", "918,398", "--pick", "{root}/docs/user/images/0.5.0.3/korean_map.png", "--wait", "2000",
                              "--click", "1368,676", "--wait", "1500", "--click", "1270,708", "--wait", "4000"], "data"),
    # Random settings gives other settings and a new seed, and a preview of them.
    ("genpage-random", ["--size", "1600x1000", "--newpage", "generate", "--wait", "3000", "--click", "810,802", "--wait", "5000"], "data"),
    # A Cosmonarchy BW map's page with Noise: the generator's preview with the mod's data.
    ("cmbw-newpage-noise", ["--cmbwstart", "--newpage", "cosmonarchy", "--click", "130,261", "--wait", "3000", "--wait", "500"], "cmbw"),
    # The Data form of the Marine in a new project: Hit points typed (50, Enter), Shield enable clicked, Unit size picked
    # (Medium in the list picker), then three Undo steps.
    ("data-form-edits", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "620,245", "--type", "50",
                         "--key", "Enter", "--click", "554,271", "--click", "690,375", "--type", "Medium", "--key", "Enter",
                         "--key", "Ctrl+Z", "--key", "Ctrl+Z", "--key", "Ctrl+Z"], "data"),
    # File > Mod (docs/spec/game-mods.md): a new mod's Units tab, and an edit of Hit points that goes into the mod's file
    # with its undo step, then Ctrl+3 and Ctrl+B (nothing: a mod has no such workspace and no Build) and the export.
    ("mod-data", ["--gamemod", "{newdir}", "--data", "units:0"], "data"),
    ("mod-data-edit", ["--gamemod", "{newdir}", "--data", "units:0", "--click", "620,259", "--type", "50", "--key", "Enter",
                       "--key", "Ctrl+Z", "--key", "Ctrl+Y", "--key", "Ctrl+8", "--key", "Ctrl+B", "--exportmod", "{newdir}-export"], "data"),
    # A weapon's menu (right-click): Duplicate as new entry asks (Change files), extends the mod's files and adds weapon 131, whose
    # damage changes; then Undo of both (the extended files stay).
    ("mod-data-add", ["--gamemod", "{newdir}", "--data", "weapons:0", "--box", "0", "--click", "200,188:Menu4", "--click", "620,245", "--type", "77",
                      "--key", "Enter", "--key", "Ctrl+Z", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "data"),
    # Two mods ({newdir}-1 and {newdir}-2, a tab each): a value typed in the second one (no Enter), then Ctrl+Tab and Enter: it is in the second mod only.
    # The top bar of a mod in a small window: Start mod and Build program.
    ("mod-topbar", ["--gamemod", "{newdir}", "--workspace", "project", "--size", "1280x720"], "data"),
    # A mod's group of tabs with a theme: its + has a tab's picture, not a flat box on the theme's band.
    ("mod-group-themed", ["--gamemod", "{newdir}", "--theme", "swarm", "--size", "1280x720", "--pick", "{snapmap}", "--click", "58,78", "--wait", "500"], "data"),
    ("mod-page", ["--gamemod", "{newdir}", "--workspace", "project", "--click", "667,196", "--click", "95,271"], "data"),
    ("mod-page-edit", ["--gamemod", "{newdir}", "--workspace", "project", "--click", "667,196", "--click", "95,271", "--click", "361,196", "--click", "345,316", "--type", "300", "--key", "Enter", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "data"),
    # A map with a mod (tools/tests/data/light-mod: mtl's lighting and a unit's name): the map in its light, the unit palette and the View menu's switch.
    ("map-mod", ["--mapmod", "{root}/tools/tests/data/light-mod", "--mode", "units"], "map"),
    ("map-mod-nolight", ["--mapmod", "{root}/tools/tests/data/light-mod", "--mode", "units", "--command", "view.modLight"], "map"),
    # Edit mod lighting: a slider of each color, Change over time off, Undo ({lightmod}: a copy of the mod).
    ("map-mod-lightcard", ["--mapmod", "{lightmod}", "--mode", "units", "--size", "1300x800", "--script", "{script:lightcard}"], "map"),
    # The colors of the Mod page: a slider of Color at the start.
    # The settings of mtl by tab: the values, the upgrades, the auras, the tooltips.
    ("mod-set-general", ["--gamemod", "{setmod}", "--workspace", "project", "--size", "1300x1250", "--click", "361,196"], "data"),
    # Unit effects as sentences ({effectmod}): always, by level (a table), with conditions, one with a formula; the auras.
    ("mod-effects", EFFECTS, "data"),
    ("mod-effects-auras", EFFECTS + ["--click", "170,241"], "data"),
    # A condition more with the +, two steps of the wheel on the value (one undo step), a level's value and a new value of a level in the table, Undo.
    ("mod-effects-edit", EFFECTS + ["--click", "583,288:Pick22", "--wheel", "412,288,0,1", "--wheel", "412,288,0,1", "--wheel", "226,436,0,1", "--click", "601,436", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "data"),
    # The list of conditions, under "always". Its first one makes "while an upgrade is at level 1", with an upgrade that nothing uses.
    ("mod-effects-list", EFFECTS + ["--popclick", "547,288"], "data"),
    ("mod-effects-switch", EFFECTS + ["--click", "547,288:Pick0", "--key", "Enter"], "data"),
    # Add effect: the units, what changes, the value.
    ("mod-effects-add", EFFECTS + ["--click", "127,895:Pick1", "--key", "Enter", "--type", "3", "--key", "Enter"], "data"),
    # Duplicate in a card's menu: the copy has the same section name and is an effect of its own. Delete: the button of a card.
    ("mod-effects-copy", EFFECTS + ["--rclick", "760,384:1"], "data"),
    ("mod-effects-delete", EFFECTS + ["--move", "760,384", "--click", "831,384"], "data"),
    # A condition: the menu of its first chip, "or" in place of "and", and an order more in the list of a state.
    # On a mission's page: an effect of the mod goes to another upgrade of the mod, whose levels the mission then has too.
    ("mod-effects-mission", MISSET + ["--click", "615,201", "--click", "600,346", "--type", "Infantry Weapons", "--key", "Enter", "--wait", "500"], "data"),
    # A number below 0 for a Larva is "never". Change into: only units of the same size, and an upgrade level (SCR-344, SCR-349). An aura with values that do nothing.
    ("mod-effects-never", EFFECTS + ["--click", "520,336", "--type", "-5", "--key", "Enter"], "data"),
    ("mod-effects-change", CHANGE + ["--click", "443,288", "--type", "Change into", "--key", "Enter", "--type", "Raynor", "--key", "Enter",
                                     "--click", "467,438", "--type", "Change into", "--key", "Enter", "--type", "Schezar", "--key", "Enter", "--type", "Upgrade50", "--key", "Enter"], "data"),
    ("mod-effects-change-list", CHANGE + ["--popclick", "428,486"], "data"),
    ("mod-effects-change-start", CHANGE + ["--box", "1", "--popclick", "522,78"], "data"),
    ("mod-effects-change-aura", CHANGE + ["--click", "170,241"], "data"),
    ("mod-effects-mission-wrong", ["{wrongmod}" if x == "{setmod}" else x for x in MISSET] + ["--click", "615,201", "--click", "975,284", "--type", "Upgrade level", "--key", "Enter", "--type", "Infantry Armor", "--key", "Enter"], "data"),
    ("mod-effects-condition", EFFECTS + ["--click", "653,586:Pick1", "--rclick", "505,586"], "data"),
    ("mod-set-auras", ["--gamemod", "{setmod}", "--workspace", "project", "--size", "1300x900", "--click", "243,196", "--click", "170,241", "--click", "200,282"], "data"),
    # "Open iscript.txt": the Files page shows it, also the first time.
    ("mod-page-iscript", ["--gamemod", "{newdir}", "--workspace", "project", "--size", "1300x900", "--click", "667,196", "--click", "95,301", "--wait", "500", "--click", "140,340", "--wait", "1500"], "data"),
    ("mod-set-tooltips", ["--gamemod", "{setmod}", "--workspace", "project", "--size", "1300x900", "--click", "243,196", "--click", "244,241", "--click", "200,282"], "data"),
    ("mod-set-tooltip-text", ["--gamemod", "{setmod}", "--workspace", "project", "--size", "1300x900", "--click", "243,196", "--click", "244,241", "--click", "200,282", "--popclick", "450,383"], "data"),
    ("mod-page-colors", ["--gamemod", "{lightmod}", "--workspace", "project", "--size", "1300x1000", "--click", "361,196", "--wheel", "400,600,0,-20",
                         "--drag", "350,761-600,761"], "data"),
    # A mod's button sets: a new button in the first change of a classic mod (Change files), and in an extended one.
    # The fields that count something by a number: a unit's choices, names and units of measure (a new unit, thus the extended
    # file), a weapon's strings, an image's files, a sprite's circle and a portrait's file (DAT-29, DAT-33, DAT-34).
    ("mod-fields-unit", ["--gamemod", "{newdir}", "--data", "units:0", "--box", "0", "--size", "1500x2600", "--click", "200,188:Menu4", "--wheel", "1000,2000,0,-40",
                         "--click", "600,1149", "--type", "-13", "--key", "Enter", "--wait", "1000", "--wheel", "600,1149,0,-1", "--wheel", "640,1045,0,-1"], "data"),
    ("mod-fields-weapon", ["--gamemod", "{newdir}", "--data", "weapons:0"], "data"),
    ("mod-fields-image", ["--gamemod", "{newdir}", "--data", "images:239", "--size", "1500x1400", "--click", "803,245", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-fields-sprite", ["--gamemod", "{newdir}", "--data", "sprites:150"], "data"),
    ("mod-fields-portrait", ["--gamemod", "{newdir}", "--data", "portdata:0"], "data"),
    ("mod-buttons-extend", ["--gamemod", "{newdir}", "--data", "buttons:4", "--box", "0", "--click", "427,599", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "data"),
    ("mod-buttons", ["--gamemod", "{newdir}", "--data", "buttons:85"], "data"),
    # A mod's texts: a new string with a text of its own, and a unit with a new name (Rename, then its string).
    ("mod-strings", ["--gamemod", "{newdir}", "--data", "strings:3", "--box", "0", "--size", "1300x900", "--click", "200,245:Menu0", "--click", "500,360", "--key", "Ctrl+A", "--type", "Halt now"], "data"),
    ("mod-strings-esc", ["--gamemod", "{newdir}", "--data", "strings:687", "--box", "0", "--size", "1300x900", "--click", "500,430", "--key", "End", "--type", "X"], "data"),
    # The texts of a mod in one language ({langmod}: a copy of tools/tests/data/lang-mod): Korean; a Russian text typed in a mod with none, then All languages.
    ("mod-language", ["--gamemod", "{langmod}", "--data", "strings:1", "--box", "0", "--size", "1300x900", "--click", "776,213:Pick8"], "data"),
    # The texts of a mod in a stat_txt.xml ({xmlmod}: a copy of tools/tests/data/xml-mod), and a new text for the Marine there.
    ("mod-strings-xml", ["--gamemod", "{xmlmod}", "--data", "strings:1", "--box", "0", "--size", "1300x900", "--click", "500,360", "--key", "Ctrl+A", "--type", "Scout Marine", "--key", "Tab"], "data"),
    ("mod-language-list", ["--gamemod", "{langmod}", "--data", "strings:1", "--box", "0", "--size", "1300x900", "--popclick", "776,213"], "data"),
    ("mod-language-names", ["--gamemod", "{langmod}", "--data", "strings:1", "--box", "0", "--size", "1300x900", "--click", "776,213:Pick12", "--click", "95,116"], "data"),
    ("mod-language-edit", ["--gamemod", "{newdir}", "--data", "strings:1", "--box", "0", "--size", "1300x900", "--click", "776,213:Pick11", "--click", "500,360", "--key", "Ctrl+A", "--type", "\u041c\u043e\u0440\u043f\u0435\u0445",
                           "--click", "776,213:Pick0", "--click", "776,213:Pick11", "--click", "776,213:Pick0"], "data"),
    ("mod-rename", ["--gamemod", "{newdir}", "--data", "units:1", "--box", "0", "--size", "1300x900", "--click", "200,213:Menu4", "--click", "460,200", "--key", "Ctrl+A", "--type", "Big Ghost", "--key", "Tab", "--key", "Space"], "data"),
    # A mod's sounds: Add sound, its priority, Undo of both, and Redo of the first.
    ("mod-sound-add", ["--gamemod", "{newdir}", "--data", "sfxdata:5", "--size", "1500x900", "--pick", "{wav}", "--click", "1000,403", "--click", "602,305", "--type", "9", "--key", "Enter",
                       "--key", "Ctrl+Z", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "data"),
    # The sounds of one language: Korean gets its own priority, and All languages has the game's again.
    ("mod-sound-language", SOUNDKO, "data"),
    ("mod-sound-language-back", SOUNDKO + ["--click", "776,158:Pick0"], "data"),
    # A mod's graphics: the section in an image's form, in HD2; Export; and a new command icon for a button.
    ("mod-graphics", ["--gamemod", "{newdir}", "--data", "images:239", "--box", "0", "--size", "1400x1150", "--click", "623,701", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-graphics-export", ["--gamemod", "{newdir}", "--data", "images:541", "--box", "0", "--size", "1400x1150", "--wait", "1500", "--wait", "500", "--pick", "{newdir}", "--click", "477,1073", "--wait", "1500", "--wait", "500"], "data"),
    # A sprite sheet: its grid is found, it becomes an image with its own .grp file, and Undo takes that back. Dropped on the window: the wheel changes a number. As new icons. And the frames of a .grp file.
    ("mod-sheet", ["--gamemod", "{newdir}", "--data", "images:239", "--box", "0", "--size", "1400x1150", "--pick", "{sheetpng}", "--script", "{script:modsheet}"], "data"),
    ("mod-sheet-undo", ["--gamemod", "{newdir}", "--data", "images:239", "--box", "0", "--size", "1400x1150", "--pick", "{sheetpng}", "--script", "{script:modsheetundo}"], "data"),
    ("mod-sheet-drop", ["--gamemod", "{newdir}", "--data", "images:239", "--box", "0", "--size", "1400x1150", "--script", "{script:modsheetdrop}"], "data"),
    # A sprite sheet on a unit: the unit gets its own image, shadow, sprite and flingy, as one undo step.
    ("mod-unit-art", ["--gamemod", "{newdir}", "--data", "units:0", "--box", "0", "--size", "1400x1150", "--script", "{script:modunitart}"], "data"),
    ("mod-unit-art-undo", ["--gamemod", "{newdir}", "--data", "units:0", "--box", "0", "--size", "1400x1150", "--script", "{script:modunitartundo}"], "data"),
    # New unit from the Overview: its unit, its button at the Barracks in the order of the places (DAT-71), all of it back with one Undo, and one with a sprite sheet.
    ("dialog-mod-unit", ["--gamemod", "{newdir}", "--dialog", "modunit"], "data"),
    ("mod-unit-new", ["--gamemod", "{newdir}", "--size", "1600x1000", "--box", "0", "--script", "{script:modunitnew}", "--click", "1416,203", "--wait", "500"], "data"),
    ("mod-unit-new-undo", ["--gamemod", "{newdir}", "--size", "1600x1000", "--box", "0", "--script", "{script:modunitnew}", "--key", "Ctrl+Z", "--wait", "500"], "data"),
    ("mod-unit-new-art", ["--gamemod", "{newdir}", "--size", "1600x1000", "--box", "0", "--script", "{script:modunitartnew}"], "data"),
    ("mod-overview-maps", ["--gamemod", "{newdir}", "--size", "1600x1000", "--wait", "1500", "--click", "175,401"], "data"),
    ("mod-sheet-icons", ["--gamemod", "{newdir}", "--data", "icons:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--pick", "{sheetpng}", "--click", "435,404", "--wait", "100", "--key", "Enter", "--wait", "800"], "data"),
    ("mod-sheet-file", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "terran marine.grp", "--click", "250,188", "--wait", "800", "--pick", "{newdir}/marine sheet.png", "--click", "870,188", "--wait", "500"], "data"),
    ("mod-icons", ["--gamemod", "{newdir}", "--data", "icons:0", "--box", "0", "--size", "1900x1150", "--wait", "500", "--pick", "{dotpng}", "--click", "550,205", "--wait", "800"], "data"),
    # A mod's wireframes: the tab, a unit's in its form, one from a picture dropped on the window, a new one, Reset, and a picture that cannot be one.
    # The grid's menu (Replace takes the picture), and the frame of the graphics: typed, then the keys and the wheel.
    ("mod-icons-menu", ["--gamemod", "{newdir}", "--data", "icons:0", "--box", "0", "--size", "1900x1150", "--wait", "500", "--pick", "{dotpng}", "--click", "456,400:Menu0", "--wait", "800"], "data"),
    ("mod-graphics-frame", ["--gamemod", "{newdir}", "--data", "images:275", "--box", "0", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "840,779", "--type", "2", "--key", "Enter", "--key", "Right", "--key", "Right", "--wheel", "700,779,0,-1"], "data"),
    ("mod-wireframes", ["--gamemod", "{newdir}", "--data", "wireframes:0", "--box", "0", "--size", "1900x1150", "--wait", "2500", "--wait", "1500", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-wireframes-drop", ["--gamemod", "{newdir}", "--data", "wireframes:65", "--box", "0", "--size", "1900x1150", "--drop", "{wirepng}", "--wait", "2500", "--wait", "2500", "--wait", "2500", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-wireframes-new", ["--gamemod", "{newdir}", "--data", "wireframes:7", "--box", "0", "--size", "1900x1150", "--wait", "2500", "--pick", "{wirepng}", "--click", "742,214", "--wait", "1500", "--click", "590,450", "--wait", "2500", "--wait", "2500", "--wait", "1500", "--click", "826,240", "--wait", "2500", "--wait", "500"], "data"),
    ("mod-wireframes-reset", ["--gamemod", "{newdir}", "--data", "wireframes:65", "--box", "0", "--size", "1900x1150", "--drop", "{wirepng}", "--wait", "2500", "--wait", "2500", "--wait", "2500", "--click", "602,178", "--wait", "2500", "--wait", "2500", "--wait", "2500", "--wait", "500"], "data"),
    ("mod-wireframes-wrong", ["--gamemod", "{newdir}", "--data", "wireframes:65", "--box", "0", "--size", "1900x1150", "--drop", "{dotpng}", "--wait", "2500", "--wait", "1500", "--wait", "1500"], "data"),
    ("mod-wireframes-unit", ["--gamemod", "{newdir}", "--data", "units:65:9999", "--box", "0", "--size", "1900x1150", "--wait", "2500", "--wait", "1500", "--click", "541,865", "--wait", "1500", "--wait", "500"], "data"),
    # A mod's cursors, resource icons and player colors: the tabs, a picture for one frame and for all, Undo, Reset, and a color.
    ("mod-interface", ["--gamemod", "{newdir}", "--data", "interface:3", "--box", "0", "--size", "1900x1150", "--wait", "800"], "data"),
    ("mod-interface-drop", ["--gamemod", "{newdir}", "--data", "interface:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--drop", "{wirepng}", "--wait", "500"], "data"),
    ("mod-interface-all", ["--gamemod", "{newdir}", "--data", "interface:3", "--box", "0", "--size", "1900x1150", "--wait", "800", "--pick", "{wirepng}", "--click", "694,248", "--wait", "500"], "data"),
    ("mod-interface-undo", ["--gamemod", "{newdir}", "--data", "interface:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--drop", "{wirepng}", "--wait", "500", "--key", "Ctrl+Z", "--wait", "500"], "data"),
    ("mod-interface-reset", ["--gamemod", "{newdir}", "--data", "interface:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--drop", "{wirepng}", "--wait", "500", "--click", "566,178", "--wait", "500"], "data"),
    ("mod-interface-icon", ["--gamemod", "{newdir}", "--data", "interface:19", "--box", "0", "--size", "1900x1150", "--wait", "800", "--drop", "{wirepng}", "--wait", "500"], "data"),
    ("mod-colors", ["--gamemod", "{newdir}", "--data", "colors:0", "--box", "0", "--size", "1900x1150", "--wait", "800"], "data"),
    ("mod-colors-pick", ["--gamemod", "{newdir}", "--data", "colors:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--popclick", "665,213"], "data"),
    ("mod-colors-set", ["--gamemod", "{newdir}", "--data", "colors:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--click", "665,213:Pick100", "--click", "665,239:Pick60"], "data"),
    ("mod-colors-undo", ["--gamemod", "{newdir}", "--data", "colors:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--click", "665,213:Pick100", "--click", "665,239:Pick60", "--key", "Ctrl+Z"], "data"),
    ("mod-colors-reset", ["--gamemod", "{newdir}", "--data", "colors:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--click", "665,213:Pick100", "--click", "572,178"], "data"),
    ("mod-colors-reset-all", ["--gamemod", "{newdir}", "--data", "colors:0", "--box", "0", "--size", "1900x1150", "--wait", "800", "--click", "665,213:Pick100", "--click", "200,213",
                              "--click", "665,239:Pick60", "--click", "200,187:Ctrl", "--click", "200,239:Ctrl", "--click", "200,239:Menu0", "--wait", "500"], "data"),
    ("mod-interface-next", ["--gamemod", "{newdir}", "--data", "interface:29", "--box", "0", "--size", "1900x1150", "--wait", "800", "--click", "200,265", "--wait", "500"], "data"),
    ("mod-icon-new", ["--gamemod", "{newdir}", "--data", "buttons:85", "--box", "0", "--size", "1400x1150", "--pick", "{dotpng}", "--click", "979,587:Pick1"], "data"),
    # A mod's animation scripts: the menu beside Iscript ID, its Edit script, and a script of the image's own.
    ("mod-script", ["--gamemod", "{newdir}", "--data", "images:239:650:code", "--box", "0", "--size", "1400x1150", "--popclick", "1088,601"], "data"),
    ("mod-script-edit", ["--gamemod", "{newdir}", "--data", "images:239:650:code", "--box", "0", "--size", "1400x1150", "--click", "1088,601", "--key", "Ctrl+Home", "--type", "# Mine", "--key", "Enter", "--click", "745,848"], "data"),
    ("mod-script-copy", ["--gamemod", "{newdir}", "--data", "images:239:0:code", "--box", "0", "--size", "1400x1150", "--click", "791,447:Pick0"], "data"),
    # The IScript tab: a value that is typed, a frame for the selected step, a wait dragged in the timeline (then Undo), a step that moves, a new step,
    # a removed step, and an animation that the script did not have.
    # The script's text at the right: typed and compiled (Ctrl+Enter); one with an error stays, and is not lost by a click on another script.
    ("mod-scripts-text", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1850,500", "--key", "Ctrl+Home", "--type", "# Mine", "--key", "Enter", "--key", "Ctrl+Enter"], "data"),
    ("mod-scripts-error", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1850,500", "--key", "Ctrl+End", "--type", "nothing 5", "--key", "Enter", "--click", "200,1064", "--wait", "500", "--click", "200,1090", "--wait", "500"], "data"),
    ("mod-scripts-opcode", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "470,406", "--type", "imgulnext", "--key", "Enter"], "data"),
    # The choices of a mission, as cards with blocks (SCR-258 to SCR-261): shown, made for a mission that has none, a value turned by the wheel and a
    # choice copied, blocks dragged and pasted in another choice with an undo, the list of actions, and the place of a unit on the map.
    ("mod-choices", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--wait", "500"], "data"),
    ("mod-choices-add", STORY + ["--click", "250,211", "--click", "645,157", "--click", "700,202", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-choices-edit", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--wheel", "795,446,0,-1", "--wheel", "915,446,0,-1", "--key", "Ctrl+Z", "--click", "1000,256", "--key", "Ctrl+D", "--wait", "500"], "data"),
    ("mod-choices-drag", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--drag", "1000,348-1000,640", "--wait", "500"], "data"),
    ("mod-choices-card", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--drag", "900,587-900,240", "--wait", "500"], "data"),
    ("mod-choices-paste", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--click", "1000,300", "--click", "1000,397:Shift", "--key", "Ctrl+C", "--click", "1000,587", "--key", "Ctrl+V", "--key", "Ctrl+Z", "--key", "Ctrl+Y",
                                "--click", "1000,300", "--key", "Del", "--wait", "500"], "data"),
    ("mod-choices-list", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--popclick", "600,540"], "data"),
    ("mod-choices-place", LISTMOD + ["--click", "250,342", "--click", "645,157"] + ["--click", "531,157", "--wait", "1500", "--wait", "500", "--click", "645,157", "--move", "1000,348", "--popclick", "1297,348"], "data"),
    # What the players can use in a mission: the page of its map (SCR-262).
    ("mod-campaign-mapdata", LISTMOD + ["--click", "250,342", "--click", "531,157", "--click", "911,197"] + LONG, "data"),
    # Cinematics (SCR-283, SCR-284): the menu of a campaign's +, the list of the videos, one added after a mission, another video by the wheel and by
    # the list, and the one that was there removed. The menu of a campaign's name, and the screen with the names of the campaigns (SCR-296).
    ("mod-campaign-add-menu", LISTMOD + ["--popclick", "456,159"], "data"),
    ("mod-campaign-films", LISTMOD + ["--popclick", "456,159:Pick1"], "data"),
    ("mod-campaign-film", LISTMOD + ["--click", "250,342:Menu=Add cinematic\u2026", "--type", "fenix", "--key", "Enter"] + LONG, "data"),
    ("mod-campaign-film-wheel", LISTMOD + ["--click", "250,342:Menu=Add cinematic\u2026", "--type", "fenix", "--key", "Enter"] + LONG + ["--wheel", "700,164,0,-1", "--wait", "1500", "--wait", "500", "--wheel", "700,164,0,-1"] + LONG, "data"),
    ("mod-campaign-film-pick", LISTMOD + ["--click", "250,316", "--click", "700,164:Pick0"] + LONG, "data"),
    ("mod-campaign-film-remove", LISTMOD + ["--click", "250,316", "--click", "183,1080"] + LONG, "data"),
    ("mod-campaign-name-menu", LISTMOD + ["--rclick", "250,159"], "data"),
    ("mod-campaign-name-screen", LISTMOD + ["--click", "250,159:Menu=Edit menu screen"] + LONG, "data"),
    # Brood War maps in a StarCraft campaign (SCR-288, SCR-289): one that can be converted, then converted, and one with Brood War content.
    ("mod-campaign-fit", FITMOD + ["--click", "250,186", "--click", "531,157"] + LONG, "data"),
    ("mod-campaign-convert", FITMOD + ["--click", "250,186", "--click", "531,157"] + LONG + ["--click", "793,240"] + LONG, "data"),
    ("mod-campaign-content", FITMOD + ["--click", "250,211", "--click", "531,157"] + LONG, "data"),
    # The mod's own mission list: a mission moved down, dragged, removed and put back, added; a list for a mod that has none (SCR-98, SCR-253 to SCR-256).
    ("mod-campaign-list", LISTMOD + ["--click", "250,342", "--click", "119,1080", "--wait", "1500", "--wait", "500", "--click", "1672,127", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-campaign-drag", LISTMOD + ["--drag", "250,368-250,310", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-campaign-remove", LISTMOD + ["--click", "250,342", "--click", "183,1080", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-campaign-again", LISTMOD + ["--click", "250,342", "--click", "183,1080", "--wait", "1500", "--wait", "500", "--click", "87,1080", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-campaign-add", LISTMOD + ["--click", "456,159:Pick0", "--type", "MY FIRST MISSION", "--key", "Enter"] + LONG + ["--click", "531,157"] + LONG, "data"),
    # A mod with the game's own list: the mission after the 64th, which makes the mod's data extended first (SCR-254).
    ("mod-campaign-more", STORY + ["--click", "456,159:Pick0", "--box", "0", "--type", "MY FIRST MISSION", "--key", "Enter"] + LONG + LONG, "data"),
    # The changes that a mission shows (SCR-263 to SCR-267): a marine and a hydralisk with other values; of Wasteland, of the campaign Terran, the row
    # that opens the field, Back to the mission, and the missions in the References of the marine.
    ("mod-mission-settings", MISSET, "data"),
    ("mod-mission-settings-own", MISOWN, "data"),
    # The mod's supply by a step of the wheel, a switch of the mod off, Undo, Redo.
    ("mod-mission-settings-edit", MISSET + ["--wheel", "762,278,0,1", "--click", "742,821", "--key", "Ctrl+Z", "--key", "Ctrl+Y", "--wait", "500"], "data"),
    # The Reset of a value, and Undo of it as the first step.
    ("mod-mission-settings-reset", MISOWN + ["--move", "900,310", "--click", "1250,310", "--wait", "500", "--move", "900,406"], "data"),
    ("mod-mission-settings-gone", MISSET + ["--wheel", "762,278,0,1", "--move", "900,278", "--click", "1250,278", "--wait", "500"], "data"),
    # Three steps of the wheel on a sound of the mod: one row changes, and stays where it is.
    ("mod-mission-settings-sound-edit", MISOWN + ["--click", "818,201", "--wheel", "816,282,0,1", "--wheel", "816,282,0,1", "--wheel", "816,282,0,1", "--wait", "500"], "data"),
    ("mod-mission-settings-deaths", MISOWN + ["--wheel", "1100,600,0,-20", "--wait", "500"], "data"),
    ("mod-mission-settings-light", MISSET + ["--wheel", "1100,600,0,-20", "--wheel", "786,897,0,4", "--wait", "500"], "data"),
    ("mod-mission-settings-upgrades", MISOWN + ["--click", "615,201", "--wait", "500"], "data"),
    ("mod-mission-settings-upgrade-edit", MISSET + ["--click", "615,201", "--wheel", "814,250,0,1", "--wait", "500"], "data"),
    ("mod-mission-settings-auras", MISOWN + ["--click", "685,201", "--wait", "500"], "data"),
    # The mod's aura on a mission's page: the wheel and the right button on its values change nothing.
    ("mod-effects-mission-aura", MISOWN + ["--click", "685,201", "--wheel", "1035,341,0,1", "--rclick", "1035,341:1", "--wait", "300"], "data"),
    # An effect goes to an upgrade of the mod and on to another one: the mod's levels of the first one do not stay in the mission.
    ("mod-effects-mission-back", MISSET + ["--click", "615,201", "--click", "600,346", "--type", "Infantry Weapons", "--key", "Enter", "--wait", "500",
                                           "--click", "600,418", "--type", "Infantry Armor", "--key", "Enter", "--wait", "500"], "data"),
    ("mod-mission-settings-aura-mod", MISOWN + ["--click", "685,201", "--click", "600,281", "--wait", "500"], "data"),
    ("mod-mission-settings-tooltips", MISSET + ["--click", "749,201", "--click", "600,281", "--wait", "500"], "data"),
    # A tooltip of the mod gets a value of the mission's: it stays open, as the mission's.
    ("mod-mission-settings-tooltip-edit", MISSET + ["--click", "749,201", "--click", "600,281", "--wheel", "915,411,0,1", "--wait", "500"], "data"),
    ("mod-mission-settings-tooltip-steps", MISSET + ["--click", "749,201", "--click", "600,247", "--click", "600,247", "--click", "600,281", "--wheel", "919,411,0,1", "--wheel", "919,411,0,1", "--wait", "500"], "data"),
    ("mod-mission-settings-setting", ["{missionmod}" if x == "{newdir}" else x for x in STORY] + ["--box", "0", "--click", "250,211", "--click", "788,157"] + LONG + ["--click", "700,436"] + LONG, "data"),  # (a row of Changes goes to its setting)
    ("mod-mission-settings-sounds", MISOWN + ["--click", "818,201", "--wait", "500"], "data"),
    ("mod-mission-settings-messages", MISSET + ["--click", "893,201", "--wait", "500"], "data"),
    ("mod-mission-settings-changes", MISOWN + ["--click", "788,157"] + LONG, "data"),
    ("mod-mission-settings-campaign", MISOWN + ["--click", "250,159"] + LONG, "data"),
    ("mod-mission-settings-off", STORY + ["--click", "250,211", "--click", "717,157", "--wait", "500"], "data"),
    ("mod-mission-settings-on", STORY + ["--box", "0", "--click", "250,211", "--click", "717,157", "--wait", "500", "--wheel", "780,314,0,1"] + LONG, "data"),
    ("mod-mission-settings-broken", ["{brokenmod}" if x == "{setmod}" else x for x in MISSET], "data"),
    ("mod-lens", LENS + ["--click", "250,211", "--click", "788,157"] + LONG, "data"),
    ("mod-lens-campaign", LENS + ["--click", "250,159"] + LONG, "data"),
    ("mod-lens-data", LENS + ["--click", "250,211", "--click", "788,157"] + LONG + ["--click", "900,254"] + LONG, "data"),
    ("mod-lens-back", LENS + ["--click", "250,211", "--click", "788,157"] + LONG + ["--click", "900,254", "--wait", "500", "--click", "1545,114"] + LONG, "data"),
    # With 205 entries before it (the history keeps 200): from the row to another entry, Back to the marine, and once more to the mission.
    ("mod-lens-back-full", LENSFULL + ["--click", "1545,114", "--wait", "500"], "data"),
    ("mod-lens-back-full-twice", LENSFULL + ["--click", "1545,114", "--wait", "500", "--click", "1545,114"] + LONG, "data"),
    ("mod-lens-mission", LENS + ["--click", "31,250"] + LONG + ["--click", "1420,381"] + LONG, "data"),
    # The page as the first one that shows (no --data before it): a changed text, the files for other languages, and the text of one language.
    ("mod-lens-first", LANGMOD + ["--click", "250,211", "--click", "788,157"] + LONG, "data"),
    ("mod-lens-other-languages", LANGMOD + ["--click", "250,159"] + LONG, "data"),
    # A cursor and the settings of a mod in Changes, and a value of the extended format; a click on it.
    ("mod-lens-pictures", LENSPICS, "data"),
    ("mod-lens-mission-effects", LENSPICS + ["--click", "250,211", "--click", "788,157"] + LONG, "data"),
    ("mod-lens-settings", LENSPICS + ["--click", "900,424"] + LONG, "data"),
    ("mod-lens-screens", LENSSCREEN, "data"),
    ("mod-lens-screens-open", LENSSCREEN + ["--click", "900,238"] + LONG, "data"),
    ("mod-lens-extended", LENSEXT, "data"),
    ("mod-lens-extended-open", LENSEXT + ["--click", "900,263"] + LONG, "data"),
    ("mod-lens-language", LANGMOD + ["--click", "250,211", "--click", "1604,160:Pick8"] + LONG + ["--click", "788,157"] + LONG, "data"),
    # A mod with a list of 3 missions: a civilian that none of them uses, and the list's file; the file in Files, and Back.
    ("mod-lens-unused", ["--gamemod", "{listmod}", "--data", "units:15", "--box", "0", "--click", "620,259", "--type", "77", "--key", "Enter", "--click", "31,191"] + LONG + ["--click", "250,159"] + LONG, "data"),
    ("mod-lens-file", ["--gamemod", "{listmod}", "--data", "units:15", "--box", "0", "--click", "620,259", "--type", "77", "--key", "Enter", "--click", "31,191"] + LONG + ["--click", "250,159"] + LONG +
     ["--click", "900,356"] + LONG, "data"),
    ("mod-lens-file-back", ["--gamemod", "{listmod}", "--data", "units:15", "--box", "0", "--click", "620,259", "--type", "77", "--key", "Enter", "--click", "31,191"] + LONG + ["--click", "250,159"] + LONG +
     ["--click", "900,356"] + LONG + ["--click", "89,159"] + LONG, "data"),
    # The saved values of a campaign (SCR-320): none, two that are added with a number at start and another kind, Undo, and the names of the missions that use one.
    ("mod-values", VALUESTAB, "data"),
    ("mod-values-add", VALUES + ["--wait", "500"], "data"),
    ("mod-values-edit", VALUES + VALUESON + ["--key", "Ctrl+Z", "--key", "Ctrl+Y"], "data"),
    # A key that a value had is never the key of another one (SCR-322).
    ("mod-values-undo", VALUES + ["--key", "Ctrl+Z", "--click", "243,276", "--type", "Gold", "--key", "Enter", "--key", "Ctrl+Z", "--key", "Ctrl+Z", "--key", "Ctrl+Y", "--wait", "500"], "data"),
    ("mod-values-delete", VALUES + ["--key", "Del", "--wait", "500"], "data"),
    # A mission's map of the mod: the rows that set and ask for a value are in the add lists, and their sentences have chips.
    # ("-": the first value of what was added opens (TRG-245), and nothing is picked)
    ("mod-values-map", VALUESGO + ["--click", "250,211", "--click", "531,157", "--click", "721,200"] + LONG + ["--click", "31,250", "--listpick", "Marines rescued", "--listpick", "-", "--click", "550,342", "--listpick", "Add to Marines rescued", "--listpick", "-", "--click", "550,526",
                                                 "--listpick", "Set Easy mode", "--listpick", "-", "--click", "550,575", "--listpick", "exactly", "--click", "560,348", "--wheel", "462,531,0,2"] + LONG, "data"),
    # The amounts: the four actions, the wheel makes the minerals of the last one gas, and Undo and Redo read the rows from the map's chains again.
    ("mod-values-amounts", VALUESGO + ["--click", "250,211", "--click", "531,157", "--click", "721,200"] + LONG + ["--click", "31,250", "--click", "550,477", "--listpick", "Set Marines rescued to resources", "--listpick", "-", "--click", "550,526", "--listpick", "Create Marines rescued units", "--listpick", "-",
                                                 "--click", "550,575", "--listpick", "Set Marines rescued to unit count", "--listpick", "-", "--click", "550,624", "--listpick", "Add Marines rescued to resources", "--listpick", "-",
                                                     "--wheel", "625,629,0,-1", "--key", "Ctrl+Z", "--key", "Ctrl+Y"] + LONG, "data"),
    ("mod-values-choice", VALUESGO + ["--click", "250,211", "--click", "645,157", "--click", "700,202"] + LONG + ["--popclick", "600,343"], "data"),
    ("mod-values-choice-set", VALUESGO + ["--click", "250,211", "--click", "645,157", "--click", "700,202"] + LONG + ["--click", "600,343:Pick6", "--wait", "500"], "data"),
    ("mod-values-used", VALUESGO + ["--click", "250,211", "--click", "645,157", "--click", "700,202"] + LONG + ["--click", "600,343:Pick6", "--wait", "500", "--click", "31,133"] + LONG +
     ["--click", "483,271", "--key", "Del", "--wait", "500"], "data"),
    # The missions of a saved value in the References sidebar, and the settings that ask for it (SCR-365).
    ("mod-values-refs", VALUESGO + ["--click", "250,211", "--click", "645,157", "--click", "700,202"] + LONG + ["--click", "600,343:Pick6", "--wait", "500", "--click", "31,133"] + LONG + ["--click", "560,271"] + LONG, "data"),
    ("mod-values-refs-open", VALUESGO + ["--click", "250,211", "--click", "645,157", "--click", "700,202"] + LONG + ["--click", "600,343:Pick6", "--wait", "500", "--click", "531,157", "--click", "31,133"] + LONG + ["--click", "560,271"] + LONG + ["--click", "1700,297"] + LONG, "data"),
    ("mod-values-refs-effects", VALMIS + ["--click", "31,133", "--click", "483,196"] + LONG + ["--click", "560,271"] + LONG, "data"),
    # Unit effects and auras that ask for a saved value (SCR-334 to SCR-339).
    ("mod-values-effects", VALEFF, "data"),
    ("mod-values-aura", VALEFF + ["--click", "170,241"], "data"),
    # Off with the wheel, "and" in place of "or", another comparison and number; the text that somebody wrote stays, also with one more condition.
    ("mod-values-effects-edit", VALEFF + ["--wheel", "558,288,0,-1", "--wheel", "518,336,0,1", "--wheel", "675,336,0,-1", "--wheel", "715,336,0,1", "--wheel", "715,336,0,1", "--click", "697,384", "--type", "Easy mode", "--key", "Enter"], "data"),
    # A value beside other conditions, another value in its place, and "or" between them.
    ("mod-values-effects-add", VALEFF + ["--click", "583,288", "--type", "Marines rescued", "--key", "Enter", "--wheel", "597,288,0,-1", "--click", "492,288", "--type", "Burrowed", "--key", "Enter"], "data"),
    ("mod-values-effects-list", VALEFF + ["--popclick", "583,288"], "data"),
    ("mod-values-aura-add", VALEFF + ["--click", "170,241", "--click", "167,312", "--type", "Marines rescued", "--key", "Enter"], "data"),
    # The settings of one mission with the game's own map: the mod gets the map, with the start of the script.
    ("mod-values-effects-mission", VALMIS + ["--click", "615,201", "--wheel", "974,250,0,-1", "--wait", "500"], "data"),
    ("mod-values-effects-used", VALMIS + ["--click", "31,133", "--click", "483,196"] + LONG + ["--click", "483,271", "--move", "816,271", "--popclick", "816,271"], "data"),
    ("mod-campaign-own", STORY + ["--click", "250,211", "--click", "151,1080"] + LONG + LONG, "data"),
    # The language of the stories and maps (SCR-243, SCR-247): the list, a Korean page of a mod that has an English story, then All languages.
    ("mod-campaign-language", INTRO + ["--click", "250,211", "--popclick", "1604,160"], "data"),
    ("mod-campaign-language-edit", INTRO + ["--click", "250,211"] + LONG + ["--click", "1500,700", "--key", "Ctrl+A", "--type", "Mine", "--click", "1604,160:Pick8"] + LONG +
     ["--click", "1500,700", "--key", "Ctrl+A", "--type", "\ub0b4 \uac83", "--click", "700,1000"] + LONG + ["--click", "1604,160:Pick0"] + LONG, "data"),
    ("mod-campaign-menu", LISTMOD + ["--rclick", "250,342"], "data"),
    # New mod on the New page: a map, the location, then Create: the Mod page with that map.
    ("mod-new", ["--pick", "{maps}/(2)Bottleneck.scm", "--pick", "{newdir}", "--newpage", "mod", "--click", "368,300", "--click", "1493,264", "--click", "1444,922", "--wait", "500"], "data"),
    ("mod-scripts", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "478,593", "--type", "7", "--key", "Enter", "--click", "540,691", "--type", "9", "--key", "Enter"], "data"),
    ("mod-scripts-wheel", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--wheel", "555,495,0,-1", "--wheel", "478,642,0,1", "--wheel", "478,642,0,1:Shift", "--move", "640,642"], "data"),
    ("mod-scripts-menu", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "700,544:Menu6", "--click", "700,593:Menu-1"], "data"),
    ("mod-scripts-keys", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "700,544", "--key", "Ctrl+X", "--key", "Alt+Down", "--key", "Ctrl+V", "--key", "Ctrl+D", "--key", "Del"], "data"),
    ("mod-scripts-units", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,274", "--move", "640,591"], "data"),
    ("mod-scripts-open", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "700,495"] + ["--key", "Down"] * 17 + ["--move", "640,1042", "--click", "968,1042"], "data"),
    ("mod-scripts-label", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "700,357", "--popclick", "470,406"], "data"),
    ("mod-scripts-frame", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "700,544", "--click", "1093,720"], "data"),
    ("mod-scripts-wait", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--drag", "1121,610-1193,610"], "data"),
    ("mod-scripts-undo", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--drag", "1121,610-1193,610", "--key", "Ctrl+Z"], "data"),
    ("mod-scripts-move", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--drag", "700,544-700,660"], "data"),
    ("mod-scripts-add", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "470,406", "--type", "x offset", "--key", "Enter"], "data"),
    ("mod-scripts-remove", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--move", "700,544", "--click", "1016,544"], "data"),
    # The commands of the plugin aice as steps (SCR-310 to SCR-319; {aicemod}: a copy of tools/tests/data/aice-mod).
    ("mod-scripts-plugin", AICE + ["--click", "740,239:Pick2"], "data"),
    # More scripts than one iscript.bin has room for, and one with a problem.
    ("mod-scripts-large", ["{bigaicemod}" if x == "{aicemod}" else x for x in AICE] + ["--click", "740,239:Pick3"], "data"),
    ("mod-scripts-plugin-walk", AICE + ["--click", "740,239:Pick3"], "data"),
    # A number typed, then the next one with Tab; the wheel over a comparison and a number; an entry, a position and an owner from their lists.
    ("mod-scripts-plugin-values", AICE + ["--click", "740,239:Pick2", "--click", "772,957", "--type", "3", "--key", "Tab", "--wait", "200", "--type", "-16", "--key", "Enter", "--wheel", "518,432,0,1", "--wheel", "598,908,0,1",
                                  "--click", "544,1028:Pick0", "--click", "656,1028:Pick2", "--click", "540,623:Pick7", "--move", "700,432"], "data"),
    # A formula in its box, and one that aice does not read: nothing changes.
    ("mod-scripts-plugin-formula", AICE + ["--click", "740,239:Pick2", "--click", "555,432", "--type", "kills + 1", "--key", "Enter", "--click", "598,908", "--type", "kils", "--key", "Enter", "--key", "Esc"], "data"),
    ("mod-scripts-plugin-box", AICE + ["--click", "740,239:Pick2", "--move", "565,1050", "--popclick", "565,1050"], "data"),
    # Conditions: one more, the join, and one less.
    ("mod-scripts-plugin-if", AICE + ["--click", "740,239:Pick2", "--move", "700,432", "--click", "944,432", "--type", "Burrowed", "--key", "Enter", "--click", "455,454:Pick1", "--move", "800,454", "--click", "1018,454"], "data"),
    # New steps from the list; an if asks where it goes. Undo.
    ("mod-scripts-plugin-add", AICE + ["--click", "740,239:Pick3", "--click", "900,383", "--click", "470,966", "--type", "create unit", "--key", "Enter", "--type", "marine", "--key", "Enter",
                               "--click", "470,1015", "--type", "change value", "--key", "Enter", "--type", "stim", "--key", "Enter"], "data"),
    # Add takes the formula along, and another unit changes both places; the wheel back gives the formula as it was.
    ("mod-scripts-plugin-sum", AICE + ["--click", "740,239:Pick3", "--wheel", "750,776,0,-1", "--click", "670,776", "--type", "Ghost", "--key", "Enter"], "data"),
    ("mod-scripts-plugin-sum-back", AICE + ["--click", "740,239:Pick3", "--wheel", "750,776,0,-1", "--wheel", "750,776,0,1"], "data"),
    # Formulas from a number in points, and one with >>; the first condition goes; a unit variable of the target.
    ("mod-scripts-plugin-points", AICE + ["--click", "740,239:Pick2", "--click", "598,454", "--type", "40 + 5", "--key", "Enter", "--click", "575,383", "--type", "kills>>1", "--key", "Enter"], "data"),
    ("mod-scripts-plugin-first", AICE + ["--click", "740,239:Pick2", "--move", "700,432", "--click", "920,432"], "data"),
    ("mod-scripts-plugin-healer", AICE + ["--click", "740,239:Pick3", "--click", "507,825", "--type", "Target \u00b7 healer", "--key", "Enter"], "data"),
    ("mod-scripts-plugin-undo", AICE + ["--click", "740,239:Pick2", "--click", "555,432", "--type", "5", "--key", "Enter", "--key", "Ctrl+Z"], "data"),
    ("mod-scripts-plugin-variables", AICE + ["--click", "740,239:Pick2", "--popclick", "504,383"], "data"),
    # Several steps: marked and copied as one; a label goes to its steps.
    ("mod-scripts-plugin-several", AICE + ["--click", "740,239:Pick2", "--click", "700,383", "--key", "Shift+Down", "--key", "Ctrl+D"], "data"),
    ("mod-scripts-plugin-jump", AICE + ["--click", "740,239:Pick2", "--click", "689,454"], "data"),
    # With no plugin: a step that needs it turns it on (--box 0: yes).
    ("mod-scripts-plugin-on", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "1500,246", "--click", "470,406", "--type", "hide unit", "--key", "Enter", "--type", "own", "--key", "Enter"], "data"),
    ("mod-scripts-plugin-off", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "1", "--size", "2040x1150", "--click", "1500,246", "--click", "470,406", "--type", "hide unit", "--key", "Enter"], "data"),
    ("mod-scripts-anim", ["--gamemod", "{newdir}", "--data", "iscript:78", "--box", "0", "--size", "2040x1150", "--click", "740,239:Pick12"], "data"),
    # The overlay positions of an image: a point dragged, a number typed, a point that comes on (then one Undo); all frames, then Reset.
    ("mod-overlays", ["--gamemod", "{newdir}", "--data", "images:275:700", "--box", "0", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--drag", "446,861-480,880",
                      "--click", "745,846", "--key", "Ctrl+A", "--type", "30", "--key", "Tab", "--key", "Ctrl+A", "--type", "-5", "--key", "Enter", "--click", "881,898", "--key", "Ctrl+Z"], "data"),
    ("mod-overlays-all", ["--gamemod", "{newdir}", "--data", "images:275:700", "--box", "0", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "624,763",
                          "--drag", "446,861-480,880", "--drag", "625,737-800,737"], "data"),
    # The Files page of a mod: a file found and shown; one extracted and put in the place of another; Reset, then Previous version; a file of
    # another kind (refused); a PNG for a .dds.
    # Folders open in the list, Back goes to the file before, the menu of a file, a text changed, and a video.
    # The Screens page (SCR-220 to SCR-229): the main menu, "Collections" selected at 640,763, the padlock at 815,350.
    ("mod-screens", SCREENS_PAGE + ["--click", "640,763"], "data"),
    ("mod-screens-language", ["--gamemod", "{langmod}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--click", "1370,124:Pick8"] + ["--wait", "1000"] * 2 + ["--click", "780,404", "--wait", "300"], "data"),
    # The Korean layout: reset, and back with Undo; the one for all languages stays as it was.
    ("mod-screens-language-undo", ["--gamemod", "{langmod}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--click", "120,212"] + ["--wait", "1000"] * 2 + ["--click", "1370,124:Pick8"] + ["--wait", "1000"] * 2 +
                                  ["--click", "1700,156", "--click", "1225,124", "--wait", "1000", "--key", "Ctrl+Z", "--wait", "1000", "--key", "Ctrl+Y", "--wait", "1000", "--key", "Ctrl+Z", "--wait", "1000", "--click", "1370,124:Pick0"] +
                                  ["--wait", "1000"] * 2, "data"),
    ("mod-screens-language-edit", SCREENS_PAGE + ["--click", "1370,124:Pick12"] + ["--wait", "1000"] * 2 + ["--click", "640,763", "--click", "1700,180", "--key", "Ctrl+A", "--type", "\u9009\u9879", "--key", "Tab", "--wait", "300", "--click", "1370,124:Pick0"] +
                                  ["--wait", "1000"] * 2 + ["--click", "640,763", "--wait", "300"], "data"),
    ("mod-screens-small", ["--gamemod", "{newdir}", "--workspace", "screens", "--modscreen", "gluRdyT", "--size", "1280x720"] + ["--wait", "1000"] * 4, "data"),
    ("mod-screens-choice", ["--gamemod", "{newdir}", "--workspace", "screens", "--modscreen", "gluExpCmpgn", "--size", "1900x1050"] + ["--wait", "1000"] * 4, "data"),
    ("mod-screens-match", ["--gamemod", "{newdir}", "--workspace", "screens", "--modscreen", "gamemenu", "--size", "1900x1050"] + ["--wait", "1000"] * 4, "data"),
    ("mod-screens-sd", SCREENS_PAGE + ["--click", "1525,136"] + ["--wait", "1000"] * 3, "data"),
    ("mod-screens-move", SCREENS_PAGE + ["--click", "640,763", "--drag", "640,763-660,700", "--key", "Up", "--key", "Shift+Right", "--wait", "900"], "data"),
    ("mod-screens-resize", SCREENS_PAGE + ["--click", "640,763", "--drag", "742,777-790,800", "--wait", "300"], "data"),
    ("mod-screens-undo", SCREENS_PAGE + ["--click", "640,763", "--drag", "640,763-660,700", "--key", "Del", "--key", "Ctrl+Z", "--key", "Ctrl+Z", "--key", "Ctrl+Y", "--wait", "300"], "data"),
    ("mod-screens-text", SCREENS_PAGE + ["--click", "640,763", "--click", "1700,180", "--key", "Ctrl+A", "--type", "Typed", "--click", "30,250", "--wait", "300", "--click", "30,366", "--wait", "500"], "data"),
    ("mod-screens-hide", SCREENS_PAGE + ["--click", "640,763", "--click", "1773,404", "--wait", "300"], "data"),
    ("mod-screens-copy", SCREENS_PAGE + ["--click", "640,763", "--key", "Ctrl+C", "--click", "200,290", "--wait", "1000", "--wait", "1000", "--wait", "1000", "--key", "Ctrl+V", "--wait", "300"], "data"),
    # Paste right after another screen is clicked: nothing goes into the screen before.
    ("mod-screens-copy-fast", SCREENS_PAGE + ["--click", "640,763", "--key", "Ctrl+C", "--click", "200,290", "--key", "Ctrl+V", "--key", "Ctrl+Z", "--wait", "1000", "--wait", "1000", "--wait", "1000", "--click", "200,186", "--wait", "1000", "--wait", "1000"], "data"),
    ("mod-screens-copy-text", SCREENS_PAGE + ["--click", "640,763", "--key", "Ctrl+D", "--click", "1700,180", "--key", "Ctrl+A", "--type", "Typed", "--key", "Tab", "--click", "560,752", "--wait", "300"], "data"),
    ("mod-screens-add", SCREENS_PAGE + ["--click", "1765,124", "--type", "Text", "--key", "Enter", "--wait", "300"], "data"),
    ("mod-screens-picture", SCREENS_PAGE + ["--click", "815,350", "--click", "1730,161", "--type", "pcredit", "--key", "Enter"] + ["--wait", "500"] * 6, "data"),
    ("mod-screens-replace", SCREENS_PAGE + ["--click", "815,350", "--pick", "{dotpng}", "--click", "1630,197"] + ["--wait", "500"] * 10, "data"),
    # The controls of the panel and the list: arrows and the wheel (one step), a row dragged, menus, an added button in the place of the game's, and jumps.
    ("mod-screens-number", SCREENS_PAGE + ["--click", "640,763", "--click", "1748,326", "--click", "1748,326", "--move", "1810,332", "--wait", "400", "--wheel", "1810,332,0,1:Shift", "--wait", "900"], "data"),
    ("mod-screens-order", SCREENS_PAGE + ["--click", "640,763", "--drag", "1650,821-1650,700", "--wait", "300"], "data"),
    ("mod-screens-menu", SCREENS_PAGE + ["--rclick", "640,763"], "data"),
    ("mod-screens-menu-empty", SCREENS_PAGE + ["--rclick", "900,960"], "data"),
    ("mod-screens-menu-list", SCREENS_PAGE + ["--rclick", "200,446"], "data"),
    ("mod-screens-role", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--click", "1760,404:Pick6", "--wait", "300"], "data"),
    ("mod-screens-role-undo", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--move", "1760,404", "--wait", "400", "--wheel", "1760,404,0,-1", "--wait", "900", "--key", "Ctrl+Z", "--wait", "300"], "data"),
    ("mod-screens-wheel-undo", SCREENS_PAGE + ["--click", "640,763", "--move", "1810,332", "--wait", "400", "--wheel", "1810,332,0,1", "--key", "Ctrl+Z", "--wait", "900"], "data"),
    # A typed ID comes back with None (900), and the row that is selected already changes nothing; the wheel there and back too.
    ("mod-screens-role-none", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--click", "1690,368", "--key", "Ctrl+A", "--type", "900", "--key", "Enter", "--click", "1760,404:Pick0", "--click", "1760,404:Pick6", "--click", "1760,404:Pick0", "--click", "1760,404:Pick0", "--wait", "300"], "data"),
    ("mod-screens-role-wheel", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--click", "1690,368", "--key", "Ctrl+A", "--type", "900", "--key", "Enter", "--move", "1760,404", "--wait", "400", "--wheel", "1760,404,0,-1", "--wheel", "1760,404,0,1", "--wait", "900"], "data"),
    # The game's own control: Delete and Cut hide it. One that an added button took the ID of comes back with None (as the mod had it), and when the button goes.
    ("mod-screens-delete", SCREENS_PAGE + ["--click", "640,763", "--key", "Del", "--wait", "300"], "data"),
    ("mod-screens-cut", SCREENS_PAGE + ["--click", "640,763", "--key", "Ctrl+X", "--key", "Ctrl+V", "--wait", "300"], "data"),
    ("mod-screens-role-back", SCREENS_PAGE + ["--click", "640,763", "--key", "Shift+Right", "--wait", "900", "--key", "Esc", "--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--click", "1760,404:Pick6", "--click", "1760,404:Pick0", "--click", "660,763", "--wait", "300"], "data"),
    ("mod-screens-role-delete", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--click", "1760,404:Pick6", "--key", "Del", "--click", "640,763", "--wait", "300"], "data"),
    # A copy of the lock picture that acts as the first one: another screen and back, and it is the mod's still; its deletion puts the game's back. And Undo of the role selects the copy, not the game's picture.
    ("mod-screens-role-again", SCREENS_PAGE + ["--click", "815,350", "--key", "Ctrl+D", "--wait", "300", "--click", "1760,340:Pick2", "--wait", "300", "--click", "200,212"] + ["--wait", "1000"] * 2 + ["--click", "200,186"] + ["--wait", "1000"] * 2 + ["--click", "835,370", "--wait", "300"], "data"),
    ("mod-screens-role-again-delete", SCREENS_PAGE + ["--click", "815,350", "--key", "Ctrl+D", "--wait", "300", "--click", "1760,340:Pick2", "--wait", "300", "--click", "200,212"] + ["--wait", "1000"] * 2 + ["--click", "200,186"] + ["--wait", "1000"] * 2 + ["--click", "835,370", "--key", "Del", "--click", "815,350", "--wait", "300"], "data"),
    # Previous version two times, and Reset screen and Previous version: the copy that acts as the game's picture is the mod's still.
    ("mod-screens-role-previous", SCREENS_PAGE + ["--click", "815,350", "--key", "Ctrl+D", "--wait", "300", "--click", "1760,340:Pick2", "--wait", "300", "--click", "1116,124"] + ["--wait", "1000"] * 2 + ["--click", "1116,124"] + ["--wait", "1000"] * 2 + ["--wait", "300"], "data"),
    ("mod-screens-role-reset-previous", SCREENS_PAGE + ["--click", "815,350", "--key", "Ctrl+D", "--wait", "300", "--click", "1760,340:Pick2", "--wait", "300", "--click", "1225,124"] + ["--wait", "1000"] * 2 + ["--click", "1216,124"] + ["--wait", "1000"] * 2 + ["--wait", "300"], "data"),
    ("mod-screens-role-picture-undo", SCREENS_PAGE + ["--click", "815,350", "--key", "Ctrl+D", "--wait", "300", "--click", "1760,340:Pick2", "--wait", "300", "--key", "Ctrl+Z", "--wait", "300"], "data"),
    # The wheel over Acts as: no warning before it stops.
    ("mod-screens-role-try", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--move", "1760,404", "--wait", "400", "--wheel", "1760,404,0,-1"], "data"),
    # Reset screen: the text of a button of the game that another one took the place of is the game's again.
    ("mod-screens-role-reset", SCREENS_PAGE + ["--click", "640,763", "--click", "1700,180", "--key", "Ctrl+A", "--type", "Typed", "--key", "Tab", "--click", "1765,452", "--type", "Button", "--key", "Enter", "--wait", "300", "--click", "1760,404:Pick6", "--wait", "300", "--click", "1225,124"] + ["--wait", "500"] * 4 + ["--click", "640,763", "--wait", "300"], "data"),
    ("mod-screens-role-list", SCREENS_PAGE + ["--click", "1765,124", "--type", "Button", "--key", "Enter", "--wait", "300", "--popclick", "1760,404"], "data"),
    ("mod-screens-part", SCREENS_PAGE + ["--click", "1650,702", "--wait", "300", "--click", "1650,850", "--wait", "300", "--key", "Del", "--wait", "300"], "data"),
    # A mod's screen without the game's controls ({screenmod}: a copy of tools/tests/data/screen-mod): the warning, and a click on it.
    ("mod-screens-missing", ["--gamemod", "{screenmod}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--move", "391,124", "--wait", "1200"], "data"),
    # Start mod with that screen: the question, and one click starts it (NO_LOADER: nothing runs).
    ("mod-screens-start", ["--gamemod", "{screenmod}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--box", "1", "--popclick", "522,78"], "data"),
    ("mod-screens-start-anyway", ["--gamemod", "{screenmod}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--box", "0", "--command", "mod.start"], "data"),
    ("mod-screens-missing-back", ["--gamemod", "{screenmod}", "--workspace", "screens", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--click", "391,124", "--wait", "300"], "data"),
    # The copy of a picture is undone: the game's picture that is at its place then keeps its ID.
    ("mod-screens-copy-undo", SCREENS_PAGE + ["--click", "1620,572", "--key", "Ctrl+D", "--wait", "300", "--click", "1690,304", "--key", "Ctrl+A", "--type", "900", "--key", "Enter", "--wait", "300", "--key", "Ctrl+Z", "--wait", "300", "--key", "Ctrl+Z", "--wait", "300"], "data"),
    # Past the edge of the list: not past what it shows.
    ("mod-screens-order-edge", SCREENS_PAGE + ["--click", "640,763", "--drag", "1650,821-1650,1040", "--wait", "300"], "data"),
    # Another screen for a moment: the first one still changes.
    ("mod-screens-back", SCREENS_PAGE + ["--click", "200,212", "--click", "200,186", "--wait", "1000", "--wait", "1000", "--click", "640,763", "--drag", "640,763-660,700", "--wait", "300"], "data"),
    ("mod-screens-picture-wheel", SCREENS_PAGE + ["--click", "815,350", "--move", "1700,161", "--wait", "400", "--wheel", "1700,161,0,-1", "--wheel", "1700,161,0,-1", "--wait", "900"], "data"),
    ("mod-screens-to-files", SCREENS_PAGE + ["--click", "815,350", "--click", "1874,160"] + ["--wait", "500"] * 4, "data"),
    ("mod-screens-to-campaign", ["--gamemod", "{newdir}", "--workspace", "screens", "--modscreen", "gluRdyT", "--size", "1900x1050"] + ["--wait", "1000"] * 4 + ["--click", "610,124"] + ["--wait", "500"] * 4, "data"),
    ("mod-screens-reset", SCREENS_PAGE + ["--click", "640,763", "--drag", "640,763-660,700", "--wait", "300", "--click", "1225,124"] + ["--wait", "500"] * 4, "data"),
    ("mod-files-tree", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,188", "--click", "250,214", "--wait", "300"], "data"),
    ("mod-files-back", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "terran marine.grp", "--click", "250,188", "--wait", "500", "--click", "250,124", "--key", "Ctrl+A", "--type", "terran ghost.grp", "--click", "250,188", "--wait", "500", "--click", "89,162", "--wait", "500"], "data"),
    ("mod-files-menu", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "enus rez estt05.txt", "--rclick", "250,188", "--wait", "500"], "data"),
    ("mod-files-edit", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "enus rez estt05.txt", "--click", "250,188:Menu=Edit as text", "--wait", "500", "--type", "Mine ", "--click", "669,188", "--wait", "1200"], "data"),
    # Edit opens a file on the page for it; an image's frame with the wheel and as a typed number; the name in the game.
    ("mod-files-story", FILES + ["enus rez estt05.txt", "--click", "250,188", "--wait", "500", "--click", "667,188"] + LONG + ["--wait", "500"], "data"),
    ("mod-files-screen", FILES + ["enus glumain.ui.json", "--click", "250,188", "--wait", "500", "--key", "Enter", "--wait", "2000"], "data"),
    ("mod-files-strings", FILES + ["enus stat_txt.json", "--click", "250,188", "--wait", "500", "--key", "Enter", "--wait", "1000"], "data"),
    ("mod-files-language", FILES + ["dede stat_txt.json", "--click", "250,188", "--wait", "500", "--key", "Enter", "--wait", "1000"], "data"),
    ("mod-files-iscript", FILES + ["scripts iscript.bin", "--click", "250,214", "--wait", "500", "--key", "Enter", "--wait", "1000"], "data"),
    ("mod-files-ai", FILES + ["scripts aiscript.bin", "--click", "250,188", "--wait", "500", "--key", "Enter", "--wait", "1000"], "data"),
    ("mod-files-frame", FILES + ["terran marine.grp", "--click", "250,188", "--wait", "1000", "--wheel", "750,232,0,3", "--wait", "500", "--click", "1122,232", "--key", "Ctrl+A", "--type", "12", "--key", "Enter", "--wait", "500"], "data"),
    ("mod-files-copy", FILES + ["terran marine.grp", "--click", "250,188:Menu=Copy path"], "data"),
    ("mod-files-video", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "tmarine tmafid00.webm", "--click", "250,188", "--wait", "900"], "data"),
    ("mod-files", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "terran marine.grp", "--click", "250,188",
                   "--wait", "1000", "--wait", "500"], "data"),
    ("mod-files-replace", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "terran ghost.grp", "--click", "250,188",
                           "--wait", "1000", "--wait", "500", "--pick", "{newdir}-ghost.grp", "--click", "762,188", "--click", "250,124", "--key", "Ctrl+A", "--type", "terran marine.grp", "--click", "250,188",
                           "--wait", "1000", "--wait", "500", "--pick", "{newdir}-ghost.grp", "--click", "681,188", "--wait", "1500", "--wait", "2500", "--wait", "500"], "data"),
    ("mod-files-reset", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "nconsole_APMbox.dds", "--click", "250,188",
                         "--wait", "1000", "--wait", "500", "--pick", "{dotpng}", "--click", "681,188", "--wait", "1500", "--wait", "2500", "--wait", "500", "--click", "840,188", "--wait", "1500", "--wait", "2500",
                         "--wait", "500", "--click", "860,188", "--wait", "1500", "--wait", "2500", "--wait", "500"], "data"),
    ("mod-files-wrong", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "arr units.dat", "--click", "250,188",
                         "--wait", "1000", "--wait", "500", "--pick", "{dotpng}", "--box", "0", "--click", "735,188", "--wait", "1500", "--wait", "500"], "data"),
    # The Campaign page of a mod: the missions, and one's map and story text.
    # (a mod opens on the Overview of its Mod page: SCR-250)
    ("mod-overview", [x for x in STORY if x not in ("--workspace", "briefing")] + LONG, "data"),
    ("mod-overview-changes", ["{langmod}" if x == "{newdir}" else x for x in STORY if x not in ("--workspace", "briefing")] + ["--box", "0"] + LONG + LONG, "data"),
    ("mod-campaign", [x for x in STORY if x not in ("--workspace", "briefing")] + ["--click", "160,365"] + LONG + ["--click", "250,316"], "data"),
    # Another name for a mission, by its title and by F2; a mission moved and one dragged in a mod with no list of its own (SCR-359, SCR-253).
    ("mod-campaign-rename", STORY + ["--click", "250,211", "--click", "545,127", "--key", "Ctrl+A", "--type", "New home", "--key", "Enter"] + LONG, "data"),
    ("mod-campaign-rename-key", LISTMOD + ["--click", "250,342", "--key", "F2", "--key", "Ctrl+A", "--type", "New home", "--key", "Enter"] + LONG, "data"),
    ("mod-campaign-remove-bonus", STORY + ["--click", "250,124", "--type", "dark origin", "--click", "250,186", "--click", "183,1080"] + LONG + LONG, "data"),
    ("mod-campaign-film-new", STORY + ["--box", "0", "--click", "457,159:Menu=Add cinematic\u2026", "--wait", "500", "--key", "Enter"] + LONG + LONG, "data"),
    ("mod-campaign-add-heading", STORY + ["--box", "0", "--click", "250,471:Menu=Add mission\u2026", "--type", "First", "--key", "Enter"] + LONG + LONG, "data"),
    # The effects and auras of a unit in the References of Data (SCR-364).
    ("mod-refs-effects", ["--gamemod", "{effectmod}", "--data", "units:0", "--size", "1900x1150", "--wait", "1500", "--wait", "500"], "data"),
    ("mod-campaign-move-new", STORY + ["--click", "250,211", "--key", "Alt+Down"] + LONG + LONG, "data"),
    ("mod-campaign-drag-new", STORY + ["--drag", "250,211-250,300"] + LONG + LONG, "data"),
    # Your own maps for a campaign: two for its first missions; more maps than missions (SCR-360).
    ("mod-campaign-maps", STORY + ["--click", "250,159", "--box", "0", "--pick", "{maps}/(2)Challenger.scm|{maps}/(2)Bottleneck.scm", "--click", "558,168"] + LONG + LONG, "data"),
    ("mod-campaign-maps-more", LISTMOD + ["--click", "250,159", "--box", "0", "--pick", "|".join(["{maps}/(2)Bottleneck.scm"] * 6), "--click", "558,168"] + LONG + LONG, "data"),
    # Undo and Redo of Replace maps; with a list and missions that it made (SCR-360).
    ("mod-campaign-maps-undo", STORY + ["--click", "250,159", "--box", "0", "--pick", "{maps}/(2)Challenger.scm|{maps}/(2)Bottleneck.scm", "--click", "558,168"] + LONG + LONG + ["--key", "Ctrl+Z"] + LONG + LONG, "data"),
    ("mod-campaign-maps-redo", STORY + ["--click", "250,159", "--box", "0", "--pick", "{maps}/(2)Challenger.scm|{maps}/(2)Bottleneck.scm", "--click", "558,168"] + LONG + LONG + ["--key", "Ctrl+Z"] + LONG + LONG + ["--key", "Ctrl+Y"] + LONG + LONG, "data"),
    # The new map is open in a tab: Undo asks to close it first, and nothing changes. A mod whose settings ask for saved values: Undo and Redo twice.
    ("mod-campaign-maps-undo-open", STORY + ["--click", "250,159", "--box", "0", "--pick", "{maps}/(2)Challenger.scm|{maps}/(2)Bottleneck.scm", "--click", "558,168"] + LONG + LONG + ["--click", "250,211", "--click", "531,157", "--click", "721,200"] + LONG + ["--click", "130,43"] + LONG + ["--key", "Ctrl+Z"] + LONG, "data"),
    ("mod-campaign-maps-values", ["{valuesmod}" if x == "{newdir}" else x for x in STORY] + ["--click", "250,159", "--box", "0", "--pick", "{maps}/(2)Challenger.scm|{maps}/(2)Bottleneck.scm", "--click", "558,168"] + LONG + LONG + (["--key", "Ctrl+Z"] + LONG + LONG + ["--key", "Ctrl+Y"] + LONG + LONG) * 2, "data"),
    ("mod-campaign-maps-more-undo", LISTMOD + ["--click", "250,159", "--box", "0", "--pick", "|".join(["{maps}/(2)Bottleneck.scm"] * 6), "--click", "558,168"] + LONG + LONG + ["--key", "Ctrl+Z"] + LONG + LONG, "data"),
    # The search of the missions, and a campaign's missions hidden by its chevron, then shown with the keyboard (SCR-357).
    ("mod-campaign-search", STORY + ["--click", "250,124", "--type", "escape", "--click", "250,186"], "data"),
    ("mod-campaign-fold", STORY + ["--click", "79,159", "--click", "250,185"], "data"),
    ("mod-campaign-unfold", STORY + ["--click", "79,159", "--click", "250,159", "--key", "Right", "--key", "Down"], "data"),
    ("mod-campaign-map", STORY + ["--click", "250,211", "--click", "531,157"] + LONG, "data"),
    ("mod-campaign-briefing", STORY + ["--click", "250,211", "--click", "531,157", "--click", "810,197"] + LONG, "data"),
    # Your own map for a mission, its story text changed, then both reset; the game's map opened as a copy; the same from the Files page.
    ("mod-campaign-replace", ["--gamemod", "{newdir}", "--workspace", "briefing", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,211", "--click", "531,157", "--pick", "{maps}/(2)Bottleneck.scm", "--click", "627,197", "--wait", "2500", "--wait", "1500", "--wait", "500",
                              "--click", "585,157", "--click", "1500,700", "--key", "Ctrl+A", "--type", "MY MISSION", "--click", "250,237", "--wait", "2500", "--wait", "1500", "--wait", "500", "--click", "250,211"], "data"),
    ("mod-campaign-reset", ["--gamemod", "{newdir}", "--workspace", "briefing", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,211", "--click", "531,157", "--pick", "{maps}/(2)Bottleneck.scm", "--click", "627,197", "--wait", "2500", "--wait", "1500", "--wait", "500",
                            "--click", "585,157", "--click", "1500,700", "--key", "Ctrl+A", "--type", "MY MISSION", "--click", "250,237", "--wait", "2500", "--wait", "1500", "--wait", "500", "--click", "250,211",
                            "--click", "1660,200", "--wait", "2500", "--wait", "1500", "--wait", "500", "--click", "531,157", "--click", "1012,197", "--wait", "2500", "--wait", "1500", "--wait", "500"], "data"),
    # A line that is a tag is refused: the text stays, and so does the mission.
    ("mod-campaign-refused", ["--gamemod", "{newdir}", "--workspace", "briefing", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,211", "--click", "583,157", "--box", "0",
                              "--click", "1500,700", "--key", "Ctrl+A", "--type", "</PAGE>", "--click", "250,316"], "data"),
    ("mod-campaign-edit", ["--gamemod", "{newdir}", "--workspace", "briefing", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,211", "--click", "531,157", "--click", "721,197"], "data"),
    # The story text of a mission (SCR-200 to SCR-208): the pages, a small window, the pictures and colors to select from, a video that plays.
    ("mod-story", INTRO + ["--click", "250,186"] + LONG + ["--click", "640,250"] + LONG, "data"),
    ("mod-story-small", ["1280x720" if x == "1900x1150" else x for x in STORY] + ["--click", "570,157", "--click", "250,211"] + LONG, "data"),
    ("mod-story-pictures", INTRO + ["--click", "250,211", "--click", "900,400"] + LONG * 3 + ["--click", "1130,460"] + LONG + ["--popclick", "900,400"], "data"),
    ("mod-story-colors", INTRO + ["--click", "250,211"] + LONG + ["--popclick", "1455,461"], "data"),
    ("mod-story-video", INTRO + ["--click", "250,186"] + LONG + ["--click", "900,400"] + LONG, "data"),
    ("mod-story-video-page", INTRO + ["--click", "250,186"] + LONG + ["--click", "900,400"] + LONG + ["--key", "Ctrl+D"] + LONG, "data"),
    # Changes: your own picture, the time, the place of the text, a page moved, two deleted and one of them back, one added.
    ("mod-story-sd", INTRO + ["--click", "250,186"] + LONG + ["--click", "1685,200", "--click", "1500,750", "--key", "Ctrl+A", "--type", "Mine", "--click", "1645,200", "--wait", "100"], "data"),
    ("mod-story-own", INTRO + ["--click", "250,211", "--pick", "{dotpng}", "--click", "900,400", "--click", "980,460"] + LONG * 3, "data"),
    ("mod-story-values", INTRO + ["--click", "250,211", "--click", "1450,371", "--type", "7.5", "--key", "Enter", "--wait", "500", "--click", "1490,431"] + LONG, "data"),
    ("mod-story-place", INTRO + ["--click", "250,211"] + LONG + ["--move", "1520,431", "--wait", "100"], "data"),
    ("mod-story-wheel", INTRO + ["--click", "250,211", "--wait", "500", "--wheel", "1430,401,0,-3"] + LONG + ["--click", "1575,200"], "data"),
    ("mod-story-keys", INTRO + ["--click", "250,186"] + LONG + ["--click", "640,250", "--key", "Ctrl+X", "--wait", "300", "--key", "Del", "--wait", "300", "--key", "Ctrl+V", "--wait", "300", "--key", "Ctrl+D"] + LONG, "data"),
    ("mod-story-menu", INTRO + ["--click", "250,186"] + LONG + ["--click", "545,250:Menu=Move right"] + LONG, "data"),
    ("mod-story-move", INTRO + ["--click", "250,186"] + LONG + ["--drag", "545,250-900,250"] + LONG, "data"),
    ("mod-story-pages", INTRO + ["--click", "250,186"] + LONG + ["--click", "640,250", "--click", "1027,252", "--wait", "500", "--click", "939,252", "--wait", "1500", "--click", "1575,200"] + LONG, "data"),
    ("mod-files-chk", ["--gamemod", "{newdir}", "--workspace", "files", "--size", "1900x1150", "--wait", "1500", "--wait", "500", "--click", "250,124", "--type", "enus campaign terran01 scenario.chk", "--click", "250,188",
                       "--wait", "1000", "--wait", "500", "--click", "680,188"], "data"),
    # A mod's requirements: a step with a unit and a number.
    # A requirement step picked, its number typed and stepped with the wheel, and the step duplicated (DAT-31, DAT-67); the step's
    # menu; in a project, a step dragged to another place, and one that the wheel changes.
    ("mod-requirements", ["--gamemod", "{newdir}", "--data", "orders:36", "--size", "1300x1200", "--box", "0", "--click", "490,857", "--type", "fewer", "--key", "Enter",
                          "--click", "660,857", "--type", "5", "--key", "Enter", "--wheel", "660,857,0,1", "--move", "500,832", "--click", "971,831"], "data"),
    ("mod-requirements-menu", ["--gamemod", "{newdir}", "--data", "orders:36", "--size", "1300x1200", "--box", "0", "--click", "490,857:Menu0"], "data"),
    ("data-requirements-drag", ["--newproject", "{newdir}", "--workspace", "data", "--data", "orders:36", "--size", "1300x1200", "--click", "420,857", "--type", "Is burrowed", "--key", "Enter",
                                "--click", "420,883", "--type", "Has no exit", "--key", "Enter",
                                "--drag", "375,883-375,846", "--wheel", "490,857,0,1"], "data"),
    # The Buttons tab: the wheel over the icon and the action; Duplicate, Copy, Paste, Move up and Remove by the keys; a copy of
    # a button of another set (DAT-28, DAT-72, DAT-73).
    ("mod-buttons-wheel", ["--gamemod", "{newdir}", "--data", "buttons:4", "--box", "0", "--click", "560,573", "--wheel", "770,691,0,1", "--wheel", "770,691,0,-1"], "data"),
    ("mod-buttons-keys", ["--gamemod", "{newdir}", "--data", "buttons:4", "--box", "0", "--click", "560,573", "--key", "Ctrl+D", "--key", "Ctrl+C", "--key", "Ctrl+V", "--key", "Alt+Up",
                          "--key", "Del"], "data"),
    ("mod-buttons-drag", ["--gamemod", "{newdir}", "--data", "buttons:38", "--size", "1600x1000", "--box", "0", "--click", "423,304", "--drag", "423,304-491,372"], "data"),  # (the button goes to its place in the list)
    ("mod-buttons-drag-other", ["--gamemod", "{newdir}", "--data", "buttons:38", "--size", "1600x1000", "--box", "0", "--drag", "423,304-491,372"], "data"),  # (the same button, with another one selected)
    ("mod-buttons-menu", ["--gamemod", "{newdir}", "--data", "buttons:4", "--box", "0", "--click", "560,521:Menu0"], "data"),
    ("mod-buttons-set", ["--gamemod", "{newdir}", "--data", "buttons:4", "--box", "0", "--click", "548,599", "--type", "Terran Vulture", "--key", "Enter", "--type", "Mine", "--key", "Enter"], "data"),
    ("data-strings-hotkey", ["--newproject", "{newdir}", "--workspace", "data", "--data", "strings:664", "--size", "1300x900", "--wheel", "700,317,0,-1"], "data"),
    # The maps of a mod: the list of the Mod page, with one that is not there.
    ("mod-name", ["--gamemod", "{newdir}", "--workspace", "project", "--click", "120,130", "--key", "Ctrl+A", "--type", "Iron Dawn", "--key", "Enter", "--wait", "300"], "data"),
    ("mod-overview-low", ["--gamemod", "{lightmod}", "--workspace", "project", "--size", "900x620", "--wait", "1500", "--wheel", "300,400,0,-20", "--wait", "300"], "data"),
    ("mod-maps", ["--gamemod", "{lightmod}", "--workspace", "project", "--click", "582,196", "--move", "140,330"], "data"),
    # File > Open in a mod (the top bar's button): both maps open with it, in its group. A value of the mod, then each map's Data page has it.
    ("mod-group", ["--gamemod", "{newdir}", "--data", "units:0", "--pick", "{maps}/(2)Bottleneck.scm", "--pick", "{maps}/(2)Challenger.scm", "--click", "58,78", "--click", "30,190",
                   "--click", "58,78", "--click", "30,190", "--click", "60,43", "--click", "620,259", "--key", "Ctrl+A", "--type", "55", "--key", "Enter", "--key", "Ctrl+Tab", "--key", "Ctrl+Tab"], "data"),
    # The group's chevron hides the maps but the active one; the menu of the group.
    # An added entry of a mod: Remove entry takes it out again; an entry that a later one follows stays (a box says why).
    ("data-entry-added", ["--gamemod", "{newdir}", "--data", "images:0", "--box", "0", "--click", "200,188:Menu4", "--rclick", "200,941"], "data"),
    ("data-entry-removed", ["--gamemod", "{newdir}", "--data", "images:0", "--box", "0", "--click", "200,188:Menu4", "--click", "200,941:Menu5"], "data"),
    ("data-entry-remove-not-last", ["--gamemod", "{newdir}", "--data", "images:0", "--box", "0", "--click", "200,188:Menu4", "--click", "200,941:Menu4", "--click", "200,915:Menu5"], "data"),
    # (New unit gives the unit weapons of its own: the last weapon is in use.)
    ("data-entry-remove-used", ["--gamemod", "{newdir}", "--size", "1600x1000", "--box", "0", "--script", "{script:modunitnew}", "--click", "160,115", "--wheel", "200,600,0,-99", "--wait", "300", "--click", "200,941:Menu5"], "data"),
    ("mod-group-fold", ["--gamemod", "{newdir}", "--pick", "{maps}/(2)Bottleneck.scm", "--pick", "{maps}/(2)Challenger.scm", "--click", "58,78", "--click", "58,78", "--click", "12,43", "--rclick", "60,43"], "data"),
    # The New map page over a mod's tab (as File > Mod > New map opens it): with the mod as its format, then Create.
    ("mod-newmap", ["--gamemod", "{newdir}", "--size", "1300x800", "--newpage", "classic", "--click", "1144,722"], "data"),
    ("mod-ai", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:2", "--click", "900,262"], "data"),
    # An idle order of the plugin aise: its conditions and a map point as chips; a condition away, the wheel on a number, a block's menu.
    ("mod-ai-idle", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "idle:0"], "data"),
    # A script of the mod's file as large as the largest one of a released mod ({bigmod}): it opens, and scrolls to its end and back, fast (--kpi).
    ("mod-ai-big", ["--gamemod", "{bigmod}", "--workspace", "aiscripts", "--aiscripts", "open:SDbg", "--kpi"] + ["--wheel", "900,400,0,-3"] * 10 + ["--wheel", "900,400,0,-9000", "--wheel", "900,400,0,3", "--wheel", "900,400,0,9000"], "data"),
    # More scripts than the page has room for: the last one shows, the wheel goes to the top, and the search finds a script by its name or ID.
    ("mod-ai-many", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demomany:0", "--wait", "200", "--wait", "200"], "data"),
    ("mod-ai-many-search", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demomany:0", "--wheel", "180,300,0,60", "--click", "180,154", "--type", "protoss", "--click", "180,230"], "data"),
    ("mod-ai-menu", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:2", "--rclick", "900,262"], "data"),
    ("mod-ai-list", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:1", "--popclick", "440,263"], "data"),
    # The same list with no --popclick: it opens as in the program (and closes at once).
    ("mod-ai-list-run", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:1", "--click", "440,263"], "data"),
    ("mod-data-typing", ["--gamemod", "{newdir}-2", "--data", "units:0", "--click", "620,259", "--type", "50",
                         "--key", "Ctrl+Tab", "--key", "Ctrl+3", "--key", "Ctrl+Shift+R", "--key", "Ctrl+Tab", "--key", "Enter"], "data"),
    # Quick clicks (--click x,y:Repeat8: eight clicks, as SDL counts them: the second and each next one is a double
    # click to the views): each one acts, on each kind of control. The damage table's More armor (a diagram's button:
    # armor 8), a check box of the Data form (Shield enable: eight changes, eight undo steps, off again) and the brush
    # height's up arrow (Terrain: 2 to 10).
    ("data-quick-armor", ["--newproject", "{newdir}", "--workspace", "data", "--data", "weapons:0", "--click", "1084,390:Repeat8"], "data"),
    # View > Graphics > Edited graphics (VIEW-72 to VIEW-76; --check editedgraphics, core/map_scene.inc): a new project whose Marine
    # has the Firebat's graphics, two Marines in the view. On by default: the Marines keep the game's graphics (the Build
    # option is off) and have the "old graphics" marker. Off (the View item): no marker. Remake (the Build option on):
    # the Firebat's graphics, no marker. Each run also edits hit points: no graphics load again. The wheel then zooms in
    # on the Marines (the map fits the view after a new project; below 50% there are no markers).
    ("map-edited-graphics-on", ["--newproject", "{newdir}", "--check", "editedgraphics", "--wheel", "832,522,0,8", "--wait", "600"], "data"),
    ("map-edited-graphics-off", ["--newproject", "{newdir}", "--check", "editedgraphics:off", "--wheel", "832,522,0,8", "--wait", "600"], "data"),
    # The Marine's Elevation level typed (12, Enter): the field shows the dim "Not shown on the map" chip (DAT-109).
    ("data-form-not-on-map", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "620,609", "--type", "12",
                              "--key", "Enter"], "data"),
    # The image player's player color (two clicks: Player 3's teal) and Ground (the map's terrain under the Marine): DAT-108.
    ("data-images-owner-ground", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:239", "--click", "1157,746",
                                  "--click", "1157,746", "--click", "1195,746", "--wait", "300"], "data"),
    # An attack's bullets in the image player (DAT-115, DAT-116): the Dragoon's shot flies to its target and hits, again each
    # 30 ticks (its cooldown); the Marine's hits show on the target at once, each 15 ticks; the Goliath's turret fires two
    # missiles; the Missile Turret's turret, an overlay of its sprite, fires too; a Zealot fires nothing. The picture: the
    # Dragoon's Ground attack 11 ticks after its start (a click on the timeline), the bolt between it and its target.
    ("data-player-dragoon-attack", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:122", "--check", "imageplayer:2:110"], "data"),
    ("data-player-marine-attack", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:239", "--check", "imageplayer:2:70"], "data"),
    ("data-player-goliath-missiles", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:235", "--check", "imageplayer:3:60"], "data"),
    ("data-player-turret-missile", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:297", "--check", "imageplayer:3:40"], "data"),
    ("data-player-zealot-melee", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:151", "--check", "imageplayer:2:60"], "data"),
    ("data-images-attack-shot", ["--newproject", "{newdir}", "--workspace", "data", "--data", "images:122", "--click", "1242,508", "--wait", "100",
                                 "--click", "944,830", "--wait", "200"], "data"),
    ("map-edited-graphics-remake", ["--newproject", "{newdir}", "--check", "editedgraphics:remake", "--wheel", "832,522,0,8", "--wait", "600"], "data"),
    # The jump icon after the pencil: it opens the Marine's name in Strings.
    ("data-form-to-string", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "577,157"], "data"),
    ("data-quick-toggle", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "554,271:Repeat8"], "data"),
    ("map-quick-arrow", ["--mode", "terrain", "--wheel", "90,489,0,1", "--click", "293,489:Repeat8"], "map"),
    # A double click needs both clicks on the same row (--click x,y:Quick: a click that comes quickly after the one
    # before, which SDL counts as a double click): two quick clicks on two rows select the second one and play nothing;
    # a double click on one row plays its sound. The Assets page's game sounds and the SFX data list.
    ("files-double-click", ["--workspace", "files", "--click", "300,409", "--click", "300,435:Quick", "--click", "300,487:Double"], "map"),
    ("data-sfx-double-click", ["--newproject", "{newdir}", "--workspace", "data", "--data", "sfxdata:1", "--click", "200,239",
                               "--click", "200,265:Quick", "--click", "200,317:Double"], "data"),
    # The caret is where the drawn letters end, after a long text (51 letters, no spaces) is typed (--check caret: each
    # focus line has the caret's x and the x where the letters of its line end): Map properties' Title and Description,
    # the Strings tab's text (a game text field) and the Data list's search box.
    ("map-props-caret", ["--check", "caret", "--workspace", "props", "--click", "420,192", "--key", "Ctrl+A", "--type", "ThequickbrownfoxjumpsoverthelazydogThequickbrownfox",
                         "--click", "420,308", "--key", "Ctrl+A", "--type", "ThequickbrownfoxjumpsoverthelazydogThequickbrownfox"], "map"),
    # Crop or extend (Map properties; Discord feedback #140; core/views_resize.inc): the map's picture with the crop
    # rectangle (--dialog resize: the dialog is the picture and takes the inputs). The bottom right handle dragged to the
    # right (the size snaps to 192 x 128), then the rectangle dragged up and to the left (the offset snaps to one that
    # the resize uses); the preview in the rectangle is of the values that show (--check resize).
    ("map-dialog-resize", ["--dialog", "resize", "--check", "resize"], "map"),
    ("map-dialog-resize-drag", ["--dialog", "resize", "--drag", "499,498-700,480", "--drag", "300,300-200,200", "--check", "resize"], "map"),
    # The keys: Tab to the picture, the arrow keys move the rectangle (2 tiles), Tab to the X offset, -32 typed, Tab
    # through the fields to the buttons.
    ("map-dialog-resize-keys", ["--dialog", "resize", "--key", "Tab", "--key", "Right", "--key", "Right", "--key", "Down", "--key", "Tab",
                                "--key", "Tab", "--key", "Tab", "--key", "Ctrl+A", "--type", "-32", "--key", "Tab", "--key", "Tab", "--key", "Tab",
                                "--key", "Tab", "--check", "resize"], "map"),
    # Crop or extend from the page (its button beside the size), the same drags, Left, then Enter (Change size):
    # the map is 192 x 128, the units that stay moved by the offset, and the preview at OK is the minimap of the map
    # after the change. Then Ctrl+Z takes the change back in one step.
    # Import from map (OBJ-110, Discord feedback #441): Blood Bath is open, then Challenger, whose Properties page takes the
    # title, the players and forces of Blood Bath; Ctrl+Z; and from a file.
    ("map-import-settings", ["--size", "1600x1000", "--script", "{script:importsettings}", "--check", "mapsettings", "{maps}/(4)Blood Bath.scm"], "map"),
    ("map-import-settings-undo", ["--size", "1600x1000", "--script", "{script:importsettings}", "--key", "Ctrl+Z", "--check", "mapsettings", "{maps}/(4)Blood Bath.scm"], "map"),
    ("map-import-settings-file", ["--size", "1600x1000", "--workspace", "props", "--pick", "{maps}/(4)Blood Bath.scm", "--click", "1520,114", "--key", "Enter", "--check", "mapsettings", "{maps}/(2)Challenger.scm"], "map"),
    ("map-resize-apply", ["--workspace", "props", "--click", "945,224", "--drag", "499,498-700,480", "--drag", "300,300-200,200",
                          "--key", "Left", "--key", "Enter", "--check", "resize"], "map"),
    ("map-resize-undo", ["--workspace", "props", "--click", "945,224", "--drag", "499,498-700,480", "--key", "Enter", "--key", "Ctrl+Z"], "map"),
    ("data-text-caret", ["--check", "caret", "--newproject", "{newdir}", "--workspace", "data", "--data", "strings:5", "--click", "800,360",
                         "--key", "Ctrl+A", "--type", "ThequickbrownfoxjumpsoverthelazydogThequickbrownfox", "--click", "190,152", "--type", "ThequickbrownfoxjumpsoverthelazydogThequickbrownfox"], "data"),
    # The diagrams' handles (the small squares) are only on parts that the mouse drags: the flingy's turn path has none
    # (its Turn Radius is typed, as on Windows); the weapon's ranges have their handles.
    ("data-turn-nohandle", ["--newproject", "{newdir}", "--workspace", "data", "--data", "flingy:0", "--move", "10,10"], "data"),
    ("data-range-handles", ["--newproject", "{newdir}", "--workspace", "data", "--data", "weapons:0", "--move", "10,10"], "data"),
    # Location properties, both ways: the edges typed freely set the Type list (0,0,32,32: Normal; 64 in Left: inverted
    # left and right), and a type picked in the list (Up, Down: the list has the keyboard) swaps the edges to give it,
    # with the same numbers (Normal: 32,0,64,32; inverted left and right: 64,0,32,32; inverted top and bottom:
    # 32,32,64,0). OK puts the edges in as they are; Undo takes them back. The dialog's inputs' lines come before
    # Enter's (the key that opened it).
    ("map-location-inverted", ["--mode", "locations", "--drag", "520,640-600,700", "--key", "Enter"] +
     [a for v in ["0", "0", "32", "32"] for a in ("--key", "Tab", "--key", "Ctrl+A", "--type", v)] +
     ["--key", "Shift+Tab"] * 3 + ["--key", "Ctrl+A", "--type", "64"] + ["--key", "Tab"] * 4 +
     ["--key", "Up", "--key", "Down", "--key", "Down", "--key", "Shift+Tab", "--key", "Enter", "--key", "Ctrl+Z"], "map"),
    # A list picker's search box takes typing (Unit size of the Marine's Data form), with the keys and the text as SDL
    # gives them on Windows (--keysfromopener: from the main window under the pop-out): the typed letters filter the
    # rows, Korean through the input method (its composition, then the text), Backspace takes a letter back, Esc closes it.
    ("data-picker-typing", ["--keysfromopener", "--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "690,375",
                            "--type", "Med", "--ime", "\ud55c", "--type", "\ud55c", "--key", "Backspace", "--key", "Esc"], "data"),
    # The Triggers workspace of a new project: On map start > New trigger, Add action (the block picker: Set
    # resources), its amount typed in the value's pop-out (800), Delete, then Undo twice (the block, then its amount).
    ("data-triggers-edits", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169",
                             "--click", "460,371", "--type", "Set resources in fields", "--key", "Enter", "--click", "827,376",
                             "--type", "800", "--key", "Enter", "--key", "Del", "--key", "Ctrl+Z", "--key", "Ctrl+Z"], "data"),
    # Favorites in the block picker (TRG-235): a searched block becomes a favorite with Ctrl+D, a click on Favorites lists
    # only it (the search goes), Enter adds it.
    ("data-triggers-favorite", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169",
                                "--click", "460,371", "--type", "Set resources in fields", "--key", "Ctrl+D", "--click", "60,99", "--key", "Enter"], "data"),
    # Quick add in the Triggers workspace (roadmap R61): a new trigger, then Q in the pane, "game speed" and Enter add
    # Set the game speed to its actions.
    # The help of a check (roadmap R38): Leave the loop outside a loop is an error; F1 opens Trigger checks at "scope".
    ("data-triggers-check-help", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169", "--key", "Enter",
                                  "--click", "900,700", "--type", "q", "--type", "leave the loop", "--key", "Enter", "--key", "F1"], "data"),
    ("data-triggers-quickadd", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169", "--key", "Enter",
                                "--click", "900,700", "--type", "q", "--type", "game speed", "--key", "Enter"], "data"),
    # The Classic triggers page: Add trigger, Turn off, Undo (the page reads the map again after a moment).
    # TRG-188: the title's </> shows the selected trigger's text at the right; its arrow's menu (Pick<n>: item n) puts the details
    # and the code at the bottom; a drag of an edge changes the panels' size.
    ("map-classictrig-code", ["--workspace", "classictriggers", "--size", "1600x950", "--classictrig", "1:1:0", "--click", "1551,114",
                              "--drag", "1160,478-1258,478", "--check", "classicrows"], "map"),
    # TRG-188: the check of View > Workspaces > Trigger code pane is the one of the page that shows: Classic triggers' pane is open;
    # Dynamic triggers has its own, which is closed.
    ("map-classictrig-code-check", ["--workspace", "classictriggers", "--size", "1600x950", "--click", "1551,114", "--check", "menus"], "map"),
    ("map-dyntrig-code-check", ["--workspace", "classictriggers", "--size", "1600x950", "--click", "1551,114", "--click", "240,114", "--check", "menus"], "map"),
    ("map-classictrig-layout", ["--workspace", "classictriggers", "--size", "1600x950", "--classictrig", "1:1:0", "--click", "1551,114",
                                "--click", "1573,114:Pick1", "--click", "1573,114:Pick4", "--check", "classicrows"], "map"),
    # TRG-189: an action's text is typed in the details, on several lines; the objectives have the lobby's colors (the second
    # line: green, code 03 there); the code pane shows the bytes. On a Cosmonarchy map too.
    ("map-classictrig-text", ["--workspace", "classictriggers", "--size", "1900x950", "--click", "1851,114", "--key", "T", "--key", "A", "--type", "display text",
                "--key", "Enter", "--key", "Esc", "--click", "950,308", "--type", "act one", "--key", "Enter", "--click", "823,476", "--type", "two", "--wait", "900", "--type", " more", "--wait", "900",
                "--check", "classicrows"], "map"),
    ("map-classictrig-objectives", ["--workspace", "classictriggers", "--size", "1900x950", "--click", "1851,114", "--key", "T", "--key", "A", "--type", "objectives",
                "--key", "Enter", "--key", "Esc", "--click", "950,308", "--type", "act one", "--key", "Enter", "--click", "823,500", "--type", "two", "--wait", "900", "--type", " more", "--wait", "900",
                "--check", "classicrows"], "map"),
    ("cmbw-classictrig-text", ["--cmbw", "--workspace", "classictriggers", "--size", "1900x950", "--click", "1851,114", "--key", "T", "--key", "A", "--type", "display text",
                "--key", "Enter", "--key", "Esc", "--click", "950,308", "--type", "act one", "--key", "Enter", "--click", "823,476", "--type", "two", "--wait", "900", "--type", " more", "--wait", "900",
                "--check", "classicrows", "{cmbwmap}"], "cmbw"),
    ("cmbw-classictrig-objectives", ["--cmbw", "--workspace", "classictriggers", "--size", "1900x950", "--click", "1851,114", "--key", "T", "--key", "A", "--type", "objectives",
                "--key", "Enter", "--key", "Esc", "--click", "950,308", "--type", "act one", "--key", "Enter", "--click", "823,500", "--type", "two", "--wait", "900", "--type", " more", "--wait", "900",
                "--check", "classicrows", "{cmbwmap}"], "cmbw"),
    # DAT-114: a color and an alignment are undo steps of the text: two times Ctrl+Z take only them back, and the text stays.
    ("map-classictrig-textundo", ["--workspace", "classictriggers", "--size", "1900x950", "--click", "1851,114", "--key", "T", "--key", "A", "--type", "display text",
                "--key", "Enter", "--key", "Esc", "--click", "950,308", "--type", "act one", "--key", "Ctrl+A", "--click", "908,476", "--click", "998,476", "--key", "Ctrl+Z", "--key", "Ctrl+Z",
                "--wait", "900", "--check", "classicrows"], "map"),
    # TRG-245: an action by the keyboard only: A, its name, then each value and Enter.
    ("map-classictrig-addkeys", ["--workspace", "classictriggers", "--size", "1500x1000", "--classictrig", "1:1:0", "--key", "A", "--type", "create unit",
                              "--key", "Enter", "--type", "7", "--key", "Enter", "--type", "marine", "--key", "Enter", "--key", "Enter", "--type", "player 2", "--key", "Enter",
                              "--check", "classicrows"], "map"),
    # TRG-187: Create unit with properties: Invincible and Cloaked turned on in the list of its properties, by name.
    ("map-classictrig-props", ["--workspace", "classictriggers", "--size", "1500x1000", "--classictrig", "1:1:0", "--key", "A", "--type", "create unit with",
                               "--key", "Enter", "--key", "Esc", "--click", "1300,360", "--type", "invincible", "--key", "Enter", "--type", "cloaked", "--key", "Enter",
                               "--key", "Esc", "--check", "classicrows"], "map"),
    ("map-classictrig-edits", ["--workspace", "classictriggers", "--key", "T", "--click", "1002,160", "--key", "Ctrl+Z",
                               "--wait", "400"], "map"),
    # TRG-243: Conditions folds with a click on its heading; C opens it again and adds to it. A drag of the list's line makes it wider.
    ("map-classictrig-fold", ["--workspace", "classictriggers", "--size", "1600x950", "--key", "T", "--drag", "368,578-428,578",
                              "--click", "560,256", "--key", "C", "--type", "elapsed time", "--key", "Enter", "--key", "Esc"], "map"),
    # TRG-244: the players' menu: Player 1 and Player 2 ticked (Space), a new trigger is for both; then only Player 1 (Enter): the
    # trigger stays in the list.
    ("map-classictrig-players", ["--workspace", "classictriggers", "--size", "1600x950", "--click", "200,187", "--key", "Down", "--key", "Space",
                                 "--key", "Down", "--key", "Space", "--key", "Esc", "--key", "T",
                                 "--click", "200,187", "--key", "Enter", "--check", "classicrows"], "map"),
    # Dynamic triggers (the title Dynamic triggers on the Classic triggers page): Add trigger, Add action (For
    # each: Player 1 to 8, index N), in it Add action (Create units), its player the repeat's P, its amount 20 + 5 * N;
    # Save as into a new folder (the save builds the blocks); </> shows the code pane. --check dynamic: the page builds 1
    # trigger with 8 actions, the save built it, and the saved map opened again has the same blocks, its classic triggers
    # in memory and 1 more in the file.
    ("map-dyntrig", ["--workspace", "classictriggers", "--click", "240,114", "--click", "150,154", "--click", "480,520",
                     "--type", "For each", "--key", "Enter", "--click", "488,565", "--type", "Create units", "--key", "Enter",
                     "--click", "722,570", "--type", "names", "--key", "Enter", "--click", "489,570", "--key", "Ctrl+A",
                     "--type", "20 + 5 * N", "--key", "Enter", "--key", "Ctrl+Shift+S", "--pick", "{newdir}/dyntrig",
                     "--click", "1538,237", "--check", "dynamic"], "map"),
    # Lists of blocks (docs/dev/PATTERNS.md): a drag by the block (not by its grip), a lost drag, several chosen blocks, and the
    # keys, which go on after an Undo (BLOCK_STEPS below: each input and the order after it).
    ("map-dyntrig-keys", ["--workspace", "classictriggers", "--script", "{script:dynkeys}"], "map"),
    ("map-classictrig-keys", ["--workspace", "classictriggers", "--script", "{script:classickeys}", "{snapmap}"], "map"),
    ("map-briefing-keys", ["--workspace", "briefing", "--script", "{script:briefkeys}"], "map"),
    ("mod-ai-keys", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:2", "--script", "{script:aikeys}"], "data"),
    # Find a block (AIS-70): Ctrl+F lists the labels and blocks; a label, a block in an If by its command's name, and Esc.
    ("mod-ai-find", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:0", "--script", "{script:aifind}"], "data"),
    ("mod-ai-find-list", ["--gamemod", "{newdir}", "--workspace", "aiscripts", "--aiscripts", "demo:2", "--popclick", "1410,167"], "data"),
    # Dynamic triggers, a repeat's actions: Add trigger, a For each with Create units in it, then Show text after
    # the repeat, dragged by its grip into the repeat (before Create units). --check dynamic: 8 x 2 generated actions.
    ("map-dyntrig-repeat", ["--workspace", "classictriggers", "--click", "240,114", "--click", "150,154", "--click", "480,520",
                            "--type", "For each", "--key", "Enter", "--click", "488,565", "--type", "Create units", "--key", "Enter",
                            "--click", "460,658", "--type", "Show text", "--key", "Enter", "--drag", "399,659-440,553", "--wait", "200",
                            "--check", "dynamic"], "map"),
    # Dynamic triggers, For each over unit types: Add trigger, a For each (P in Player 1 to 8), Create units in it, Add
    # a list (the row button of the selected For each) of Unit types (U: the first 8 unit types), and the unit of Create
    # units the loop variable U. </> shows the code pane. --check dynamic: 8 generated actions. map-dyntrig-units-list:
    # then a click on U's items opens the list of unit types with the 8 checked; map-dyntrig-units-kinds: Add list shows
    # the kinds of a list.
] + [
    (name, ["--workspace", "classictriggers", "--click", "240,114", "--click", "150,154", "--click", "480,520",
            "--type", "For each", "--key", "Enter", "--click", "488,565", "--type", "Create units", "--key", "Enter",
            "--click", "1000,525", "--click", "1499,525", "--type", "Unit types", "--key", "Enter", "--click", "545,570", "--type", "names", "--key", "Enter",
            "--wait", "200"] + extra, "map")
    for name, extra in (("map-dyntrig-units", ["--click", "1538,237", "--check", "dynamic"]), ("map-dyntrig-units-list", ["--popclick", "900,525"]),
                        ("map-dyntrig-units-kinds", ["--click", "1300,525", "--popclick", "1499,525"]))
] + [
    # Dynamic triggers: Import a .l file (the file dialog's answer: an example whose locations the map does not have): one
    # LangUMS code block, its text in the field, and LangUMS's error on that block; the page does not build.
    ("map-dyntrig-import", ["--workspace", "classictriggers", "--click", "240,114", "--click", "400,154",
                            "--pick", "{root}/tools/tests/data/langums/examples/d_beacon_minerals.l", "--wait", "300", "--check", "dynamic"], "map"),
    # Dynamic triggers, LangUMS's language as blocks (TRG-141 to TRG-150): Import a .l file (the example
    # tools/tests/data/langums/examples/e_blocks_tour.l: a constant, global variables, unit properties, a function, On map
    # start with Wait, triggers with If, Else, While and Run function), a block in the list (the rows: Definitions at y
    # 224, then WAVE_SIZE, waves, kills, Veteran, spawn_wave, On map start, Triggers, Wave, Bonus, 24 px apart), then </>
    # (the code pane). --check dynamic: the blocks with no code block, and the page builds (with the program runner).
] + [
    (name, DYN_TOUR + ["--click", f"150,{row}", "--click", "1538,237", "--check", "dynamic"], "map")
    for name, row in (("map-dyntrig-tour-trigger", 416), ("map-dyntrig-tour-function", 344), ("map-dyntrig-tour-main", 368),
                      ("map-dyntrig-tour-units", 320))
] + [
    # Dynamic triggers, a timer: Add trigger, its Add action: Start a timer (Timer 1, 30 seconds); </> shows the
    # code pane. --check dynamic: the trigger, the timer's 2 triggers and 5 hyper triggers, no runner (TRG-152).
    ("map-dyntrig-timer", ["--workspace", "classictriggers", "--click", "240,114", "--click", "150,154", "--click", "480,520",
                           "--type", "Start a timer", "--key", "Enter", "--wait", "200", "--click", "1538,237", "--check", "dynamic"], "map"),
    # Dynamic triggers: the tour example needs the program runner, and Player 8 of the map is not in the game: Fix in the
    # status line (TRG-151) makes Player 8 a computer player with a start location. --check dynamic: no Player 8 warning.
    ("map-dyntrig-fixrunner", DYN_TOUR + ["--click", "150,368", "--click", "727,189", "--check", "dynamic"], "map"),
] + [
    # Dynamic triggers: the Definitions category in the list, its New function, then in the function Add action (Show
    # text); Add trigger, its Add action: Run function (the new function). --check dynamic: a function, and a
    # trigger that runs it, direct (no runner triggers).
    ("map-dyntrig-adddef", ["--workspace", "classictriggers", "--click", "240,114", "--click", "150,224", "--click", "438,284",
                            "--click", "480,385", "--type", "Show text", "--key", "Enter", "--click", "150,154",
                            "--click", "480,520", "--type", "Run function", "--key", "Enter", "--click", "1538,237", "--check", "dynamic"], "map"),
    # A shared map's triggers (--collablock: the lock of a collaborative session, TRG-140): read-only, with the reason at
    # the title's right. Classic triggers: Add trigger goes back (the map has no undo step); Dynamic triggers: no
    # commands, and a click where Add a repeat is does nothing.
    ("map-classictrig-shared", ["--collablock", "--workspace", "classictriggers", "--key", "T", "--wait", "400",
                                "--check", "triggerslocked"], "map"),
    ("map-dyntrig-shared", ["--collablock", "--workspace", "classictriggers", "--click", "240,114", "--click", "250,154",
                            "--wait", "300", "--check", "triggerslocked"], "map"),
    # The Files workspace: the search box of the game's sounds, "marine" typed.
    ("map-files-search", ["--workspace", "files", "--click", "240,324", "--type", "marine"], "map"),
    # The Briefing: Add action (the list picker: Text message), then Undo.
    ("map-briefing-add", ["--workspace", "briefing", "--click", "543,166", "--type", "Text message", "--key", "Enter",
                          "--key", "Ctrl+Z"], "map"),
]
# Select on map (core/map_pick.inc; TRG-134 to TRG-139, VIEW-77, VIEW-78, OBJ-100, OBJ-101). PICK_CLASSIC: a new
# location (Location 2), the Classic triggers page (Ctrl+3), Quick add's Create unit, its Location list, "Select on
# the map..." (the Map workspace, the card); then a click on Location 2 sets it (the page and the mode come back), or
# Esc leaves it.
PICK_CLASSIC = ["--mode", "locations", "--drag", "480,280-560,340", "--key", "Ctrl+3", "--key", "Q", "--type", "create unit", "--key", "Enter", "--key", "Esc",
                "--click", "1385,296", "--type", "select on", "--key", "Enter", "--move", "520,310"]
# UNIT_EUD: a new project with one Marine on the map and a trigger that creates Marines, back in the Map workspace.
UNIT_EUD = ["--size", "1600x1000", "--newproject", "{newdir}", "--mode", "units", "--workspace", "triggers", "--trig", "1", "--key", "Ctrl+1",
            "--click", "1430,433", "--click", "900,500", "--key", "Esc", "--key", "Ctrl+3", "--click", "433,169", "--key", "Enter",
            "--click", "900,700", "--type", "q", "--type", "create units", "--key", "Enter", "--wait", "500", "--key", "Ctrl+1"]
# The same in a new project's Triggers workspace (Ctrl+3): two new locations, a new trigger in On map start, Quick add's
# Move a location to a point (act.setloc: a location, and x and y).
PICK_EUD = ["--newproject", "{newdir}", "--mode", "locations", "--workspace", "triggers", "--trig", "1", "--key", "Ctrl+1",
            "--drag", "480,280-560,340", "--drag", "700,500-780,560", "--key", "Ctrl+3", "--click", "433,169", "--key", "Enter",
            "--click", "900,700", "--type", "q", "--type", "move a location to a point", "--key", "Enter"]
CASES += [
    ("map-classictrig-pickloc", PICK_CLASSIC + ["--click", "520,310"], "map"),
    ("map-classictrig-pickloc-esc", PICK_CLASSIC + ["--key", "Esc"], "map"),
    # The location's menu on the map: Copy edges (item 13), then Find in triggers (item 14): the Classic triggers page
    # with Find in triggers that lists only the trigger and the action that use Location 2.
    ("map-locmenu-find", PICK_CLASSIC + ["--click", "520,310", "--key", "Ctrl+1", "--rclick", "520,310:7.1", "--rclick", "520,310:10",
                                         "--check", "clipboard", "--check", "ui"], "map"),
    # A unit's menu on the map, Find unit type in triggers: only the trigger and the action that use its type, on the Classic
    # triggers page and in a project's Triggers workspace. Find unit in triggers (a project): no trigger uses that unit.
    ("map-unitmenu-findtype", ["--size", "1600x1000", "--mode", "units", "--click", "1430,433", "--click", "900,500", "--key", "Esc", "--key", "Ctrl+3",
                               "--key", "T", "--key", "A", "--type", "create unit", "--key", "Enter", "--key", "Esc", "--wait", "500", "--key", "Ctrl+1",
                               "--rclick", "900,500:14", "--check", "ui"], "map"),
    ("data-unitmenu-findtype", UNIT_EUD + ["--rclick", "900,500:15", "--check", "ui"], "data"),
    ("data-unitmenu-find", UNIT_EUD + ["--rclick", "900,500:14", "--check", "ui"], "data"),
    # Dynamic triggers: a trigger's repeat, Add action in it (Create units), its location's list, Select on map...,
    # a click on the map's location testend: the value is testend, back on the Dynamic triggers page.
    ("map-dyntrig-pickloc", ["--workspace", "classictriggers", "--click", "240,114", "--click", "150,154", "--click", "480,520",
                             "--type", "For each", "--key", "Enter", "--click", "488,565", "--type", "Create units", "--key", "Enter",
                             "--click", "640,570", "--type", "select on", "--key", "Enter", "--move", "898,703", "--click", "898,703",
                             "--check", "dynamic"], "map"),
    # The map's menu: Copy position (item 9) puts "x, y" of the click's map point on the clipboard.
    ("map-menu-copypos", ["--mode", "units", "--rclick", "800,400:9", "--check", "clipboard"], "map"),
    # The Triggers workspace: the location of Move a location to a point (Location 1) selected on the map (Location 2;
    # the camera at Location 1 first); its x (the value pop-out's Select on map...) then a point; Ctrl+Z: one undo step
    # gives the old x and y back.
    ("data-trig-pickloc", PICK_EUD + ["--click", "481,377", "--type", "select on", "--key", "Enter", "--move", "1052,745", "--click", "1052,745"], "data"),
    ("data-trig-pickpoint", PICK_EUD + ["--click", "553,377", "--click", "790,572", "--click", "1100,650", "--key", "Ctrl+Z"], "data"),
    # The unit pick's defects: a Marine placed and selected, the Units layer hidden (Ctrl+Shift+L, U), Order one unit to a point's
    # unit selected on the map: the pick shows the units and takes the click (the hidden layer, the unit on the palette);
    # Delete and D (a mode's key) do nothing during it; after it the layer is hidden again and the palette's unit is
    # back.
    ("data-trig-pickunit-hidden", ["--newproject", "{newdir}", "--mode", "units", "--workspace", "triggers", "--trig", "1", "--key", "Ctrl+1",
                                   "--click", "1386,430", "--click", "900,600", "--key", "Ctrl+A", "--key", "Ctrl+Shift+L",
                                   "--key", "U", "--key", "Ctrl+3", "--click", "433,169", "--key", "Enter", "--click", "900,700", "--type", "q",
                                   "--type", "order one unit to a point", "--key", "Enter", "--click", "475,377", "--type", "select on",
                                   "--key", "Enter", "--key", "Del", "--key", "D", "--click", "900,600"], "data"),
]
# Typed text as SDL gives it (--type: SDL_EVENT_TEXT_INPUT; --ime: an input method's composition, SDL_EVENT_TEXT_EDITING)
# in English, Korean, Russian, Chinese and emoji. After each input a "focus:" line says the view with the keyboard, a
# field's text, selection and composition, and whether the input method is on with its area at the caret (the system's
# composition and candidate windows show there). Clipboard: an offscreen run has SDL's own (not the system's).
CASES += [
    # The Files search box: a composition (its caret at its end, then after its first syllable), the commit, more text,
    # Backspace over an emoji, select, copy, paste, select all, cut, paste, then Undo twice.
    ("map-text-input", ["--workspace", "files", "--click", "240,324", "--type", "abc", "--ime", "\u314e", "--ime", "\ud55c",
                        "--ime", "\ud55c\u3131@1", "--type", "\ud55c\uad6d", "--type", " \u041f\u0440\u0438\u0432\u0435\u0442 \u4f60\u597d \U0001f600",
                        "--key", "Backspace", "--key", "Shift+Home", "--key", "Ctrl+C", "--key", "End", "--key", "Ctrl+V",
                        "--key", "Ctrl+A", "--key", "Ctrl+X", "--key", "Ctrl+V", "--key", "Ctrl+Z", "--key", "Ctrl+Z"], "map"),
    # The map's title (Properties) and the Marine's name (Map data > Units: the game text pop-out) in Korean, File > Save
    # as into a folder with a Korean name ({kodir}; the save dialog's answer, --pick: a name without .scx), the tab closed,
    # File > Open of that file: --check names says the title and the name that the map has again.
    ("map-text-korean-save", ["--workspace", "props", "--click", "420,192", "--key", "Ctrl+A", "--ime", "\ubcd1",
                              "--type", "\ubcd1\ubaa9 \uc9c0\ub3c4 \U0001f600", "--click", "30,190", "--click", "474,162",
                              "--ime", "\ub9c8\ub9b0", "--type", "\ub9c8\ub9b0 \ud574\ubcd1", "--key", "Tab", "--key", "Enter",
                              "--key", "Ctrl+Shift+S", "--pick", "{kodir}/\ubcd1\ubaa9 \uc9c0\ub3c4", "--key", "Ctrl+W",
                              "--key", "Ctrl+O", "--pick", "{kodir}/\ubcd1\ubaa9 \uc9c0\ub3c4.scx", "--check", "names"], "map"),
    # Unit properties (a double click on the unit): Tab into a number selects it, so that 50 takes its place; Tab and
    # Shift+Tab go through the fields in order. (The first Tab goes from the Units list's search box to its rows, the
    # second to the owner's list.)
    ("map-dialog-tab", ["--mode", "units", "--click", "825,128:Double", "--key", "Tab", "--key", "Tab", "--key", "Tab", "--type", "50", "--key", "Tab",
                        "--key", "Shift+Tab", "--key", "Escape"], "map"),
    # The main window's Tab order (CHECKS: check_main_tab): from the map, Tab goes round the whole window (86 stops in Units
    # mode: the right side bar, the Log's bar, the menu bar, the tabs, the top bar's parts and the modes, the rail, the left
    # side bar) and back to the map; Shift+Tab goes the same way back; Esc on a part gives the keyboard to the map.
    # (--public: the Tab stops that users have, SHL-150)
    ("map-tab-focus", ["--public", "--mode", "units", "--click", "800,500"] + ["--key", "Tab"] * 100 + ["--key", "Shift+Tab"] * 100 +
     ["--key", "Tab", "--key", "Tab", "--key", "Esc"], "map"),
    # Enter and Space press the part with the focus, and the focus stays on it: Tab from the map to the modes in the top
    # bar (34 stops in Units mode), Enter picks Terrain; Shift+Tab twice (past the Overlays eye) to the top bar's Quick search, Space opens the quick
    # picker, Esc closes it, and Esc on Quick search gives the keyboard to the map (CHECKS: check_tab_press).
    ("map-tab-press", ["--public", "--mode", "units", "--click", "800,500"] + ["--key", "Tab"] * 34 + ["--key", "Enter"] + ["--key", "Shift+Tab"] * 2 + [
                       "--key", "Space", "--key", "Esc", "--key", "Esc"], "map"),
    # The save question (msgbox::ask: Save, Do not save, Cancel) after a change and Ctrl+W: Tab and Shift+Tab move the
    # focus between the buttons, round again at the ends; Enter presses Cancel (the tab stays); the second time, Tab to
    # Do not save and Space close the tab (CHECKS: check_message_tab).
    ("map-message-tab", ["--mode", "units", "--click", "825,128", "--key", "Del", "--key", "Ctrl+W", "--key", "Tab", "--key", "Tab",
                         "--key", "Tab", "--key", "Shift+Tab", "--key", "Enter", "--key", "Ctrl+W", "--key", "Tab", "--key", "Space"], "map"),
    # The dialogs: Tab goes round all their controls and comes back to the first; Shift+Tab goes back (CHECKS:
    # check_dialog_cycle). Unit properties, Location properties, the text prompt (F2: Rename location), Program
    # options (Ctrl+,) and Report feedback (Tab from the map to the top bar's Report feedback, then Enter).
    # The Inspector (OBJ-115, OBJ-116): with nothing selected the map; one unit's hit points and two undos; the resources of
    # every unit that has them, in one step; a location's name and edge; the doodads and the terrain selection.
    ("map-inspector-units", ["--script", "{script:inspunits}"], "map"),
    ("map-inspector-location", ["--script", "{script:insploc}"], "map"),
    # A typed value goes into the map when a panel's tab is clicked, and when the map is saved.
    ("map-inspector-flush", ["--script", "{script:inspflush}"], "map"),
    ("map-inspector-doodads", ["--script", "{script:inspdoodads}"], "map"),
    # Edit properties (OBJ-125): a location's window (Tab goes round in it, Esc closes it), then with nothing selected the
    # Map properties page. Doodads have no such button (map-inspector-doodads).
    ("map-inspector-edit", ["--script", "{script:inspedit}"], "map"),
    # The side bars' panels (SHL-151): a drag of a tab to the other side's lower third, to an upper third and into a group's
    # tabs; the minimap and the Inspector float and come back; Duplicate; the menu's Fold; a narrow window folds a side, its
    # icon opens it over the map and a press on the map closes it (SHL-152).
    ("map-dock-move", ["--script", "{script:dockmove}"], "map"),
    ("map-dock-float", ["--script", "{script:dockfloat}"], "map"),
    ("map-dock-copy", ["--script", "{script:dockcopy}"], "map"),
    # Three groups in a low window: what has no room in a group is not shown (it lay over the group under it).
    ("map-dock-low", ["--size", "1600x700", "--script", "{script:docklow}"], "map"),
    ("map-dock-fold", ["--size", "700x600", "--script", "{script:dockfold}"], "map"),
    # The selection bar (VIEW-99): its buttons for a unit, Select same type, its player menu's owner, Delete; off with
    # the tool that places.
    ("map-selection-bar", ["--script", "{script:selbar}"], "map"),
    ("map-unitprops-cycle", ["--mode", "units", "--click", "825,128:Double"] + ["--key", "Tab"] * 40 + ["--key", "Shift+Tab"] * 3 +
     ["--key", "Esc"], "map"),
    ("map-locprops-cycle", ["--mode", "locations", "--drag", "520,640-600,700", "--key", "Enter"] + ["--key", "Tab"] * 40 +
     ["--key", "Shift+Tab"] * 3 + ["--key", "Esc"], "map"),
    ("map-prompt-cycle", ["--mode", "locations", "--drag", "520,640-600,700", "--key", "F2"] + ["--key", "Tab"] * 8 +
     ["--key", "Shift+Tab"] * 3 + ["--key", "Esc"], "map"),
    ("map-options-cycle", ["--key", "Ctrl+,"] + ["--key", "Tab"] * 60 + ["--key", "Shift+Tab"] * 3 + ["--key", "Esc"], "map"),
    # Program options: Ctrl+Tab and Ctrl+Shift+Tab go to the next tab and back, and the keyboard goes to the tab strip
    # (not to a hidden option of the tab before).
    ("map-options-ctrltab", ["--key", "Ctrl+,", "--key", "Tab", "--key", "Tab", "--key", "Ctrl+Tab", "--key", "Ctrl+Shift+Tab",
                             "--key", "Esc"], "map"),
    ("map-feedback-cycle", ["--public", "--mode", "units", "--click", "800,500"] + ["--key", "Tab"] * 41 + ["--key", "Enter"] +
     ["--key", "Tab"] * 14 + ["--key", "Shift+Tab"] * 3 + ["--key", "Esc"], "map"),
    # The Triggers tree takes typed letters (type-ahead) after a text field of the window had the keyboard: New trigger
    # (its name's field), Enter, then "o" goes to On every trigger cycle.
    ("data-tree-typeahead", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169",
                             "--key", "Enter", "--wait", "1200", "--type", "o"], "data"),
    # The file and folder dialogs as the program asks for them (--pick: none shows, each is canceled): Add script (a
    # save dialog in the project's scripts folder, new.eps) and Open project (in the projects' folder, its path ending
    # with a separator: else the dialogs of Windows and macOS take the folder's name as the file's).
    ("data-file-dialogs", ["--newproject", "{newdir}", "--command", "project.addscript", "--command", "project.open"], "data"),
    # The Assets workspace in an EUD project: the Music and Dot images lists empty, then with a track ({musicwav}, a WAV of
    # 3 seconds) and a dot image ({dotpng}, 16 x 12 pixels in the dot colors) that File > Project > Add music and Add dot
    # images bring in, the same in the light theme and at 200 %; then Edit > Undo takes the dot image out again (the lists'
    # own undo step), and Edit > Redo puts it back.
    ("assets-media-empty", ["--newproject", "{newdir}", "--workspace", "files"], "data"),
    # The Elements workspace with no element, its New element menu, and with {dotpng} from it: the dots are
    # made in the background (with the art of StarCraft: Remastered; without it, the page says why not). Undo takes the
    # picture out again.
    ("elements-empty", ["--newproject", "{newdir}", "--workspace", "elements"], "data"),
    ("elements-empty-card", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "740,310"], "data"),
    ("elements-new-list", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121"], "data"),
    ("elements-new-text", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick7", "--click", "1530,115"], "data"),
    ("elements-new-icon", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick8"], "data"),
    ("elements-new-menu", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick0", "--click", "1530,115"], "data"),
    # The triggers of a shop: the one of the button Close hides the shop.
    ("elements-new-shop", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick2", "--click", "1530,115"], "data"),
    ("assets-pictures", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick10", "--pick", "{dotpng}"] +
                        ["--wait", "2000"] * 10, "data"),
    ("assets-pictures-pixels", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick10", "--pick", "{dotpng}", "--click", "1510,160"] +
                               ["--wait", "2000"] * 5, "data"),
    ("assets-pictures-undo", ["--newproject", "{newdir}", "--workspace", "elements", "--click", "150,121:Pick10", "--pick", "{dotpng}",
                              "--wait", "1500", "--key", "Ctrl+Z", "--wait", "500"], "data"),
    ("assets-media-lists", ["--newproject", "{newdir}", "--command", "project.addmusic", "--pick", "{musicwav}", "--command", "project.adddots",
                            "--pick", "{dotpng}"], "data"),
    # (the All files tab of that project: the map's files only; the music's and dot images' buttons do not show)
    ("assets-media-allfiles", ["--newproject", "{newdir}", "--command", "project.addmusic", "--pick", "{musicwav}", "--command", "project.adddots",
                               "--pick", "{dotpng}", "--workspace", "files", "--click", "280,115"], "data"),
    ("assets-media-lists-light", ["--newproject", "{newdir}", "--theme", "light", "--command", "project.addmusic", "--pick", "{musicwav}",
                                  "--command", "project.adddots", "--pick", "{dotpng}"], "data"),
    ("assets-media-lists-scale2", ["--newproject", "{newdir}", "--scale", "2", "--size", "3200x2000", "--command", "project.addmusic", "--pick",
                                   "{musicwav}", "--command", "project.adddots", "--pick", "{dotpng}"], "data"),
    # Files with Korean names (UTF-8 paths, {komusicwav} and {kodotpng}): the rows and the preview, with no narrow path.
    ("assets-media-korean", ["--newproject", "{newdir}", "--command", "project.addmusic", "--pick", "{komusicwav}", "--command", "project.adddots",
                             "--pick", "{kodotpng}"], "data"),
    ("assets-media-undo", ["--newproject", "{newdir}", "--command", "project.addmusic", "--pick", "{musicwav}", "--command", "project.adddots",
                           "--pick", "{dotpng}", "--command", "edit.undo"], "data"),
    ("assets-media-redo", ["--newproject", "{newdir}", "--command", "project.addmusic", "--pick", "{musicwav}", "--command", "project.adddots",
                           "--pick", "{dotpng}", "--command", "edit.undo", "--command", "edit.redo"], "data"),
]


# With no game data and no map (as on GitHub's machines): the Files workspace's search box takes Korean and Japanese
# compositions (each shows in the field, not in its text, until the commit), and emoji (one Backspace removes one).
CASES += [
    ("text-input-cjk", ["--noinstall", "--workspace", "files", "--click", "240,324", "--type", "abc", "--ime", "\u314e", "--ime", "\ud55c",
                        "--ime", "\ud55c\u3131@1", "--type", "\ud55c\uad6d", "--ime", "\u306b", "--ime", "\u306b\u307b\u3093",
                        "--ime", "\u65e5\u672c@1", "--type", "\u65e5\u672c\u8a9e", "--type", " \U0001f600\U0001f3ae", "--key", "Backspace"], ""),
]


# The release-candidate fixes: what is kept when StarDraft 2 ends, what a Save writes, Undo, the pop-outs.
CASES += [
    # Quit with a changed map in a tab that is not the active one (a new project's tab is active): the map's tab asks
    # (sdl_menus.inc: confirmQuit), and the program does not end (the box closes with no answer: Cancel).
    ("map-quit-tabs", ["--newproject", "{newdir}", "--script", "{script:quittabs}"], "map"),
    # Save as with the Properties page's title still being typed (no wait for its timer): the file has the title (the
    # tab closes with no question, and the map that opens again has it).
    ("map-save-typing", ["--workspace", "props", "--click", "420,192", "--key", "Ctrl+A", "--type", "Typed title", "--key", "Ctrl+Shift+S",
                         "--pick", "{out}/typed.scx", "--key", "Ctrl+W", "--key", "Ctrl+O", "--pick", "{out}/typed.scx", "--check", "names"], "map"),
    # The Briefing's text being typed in a saved map, then quit: the map has a change, so the quit asks.
    ("map-briefing-quit", ["--pick", "{out}/brief.scx", "--script", "{script:briefquit}"], "map"),
    # File > Save of a map in a folder named Program Files that StarDraft can write to (GitHub #148) saves the map in
    # place: no second save dialog. (Save asks for another place only when the folder does not take a new file.)
    ("map-program-files", ["--mode", "units", "--key", "Ctrl+Shift+S", "--pick", "{pfdir}/pf.scx", "--key", "Ctrl+A", "--key", "Del",
                           "--box", "1", "--key", "Ctrl+S"], "map"),
    # A map without start locations (a new project's sample map) on Save as: the question names what is missing and offers
    # Place them, Save anyway or Cancel (confirmStartLocations). --box n answers it (0 Place them, 1 Save anyway, 2 Cancel).
    # Cancel: no file dialog and no save. Place them: the two start locations go on the map (one undo step, the state's
    # units count goes from 0 to 2), then the Save as dialog takes the file. Save anyway: the file, with no start location.
    ("map-save-start-cancel", ["--newproject", "{newdir}", "--key", "Ctrl+Shift+S", "--box", "2"], "map"),
    ("map-save-start-place", ["--newproject", "{newdir}", "--key", "Ctrl+Shift+S", "--box", "0", "--pick", "{out}/placed.scx",
                              "--key", "Ctrl+Z"], "map"),
    ("map-save-start-anyway", ["--newproject", "{newdir}", "--key", "Ctrl+Shift+S", "--box", "1", "--pick", "{out}/anyway.scx"], "map"),
    # The same question as a picture (--dialog message:start): the three buttons and the list of what is missing.
    ("map-save-start-dialog", ["--newproject", "{newdir}", "--dialog", "message:start"], "map"),
    # Save as answers while the program waits (--pick defer:): a tab switch in that time does nothing, and the answer
    # saves the map that asked (not the other tab's map).
    ("map-saveas-tab", ["--newproject", "{newdir}", "--pick", "defer:{out}/asked.scx", "--script", "{script:saveastab}"], "map"),
    # Ctrl+Z while the mouse button still paints terrain does nothing; one Undo after the stroke takes all of it back.
    ("map-undo-midstroke", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "B", "--drag", "520,650-640,690:Undo", "--key", "Ctrl+Z"], "map"),
    # Undo back to the map as it was opened: no change (no "*"); Redo: a change again.
    ("map-undo-saved", ["--mode", "units", "--click", "1386,429", "--click", "700,650", "--key", "Ctrl+Z", "--key", "Ctrl+Y"], "map"),
    # A unit deleted, another selected, Undo: the selection is still that other unit (not the unit that came back).
    ("map-undo-selection", ["--mode", "units", "--click", "825,128", "--key", "Del", "--click", "1240,580", "--key", "Ctrl+Z"], "map"),
    # A unit placed, then the Properties page's title typed and Edit > Undo at once: Undo takes the title back (the page
    # does not put it in again after the Undo), and the unit stays.
    ("map-props-typing-undo", ["--script", "{script:propsundo}", "--check", "names"], "map"),
    # Data: a Players setting (Can build), then a unit placed in Map, then Ctrl+Z in Data: the unit stays (Data's Undo
    # does not take back a Map edit that it cannot show).
    ("data-map-undo", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--script", "{script:datamapundo}"], "data"),
    # Edit > Undo history (Ctrl+Shift+H): four map edits (two Marines placed, a mineral field deleted, all the units
    # deleted), each with its name in the list (the newest at the top); a pick of the second step goes back two steps
    # (the map is the map after that step), a pick of the newest step goes forward again; then Ctrl+Z says the step's
    # name in the status bar. The script's "history" lines give the list, the steps to redo and the map's hash.
    ("map-undo-history", ["--script", "{script:undohistory}"], "map"),
    # Edit > Map history: Keep history on, edits of units and terrain, then the window with its entries, an
    # older one chosen; Enter restores it (a new entry, one undo step); Ctrl+Z takes that entry out again.
    # The features of 1.0 (SHL-150): in this build, and as a public one before 1.0 (its commands do nothing).
    ("map-dev-features", ["--check", "devfeatures"], "map"),
    ("map-public", ["--public", "--immersive", "2", "--script", "{script:public}", "--check", "devfeatures"], "map"),
    ("dialog-options-public-theme", ["--public", "--theme", "dominion", "--dialog", "options:1", "--size", "720x480", "--check", "devfeatures"], ""),
    # A mod's folder, a map with a mod and the menus of mods in a public build: as in the others.
    ("mod-public", ["--public", "--gamemod", "{root}/tools/tests/data/light-mod", "--check", "devfeatures"], "data"),
    ("map-mod-public", ["--public", "--mapmod", "{root}/tools/tests/data/light-mod", "--check", "devfeatures"], "map"),
    # The start page of a public build: it has the card of mods.
    ("start-public", ["--public", "--check", "devfeatures"], "data"),
    ("dialog-options-public", ["--public", "--dialog", "options:1", "--size", "720x480", "--check", "devfeatures"], ""),
    ("map-dialog-history-off", ["--dialog", "maphistory"], "map"),
    # (a map with no history: the window's Keep history begins one)
    ("map-history-keep", ["--script", "{script:maphistorykeep}", "--check", "maphistory"], "map"),
    ("map-dialog-history", ["--dialog", "maphistory:12"], "map"),
    ("map-dialog-history-older", ["--dialog", "maphistory:3"], "map"),
    ("map-history", ["--script", "{script:maphistory}", "--check", "maphistory"], "map"),
    ("map-history-restore", ["--script", "{script:maphistory}", "--key", "Down", "--key", "Down", "--key", "Enter", "--key", "Enter", "--check", "maphistory"], "map"),
    ("map-history-restore-undo", ["--script", "{script:maphistory}", "--key", "Down", "--key", "Down", "--key", "Enter", "--key", "Enter", "--key", "Ctrl+Z", "--check", "maphistory"], "map"),
    # The same in the Data workspace (Hit points, then Shield enable twice: three steps of the Marine) and in the
    # Triggers workspace (a new trigger, an action added, its amount, the action deleted): the list has those steps,
    # and a jump back and forward gives the entry and the trigger as after that step.
    ("data-undo-history", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--script", "{script:dataundohistory}"], "data"),
    # Data's history with a Map edit between two Players edits: Hit points (a data step), a Players setting, a unit
    # placed in Map, the Players setting again. Data's Ctrl+Z takes the last Players setting and then Hit points (not
    # the Map edit, and not the first Players setting): the list has those two steps only; a pick of Hit points goes
    # back one step, and the Hit points value stays.
    ("data-map-undo-history", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--script", "{script:datamaphistory}"], "data"),
    ("data-triggers-undo-history", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--script", "{script:trigundohistory}"], "data"),
    # The Triggers' value pop-out: Insert value's picker, a click on its row: the value pop-out stays open and takes it.
    ("data-value-insert", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169", "--click", "460,371",
                           "--type", "Display text", "--key", "Enter", "--click", "498,377", "--click", "568,656", "--type", "player's name",
                           "--click", "556,773", "--click", "996,659"], "data"),
    # Check for updates: a release published before this build's commit is not newer (a CI build of a later commit is
    # never offered an older release); a token that GitHub refuses (expired) gets the release without it.
    ("update-release-older", ["--check", "release:{releaseold}"], ""),
    ("update-release-token", ["--check", "release-token:{release}"], ""),
    # GitHub lists the drafts (the symbols of each release) first: a page of drafts only does not end the search.
    ("update-release-drafts", ["--check", "release-drafts:{release}"], ""),
    # The HTML view (core/html_view.h) on a page on disk ({htmlpage}: HTML_PAGE and its image): headings, lists, a
    # table, code, an image and links, laid out in a scroll view (the laid-out height, the image, each link's box).
    ("html-view", ["--dialog", "html:{htmlpage}", "--size", "640x520"], ""),
    ("html-view-light", ["--dialog", "html:{htmlpage}", "--size", "640x520", "--theme", "light"], ""),
    # A long page ({htmllong}) that has more lines at the width with the scroll bar than without it: it scrolls to its end.
    ("html-view-long", ["--dialog", "html:{htmllong}", "--size", "640x520"], ""),
    # The release notes window (core/views_changelog.inc) for the newest release ({release}: RELEASE_JSON, with its
    # notes as GitHub's body_html; no network): the notes, Install or Download where this build can, Open on GitHub.
    # -offline: no answer and no kept copy (GitHub cannot be reached): a line and Open on GitHub. The top bar's Update
    # shows the newer release ({release} is newer than every build).
    ("changelog", ["--release", "{release}", "--dialog", "changelog"], ""),
    ("changelog-light", ["--release", "{release}", "--dialog", "changelog", "--theme", "light"], ""),
    ("changelog-offline", ["--dialog", "changelog:offline"], ""),
    # The links: the hand on each; the pull request opens in the browser, the release before opens in the window.
    ("changelog-links", ["--release", "{release}", "--dialog", "changelog:links"], ""),
    ("update-topbar", ["--release", "{release}"], ""),
    # StarDraft asks to update by itself (SVC-129): when it asks (at the start, after a time away, then not for a day), and
    # the question in the picture, answered with Not now; the ways of Windows (install) and of macOS and Linux (download).
    ("update-ask", ["--release", "{release}", "--box", "1", "--check", "update-ask:install"], ""),
    ("update-ask-download", ["--release", "{release}", "--box", "1", "--check", "update-ask:download"], ""),
    # The help window (core/views_help.inc; the pages of docs/help, built into the program by tools/help_build.py): the
    # index with the list of the pages; a page at a place (units.dat's Hit points: scrolled to its heading); the search's
    # list; the light theme; and --check helplinks: a link to another page opens it in the window, Back, a row of the
    # list, the search's first row, and Send feedback about this page names the page.
    ("help-index", ["--dialog", "help"], ""),
    ("help-page", ["--dialog", "help:units-dat#hit-points"], ""),
    ("help-search", ["--dialog", "help:search:cooldown"], ""),
    ("help-light", ["--dialog", "help:getting-started", "--theme", "light"], ""),
    ("help-links", ["--check", "helplinks"], ""),
    # Help > Documentation's key, F1, with no field: the index. In the Data workspace: F1 after a click on the label of
    # Sight range opens units.dat's page at Sight range; a click on the help icon of the row under the mouse (Hit points)
    # opens its place. The Data form shows the converted values after the raw values (stardraft/dat_units.h).
    ("help-f1-start", ["--key", "F1"], ""),
    # The Help workspace (Ctrl+7: the side bar's last item on a classic map, Help), Q: the quick picker of the help's sections; "sight range" and Enter.
    # The help: Ctrl+Z changes nothing in the map that does not show (GitHub 384).
    ("map-help-no-undo", ["--script", "{script:helpnoundo}"], "map"),
    ("map-help-quick", ["--key", "Ctrl+7", "--key", "Q", "--type", "sight range", "--key", "Enter"], "map"),
    # A condition's NOT button: New trigger, its Always selected, NOT: it goes inside a Not block.
    ("data-triggers-not", ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169", "--key", "Enter",
                           "--wait", "600", "--click", "900,232", "--click", "1467,242"], "data"),
    ("data-help-f1", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "420,531", "--key", "F1"], "data"),
    ("data-help-icon", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--click", "420,245", "--click", "529,245"], "data"),
    ("data-form-units-converted", ["--newproject", "{newdir}", "--workspace", "data", "--data", "units:0", "--check", "dataform"], "data"),
    ("data-form-flingy-converted", ["--newproject", "{newdir}", "--workspace", "data", "--data", "flingy:0", "--check", "dataform"], "data"),
]


INPUT_START = re.compile(r"^(key|type|ime|click|wait) (.*?): (?:\d+ units|no map)")
FOCUS_LINE = re.compile(r'^  focus: (.+?) at (-?\d+),(-?\d+) "(.*?)"(?: selected (\d+)-(\d+) composing "(.*)"; input method (on|off) at '
                        r'.* (\(yes\)|\(WRONG\)))?$')


def focus_lines(output):
    """The focus line after each input: [(input, kind, text, (selection start, end) or None, composition)]."""
    out, last = [], None
    for line in output.splitlines():
        m = INPUT_START.match(line)
        if m:
            last = m.group(1) + " " + m.group(2)
        m = FOCUS_LINE.match(line)
        if m and last:
            sel = (int(m.group(5)), int(m.group(6))) if m.group(5) else None
            out.append((last, m.group(1), m.group(4), sel, m.group(7)))
    return out


def expect_focus(output, want):
    """None when the focus lines are `want`: [(input, text, selection or None, composition or None)] in order."""
    got = focus_lines(output)
    if len(got) != len(want):
        return f"{len(got)} focus lines, not {len(want)}: {got}"
    for (inp, kind, text, sel, comp), (w_inp, w_text, w_sel, w_comp) in zip(got, want):
        if inp != w_inp or text != w_text or (w_sel is not None and sel != w_sel) or (w_comp is not None and comp != w_comp):
            return f"{inp}: {kind} \"{text}\" selected {sel} composing \"{comp}\" (not \"{w_text}\" {w_sel} \"{w_comp}\")"
    return None


def check_text_input(output):
    """The composition shows in the field (not in its text) with the input method's area at the caret; the commit, the
    keys, the clipboard and Undo give the texts in order."""
    first = "abc\ud55c\uad6d \u041f\u0440\u0438\u0432\u0435\u0442 \u4f60\u597d "
    end = 18 if sys.platform == "win32" else 17  # (the places count wchar_t: UTF-16 on Windows, there the emoji is two)
    return expect_focus(output, [
        ("type abc", "abc", (3, 3), ""),
        ("ime \u314e", "abc", (3, 3), "\u314e"),
        ("ime \ud55c", "abc", (3, 3), "\ud55c"),
        ("ime \ud55c\u3131@1", "abc", (3, 3), "\ud55c\u3131"),
        ("type \ud55c\uad6d", "abc\ud55c\uad6d", (5, 5), ""),
        ("type  \u041f\u0440\u0438\u0432\u0435\u0442 \u4f60\u597d \U0001f600", first + "\U0001f600", (end, end), ""),
        ("key Backspace", first, (16, 16), ""),  # (the emoji: one Backspace)
        ("key Shift+Home", first, (0, 16), ""),
        ("key Ctrl+C", first, (0, 16), ""),
        ("key End", first, (16, 16), ""),
        ("key Ctrl+V", first + first, (32, 32), ""),
        ("key Ctrl+A", first + first, (0, 32), ""),
        ("key Ctrl+X", "", (0, 0), ""),
        ("key Ctrl+V", first + first, (32, 32), ""),
        ("key Ctrl+Z", "", (0, 0), ""),
        ("key Ctrl+Z", first + first, None, ""),
    ])


def check_text_cjk(output):
    """Korean and Japanese compositions show in the field until the commit; one Backspace removes one emoji. (The
    caret's place counts the text's wchar_t: UTF-16 units on Windows, where an emoji is two; elsewhere code points.)"""
    ko, ja = "abc\ud55c\uad6d", "abc\ud55c\uad6d\u65e5\u672c\u8a9e"
    emoji = 2 if sys.platform == "win32" else 1
    return expect_focus(output, [
        ("type abc", "abc", (3, 3), ""),
        ("ime \u314e", "abc", (3, 3), "\u314e"),
        ("ime \ud55c", "abc", (3, 3), "\ud55c"),
        ("ime \ud55c\u3131@1", "abc", (3, 3), "\ud55c\u3131"),
        ("type \ud55c\uad6d", ko, (5, 5), ""),
        ("ime \u306b", ko, (5, 5), "\u306b"),
        ("ime \u306b\u307b\u3093", ko, (5, 5), "\u306b\u307b\u3093"),
        ("ime \u65e5\u672c@1", ko, (5, 5), "\u65e5\u672c"),
        ("type \u65e5\u672c\u8a9e", ja, (8, 8), ""),
        ("type  \U0001f600\U0001f3ae", ja + " \U0001f600\U0001f3ae", (9 + 2 * emoji, 9 + 2 * emoji), ""),
        ("key Backspace", ja + " \U0001f600", (9 + emoji, 9 + emoji), ""),
    ])


def check_release(output):
    """None when Check for updates found the release of the answer (RELEASE_JSON): its title, commit and page, this
    system's download, and what it does with it: a release build installs it (Windows) or opens the disk image (macOS),
    an AppImage opens the new AppImage, a Flatpak tells that the package manager updates it, and a build made here (not
    in a package) opens the release page."""
    if not re.search(r'^release: "StarDraft 2 - v9\.9\.9\.9 \(build 0123abc\)", commit 0123abc, page https://github\.com/.*/releases/tag/v9\.9\.9\.9\r?$',
                     output, re.M):
        return "no release line with the title, the commit and the page"
    want = RELEASE_DOWNLOADS.get(sys.platform if sys.platform in ("win32", "darwin") else "linux")
    m = re.search(r"^release: this system's download \((\S+)\) (\S+)\r?$", output, re.M)  # (Windows: the lines end in \r\n)
    if not m or not m.group(2).endswith("/" + want):
        return f"this system's download is not {want}: {m.group(0) if m else 'no line'}"
    m = re.search(r"^release: newer yes, a release build (yes|no), packaged (none|AppImage|Flatpak), Check for updates: (.*?)\r?$", output, re.M)
    if not m:
        return "no line of what Check for updates does (or the release is not newer)"
    release, packaged, does = m.group(1) == "yes", m.group(2), m.group(3)
    page = "opens https://github.com/stardraft-editor/stardraft/releases/tag/v9.9.9.9"
    if packaged == "AppImage":
        expect = "opens " + RELEASE_DOWNLOAD + want
    elif packaged == "Flatpak":
        expect = "says that the package manager updates it"
    elif not release:
        expect = page
    elif sys.platform == "darwin":
        expect = "opens " + RELEASE_DOWNLOAD + want
    else:
        expect = None  # (a release build on Windows: it installs it, or opens the page when the file has another name)
    if expect and does != expect:
        return f"packaged {packaged}, a release build {m.group(1)}: Check for updates {does}, not {expect}"
    if not expect and does not in ("installs it", page):
        return f"a release build: Check for updates {does}"
    return None


def check_soak_nodata(output):
    """None when each time over of the session with no map printed the memory (each system says it) and the bitmaps
    with a texture stayed as many."""
    stats = re.findall(r"^stats: loop (\d+), .*?working set ([-\d.]+) MB .*?, (\d+) bitmaps ", output, re.M)
    if len(stats) < 2:
        return f"{len(stats)} stats lines, not 2 or more"
    if any(float(ws) <= 0 for _, ws, _ in stats):
        return "a stats line has no memory (the system did not say)"
    if int(stats[-1][2]) > int(stats[0][2]):
        return f"the bitmaps went up from {stats[0][2]} to {stats[-1][2]}"
    return None


def check_korean_save(output):
    """The title and the unit's name typed in Korean (with an emoji) are the map's again after Save as into a folder with
    a Korean name and File > Open of that file; the save dialog asked for a StarCraft map."""
    title, unit = "\ubcd1\ubaa9 \uc9c0\ub3c4 \U0001f600", "\ub9c8\ub9b0 \ud574\ubcd1"
    if not re.search(r"^dialog: save, title \"\", filters StarCraft( 1\.16\.1|: Remastered) maps \(scx;scm\)", output, re.M):
        return "no save dialog for a StarCraft map"
    m = re.search(r'^names: map "([^"]*)"', output, re.M)
    if not m or not m.group(1).endswith("\ubcd1\ubaa9 \uc9c0\ub3c4.scx") or "\ud55c\uad6d" not in m.group(1):
        return f"the map that opened: {m.group(1) if m else 'none'}"
    if f'names: title "{title}" (utf-8)' not in output:
        return "the title is not the one typed"
    if f'names: unit 0 "{unit}" (utf-8)' not in output:
        return "the Marine's name is not the one typed"
    return None


# The kinds of the main window's views in Tab's order from the menu bar, in Units mode (side bars: Terrain at the left,
# Units at the right). A view with parts of its own is one entry for all its parts. The left side bar's search row: its
# search box is no Tab stop (the other panel's keys go to the active one: sdl_panels.inc OtherSearchRow), its pie
# palette button ("view") and View are.
MAIN_TAB_KINDS = ["menu bar", "tabs", "top bar", "modes", "top bar", "rail", "panel tabs", "minimap", "panel tabs", "tool strip", "view", "button", "palette", "map",
                  "panel tabs", "tool strip", "dropdown", "text field", "view", "button", "palette", "panel tabs", "button", "log", "view"]  # (the last: Timeline, in the Log's bar)


def check_main_tab(output):
    """Tab goes round the main window in the order of the screen (MAIN_TAB_KINDS) and back to the map; Shift+Tab goes
    the same way back; Esc on a part gives the keyboard to the map."""
    got = [(inp, kind, text) for inp, kind, text, _, _ in focus_lines(output)]
    fwd = [(k, t) for i, k, t in got if i.startswith("key Tab")][:100]
    back = [(k, t) for i, k, t in got if i.startswith("key Shift+Tab")]
    if len(fwd) != 100 or len(back) != 100:
        return f"{len(fwd)} Tab and {len(back)} Shift+Tab focus lines, not 100 each"
    if ("map", "Map") not in fwd:
        return f"Tab did not come back to the map: {fwd}"
    cycle = [("map", "Map")] + fwd[:fwd.index(("map", "Map"))]
    for i, item in enumerate(fwd):  # (round again after the map)
        if item != cycle[(i + 1) % len(cycle)]:
            return f"Tab {i + 1}: {item}, not {cycle[(i + 1) % len(cycle)]} (the second time round)"
    pos = 100 % len(cycle)
    for i, item in enumerate(back):
        pos = (pos - 1) % len(cycle)
        if item != cycle[pos]:
            return f"Shift+Tab {i + 1}: {item}, not {cycle[pos]}"
    start = next((i for i, (k, _) in enumerate(cycle) if k == "menu bar"), None)
    if start is None:
        return "Tab did not go to the menu bar"
    kinds = []
    for k, _ in cycle[start:] + cycle[:start]:
        if not kinds or kinds[-1] != k:
            kinds.append(k)
    if kinds != MAIN_TAB_KINDS:
        return f"the order is {kinds}, not {MAIN_TAB_KINDS}"
    if got[-1][0] != "key Esc" or got[-1][1] != "map":
        return f"Esc: {got[-1]} (not the map)"
    return None


def check_tab_press(output):
    """Enter on the mode Terrain picks it and the focus stays there; Space on Quick search opens the quick picker; Esc
    gives the keyboard to the map."""
    got = focus_lines(output)
    enter = next((g for g in got if g[0] == "key Enter"), None)
    if not enter or enter[1] != "modes" or enter[2] != "Terrain":
        return f"Enter: {enter} (not on the mode Terrain)"
    if not re.search(r"^key Enter:.*\n  state: [^\n]*mode=Terrain", output, re.M):
        return "Enter on Terrain did not pick Terrain mode"
    backs = [g for g in got if g[0] == "key Shift+Tab"]  # (the last: past the Overlays eye)
    back = backs[-1] if backs else None
    if not back or back[1] != "top bar" or not back[2].startswith("Quick search"):
        return f"Shift+Tab: {back} (not on Quick search)"
    space = next((g for g in got if g[0] == "key Space"), None)
    if not space or space[1] != "text field":
        return f"Space on Quick search: {space} (the quick picker's search field does not have the keyboard)"
    if got[-1][0] != "key Esc" or got[-1][1] != "map":
        return f"Esc: {got[-1]} (not the map)"
    return None


def check_message_tab(output):
    """The save question's buttons: Tab and Shift+Tab move the focus round them; Enter on Cancel keeps the tab; Space
    on Do not save closes it."""
    got = [(i, k, t) for i, k, t, _, _ in focus_lines(output)]
    want = [("key Tab", "message box", "Do not save"), ("key Tab", "message box", "Cancel"), ("key Tab", "message box", "Save"),
            ("key Shift+Tab", "message box", "Cancel"), ("key Tab", "message box", "Do not save")]
    boxed = [g for g in got if g[1] == "message box"]
    if boxed != want:
        return f"the message box's focus: {boxed}, not {want}"
    if len(re.findall(r"^question: Save changes to the map\?", output, re.M)) != 2:
        return "Ctrl+W did not ask two times (Enter on Cancel did not keep the tab)"
    tabs, after = [], False  # (the tabs in the lines of each Ctrl+W)
    for line in output.splitlines():
        if line.startswith("key "):
            after = line.startswith("key Ctrl+W:")
        m = re.search(r" tabs=(\S+)", line) if after and line.startswith("  ui: ") else None
        if m:
            tabs.append(m.group(1))
    if len(tabs) < 2 or tabs[0] != "1/1" or tabs[-1] != "0/0":
        return f"the tabs after each Ctrl+W: {tabs} (not 1/1, then 0/0)"
    return None


def check_options_ctrltab(output):
    """None when Ctrl+Tab and Ctrl+Shift+Tab put the keyboard on the list of tabs at the next tab and back."""
    got = {inp: (kind, text) for inp, kind, text, _, _ in focus_lines(output)}
    for key, tab in (("key Ctrl+Tab", "Appearance"), ("key Ctrl+Shift+Tab", "General")):
        if got.get(key) != ("tab list", tab):
            return f"{key}: focus {got.get(key)}, not the list of tabs at {tab!r}"
    return None


def check_isom_rules(output):
    """None when the editor shows the terrain complete (the repaired drafts: the template's tiles where the row had none)
    and the palette's tile goes into the rect that was clicked."""
    if "isom rules: Structure (Halfsphalt), 16 null, 16 holes in the examples" not in output or "20 of 36 rects done, 0 borrowed" not in output:
        return "the terrain does not open with its 16 NULL rects (16 holes in the example, 20 of 36 done)"
    return None if re.search(r"^click 1110,290: .*Rect \d+: \d+\.0 \d+\.1", output, re.M) else "a click in the tiles did not fill the selected hole"


def check_isom_rules_undo(output):
    """None when a click in the tiles fills the selected hole (15 NULL left), Ctrl+Z brings the hole back (16 NULL) and Ctrl+Y fills it again."""
    if not re.search(r"^click 1110,290: .*Rect \d+: \d+\.0 \d+\.1", output, re.M):
        return "a click in the tiles did not fill the selected hole"
    for w in ["Undo: Structure (Halfsphalt) (16 NULL)", "Redo: Structure (Halfsphalt) (15 NULL)"]:
        if w not in output:
            return "missing: " + w
    return None


def check_isom_canvas(output):
    """None when the terrain canvas shows every rect that has tiles, no stray (a piece alone on the ground) and every
    variant with a place of its own (the snapshot line: core/views_isom_rules.inc state())."""
    line = next((l for l in output.splitlines() if l.startswith("isom rules:")), "")
    if not line:
        return "no isom rules line"
    m = re.search(r"(\d+) strays", line)
    if not m or m.group(1) != "0":
        return "strays: " + (m.group(1) if m else "not told")
    missing = re.search(r"variants with no place:([^;]*)", line)
    if missing and missing.group(1).strip():
        return "variants with no place:" + missing.group(1)
    absent = re.search(r"rects not in them:([^;]*)", line)
    real = [r for r in (absent.group(1).split() if absent else []) if "(null)" not in r]
    return "rects with tiles not on the canvas: " + " ".join(real) if real else None


def check_isom_canvas_remove(output):
    """None when Remove from canvas takes the whole rect at a place (its 2 tiles change, the place goes) and Restore
    removed pieces brings it back."""
    m = re.search(r"remove test: places (\d+), rect [\d,]+ removed: places (\d+), tiles changed (\d+), "
                  r"restored: places (\d+), tiles changed (\d+), removed (\d+)", output)
    if not m:
        line = next((l for l in output.splitlines() if l.startswith("remove test:")), "no remove test line")
        return line
    before, after, changed, back, changedBack, left = (int(g) for g in m.groups())
    if changed != 2 or after != before - 1:
        return f"the rect's removal changed {changed} tiles (not 2), places {after} (not {before - 1})"
    if back != before or changedBack != 0 or left != 0:
        return f"the restore gave {back} of {before} places, {changedBack} tiles still changed, {left} still removed"
    return None


def check_isom_rules_new(output):
    """None when New terrain makes Primary (Asphalt) from the Structure (Asphalt) template with borrowed tiles."""
    return None if "New terrain Primary (Asphalt): template Structure (Asphalt), every rect NULL" in output else "New terrain did not make Primary (Asphalt) from the template"


def check_decorate_cancel(output):
    """The Decorate card: its preview placed doodads, and Esc took them back (the map has as many as when it opened)."""
    opened = re.search(r"decorate: opened \(map has (\d+) doodads\)", output)
    preview = re.search(r"decorate: preview ([1-9]\d*) \(map has (\d+) doodads\)", output)
    closed = re.search(r"decorate: closed \(map has (\d+) doodads, (\d+) redo steps\)", output)
    if not (opened and preview and closed):
        return "no open, preview or close line"
    if int(preview.group(2)) <= int(opened.group(1)):
        return "the preview placed nothing"
    if closed.group(1) != opened.group(1):
        return f"Esc left {int(closed.group(1)) - int(opened.group(1))} doodads on the map"
    if closed.group(2) != "0":
        return "Esc left the preview as a redo step"
    return None


def check_screenshot_dialog(output):
    """The screenshot dialog after three strokes, Undo and Ctrl+Z: one stroke stays (about 1300 red pixels: a line of about
    220 pixels, 6 wide), and Undo is on."""
    m = re.search(r"^screenshot: strokes (\d+), marked pixels (\d+), undo (\w+)", output, re.M)
    if not m:
        return "no screenshot line"
    strokes, marked, undo = int(m.group(1)), int(m.group(2)), m.group(3)
    if strokes != 1 or not 800 < marked < 2000 or undo != "on":
        return f"strokes {strokes}, marked pixels {marked}, undo {undo} (want 1 stroke, 800 to 2000 pixels, undo on)"
    return None


def check_dialog_cycle(want, skip=0):
    """A check: Tab goes round the dialog's controls (the same ones each time round, those of `want` among them) and
    Shift+Tab goes back through them. `skip`: the focus lines before the dialog opens (in the main window)."""
    def check(output):
        got = [(i, k, t) for i, k, t, _, _ in focus_lines(output)][skip:]
        fwd = [(k, t) for i, k, t in got if i == "key Tab"]
        back = [(k, t) for i, k, t in got if i == "key Shift+Tab"]
        if not fwd:
            return "no focus lines for Tab"
        n = next((n for n in range(1, len(fwd)) if all(fwd[k] == fwd[k % n] for k in range(len(fwd)))), None)
        if n is None or len(fwd) < 2 * n:
            return f"Tab did not go round the dialog twice: {fwd}"
        cycle = fwd[:n]
        missing = [w for w in want if not any(t == w or t.startswith(w + " ") for _, t in cycle)]
        if missing:
            return f"Tab does not stop on {missing}: {cycle}"
        pos = (len(fwd) - 1) % n
        for k, item in enumerate(back):
            pos = (pos - 1) % n
            if item != cycle[pos]:
                return f"Shift+Tab {k + 1}: {item}, not {cycle[pos]}"
        return None
    return check


def check_dialog_tab(output):
    """Tab into a number selects it; the typed number takes its place; Tab and Shift+Tab select the next and the one before."""
    got = focus_lines(output)[2:]  # (after the Tabs to the Units list's rows and the owner's list)
    if len(got) < 4:
        return f"{len(got)} focus lines: {got}"
    (_, k1, t1, s1, _), (_, k2, t2, s2, _), (_, k3, t3, s3, _), (_, k4, t4, s4, _) = got[:4]
    if k1 != "text field" or s1 != (0, len(t1)) or not t1:
        return f"Tab: {k1} \"{t1}\" selected {s1} (not all of it)"
    if t2 != "50":
        return f"50 typed: \"{t2}\""
    if k3 != "text field" or s3 != (0, len(t3)) or t3 == t2:
        return f"Tab: {k3} \"{t3}\" selected {s3}"
    if t4 != "50" or s4 != (0, 2):
        return f"Shift+Tab: \"{t4}\" selected {s4}"
    return None


def check_tree_typeahead(output):
    """After the name's field, the tree took the typed "o"."""
    lines = states(output)
    typed = [st for k, st in lines if k == "type o"]
    if not typed or not typed[0].startswith('triggers: "On every trigger cycle"'):
        return f"type o: {typed}"
    return None


def check_file_dialogs(output):
    """Add script: a save dialog with its title and filters, starting at scripts/new.eps; Open project: an open dialog
    for project files, starting in a folder (its path ends with a separator)."""
    dialogs = re.findall(r'^dialog: (\w+), title "(.*?)", filters (.*?), starts at "(.*)": (.*)$', output, re.M)
    if len(dialogs) != 2:
        return f"{len(dialogs)} dialogs, not 2: {dialogs}"
    (k1, t1, f1, at1, _), (k2, _, f2, at2, _) = dialogs
    if k1 != "save" or not t1.startswith("Add script") or not f1.startswith("epScript (*.eps) (eps)"):
        return f"Add script: {dialogs[0]}"
    if not re.search(r"[\\/]scripts[\\/]new\.eps$", at1):
        return f"Add script starts at {at1}"
    if k2 != "open" or "(stardraft;eds)" not in f2 or not at2 or at2[-1] not in "\\/":
        return f"Open project: {dialogs[1]}"
    return None

# An update from an older release keeps the user's settings (--check settings: the values this run read). --settings
# gives the settings file of the last Win32 release, 0.5.0.8 ({oldsettings}: as its code wrote it); on Windows,
# --legacyhive gives the registry of the releases before the settings file, 0.5.0.7 and older ({legacyhive}: a registry
# file of its own, never the user's registry). --check update: the old program's file and the list of files to open
# again are gone; crashes and filetypes: the crash reports' state and the file types (read only).
CASES += [("update-settings", ["--settings", "{oldsettings}", "--check", "settings", "--check", "update"], ""),
          ("update-checks", ["--check", "crashes", "--check", "filetypes", "--check", "update"], ""),
          # Check for updates with a release of GitHub as the answer ({release}: RELEASE_JSON, no network): it finds the
          # release's commit and this system's download (Windows: the zip; macOS: the disk image; Linux: the AppImage),
          # and says what it does: a release build installs it (Windows) or opens the download (macOS), an AppImage opens
          # the new AppImage, a Flatpak tells that its package manager updates it, a build made here opens the release
          # page.
          ("update-release", ["--check", "release:{release}"], "")]
if sys.platform == "win32":
    CASES += [("update-registry", ["--settings", "{out}/no-settings.json", "--legacyhive", "{legacyhive}", "--check", "settings"], "")]


# A long session (--script <file>[:<times>], apps/editor/sdl_soak.inc): the inputs of a file, the times over. The edits of
# each mode on (4)Bottleneck (the points above), the zoom, then "undocheck" (the undo steps undone and redone: each redo
# gives the map again as it was) and the save round trip ({n}: the time over); "stats" says the memory and the undo
# steps. reopen: the project's Data workspace, the project closes and opens again: the pictures of the closed project go.
# dialogs: F2's prompt renames the location, 300 times (each prompt is a window of the snapshot: more than 255 of them).
# Options > Units > Allow stacking, the Marine picked, three clicks at one point, Esc: a stack of three units.
STACK_PLACE = "command options.stack\nclick 1386,429\nclick 700,650\nclick 700,650\nclick 700,650\nkey Esc\n"
SCRIPTS = {
    # Terrain copied in one map pastes in another map of the same tileset (GitHub #146): Orbital Relay (Space Platform)
    # opens; Ctrl+V there pastes the first map's terrain (a map of another tileset: a message says why not), and a click
    # puts it.
    "watchtabs": """open {maps}/(2)Bottleneck.scm
open {maps}/(2)Road War.scm
click 60,43
wait 100
""",
    # The map gets a history and is saved, before another program writes its file again with no history.
    "watchhistory": """command view.timeline
click 124,928
mode locations
drag 500,300-900,700
command file.save
""",
    # A value with a parameter and a condition of the map's own (Definitions), and a trigger that uses both.
    "trigfield": """click 200,110
wait 100
click 433,171
wait 100
type Tune
key Enter
wait 100
click 440,194
wait 100
type weapons.dat
key Enter
wait 100
click 520,277
wait 100
key Ctrl+A
type Set {{field}} now
key Enter
wait 100
click 480,512
wait 100
type weapon's
key Enter
wait 100
click 740,518
wait 100
type field
key Enter
wait 100
click 152,158
wait 100
click 433,171
wait 100
key Enter
wait 100
click 460,371
wait 100
type Tune
key Enter
wait 100
click 480,378
wait 100
type cooldown
key Enter
wait 100
""",
    # TRG-240: a parameter dragged by its grip to the top; a sentence then sets the order, and the grip moves nothing; Undo of
    # both; a trigger that uses the block.
    "trigparams": """drag 379,271-379,206
wait 100
click 600,331
wait 100
key Ctrl+A
type Pay {{minerals}} to {{who}}
key Enter
wait 100
drag 379,271-379,206
wait 100
click 162,230
wait 100
key Ctrl+Z
wait 100
click 162,230
wait 100
""",
    "trigown": """click 200,110
wait 100
click 642,171
wait 100
type Score
key Enter
wait 100
click 440,194
wait 100
key Enter
wait 100
click 410,216
wait 100
key Ctrl+A
type times
key Enter
wait 100
click 462,518
wait 100
key Ctrl+A
type times * 10
key Enter
wait 100
click 200,110
wait 100
click 538,171
wait 100
type Is ready
key Enter
wait 100
click 200,206
wait 100
click 433,171
wait 100
key Enter
wait 100
click 480,287
wait 100
type is ready
key Enter
wait 100
click 480,373
wait 100
type change resources
key Enter
wait 100
click 585,378
wait 100
type a value from
key Enter
wait 200
type score
key Enter
wait 100
click 463,378
wait 200
key Ctrl+A
type score
key Enter
wait 100
""",
    "trigfinduses": """click 200,110:Menu0
wait 100
key Enter
wait 100
click 200,158:Menu0
wait 100
key Enter
wait 100
click 460,371
type new action
key Enter
wait 100
click 460,378
wait 200
key Enter
wait 200
click 200,134:Menu12
wait 200
key Down
key Enter
wait 200
key Down
""",
    "importsettings": """open {maps}/(2)Challenger.scm
workspace props
wait 200
click 1520,114
key Enter
wait 300
""",
    "cmbwimportsettings": """open {cmbwmap}
workspace props
wait 300
click 1520,114
key Enter
wait 500
""",
    "terraincrossmap": """mode terrain
key V
drag 520,640-600,700
key Ctrl+C
open {maps}/(4)Orbital Relay.scm
mode terrain
key Ctrl+V
move 900,800
click 900,800
""",
    # Units copied in one map paste in another map: Orbital Relay opens, Ctrl+V there pastes the first map's units and a
    # click puts them. The first map's doodads: a map of another tileset says why it cannot paste them.
    "unitscrossmap": """mode doodads
key Ctrl+A
key Ctrl+C
mode units
key Ctrl+A
key Ctrl+C
open {maps}/(4)Orbital Relay.scm
mode units
key Ctrl+V
move 900,800
click 900,800
mode doodads
key Ctrl+V
""",
    # Isometric and Rectangle each keep their own brush size (GitHub #155): Alt+wheel makes Isometric's 4; Rectangle's
    # is 2 and goes to 1; Isometric's is 4 again, then Rectangle's 1.
    # Terrain's Brush with a terrain picked: the mouse off the map (left of a map that the view fits), then a press there.
    "terrainoffmap": """mode terrain
click 196,693
move 350,500
click 350,500
""",
    "brushsizes": """mode terrain
wheel 832,500,0,1:Alt
wheel 832,500,0,1:Alt
rect
wheel 832,500,0,-1:Alt
rect off
rect
""",
    # Tools > Place map revealers: Enter places them for All players; then View > Layers > Map revealers hides them.
    "revealers": """command edit.revealers.place
key Enter
""",
    # View > Panels > Unit list: the search types "mineral" (the rows that match), a pick (Enter on the first row) shows that unit
    # again in the window, Delete deletes it (the map has one unit less, and the window shows the map again), and Ctrl+Z
    # gives it back.
    "unitslist": """command view.unitsList
type mineral
key Tab
key Down
key Enter
key Tab
key Del
key Tab
key Ctrl+Z
""",
    # The Units list in index order: the first unit (row 0, selected) dragged to the place before row 4 (dialog pixels).
    "unitsdrag": """command view.unitsList
drag 100,88-100,150
""",
    "decorateOptions": """command edit.decorate.options
wait 0
key Enter
""",
    "selectGround": """command select.terrain.high
""",
    "decorateCard": """command edit.decorate.options
wait 0
wait 0
""",
    "decorateCancel": """command edit.decorate.options
wait 0
wait 0
key Esc
wait 0
""",
    "revealersHidden": """command edit.revealers.place
key Enter
command view.layer.revealers
""",
    "pathingcheck": """pathing
command scen.checkPathing
key Enter
pathing
""",
    "pathingproblems": """command view.pathing.problems
pathing
key +
key +
key +
key +
key +
move pathnode
pathing
""",
    "pathingselect": """command view.pathing.problems
key +
key +
key +
rclick pathnode:1
pathing
key Ctrl+Shift+L
key V
pathing
key Ctrl+Shift+L
key V
command view.overlays.off
pathing
""",
    "pathingfixshown": """open {root}/tools/tests/data/snapshots/map.scx
command scen.checkPathing
key Enter
pathing
""",
    "pathingfix": """open {root}/tools/tests/data/snapshots/map.scx
command scen.checkPathing
key Enter
pathing
key Enter
pathing
key Ctrl+Z
pathing
""",
    "pathingfixnode": """command view.pathing.problems
key +
key +
key +
rclick pathnode:0
pathing
key Esc
pathing
""",
    "dialogs": """key F2
type Spot {n}
key Enter
""",
    "session": """mode units
click 1386,429
click 700,650
key Esc
drag 780,110-880,150
key Ctrl+C
key Ctrl+V
move 700,650
click 700,650
key Esc
click 825,128
drag 825,128-825,168
key Ctrl+Z
key Ctrl+Y
mode doodads
click 115,600
click 559,590
key Esc
click 559,590
key Del
key Ctrl+Z
mode locations
drag 520,640-600,700
mode terrain
click pal=Solar Array
key B
drag 520,650-640,690
key V
drag 520,640-600,700
key Ctrl+C
key Ctrl+V
move 900,800
click 900,800
key Esc
key Ctrl+Z
key Esc
rect
click tile16
key B
click 560,690
rect off
mode units
wheel 800,500,0,1
wheel 800,500,0,-1
undocheck
roundtrip {out}/session{n}.scx
stats
""",
    # nodata: no game data and no map (as on GitHub's machines): the start page's scroll and keys, the workspaces, the
    # Files workspace's search box, the Log. tools/ci/mac_release_test.py runs it for 10 minutes (<file>:10m).
    "nodata": """workspace map
wheel 500,300,0,-3
wheel 500,300,0,3
wheel 500,300,0,-3:precise
key Tab
key Tab
key Shift+Tab
workspace files
click 240,325
type marine {n}
key Ctrl+A
key Backspace
wait 200
workspace data
workspace triggers
workspace project
workspace briefing
workspace props
workspace classic
key Ctrl+M
key Ctrl+M
workspace map
stats
""",
    "quittabs": """key Ctrl+Shift+Tab
mode units
key Ctrl+A
key Del
key Ctrl+Tab
command file.exit
""",
    "briefquit": """workspace briefing
click 543,166
type Text message
key Enter
key Ctrl+Shift+S
click 510,840
type Hello there
command file.exit
key Esc
""",
    "toolsfile": """mode terrain
key Ctrl+Alt+3
wheel 900,500,0,3:Alt
key Ctrl+Shift+S
key Ctrl+Shift+S
key Ctrl+Alt+1
open {out}/tools-a.scx
wait 100
""",
    "toolsnew": """mode terrain
key Ctrl+Alt+3
wheel 900,500,0,3:Alt
panel save
command file.newClassic
wait 100
click 1444,922
wait 100
mode terrain
""",
    "toolscomputer": """mode terrain
key Ctrl+Alt+3
wheel 900,500,0,3:Alt
key Ctrl+Shift+S
panel save
key Ctrl+Alt+1
panel save
key Ctrl+W
open {out}/tools-c.scx
wait 100
""",
    "saveastab": """key Ctrl+Shift+Tab
mode units
key Ctrl+A
key Ctrl+Shift+S
key Ctrl+Tab
""",
    "propsundo": """mode units
click 1386,429
click 700,650
workspace props
click 420,192
key Ctrl+A
type Undo title
command edit.undo
wait 700
""",
    "helpnoundo": """mode units
key Ctrl+A
key Del
workspace help
key Ctrl+Z
workspace map
history
""",
    "classictextfocus": """click 1300,500
key Ctrl+A
type Trigger("Player 2"){{Conditions: Always(); Actions: Victory();}}
key Ctrl+Enter
wait 700
type  //more
wait 400
""",
    "classictextsave": """click 1551,114
wait 200
click 1300,478
key Ctrl+A
type Trigger("Player 2"){{Conditions: Always(); Actions: Victory();}}
workspace map
command file.save
history
""",
    "classictextundo": """click 200,820
key T
wait 700
click 1300,478
key Ctrl+A
type Trigger("Player 2"){{Conditions: Always(); Actions: Victory();}}
wait 100
click 200,820
key Ctrl+Z
wait 700
history
""",
    "awayandback": """workspace map
wait 100
workspace classictriggers
wait 400
""",
    "public": """mode units
key Ctrl+A
key Del
""",
    "maphistorykeep": """command edit.mapHistory
key Enter
key Esc
""",
    "maphistory": """command view.timeline
click 124,928
mode units
key Ctrl+A
key Del
mode terrain
click pal=Solar Array
key B
drag 480,610-700,740
drag 480,410-700,500
key Ctrl+Z
drag 900,410-1000,500
command edit.mapHistory
""",
    "undohistory": """mode units
click 1386,429
click 700,650
history
click 600,700
history
key Esc
click 825,128
key Del
history
key Ctrl+A
key Del
history
key Ctrl+Shift+H
key Down
key Down
key Enter
history
command edit.history
key Up
key Up
key Enter
history
key Ctrl+Z
history
""",
    "dataundohistory": """click 620,245
type 50
key Enter
history
click 554,271
history
click 554,271
history
command edit.history
key Down
key Enter
history
command edit.history
key Up
key Enter
history
""",
    "trigundohistory": """click 433,169
history
click 460,371
type Set resources in fields
key Enter
history
click 827,376
type 800
key Enter
history
key Del
history
command edit.history
key Down
key Down
key Enter
history
command edit.history
key Up
key Up
key Enter
history
""",
    "datamaphistory": """click 620,245
type 50
key Enter
history
wheel 800,500,0,-300
click 714,697
history
workspace map
mode units
click 1386,429
click 700,650
workspace data
click 714,697
history
command edit.history
key Down
key Enter
history
""",
    "datamapundo": """wheel 800,500,0,-300
click 714,697
workspace map
mode units
click 1386,429
click 700,650
workspace data
click 900,170
key Ctrl+Z
""",
    "reopen": """workspace data
wait 0
workspace map
key Ctrl+W
key Esc
open {project}
stats
""",
    # A stack of three Marines at 700,650 (map-stack-list, map-stack-cycle, map-stack-menu).
    "stacklist": STACK_PLACE + "click 700,650:Alt\nkey Down\nkey Enter\nclick 700,650:Alt\nkey Down\nkey Shift+Enter\n",
    "stackcycle": STACK_PLACE + "click 700,650\nclick 700,650\nclick 700,650\nclick 700,650\nclick 700,650\ndrag 700,650-640,680\n",
    "unitlocation": STACK_PLACE + "click 700,650:Menu=Create location\n",
    "unitwarnings": "click 1386,429\nclick 700,650\nclick 760,949:Shift\nkey Esc\nclick 760,949\n",
    # (the unit at the map's bottom edge has a warning, the one in the middle has none)
    "warningsoff": "click 1386,429\nclick 760,949:Shift\nkey Esc\nclick 760,949:Menu=Copy position\n",
    "warningsswitch": "click 1386,429\nclick 760,949:Shift\nkey Esc\ncommand options.unitWarnings\nclick 760,949\ncommand options.unitWarnings\nclick 760,949\n",
    "hidewarnings": "click 1386,429\nclick 700,650\nclick 760,949:Shift\nkey Esc\nclick 700,650:Menu=Copy position\nkey Esc\n"
                    "click 760,949:Menu=Hide unit warnings\nclick 760,949:Menu=Copy position\n",
    "selectstacked": STACK_PLACE + "click 1386,429\nclick 900,650\nkey Esc\nclick 900,650:Menu=Stacked units\n",
    "stackmenu": STACK_PLACE + "click 700,650:Menu10.3\nkey Down\nkey Enter\n",
    # The Marine stays picked (no Esc): Alt+click on the stack is the pipette (map-stack-pipette).
    # (map-palette-float: the window is at 360,114 of the main window: High Platform's row, Dock, the first tile)
    "floatpal": "command view.floatPalette.terrain\nwait 0\nclick pal=High Platform\nkey U\nkey T\nclick 627,126\ncommand view.floatPalette.terrain\nwait 0\n"
                "palette close\ncommand view.floatPalette.terrain\nwait 0\nrect on\nclick 386,412\n",
    "inspunits": """mode units
wait 100
inspector
click 825,128
wait 100
inspector
click 1495,783
key Ctrl+A
type 42
key Enter
wait 100
inspector
key Ctrl+Z
wait 100
inspector
key Ctrl+A
wait 100
inspector
click 1495,815
type 9000
key Tab
wait 100
inspector
key Ctrl+Z
wait 100
inspector
""",
    "insploc": """mode locations
wait 100
drag 500,300-700,450
wait 100
click 1495,751
key Ctrl+A
type Base one
key Enter
click 1495,783
key Ctrl+A
type 0
key Enter
wait 100
inspector
""",
    "inspflush": """mode units
click 825,128
wait 100
click 1495,783
key Ctrl+A
type 55
click 112,398
wait 100
mode units
click 825,128
wait 100
inspector
""",
    "inspdoodads": """mode doodads
drag 480,200-900,900
wait 100
inspector
mode terrain
key V
drag 600,300-800,500
wait 100
inspector
""",
    "inspedit": """mode locations
wait 100
drag 500,300-700,450
wait 100
inspector
click 1460,908
wait 100
key Tab
key Esc
wait 100
key Esc
key Del
wait 100
inspector
click 1460,908
wait 100
""",
    "dockmove": """mode units
wait 100
dock
drag 1450,657-200,900
wait 100
dock
drag 178,347-1450,300
wait 100
dock
drag 1450,124-120,347
wait 100
dock
""",
    "dockfloat": """mode units
wait 100
drag 1450,657-800,500
wait 100
drag 190,124-700,200
wait 100
dock
command view.floatPalette.minimap
command view.resetPanels
wait 100
dock
""",
    "dockcopy": """mode units
wait 100
rclick 1450,124:2
wait 100
dock
panel list
""",
    "docklow": """mode units
wait 100
drag 1450,124-200,600
wait 100
dock
mode terrain
wait 100
dock
""",
    "dockfold": """mode units
wait 100
dock
click 81,155
wait 100
dock
click 500,400
wait 100
dock
""",
    "selbar": """mode units
wait 100
selbar
click 825,128
wait 100
selbar
click 884,922
wait 100
inspector
click 923,922
wait 100
inspector
selbar
""",
    "floatdockshot": "command view.floatPalette.terrain\nwait 0\nfloatmove 1400,120\nframe\n",
    "floatpaldock": "command view.floatPalette.terrain\nwait 0\ncommand view.floatPalette.terrain\nwait 0\n",
    # (map-palette-float-keys: the window's search box, then High Platform's row in the list that it filters)
    # (map-palette-float-units: the window over the map at the right side bar: the Marine's row, then the map; then
    # Locations mode with the location list floating, and back in Units mode)
    "floatpalshared": "click 1420,281\ntype marine\ncommand view.floatPalette.units\nwait 0\npanel search goliath\n"
                      "command view.floatPalette.units\nwait 0\n",
    "floatpalmulti": "command view.floatPalette.units\nwait 0\nclick 1100,442\nclick 1100,502:Ctrl\nclick 1100,562:Shift\n",
    "floatpalunits": "command view.floatPalette.units\nwait 0\nclick 1100,442\nclick 600,500\n"
                     "command view.floatPalette.locations\nmode locations\nmode units\n",
    # (map-palette-float-settings: nothing floats at the start; popped out, each mode's palette opens at its kept size and
    # stays in the other modes)
    "floatpaltwo": "wait 0\ncommand view.floatPalette.terrain\nwait 0\nmode units\ncommand view.floatPalette.units\nwait 0\nmode doodads\nmode terrain\n",
    "panelsown": "mode terrain\npanel new\nwait 0\nclick 1144,196\nclick 1157,254\nclick pal=Space\nclick 1157,254\nkey U\nkey T\n",
    "panelsfloat": "mode terrain\nclick 246,431\nclick 198,489\ncommand view.floatPalette.terrain\nwait 0\nclick 400,196\n"
                   "command view.floatPalette.terrain\nwait 0\n",
    "locmulti": "mode locations\ndrag 500,200-600,280\ndrag 650,200-760,300\ndrag 520,500-640,600\nclick 540,240\n"
                "click 700,250:Ctrl\nclick 560,540:Shift\ndrag 560,540-620,600\nkey Ctrl+C\nmove 900,700\nkey Ctrl+V\nclick 900,700\nkey Esc\nkey Del\n"
                "key Ctrl+Z\nkey Ctrl+A\nkey Esc\nclick 200,495\nclick 200,525:Ctrl\n",
    "floatpalkeys": "command view.floatPalette.terrain\nwait 0\nclick 400,349\ntype plat\nclick pal=High Platform\nkey F\npalette scale 150\n",
    "stackpipette": "command options.stack\nclick 1386,429\nclick 700,650\nclick 700,650\nclick 700,650\nclick 700,650:Alt\nkey Esc\n",
}


def check_session(output):
    """None when each time over of the session undid and redid its steps to the same map and saved a map that opens
    the same, and the undo steps went up; else the reason."""
    undo = re.findall(r"^undocheck: (\d+) steps undone and redone, (\d+) undo steps: the same map \(yes\)", output, re.M)
    saved = re.findall(r"^save round-trip: session\d\.scx: .* the saved map is the same \(yes\)", output, re.M)
    steps = [int(s) for s in re.findall(r"^stats: .*; 128x128, \d+ units, \d+ doodads, undo (\d+),", output, re.M)]
    if len(undo) != 3 or any(int(n) == 0 for n, _ in undo):
        return f"{len(undo)} good undo checks, not 3"
    if len(saved) != 3:
        return f"{len(saved)} good round trips, not 3"
    if len(steps) != 3 or not steps[0] < steps[1] < steps[2]:
        return f"the undo steps of the stats lines: {steps}"
    return None


def check_dialogs(output):
    """None when each of the 300 prompts renamed the location (the last name is Spot 300); else the reason."""
    names = re.findall(r'^key F2: .*\n  state: .* name="([^"]*)"', output, re.M)
    if len(names) != 300 or names[-1] != "Spot 300":
        return f"{len(names)} renames, the last name {names[-1] if names else None}, not 300 and Spot 300"
    return None


def check_reopen(output):
    """None when the project opened again each time and the bitmaps with a texture stayed as many (the closed project's
    Data pictures went); else the reason."""
    # (the map's images load on threads, and the loaded ones stay for the next open: so the counts are compared only
    # between the opens whose first frame had the same images still loading, 24 or 0)
    found = re.findall(r"^first frame: [\d.]+ ms \((\d+) images still loading\)\s*\nstats: .*, (\d+) bitmaps [\d.]+ MB; 1 tabs; ", output, re.M)
    if len(found) != 6:
        return f"{len(found)} stats lines with one tab after an open, not 6"
    by_pending = {}
    for pending, count in found[1:]:
        by_pending.setdefault(int(pending), []).append(int(count))
    for pending, counts in by_pending.items():
        if counts[-1] > counts[0]:
            return f"the bitmaps went up from {counts[0]} to {counts[-1]} (the closed project's pictures stay; {pending} images loading)"
    return None


def check_undo(output):
    """None when Delete removed the units and Undo gave them back (and Redo removed them again); else the reason."""
    units = {}
    for line in output.splitlines():
        if line.startswith("key ") and " units," in line:
            key, rest = line[4:].split(":", 1)
            units.setdefault(key, []).append(int(rest.split()[0]))
    try:
        before, deleted, undone, redone, again = units["Ctrl+A"][0], units["Del"][0], units["Ctrl+Z"][0], units["Ctrl+Y"][0], units["Ctrl+Z"][1]
    except (KeyError, IndexError):
        return "the output has no key lines"
    if not before or deleted != 0 or undone != before or redone != 0 or again != before:
        return f"units: {before}, after Delete {deleted}, Undo {undone}, Redo {redone}, Undo {again}"
    return None


def pathing_lines(output):
    return [line for line in output.splitlines() if line.startswith("pathing: ")]


def check_pathing_layer(output, areas):
    """None when View > Layers > Pathing (or its connected areas) ran and the regions are there."""
    if "command view.layer.pathing: ran (yes)" not in output and "command view.pathing.areas: ran (yes)" not in output:
        return "the command did not run"
    if ("Pathing: each connected area" if areas else "Pathing regions: units cross green lines") not in output:
        return "the status bar does not tell what the colors are"
    return None


def check_terrain_flags(output, view):
    """None when View > Layers > Terrain flags ran with this view and the status bar tells the colors."""
    if f"command view.flags.{view}: ran (yes)" not in output:
        return "the command did not run"
    if "Terrain flags: " not in output:
        return "the status bar does not tell what the colors are"
    return None


def check_pathing_check(output):
    """None when Scenario > Check pathing listed the problems and the pick showed the first one."""
    lines = pathing_lines(output)
    if len(lines) != 2:
        return f"{len(lines)} pathing lines (2 expected)"
    if "layer off" not in lines[0] or "check:" in lines[0]:
        return "before the check: " + lines[0]
    m = re.search(r"layer on, regions, (\d+) regions, (\d+) connected areas; shapes (\d+) fills, (\d+) borders(?:, \d+ green links, \d+ red links)?; check: (\d+) problems", lines[1])
    if not m or int(m.group(1)) < 50 or int(m.group(5)) < 1:
        return "after the check: " + lines[1]
    # The worker thread makes the layer's shapes with the regions: the fills and the borders are there.
    if int(m.group(3)) < 1 or int(m.group(4)) < 1:
        return "the layer's shapes are missing: " + lines[1]
    if "; shown: " not in lines[1]:
        return "the pick did not show a problem: " + lines[1]
    return None


def check_pathing_fix(output, shown=False):
    """None when a pick suggested a fix for the one pocket of the map and changed nothing, and (not `shown`) Enter took
    the pocket away (one undo step) and Ctrl+Z gave it back."""
    lines = pathing_lines(output)
    if len(lines) != (1 if shown else 3):
        return f"{len(lines)} pathing lines"
    if not re.search(r"; fix 1 of [1-3], preview [1-9]\d* tiles, \d+ problems", lines[0]) or "(pockets 1," not in lines[0] or "undo steps 0" not in lines[0]:
        return "the suggested fix: " + lines[0]
    if shown:
        return None
    if "(pockets 0," not in lines[1] or "undo steps 1" not in lines[1] or "; fix " in lines[1]:
        return "after Apply: " + lines[1]
    if "(pockets 1," not in lines[2] or "undo steps 0" not in lines[2]:
        return "after Ctrl+Z: " + lines[2]
    return None


def check_pathing_fix_node(output):
    """None when Suggest pathing fix on a marked node opened the card and changed nothing, and Esc closed it."""
    if "menu: Suggest pathing fix" not in output:
        return "the map's menu has no Suggest pathing fix"
    lines = pathing_lines(output)
    if len(lines) != 2:
        return f"{len(lines)} pathing lines (2 expected)"
    if not re.search(r"; fix (0 of 0|1 of [1-3], preview [1-9]\d* tiles)", lines[0]) or "undo steps 0" not in lines[0]:
        return "the suggested fix: " + lines[0]
    if "; fix " in lines[1] or "undo steps 0" not in lines[1]:
        return "after Esc: " + lines[1]
    return None


def check_pathing_problems(output):
    """None when the Pathing problems overlay marked High nodes for the Zerg Ultralisk and the mouse on one told it."""
    lines = pathing_lines(output)
    if len(lines) != 2:
        return f"{len(lines)} pathing lines (2 expected)"
    m = re.search(r"; problems on, Zerg Ultralisk \(38 x 32\), high only, (\d+) nodes: high (\d+), low 0, info 0, (\d+) unit sizes", lines[0])
    if not m or int(m.group(1)) < 50 or int(m.group(2)) < 1 or int(m.group(3)) < 5:
        return "the overlay: " + lines[0]
    if not re.search(r"^move \d+,\d+: .*: Pathing node of region \d+: Zerg Ultralisk does not fit", output, re.M):
        return "the mouse on a marked node did not tell it"
    return None


def check_pathing_select(output):
    """None when Select the tiles put the node's tiles into the terrain selection, and the key and Turn off all hid the overlay."""
    if "menu: Select tiles at node" not in output:
        return "the map's menu has no Select the tiles"
    lines = pathing_lines(output)
    if len(lines) != 3:
        return f"{len(lines)} pathing lines (3 expected)"
    if "; problems on" not in lines[0] or not re.search(r"; terrain selection [1-9]\d* tiles", lines[0]):
        return "after Select the tiles: " + lines[0]
    if "; problems on" in lines[1]:
        return "Ctrl+Shift+L, V did not hide the overlay: " + lines[1]
    if "; problems on" in lines[2]:
        return "Turn off all overlays did not hide the overlay: " + lines[2]
    return None


def check_edited(output):
    """None when the saved map has no units after Delete (the round-trip's line says 0 units)."""
    return None if "save round-trip: edited.scx: 0 units," in output else "the saved map has units after Delete"


INPUT_LINE = re.compile(r"^(key|type|click|drag|lostdrag|move|wait) (.*?): (\d+) units, (\d+) doodads, (\d+) selected(?: \(the first at (\d+),(\d+)\))?:")


def input_lines(output):
    """The lines of --key, --click, --drag and --move: (option, value, units, selected, (x, y) of the first selected unit or None)."""
    lines = []
    for line in output.splitlines():
        m = INPUT_LINE.match(line)
        if m:
            at = (int(m.group(6)), int(m.group(7))) if m.group(6) else None
            lines.append((m.group(1), m.group(2), int(m.group(3)), int(m.group(5)), at))
    return lines


def check_place(output):
    """None when the palette pick and the click on the map placed one unit and Undo removed it."""
    lines = input_lines(output)
    if len(lines) != 3:
        return f"{len(lines)} input lines, not 3"
    picked, placed, undone = (n for _, _, n, _, _ in lines)
    if placed != picked + 1 or undone != picked:
        return f"units: {picked} after the pick, {placed} after the click (not one more), {undone} after Undo"
    if "Placed " not in output:
        return "the status bar does not say Placed"
    return None


def check_box_select(output):
    """None when the box selected units, Shift and a second box added more, and no unit count changed."""
    lines = input_lines(output)
    if len(lines) != 3:
        return f"{len(lines)} input lines, not 3"
    (_, _, u1, s1, _), (_, _, u2, s2, _), (_, _, u3, _, _) = lines
    if not 0 < s1 < u1 or s2 <= s1:
        return f"selected: {s1} after the box, {s2} after Shift and the second box (of {u1} units)"
    if not u1 == u2 == u3:
        return f"units: {u1}, {u2}, {u3} (a box changed the units)"
    return None


def check_drag_unit(output):
    """None when the click selected one unit, the drag moved it down, and Undo put it back."""
    lines = input_lines(output)
    if len(lines) != 3:
        return f"{len(lines)} input lines, not 3"
    (_, _, _, s1, a1), (_, _, _, s2, a2), (_, _, _, _, a3) = lines
    if s1 != 1 or not a1:
        return f"{s1} units selected after the click, not 1"
    if not a2 or a2[0] != a1[0] or a2[1] <= a1[1]:
        return f"the unit did not move down: {a1} -> {a2}"
    if a3 != a1:
        return f"Undo did not put the unit back: {a1} -> {a2} -> {a3}"
    return None


def check_lines(*want):
    """Each text of `want` is in the output."""
    return lambda o: next((f"no: {w}" for w in want if w not in o), None)


def check_notes(*expected):
    """A check that each input's line ends with its message (Notes mode says what it did); None: any message."""
    def check(output):
        said = [line for line in output.splitlines() if INPUT_LINE.match(line)]
        if len(said) != len(expected):
            return f"{len(said)} input lines, not {len(expected)}"
        for line, message in zip(said, expected):
            if message is not None and not line.endswith(": " + message):
                return f"not \"{message}\": {line}"
        return None
    return check


STATE_FIELD = re.compile(r'(\w+)=("[^"]*"|\S+)')


def steps(output):
    """Each input's state: its input line's counts (input, units, doodads, selected) and its state line's name=value."""
    out = []
    for line in output.splitlines():
        m = INPUT_LINE.match(line)
        if m:
            out.append({"input": f"{m.group(1)} {m.group(2)}", "units": int(m.group(3)), "doodads": int(m.group(4)),
                        "selected": int(m.group(5))})
        elif line.startswith("  state: ") and out:
            out[-1].update((k, v.strip('"')) for k, v in STATE_FIELD.findall(line))
    return out


def expect(output, count, rules):
    """None when the output has `count` inputs and each rule holds; else the first rule that does not. A rule is
    (what, function of the steps list)."""
    s = steps(output)
    if len(s) != count:
        return f"{len(s)} inputs with a state line, not {count}"
    for what, ok in rules:
        try:
            good = ok(s)
        except (KeyError, ValueError, IndexError):
            good = False
        if not good:
            return what
    return None


def check_doodad_place(output):
    """The Windows doodad, doodad_selected steps: placed, selected by a click, moved by a drag, Undo, Delete, Undo."""
    return expect(output, 8, [
        ("the palette click picked no doodad", lambda s: int(s[0]["palette"]) >= 0),
        ("the click placed no doodad", lambda s: s[1]["doodads"] == s[0]["doodads"] + 1),
        ("Esc did not let go of the pick", lambda s: s[2]["palette"] == "-1"),
        ("the click did not select the doodad", lambda s: s[3]["doodadsel"] == "1" and s[3]["doodad"] != "-"),
        ("the drag did not move the doodad", lambda s: s[4]["doodadsel"] == "1" and s[4]["doodad"] != s[3]["doodad"]),
        ("Undo did not put the doodad back", lambda s: s[5]["doodad"] == s[3]["doodad"] and s[5]["terrain"] == s[3]["terrain"]),
        ("Delete did not remove the doodad (and its tiles)", lambda s: s[6]["doodads"] == s[0]["doodads"] and s[6]["terrain"] == s[0]["terrain"]),
        ("Undo did not give the doodad back", lambda s: s[7]["doodads"] == s[1]["doodads"] and s[7]["terrain"] == s[1]["terrain"]),
    ])


def check_doodad_ghost(output):
    """The picked doodad's ghost: red where it does not fit, green (fits) where a click places it."""
    return expect(output, 5, [
        ("the ghost is not red where the doodad does not fit", lambda s: s[3]["ghost"] == "red"),
        ("the ghost does not fit where the doodad fits", lambda s: s[4]["ghost"] == "fits" and s[4]["ghostred"] == "0"),
    ])


def check_doodad_ghost_copies(output):
    """With a symmetry, the ghost has the tiles of the doodad and of its copy."""
    return expect(output, 4, [
        ("the ghost does not fit", lambda s: s[1]["ghost"] == "fits" and s[3]["ghost"] == "fits"),
        ("the copy does not show the doodad's tiles", lambda s: int(s[3]["ghosttiles"]) == 2 * int(s[1]["ghosttiles"]) > 0),
    ])


def check_sprite_place(output):
    """A sprite placed with the mouse, selected by a click; Undo removes it and its selection."""
    return expect(output, 5, [
        ("the palette click picked no sprite", lambda s: int(s[0]["palette"]) >= 0),
        ("the click placed no sprite", lambda s: int(s[1]["sprites"]) == int(s[0]["sprites"]) + 1),
        ("the click did not select the sprite", lambda s: s[3]["spritesel"] == "1"),
        ("Undo did not remove the sprite and its selection", lambda s: s[4]["sprites"] == s[0]["sprites"] and s[4]["spritesel"] == "0"),
    ])


def location_box(step):
    """The selected location's edges (left, top, right, bottom), or None."""
    loc = step["location"]
    return tuple(int(v) for v in loc.split(":", 1)[1].split(",")) if ":" in loc else None


def check_location_make(output):
    """The Windows location_create, location_resize, location_rename steps (F2, the name typed in the prompt, Enter),
    then Undo of each. The prompt's two inputs come before F2's line."""
    return expect(output, 8, [
        ("the drag made no location", lambda s: int(s[0]["locations"]) == 2 and location_box(s[0])),
        ("the edge's drag did not make the location wider", lambda s: location_box(s[1])[2] > location_box(s[0])[2] and
         location_box(s[1])[:2] == location_box(s[0])[:2]),
        ("F2 did not open the prompt (its inputs did not come first)", lambda s: s[2]["input"] == "type Selftest Spot" and
         s[3]["input"] == "key Enter" and s[4]["input"] == "key F2"),
        ("the name changed before OK", lambda s: s[2]["name"] == s[1]["name"]),
        ("the prompt did not rename the location to Selftest Spot", lambda s: s[4]["name"] == "Selftest Spot"),
        ("Undo did not give the old name back", lambda s: s[5]["name"] == s[1]["name"]),
        ("Undo did not give the old size back", lambda s: location_box(s[6]) == location_box(s[0])),
        ("Undo did not remove the location", lambda s: s[7]["locations"] == "1" and s[7]["location"] == "-"),
    ])


def check_terrain_brush(output):
    """The Windows terrain_paint step: a palette pick, the brush and a drag change the terrain; Undo takes it back."""
    return expect(output, 4, [
        ("the palette click picked no terrain", lambda s: int(s[0]["palette"]) > 0),
        ("B did not pick the brush", lambda s: s[1]["tool"] == "0"),
        ("the drag did not paint", lambda s: s[2]["terrain"] != s[1]["terrain"]),
        ("Undo did not take the paint back", lambda s: s[3]["terrain"] == s[1]["terrain"]),
    ])


def check_terrain_lostdrag(output):
    """A stroke ends when the window loses the focus: one undo step, the pick stays."""
    return expect(output, 5, [
        ("the click picked no terrain", lambda s: "Painting Solar Array" in output),
        ("the stroke did not paint", lambda s: s[2]["terrain"] != s[1]["terrain"]),
        ("the pick is not the same after the stroke", lambda s: s[2]["palette"] == s[1]["palette"]),
        ("the stroke did not end: the mouse paints after the focus went", lambda s: s[3]["terrain"] == s[2]["terrain"]),
        ("one Undo did not take the stroke back", lambda s: s[4]["terrain"] == s[1]["terrain"]),
    ])


def check_rect_paint(output):
    """The Windows rect_paint step: a tile of the Tiles list, the brush and a click put tiles; Undo takes them back."""
    return expect(output, 4, [
        ("the click did not put tiles", lambda s: s[2]["terrain"] != s[1]["terrain"] and "Placed" in output),
        ("Undo did not take the tiles back", lambda s: s[3]["terrain"] == s[1]["terrain"]),
    ])


def state_lines(output):
    """Every input's state line (any input, also --wheel) as a dict of its name=value fields."""
    return [dict((k, v.strip('"')) for k, v in STATE_FIELD.findall(line)) for line in output.splitlines() if line.startswith("  state: ")]


def check_rect_scroll(output):
    """The Tiles list went to its end and back; no bitmap went in the frame that drew it; few pictures kept."""
    s = state_lines(output)
    if len(s) < 110:
        return f"{len(s)} state lines, not 110 (the program stopped?)"
    try:
        pos = [tuple(int(x) for x in d["tilescroll"].split("/")) for d in s]
        freed = int(s[-1]["freedinframe"])
        pics = max(int(d["tilepics"]) for d in s)
    except (KeyError, ValueError):
        return "no tilescroll, tilepics or freedinframe in the state lines"
    if not any(p == m and m > 20000 for p, m in pos):
        return f"the list did not come to its end (the last at {pos[99]})"
    if pos[-1][0] != 0:
        return f"the list did not come back to its start ({pos[-1]})"
    if freed:
        return f"{freed} bitmaps went while the frame that drew them was not drawn yet (GitHub #148)"
    if pics > 100:
        return f"the list kept the pictures of {pics} tile groups"
    return None


def check_tiles_grid(width):
    """The Tiles list is `width` px: 16 tiles in a row that fill it with 1 px between them (GitHub #128, #139); the
    clicks at the middle of slots 37 and 63 pick tiles 37 and 63."""
    def check(output):
        s = state_lines(output)
        if len(s) < 2:
            return f"{len(s)} state lines, not 2"
        try:
            w, edges = s[0]["tilegrid"].split(":")
            w, edges = int(w), [int(e) for e in edges.split(",")]
        except (KeyError, ValueError):
            return "no tilegrid in the state line"
        if w != width:
            return f"the list is {w} px, not {width}"
        if len(edges) != 17 or edges[0] != 0 or edges[16] != w + 1:
            return f"not 16 columns that fill {w} px with 1 px gaps: {edges}"
        sizes = [edges[i + 1] - edges[i] - 1 for i in range(16)]
        if max(sizes) - min(sizes) > 1 or min(sizes) < 8:
            return f"the tiles are not the same size (or too small): {sizes}"
        if (s[0].get("tilepicked"), s[1].get("tilepicked")) != ("37", "63"):
            return f"the clicks picked {s[0].get('tilepicked')} and {s[1].get('tilepicked')}, not 37 and 63"
        return None
    return check


def check_diamond_height(output):
    """The Diamond's height has a value of its own (#dev, 2026-10-27): 2 x 4, 3 x 4; linked in Rectangle it keeps the
    brush of its own (GitHub #155): 2 x 1 tiles, and its up arrow makes it 3 x 1, which it paints as a row of 3."""
    return expect(output, 5, [
        ("the height's up arrow did not make the diamond 2 x 4", lambda s: s[1]["brush"] == "2x4"),
        ("the size's up arrow did not make it 3 x 4", lambda s: s[2]["brush"] == "3x4"),
        ("Rectangle did not keep its own size (2 x 1)", lambda s: s[3]["brush"] == "2x1"),
        ("in Rectangle the brush is not 3 x 1 tiles", lambda s: s[4]["brush"] == "3x1"),
        ("in Rectangle the 3 x 1 brush does not paint a row of 3 tiles", lambda s: s[4].get("brushrows") == "3"),
    ])


def solid_steps(output):
    """Each input's first line (its message) and its state (a dict), in order: [(input, message, state)]."""
    steps, last = [], None
    for line in output.splitlines():
        if line.startswith("  state: "):
            if last:
                steps.append((last[0], last[1], dict((k, v.strip('"')) for k, v in STATE_FIELD.findall(line))))
            last = None
        elif not line.startswith(" ") and " selected: " in line and last is None:  # (an input's line, not a message alone)
            inp, _, rest = line.partition(": ")
            last = (inp, rest.rpartition("selected: ")[2])
    return steps


def solid_step(steps, inp):
    """The first step of input `inp`: (message, state), or ("", {})."""
    return next(((m, s) for i, m, s in steps if i == inp), ("", {}))


def check_solid_brush(output):
    """Solid: the list is Isometric's, size 1 (1 x 1) puts one tile of the terrain's own, Undo takes it back."""
    steps = solid_steps(output)
    _, before = solid_step(steps, "wheel 560,690,0,-1:Alt")
    msg, click = solid_step(steps, "click 560,690")
    _, undo = solid_step(steps, "key Ctrl+Z")
    kinds = [s.get("kind") for i, _, s in steps if i == "key Ctrl+Alt+T"]
    if kinds != ["rect", "custom", "iso"]:
        return f"Ctrl+Alt+T went to {kinds}, not Tile, Custom and Isometric"
    iso = [s for i, _, s in steps if i == "key Ctrl+Alt+T"][-1]
    if before.get("kind") != "solid" or before.get("brush") != "1x1":
        return f"not Solid at size 1 (kind={before.get('kind')} brush={before.get('brush')})"
    if msg != "Placed 1 tile":
        return f"the click: {msg!r}, not 1 tile placed"
    if click.get("solidfill") != "yes":
        return f"the tile under the mouse is not one of Solar Array's own (solidfill={click.get('solidfill')})"
    if undo.get("terrain") != before.get("terrain"):
        return "Undo did not take the tiles back"
    if iso.get("kind") != "iso" or iso.get("palitems") != undo.get("palitems"):
        return f"Isometric's list is not Solid's ({iso.get('kind')}: {iso.get('palitems')} items, Solid {undo.get('palitems')})"
    return None


def check_solid_size3(output):
    """Solid at size 3: 3 x 1 tiles of the terrain."""
    msg, click = solid_step(solid_steps(output), "click 560,690")
    if msg != "Placed 3 tiles" or click.get("brush") != "3x1" or click.get("solidfill") != "yes":
        return f"the click: {msg!r} (brush {click.get('brush')}, solidfill={click.get('solidfill')}), not 3 tiles of the terrain at size 3"
    return None


def check_solid_mirror(output):
    """Solid's stroke with the left-right mirror puts twice the tiles of the stroke without it."""
    placed = [int(n) for i, m, _ in solid_steps(output) if i == "drag 520,650-600,650" for n in re.findall(r"^Placed (\d+) tiles", m)]
    if len(placed) != 2 or placed[0] < 2 or placed[1] != 2 * placed[0]:
        return f"the strokes placed {placed} tiles, not n and 2n"
    return None


def check_cmbw_solid(output):
    """Solid on a Cosmonarchy map: the mod terrain's own fill pieces; the list has the mod's terrains."""
    msg, click = solid_step(solid_steps(output), "click 560,690")
    if not msg.startswith("Placed ") or click.get("solidfill") != "yes":
        return f"the click: {msg!r} (solidfill={click.get('solidfill')}), not the mod terrain's fill pieces"
    return None


def check_terrain_kind_keys(output):
    """Ctrl+Alt+1 to 4: Terrain mode with Isometric, Rectangle, Tile or Custom."""
    steps = solid_steps(output)
    got = [(s.get("mode"), s.get("kind")) for i, _, s in steps if i.startswith("key Ctrl+Alt+")]
    want = [("Terrain", "rect"), ("Terrain", "solid"), ("Terrain", "custom"), ("Terrain", "iso"), ("Terrain", "solid")]
    return None if got == want else f"the keys gave {got}, not {want}"


def check_terrain_tools(kind):
    """The wheel gave Tile a brush of its own size; after the last input the terrain tools are of `kind` (Tile: of that size)."""
    def check(output):
        steps = solid_steps(output)
        def tools(s):  # its kind, and the side bar's Terrain panel: Isometric or not, its brush size
            return s.get("kind"), *s.get("sideT", "").split(":")[:2]
        before, now = next((tools(s) for i, _, s in steps if i.startswith("wheel ")), ()), tools(steps[-1][2])
        if before[:2] != ("rect", "rect") or before[2] == "2":
            return f"the tools were not Tile with a size of its own first: {before}"
        return None if now == (before if kind == "rect" else ("iso", "iso", "2")) else f"the map has the terrain tools {now}, not {kind}"
    return check


def check_rect_variants_repeat(output):
    """Group 16 (Road War's Asphalt) under the brush after each of the 60 clicks: the variants after the first empty
    megatile (7 and up) 1 % to 12 % of the samples, each common one (0 to 5) 10 % to 25 %."""
    steps = [s for i, _, s in solid_steps(output) if i == "click 800,500"]
    if len(steps) < 60:
        return f"{len(steps)} clicks, not 60"
    row = {}
    for s in steps:
        for part in s.get("tilehist", "").split("|"):
            if ":" in part:
                v, n = (int(x) for x in part.split(":"))
                if v >> 4 == 16:
                    row[v & 15] = row.get(v & 15, 0) + n
    total = sum(row.values())
    if total < 300:
        return f"only {total} samples of group 16"
    rare = sum(n for k, n in row.items() if k >= 7)
    odd = {k: n for k, n in row.items() if k < 6 and not 0.10 * total <= n <= 0.25 * total}
    if odd or not 0.01 * total <= rare <= 0.12 * total:
        return f"rare {100 * rare / total:.1f} %, common out of range {odd} ({sorted(row.items())})"
    return None


def check_rect_variants(group):
    """Rectangle's variants of tile group `group` (the left tiles of a fill): each common variant (before the group's
    first empty megatile; those the tiles show more than 3 % of the time) within half to twice their mean, and the rare
    ones together 1 % to 12 % (the game's rule: 1 in 20)."""
    def check(output):
        fills = re.findall(r"^click 800,500:Shift: .*selected: (.*)$", output, re.M)
        if not fills or not fills[-1].startswith("Replaced"):
            return f"the Fill: {fills[-1] if fills else None!r}, not tiles replaced"
        hists = re.findall(r"tilehist=(\S+)", output)
        if not hists:
            return "no tilehist= in the state lines"
        row = {}
        for part in hists[-1].split("|"):
            v, n = (int(x) for x in part.split(":"))
            if v >> 4 == group:
                row[v & 15] = n
        total = sum(row.values())
        if total < 500:
            return f"only {total} tiles of group {group}"
        common = {s: n for s, n in row.items() if n > 0.03 * total}
        rare = total - sum(common.values())
        mean = sum(common.values()) / len(common)
        odd = {s: n for s, n in common.items() if not 0.5 * mean <= n <= 2 * mean}
        if len(common) < 3 or odd:
            return f"group {group}: the common variants are not about as often ({sorted(common.items())})"
        if not 0.01 * total <= rare <= 0.12 * total:
            return f"group {group}: the rare variants are {100 * rare / total:.1f} % of {total} tiles (not 1 to 12 %)"
        return None
    return check


def check_tiles_brush(shape, outline, rows):
    """The brush of `shape` in Rectangle mode at size 7: its outline only (no tiles in the preview), or (the square)
    its tiles; the tiles that it paints are `rows` (the number in each row, from the top)."""
    def check(output):
        s = state_lines(output)
        if not s:
            return "no state lines"
        last = s[-1]
        if last.get("brushshape") != shape or not last.get("brush", "").startswith("7x"):
            return f"the brush is {last.get('brushshape')} {last.get('brush')}, not {shape} 7 x n"
        try:
            tiles, lines = (int(x) for x in last["tilepreview"].split("/"))
        except (KeyError, ValueError):
            return "no tilepreview in the state line"
        if outline and (tiles or lines < 8):
            return f"the {shape} shows {tiles} tiles and {lines} lines, not only its outline (GitHub #135, #136)"
        if not outline and (tiles < 49 or lines != 1):
            return f"the square shows {tiles} tiles and {lines} lines, not its 49 tiles and their box"
        if last.get("brushrows") != rows:
            return f"the {shape} paints the rows {last.get('brushrows')}, not {rows}"
        return None
    return check


def check_select_square(output):
    """Select's own shape at first is a square (not the brushes' diamond): a selection is made with it."""
    s = state_lines(output)
    if not s or s[-1].get("brushshape") != "square" or s[-1].get("tsel") == "-":
        return f"no square selection: {s[-1].get('brushshape') if s else '-'} {s[-1].get('tsel') if s else '-'}"
    return None


def check_select_shape(shape):
    """The terrain selection of `shape` is made, and its outline is drawn (8 lines or more: not a box)."""
    def check(output):
        s = state_lines(output)
        if not s or s[-1].get("brushshape") != shape or s[-1].get("tsel") == "-":
            return f"no {shape} selection: {s[-1].get('brushshape') if s else '-'} {s[-1].get('tsel') if s else '-'}"
        if int(s[-1].get("tsellines", "0")) < 8:
            return f"the {shape} selection's outline has {s[-1].get('tsellines')} lines, not 8 or more"
        return None
    return check


def check_iso_select_outline(least):
    """Isometric: the terrain selection (or the drag that makes it) has its outline on the diamonds' edges (`least`
    lines or more: not a box of tiles)."""
    def check(output):
        s = state_lines(output)
        if not s:
            return "no state line"
        if int(s[-1].get("tsellines", "0")) < least:
            return f"the selection's outline has {s[-1].get('tsellines')} lines, not {least} or more (not its diamonds)"
        return None
    return check


def check_brush_over_tiles(output):
    """The brush with the terrain under placed tiles gives the brush's tile again (GitHub #143)."""
    return expect(output, 12, [
        ("no tile under the mouse after the first click", lambda s: s[3]["tile"] != "-"),
        ("the click in Rectangle mode placed no other tile", lambda s: s[7]["tile"] != s[3]["tile"] and "Placed" in output),
        # (the same group: a click on the same terrain also gives new variants)
        ("the brush left the placed tile (GitHub #143)", lambda s: int(s[11]["tile"]) >> 4 == int(s[3]["tile"]) >> 4),
    ])


def check_rect_quick(output):
    """Q in Rectangle mode opens the picker with the tile groups; Enter picks a tile of the first (GitHub #141)."""
    return expect(output, 3, [
        ("Q did not open the quick picker", lambda s: s[0]["quick"] == "open"),
        ("Enter picked no tile", lambda s: s[2]["quick"] == "-" and int(s[2]["tilepicked"]) >= 0 and s[0]["tilepicked"] == "-1"),
        ("the pick is not a Solar Array tile", lambda s: re.search(r"^key Enter: .*Placing Group \d+, tile \d+ .*Solar Array", output, re.M)),
    ])


def check_rect_quick_scroll(output):
    """The quick picker of the tile groups went to its end; it kept the pictures of few groups, and no bitmap went in
    the frame that drew it."""
    s = state_lines(output)
    if len(s) < 2:
        return f"{len(s)} state lines, not 2 (the program stopped?)"
    try:
        top = [tuple(int(x) for x in d["quicktop"].split("/")) for d in s]
        pics = max(int(d["tilepics"]) for d in s)
        freed = int(s[-1]["freedinframe"])
    except (KeyError, ValueError):
        return "no quicktop, tilepics or freedinframe in the state lines"
    if s[0]["quick"] != "open" or s[-1]["quick"] != "open":
        return "Q did not open the quick picker, or it closed"
    last, rows = top[-1]
    if rows < 300 or last < rows - 30 or top[-2][0] != last:  # (its last page of the grid: about 30 of the rows)
        return f"the picker did not come to its end (row {top[-2][0]}, then {last} of {rows})"
    if pics > 100:
        return f"the picker kept the pictures of {pics} tile groups"
    if freed:
        return f"{freed} bitmaps went while the frame that drew them was not drawn yet (GitHub #148)"
    return None


def check_terrain_paste(output):
    """The Windows terrain_select, terrain_paste_ghost, terrain_pasted and terraincut: steps, with Undo."""
    return expect(output, 12, [
        ("the drag did not select terrain", lambda s: s[1]["tsel"] != "-"),
        ("Ctrl+V did not start the paste", lambda s: s[3]["paste"] == "terrain" and s[4]["paste"] == "terrain"),
        ("the click did not paste", lambda s: s[5]["terrain"] != s[4]["terrain"]),
        ("Undo did not take the paste back", lambda s: s[6]["terrain"] == s[4]["terrain"]),
        ("Esc did not stop the paste", lambda s: s[7]["paste"] == "none"),
        ("Cut did not change the terrain", lambda s: s[10]["terrain"] != s[9]["terrain"]),
        ("Undo did not take the cut back", lambda s: s[11]["terrain"] == s[9]["terrain"]),
    ])


def check_paste_symmetry(output):
    """A paste of terrain with a symmetry on says that its copies were pasted too, and how to turn it off (TER-31)."""
    line = next((l for l in output.splitlines() if l.startswith("click ")), "")
    if "Pasted" not in line:
        return f"the click did not paste: {line}"
    return None if "Symmetry is on, so its copies were pasted too. To turn it off: Alt+0." in line else f"no word on the symmetry: {line}"


def check_tiles_paste_center(output):
    """The tiles round the mouse after a paste of tiles are those round the middle of what was copied (TER-31)."""
    return expect(output, 7, [
        ("the drag did not select tiles", lambda s: s[1]["tsel"] != "-"),
        ("the two places have the same tiles", lambda s: s[2]["tilehist"] != s[3]["tilehist"]),
        ("Ctrl+V did not start the paste", lambda s: s[5]["paste"] == "terrain"),
        ("the paste's middle is not at the mouse", lambda s: s[6]["tilehist"] == s[2]["tilehist"]),
    ])


def check_overlay_look(solid, one=False):
    """The picture of the Buildable overlay (VIEW-82): `solid`, its two colors as they are on the map; else none of them.
    `one`: only the color Buildable shows: the green as it is, and no red."""
    def check(output):
        m = re.search(r"^wrote (.+\.png)\r?$", output, re.M)
        if not m:
            return "no picture"
        got = png_rows_to(m.group(1), 360)
        if isinstance(got, str):
            return got
        _, _, ch, rows = got
        dots = [tuple(rows[y][x * ch:x * ch + 3]) for y in range(120, 361, 16) for x in range(420, 1240, 16)]
        if one:
            green, red = dots.count((0x30, 0xD0, 0x50)), dots.count((0xE0, 0x30, 0x30))
            return None if green and not red and green < len(dots) else f"{green} green and {red} red of {len(dots)} places"
        plain = sum(d in ((0x30, 0xD0, 0x50), (0xE0, 0x30, 0x30)) for d in dots)
        tinted = sum(max(d) - sorted(d)[1] > 40 for d in dots)
        if solid and plain < len(dots) * 0.95:
            return f"{plain} of {len(dots)} places have the overlay's plain colors"
        if not solid and tinted > len(dots) * 0.05:
            return f"{tinted} of {len(dots)} places have a color of the overlay"
        return None
    return check


def check_terrain_paste_ghost(output):
    """The terrain paste follows the mouse (the picture shows its ghost)."""
    return expect(output, 5, [("the paste is not on", lambda s: s[4]["paste"] == "terrain")])  # (the selection goes: the copy follows the mouse)


def paste_ghost(step):
    """(units, red) of a units' paste ghost, or None."""
    p = step["paste"]
    return (int(p.split(":")[1]), int(p.split(":")[2][:-3])) if p.startswith("units:") else None


def check_paste_ghost(output):
    """The Windows paste_ghost step: the copy follows the mouse, green on ground."""
    return expect(output, 4, [
        ("the box selected no units", lambda s: s[0]["selected"] > 0),
        ("the paste is not on, or has red units on ground", lambda s: paste_ghost(s[3]) == (s[0]["selected"], 0)),
    ])


def check_paste_snap(output):
    """Snap units to grid: the first unit of the copy is on the grid lines, the others keep their places around it."""
    def places(s):
        return [tuple(map(int, p.split(","))) for p in s["pasteat"].split(";")]

    def around(s):
        p = places(s)
        return [(x - p[0][0], y - p[0][1]) for x, y in p]

    placed = re.search(r"^drag 755,522-805,554:.* 2 selected \(the first at (\d+),(\d+)\)", output, re.M)
    if not placed or any(int(v) % 32 for v in placed.groups()):
        return "the first pasted unit is not on the grid lines: " + (", ".join(placed.groups()) if placed else "none")
    return expect(output, 14, [
        ("the copy has only one unit", lambda s: len(places(s[7])) > 1),
        ("the first unit is on the lines without the option: this case shows nothing", lambda s: any(v % 32 for v in places(s[7])[0])),
        ("the first unit is not on the grid lines", lambda s: not any(v % 32 for v in places(s[10])[0])),
        ("the units moved relative to each other", lambda s: around(s[7]) == around(s[10])),
    ])


def check_paste_ghost_red(output):
    """The Windows paste_ghost_on_water_red step: over space (no ground) the copy is red."""
    return expect(output, 4, [
        ("the copy is not all red over space", lambda s: paste_ghost(s[3]) == (s[0]["selected"], s[0]["selected"])),
    ])


def check_paste_placed(output):
    """The Windows paste_placed step: a click places the copy; Undo takes it back."""
    return expect(output, 6, [
        ("the click did not place the copy", lambda s: s[4]["units"] == s[0]["units"] + s[0]["selected"]),
        ("Undo did not take the copy back", lambda s: s[5]["units"] == s[0]["units"]),
    ])


def check_paste_owner(output):
    """None when Ctrl+V let the selection go, 3 gave the copy to Player 3 and a click placed it."""
    s = steps(output)
    if len(s) != 6:
        return f"{len(s)} inputs with a state line, not 6"
    if not s[0]["selected"] or s[2]["selected"]:
        return f"selected {s[0]['selected']} at the drag, {s[2]['selected']} after Ctrl+V (not 0)"
    if "Paste 6 units for Player 3" not in "\n".join(l for l in output.splitlines() if l.startswith("key 3:")):
        return "3 did not give the copy to Player 3"
    if s[5]["units"] != s[0]["units"] + s[0]["selected"]:
        return "the click did not place the copy"
    return None


def check_terrain_keys(output):
    """None when 1, 3 and 0 in Terrain mode each picked another terrain (Painting ...) and the player stayed 1."""
    s = states(output)
    if [i for i, _ in s] != ["key 1", "key 3", "key 0"]:
        return f"input lines {[i for i, _ in s]}, not keys 1, 3, 0"
    picks = []
    for i, st in s:
        m = re.search(r" palette=(-?\d+)", st)
        if "mode=Terrain" not in st or " player=1 " not in st or not m or int(m.group(1)) < 0:
            return f"{i}: {st or 'no state'} (not Terrain mode, player 1 and a terrain picked)"
        picks.append(int(m.group(1)))
    if len(set(picks)) != 3:
        return f"the keys picked {picks} (not three terrains)"
    names = re.findall(r"^key [130]: .*: Painting (.+?)\r?$", output, re.M)
    if len(names) != 3:
        return f"{len(names)} Painting messages, not 3"
    return None


def check_player_keys(output):
    """The Windows player key steps: 3, then 5 and 0 on a selected unit, then 7 while placing."""
    return expect(output, 9, [
        ("3 did not pick player 3", lambda s: s[0]["player"] == "3"),
        ("the placed Marine is not player 3's", lambda s: s[2]["units"] == s[0]["units"] + 1 and s[2]["lastowner"] == "3"),
        ("the click did not select the Marine", lambda s: s[4]["selected"] == 1 and s[4]["owner"] == "3"),
        ("5 did not give the Marine to player 5", lambda s: s[5]["owner"] == "5" and s[5]["player"] == "3"),
        ("0 did not give the Marine to player 10 (or changed the placement's player)", lambda s: s[6]["owner"] == "10" and s[6]["player"] == "3"),
        ("7 while placing did not pick player 7 (or changed the Marine)", lambda s: s[8]["player"] == "7" and s[8]["lastowner"] == "10"),
    ])


def check_quick_click(output):
    """A click on the quick picker goes to it (its row picks), and a click outside it closes it (the main window takes
    the press): the mouse's points are the main window's, as on the screen."""
    return expect(output, 5, [
        ("Q did not open the quick picker", lambda s: s[0]["quick"] == "open" and s[1]["quick"] == "open"),
        ("the click on the picker's first row did not pick a unit and close it",
         lambda s: s[2]["quick"] == "-" and s[2]["palette"] != "-1" and s[1]["palette"] == "-1"),
        ("Q did not open the picker again", lambda s: s[3]["quick"] == "open"),
        ("the click outside the picker did not close it", lambda s: s[4]["quick"] == "-"),
        ("the click outside the picker did not go to the map (no unit placed)", lambda s: s[4]["units"] == s[3]["units"] + 1),
    ])


def check_terrain_other_map(output):
    """Terrain copied in one map pastes in a second map's tab (GitHub #146)."""
    s = steps(output)
    paste = [k for k, st in enumerate(s) if st["input"].startswith("key Ctrl+V")]
    if not paste:
        return "no Ctrl+V step"
    k = paste[-1]
    if "Orbital Relay" not in s[k].get("tab", ""):  # (the open replaces the unchanged first map: a new editor too)
        return f"Ctrl+V was not in the second map's tab ({s[k].get('tabs')} {s[k].get('tab')})"
    first = re.search(r"^Opened .*$", output, re.M)
    if not first or not re.search(r"\((platform|Space Platform)\)", first.group(0)):  # (the first map is of another tileset: a message, no paste)
        return None if re.search(r"^key Ctrl\+V: .*You can paste it only in a map of that tileset", output, re.M) else "no message for the other tileset"
    if s[k].get("paste") != "terrain":
        return "Ctrl+V in the second map did not start the paste of the first map's terrain"
    if s[-1].get("terrain") == s[k].get("terrain"):
        return "the click did not paste the terrain in the second map"
    return None


def check_units_other_map(output):
    """Units copied in one map paste in another map; the doodads of another tileset do not (a message says why)."""
    s = steps(output)
    paste = [k for k, st in enumerate(s) if st["input"].startswith("key Ctrl+V")]
    if len(paste) < 2:
        return "no Ctrl+V steps"
    k = paste[0]
    if "Orbital Relay" not in s[k].get("tab", ""):
        return f"Ctrl+V was not in the second map ({s[k].get('tabs')} {s[k].get('tab')})"
    if not re.search(r"^key Ctrl\+V: .*Paste \d+ units", output, re.M):
        return "Ctrl+V in the second map did not start the paste of the first map's units"
    if int(s[k + 2]["units"]) <= int(s[k]["units"]):
        return f"the click did not paste the units in the second map ({s[k]['units']} -> {s[k + 2]['units']})"
    first = re.search(r"^Opened .*$", output, re.M)
    if first and not re.search(r"\((platform|Space Platform)\)", first.group(0)) and not re.search(r"You can paste them only in a map of that tileset", output):
        return "no message for the doodads of another tileset"
    return None


def check_brush_sizes(output):
    """Isometric and Rectangle each keep their own brush size (GitHub #155)."""
    sizes = re.findall(r" brush=(\S+)", output)
    want = ["3x3", "4x4", "2x1", "1x1", "4x4", "1x1"]  # (Rectangle's diamond: half as high)
    if sizes[-6:] != want:
        return f"the brush sizes are {sizes[-6:]}, not {want}"
    return None


def check_quick_typing(output):
    """The quick picker types the keys that come to the main window under it (Windows), and Enter picks (GitHub #153)."""
    return expect(output, 3, [
        ("Q did not open the quick picker", lambda s: s[0]["quick"] == "open"),
        ("the typed text did not filter the picker's rows",
         lambda s: 0 < int(s[1]["quicktop"].split("/")[1]) < int(s[0]["quicktop"].split("/")[1])),
        ("Enter did not pick a unit and close the picker", lambda s: s[2]["quick"] == "-" and s[2]["palette"] != "-1"),
    ])


def check_tabs(output):
    """The Windows tab_previous and tab_closed steps: two tabs, Ctrl+Shift+Tab, Ctrl+Tab, Ctrl+W."""
    return expect(output, 3, [
        # (the map's tab is named after the --map file: any name but the project's)
        ("Ctrl+Shift+Tab did not go to the map's tab", lambda s: s[0]["tabs"] == "1/2" and s[0]["tab"] not in ("", "Sample")),
        ("Ctrl+Tab did not go to the project's tab", lambda s: s[1]["tabs"] == "2/2" and s[1]["tab"] == "Sample"),
        ("Ctrl+W did not close the project's tab", lambda s: s[2]["tabs"] == "1/1" and s[2]["tab"] == s[0]["tab"]),
    ])


STATE_LINE = re.compile(r"^(key|type|click|drag|move|wait) (.*?): (?:no map|\d+ units)")


def check_classic_ctrl(output):
    """Ctrl+click adds a trigger to the selected one or takes it out (TRG-20), and Del takes the chosen ones."""
    got = re.findall(r"the page has (\d+), selected (\d+)((?:, chosen [\d+]+)?)", "\n".join(s for _, s in states(output)))
    want = [("3", "1", ""), ("3", "3", ", chosen 1+3"), ("3", "2", ", chosen 1+2+3"), ("3", "1", ", chosen 1+3"), ("1", "1", "")]
    return None if got[-5:] == want else f"the triggers chosen: {got[-5:]}"


def states(output):
    """The input lines and the state line after each, in the order of the output: [(input, state)]."""
    out, last = [], None
    for line in output.splitlines():
        m = STATE_LINE.match(line)
        if m:
            last = m.group(1) + " " + m.group(2)
            out.append((last, ""))
        elif line.startswith("  state: ") and out and out[-1][0] == last:
            out[-1] = (last, line[9:])
    return out


def check_newpage_create(output):
    """None when no map was open before Create, and Create made a Badlands map of 128 x 128."""
    s = states(output)
    if len(s) != 1:
        return f"{len(s)} input lines, not 1"
    if "click 1444,922" != s[0][0] or not s[0][1].startswith("map: Badlands 128 x 128;"):
        return f"after Create: {s[0][1] or 'no map'} (not a Badlands map of 128 x 128)"
    return None


def newpage_last(output):
    """The New map page's last state line ("gen page: ..." or "new page: ..."), or ""."""
    s = [st for _, st in states(output) if st.startswith(("gen page: ", "new page: "))]
    return s[-1] if s else ""


def check_newpage_noise(output):
    """None when Noise made a preview of the terrain fields with no player parts, for these choices."""
    last = newpage_last(output)
    if not last.startswith("gen page: shapes ") or "for these choices" not in last or " ok 1 " not in last or " bases 0 paths" not in last:
        return f"not a Noise preview with no bases: {last[:240]}"
    if "start=noise bases=off" not in output:
        return "the ui line has no start=noise bases=off"
    return None


def check_newpage_made(output):
    """None when the last input left a map open (Create made it) and the page closed."""
    s = states(output)
    if not s or not s[-1][1].startswith("map: "):
        return f"no map after Create: {s[-1][1][:160] if s else 'no input lines'}"
    pages = re.findall(r"^  ui: page=(\w+)", output, re.M)
    if not pages or pages[-1] != "map":
        return f"the page after Create: {pages[-1] if pages else 'none'} (not the map)"
    return None


def check_newpage_zoom(output):
    """None when the wheel over the preview zoomed it one step."""
    last = newpage_last(output)
    m = re.search(r" zoom=([\d.]+)", last)
    if not m or abs(float(m.group(1)) - 1.2) > 0.011:
        return f"zoom {m.group(1) if m else 'none'} (not 1.2)"
    return None


def check_newpage_zoom_middle(output):
    """None when the middle button's drag moved the zoomed preview (the pan after the drag is not the pan before)."""
    pans = re.findall(r" zoom=([\d.]+) pan=(\d+),(\d+)", output)
    if len(pans) < 2:
        return f"{len(pans)} pan values, not 2 or more"
    if float(pans[-1][0]) <= 1:
        return f"the preview is not zoomed in ({pans[-1][0]})"
    if pans[-1][1:] == pans[-2][1:]:
        return f"the pan did not change ({pans[-1][1]},{pans[-1][2]})"
    if not (int(pans[-1][1]) > int(pans[-2][1]) and int(pans[-1][2]) > int(pans[-2][2])):
        return f"the map did not follow the mouse: pan {pans[-2][1:]} to {pans[-1][1:]}"
    return None


def check_newpage_doodads(output):
    """None when Create made a map with doodads."""
    m = re.findall(r"^  ui: page=map .* doodads=(\d+)", output, re.M)
    if not m:
        return "no map after Create"
    if int(m[-1]) < 10:
        return f"the map has {m[-1]} doodads (not 10 or more)"
    return None


def check_newpage_bases(output, blank=False):
    """None when Add bases put start locations and bases on the terrain, and each start reaches the others."""
    at = {}
    for on, ok, rush, bases, h in re.findall(r" addbases ([01]) .*?for these choices; ok ([01]) try \d+ rush (\d+) natural \d+ bases (\d+)[\s\S]*?tileshash=([0-9a-f]{8})", output):
        at[int(on)] = (int(ok), int(rush), int(bases), h)
    if 1 not in at:
        return f"no preview with bases (have {sorted(at)})"
    ok, rush, bases, h = at[1]
    if not ok or rush <= 0 or bases < 4:
        return f"the map with bases: ok {ok}, rush {rush}, {bases} bases"
    if blank:
        return None
    if 0 not in at:
        return "no preview with no bases"
    if at[0][3] == h:
        return f"the bases made no ground: the tiles with bases are the tiles with no bases ({h})"
    if not re.search(r" symmetry [1-4] addbases 1 ", output):
        return "Add bases selected no symmetry"
    return None


def check_newpage_base_drag(output):
    """None when the drag of a base pinned it and the map with the pin passes the check."""
    last = newpage_last(output)
    if " n2=" not in last or "for these choices" not in last or " ok 1 " not in last:
        return f"no pinned base n2 with a map that passes: {last[:300]}"
    return None


def check_newpage_base_size(output):
    """None when the drag of a base's handle gave its pin a larger radius and the map passes the check."""
    last = newpage_last(output)
    if not re.search(r" n2=[0-9.]+,[0-9.]+,1[0-9]\.", last) or "for these choices" not in last or " ok 1 " not in last:
        return f"no pin n2 with a radius of 10 or more and a map that passes: {last[:300]}"
    return None


def check_newpage_tall(output):
    """None when the page made a map of 128 x 192 with 2 bases (2 players, no expansions)."""
    last = newpage_last(output)
    if " tall 192 " not in last or " players 2 perplayer 1 " not in last or "for these choices" not in last or " bases 2 ramps" not in last:
        return f"not a map of 128 x 192 with 2 bases: {last[:400]}"
    return None


def check_newpage_number_wheel(output):
    """None when the wheel over the Players box made it 3."""
    last = newpage_last(output)
    if " players 3 " not in last:
        return f"not 3 players: {last[:120]}"
    return None


def check_newpage_field_handle(output):
    """None when the drag of the bar's first handle made the first field larger than 17."""
    last = newpage_last(output)
    m = re.search(r"shapes layers \d+:(\d+):", last)
    if not m or int(m.group(1)) <= 17:
        return f"the first field's amount is {m.group(1) if m else 'not there'} (not more than 17): {last[:120]}"
    return None


def check_newpage_field_zero(output):
    """None when the drag to 0 and up again made the last field large, and the other fields are as they were."""
    last = newpage_last(output)
    m = re.search(r"shapes layers ((?:\d+(?::\d+)+ )+)", last)
    amounts = [int(f.split(":")[1]) for f in m.group(1).split()] if m else []
    if amounts[:-1] != [17, 13, 5, 4] or amounts[-1] <= 20:
        return f"the fields' amounts are {amounts} (not 17, 13, 5, 4 and more than 20): {last[:120]}"
    return None


def check_newpage_cmbw_noise(output):
    """None when a Cosmonarchy BW map's page made a Noise preview."""
    last = newpage_last(output)
    if not last.startswith("gen page: shapes ") or "for these choices" not in last or " ok 1 " not in last:
        return f"not a Noise preview: {last[:240]}"
    if "new=cosmonarchy start=noise" not in output:
        return "the ui line has no new=cosmonarchy start=noise"
    return None


GENPAGE_STATE = re.compile(r"^gen page: .* seed (\d+)((?: [nxl]\d+=?[-\d.,]*)*); (\d+) previews, (for these choices|for other choices); "
                           r"ok (\d) try (\d+) rush (\d+) natural (\d+) bases (\d+) ramps (\d+); history (\d+) of (\d+); (busy|idle)(.*)$")


def genpage_states(output):
    """The Generate map page's state after each input: [(input, seed, pins, previews, for these choices, ok, bases,
    history at, natural0 widget)], or None when a line is not one."""
    out = []
    for what, st in states(output):
        m = GENPAGE_STATE.match(st)
        if not m:
            return None
        nat = re.search(r"natural0@(\d+,\d+)", m.group(14))
        out.append((what, int(m.group(1)), m.group(2).strip(), int(m.group(3)), m.group(4) == "for these choices", m.group(5) == "1",
                    int(m.group(9)), int(m.group(11)), nat.group(1) if nat else ""))
    return out


def check_genpage_pin(output):
    """None when the first preview came, the drag pinned player 1's natural (n1 in the seed code), Generate again kept the
    pin and the natural's place with a new seed, and Back gave the first seed with the pin."""
    s = genpage_states(output)
    if not s or len(s) != 7:
        return f"{len(s) if s else 0} Generate map page state lines, not 7"
    first, drag, after, again, again_w, back, back_w = s
    if first[3] < 1 or not first[4] or first[6] != 16:
        return f"the first wait: {first} (no preview of 16 bases for the choices)"
    if "n1=" not in drag[2]:
        return f"after the drag: the seed code has no pin of the natural ({drag[1]} {drag[2]})"
    if again[1] == drag[1] or again[2] != drag[2]:
        return f"Generate again: seed {again[1]} pins '{again[2]}' (not a new seed with the same pins)"
    if not again_w[4] or again_w[8] != after[8]:
        return f"the natural moved with the new seed ({after[8]} to {again_w[8]}), or the preview is not for the choices"
    if back[1] != drag[1] or back[2] != drag[2] or back[7] != 1:
        return f"Back: seed {back[1]} pins '{back[2]}' at {back[7]} (not the first seed with the pin)"
    return None


def check_genpage_add(output):
    """None when the seed code has the added high ground (h0) and lake (w1), and each shows for the 4 players."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if not s:
        return "no Generate map page state lines"
    last = s[-1]
    if " h0=" not in last or " w1=" not in last:
        return f"the seed code has no added high ground and lake: {last[:240]}"
    if len(re.findall(r" high0_\d@", last)) != 4 or len(re.findall(r" lake1_\d@", last)) != 4:
        return "the added features do not show once for each of the 4 players"
    return None


def check_genpage_shapes(output):
    """None when the page made a Noise map with a mirror for these choices."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if not s:
        return "no Generate map page state lines"
    last = s[-1]
    if not last.startswith("gen page: shapes ") or " era 0 symmetry 1 addbases 0 " not in last or "for these choices" not in last or " ok 1 " not in last:
        return f"not a Noise preview with a mirror: {last[:240]}"
    return None


def check_genpage_image(output):
    """None when the page made an Image map from the chosen image for these choices."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if not s:
        return "no Generate map page state lines"
    last = s[-1]
    if not last.startswith("gen page: image korean_map.png ") or "for these choices" not in last or " ok 1 " not in last:
        return f"not an Image preview of korean_map.png: {last[:240]}"
    return None


def check_genpage_image_tiles(output, light=False):
    """None when the page made an Image map as tiles (Match Colors, or Light and saturation) for these choices."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if not s:
        return "no Generate map page state lines"
    last = s[-1]
    want = f" tiles 1 light {int(light)} "
    if not last.startswith("gen page: image korean_map.png ") or want not in last or "for these choices" not in last or " ok 1 " not in last:
        return f"not an Image preview as tiles ({want.strip()}): {last[:240]}"
    return None


def check_genpage_image_light(output):
    return check_genpage_image_tiles(output, True)


def check_genpage_image_hue(output):
    """None when the tiles of the image at Hue 120 are not the tiles at Hue 0."""
    at = {}
    for hue, which, h in re.findall(r" tiles 1 .*? hue (-?\d+) .*?for (these|other) choices[\s\S]*?tileshash=([0-9a-f]{8})", output):
        if which == "these":
            at[int(hue)] = h
    if 0 not in at or 120 not in at:
        return f"no preview for Hue 0 and Hue 120 (have {sorted(at)})"
    if at[0] == at[120]:
        return f"Hue 120 gives the same tiles as Hue 0 ({at[0]})"
    return None


def check_genpage_image_colors(output):
    """None when the page made an Image map from the image's colors (the Satellite way) for these choices."""
    last = newpage_last(output)
    if not last.startswith("gen page: image korean_map.png ") or " colors 1 " not in last or " rule 1 " not in last or \
            "for these choices" not in last or " ok 1 " not in last:
        return f"not an Image preview from the colors: {last[:240]}"
    return None


def check_genpage_remix(output):
    """None when the page made a Remix of Crescent Moon for these choices."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if not s:
        return "no Generate map page state lines"
    last = s[-1]
    if not last.startswith("gen page: remix of (4)Crescent Moon.scx ") or "for these choices" not in last or " ok 1 " not in last or "; learned maps 1 " not in last:
        return f"not a Remix preview of Crescent Moon: {last[:240]}"
    return None


def check_genpage_random(output):
    """None when Random settings changed the settings and the seed, and the last preview is for them."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if len(s) < 2:
        return f"{len(s)} Generate map page state lines, not 2"
    before, after = (x.split(";")[0] for x in (s[0], s[-1]))
    if before == after:
        return f"the settings and the seed did not change: {after}"
    if "for these choices" not in s[-1]:
        return f"the last preview is not for the new settings: {s[-1][:200]}"
    return None


def check_genpage_neutral(output):
    """None when the last state has 2 players, 8 bases a player and a base in the neutral color."""
    s = [st for _, st in states(output) if st.startswith("gen page: ")]
    if not s:
        return "no Generate map page state lines"
    last = s[-1]
    if " players 2 " not in last or " bases 8 " not in last:
        return f"the last state is not 2 players with 8 bases: {last[:160]}"
    m = re.search(r"; neutral (\d+)", last)
    if not m or int(m.group(1)) < 1:
        return f"no base in the neutral color ({m.group(0) if m else 'no neutral count'})"
    return None



def check_cmbw_data(output):
    states = [l for l in output.splitlines() if "state: data: units 300:" in l]
    bad = []
    for at, what in ((lambda s: "Hit Points=25600 (stock 10240)" in s, "the edit"), (lambda s: "no changed values" in s, "Undo"),
                     (lambda s: "Hit Points=25600" in s and "Air Weapon" not in s, "Redo"), (lambda s: "Air Weapon=130" in s, "no air weapon")):
        k = next((i for i, s in enumerate(states) if at(s)), -1)
        if k < 0:
            bad.append(what)
        else:
            states = states[k + 1:]
    if "table_edit unit 300 health 25600" not in output:
        bad.append("the trigger has the change")
    return "; ".join("not found: " + b for b in bad) or None


def check_cmbw_sprite(output):
    return None if "unit_sprite * 300 sprite_id 151" in output else "the trigger does not have the unit's sprite"


def check_cmbw_labels(output):
    if "bonus shows as Armor penetration" not in output:
        return "Damage bonus is not Armor penetration"
    picked = [l for l in output.splitlines() if l.startswith("list: picked")]
    return None if len(picked) == 2 and "Javelin Cannons" in picked[0] and "Gauss Rifle" in picked[1] else f"the labels are {picked}"


def check_data_edits(output):
    """None when the number, the flag and the picked value went into the entry, and three Undo steps took them out."""
    s = [st for _, st in states(output)]
    if len(s) != 10:
        return f"{len(s)} input lines, not 10"
    want = [(2, "Hit Points=12800 "), (3, "Shield Enable=1 "), (6, "Unit Size=2 ")]  # (the picker's inputs come before its click)
    for i, text in want:
        if text not in s[i]:
            return f"input {i + 1}: {s[i]} (no {text.strip()})"
    if "Unit Size=" in s[7] or "Shield Enable=" not in s[7]:
        return f"the first Undo: {s[7]}"
    if "Shield Enable=" in s[8] or "Hit Points=12800 " not in s[8]:
        return f"the second Undo: {s[8]}"
    if "no changed values; 0 undo steps, 3 redo steps" not in s[9]:
        return f"the third Undo: {s[9]}"
    return None


def check_mod_edit(output):
    """None when Hit points went into the mod's table, Undo and Redo worked, the other keys did nothing, and the mod was exported."""
    s = [st for _, st in states(output)]
    if "mod: open (yes)" not in output or len(s) != 7:
        return f"the mod did not open, or {len(s)} input lines, not 7"
    for i in (2, 4, 5, 6):
        if "Hit Points=12800 " not in s[i]:
            return f"input {i + 1}: {s[i]}"
    if "no changed values; 0 undo steps, 1 redo steps" not in s[3]:
        return f"the Undo: {s[3]}"
    return None if "mod export: Exported the mod to " in output else "no export"


def check_mod_page(output):
    """None when mtl went on, a value went into its settings, and Undo and Redo worked."""
    s = [st for _, st in states(output)]
    if "mod: open (yes)" not in output or len(s) != 8:
        return f"the mod did not open, or {len(s)} input lines, not 8"
    want = ["mod plugins=mtl, problems=0 steps=%d page=" % n for n in (0, 1, 0, 1)]
    return None if all(a.startswith(b) for a, b in zip([s[1], s[5], s[6], s[7]], want)) else f"the states: {s}"


def check_effects(*want):
    """The unit effects or the auras of the mod's file after the last input have each of `want`, and mtl has no problem with them."""
    def check(output):
        last = states(output)[-1][1]
        if "problems=0 " not in last:
            return f"problems: {last}"
        missing = [w for w in want if w not in last]
        return None if not missing else f"no {missing} in {last}"
    return check


def check_map_mod(light):
    """None when the map opened with the test mod: its name for the Marine, and the light that it starts with."""
    want = f'map mod: light-mod; unit 0 "Test Marine"; light {light}'
    return lambda output: None if want in output else f"no line {want!r}"


def check_mod_add(output):
    """None when the copy of weapon 0 became weapon 131 and took a value, and the Undo steps took both away."""
    s = [st for _, st in states(output)]
    if len(s) != 7:
        return f"{len(s)} input lines, not 7"
    for i, want in ((0, "weapons 131: no changed values; 1 undo steps"), (3, "weapons 131: Damage Amount=77 "), (4, "weapons 131: no changed values; 1 undo steps, 1 redo"),
                    (5, "weapons 0: no changed values; 0 undo steps, 2 redo"), (6, "1 undo steps, 1 redo")):
        if want not in s[i]:
            return f"input {i + 1}: {s[i]} (no {want})"
    return None


def check_mod_typing(output):
    """None when the value typed in one mod is in that mod only after a tab switch."""
    s = [st for _, st in states(output)]
    if len(s) != 7:
        return f"{len(s)} input lines, not 7"
    if not s[2].startswith("mod plugins="):  # (the other mod shows its first page; Ctrl+2 goes to its Data)
        return f"the switch: {s[2]}"
    if "no changed values; 0 undo steps" not in s[4]:  # (the line of Ctrl+2 itself: the other mod's tables come with the first frame)
        return f"the other mod: {s[4]}"
    return None if "Hit Points=12800 " in s[6] else f"the mod: {s[6]}"


def quick_check(want, what):
    def check(output):
        s = states(output)
        if len(s) != 1:
            return f"{len(s)} input lines, not 1"
        if want not in s[0][1]:
            return f"{what}: {s[0][1]} (no {want})"
        return None
    return check


def player_ticks(output):
    """The image player's ticks (--check imageplayer): for each tick a list of (image, frame, draw function)."""
    ticks = []
    for line in re.findall(r"^tick \d+:(.*)$", output, re.M):
        draws = []
        for d in line.split():
            m = re.fullmatch(r"(\d+)/(\d+)(?::df(\d+))?", d)
            if m:
                draws.append((int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)))
        ticks.append(draws)
    return ticks


def check_player_follows(shadow, main, ticks):
    """None when the player ran `ticks` ticks and, from the second tick on, the shadow image shows the main image's frame
    in each tick (no tick where the images are made again and the shadow shows its first frame)."""
    def check(output):
        t = player_ticks(output)
        if len(t) != ticks:
            return f"{len(t)} ticks of the image player, not {ticks}"
        for n, draws in enumerate(t[1:], 1):
            s = [f for i, f, _ in draws if i == shadow]
            m = [f for i, f, _ in draws if i == main]
            if len(s) != 1 or len(m) != 1:
                return f"tick {n}: {len(s)} images {shadow} and {len(m)} images {main}, not one each"
            if s[0] != m[0]:
                return f"tick {n}: the shadow ({shadow}) shows frame {s[0]}, the image ({main}) frame {m[0]}"
        return None
    return check


def check_player_count(image, want, ticks):
    """None when in each of the player's `ticks` ticks the stage draws `image` at most `want` times (and in the first
    exactly `want` times)."""
    def check(output):
        t = player_ticks(output)
        if len(t) != ticks:
            return f"{len(t)} ticks of the image player, not {ticks}"
        for n, draws in enumerate(t):
            k = sum(1 for i, _, _ in draws if i == image)
            if k > want or (n == 0 and k != want):
                return f"tick {n}: image {image} drawn {k} times, not {want}"
        return None
    return check


def check_player_bullets(ticks, bullets):
    """None when the player ran `ticks` ticks and fired `bullets`, in their order: (the first tick that shows it, the first
    tick of its hit, the hit's x and y from the sprite)."""
    def check(output):
        rows = re.findall(r"^tick (\d+):(.*)$", output, re.M)
        if len(rows) != ticks:
            return f"{len(rows)} ticks of the image player, not {ticks}"
        first, hit = {}, {}
        for t, (_, row) in enumerate(rows):
            for kind, n, x, y in re.findall(r" (bullet|hit)(\d+):\d+/\d+@(-?\d+),(-?\d+)", row):
                first.setdefault(int(n), t)
                if kind == "hit":
                    hit.setdefault(int(n), (t, int(x), int(y)))
        got = [(first[n], *hit.get(n, (None, None, None))) for n in sorted(first)]
        return None if got == bullets else f"bullets (first tick, tick of the hit, x, y): {got}, not {bullets}"
    return check


def check_data_form(columns):
    """None when the Data form (--check dataform) has `columns` columns ("two columns" or "one column"), with two
    columns the pictures right of the fields, its parts' rectangles and its buttons' rectangles do not go over each
    other, and each part is inside the form's width."""
    def check(output):
        m = re.search(r"^data form: (\d+) px wide, (two columns|one column)\s*$", output, re.M)
        if not m:
            return "no data form line"
        width, got = int(m.group(1)), m.group(2)
        if got != columns:
            return f"the form ({width} px) has {got}, not {columns}"
        parts = [(w, tuple(map(int, r.split(",")))) for w, r in re.findall(r"^form part: (.+) (-?\d+,-?\d+,-?\d+,-?\d+)\s*$", output, re.M)]
        buttons = [(w, tuple(map(int, r.split(",")))) for r, w in re.findall(r"^form button: (-?\d+,-?\d+,-?\d+,-?\d+) ?(.*?)\s*$", output, re.M)]
        if not parts or not any(w.startswith("pictures") for w, _ in parts):
            return f"{len(parts)} parts, no pictures"

        def over(a, b):
            return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]
        for kind, items in (("part", parts), ("button", buttons)):
            for i, (wa, a) in enumerate(items):
                for wb, b in items[i + 1:]:
                    if over(a, b):
                        return f"the {kind}s {wa} {a} and {wb} {b} go over each other"
        for w, r in parts:
            if r[0] < 0 or r[2] > width:
                return f"the part {w} {r} is not inside the form (0 to {width})"
        if columns == "two columns":
            for w, r in parts:
                if w.startswith("pictures") and not all(r[0] >= f[2] for x, f in parts if x.startswith("fields")):
                    return f"the pictures {w} {r} are not right of the fields"
        return None
    return check


def check_double_click_rows(sel, plays):
    """None when the two quick clicks on two rows selected the second (no play) and the double click played one sound."""
    def check(output):
        s = states(output)
        if len(s) != 3:
            return f"{len(s)} input lines, not 3"
        if sel[0] not in s[1][1] or "0 plays" not in s[1][1]:
            return f"two quick clicks on two rows: {s[1][1]} (not {sel[0]} with no play)"
        if sel[1] not in s[2][1] or plays not in s[2][1]:
            return f"a double click on one row: {s[2][1]} (not {sel[1]}, {plays})"
        return None
    return check


def check_caret_lines(want):
    """None when each field's caret is at the end of its drawn letters after the long text, in `want` fields."""
    def check(output):
        lines = re.findall(r'focus: (?:text|rich) field at [^"]*"(\w*)" \[caret at (\d+), the letters end at (\d+) \((yes|WRONG)\)\]', output)
        long_ = [m for m in lines if len(m[0]) >= 40]
        if len(long_) != want:
            return f"{len(long_)} fields with the long text, not {want}"
        for text, caret, end, ok in long_:
            if ok != "yes":
                return f"the caret at {caret}, the letters end at {end} (after {len(text)} letters)"
        return None
    return check


def check_no_still_handles(output):
    """None when no diagram handle is on a part that the mouse cannot drag."""
    m = re.search(r"; (\d+) handles, (\d+) not dragged", output)
    if m and m.group(2) != "0":
        return f"{m.group(2)} of {m.group(1)} handles cannot be dragged"
    if not re.search(r"^move 10,10: ", output, re.M):
        return "no input line"
    return None


def check_range_handles(output):
    """None when the weapon's diagrams have handles and each one drags."""
    m = re.search(r"; (\d+) handles, (\d+) not dragged", output)
    if not m or m.group(1) == "0":
        return "no handles (the state line does not count them)"
    if m.group(2) != "0":
        return f"{m.group(2)} of {m.group(1)} handles cannot be dragged"
    return None


def check_location_inverted(output):
    """None when the Type list followed the typed edges, a picked type swapped the edges (the same numbers), OK put
    them in as they were and Undo took them back."""
    s = steps(output)
    by = {st["input"]: st for st in s}
    typed = [(st.get("locedges"), st.get("locprops")) for st in s if st["input"].startswith("type ")]
    want = [("0,2592,928,2880", "Normal"), ("0,0,928,2880", "Normal"), ("0,0,32,2880", "Normal"), ("0,0,32,32", "Normal"),
            ("64,0,32,32", "Inverted left and right")]
    if typed != want:
        return f"the edges and the Type list after each typed edge: {typed}"
    picked = [(st.get("locedges"), st.get("locprops")) for st in s if st["input"] in ("key Up", "key Down")]
    want = [("32,0,64,32", "Normal"), ("64,0,32,32", "Inverted left and right"), ("32,32,64,0", "Inverted top and bottom")]
    if picked != want:
        return f"the edges after each type picked in the list: {picked}"
    enter = [st for st in s if st["input"] == "key Enter"]
    if len(enter) != 2 or enter[1].get("edges") != "32,32,64,0" or "locprops" in enter[1]:
        return f"after OK: edges {enter[-1].get('edges') if enter else None} (not 32,32,64,0 as in the dialog)"
    undo = by.get("key Ctrl+Z")
    if not undo or undo.get("edges") != s[0].get("edges"):
        return f"Undo: edges {undo.get('edges') if undo else None}, not {s[0].get('edges')}"
    return None


def check_picker_typing(output):
    """None when the picker's search took the typed text, the composition, Korean and Backspace, and filtered its rows."""
    seen = []
    cur = None
    for line in output.splitlines():
        m = re.match(r"^(key|type|ime|click) (.*?): ", line)
        if m:
            cur = {"input": f"{m.group(1)} {m.group(2)}"}
            seen.append(cur)
        elif cur is not None and line.startswith("  picker: "):
            pm = re.match(r'  picker: search "(.*)", (\d+) rows: ?(.*)$', line)
            if pm:
                cur["search"], cur["rows"], cur["names"] = pm.group(1), int(pm.group(2)), pm.group(3)
        elif cur is not None and line.startswith("  focus: "):
            cm = re.search(r'composing "(.*?)"', line)
            cur["composing"] = cm.group(1) if cm else None
    want = [("type Med", "Med", 1, "Medium"), ("ime \ud55c", "Med", 1, "Medium"), ("type \ud55c", "Med\ud55c", 0, ""),
            ("key Backspace", "Med", 1, "Medium")]
    for i, (inp, search, rows, names) in enumerate(want):
        if i >= len(seen) or seen[i]["input"] != inp:
            return f"input {i + 1}: {seen[i]['input'] if i < len(seen) else 'none'}, not {inp}"
        got = seen[i]
        if got.get("search") != search or got.get("rows") != rows or got.get("names") != names:
            return f"after {inp}: search {got.get('search')!r}, {got.get('rows')} rows {got.get('names')!r} (not {search!r}, {rows} {names!r})"
    if seen[1].get("composing") != "\ud55c":
        return f"the input method's text is not in the search box: {seen[1].get('composing')!r}"
    return None


def check_trigger_edits(output):
    """None when the block was added, its value changed, Delete removed it, Undo gave it back and then its old value."""
    lines = states(output)
    if len(lines) != 10:
        return f"{len(lines)} input lines, not 10"
    if '"New trigger"; 1 conditions: cond.always(); 0 actions' not in lines[0][1]:
        return f"New trigger: {lines[0][1]}"
    by = dict(lines)
    added, changed, deleted = by.get("click 460,371", ""), by.get("click 827,376", ""), by.get("key Del", "")
    undos = [st for k, st in lines if k == "key Ctrl+Z"]
    m = re.search(r"1 actions: (act\.\w+\([^)]*,)(\d+)\)$", added)  # (the amount is the block's last value)
    if not m:
        return f"Add action: {added}"
    edited = m.group(1) + "800)"
    if not changed.endswith(edited):
        return f"the value: {changed} (not 800)"
    if not deleted.endswith("0 actions:"):
        return f"Delete: {deleted}"
    if len(undos) != 2 or not undos[0].endswith(edited) or not undos[1].endswith(m.group(1) + m.group(2) + ")"):
        return f"Undo: {undos} (not the block with 800, then with {m.group(2)})"
    return None


HISTORY_LINE = re.compile(r"^history: (\d+) done, (\d+) to redo, map ([0-9a-f]+): (.*)$")


def history_lines(output):
    """The script's "history" lines: (steps done, steps to redo, the map's hash, the names (the newest first), the
    workspace's state line after it)."""
    out = []
    for line in output.splitlines():
        m = HISTORY_LINE.match(line)
        if m:
            names = [n for n in m.group(4).split(" | ") if n]
            out.append([int(m.group(1)), int(m.group(2)), m.group(3), names, ""])
        elif line.startswith("  history state: ") and out:  # (without the Data state's counts of steps: they are in the line before)
            out[-1][4] = re.sub(r"; \d+ undo steps, \d+ redo steps", "", line[len("  history state: "):])
    return out


def history_jumps(h, steps, key):
    """None when the history lines h, after `steps` edits (a line after each), have the jump back to the second step
    and then the jump forward to the last step: the counts, and the same document (key 2: the map's hash, 4: the
    workspace's state) as after those steps; else the reason."""
    if len(h) < steps + 2:
        return f"{len(h)} history lines, not {steps + 2}"
    for i in range(steps):
        if h[i][0] != i + 1 or h[i][1] != 0:
            return f"after edit {i + 1}: {h[i][0]} steps done, {h[i][1]} to redo"
        if len(h[i][3]) != i + 1:
            return f"after edit {i + 1}: {len(h[i][3])} names ({h[i][3]})"
    back, forward = h[steps], h[steps + 1]
    if back[0] != 2 or back[1] != steps - 2:
        return f"the jump to the second step: {back[0]} done, {back[1]} to redo (not 2 and {steps - 2})"
    if back[key] != h[1][key]:
        return f"after the jump back, not as after the second step: {back[key]} (not {h[1][key]})"
    if back[3] != h[1][3]:
        return f"the names after the jump back: {back[3]} (not {h[1][3]})"
    if forward[0] != steps or forward[1] != 0 or forward[key] != h[steps - 1][key]:
        return f"the jump forward: {forward[0]} done, {forward[1]} to redo, {forward[key]} (not as after the last edit: {h[steps - 1][key]})"
    return None


def check_undo_history(output):
    """None when the map's undo history has the four edits with their names (the newest first), the pick of the second
    step gives the map after that step, the pick of the newest gives the map after the last edit, and Ctrl+Z says the
    step's name."""
    h = history_lines(output)
    problem = history_jumps(h, 4, 2)
    if problem:
        return problem
    names = h[3][3]
    if names[1:] != ["Delete 1 unit", "Add 1 unit", "Add 1 unit"] or not re.fullmatch(r"Delete \d+ units", names[0]):
        return f"the names: {names}"
    rows = ", ".join(names + ["Start of the history"])
    if f'picker: search "", {len(names) + 1} rows: {rows}' not in output:
        return f"the list does not show the steps (the newest at the top) and the start: {rows}"
    if "Undo: 2 steps" not in output or "Redo: 2 steps" not in output:
        return "the status bar does not say the jumps (Undo: 2 steps, Redo: 2 steps)"
    if len(h) < 7 or h[6][0] != 3 or h[6][2] != h[2][2]:
        return "Ctrl+Z after the jump forward does not give the map after the third edit"
    if f"Undo: {names[0]}" not in output:
        return f"the status bar after Ctrl+Z does not say Undo: {names[0]}"
    return None


def check_data_undo_history(output):
    """None when the Data workspace's undo history has the three edits of the Marine, and the jumps give the entry's
    values as after the second step and after the last."""
    h = history_lines(output)
    problem = history_jumps(h, 3, 4)
    if problem:
        return problem
    names = h[2][3]
    if not all("(Units): Change " in n for n in names) or not names[2].endswith("Hit Points") or \
            not all(n.endswith("Shield Enable") for n in names[:2]):
        return f"the names: {names} (not Shield Enable, Shield Enable, Hit Points of the Marine)"
    if h[0][4] == h[1][4] or h[1][4] == h[2][4]:
        return "an edit did not change the entry's state"
    return None


def check_trigger_undo_history(output):
    """None when the Triggers workspace's undo history has the four edits with their names, and the jumps give the
    trigger as after the second step and after the last."""
    h = history_lines(output)
    problem = history_jumps(h, 4, 4)
    if problem:
        return problem
    names = h[3][3]
    if names[3] != "Add New trigger" or not all(n.startswith("New trigger: ") for n in names[:3]):
        return f"the names: {names}"
    if [n.split(": ", 1)[1].split()[0] for n in names[:3]] != ["Delete", "Change", "Add"]:
        return f"the block steps: {names[:3]} (not Delete, Change, Add)"
    return None


def check_classic_find(output):
    """None when the search hid the trigger (selected 0) and the find selected it again (selected 1)."""
    s = states(output)
    if len(s) < 3:
        return f"{len(s)} input lines"
    if "selected 0" not in s[1][1]:
        return "the search did not hide the trigger: " + s[1][1]
    if "selected 1" not in s[-1][1]:
        return "the find did not select the trigger: " + s[-1][1]
    return None


def check_classic_searchkey(output):
    """None when Ctrl+F gave the search box the keyboard: the words typed after it hid the trigger (selected 0)."""
    s = states(output)
    if len(s) < 2 or "selected 1" not in s[0][1] or "selected 0" not in s[-1][1]:
        return "the words did not go to the search: " + (s[-1][1] if s else "no input lines")
    return "Ctrl+F showed the fog" if "Fog of war: " in output else None


def check_classic_quickadd(output):
    """None when Q opened the quick picker (its field has the typed words) and Enter added one action to the trigger."""
    s = states(output)
    if len(s) < 3:
        return f"{len(s)} input lines, not 3"
    before = re.search(r"selected \d+ \(players [^;]*; \d+ conditions, (\d+) actions\)", s[0][1])
    after = re.search(r"selected \d+ \(players [^;]*; \d+ conditions, (\d+) actions\)", s[-1][1])
    if not before or not after:
        return "no state of the selected trigger"
    if int(after.group(1)) != int(before.group(1)) + 1:
        return f"actions {before.group(1)} -> {after.group(1)} (one more expected)"
    return None


def check_triggers_locked(output):
    """None when the triggers are locked (a shared map's, TRG-140) and no edit got into the map or the project's triggers."""
    if "triggers locked: yes; map undo steps 0; triggers workspace undo steps 0" not in output:
        return "the triggers are not locked, or an edit got through"
    return None


def check_code_pane_item(output, on):
    """None when View > Workspaces > Trigger code pane is there, enabled, and has its check (`on`) or not."""
    m = re.search(r"^menubar: View > Workspaces > Trigger code pane(.*?)\r?$", output, re.M)
    if not m or "(gray)" in m.group(1):
        return "Trigger code pane is not in the menu, or is gray"
    return None if ("(checked)" in m.group(1)) == on else "Trigger code pane has " + ("no check with the pane open" if on else "a check with the pane closed")


def check_dynamic_triggers(output):
    """None when the Dynamic triggers page built 1 trigger with 8 actions from the trigger's repeat, the code pane shows,
    the save built it, and the saved map opened again has the same blocks with the generated trigger in the file after its
    classic triggers (not in memory)."""
    if "dynamic: tab 1; blocks 1 (read yes), triggers 1, conditions 1, actions 2, repeats 1" not in output:
        return "the page does not have the trigger with its repeat and the action in it"
    if "dynamic: page builds yes, 1 generated triggers, 8 generated actions" not in output:
        return "the page does not build 1 trigger with 8 actions"
    if "dynamic: code pane shown" not in output:
        return "the code pane does not show"
    if "dynamic: last save built yes, 1 triggers" not in output:
        return "the save did not build the trigger"
    m = re.search(r"dynamic: saved map: blocks the same, (\d+) triggers in the file, (\d+) classic triggers when open, text yes, fingerprint yes", output)
    if not m:
        return "the saved map does not have the same blocks, the text and the fingerprint"
    if int(m.group(1)) != int(m.group(2)) + 1:
        return f"{m.group(1)} triggers in the file, {m.group(2)} classic triggers when open (1 more expected in the file)"
    return None


def check_dynamic_tour(output):
    """None when the tour example became blocks (a function, 2 globals, a constant, unit properties, On map start, 2
    triggers; no code block) and the page builds them, with the program runner."""
    if "dynamic: tab 1; blocks 8 (read yes), triggers 2, conditions 2" not in output:
        return "the example is not 8 blocks with 2 triggers"
    if "dynamic: functions 1, globals 2, constants 1, unit properties 1, on map start 1, code 0; ifs 2, whiles 1" not in output:
        return "the example's definitions, On map start, Ifs and While are not blocks"
    if "dynamic: page builds yes" not in output or ", 0 runner triggers" in output:
        return "the page does not build the example with the program runner"
    if "dynamic: code pane shown" not in output:
        return "the code pane does not show"
    return None


def check_classic_text(output, action, code):
    """An action's text typed in the details (TRG-189), with a pause: two lines, the second with a color code, in the page and in the map."""
    if '"act one\\r\\n\\x0%stwo more"' % code in output and action + "(" in output and "text act one<0D><0A><0%s>two more" % code in output: return None
    return "the page or the map does not have the two lines and the color: " + " ".join(re.findall(r"^(?:map|layout): .*", output, re.M))


def check_classic_edits(output):
    """None when the trigger was added and turned off (on the page and in the map), and Undo turned it on in both."""
    s = states(output)
    if len(s) != 4:
        return f"{len(s)} input lines, not 4"
    added, off, undone, waited = (st for _, st in s)
    m = re.search(r"the page has (\d+), selected (\d+)", added)
    if not m or m.group(1) != m.group(2):
        return f"Add trigger: {added} (the new trigger is not selected)"
    n = int(m.group(1))
    if f"the map has {n}:" not in added:
        return f"Add trigger: {added} (not in the map)"
    if "actions; off)" not in off or not off.endswith("; off]"):
        return f"Turn off: {off}"
    if not undone.endswith("[players none]"):
        return f"Undo: {undone} (the map's trigger is still off)"
    if "; off" in waited:
        return f"after Undo: {waited} (the page still has it off)"
    return None


def check_mapdata_edits(output):
    """None when Map data's list did as the Data workspace's: Copy, Paste and Ctrl+V gave the Marine's values to the
    Vulture and the Ghost (each one undo step, in the map), Pin put the Vulture first, the Changed filter showed only the
    changed units, Reset gave the Ghost the game's values, and Undo gave it the Marine's values again."""
    s = [st for _, st in states(output)]
    if len(s) != 9:
        return f"{len(s)} input lines, not 9"
    marine = "values 40 100 0 360 50 0"
    copied, pasted, ghost, ctrlv, pinned, filtered, reset, undone, waited = s
    if not copied.startswith("map data: Units 0;") or "undo 0" not in copied:
        return f"Copy: {copied}"
    if not pasted.startswith("map data: Units 2;") or f"own {marine}" not in pasted or "the map has own 40 " not in pasted or not pasted.endswith("undo 1"):
        return f"Paste onto the Vulture: {pasted} (not the Marine's values, in the map, one undo step)"
    if not ghost.startswith("map data: Units 1;") or "default values" not in ghost:
        return f"the Ghost: {ghost}"
    if f"own {marine}" not in ctrlv or "the map has own 40 " not in ctrlv or not ctrlv.endswith("undo 2"):
        return f"Ctrl+V onto the Ghost: {ctrlv}"
    if "1 pinned" not in pinned or "first 2 0 1 3" not in pinned:
        return f"Pin the Vulture: {pinned} (not first)"
    if "changed filter on" not in filtered or "first 2 1;" not in filtered:
        return f"the Changed filter: {filtered} (not only the Vulture and the Ghost)"
    if "default values 45 " not in reset or "the map has default 45 " not in reset or "first 2;" not in reset or not reset.endswith("undo 3"):
        return f"Reset the Ghost: {reset} (not the game's values, or the Ghost still in the Changed list)"
    if "the map has own 40 " not in undone:
        return f"Undo: {undone} (the map's Ghost does not have the Marine's values)"
    if f"own {marine}" not in waited or "first 2 1;" not in waited:
        return f"after Undo: {waited} (the page does not show the Marine's values)"
    return None


def check_files_search(output):
    """None when the search shows fewer game sounds, and each is one with the text."""
    s = states(output)
    if len(s) != 2:
        return f"{len(s)} input lines, not 2"
    m0 = re.search(r'search "", (\d+) game sounds', s[0][1])
    m1 = re.search(r'search "marine", (\d+) game sounds', s[1][1])
    if not m0 or not m1 or not 0 < int(m1.group(1)) < int(m0.group(1)):
        return f"the search: {s[0][1]} -> {s[1][1]}"
    return None


MAP_IMAGE_LINE = re.compile(r"^map image: wrote (.+?): (\d+) x (\d+) pixels; (.*)$", re.M)


def png_rows(path):
    """The PNG's (width, height, channels, rows): rows gives each row's bytes in order (decoded as they are read). A
    string: the reason the file is no PNG this can read (8-bit, not interlaced)."""
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError as e:
        return f"no PNG ({e.strerror})"
    if not data.startswith(PNG_SIGNATURE):
        return "not a PNG"
    pos, ihdr, idat = 8, None, []
    while pos + 8 <= len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        elif kind == b"IEND":
            break
        pos += 12 + length
    if not ihdr or not idat:
        return "the PNG has no IHDR or no IDAT"
    width, height, depth, color, _, _, interlace = ihdr
    channels = {0: 1, 2: 3, 4: 2, 6: 4}.get(color)
    if depth != 8 or channels is None or interlace:
        return "the PNG is not 8-bit RGB or RGBA"
    try:
        raw = zlib.decompress(b"".join(idat))
    except zlib.error as e:
        return f"the PNG does not decode ({e})"
    stride = width * channels
    if len(raw) < height * (stride + 1):
        return "the PNG's data is short"

    def rows():
        bpp, prev = channels, bytearray(stride)
        for y in range(height):
            start = y * (stride + 1)
            ftype, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
            if ftype == 1:
                for i in range(bpp, stride):
                    line[i] = (line[i] + line[i - bpp]) & 0xFF
            elif ftype == 2:
                line = bytearray((a + b) & 0xFF for a, b in zip(line, prev))
            elif ftype == 3:
                for i in range(stride):
                    left = line[i - bpp] if i >= bpp else 0
                    line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
            elif ftype == 4:
                for i in range(stride):
                    a = line[i - bpp] if i >= bpp else 0
                    b, c = prev[i], prev[i - bpp] if i >= bpp else 0
                    pp = a + b - c
                    pa, pb, pc = abs(pp - a), abs(pp - b), abs(pp - c)
                    line[i] = (line[i] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 0xFF
            elif ftype != 0:
                raise ValueError(f"the PNG has a bad filter ({ftype})")
            yield bytes(line)
            prev = line
    return width, height, channels, rows()


def png_rows_to(path, last):
    """The PNG's (width, height, channels, [rows 0 to last]), or the reason it cannot be read."""
    got = png_rows(path)
    if isinstance(got, str):
        return got
    width, height, channels, rows = got
    out = []
    try:
        for y, row in enumerate(rows):
            out.append(row)
            if y >= last:
                break
    except ValueError as e:
        return str(e)
    return width, height, channels, out


def check_map_image(want_w, want_h):
    """None when the two exports (units on, then off) have the size want_w x want_h, the first is not one flat color,
    and the pixels at the unit's place (the line of the first) are not the same in the two."""
    def check(output):
        lines = MAP_IMAGE_LINE.findall(output)
        if len(lines) != 2:
            return f"{len(lines)} map image lines, not 2"
        (on_file, w1, h1, on_what), (off_file, w2, h2, off_what) = lines
        if "units on" not in on_what or "units off" not in off_what:
            return f"the units are not on, then off ({on_what}; {off_what})"
        for f, w, h in ((on_file, w1, h1), (off_file, w2, h2)):
            if (int(w), int(h)) != (want_w, want_h):
                return f"{f}: {w} x {h} pixels, not {want_w} x {want_h}"
            problem = png_check(f)
            if problem:
                return f"{f}: {problem}"
        m = re.search(r"unit \d+ at (\d+),(\d+)", on_what)
        if not m:
            return f"no unit in the area ({on_what})"
        ux, uy = int(m.group(1)), int(m.group(2))
        a, b = png_rows_to(on_file, uy + 2), png_rows_to(off_file, uy + 2)
        for f, got in ((on_file, a), (off_file, b)):
            if isinstance(got, str):
                return f"{f}: {got}"
            if (got[0], got[1]) != (want_w, want_h):
                return f"{f}: the PNG is {got[0]} x {got[1]}, not {want_w} x {want_h}"
        ch = a[2]
        diff = 0
        for y in range(max(0, uy - 2), min(want_h, uy + 3)):
            for x in range(max(0, ux - 2), min(want_w, ux + 3)):
                pa, pb = a[3][y][x * ch:x * ch + 3], b[3][y][x * ch:x * ch + 3]
                diff = max(diff, max(abs(p - q) for p, q in zip(pa, pb)))
        if diff < 24:
            return f"the pixels at the unit's place ({ux},{uy}) are the ground's with the units on (a difference of {diff})"
        return None
    return check


def check_map_image_beacon(output):
    """None when the Marine behind the middle of the beacon (write_beacon_map) shows: the same beacon without it is at 1700,600."""
    lines = MAP_IMAGE_LINE.findall(output)
    if len(lines) != 1:
        return f"{len(lines)} map image lines, not 1"
    got = png_rows_to(lines[0][0], 700)
    if isinstance(got, str):
        return got
    ch, rows = got[2], got[3]
    at = lambda x, y: rows[y][x * ch:x * ch + 3]
    # (the beacon's inside; its glows differ a little from one to the other)
    shown = sum(sum(abs(p - q) for p, q in zip(at(500 + x, y), at(1700 + x, y))) > 100 for y in range(578, 592) for x in range(-8, 9))
    return None if shown > 40 else f"the beacon covers the Marine ({shown} of its pixels show)"


def check_map_image_parts(output):
    """None when the export in 4 parts (2 bands) wrote 2048 x 2048 pixels that decode, and a row of the second band
    is not one flat color (the band was drawn and written)."""
    lines = MAP_IMAGE_LINE.findall(output)
    if len(lines) != 1:
        return f"{len(lines)} map image lines, not 1"
    f, w, h, what = lines[0]
    if (int(w), int(h)) != (2048, 2048):
        return f"{f}: {w} x {h} pixels, not 2048 x 2048"
    problem = png_check(f)
    if problem:
        return f"{f}: {problem}"
    got = png_rows_to(f, 1030)
    if isinstance(got, str):
        return f"{f}: {got}"
    width, height, ch, rows = got
    if (width, height) != (2048, 2048) or len(rows) < 1031:
        return f"{f}: the PNG is {width} x {height} with {len(rows)} rows read"
    row = bytes(rows[1030])
    if row == row[:ch] * width:
        return f"{f}: row 1030 (the second band) is one flat color"
    return None


def check_map_image_cancel(output):
    """None when the first export wrote the file (1024 x 1024), and the second stopped after part 2 of 4 with the
    first file still there (it decodes, at its own size) and no .part file."""
    lines = MAP_IMAGE_LINE.findall(output)
    if len(lines) != 1:
        return f"{len(lines)} map image lines, not 1 (the canceled export must not write one)"
    f, w, h, _ = lines[0]
    m = re.search(r"^map image: canceled after part (\d+) of (\d+); (\S+): (there|not there); (\S+): (there|not there)\r?$", output, re.M)
    if not m:
        return "no line of a canceled map image export"
    if (m.group(1), m.group(2)) != ("2", "4"):
        return f"canceled after part {m.group(1)} of {m.group(2)}, not 2 of 4"
    if m.group(4) != "there" or m.group(6) != "not there":
        return f"after the Cancel: {m.group(3)} {m.group(4)}, {m.group(5)} {m.group(6)} (the old file must stay, with no .part file)"
    got = png_rows_to(f, 0)
    if isinstance(got, str):
        return f"{f}: {got}"
    if (got[0], got[1]) != (1024, 1024):
        return f"{f}: the PNG is {got[0]} x {got[1]}, not the first export's 1024 x 1024"
    return png_check(f)


def check_map_image_progress(output):
    """None when the progress window shows part 3 of 16 with the bar at 2 of 16 parts (13 %)."""
    m = re.search(r"^map image progress: (.*?)\r?$", output, re.M)
    if not m:
        return "no progress window"
    if m.group(1) != "Part 3 of 16, 13%":
        return f"the progress window shows {m.group(1)!r}, not 'Part 3 of 16, 13%'"
    return None


def check_block_steps(name):
    """A check that each input of BLOCK_STEPS[name] has the order of the blocks after it (* a chosen one)."""
    def check(output):
        got = []  # (each input but the waits, and the last state line after it)
        for line in output.splitlines():
            if re.match(r"(key|type|click|drag|lostdrag) .*?: \d+ units", line):
                got.append("")
            elif line.startswith("  state: ") and got:
                got[-1] = line[9:]
        want = BLOCK_STEPS[name]
        if len(got) != len(want):
            return f"{len(got)} inputs, not {len(want)}"
        for n, (state, (line, order)) in enumerate(zip(got, want), 1):
            if order is not None and order not in state:
                return f"input {n} ({line}): not \"{order}\": {state}"
        return None
    return check


def check_briefing_add(output):
    """None when Add action made a briefing with a Text message (type 3), and Undo took it out."""
    s = states(output)
    if len(s) != 4:
        return f"{len(s)} input lines, not 4"
    by = {k: v for k, v in s}
    if not by.get("click 543,166", "").endswith("1 briefings; 1 actions: 3"):
        return f"Add action: {by.get('click 543,166')}"
    if s[-1][1] != "briefing: 0 briefings":
        return f"Undo: {s[-1][1]}"
    return None


def check_banner(shown, note, data):
    """A check that the start page's line ("start page: banner shown; note: none; game data not open") is as given."""
    def check(output):
        m = re.search(r"^start page: banner (shown|not shown); note: (.*); game data (open|not open)\r?$", output, re.M)
        if not m:
            return "no start page line"
        want = ("shown" if shown else "not shown", note, "open" if data else "not open")
        if m.groups() != want:
            return f"start page: {m.groups()}, not {want}"
        return None
    return check


def check_start_keys(output):
    """None when the start page's keys went as the rule says: Tab comes to Browse after the window's bars (the menu
    bar, the top bar's three parts, the tabs' +, the rail's Help), goes through the search box and the cards and leaves
    the page after the second card; Shift+Tab comes back through the cards and the search box and leaves the page after
    Browse; Left and Right go to a card."""
    steps = re.findall(r"^key (\S+): start page: keys on (.+?)\r?$", output, re.M)
    want = ["none"] * 7 + ["Browse", "search", "card 0", "card 1", "card 0", "search", "Browse", "none", "Browse", "card 1", "card 0", "card 0"]
    got = [now for _, now in steps]
    if got != want:
        return f"the page's keys went to {got}, not {want}"
    return None


def check_scale2(output):
    """None when at scale 2 the UI text is 30 px and the small text (the rail's labels) 28 px, and
    the icons are sharp: a 16 px icon from the 32 px atlas, the Start page's card icons from the 64 px atlas."""
    m = re.search(r"text (\d+) px, small text (\d+) px, titles (\d+) px", output)
    if not m:
        return "no text sizes line"
    ui, small, title = map(int, m.groups())
    if (ui, small, title) != (30, 28, 36):
        return f"text {ui} px, small {small} px, titles {title} px; not 30, 28 and 36"
    return check_icons(32, 32, 64, 64)(output)


def check_icons(icon, icon_cell, card, card_cell):
    """A check of the line of the icons' sizes: a 16 px icon and the Start page's 32 px card icon (each at the scale)
    from atlas cells of their own size (sharp, not scaled)."""
    def check(output):
        m = re.search(r"icons (\d+) px from the (\d+) px atlas, card icons (\d+) px from the (\d+) px atlas", output)
        if not m:
            return "no icons line"
        got = tuple(map(int, m.groups()))
        if got != (icon, icon_cell, card, card_cell):
            return f"icons {got}, not {(icon, icon_cell, card, card_cell)}"
        return None
    return check


def check_fonts(output):
    """On macOS the UI text is SF Pro (SFNS.ttf), drawn as macOS draws text; on Windows Segoe UI (the system's), at the
    system's message font size; elsewhere Noto Sans, as before."""
    m = re.search(r"^stardraft_editor: fonts (.*), scale", output, re.M)
    if not m:
        return "no fonts line"
    fonts = m.group(1)
    if sys.platform == "darwin":
        if not fonts.startswith("SFNS") or "rasterizer: macOS" not in fonts:
            return f"the UI font is not SF Pro with macOS's rasterizer settings: {fonts}"
    elif sys.platform == "win32" and not fonts.startswith("segoeui.ttf"):
        return f"the UI font is not Segoe UI: {fonts}"
    elif "SFNS" in fonts or "rasterizer" in fonts:
        return f"SF Pro or macOS's rasterizer on another system: {fonts}"
    return None


def check_start(output):
    """The start page at scale 1: Noto Sans or SF Pro (check_fonts), and the icons at their sizes."""
    return check_fonts(output) or check_icons(16, 16, 32, 32)(output)


def check_trackpad_scroll(output):
    """None when macOS's trackpad scroll moved the start page by its exact distance (30 px), not by notches."""
    m = re.search(r"^wheel 500,300,0,-3:precise:mac: scroll (\S+) -> (\S+)\r?$", output, re.M)
    if not m:
        return "no scroll line"
    if m.groups() != ("0", "30"):
        return f"the start page scrolled {m.group(1)} -> {m.group(2)}, not 0 -> 30"
    return None


def check_smartzoom(output):
    """None when the first smart zoom zoomed in two times at the mouse, and the second gave the zoom before."""
    lines = re.findall(r"^smartzoom 700,500: at map .*\r?$", output, re.M)
    if len(lines) != 2:
        return f"{len(lines)} smart zoom lines, not 2"
    first = check_zoom_at("smartzoom 700,500", 2)(lines[0])
    if first:
        return "the first: " + first
    (_, (cx0, cy0, z0), _), (_, _, (cx1, cy1, z1)) = camera(lines[0], "smartzoom 700,500"), camera(lines[1], "smartzoom 700,500")
    if abs(z1 - z0) > 1e-4 or abs(cx1 - cx0) > 0.5 or abs(cy1 - cy0) > 0.5:
        return f"the second did not give the camera before ({cx0},{cy0} zoom {z0} -> {cx1},{cy1} zoom {z1})"
    return None


def check_swipe(output):
    """None when the swipes went to the map's tab, to the project's, then (two fingers on the strip) to the map's."""
    got = re.findall(r"^(?:swipe|wheel) [^:]*(?::precise:mac)?: .*: Switched to .* \((map|project)\)\r?$", output, re.M)
    if got != ["map", "project", "map"]:
        return f"the tabs after the swipes: {got}, not map, project, map"
    return None


def camera(output, what):
    """The point in the map view and the camera before and after (x, y, zoom) of the --wheel or --pinch line."""
    f = r"(-?[\d.]+)"
    m = re.search(rf"^{re.escape(what)}: at map {f},{f}; camera {f},{f} zoom {f} -> {f},{f} zoom {f}\r?$", output, re.M)
    if not m:
        return None
    v = list(map(float, m.groups()))
    return (v[0], v[1]), (v[2], v[3], v[4]), (v[5], v[6], v[7])


def check_brush_pinch(output):
    """None when Alt + pinch made the brush larger, then smaller, and the zoom stayed."""
    sizes = [float(m) for m in re.findall(r"^pinch 700,500,[\d.]+:Alt: .*Brush size ([\d.]+)\r?$", output, re.M)]
    if len(sizes) != 2:
        return f"{len(sizes)} brush sizes after the pinches, not 2"
    if not sizes[0] > 2 or not sizes[1] < sizes[0]:
        return f"brush sizes {sizes} (not larger than 2, then smaller)"
    for what in ("pinch 700,500,1.5:Alt", "pinch 700,500,0.6:Alt"):
        c = camera(output, what)
        if not c or abs(c[2][2] - c[1][2]) > 1e-4:
            return f"{what}: the zoom changed"
    return None


def check_zoom_at(what, factor):
    """A check that the zoom changed `factor` times and the map's point under the mouse stayed under it."""
    def check(output):
        c = camera(output, what)
        if not c:
            return f"no camera line for {what}"
        (x, y), (cx0, cy0, z0), (cx1, cy1, z1) = c
        if abs(z1 / z0 - factor) > 0.01:
            return f"the zoom changed {z1 / z0:.3f} times, not {factor}"
        for a, c0, c1 in ((x, cx0, cx1), (y, cy0, cy1)):
            if abs((c0 + a / z0) - (c1 + a / z1)) > 0.5:
                return f"the map's point under the mouse moved ({c0 + a / z0:.1f} -> {c1 + a / z1:.1f})"
        return None
    return check


def check_window(system):
    """--check window: the lines that sdl_window.inc's sdlWindowCheck prints."""
    def check(output):
        lines = [x for x in output.splitlines() if x.startswith("window: ")]
        text = "\n".join(lines)
        if not lines:
            return "no window lines"
        sheet = next((x for x in lines if x.startswith("window: sheet ")), "")
        if not re.search(r'"Save changes to the map\?": Save \[Return\] Cancel \[Escape\] Do not save \[Cmd\+n\]', sheet):
            return f"the save question's sheet is not Save, Cancel, Do not save: {sheet!r}"
        for color, accent in (("blue", "Blue"), ("red", "Red"), ("green", "Green"), ("graphite", "Blue")):
            if f"window: system accent {color} -> {accent}" not in text:
                return f"the system's {color} does not give {accent}"
        if "window: system accent purple -> hue " not in text:
            return "the system's purple does not keep its own hue"
        mac = "window: system look yes" in text and sys.platform == "darwin"
        if not mac:
            if "window: not macOS" not in text:
                return "no 'not macOS' line"
            if "window: system look yes (the desktop's)" in text:  # (Linux: the desktop portal's look)
                if not re.search(r"^window: system appearance (dark|light), desktop portal ", text, re.M):
                    return "no system appearance line"
                if system and "(the system's)" not in next((x for x in lines if x.startswith("window: theme ")), ""):
                    return "the theme is not the system's"
            return None
        win = next((x for x in lines if x.startswith("window: represented file ")), "")
        if not win or win.startswith("window: represented file none"):
            return f"the window has no file: {win!r}"
        for part in ("edited yes", "full screen yes", "split view yes", "resizable yes"):
            if part not in win:
                return f"the window does not have '{part}': {win!r}"
        if not re.search(r"window: rail color \d+,\d+,\d+", text):
            return "no rail color"
        if system and "(the system's)" not in next((x for x in lines if x.startswith("window: theme ")), ""):
            return "the theme is not the system's"
        return None
    return check


def check_pan(what, rx, ry):
    """A check that a trackpad's scroll moved the map, not the zoom: the camera moved in screen pixels as (rx, ry)
    times one unit (macOS's: its tenths of points at the display's density), the map the other way."""
    def check(output):
        c = camera(output, what)
        if not c:
            return f"no camera line for {what}"
        _, (cx0, cy0, z0), (cx1, cy1, z1) = c
        if abs(z1 - z0) > 1e-4:
            return f"the zoom changed ({z0} -> {z1})"
        dx, dy = (cx1 - cx0) * z0, (cy1 - cy0) * z0  # (the camera's move in screen pixels: the map moves the other way)
        unit = max(abs(dx), abs(dy)) / max(abs(rx), abs(ry))
        if unit < 1 or abs(dx - rx * unit) > 1 or abs(dy - ry * unit) > 1:
            return f"the camera moved {dx:.1f},{dy:.1f} screen px, not as {rx},{ry}"
        return None
    return check


def per_system(mac, other):
    """macOS's check (a precise scroll is a trackpad's), else the one of Windows and Linux (it is a smooth wheel's)."""
    return mac if sys.platform == "darwin" else other


def check_locations_paste(output):
    """None when each click of a location paste made a copy with a name of its own and the paste stayed on."""
    clicks = [l for l in output.splitlines() if l.startswith("click ")]
    if len(clicks) != 2:
        return f"{len(clicks)} click lines, not 2"
    for c, name in zip(clicks, ["Location 2 copy1", "Location 2 copy2"]):
        if "Pasted " + name not in c:
            return f"not pasted as {name}: {c}"
    states = [l for l in output.splitlines() if "paste=" in l]
    if not states or "paste=items" not in states[-1]:
        return "the paste did not stay on after the clicks"
    return None


def check_menubar(output):
    """None when --check menus printed the menu bar of this system: macOS the system's (the application menu, the
    Window menu, the Cmd keys, the Mac symbols in tooltips), elsewhere the window's (the Ctrl keys)."""
    lines = [l[len("menubar: "):] for l in output.splitlines() if l.startswith("menubar: ")]
    tips = [l[len("tip: "):] for l in output.splitlines() if l.startswith("tip: ")]
    if not lines or not tips:
        return "no menubar or tip lines"
    tops = ["File", "Edit", "View", "Mode", "Options", "Help"]
    if sys.platform == "darwin":
        if not lines[0].startswith("the system's"):
            return f"not the system's menu bar: {lines[0]}"
        tops = ["StarDraft 2"] + tops + ["Window"]
        need = ["StarDraft 2 > About StarDraft 2", "StarDraft 2 > Program options… [cmd+,]", "StarDraft 2 > Services",
                "StarDraft 2 > Hide StarDraft 2 [cmd+H]", "StarDraft 2 > Hide others [option+cmd+H]",
                "StarDraft 2 > Show all", "StarDraft 2 > Quit StarDraft 2 [cmd+Q]", "File > Open… [cmd+O]",
                "File > Save [cmd+S]", "File > Save as… [shift+cmd+S]", "File > Close [cmd+W]", "File > Recent maps > None",
                "Edit > Undo [cmd+Z]", "Edit > Redo [shift+cmd+Z]", "Edit > Delete [cmd+Backspace]",
                "Window > Minimize [cmd+M]", "Window > Zoom", "Window > Next tab [cmd+`]", "Window > Bring all to front"]
        never = ["File > Exit", "Options > Program options", "Help > About", "Scenario > "]
        tip = "Zoom in (⌘+); ⇧⌘S; ⌘-click; ⌥-drag; Del"
    else:
        if not lines[0].startswith("the window's (shown)"):
            return f"not the window's menu bar: {lines[0]}"
        need = ["File > Save [Ctrl+S]", "File > Save as… [Ctrl+Shift+S]", "File > Exit", "Edit > Undo [Ctrl+Z]",
                "Edit > Redo [Ctrl+Y]", "Edit > Delete [Del]", "Tools > Check map"]
        never = ["Window > ", "Scenario > "]
        tip = "Zoom in (Ctrl+Plus); Ctrl+Shift+S; Ctrl+click; Alt+drag; Del"
    for t in tops:
        if t not in lines:
            return f"no menu {t}"
    for n in need:
        if not any(l == n or l.startswith(n + " (") or l.startswith(n + " [") for l in lines):  # (its key: "[Ctrl+Shift+K, X]")
            return f"no item {n}"
    for n in never:
        if any(l.startswith(n) for l in lines):
            return f"an item {n}, which should not be there"
    # A two-key shortcut's second key is one letter or digit, with no Shift ("[Ctrl+K, G]").
    for l in lines:
        m = re.search(r"\[[^\]]*, ([^\]]*)\]", l)
        if m and not (len(m.group(1)) == 1 and m.group(1).isalnum()):
            return f"the second key of {l!r} is not one letter or digit"
    if sys.platform != "darwin" and not any(l.startswith("View > Map content > Terrain [Ctrl+Shift+L, T]") for l in lines):
        return "no item View > Map content > Terrain [Ctrl+Shift+L, T]"
    snap = [l for l in lines if l.startswith("Options > Units > Snap buildings to tiles")]
    if not snap or "(checked)" not in snap[0]:
        return f"no checked item Options > Units > Snap buildings to tiles: {snap}"
    if tips[0] != tip:
        return f"the tooltip's keys are {tips[0]!r}, not {tip!r}"
    return None


def check_pictures(want, *messages):
    """The Pictures tab's state line: the selected picture has its dots ("ready"; or, with an install that has no
    Remastered art, the page says why not), or `want`. The output has each of `messages` (the status bar)."""
    def check(output):
        for m in messages:
            if m not in output:
                return f"no \"{m}\" in the output"
        states = re.findall(r"state: pictures: (.*?)\r?$", output, re.M)
        if not states:
            return "the Pictures tab does not show"
        good = re.search(r": \d+ dots, 1 frames", states[-1]) or ": error: pictures need the game files of StarCraft: Remastered" in states[-1] if want == "ready" else states[-1] == want
        return None if good else f"the Pictures tab has {states[-1]!r}, not {want!r}"
    return check


def check_media(messages, _selected):
    """The Assets workspace's music tracks and dot images: the dialogs' answers came in (two open dialogs, for music and
    for pictures), and the output has each of `messages` (the status bar)."""
    def check(output):
        dialogs = re.findall(r'^dialog: open, title "(.*?)", filters (.*?), starts at', output, re.M)
        if len(dialogs) != 2 or "ogg;wav;mp3" not in dialogs[0][1] or "(png)" not in dialogs[1][1]:
            return f"the dialogs: {dialogs}"
        for m in messages:
            if m not in output:
                return f"no \"{m}\" in the output"
        return None
    return check


def check_drop(want):
    """A check that the drop's line ("drop: <the status bar>") has `want`."""
    def check(output):
        m = re.search(r"^drop: (.*?)\r?$", output, re.M)
        if not m:
            return "no drop line"
        return None if want in m.group(1) else f"drop: {m.group(1)!r}, not {want!r}"
    return check


def check_dock(output):
    """None when on macOS the Dock menu and Build's tile are set up (elsewhere: macOS only)."""
    if "(WRONG)" in output:
        return "a line says WRONG"
    if "dock: dialog waits: no; the menu's items and the drops open" not in output:
        return "no dialog waits line"
    if sys.platform != "darwin":
        return None if "dock: not on this system (macOS only)" in output else "no macOS only line"
    wants = ["\"(2)Bottleneck.scm\" in the system's recent documents: not in the menu again; 3 items",
             "dock: while a dialog waits: 0 of 3 items can be clicked", "application:openFile: yes",
             "applicationDockMenu: yes; 4 items: \"(2)Bottleneck.scm\" \"(4)Lost Temple.scx\" | "
             "\"AshenCrown\"", "dock: build running: tile shows the bar, timer on",
             "dock: build ended with 3 errors: badge \"3\", tile is the icon, timer off"]
    for w in wants:
        if w not in output:
            return f"no {w!r}"
    return None


def check_options_tab(output):
    """None when the tab's content fits in the window (680 px: General, the tallest)."""
    m = re.search(r"^options tab (\d+): content (\d+) px high\r?$", output, re.M)
    if not m:
        return "no options tab line"
    return None if 100 < int(m.group(2)) <= 680 else f"the tab is {m.group(2)} px high"
def check_agent_setup(output):
    """None when the Integrations tab copies a command and a JSON entry that start the server for the folder, from the program
    itself, from an AppImage and from a Flatpak."""
    server, folder = ("C:\\Star Draft\\stardraft-cli.exe", "D:\\.") if sys.platform == "win32" else ("/Star Draft/stardraft-cli", "/Ann's $maps")
    lines = re.findall(r"^agent setup: (.*?)\r?$", output, re.M)
    starts = [[server], ["/My apps/StarDraft.AppImage", "stardraft-cli"],
              ["flatpak", "run", "--command=stardraft-cli", "io.github.stardraft_editor.StarDraft"]]
    if len(lines) != 3 * len(starts):
        return f"the setup is {lines}"
    if sys.platform == "win32" and not lines[0].startswith(f'claude mcp add --scope user stardraft "--" "{server}" mcp --workspace "{folder}"'):
        return f"the setup is {lines[0]}"
    for start, command, codex, entry in zip(starts, lines[::3], lines[1::3], lines[2::3]):
        words = [*start, "mcp", "--workspace", folder]
        if sys.platform != "win32" and shlex.split(command)[:7 + len(words)] != ["claude", "mcp", "add", "--scope", "user", "stardraft", "--", *words]:  # (as the shell reads it)
            return f"the setup is {command}"
        if codex != command.replace("claude mcp add --scope user stardraft", "codex mcp add stardraft", 1):
            return f"the setup for Codex is {codex}"
        entry = json.loads(entry)["mcpServers"]["stardraft"]
        if [entry["command"], *entry["args"]][:len(words)] != words:
            return f"the entry is {entry}"
    return check_options_tab(output)
def write_agents(folder):
    """Stand-ins for the programs of Claude Code and Codex ({agents}): each writes its words to a file beside it. Claude Code's
    has a server of that name already: it refuses to add it until it is removed."""
    if os.path.isdir(folder):
        for f in ("claude.log", "codex.log", "removed"):
            if os.path.exists(os.path.join(folder, f)):
                os.replace(os.path.join(folder, f), os.path.join(folder, f + ".old"))
    os.makedirs(folder, exist_ok=True)
    for name in ("claude", "codex"):
        if sys.platform == "win32":
            text = f'@echo %*>>"%~dp0{name}.log"\n'
            if name == "claude":
                text += '@if "%~2"=="remove" echo 1>"%~dp0removed"\n@if not exist "%~dp0removed" exit /b 1\n'
            text += "@exit /b 0\n"
        else:
            text = f'#!/bin/sh\nd=$(dirname "$0")\n(printf "[%s]" "$@"; echo) >> "$d/{name}.log"\n'
            if name == "claude":
                text += '[ "$2" = remove ] && touch "$d/removed"\n[ -e "$d/removed" ]\n'
        path = os.path.join(folder, name + (".cmd" if sys.platform == "win32" else ""))
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        os.chmod(path, 0o755)


def check_agents_set_up(folder):
    """A check that Set up ran each agent's own program with the right words (Claude Code: add, remove, add again)."""
    def check(output):
        for name in ("claude", "codex"):
            if not re.search(rf"^agent add {name}: 0\r?$", output, re.M):
                return f"{name} was not set up"
        server = ["--", "/Star Draft/stardraft-cli", "mcp", "--workspace", "/Ann's $maps"]
        scope = ["--scope", "user"]
        want = {"claude": [["mcp", "add", *scope, "stardraft", *server], ["mcp", "remove", *scope, "stardraft"], ["mcp", "add", *scope, "stardraft", *server]],
                "codex": [["mcp", "add", "stardraft", *server]]}
        for name, lines in want.items():
            with open(os.path.join(folder, name + ".log"), encoding="utf-8") as f:
                got = [re.findall(r'"([^"]*)"' if sys.platform == "win32" else r"\[([^\]]*)\]", x) for x in f]
            if got != lines:
                return f"{name} got {got}"
        return None
    return check


def check_bundle(output):
    """None when the app bundle (macOS) has the map types, the Quick Look extensions in their sandbox; or not macOS."""
    if "bundle: not macOS" in output:
        return None
    lines = [x for x in output.splitlines() if x.startswith("bundle: ")]
    for ext in ("scm", "scx"):
        uti = "io.github.stardraft-editor.map-" + ext
        if not any(x.startswith(f"bundle: exported type {uti} ({ext})") and "icon text " + ext in x for x in lines):
            return f"no exported type {uti} with its icon"
        if not any(x.startswith("bundle: document type ") and f"({uti})" in x and "role Editor" in x for x in lines):
            return f"no document type for {uti}"
    for name, point in (("StarDraftPreview.appex", "com.apple.quicklook.preview"),
                        ("StarDraftThumbnail.appex", "com.apple.quicklook.thumbnail")):
        if not any(x.startswith(f"bundle: plug-in {name} {point} types ") and "map-scx" in x for x in lines):
            return f"no plug-in {name} ({point})"
        if not any(x.startswith(f"bundle: {name} entitlements: ") and "com.apple.security.app-sandbox" in x for x in lines):
            return f"{name} is not signed with its sandbox"
    return None


def check_desktop(output):
    """None when on Linux the app id, the XDG folders and the recently used files' entry are right; elsewhere: Linux only."""
    if "desktop: not on this system (Linux and the BSDs only)" in output:
        return None if sys.platform in ("win32", "darwin") else "Linux says that it is not Linux"
    app = "io.github.stardraft_editor.StarDraft"
    if f"desktop: app id {app}; SDL app id {app}" not in output:
        return "the app id is not the .desktop file's name"
    for line in ("desktop: settings ", "desktop: data ", "desktop: tile colors "):
        m = re.search("^" + line + r"(\S.*?)\r?$", output, re.M)
        if not m or not m.group(1).startswith("/"):
            return f"no absolute path for {line.strip()}"
    if not re.search(r"^desktop: recently used written, 1 entry, type application/x-starcraft-sc[mx] \(yes\)", output, re.M):
        return "no recently used entry"
    return None


def check_preview(output):
    """None when the map's Quick Look picture was drawn with its tile color table and its terrain is the minimap's."""
    if not re.search(r"^preview: \d+ x \d+ tiles, .* table yes", output, re.M):
        return "no picture with the table"
    if not re.search(r"^preview: the terrain is the minimap's: .*\(yes\)\s*$", output, re.M):
        return "the terrain is not the minimap's"
    return None


def check_spotlight(output):
    """None when the map's Spotlight entry has its title and picture and was indexed and removed; or not macOS."""
    if "spotlight: not macOS" in output:
        return None
    if not re.search(r"^spotlight: title .+", output, re.M) or not re.search(r"^spotlight: picture [1-9]\d* bytes", output, re.M):
        return "no entry with a title and a picture"
    if "spotlight: indexing not available" in output:
        return None  # (a Mac whose Spotlight is off)
    if "spotlight: indexed yes" not in output or "spotlight: removed yes" not in output:
        return "not indexed and removed"
    return None


def check_settings_read(expected):
    """None when each expected "settings: ..." line is in the output (--check settings)."""
    def check(output):
        lines = set(line.rstrip() for line in output.splitlines())
        missing = [e for e in expected if e not in lines]
        return "not read: " + "; ".join(missing) if missing else None
    return check


# The settings file of 0.5.0.8 that write_old_settings writes: the lines of --check settings (and the working folder).
OLD_SETTINGS_LINES = ["settings: language es", "settings: theme light, accent Red", "settings: Quality 1", "settings: Carbot 1",
                      "settings: ShowGrid 1", "settings: AllowStacking 1", "settings: SnapUnits 1", "settings: BrushShape 1",
                      "settings: LayerDoodads 0", "settings: PaletteViews 12345",
                      "settings: layout panels notes,elements,layers,*units|*minimap;terrain,doodads,locations,*sprites;*inspector, minimap hidden",
                      "settings: layout widths 411 248 333, log 294, grid 48x16+3+5, trigger zoom 90, volume 40, unit names 1, code pane yes, "
                      "script preview yes",
                      "settings: recent map C:\\Maps\\(2)Bottleneck.scm", "settings: recent map /home/user/maps/Ice \uc5bc\uc74c.scx",
                      "settings: recent project C:\\StarDraft\\AshenCrown", "settings: unit limits 2000 1500",
                      "settings: open the last project yes, look for updates no, crash reports 2, middle button drags yes, asked about maps yes",
                      "settings: data pins units 0,7,37"]


def check_update_settings(output):
    """None when the settings of 0.5.0.8 were read, and the update left nothing behind."""
    problem = check_settings_read(OLD_SETTINGS_LINES)(output)
    if problem:
        return problem
    if not re.search(r"^settings: working folder .+[\\/]projects\s*$", output, re.M):  # (the --out folder's projects)
        return "not read: the working folder"
    if not re.search(r"^update: .*gone \(yes\), .*gone \(yes\)", output, re.M):
        return "no update line"
    return None


def check_update_checks(output):
    """None when the crash reports, the file types and the update each printed their lines."""
    for prefix in ("crashes: ", "filetypes: ", "update: "):
        if not re.search("^" + re.escape(prefix), output, re.M):
            return "no " + prefix.strip() + " lines"
    return None


# The registry of 0.5.0.7 that write_legacy_hive writes: the lines of --check settings.
LEGACY_LINES = ["settings: language ko", "settings: theme light, accent Green", "settings: Quality 0", "settings: ShowGrid 1",
                "settings: BrushShape 1", "settings: PaletteViews 777", "settings: layout panels terrain,doodads,sprites,locations,notes,elements,layers,*units|*minimap;*inspector",
                "settings: layout widths 350 280 300, log 220, grid 64x32+0+0, trigger zoom 150, volume 25, unit names 2, code pane no, "
                "script preview no",
                "settings: recent map C:\\Maps\\(2)Bottleneck.scm", "settings: recent map C:\\Maps\\Ice \uc5bc\uc74c.scx",
                "settings: recent project C:\\StarDraft\\AshenCrown", "settings: working folder C:\\StarDraft Projects",
                "settings: unit limits 2500 1200",
                "settings: open the last project yes, look for updates no, crash reports 1, middle button drags yes, asked about maps yes",
                "settings: data pins units 5,6", "settings: data pins weapons 1"]


# Checks of a case's output (after the PNG's): a function that returns None, or what is wrong.
def check_quit_tabs(output):
    """None when the quit asked about the changed map in the other tab, and StarDraft 2 did not end (no answer: Cancel)."""
    asked = re.findall(r"^question: Save changes to the map\? \(tab (.*)\)\r?$", output, re.M)
    if len(asked) != 1 or not asked[0].startswith("* ") or asked[0].endswith("Sample"):
        return f"the quit asked {len(asked)} times about {asked} (not once about the changed map's tab)"
    if re.search(r"^quit: ", output, re.M):
        return "StarDraft 2 ended without an answer (the changes of the other tab are lost)"
    return None


def check_save_typing(output):
    """None when the title being typed went into the saved file: the tab closed with no question and the map opened again
    has the title."""
    if "question:" in output:
        return "the tab asked to be saved after Save as (the typed title was not in the saved map)"
    if not re.search(r"^dialog: open", output, re.M):
        return "Ctrl+O did not show the open dialog"
    if not re.search(r'^names: title "Typed title"', output, re.M):
        return "the map opened again does not have the typed title"
    return None


def check_briefing_quit(output):
    """None when the quit after the Briefing text was typed in a saved map asked to save it (and did not end)."""
    if not re.search(r"^question: Save changes to the map\?", output, re.M):
        return "the quit did not ask: the typed Briefing text was not a change of the map"
    if re.search(r"^quit: ", output, re.M):
        return "StarDraft 2 ended after Cancel"
    return None


def check_saveas_format(output):
    """None when each Save as listed the open map's format first, filter 1 (the other format) became the map's format,
    and the next Save as listed that format first (FMT-92)."""
    names = {"StarCraft 1.16.1 maps": "1.16.1", "StarCraft: Remastered maps": "remastered"}
    firsts = [names.get(f) for f in re.findall(r"^dialog: save, title \"[^\"]*\", filters ([^(]*?) \(scx;scm\) \| ", output, re.M)]
    after = [re.search(r" format=(\S+)", st) for _, st in states(output)]
    after = [m.group(1) if m else None for m in after]
    if len(firsts) != 2 or None in firsts:
        return f"save dialogs with a format first: {firsts} (not 2)"
    if len(after) != 2 or None in after:
        return f"formats after the saves: {after} (not 2)"
    other = {"1.16.1": "remastered", "remastered": "1.16.1"}
    if after[0] != other[firsts[0]] or firsts[1] != after[0] or after[1] != firsts[0]:
        return f"first filters {firsts}, formats after the saves {after}: filter 1 did not change the format"
    if len(re.findall(r"^key Ctrl\+Shift\+S: .*Saved saveas-format-[ab]\.scx\r?$", output, re.M)) != 2:
        return "not 2 Saved lines for the Save as"
    return None


def check_saveas_chk(output):
    """None when Scenario data wrote a .chk, a map filter a .scx, and the last save asked before it replaced the .chk (FMT-96)."""
    saved = re.findall(r"^key Ctrl\+Shift\+S: .*Saved (saveas-chk\.\w+)\r?$", output, re.M)
    if saved != ["saveas-chk.chk", "saveas-chk.scx", "saveas-chk.scx"]:
        return f"saved {saved}"
    if len(re.findall(r"filters Scenario data \(chk\) \| StarCraft[: ]", output)) != 1:
        return "an open .chk did not have Scenario data as its first filter"
    return None if re.search(r'^box: "Save as": Cancel', output, re.M) else "no question before the .chk was replaced"


def check_mod_campaign(maps, texts, name, message=""):
    """The last state line's counts of the mod's maps and texts, and the selected mission (SCR-90 to SCR-93)."""
    def check(output):
        last = re.findall(r"state: campaign: 67 missions, (\d+) maps and (\d+) texts of the mod; selected \"([^\"]*)\"", output)
        if not last or last[-1] != (str(maps), str(texts), name):
            return f"campaign state {last[-1:]} (not {maps} maps, {texts} texts, {name})"
        return None if message in output else f"no message {message}"
    return check


def check_screens(want, rows=None):
    """The last state line of the Screens page has `want` (a regular expression), and the list has a dot at `rows` screens."""
    def check(output):
        last = re.findall(r"state: screens: \d+ rows, (\d+) of the mod; (.*)", output)
        if not last or not re.search(want, last[-1][1]):
            return f"screens state {last[-1:]} (not {want})"
        return None if rows is None or int(last[-1][0]) == rows else f"{last[-1][0]} screens with a dot (not {rows})"
    return check


def check_screen_layouts(*want):
    """The places that the selected control of the Screens page had, one after the other (each change once)."""
    def check(output):
        had = [m for m in re.findall(r"state: screens: .*selected \w+ -?\d+ \"[^\"]*\" (\[[-\d,]+\])", output)]
        had = [x for i, x in enumerate(had) if i == 0 or had[i - 1] != x]
        return None if had == list(want) else f"places {had}, not {list(want)}"
    return check


def check_languages(*want):
    """The text of the string, and its language, in the last states (SCR-243, SCR-244)."""
    def check(output):
        last = [f"{m[1]} in {m[2].strip()}" for m in re.findall(r'state: strings (\d+): (.*?); \d+ undo steps.*; language (.*)', output)][-len(want):]
        return None if last == list(want) else f"strings {last}, not {want}"
    return check


def check_story(want, message=""):
    """The selected page of a mission's story text at the last state (SCR-200 to SCR-208)."""
    def check(output):
        last = re.findall(r"state: campaign: .*?; (story .*)", output)
        if not last or not re.search(want, last[-1].strip()):
            return f"story state {last[-1:]}, not {want}"
        return None if message in output else f"no message {message}"
    return check


def check_values(want):
    """The saved values of a mod at the last state (SCR-320)."""
    def check(output):
        last = re.findall(r"; saved values:(.*)", output)
        return None if last and re.search(want, last[-1]) else f"saved values {last[-1:]}, not {want}"
    return check


def check_rows(want):
    """The choices, or what is available, of the selected mission at the last state (SCR-258 to SCR-262)."""
    def check(output):
        last = re.findall(r"state: campaign: .*?; ((?:choices|availability) in .*)", output)
        return None if last and re.search(want, last[-1].strip()) else f"rows {last[-1:]}, not {want}"
    return check


def check_mission(want):
    """The settings of the mission that the Campaign page shows at the end have `want` (a regular expression)."""
    def check(output):
        last = re.findall(r"state: campaign: .*?(; settings: ?.*)", output)
        return None if last and re.search(want, last[-1].strip()) else f"settings {last[-1:]}, not {want}"
    return check


def check_ai_big(output):
    """The large script is there, and a step of its scroll takes less than 60 ms (the middle one of all)."""
    steps = [max(0.0, float(m.group(1))) + float(m.group(2)) for m in re.finditer(r"^kpi: h input ([\d.-]+) frame ([\d.]+)", output, re.M)]
    if not re.search(r"id=SDbg blocks=\d{4}", output) or len(steps) < 13:
        return f"the script did not open, or {len(steps)} steps, not 13"
    middle = sorted(steps)[len(steps) // 2]
    return None if middle < 60 else f"a step of the scroll takes {middle:.0f} ms"


def check_list(want):
    """The Campaign page's last state has `want` (a regular expression)."""
    def check(output):
        last = re.findall(r"state: (campaign: .*)", output)
        return None if last and re.search(want, last[-1].strip()) else f"campaign {last[-1:]}, not {want}"
    return check


def check_own_params_order(output):
    # The parameters after the drag, and after the sentence (the drag then changes nothing); the uses' values in each order.
    orders = [m for m in re.findall(r"own action((?: \w+:\w+=\w+)+)", output)]
    orders = [" ".join(re.findall(r"(\w+):", x)) for x in orders]
    steps = [o for i, o in enumerate(orders) if i == 0 or orders[i - 1] != o]
    if steps[:2] != ["unit who minerals", "minerals who unit"]:
        return f"the orders are {steps}"
    if "own:Reward(100,P1,0) own:Reward(250,P2,37)" not in output:
        return "the uses do not have their values in the sentence's order"
    return None if "own:Reward(0,P1,100) own:Reward(37,P2,250)" in output else "Undo did not bring the dragged order back"


def check_effect_field(output):
    """The digits typed in a number field change its value and not the pattern."""
    last = re.findall(r"image 218 .*", output)
    return None if last and " at 50,-10 " in last[-1] and " ring of 12 " in last[-1] else f"the layer: {last[-1:]}"


def check_effect_list(*want):
    """The effects of the Elements list after each of the last inputs."""
    def check(output):
        lists = re.findall(r"state(?: after)?: effects: ([^;\n]*);", output)[-len(want):]
        return None if lists == list(want) else f"the effects: {lists}"
    return check


def check_elements_open(*want):
    """The element that is open after each of the last inputs."""
    def check(output):
        names = re.findall(r"state(?: after)?: effects:.*?; open ([^;\n]*);", output)[-len(want):]
        return None if names == list(want) else f"open: {names}"
    return check


def check_effect_rename(output):
    """The effect has its new name, and the trigger's blocks name it so."""
    last = re.findall(r"state: .*", output)[-1]
    return None if last.count("lavaPortal") == 3 and "firePortal" not in last else f"the trigger: {last}"


def check_effect_direction(output):
    """A drag to the right on the stage, turned to the right, moves the layer up as the effect is made."""
    last = re.findall(r"image 218 .*", output)
    return None if last and re.search(r" at 0,-(?:[2-9]\d) ", last[-1]) and "direction 8" in output else f"the layer: {last[-1:]}"


def check_effect_edit(output):
    """Each step changes the effect's layers, except the lost drag; Undo brings the first layers back each time."""
    states = [m.split("\n  ui:")[0] for m in re.findall(r"(?s)effect firePortal.*?\n  ui:", output)]
    layers = [[y.strip() for y in re.findall(r"image .*", x)] for x in states]
    if len(layers) != 2 * len(EFFECT_STEPS):
        return f"{len(layers)} states of the effect"
    first = ["image 215 frames 0-8 step 3 red at 0,10 moves 0,0 from 0 for 48", "image 218 frames 3-3 step 2 original at 0,-10 moves 0,-40 from 8 for 40"]
    want = [r"moves [1-9]\d*,-", r"from [0-7] for 40", r"from 8 for [1-3]\d$", r"frames 1-[56] ", r" red at 0,-10", r" hidden$", r"^image 215 ", None]
    for i, pattern in enumerate(want):
        now, back = layers[2 * i], layers[2 * i + 1]
        if (now != first) if pattern is None else not re.search(pattern, now[-1]):
            return f"step {i + 1}: {now}"
        if pattern and back != first:
            return f"Undo after step {i + 1}: {back}"
    return None


def check_campaign_list(output):
    """The mod's own mission list in its order: its first mission selected, moved down by one, and its race (SCR-98)."""
    last = re.findall(r"state: campaign: (\d+) missions.*?; list line (\d+)( hidden)? race (-?\d+); selected \"([^\"]*)\"", output)
    want = ("68", "5", "", "2", "ESCAPE FROM AIUR")
    return None if last and last[-1] == want else f"campaign list {last[-1:]}, not {want}"


def check_campaign_languages(output):
    """The name of the mission by the language of the list, when it changes: a Korean text, and the one for all languages back (SCR-243, SCR-247)."""
    seen = [m for m in re.findall(r'state: campaign: .*? texts of the mod(; language \w+)?; selected "([^"]*)"', output)]
    got = [m for i, m in enumerate(seen) if not i or m != seen[i - 1]][-4:]
    want = [("", "WASTELAND"), ("; language koKR", "Mine"), ("; language koKR", "\ub0b4 \uac83"), ("", "Mine")]
    return None if got == want else f"the missions by language: {got}"


def check_script_text(part, steps=""):
    """The IScript tab's text at the last state (SCR-95 to SCR-97)."""
    def check(output):
        lines = [line for line in output.splitlines() if line.startswith("  state: script ")]
        return None if lines and part in lines[-1] and steps in lines[-1] else f"not {part!r}: {lines[-1][-200:] if lines else ''}"
    return check


def check_last_state(*parts):
    """The last state that the run printed has each of `parts`."""
    def check(output):
        lines = [line for line in output.splitlines() if line.startswith("  state: ")]
        return None if lines and all(p in lines[-1] for p in parts) else f"not {parts}: {lines[-1] if lines else 'no state'}"
    return check


def check_has(*parts):
    """The run printed each of `parts`."""
    def check(output):
        missing = [p for p in parts if p not in output]
        return f"not in the output: {missing}" if missing else None
    return check


def check_mod_new(output):
    """File > Mod > New mod: the mod has the extended set at once, with no question (SCR-4)."""
    m = "box:" not in output
    if not m or "Opened the mod My mod" not in output:
        return "no new mod"
    return None if "state: mod plugins=aice,aise,mtl, problems=0 steps=0 page=0" in output else "the Maps tab does not show"


def check_mod_group(output):
    """Maps that File > Open opens in a mod's tab have the mod (SHL-157), and their Data page follows a change of the mod (SCR-50)."""
    if not re.search(r"^Opened \(2\)Challenger\.scm .* with the mod ", output, re.M) and "tabs=3/3" not in output:
        return "the maps did not open in the mod"
    got = re.findall(r"state: map data: Units 0; .*?default values (\d+) ", output)
    return None if got[-2:] == ["55", "55"] else f"the hit points in the maps: {got}"


def check_reopen_format(output):
    """None when File > Reopen as > StarCraft: Remastered map ran and opened the map again as a Remastered map."""
    if not re.search(r"^command file\.reopenRemastered: ran \(yes\): .* opened again as a StarCraft: Remastered map\r?$", output, re.M):
        return "file.reopenRemastered did not open the map again as a StarCraft: Remastered map"
    return None


def check_reopen_menu(output):
    """None when File > Reopen as has StarCraft: Remastered map (on: the map is a 1.16.1 map) and StarCraft 1.16.1 map
    (gray), StarCraft: Remastered map with mod, and no Cosmonarchy map (the mod is not installed in a test)."""
    lines = [l[len("menubar: "):].rstrip() for l in output.splitlines() if l.startswith("menubar: File > Reopen as > ")]
    want = ["File > Reopen as > StarCraft: Remastered map", "File > Reopen as > StarCraft 1.16.1 map (gray)",
            "File > Reopen as > StarCraft: Remastered map with mod\u2026"]
    if lines != want:
        return f"Reopen as: {lines}, not {want}"
    return None


def check_newpage_format(output):
    """None when the New page's Format row showed StarCraft: Remastered of 2 choices (SHL-143), also after the click that
    opens its list."""
    uis = re.findall(r"^  ui: .* new=classic .* format=(\S+) formats=(\d)", output, re.M)
    if not uis or any(u != ("remastered", "2") for u in uis):
        return f"the Format row: {uis} (not remastered of 2)"
    return None


def check_program_files(output):
    """None when File > Save of a map in a Program Files folder that StarDraft can write to saved it in place: one save
    dialog (Save as), and Ctrl+S's line says that pf.scx is saved."""
    saves = re.findall(r"^dialog: save, .* starts at \"(.*)\": (.*)\r?$", output, re.M)
    if len(saves) != 1:
        return f"{len(saves)} save dialogs, not 1 (Save as only; Save writes the map in place)"
    s = re.findall(r"^key Ctrl\+S: .*$", output, re.M)
    if not s or not s[-1].rstrip().endswith("Saved pf.scx"):
        return f"Ctrl+S did not save pf.scx in place: {s[-1] if s else 'no line for Ctrl+S'}"
    return None


def check_mode_unselect(output):
    """None when the box selected units and the change to Terrain mode let them go (and Units mode did not give them back)."""
    s = steps(output)
    if len(s) != 3:
        return f"{len(s)} inputs with a state line, not 3"
    if s[0]["selected"] == 0:
        return "the box selected no unit"
    if s[1]["selected"] or s[2]["selected"]:
        return f"selected after T: {s[1]['selected']}, after U: {s[2]['selected']} (not 0)"
    return None


def check_saveas_tab(output):
    """None when the tab switch during the Save as dialog did nothing and its answer saved the map that asked."""
    s = {x["input"]: x for x in steps(output)}
    try:
        switched, answered = s["key Ctrl+Tab"], s["wait dialog answer"]
    except KeyError:
        return "no line for Ctrl+Tab or for the dialog's answer"
    if switched.get("tabs") != "1/2":
        return f"Ctrl+Tab switched the tab while the save dialog was open: {switched.get('tabs')}"
    if answered.get("tabs") != "1/2" or answered.get("tab") != "asked.scx":
        return f"the answer saved another map: tab {answered.get('tab')} {answered.get('tabs')}"
    return None


def check_undo_hold(output):
    """None when a short hold of Ctrl+Z takes one step, a longer one a step at a time, and Ctrl+Y gives all back."""
    return expect(output, 11, [
        ("the clicks did not place seven units", lambda s: s[7]["units"] == s[0]["units"] + 7),
        ("Ctrl+Z held for 400 ms did not take one step", lambda s: s[8]["units"] == s[7]["units"] - 1),
        ("Ctrl+Z held for 1000 ms did not take four steps", lambda s: s[9]["units"] == s[8]["units"] - 4),
        ("Ctrl+Y held did not give the units back", lambda s: s[10]["units"] == s[7]["units"]),
    ])


def check_unit_warnings(output):
    """None when the unit at the map's bottom edge is the only one with a warning."""
    return expect(output, 5, [
        ("the clicks did not place two units", lambda s: s[2]["units"] == s[0]["units"] + 2),
        ("the unit in the middle has a warning", lambda s: s[1]["unitwarnings"] == s[0]["unitwarnings"]),
        ("the unit at the bottom has no warning", lambda s: int(s[2]["unitwarnings"]) == int(s[1]["unitwarnings"]) + 1),
        ("the unit at the bottom is not selected", lambda s: s[4]["selected"] == 1),
    ])


def check_hide_unit_warnings(output):
    """None when only the menu of the unit whose warning shows has Hide unit warnings, and it hides them."""
    menus = re.split(r"^click .*:Menu=.*$", output, flags=re.M)[:-1]  # (each menu's items are before its click's line)
    has = ["menu: Hide unit warnings" in m for m in menus]
    if has != [False, True, False]:
        return f"Hide unit warnings is in the menus {has}, not only in the second"
    return expect(output, 8, [
        ("the units do not have one warning that shows", lambda s: s[3]["warningsshown"] == "1" and int(s[3]["unitwarnings"]) >= 1),
        ("Hide unit warnings did not hide them", lambda s: s[5]["warningsshown"] == "1" and s[6]["warningsshown"] == "0"),
        ("the unit has no warning for the status bar", lambda s: s[7]["unitwarnings"] == s[3]["unitwarnings"]),
    ])


def check_unit_warnings_off(output):
    """None when a unit has a warning, and Program options' switch (off) shows it neither on the map nor in the unit's menu."""
    if "menu: Hide unit warnings" in output:
        return "the menu of the unit has Hide unit warnings"
    return expect(output, 4, [
        ("the unit has no warning", lambda s: int(s[3]["unitwarnings"]) >= 1),
        ("the map shows the warnings", lambda s: s[3]["warningsshown"] == "0"),
    ])


def check_unit_warnings_switch(output):
    """None when Program options > Map > Unit warnings hides the warnings of the open map, and shows them again."""
    shown = [s["warningsshown"] for s in steps(output) if s["input"].startswith("click 760,949")]
    return None if shown == ["1", "0", "1"] else f"the warnings showed {shown}, not on, off, on"


def check_undo_midstroke(output):
    """None when the stroke painted (the Ctrl+Z during it did nothing) and one Undo after it took the stroke back."""
    return expect(output, 4, [
        ("the stroke painted nothing", lambda s: s[2]["terrain"] != s[1]["terrain"]),
        ("Undo after the stroke did not take it back", lambda s: s[3]["terrain"] == s[1]["terrain"]),
    ])


def check_undo_saved(output):
    """None when Undo back to the opened map shows no change, and Redo shows one."""
    return expect(output, 4, [
        ("the placed unit is not a change", lambda s: s[1]["tab"].startswith("* ")),
        ("Undo back to the map as it was opened still shows a change", lambda s: not s[2]["tab"].startswith("* ")),
        ("Redo is not a change", lambda s: s[3]["tab"].startswith("* ")),
    ])


def check_undo_selection(output):
    """None when the unit that was selected before Undo is still the selected one after it (the same place)."""
    first = dict(re.findall(r"^(click 1240,580|key Ctrl\+Z): \d+ units, \d+ doodads, 1 selected \(the first at (\d+,\d+)\)", output, re.M))
    if len(first) != 2:
        return f"one selected unit before and after Undo: {first}"
    if first["click 1240,580"] != first["key Ctrl+Z"]:
        return f"after Undo the selection is another unit: at {first['key Ctrl+Z']}, not {first['click 1240,580']}"
    return None


def check_props_typing_undo(output):
    """None when Undo took the typed title back (the map's title is not the typed one) and the placed unit stayed."""
    m = re.search(r'^names: title "(.*)"', output, re.M)
    if not m:
        return "no title line"
    if m.group(1) == "Undo title":
        return "the map has the typed title after Undo"
    placed, later = re.search(r"^click 700,650: (\d+) units", output, re.M), re.search(r"^wait 700: (\d+) units", output, re.M)
    if not placed or not later or placed.group(1) != later.group(1):
        return "Undo took back the placed unit, not the typed title"
    return None


def check_data_map_undo(output):
    """None when Ctrl+Z in Data did not take back the unit placed in Map after the Players setting."""
    placed = re.search(r"^click 700,650: (\d+) units", output, re.M)
    undone = re.search(r"^key Ctrl\+Z: (\d+) units", output, re.M)
    if not placed or not undone:
        return "no line for the placed unit or for Ctrl+Z"
    if placed.group(1) != undone.group(1):
        return f"Ctrl+Z in Data took back the unit placed in Map ({placed.group(1)} units, then {undone.group(1)})"
    return None


def check_data_map_history(output):
    """None when Data's history with a Map edit between two Players edits has only the steps that Data's Ctrl+Z takes
    (the last Players setting, then Hit points), and a pick of Hit points went back one step only."""
    h = history_lines(output)
    if len(h) != 4:
        return f"{len(h)} history lines, not 4"
    if h[1][0] != 2 or h[2][0] != 2:
        return f"the list has {h[1][0]} and then {h[2][0]} steps done after the Players settings, not 2 (the Players setting and Hit points)"
    names = h[2][3]
    if len(names) != 2 or names[0] != h[1][3][0] or "Hit Points" not in names[1]:
        return f"the list after the Map edit is not the Players setting and then Hit points: {names}"
    if h[3][0] != 1 or len(h[3][3]) != 1 or "Hit Points" not in h[3][3][0]:
        return f"a pick of Hit points did not go back one step to it: {h[3][0]} done, {h[3][3]}"
    return None


def check_value_insert(output):
    """None when the value picked with a click in Insert value's picker went into the text (the value pop-out stayed)."""
    m = re.search(r"^click 498,377: .*\n  state: .*act\.showtext\(([^,]*),", output, re.M)
    if not m or "{name(current player):s}" not in m.group(1):
        return f"the text is {m.group(1) if m else 'not there'}, without the inserted value"
    return None


def html_lines(output, what):
    """The HTML view's lines of a run: (width, height, title, images shown, images asked), and the links as
    (url, (left, top, right, bottom))."""
    out = output.replace("\r", "")
    m = re.search(rf'^{what}: laid out (\d+) x (\d+) px, title "(.*)", images (\d+) of (\d+) shown$', out, re.M)
    links = [(u, tuple(map(int, b.split(",")))) for u, b in re.findall(rf"^{what}: link (\S+) at (\S+)$", out, re.M)]
    return (int(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4)), int(m.group(5))) if m else None, links


def check_html_view(output):
    """None when the HTML view laid out HTML_PAGE: as wide as the view (less the scroll bar), taller than the view
    (the bar shows), its title and its image, and its four links in the order of the page, each in the page; the wheel
    scrolls it (3 notches: 3 rows of 26 px each), and the "#a-list" link scrolls to its heading. Another page frees the
    images of the page before."""
    m = re.search(r"^html: the wheel \(3 notches\) scrolls to (\d+) px\r?$", output, re.M)
    if not m or int(m.group(1)) != 3 * 3 * 26:
        return f"the wheel scrolled to {m.group(1) if m else 'nothing'} (not {3 * 3 * 26} px)"
    m = re.search(r"^html: the link #a-list scrolls to (\d+) px \(its heading at (\d+) px\)\r?$", output, re.M)
    if not m or int(m.group(1)) != int(m.group(2)) or int(m.group(2)) <= 0:
        return f"the link #a-list did not scroll to its heading ({m.group(0) if m else 'no line'})"
    page, links = html_lines(output, "html")
    if not page:
        return "no line of the laid-out page"
    w, h, title, shown, asked = page
    if not 560 <= w <= 640 or not 700 <= h <= 4000:
        return f"the page is laid out {w} x {h} px (not about 628 wide and 700 to 4000 high)"
    if title != "HTML view test":
        return f"the title is {title!r}"
    if (shown, asked) != (1, 1):
        return f"{shown} of {asked} images shown (not 1 of 1)"
    if not re.search(r"^html: scroll bar shown", output, re.M):
        return "the scroll bar does not show for a page taller than the view"
    m = re.search(r"^html: another page: images (\d+) of (\d+) kept \((\d+) before\)\r?$", output, re.M)
    if not m or (int(m.group(1)), int(m.group(2)), int(m.group(3))) != (0, 0, 1):
        return f"another page keeps the images of the page before ({m.group(0) if m else 'no line'})"
    urls = [u for u, _ in links]
    want = ["https://example.com/start", "second.html", "https://github.com/stardraft-editor/stardraft", "#a-list"]
    if len(urls) != 4 or not urls[0] == want[0] or not urls[1].replace("\\", "/").endswith("/" + want[1]) or urls[2] != want[2] or urls[3] != want[3]:
        return f"the links are {urls} (not {want})"
    tops = []
    for u, (l, t, r, b) in links:
        if not (0 <= l < r <= w and 0 <= t < b <= h and 8 <= b - t <= 40 and r - l >= 20):
            return f"the link {u} has the box {l},{t},{r},{b}"
        tops.append(t)
    if tops != sorted(tops) or tops[0] == tops[-1]:
        return f"the links' boxes are not in the order of the page: {tops}"
    return None


def check_html_long(output):
    """None when the last line of the long page (a link) is in the page's height, so that the scroll view gets to it."""
    page, links = html_lines(output, "html")
    if not page or not links:
        return "no line of the laid-out page, or no link"
    return None if links[-1][1][3] <= page[1] else f"the last line ends at {links[-1][1][3]} px, but the page is {page[1]} px high"


def check_changelog(output):
    """None when the release notes window shows RELEASE_JSON's release with its notes (two links, one to the release
    before), Open on GitHub and Close (Install or Download first where this build can)."""
    out = output.replace("\r", "")
    m = re.search(r'^changelog: shown, "StarDraft 2 - v9\.9\.9\.9 \(build 0123abc\)", page (\S+), buttons (.*); line "(.*)"$', out, re.M)
    if not m:
        return "no line of the shown release"
    if not m.group(1).endswith("/releases/tag/v9.9.9.9"):
        return f"the page is {m.group(1)}"
    if m.group(2) not in ("Open on GitHub, Close", "Install, Open on GitHub, Close", "Download, Open on GitHub, Close"):
        return f"the buttons are {m.group(2)}"
    page, links = html_lines(output, "changelog")
    if not page or page[1] < 60:
        return f"the notes are not laid out ({page})"
    urls = [u for u, _ in links]
    if urls != ["https://github.com/stardraft-editor/stardraft/releases/tag/v9.9.9.8", "https://github.com/stardraft-editor/stardraft/pull/1"]:
        return f"the notes' links are {urls}"
    return None


def check_changelog_links(output):
    """None when the mouse on each link shows the hand, the pull request goes to the browser and the release before
    shows in the window (a test run: GitHub cannot be reached, so its page and Open on GitHub)."""
    out = output.replace("\r", "")
    hands = re.findall(r"^changelog: the mouse on (\S+): the hand$", out, re.M)
    if len(hands) != 2:
        return f"the hand shows on {hands} (not on both links)"
    if not re.search(r"^changelog: the browser opens https://github\.com/stardraft-editor/stardraft/pull/1$", out, re.M):
        return "the link to the pull request did not open the browser"
    if re.search(r"^changelog: the browser opens .*/releases/tag/", out, re.M):
        return "the link to the release before opened the browser (not the window)"
    if not re.search(r"^changelog: then not reached, page https://github\.com/stardraft-editor/stardraft/releases/tag/v9\.9\.9\.8$", out, re.M):
        return "the window did not go to the release before"
    return None


def check_changelog_offline(output):
    """None when the window says that GitHub cannot be reached, with Open on GitHub (the releases page) and Close."""
    out = output.replace("\r", "")
    if not re.search(r'^changelog: not reached, "", page https://github\.com/stardraft-editor/stardraft/releases, buttons Open on GitHub, Close; '
                     r'line "Could not get the release notes\. GitHub cannot be reached\."$', out, re.M):
        return "no line of the window that cannot reach GitHub"
    return None


def check_update_topbar(output):
    """None when the top bar shows Update for the newer release, its tooltip with the version."""
    out = output.replace("\r", "")
    m = re.search(r'^topbar: Update at (\d+),(\d+),(\d+),(\d+), tip "(.*)"$', out, re.M)
    if not m:
        return "the top bar has no Update"
    l, t, r, b = map(int, m.groups()[:4])
    if not (r - l >= 50 and 20 <= b - t <= 40 and t >= 0):
        return f"Update's box is {l},{t},{r},{b}"
    if m.group(5) != "Show the release notes of the newer release (v9.9.9.9)":
        return f"Update's tooltip is {m.group(5)!r}"
    return None


def check_update_ask(output):
    """None when StarDraft asks to update at its times only, with Update (or Download) and Not now."""
    out = output.replace("\r", "")
    for want in ("not started no", "at the start yes", "with no focus no", "after the question no", "an hour of work no", "back after less time no",
                 "while away no", "back yes", "a moment later no",
                 "quiet: never asked no, an hour after yes, a day after no, the clock went back no", "the answer is Update: no"):
        if f"update-ask: {want}\n" not in out:
            return f"not as it must be: {want}"
    if 'box: "Update": Not now\n' not in out:
        return "the question has no Not now"
    if "box text: A newer release is available: v9.9.9.9.\n" not in out:
        return "the question does not name the newer release"
    return None


def check_release_older(output):
    """None when a release published before this build's commit is not newer (nothing to install)."""
    if not re.search(r"^release: newer no, .*Check for updates: nothing \(up to date\)", output, re.M):
        return "an older release is offered as newer"
    return None


def check_release_drafts(output):
    """None when the newest release is found behind a page of drafts."""
    if not re.search(r'^release-drafts: page 2: "StarDraft 2 - v9\.9\.9\.9 \(build 0123abc\)" \(yes\)', output, re.M):
        return "the release behind a page of drafts was not found"
    return None


def check_release_token(output):
    """None when the request that GitHub refused with the token was made again without it, and found the release."""
    if not re.search(r'^release-token: 1 request with the token \(refused\), 1 without it: "StarDraft 2 - v9\.9\.9\.9 \(build 0123abc\)" \(yes\)',
                     output, re.M):
        return "the release was not found when GitHub refused the token"
    return None


# The New page, the start page, the side bars and the building snap (the window's own parts: the "  ui: ..." line after
# each input, sdl_shot_state.inc: sdlShotUi). Bug reports of 0.6.0-preview.1:
# The New page has no Back button (Cancel and Esc leave it): a click where Back was does nothing, Esc closes the page.
# A classic project can start from the terrain of a map (as an EUD project can import a map): Create makes a new map
# (untitled) with the map's tileset, size, terrain and doodads, and no units; the map file is the case's map ({map}: it is
# not opened before).
# TRG-190: a new trigger with four actions; the first and the third chosen (Ctrl+click) and deleted, or dragged to the end; the
# first two copied and pasted after the last one.
MULTI = ["--newproject", "{newdir}", "--workspace", "triggers", "--trig", "1", "--click", "433,169", "--key", "Enter", "--wait", "100",
             "--click", "460,371", "--type", "game speed", "--key", "Enter", "--click", "460,420", "--type", "victory", "--key", "Enter",
             "--click", "460,468", "--type", "defeat", "--key", "Enter", "--click", "460,516", "--type", "draw", "--key", "Enter"]
# TRG-154, TRG-192: "play wav" finds Play a sound; the sound's play button plays it; a comment of two lines.
# TRG-194: the first and third of three triggers dragged together to the next category; copied and pasted after themselves.
CASES += [("data-triggers-tree-multi", MULTI[:10] + ["--click", "200,158", "--key", "Ctrl+D", "--wait", "50", "--key", "Ctrl+D", "--wait", "50", "--click", "200,158",
           "--click", "200,206:Ctrl", "--drag", "200,206-200,228", "--wait", "100", "--key", "Ctrl+C", "--key", "Ctrl+V", "--wait", "100", "--check", "trignames"], "data"),
          # TRG-195: Find in triggers of a trigger in Definitions: the second row, with the list still open.
          ("data-triggers-own-field", ["--newproject", "{newdir}", "--workspace", "triggers", "--script", "{script:trigfield}"], "data"),
          ("data-triggers-own", ["--newproject", "{newdir}", "--workspace", "triggers", "--script", "{script:trigown}"], "data"),
          ("data-triggers-find-uses", ["--newproject", "{newdir}", "--workspace", "triggers", "--script", "{script:trigfinduses}", "--check", "trigblocks"], "data"),
          # SHL-148: a map file that another program changed.
          # The first of three tabs: it stays the first, and the others stay as they are.
          ("map-file-watch-tabs", ["--script", "{script:watchtabs}", "--check", "filewatch:{maps}/(4)Blood Bath.scm", "{watchmap}"], "map"),
          # The first and third of three triggers, the third dragged to its own place: 2, 1, 3.
          ("data-triggers-tree-gap", MULTI[:10] + ["--click", "200,158", "--key", "Ctrl+D", "--wait", "50", "--key", "Ctrl+D", "--wait", "50", "--click", "200,158",
           "--click", "200,206:Ctrl", "--drag", "200,206-200,197", "--wait", "100", "--check", "trignames"], "data"),
          # Two changes: the history that the map kept at the first load is no reason to ask at the second.
          ("map-file-watch-history", ["--script", "{script:watchhistory}", "--check", "filewatch:{maps}/(4)Blood Bath.scm", "--check", "filewatch:{map}",
           "--check", "maphistory", "{watchmap}"], "map"),
          # A protected map with no isometric data: the status bar says that it is view only, not that a save keeps something.
          ("map-protected-open", ["--move", "700,500", "{protectedmap}"], "map"),
          # A Korean map from before UTF-8 (its title and a unit's name in CP949) shows Korean, not Western letters (FMT-84).
          ("map-text-korean-old", ["--workspace", "props", "--check", "names", "{koreanmap}"], "map"),
          ("map-file-watch", ["--check", "filewatch:{maps}/(4)Blood Bath.scm", "{watchmap}"], "map")]
# PRJ-126 to PRJ-128: triggers.json that waits, that another program changed (Load changed file, Keep my version), and that
# cannot be written for a while.
CASES += [(f"triggers-file-{name}", ["--newproject", "{newdir}", "--workspace", "triggers", "--box", box, "--check", "trigfile:{timers}"], "map")
          for name, box in (("load", "0"), ("keep", "1"))]
CASES += [("data-triggers-sound-comment", MULTI[:10] + ["--click", "460,371", "--type", "play wav", "--key", "Enter", "--click", "470,378", "--wait", "200",
           "--type", "blastcan", "--key", "Enter", "--wait", "100", "--click", "530,378", "--click", "440,160", "--type", "One", "--key", "Enter", "--type", "Two",
           "--key", "Tab", "--wait", "100", "--check", "trigblocks"], "data")]
# The warning sign of a block is beside its text, not on it, where the text just fits the pane.
CASES += [("data-triggers-warning-sign", MULTI[:10] + ["--click", "460,371", "--type", "transmission", "--key", "Enter", "--wait", "100", "--size", "1160x900",
                                                       "--check", "trigblocks"], "data")]
# TRG-206: the same trigger with the compact list.
CASES += [("data-triggers-compact", MULTI + ["--command", "view.triggers.compact"], "data")]
# Timers (TRG-207 to TRG-214): the form of a timer with the mouse on When it ends, its length, a timer with two problems, the
# blocks, one in German, a Start's length, and the blocks that the search finds.
TIMERS = ["--size", "1280x720", "--workspace", "triggers"]
# The effect page: the handle, a bar of the timeline and its end, the frames, a color, the eye, the order, and a drag that the
# window's focus ends (check_effect_edit).
EFFECT_STEPS = [["--drag", "612,270-662,270"], ["--drag", "700,633-640,633"], ["--drag", "909,633-859,633"], ["--drag", "383,555-633,555"],
                ["--click", "1205,313"], ["--click", "1240,215"], ["--drag", "998,246-998,204"], ["--lostdrag", "612,270-662,270"]]
CASES += [("timers-form", TIMERS + ["--trig", "0:0", "--move", "560,230", "{timers}"], "map"),
          ("timers-form-length", TIMERS + ["--trig", "0:0", "--trigpop", "var:2", "{timers}"], "map"),
          ("timers-form-ends", TIMERS + ["--trig", "0:0", "--trigpop", "var:20", "{timers}"], "map"),
          ("timers-warnings", TIMERS + ["--trig", "0:1", "{timers}"], "map"),
          ("timers-blocks", TIMERS + ["--trig", "2:0", "{timers}"], "map"),
          ("timers-blocks-german", TIMERS + ["--lang", "de", "--trig", "2:0", "{timers}"], "map"),
          ("timers-form-german", TIMERS + ["--lang", "de", "--trig", "0:1", "{timers}"], "map"),
          ("timers-start-length", TIMERS + ["--trig", "2:0", "--trigsel", "0", "--trigpop", "2", "{timers}"], "map")]
# Text menus (TRG-270 to TRG-279): the page of a menu, of a line, a centered one, the light theme, a small window, a block
# that shows it, Insert value, and typing in the lines (check_menu_typing).
MENUS = ["--size", "1600x1000", "--workspace", "triggers"]
CASES += [("menus-page", MENUS + ["--trig", "0:1", "{menus}"], "map"),
          ("textfx-play", MENUS + ["--trig", "1:0", "--trigsel", "0", "--wait", "1300", "{menus}"], "map"),
          ("drawing-page", MENUS + ["--trig", "0:4", "--trigsel", "0", "{menus}"], "map"),
          ("drawing-buttons", MENUS + ["--trig", "0:5", "--trigsel", "1", "{menus}"], "map"),
          ("drawing-page-light", MENUS + ["--theme", "light", "--trig", "0:4", "{menus}"], "map"),
          ("drawing-drag", MENUS + ["--trig", "0:4", "--drag", "435,273-555,293", "{menus}"], "map"),
          ("drawing-show", MENUS + ["--trig", "1:1", "--trigsel", "0", "{menus}"], "map"),
          # Elements (TRG-340 to TRG-344): the list with a shared slot, the sprite bar, and the element's triggers.
          ("drawing-click", MENUS + ["--trig", "2:1", "--trigsel", "1", "{menus}"], "map"),
          ("element-menu", MENUS + ["--trig", "0:4", "--rclick", "150,162", "{menus}"], "map"),
          ("element-triggers", MENUS + ["--trig", "0:5", "--click", "1530,115", "{menus}"], "map"),
          ("element-add-triggers", MENUS + ["--trig", "0:5", "--click", "1530,115:Pick3", "--key", "Ctrl+Z", "{menus}"], "map"),
          ("element-german", MENUS + ["--size", "1100x700", "--lang", "de", "--trig", "0:5", "{menus}"], "map"),
          ("element-edit", MENUS + ["--trig", "0:5", "--click", "150,214", "--key", "Ctrl+D", "--key", "Ctrl+X", "--key", "Ctrl+V", "--click", "150,121:Pick0", "--click", "150,121:Pick11", "--key", "Ctrl+X",
                                    "--key", "Del", "{menus}"], "map"),
          ("element-back", MENUS + ["--trig", "2:1", "--click", "31,424", "--click", "150,158", "--key", "Del", "--click", "31,250", "{menus}"], "map"),
          ("element-share", MENUS + ["--trig", "0:5", "--drag", "150,218-150,162", "--key", "Ctrl+Z", "{menus}"], "map"),
          ("drawing-options", ["--size", "1600x1000", "--workspace", "project", "{menus}"], "map"),
          ("textfx-play-light", MENUS + ["--theme", "light", "--trig", "1:0", "--trigsel", "0", "--wait", "1300", "{menus}"], "map"),
          ("textfx-play-small", MENUS + ["--size", "900x600", "--trig", "1:0", "--trigsel", "0", "--wait", "1300", "{menus}"], "map"),
          ("menus-line", MENUS + ["--trig", "0:1:2", "{menus}"], "map"),
          ("menus-center", MENUS + ["--trig", "0:2:1", "{menus}"], "map"),
          ("menus-line-light", MENUS + ["--theme", "light", "--trig", "0:1:2", "{menus}"], "map"),
          ("menus-line-small", ["--size", "1000x640", "--workspace", "triggers", "--trig", "0:1:2", "{menus}"], "map"),
          ("menus-medic", MENUS + ["--trig", "0:1:3", "{menus}"], "map"),
          ("menus-insert", MENUS + ["--trig", "0:1:2", "--popclick", "1535,447", "{menus}"], "map"),
          ("menus-blocks", MENUS + ["--trig", "2:0", "{menus}"], "map")]
# Typing in the lines: at the end of one, Enter and a new one; a color for the text typed next; a row under the last line;
# Backspace in the empty line; and Undo of the typing.
# Command cards (TRG-300 to TRG-317): the page of a card, of a button, of one of the game's buttons, an empty card, the light theme, a
# small window and a trigger with the blocks.
CASES += [("cards-page", MENUS + ["--trig", "0:1", "{cards}"], "map"),
          ("cards-button", MENUS + ["--trig", "0:1:2", "{cards}"], "map"),
          ("cards-button-light", MENUS + ["--theme", "light", "--trig", "0:1:2", "{cards}"], "map"),
          ("cards-button-small", ["--size", "1000x640", "--workspace", "triggers", "--trig", "0:1:2", "{cards}"], "map"),
          ("cards-game", MENUS + ["--trig", "0:1:0", "{cards}"], "map"),
          ("cards-empty", MENUS + ["--trig", "0:3", "{cards}"], "map"),
          ("cards-blocks", MENUS + ["--trig", "2:0", "{cards}"], "map")]
# A new button that is typed, a button dragged to a free place and to one that has a button, the wheel on the hotkey, one of the game's
# buttons, the buttons of a unit type, a deleted button, a copy (it goes to a free place), and Undo.
CASES += [("cards-new", MENUS + ["--script", "{script:cardnew}", "--trig", "0:1", "{cards}"], "map"),
          ("cards-drag", MENUS + ["--trig", "0:1:2", "--drag", "546,219-421,343", "{cards}"], "map"),
          ("cards-swap", MENUS + ["--trig", "0:1:2", "--drag", "546,219-484,219", "{cards}"], "map"),
          ("cards-wheel", MENUS + ["--trig", "0:1:2", "--wheel", "800,229,0,-1", "{cards}"], "map"),
          ("cards-pick-game", MENUS + ["--trig", "0:1:4", "--click", "800,201", "--type", "patrol", "--key", "Enter", "{cards}"], "map"),
          ("cards-copy-unit", MENUS + ["--trig", "0:3", "--click", "680,205", "--type", "terran marine", "--key", "Enter", "{cards}"], "map"),
          ("cards-delete", MENUS + ["--trig", "0:1:2", "--box", "0", "--click", "546,219", "--key", "Del", "{cards}"], "map"),
          ("cards-duplicate", MENUS + ["--trig", "0:1:2", "--click", "200,230", "--key", "Ctrl+D", "{cards}"], "map"),
          ("cards-undo", MENUS + ["--script", "{script:cardundo}", "--trig", "0:1:2", "{cards}"], "map"),
          ("cards-cost", MENUS + ["--trig", "0:1:2", "--click", "830,285", "--type", "50", "--key", "Enter", "{cards}"], "map"),
          ("cards-target", MENUS + ["--trig", "0:1:2", "--wheel", "800,257,0,-1", "{cards}"], "map")]
SCRIPTS["cardnew"] = """click 421,281
type Fire
wait 900
"""
SCRIPTS["cardundo"] = """drag 546,219-421,343
wait 100
command edit.undo
wait 300
"""
SCRIPTS["menutype"] = """click 1000,222
key End
type  now
wait 900
key Enter
type Firebat
wait 900
"""
SCRIPTS["menubelow"] = """click 1000,334
type Below
wait 900
"""
SCRIPTS["menuback"] = """click 1000,222
key End
key Enter
key Backspace
wait 900
"""
SCRIPTS["menuundo"] = """click 1000,222
key End
type  now
wait 900
command edit.undo
wait 300
"""
SCRIPTS["menuenterundo"] = """click 1000,222
key End
key Enter
wait 900
key Ctrl+Z
wait 300
"""
SCRIPTS["menuundofocus"] = """click 1000,222
key End
type  now
wait 900
click 1000,267
command edit.undo
wait 300
type X
wait 900
"""
CASES += [("menus-enter-undo", MENUS + ["--script", "{script:menuenterundo}", "--trig", "0:1", "{menus}"], "map"),
          ("menus-undo-focus", MENUS + ["--script", "{script:menuundofocus}", "--trig", "0:1", "{menus}"], "map")]
CASES += [("menus-type", MENUS + ["--script", "{script:menutype}", "--trig", "0:1", "{menus}"], "map"),
          ("menus-below", MENUS + ["--script", "{script:menubelow}", "--trig", "0:1", "{menus}"], "map"),
          ("menus-back", MENUS + ["--script", "{script:menuback}", "--trig", "0:1", "{menus}"], "map"),
          ("menus-undo", MENUS + ["--script", "{script:menuundo}", "--trig", "0:1", "{menus}"], "map")]
# Typed and local variables (TRG-225 to TRG-228): a unit type's form, the kinds, a list's form and what it holds, a location's
# default value, the blocks, a new value of a typed variable, a value in a block after New local variable, and which item a text shows.
CASES += [("typed-form", TIMERS + ["--trig", "0:0", "{typed}"], "map"),
          ("typed-kinds", TIMERS + ["--trig", "0:0", "--trigpop", "var:0", "{typed}"], "map"),
          ("typed-list", TIMERS + ["--trig", "0:2", "{typed}"], "map"),
          # TRG-249: the items' own default values, the picker of one, and a Reset.
          ("typed-items", TIMERS + ["--trig", "0:6", "{typed}"], "map"),
          ("typed-items-pick", TIMERS + ["--trig", "0:6", "--trigpop", "var:100002", "{typed}"], "map"),
          ("typed-items-long", TIMERS + ["--trig", "0:7", "--wheel", "800,500,0,-40", "{typed}"], "map"),
          ("typed-holds", TIMERS + ["--trig", "0:2", "--trigpop", "var:4", "{typed}"], "map"),
          ("typed-default", TIMERS + ["--trig", "0:1", "--trigpop", "var:2", "{typed}"], "map"),
          ("own-blocks", TIMERS + ["--trig", "2:0", "{defense}"], "map"),
          ("own-params", TIMERS + ["--trig", "0:0", "--move", "770,191", "{defense}"], "map"),
          # TRG-261, TRG-262: an effect's page, one with no layer, the images to add; and each drag and click with its undo.
          ("effect-page", TIMERS + ["--trig", "0:0", "{effects}"], "map"),
          ("effect-page-light", TIMERS + ["--theme", "light", "--trig", "0:0", "{effects}"], "map"),
          ("effect-page-small", TIMERS + ["--size", "1000x640", "--trig", "0:0", "{effects}"], "map"),
          ("effect-empty", TIMERS + ["--trig", "0:1", "{effects}"], "map"),
          ("effect-pick", TIMERS + ["--size", "1600x1000", "--trig", "0:0", "--popclick", "1563,181", "{effects}"], "map"),
          ("effect-blocks", TIMERS + ["--trig", "2:0", "{effects}"], "map"),
          ("effect-edit", TIMERS + ["--trig", "0:0"] + [x for step in EFFECT_STEPS for x in (*step, "--key", "Ctrl+Z")] + ["{effects}"], "map"),
          ("effect-pattern", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", "4", "--key", "+", "{effects}"], "map"),
          ("effect-pattern-field", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", "1", "--click", "1078,500", "--key", "Ctrl+A", "--key", "5", "--type", "5", "--key", "0", "--type", "0", "--key", "Enter",
                                             "--click", "1078,439", "--key", "Ctrl+A", "--key", "1", "--type", "1", "--key", "2", "--type", "2", "--key", "Enter", "{effects}"], "map"),
          ("effect-pattern-small", TIMERS + ["--size", "1000x640", "--trig", "0:0", "--click", "850,215", "--key", "2", "--wheel", "850,300,0,-5", "{effects}"], "map"),
          ("effect-pattern-menu", TIMERS + ["--trig", "0:0", "--rclick", "1100,215", "{effects}"], "map"),
          ("effect-pattern-pictures", TIMERS + ["--trig", "0:0", "--rclick", "1100,215:2", "{effects}"], "map"),
          # TRG-265: the Fan tile, 9 of the dots, the delay's handle; the mouse on a color changes only the stage; the dial.
          ("effect-pattern-tiles", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", "1", "--click", "1118,384", "--click", "1062,413", "--drag", "923,633-967,633", "{effects}"], "map"),
          # TRG-264: an area; the effect repeats, so its copies go on over the end.
          ("effect-area", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", "6", "{effects}"], "map"),
          ("effect-snow", TIMERS + ["--trig", "0:1", "--click", "340,560", "{effects}"], "map"),
          ("effect-try", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", "1", "--move", "1100,313", "--move", "1230,384", "{effects}"], "map"),
          ("effect-dial", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", ".", "--key", ".", "--drag", "960,212-938,236", "{effects}"], "map"),
          # TRG-266, TRG-267: a preview turned to the right with a drag, its menu, and an effect with sounds.
          ("effect-direction", TIMERS + ["--trig", "0:0", "--click", "1100,215", "--key", ".", "--key", ".", "--drag", "612,320-652,320", "{effects}"], "map"),
          ("effect-sounds", TIMERS + ["--trig", "0:2", "--drag", "491,655-551,655", "{effects}"], "map"),
          ("effect-sounds-menu", TIMERS + ["--trig", "0:2", "--rclick", "491,655", "{effects}"], "map"),
          # TRG-340: the list of the Elements workspace: a new one and its undo, a click and Del, the menu and its items, a name that a
          # trigger uses, an undo of a trigger's step (Triggers shows), and a block that takes a new effect or shows its own.
          ("effect-list-new", TIMERS + ["--trig", "0:0", "--click", "154,120:Pick11", "--key", "Ctrl+Z", "--key", "Ctrl+Y", "{effects}"], "map"),
          ("effect-list-delete", TIMERS + ["--trig", "0:0", "--click", "130,185", "--key", "Del", "--key", "Down", "--key", "Ctrl+Z", "{effects}"], "map"),
          ("effect-list-menu", TIMERS + ["--trig", "0:0", "--rclick", "130,157", "{effects}"], "map"),
          ("effect-list-duplicate", TIMERS + ["--trig", "0:0", "--rclick", "130,157:1", "--check", "ui", "{effects}"], "map"),
          ("effect-list-rename", TIMERS + ["--trig", "0:0", "--click", "130,157", "--key", "F2", "--key", "Ctrl+A", "--type", "lavaPortal", "--key", "Enter", "--click", "31,250", "--click", "200,231", "{effects}"], "map"),
          ("effect-undo-triggers", TIMERS + ["--trig", "2:0", "--click", "700,377", "--key", "Del", "--click", "31,424", "--key", "Ctrl+Z", "{effects}"], "map"),
          ("effect-undo-delete", TIMERS + ["--trig", "0:4", "--click", "31,424", "--click", "130,157", "--key", "Del", "--key", "Ctrl+Z", "--click", "31,250", "{effects}"], "map"),
          ("effect-list-focus", TIMERS + ["--trig", "0:0", "--click", "130,185", "--key", "Shift+Tab", "--key", "Tab", "--click", "130,157", "--click", "1100,500", "--key", "Enter", "{effects}"], "map"),
          ("effect-block-list", TIMERS + ["--trig", "2:0", "--trigsel", "4", "--trigpop", "0", "{effects}"], "map"),
          ("effect-tree", TIMERS + ["--trig", "0", "--drag", "130,158-130,125", "--click", "130,110", "{effects}"], "map"),
          ("effect-ready-made", TIMERS + ["--trig", "0:1", "--click", "370,235", "--key", "Del", "{effects}"], "map"),
          ("own-params-order", TIMERS + ["--trig", "0:0", "--script", "{script:trigparams}", "{ownorder}"], "map"),
          ("typed-blocks", TIMERS + ["--trig", "2:0", "{typed}"], "map"),
          ("typed-value", TIMERS + ["--trig", "2:0", "--trigsel", "1", "--trigpop", "2", "{typed}"], "map"),
          ("typed-local-value", TIMERS + ["--trig", "2:0", "--trigsel", "4", "--trigpop", "0", "{typed}"], "map"),
          # TRG-355: the item of a list that Change a variable changes: the pop-out suggests the current player and the variables.
          ("typed-list-item-set", TIMERS + ["--trig", "2:0", "--trigsel", "4", "--trigpop", "0", "--listpick", "scores", "{typed}"], "map"),
          # Every block asks in the same way: an item of a list in the value's pop-out, a player of a player array in a list.
          ("typed-item-list", TIMERS + ["--trig", "2:3", "--trigsel", "0", "--trigpop", "0", "{typed}"], "map"),
          ("typed-item-players", TIMERS + ["--trig", "2:3", "--trigsel", "1", "--trigpop", "0", "{typed}"], "map"),
          ("typed-item-players-set", TIMERS + ["--trig", "2:3", "--trigsel", "2", "--trigpop", "0", "--listpick", "gold", "{typed}"], "map"),
          ("typed-item-players-text", TIMERS + ["--trig", "2:3", "--trigsel", "3", "--trigpop", "0", "--listpick", "item", "{typed}"], "map"),
          # TRG-380: the blocks behind the code in the game's EUD error message, and a pick.
          ("typed-euderror", TIMERS + ["--trig", "0:0", "--key", "Ctrl+P", "--type", "EUD error", "--key", "Enter", "--wait", "100", "--type", "EUD ERROR: 0x6F033967", "--key", "Enter", "--wait", "200", "{typed}"], "map"),
          ("typed-euderror-pick", TIMERS + ["--trig", "0:0", "--key", "Ctrl+P", "--type", "EUD error", "--key", "Enter", "--wait", "100", "--type", "0xE6649AEB", "--key", "Enter", "--wait", "200", "--key", "Down", "--key", "Enter", "--wait", "200", "--check", "trigblocks", "{typed}"], "map"),
          # PRJ-132: the game stopped with an EUD error: the Log has the block as a link, and it is selected.
          ("typed-gamestop", TIMERS + ["--trig", "0:0", "--gamestop", "sd_techAddr(,6F03395B", "--log", "--check", "trigblocks", "{typed}"], "map"),
          ("typed-local-type", TIMERS + ["--trig", "2:0", "--trigsel", "2", "--trigpop", "0", "{typed}"], "map"),
          ("typed-text-item", TIMERS + ["--trig", "2:0", "--trigsel", "5", "--trigpop", "0", "{typed}"], "map"),
          ("typed-menu", TIMERS + ["--trig", "0:0", "--rclick", "200,110", "{typed}"], "map"),
          # The new name of a local variable's duplicate: the actions below stay with the first one. Without a duplicate they follow.
          ("typed-local-duplicate", TIMERS + ["--trig", "2:0", "--trigsel", "0", "--key", "Ctrl+D", "--click", "534,426", "--key", "Ctrl+A", "--type", "total", "--key", "Enter", "{typededit}"], "map"),
          # The code pane shows the selected trigger's function, also with a comment over it, and the right one of two with one name.
          ("typed-code-comment", TIMERS + ["--trig", "2:1", "--trigcode", "{typed}"], "map"),
          ("typed-code-samename", TIMERS + ["--trig", "2:2:0", "--trigcode", "{typed}"], "map"),
          # TRG-188: Ctrl+K, X opens the code pane, and Trigger code pane gets its check. TRG-247: the pane's line numbers, and Line
          # numbers in the menu beside </> (the pane is on there: --trigcode), which turns them off; the menu itself.
          ("typed-code-check", TIMERS + ["--trig", "2:1", "--key", "Ctrl+K", "--key", "X", "--check", "menus", "--check", "codepane", "{typed}"], "map"),
          ("typed-code-closed", TIMERS + ["--trig", "2:1", "--trigcode", "--key", "Ctrl+K", "--key", "X", "--check", "menus", "{typed}"], "map"),
          ("typed-code-menu", TIMERS + ["--trig", "2:1", "--trigcode", "--click", "757,122", "--wait", "300", "{typed}"], "map"),
          ("typed-code-lines-off", TIMERS + ["--trig", "2:1", "--trigcode", "--click", "757,122:Pick3", "--check", "codepane", "{typed}"], "map"),
          # TRG-252: Ctrl+wheel over the code changes its text size, not the blocks'; Ctrl+0 there resets it, and over the blocks theirs.
          ("typed-code-zoom", TIMERS + ["--trig", "2:1", "--trigcode", "--wheel", "1000,400,0,5:Ctrl", "--check", "codepane", "{typed}"], "map"),
          ("typed-code-zoom-reset", TIMERS + ["--trig", "2:1", "--trigcode", "--wheel", "1000,400,0,5:Ctrl", "--wheel", "600,400,0,2:Ctrl",
                                              "--move", "1000,400", "--key", "Ctrl+0", "--check", "codepane", "{typed}"], "map"),
          ("typed-code-zoom-blocks", TIMERS + ["--trig", "2:1", "--trigcode", "--wheel", "1000,400,0,5:Ctrl", "--wheel", "600,400,0,2:Ctrl",
                                               "--move", "600,400", "--key", "Ctrl+0", "--check", "codepane", "{typed}"], "map"),
          # TRG-251: a list with choices that an update added (the settings have only some of them): a dot at each, not at the value
          # there now; it goes when the user takes the choice; with no such setting (a new user, or an update from before it) none.
          ("typed-new-choice", ["--settings", "{knownchoices:VarModifier=SetTo,Subtract}"] + TIMERS + ["--trig", "2:1", "--trigsel", "0", "--trigpop", "1", "{typed}"], "map"),
          ("typed-new-choice-now", ["--settings", "{knownchoices:VarModifier=Subtract}"] + TIMERS + ["--trig", "2:1", "--click", "547,348", "--key", "Esc", "{typededit}"], "map"),
          ("typed-new-choice-taken", ["--settings", "{knownchoices:VarModifier=SetTo,Subtract}"] + TIMERS + ["--trig", "2:1", "--click", "547,348", "--key", "Down", "--key", "Enter",
                                      "--click", "540,348", "--key", "Esc", "{typededit}"], "map"),
          ("typed-new-choice-none", ["--settings", "{knownchoices:=}"] + TIMERS + ["--trig", "2:1", "--click", "547,348", "--key", "Esc", "{typededit}"], "map"),
          ("typed-local-rename", TIMERS + ["--trig", "2:0", "--trigsel", "0", "--click", "534,377", "--key", "Ctrl+A", "--type", "total", "--key", "Enter", "{typededit}"], "map")]
# A unit variable with one unit for each player (TRG-237): its form, its choice, and its names in a block and in the list of units.
CASES += [("heroes-form", TIMERS + ["--trig", "0:0", "{heroes}"], "map"),
          ("heroes-holds", TIMERS + ["--trig", "0:1", "--trigpop", "var:4", "{heroes}"], "map"),
          ("heroes-change", TIMERS + ["--trig", "0:1", "--click", "560,199", "--key", "Down", "--key", "Enter", "{heroes}"], "map"),
          ("heroes-block", TIMERS + ["--trig", "2:0", "{heroes}"], "map"),
          ("heroes-value", TIMERS + ["--trig", "2:0", "--trigsel", "0", "--trigpop", "0", "{heroes}"], "map")]
CASES += [("data-triggers-multi-delete", MULTI + ["--click", "1200,377", "--click", "1200,475:Ctrl", "--key", "Del", "--check", "trigblocks"], "data"),
          ("data-triggers-multi-drag", MULTI + ["--click", "1200,377", "--click", "1200,475:Ctrl", "--drag", "1200,377-1200,540", "--check", "trigblocks"], "data"),
          ("data-triggers-multi-copy", MULTI + ["--click", "1200,377", "--click", "1200,426:Shift", "--key", "Ctrl+C", "--click", "1200,524", "--key", "Ctrl+V",
                                                "--check", "trigblocks"], "data")]
# File > New (Ctrl+N) and the tabs' + show the start page with a project open (Esc goes back to the map); its EUD card and
# Create make a new project in a tab of its own (the open project stays).
# Each side bar is resized by a drag of its edge next to the map (the width cursor over it), from 200 to 640 px.
# Buildings snap to tile edges while Options > Units > Snap buildings to tiles is on (the default; the unit snap is
# for the other units): a placed or dragged Command Center has its box on the tile grid (x on a tile edge, y 16 px off);
# with the option off ({nosnapsettings}) it stays where the mouse put it.
# Every New entry works after a project was opened (File > Open, the project given to the program, another workspace
# first, its tab closed): File > New project (Ctrl+N) and the tabs' + show the start page, its cards and Project > New
# EUD project (Ctrl+Shift+N) the New page, and Create makes the project in the folder typed ({newdir}), in a tab of its
# own. While the New page (or the start page over a map) shows, the side bar's other workspaces and Ctrl+2 do nothing.
# The last tab closed from any workspace (Data, Triggers, Briefing) goes to the start page in the Map workspace; a classic
# map's tab after a project's in Data shows its map.
CASES += [
    # (game data: without it the New page does not open; a new map needs the game's files)
    ("newpage-noback", ["--newpage", "eud", "--click", "382,218", "--key", "Esc"], "data"),
    ("project-newproject", ["--key", "Ctrl+N", "--click", "831,308", "--click", "1290,264", "--key", "Ctrl+A", "--type", "{newdir}",
                            "--click", "1444,922"], "project"),
    # The map's commands do nothing while the start page shows over the map (Del after Select all deletes no unit).
    ("map-start-over-map", ["--mode", "units", "--key", "Ctrl+A", "--key", "Ctrl+N", "--key", "Del", "--key", "Esc"], "map"),
    ("project-newpage-esc", ["--key", "Ctrl+N", "--key", "Esc", "--click", "150,44", "--key", "Esc", "--key", "Ctrl+Shift+N", "--key", "Esc"], "project"),
    ("project-open-new", ["--key", "Ctrl+O", "--pick", "{project}", "--key", "Ctrl+N", "--click", "831,308", "--click", "1290,264", "--key", "Ctrl+A", "--type", "{newdir}", "--click", "1444,922"], "project"),
    ("project-triggers-neweud", ["--workspace", "triggers", "--key", "Ctrl+Shift+N", "--click", "1290,264", "--key", "Ctrl+A", "--type", "{newdir}", "--click", "1444,922"], "project"),
    ("project-close-new", ["--workspace", "data", "--key", "Ctrl+W", "--click", "831,308", "--click", "30,190", "--key", "Ctrl+2",
                           "--click", "1290,264", "--key", "Ctrl+A", "--type", "{newdir}", "--click", "1444,922"], "project"),
    ("project-newpage-locked", ["--key", "Ctrl+Shift+N", "--click", "30,190", "--key", "Ctrl+2", "--key", "Ctrl+3", "--key", "Esc",
                                "--key", "Ctrl+N", "--click", "495,308", "--click", "30,190", "--key", "Esc"], "project"),
    ("project-close-data", ["--workspace", "data", "--key", "Ctrl+W"], "project"),
    ("project-close-triggers", ["--workspace", "triggers", "--key", "Ctrl+W"], "project"),
    ("project-close-briefing", ["--workspace", "briefing", "--key", "Ctrl+W"], "project"),
    ("map-close-project-data", ["--newproject", "{newdir}", "--key", "Ctrl+2", "--key", "Ctrl+W"], "map"),
    # The map's Edit commands, the quick picker (Q) and Rename location (F2) do nothing to the map in Data and Triggers
    # (the units, doodads, locations and the selection stay); the workspace's own Edit commands are enabled, the others
    # gray (the menu items and the top bar's buttons): Data copies and pastes entries, Triggers cuts, copies, pastes and
    # duplicates; Q in Data opens the quick picker of its entries (Go to a .dat entry), not the map's.
    ("project-edit-data", ["--mode", "units", "--key", "Ctrl+A", "--key", "Ctrl+2", "--key", "Ctrl+A", "--key", "Ctrl+C", "--key", "Ctrl+X",
                           "--key", "Ctrl+D", "--key", "F2", "--key", "Del", "--key", "Q"], "project"),
    ("project-edit-triggers", ["--mode", "units", "--key", "Ctrl+A", "--key", "Ctrl+3", "--key", "Ctrl+A", "--key", "Del", "--key", "F2",
                               "--key", "Q", "--key", "1"], "project"),
    ("map-sidebar-resize", ["--move", "341,500", "--drag", "341,500-401,500", "--move", "1323,500", "--drag", "1323,500-1263,500",
                            "--drag", "401,500-1001,500", "--drag", "701,500-101,500", "--move", "900,500"], "map"),
    ("map-building-nosnap", ["--settings", "{nosnapsettings}", "--mode", "units", "--key", "Q", "--type", "Command Center", "--key", "Enter", "--click", "701,651", "--key", "Esc",
                             "--drag", "701,651-713,659"], "map"),
    ("map-building-snap", ["--mode", "units", "--key", "Q", "--type", "Command Center", "--key", "Enter",
                           "--click", "701,651", "--key", "Esc", "--drag", "701,651-713,659"], "map"),
]
# Shift and Ctrl held while things are placed (OBJ-123): Shift puts a unit on another one and a doodad anywhere, Ctrl does
# the opposite of the snap (locations) and of Options > Doodads > Auto convert to terrain (OBJ-124).
CASES += [("map-place-keys-units", ["--mode", "units", "--click", "1430,433", "--click", "900,500", "--click", "900,500", "--click", "900,500:Shift"], "map"),
          ("map-place-keys-doodads", ["--mode", "doodads", "--click", "115,600", "--click", "830,520:Shift", "--click", "830,350:Shift+Ctrl", "--key", "Ctrl+Z"], "map"),
          ("map-place-keys-locations", ["--mode", "locations", "--drag", "520,640-600,700", "--drag", "700,640-783,701:Ctrl",
                                        "--drag", "520,540-583,601:Shift"], "map")]
# Ctrl+click on the map adds its tile to the selected tiles, Alt+click takes it alone (TER-27).
CASES += [("map-tiles-add", ["--rect", "--click", "tile40", "--click", "560,690:Ctrl", "--click", "560,690:Ctrl", "--key", "V",
                             "--click", "830,350:Ctrl", "--click", "560,690:Alt"], "map")]
# Two custom terrains selected (TER-126, TER-127): the Brush places one of them, the Spray several, whole and apart; a
# Ctrl+click takes one out of the selection again.
CASES += [("map-custom-spray", ["--custom", "--stamps", "{newdir}", "--key", "V", "--drag", "520,640-530,650", "--click", "525,645:Menu8", "--type", "AA",
                                "--key", "Enter", "--drag", "720,640-750,650", "--click", "735,645:Menu8", "--type", "BB", "--key", "Enter", "--key", "B",
                                "--click", "custom=AA", "--click", "custom=BB:Ctrl", "--click", "830,520", "--key", "A", "--drag", "800,350-860,350",
                                "--key", "Ctrl+Z", "--click", "custom=AA:Ctrl"], "map")]
# The Custom list (TER-66): three custom terrains of 2 x 2, 20 x 17 and 11 x 4 tiles in the order of their sizes (the Sort
# menu's third order); Names off, then a grid (of the normal size: no names), the large size, and Names on again.
CASES += [("map-custom-names", ["--size", "1600x1000", "--custom", "--stamps", "{newdir}", "--key", "V", "--drag", "520,640-530,650", "--click", "525,645:Menu8", "--type", "AA",
                                "--key", "Enter", "--drag", "720,640-850,750", "--click", "735,645:Menu8", "--type", "BB", "--key", "Enter",
                                "--drag", "720,440-790,460", "--click", "735,445:Menu8", "--type", "CC", "--key", "Enter",
                                "--click", "252,558:Pick2",
                                "--click", "custom=AA:Menu18", "--click", "custom=AA:Menu12", "--click", "custom=AA:Menu15", "--click", "custom=AA:Menu18"], "map")]
# A wheel's zoom sets it off, in the View menu too; a pan (the arrow keys) does not.
CASES += [("map-gameview-zoom", ["--mode", "units", "--key", "Ctrl+Shift+G", "--wheel", "700,500,0,-2", "--check", "menus"], "map"),
          ("map-gameview-pan", ["--mode", "units", "--key", "Ctrl+Shift+G", "--key", "Right", "--key", "Down", "--check", "menus"], "map")]
# In-game view (VIEW-30): the console's picture from the install (gameconsole: its race; "blocks": the install has none;
# consoleparts: 3 with HD graphics, 1 with SD), off and on, then with SD graphics.
CASES += [("map-gameview", ["--mode", "units", "--key", "Ctrl+Shift+G", "--key", "Ctrl+Shift+G", "--key", "Ctrl+Shift+G", "--key", "Ctrl+K", "--key", "S"], "map"),
          ("cmbw-gameview", ["--cmbw", "--size", "1600x1000", "--mode", "units", "--key", "Ctrl+Shift+G", "{cmbwmap}"], "cmbw"),
          # (from a mod's tab to a normal one, whose graphics are HD again: its view stays as it was)
          ("cmbw-gameview-tab", ["--cmbw", "--size", "1600x1000", "--newproject", "{newdir}", "--key", "Ctrl+Shift+Tab", "--key", "Ctrl+Shift+G", "--key", "Ctrl+Tab",
                                 "{cmbwmap}"], "cmbw")]
# The Tiles list's walkability box (TER-128) and its pattern (TER-129): Fully walkable, then a pattern of one block, and of
# the 16 blocks (the same tiles as Fully walkable).
CASES += [("map-tiles-walkable", ["--rect", "--click", "walkbox", "--key", "Down", "--key", "Enter", "--click", "walkbox", "--key", "End", "--key", "Enter",
                                  "--click", "walk0"] + [x for k in range(1, 16) for x in ("--click", f"walk{k}")], "map")]
# A right click on the empty space of the trigger lists: Paste (TRG-220, TRG-221).
# TRG-20: the first of three triggers, then Ctrl+click on the third (both chosen), on the second (all), on the second again
# (out), and Del: the two go.
CASES += [("map-classictrig-ctrl", ["--workspace", "classictriggers", "--click", "200,268", "--click", "200,356:Ctrl", "--click", "200,312:Ctrl",
                                    "--click", "200,312:Ctrl", "--key", "Del"], "map")]
CASES += [("map-classictrig-paste-menu", ["--workspace", "classictriggers", "--key", "T", "--click", "200,758", "--key", "Ctrl+C", "--click", "200,778:Menu0"], "map"),
          ("triggers-paste-menu", ["--size", "1600x1000", "--workspace", "triggers", "--trig", "2:0", "--key", "Ctrl+C", "--click", "200,850:Menu4", "{timers}"], "map")]
# Protected terrain (core/protected_layer.inc): a terrain selection's menu > Protect terrain (item 8); then the
# isometric brush (Solar Array) is dragged over it and around it, the fill clicks in it (nothing) and next to it, and
# Rectangle's brush puts a tile of the Tiles list in it (nothing) and next to it. --check protect: none of the
# protected tiles has another tile than the map file, the tiles around them do; the right click at the end shows
# Unprotect terrain.
# Lists of blocks: each input, and the order of the blocks after it (None: not checked). Dynamic triggers: Show text, Create
# units and Victory; the last one dragged to the top by its sentence; the same with the mouse lost; two chosen with Shift+click.
BLOCK_STEPS = {
    "dynkeys": [
        ("click 240,114", None), ("click 150,154", None),
        ("click 480,520", None), ("type Show text", None), ("key Enter", "actions act.print*;"),
        ("click 480,570", None), ("type Create units", None), ("key Enter", "actions act.print act.spawn*;"),
        ("click 480,618", None), ("type Victory", None), ("key Enter", "actions act.print act.spawn act.victory*;"),
        ("drag 900,623-900,510", "actions act.victory* act.print act.spawn;"),
        ("lostdrag 900,623-900,510", "actions act.victory act.print act.spawn*;"),
        ("click 900,525", "actions act.victory* act.print act.spawn;"),
        ("click 900,574:Shift", "actions act.victory* act.print* act.spawn;"),
        ("key Alt+Down", "actions act.spawn act.victory* act.print*;"),
        ("key Ctrl+D", "actions act.spawn act.victory act.print act.victory* act.print*;"),
        ("key Ctrl+Z", "actions act.spawn act.victory act.print*;"),
        ("key Up", None), ("key Up", "actions act.spawn* act.victory act.print;"), ("key Up", "conditions cond.always*;"),
        ("key Down", "actions act.spawn* act.victory act.print;"),
        ("key Shift+Down", "actions act.spawn* act.victory* act.print;"),
        ("key Ctrl+X", "actions act.print*;"),
        ("key Ctrl+V", "actions act.print act.spawn* act.victory*;"),
        ("key Ctrl+A", "actions act.print* act.spawn* act.victory*;"),
        ("key Del", None),
    ],
    # Trigger 1 of {snapmap}: Comment (47) and Victory (1).
    "classickeys": [
        ("click 800,433", "types 47* 1;"),
        ("drag 800,482-800,420", "types 1* 47;"),
        ("lostdrag 800,482-800,420", "types 1 47*;"),
        ("click 800,433", "types 1* 47;"),
        ("click 800,482:Shift", "types 1* 47*;"),
        ("key Ctrl+D", "types 1 47 1* 47*;"),
        ("key Alt+Up", "types 1 1* 47* 47;"),
        ("key Ctrl+Z", "types 1 47* 1 47;"),
        ("key Up", None), ("key Up", None), ("key Up", None), ("key Up", None),
        ("key Down", None), ("key Down", "types 1 47* 1 47;"),
        ("key Shift+Down", "types 1 47* 1* 47;"),
        ("key Ctrl+X", "types 1 47*;"),
        ("key Ctrl+V", "types 1 47 47* 1*;"),
        ("key Ctrl+A", "types 1* 47* 47* 1*;"),
        ("key Alt+Down", "types 1* 47* 47* 1*;"),
    ],
    # A Text message (3), a Wait (1) and Mission objectives (4).
    "briefkeys": [
        ("click 543,166", None), ("type Text message", None), ("key Enter", "actions: 3"),
        ("click 450,194", None), ("type Wait", None), ("key Enter", "actions: 3 1"),
        ("click 450,240", None), ("type Mission objectives", None), ("key Enter", "actions: 3 1 4"),
        ("drag 600,266-600,118", "actions: 4 3 1"),
        ("lostdrag 600,266-600,118", "actions: 4 3 1"),
        ("click 640,152", None), ("click 640,222:Shift", None),
        ("key Alt+Down", "actions: 1 4 3"), ("key Ctrl+Z", "actions: 4 3 1"),
        ("key Down", None), ("key Shift+Up", None), ("key Ctrl+D", None), ("key Ctrl+Z", "actions: 4 3 1"),
        ("key Ctrl+A", None), ("key Ctrl+X", "briefings"), ("key Ctrl+V", "actions: 4 3 1"),
    ],
    # The script Terran attack waves: Start town (7), Build (0.6), If (1.106: Then Train, Else Wait) ...
    "aikeys": [
        ("click 900,262", "order=7.0,0.6*,1.106("),
        ("drag 900,265-900,200", "order=0.6*,7.0,1.106("),
        ("lostdrag 900,265-900,200", "order=0.6,7.0*,1.106("),
        ("click 900,216", "order=0.6*,7.0,1.106("),
        ("click 900,265:Shift", "order=0.6*,7.0*,1.106("),
        ("drag 900,216-900,376", "order=1.106(0.6*,7.0*,0."),
        ("key Ctrl+Z", "order=0.6,7.0,1.106("),
        ("click 900,216", "order=0.6*,7.0,1.106("),
        ("key Shift+Down", "order=0.6*,7.0*,1.106("),
        ("key Ctrl+D", "order=0.6,7.0,0.6*,7.0*,1.106("),
        ("key Ctrl+X", "order=0.6,7.0,1.106*("),
        ("key Ctrl+V", "),0.6*,7.0*,4.0("),
        ("key Alt+Up", "order=0.6,7.0,0.6*,7.0*,1.106("),
        ("key Del", "order=0.6,7.0,1.106*("),
    ],
    "aifind": [
        ("key Ctrl+F", None),
        ("type defend", None),
        ("key Enter", ",8.0*,"),
        ("key Ctrl+F", None),
        ("type train", None),
        ("key Enter", "(0.76*)"),
        ("key Ctrl+F", None),
        ("type wait", None),
        ("key Esc", "(0.76*)"),
    ],
}
for _name, _steps in BLOCK_STEPS.items():
    SCRIPTS[_name] = "wait 300\n" + "".join(line + ("\nwait 500\n" if line == "key Ctrl+Z" else "\nwait 100\n") for line, _ in _steps)  # (an Undo loads the page again)
SCRIPTS["protectterrain"] = """mode terrain
key V
drag 540,630-640,700
rclick 590,665:8
click pal=Solar Array
key B
drag 470,600-710,740
drag 710,600-470,740
drag 590,580-590,760
key F
click 590,665
click 470,600
rect
click tile16
key B
click 590,665
click 720,730
"""
# The Start page's search box at 1600x1000: a click in it, and on its icon.
SCRIPTS["modsheet"] = """wait 1500
wait 500
click 413,1073:Pick0
wait 100
key Enter
wait 2500
wait 2500
wait 1000
"""
SCRIPTS["modunitart"] = """wait 1500
wait 500
drop {sheetpng}
wait 2500
key Enter
wait 2500
wait 2500
wait 2500
wait 1000
"""
SCRIPTS["modunitnew"] = """wait 1500
click 742,401
wait 500
type Rocket Trooper
key Enter
wait 2500
"""
SCRIPTS["modunitartnew"] = """wait 1500
click 742,401
wait 500
type Rocket Trooper
key Tab
type {sheetpng}
key Enter
wait 2500
key Enter
wait 2500
wait 2500
wait 1000
"""
SCRIPTS["modunitartundo"] = SCRIPTS["modunitart"] + """command edit.undo
wait 500
"""
SCRIPTS["modsheetdrop"] = """wait 1500
wait 500
drop {sheetpng}
wait 2500
wait 2500
click 40,130
key Right
wheel 760,60,0,1
key Esc
wait 300
"""
SCRIPTS["modsheetundo"] = SCRIPTS["modsheet"] + """command edit.undo
wait 500
"""
SCRIPTS["startsearchclick"] = """click 1200,223
type bottle
key Space
type neck
key End
wait 1500
wait 1500
"""
# Shift+Tab leaves the page from the box, also with no banner; Tab goes to the cards, also from a recent map.
SCRIPTS["startsearchtab"] = """key Down
click 1200,223
key Tab
click 1200,223
key Shift+Tab
"""
SCRIPTS["startsearchicon"] = """click 1312,227
type bottleneck
key End
"""
# The same with Options > Paint to protected terrain (Ctrl+J, E): the brush goes up to the protected tiles, which stay.
SCRIPTS["protectupto"] = SCRIPTS["protectterrain"].replace("key B\ndrag", "key Ctrl+J\nkey E\nkey B\ndrag", 1)
# Undo and redo of Protect terrain are one step each: Ctrl+Z unprotects the tiles, Ctrl+Y protects them again, and
# the undo step's name says so.
SCRIPTS["protectundo"] = """mode terrain
key V
drag 540,630-640,700
rclick 590,665:8
key Ctrl+Z
key Ctrl+Y
"""
# Edit > Select all (Ctrl+A) in Terrain mode selects every tile of the map: its menu's Unprotect terrain (item
# 9) then unprotects every protected tile.
SCRIPTS["protectselectall"] = """mode terrain
key V
drag 540,630-640,700
rclick 590,665:8
key Ctrl+A
rclick 900,300:9
"""
# View > Panels > Timeline (VIEW-90 to VIEW-95): a new map, Keep history turned on in the strip, 13 strokes of terrain and 4 units;
# then two snapshots get a name from the strip's menu: "Corners" (entry 7) and "Terrain done" (entry 13). The strip's
# track goes from x 206 to 1010 (17 entries). --check timeline: the state that shows, and what the map view has of it.
SCRIPTS["timelinenew"] = """command view.timeline
click 124,928
"""
SCRIPTS["timelineempty"] = "click 1555,965\n"
SCRIPTS["timelinebutton"] = "click 1555,965\nclick 124,928\n"
SCRIPTS["timeline"] = """command view.timeline
click 124,928
key Ctrl+H
mode terrain
key B
click 295,487
click 295,487
click pal=Water
drag 480,700-700,850
drag 700,850-930,870
drag 560,840-470,780
click pal=High Dirt
drag 460,140-620,200
drag 480,220-560,320
drag 1190,140-1050,200
drag 1190,230-1110,320
click pal=Grass
drag 700,300-950,400
drag 760,420-900,560
click pal=Asphalt
drag 1010,600-1150,800
drag 1080,800-1190,700
click pal=Rocky Ground
drag 600,430-560,620
click pal=High Dirt
drag 800,660-930,710
mode units
click pal=Marine
click 520,180
click 540,190
click 560,180
click pal=Siege Tank (Tank Mode)
click 1120,180
key Esc
key Esc
rclick 521,928:0
type Corners
key Enter
rclick 815,928:0
type Terrain done
key Enter
key End
"""
# The names: one changes, the other goes.
SCRIPTS["timelineforget"] = SCRIPTS["timeline"] + "workspace props\nclick 680,328\nworkspace map\nwait 50\n"
SCRIPTS["timelinefromprops"] = SCRIPTS["timeline"] + "click 1577,928\nworkspace props\nwait 50\nclick 952,498\nwait 50\n"
SCRIPTS["timelinelistprops"] = SCRIPTS["timeline"] + "workspace props\nwait 50\nclick 842,498\nkey Down\nkey Down\nkey Enter\nkey Enter\nwait 50\n"
SCRIPTS["timelineclear"] = SCRIPTS["timeline"] + "workspace props\nwait 50\nclick 1064,498\nworkspace map\nwait 50\n"
SCRIPTS["timelinenames"] = SCRIPTS["timeline"] + """rclick 521,928:0
key Ctrl+A
type Four corners
key Enter
rclick 815,928:1
key End
"""
# The size of the map changes after the edits (Properties > Crop or extend): an earlier state has the size of then. And
# a save while it shows saves the map of now.
SCRIPTS["timelinesize"] = SCRIPTS["timeline"] + """workspace props
click 945,224
drag 499,498-700,480
key Enter
workspace map
click 466,928
roundtrip {out}/timelinesize.scx
"""
SCRIPTS["timelinefollowsize"] = SCRIPTS["timelinesize"].replace("timelinesize.scx", "timelinefollowsize.scx") + "click 1548,928:Pick0\nkey Home\nkey Space\n" + "wait 250\n" * 30
# A hidden location (OBJ-114) that an earlier state does not have stays hidden.
SCRIPTS["timelinehidden"] = SCRIPTS["timeline"] + """mode locations
drag 500,300-900,700
rclick 600,400:11
click 442,928
key End
"""
# The Locations list has the locations of now: its menu only says that a restore is needed.
SCRIPTS["timelinelocmenu"] = SCRIPTS["timeline"] + """mode locations
drag 500,300-900,700
click 466,928
rclick 200,495
"""
# Immersive mode: the strokes come tile by tile.
SCRIPTS["timelineimmersive"] = SCRIPTS["timeline"] + "command craftmode\nclick 122,928\n" + "wait 50\n" * 20
# The strip's own Immersive mode: on with the program's off, and off with the program's on.
SCRIPTS["timelineimmersiveown"] = SCRIPTS["timeline"] + "click 1548,928:Pick1\nclick 122,928\n" + "wait 50\n" * 20
SCRIPTS["timelineimmersiveoff"] = SCRIPTS["timeline"] + "command craftmode\nclick 1548,928:Pick1\nclick 122,928\nwait 1300\n"
SCRIPTS["timelineplainedges"] = SCRIPTS["timeline"] + "command craftmode\nclick 1548,928:Pick2\nclick 122,928\n" + "wait 50\n" * 20
SCRIPTS["timelinevideo"] = SCRIPTS["timeline"] + "command craftmode\nclick 442,928\nclick 1548,928:Pick4\n"
# With an earlier state: the brush and the keys of the edits do nothing.
SCRIPTS["timelineheld"] = SCRIPTS["timeline"] + """mode terrain
key B
click 442,928
drag 700,500-900,600
key Del
key Ctrl+Z
"""
# With Immersive mode on, the entry of another tileset comes at once: the tiles of before are not of that tileset.
SCRIPTS["timelinetileset"] = SCRIPTS["timeline"] + """workspace props
click 1012,192
key Down
key Down
key Enter
workspace map
command craftmode
click 963,928
key Space
wait 100
"""
# Another tab in the middle of a drag on the track: the strip lets go of the mouse, so the next click is the Doodads button's.
SCRIPTS["timelinetab"] = SCRIPTS["timeline"] + """command file.newClassic
wait 50
click 1444,922
key Ctrl+Shift+Tab
wait 50
drag 1010,928-442,928:Hold
wait 50
key Ctrl+Tab
wait 50
click 742,78
"""
# With an earlier state, the Layers panel makes no layer. The strip is gray while the Decorate options have their doodads
# on the map (an entry of their own until they go).
SCRIPTS["timelinelayers"] = SCRIPTS["timeline"] + """click 442,928
click 313,397
click 88,468
"""
SCRIPTS["timelinedecorate"] = SCRIPTS["timeline"] + """command edit.decorate.options
wait 0
wait 0
click 442,928
wait 50
"""
TIMELINE = ["--newpage", "classic", "--click", "1444,922", "--check", "timeline", "--check", "maphistory", "--script"]
CASES += [(name, TIMELINE + args, "data") for name, args in (
    # A map with no history: View > Panels > Timeline and Timeline in the Log's bar show the strip with Keep history, which
    # begins one. A second click hides the strip, and the history stays.
    ("map-timeline-new", ["{script:timelinenew}"]),
    ("map-timeline-button", ["{script:timelinebutton}"]),
    ("map-timeline-button-hide", ["{script:timelinebutton}", "--click", "1555,965"]),
    ("map-timeline-empty", ["{script:timelineempty}"]),
    # Map properties > History: Keep history off (a question first), and Clear history: it goes on, with no entries.
    ("map-timeline-forget", ["{script:timelineforget}", "--box", "0"]),
    ("map-timeline-clear", ["{script:timelineclear}", "--box", "0"]),
    # Map properties > History > Show timeline: the Map workspace with the strip that was hidden; Map history: its window.
    ("map-timeline-from-props", ["{script:timelinefromprops}"]),
    ("map-timeline-list-from-props", ["{script:timelinelistprops}"]),
    ("map-timeline", ["{script:timeline}"]),
    ("map-timeline-past", ["{script:timeline}", "--click", "442,928"]),
    ("map-timeline-drag", ["{script:timeline}", "--drag", "1010,928-281,935-618,930"]),
    # The wheel over the strip: one entry for each notch.
    ("map-timeline-wheel", ["{script:timeline}", "--wheel", "602,928,0,-1", "--wheel", "602,928,0,-1"]),
    # The first way back over a long history (417 entries): some frames, with the map of a place on the way in each.
    ("map-timeline-way", ["{script:timeline}", "--check", "timelineway"]),
    # Home, Right twice, Left; End shows the map of now, and Esc does.
    ("map-timeline-keys", ["{script:timeline}", "--click", "442,928", "--key", "Home", "--key", "Right", "--key", "Right", "--key", "Left"]),
    ("map-timeline-esc", ["{script:timeline}", "--click", "442,928", "--key", "Esc"]),
    # Play, from the start: 0.5 seconds there, then 0.25 seconds for each entry. Space pauses. At the end the map of now
    # shows. At speed 8 (its menu) an entry has 31 ms.
    ("map-timeline-play", ["{script:timeline}", "--click", "122,928", "--wait", "1300"]),
    # Go to start: paused, the state of the start; while it plays, the playback pauses there.
    ("map-timeline-start", ["{script:timeline}", "--click", "442,928", "--click", "88,928"]),
    ("map-timeline-start-play", ["{script:timeline}", "--click", "122,928", "--wait", "1300", "--click", "88,928", "--wait", "800"]),
    ("map-timeline-pause", ["{script:timeline}", "--click", "122,928", "--wait", "1300", "--key", "Space", "--wait", "1000"]),
    ("map-timeline-end", ["{script:timeline}", "--click", "122,928", "--wait", "2500", "--wait", "2500", "--wait", "100"]),
    # The playback is at the newest entry: there is nothing to restore, so its button's place is the strip's.
    ("map-timeline-last", ["{script:timeline}", "--click", "122,928", "--wait", "2500", "--wait", "2100", "--click", "1512,928"]),
    ("map-timeline-speed", ["{script:timeline}", "--click", "164,928:Pick4", "--click", "122,928", "--wait", "800"]),
    ("map-timeline-immersive", ["{script:timelineimmersive}"]),
    ("map-timeline-immersive-own", ["{script:timelineimmersiveown}"]),
    ("map-timeline-immersive-off", ["{script:timelineimmersiveoff}"]),
    # The menu at the right: Follow edits, then the view goes to the changes; a wheel zoom stops it. Export video.
    ("map-timeline-follow", ["{script:timeline}", "--click", "1548,928:Pick0", "--click", "122,928", *["--wait", "100"] * 13]),
    ("map-timeline-follow-left", ["{script:timeline}", "--click", "1548,928:Pick0", "--click", "122,928", *["--wait", "100"] * 5, "--wheel", "800,500,0,1",
                                  *["--wait", "100"] * 3]),
    # A resize in the history does not stop it.
    ("map-timeline-follow-size", ["{script:timelinefollowsize}"]),
    ("map-timeline-plain-edges", ["{script:timelineplainedges}"]),
    ("map-timeline-video", ["{script:timelinevideo}", "--pick", "{out}/map-timeline-video-file.mp4"]),
    ("map-timeline-tileset", ["{script:timelinetileset}"]),
    ("map-timeline-menu", ["{script:timeline}", "--rclick", "570,928"]),
    ("map-timeline-map-menu", ["{script:timeline}", "--click", "442,928", "--rclick", "800,500"]),
    ("map-timeline-name", ["{script:timelinenames}"]),
    # Restore asks: Enter restores, Esc leaves the earlier state on show, Save as new map opens it in a tab of its own.
    ("map-timeline-restore", ["{script:timeline}", "--click", "618,928", "--click", "1512,928", "--key", "Enter"]),
    ("map-timeline-restore-cancel", ["{script:timeline}", "--click", "618,928", "--click", "1512,928", "--key", "Esc"]),
    ("map-timeline-restore-new", ["{script:timeline}", "--click", "618,928", "--click", "1316,928", "--pick", "{out}/map-timeline-restore-new-file.scx"]),
    ("map-timeline-restore-undo", ["{script:timeline}", "--click", "618,928", "--click", "1512,928", "--key", "Enter", "--key", "Ctrl+Z"]),
    ("map-timeline-held", ["{script:timelineheld}"]),
    ("map-timeline-gray", ["{script:timeline}", "--click", "442,928", "--check", "menus"]),
    ("map-timeline-layers", ["{script:timelinelayers}", "--settings", "{layersinfosettings}"]),
    ("map-timeline-decorate", ["{script:timelinedecorate}"]),
    ("map-timeline-tab", ["{script:timelinetab}"]),
    ("map-timeline-size", ["{script:timelinesize}"]),
    ("map-timeline-location-menu", ["{script:timelinelocmenu}"]),
    ("map-timeline-hidden-location", ["{script:timelinehidden}", "--check", "hiddenlocs"]),
    # Map only (F11) has the strip while an earlier state shows; Close takes the strip away.
    ("map-timeline-maponly", ["{script:timeline}", "--click", "122,928", "--wait", "1300", "--key", "F11"]),
    ("map-timeline-close", ["{script:timeline}", "--click", "442,928", "--click", "1578,928"]),
)]
CASES += [("map-protect-selectall", ["--script", "{script:protectselectall}", "--check", "protect"], "map")]
CASES += [("map-protect-terrain", ["--script", "{script:protectterrain}", "--check", "protect", "--mode", "terrain", "--key", "V",
                                   "--drag", "540,630-640,700", "--rclick", "590,665"], "map"),
          ("map-protect-upto", ["--script", "{script:protectupto}", "--check", "protect"], "map"),
          ("map-protect-undo", ["--script", "{script:protectundo}", "--check", "protect"], "map")]
# Ctrl+Alt+T: in Units mode nothing; in Terrain mode Rectangle, Custom and Isometric in turn.
# Terrain > Isometric, Select: a drag selects, Shift+drag adds tiles, Ctrl+drag takes tiles out (GitHub #188); Ctrl does
# not pick the terrain under the mouse while Select is on.
CASES += [("map-isom-select-combine", ["--mode", "terrain", "--key", "V", "--drag", "520,640-600,700", "--drag", "700,640-780,700:Shift",
                                       "--drag", "520,640-560,700:Ctrl"], "map")]
CASES += [("map-terrain-kind-key", ["--mode", "units", "--key", "Ctrl+Alt+T", "--key", "T"] + ["--key", "Ctrl+Alt+T"] * 3, "map")]
# Terrain's shape tools (core/terrain_shapes.inc) with Solar Array (the palette: pal=Solar Array) on open ground: Line (I), a
# drag from the start to the end; Contour (O), a drag round a shape; Polygon (P), clicks and a double click. The
# previews (the button held: Hold; Polygon: the mouse at the next point) show the terrain over the map, which does not
# change until the release or the double click (--wait: a slow preview is made again after a time); then the map has it,
# one undo step. Esc stops a polygon with no change. Tile: the Line with a tile of the Tiles list.
SHAPE_LINE = "480,610-700,740"
SHAPE_CONTOUR = "500,610-660,620-690,700-600,760-500,720-500,630"
SHAPE_POLY = ["--click", "500,610", "--click", "680,630", "--click", "660,750"]
CASES += [("map-shape-line-preview", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "I", "--drag", SHAPE_LINE + ":Hold", "--wait", "200"], "map"),
          ("map-shape-line", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "I", "--drag", SHAPE_LINE], "map"),
          ("map-shape-line-undo", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "I", "--drag", SHAPE_LINE, "--key", "Ctrl+Z"], "map"),
          ("map-shape-contour-preview", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "O", "--drag", SHAPE_CONTOUR + ":Hold", "--wait", "200"], "map"),
          ("map-shape-contour", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "O", "--drag", SHAPE_CONTOUR], "map"),
          ("map-shape-polygon-preview", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "P"] + SHAPE_POLY + ["--move", "510,730"], "map"),
          ("map-shape-polygon", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "P"] + SHAPE_POLY + ["--click", "510,730:Double"], "map"),
          ("map-shape-polygon-esc", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "P"] + SHAPE_POLY + ["--move", "510,730", "--key", "Esc"], "map"),
          ("map-shape-tile-line", ["--rect", "--click", "tile16", "--key", "I", "--drag", SHAPE_LINE], "map"),
          # A Line click paints the brush at the point; a polygon under way goes when the mode changes (U, then T).
          ("map-shape-line-click", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "I", "--click", "560,690"], "map"),
          ("map-shape-polygon-mode", ["--mode", "terrain", "--click", "pal=Solar Array", "--key", "P"] + SHAPE_POLY[:4] +
           ["--key", "U", "--key", "T", "--click", "660,750"], "map")]
# Release pictures (tools/shots): Fill with three terrains (Ctrl+click adds; Mix), the red ground where a picked mineral
# field may not go, and the window in French, Portuguese (Brazil) and German.
CASES += [("map-fill-mix", ["--mode", "terrain", "--click", "pal=Rusty Pit", "--click", "pal=Low Platform:Ctrl", "--click", "pal=Solar Array:Ctrl", "--key", "F",
                            "--click", "455,520", "--move", "1500,900"], "map"),
          ("map-units-nogo", ["--mode", "units", "--wheel", "1199,595,0,5", "--key", "Q", "--type", "mineral field", "--key", "Enter", "--move", "1000,560"], "map"),
          ("map-french", ["--mode", "terrain", "--lang", "fr"], "map"),
          ("map-portuguese", ["--mode", "terrain", "--lang", "pt"], "map"),
          ("map-german", ["--mode", "terrain", "--lang", "de"], "map")]
# View > Display: a pathing or terrain flags view turns off when its item is chosen again (Ctrl+K, P twice; W twice);
# Turn off all overlays (Ctrl+K, O) hides the pathing, the town areas and the ranges that are on.
CASES += [("map-overlay-toggles", ["--key", "Ctrl+K", "--key", "P", "--key", "Ctrl+K", "--key", "P", "--key", "Ctrl+K", "--key", "W", "--key", "Ctrl+K", "--key", "W", "--key", "Ctrl+K", "--key", "A",
                                   "--key", "Ctrl+K", "--key", "T", "--key", "Ctrl+K", "--key", "R", "--key", "Ctrl+K", "--key", "O", "--check", "menus"], "map"),
          # The Display options card: each row has the name of its command.
          ("map-overlay-names", ["--size", "1600x1000", "--command", "view.overlays.window", "--check", "overlaynames"], "map")]
# The map's loading view (--loading: as the open of the map left it): the file, the bar and each step with its time.
# Find command (Ctrl+P): "connected areas" and Enter turn on View > Display > Pathing > Connected areas; the
# list of "walk" with Walkable ground on (its check box on, the picture).
CASES += [("map-find-command", ["--key", "Ctrl+P", "--type", "connected areas", "--key", "Enter", "--check", "menus"], "map"),
          ("map-loading-view", ["--loading"], "map"),
          # A flags cell (Special ability flags of the Marine) takes a decimal number: 16 is 0x00000010 (and 0x10 is hex).
          ("data-flags-decimal", ["--size", "1400x900", "--untitled", "--workspace", "data", "--data", "units:0", "--key", "Ctrl+E",
                                  "--click", "925,154", "--type", "special ability", "--click", "685,241", "--type", "16", "--key", "Enter",
                                  "--key", "Up", "--check", "datatable"], "data"),
          # The data table's Columns…: the Combat heading (Up from its first column) hides all its columns, then shows them.
          ("data-columns-group", ["--size", "1400x900", "--untitled", "--workspace", "data", "--data", "units:0", "--key", "Ctrl+E", "--click", "1155,154", "--type", "combat",
                                  "--key", "Up", "--key", "Space", "--key", "Space", "--key", "Esc"], "data"),
          ("map-find-command-list", ["--size", "1400x900", "--key", "Ctrl+K", "--key", "W", "--key", "Ctrl+P", "--type", "walk"], "map")]
# The pictures of release 0.8 (tools/shots/0.8.json): the Data table, its cells selected (the bar under it sums them),
# Map data's Table view (its icon), and Classic triggers with a comment, a condition and actions.
CASES += [("data-table", ["--size", "1400x900", "--untitled", "--workspace", "data", "--data", "units:0", "--key", "Ctrl+E"], "data"),
          ("data-table-select", ["--size", "1400x900", "--untitled", "--workspace", "data", "--data", "units:0", "--key", "Ctrl+E",
                                 "--click", "700,241", "--click", "960,319:Shift"], "data"),
          ("map-mapdata-table", ["--size", "1400x900", "--workspace", "classic", "--click", "1370,114"], "map"),
          ("map-classictrig-shot", ["--size", "1600x900", "--workspace", "classictriggers", "--click", "440,188", "--type", "Reinforcements",
                                    "--key", "Ctrl+Enter", "--classictrig", "1:1:0",
                                    "--key", "Q", "--type", "bring", "--key", "Enter", "--key", "Esc", "--key", "Q", "--type", "create units", "--key", "Enter", "--key", "Esc",
                                    "--key", "Q", "--type", "display text", "--key", "Enter", "--key", "Esc"], "map")]


def ui_lines(output):
    """The input lines and the ui line after each: [(input, {name: value})] (the last value of a name that comes twice)."""
    out, last = [], None
    for line in output.splitlines():
        m = STATE_LINE.match(line)
        if m:
            last = m.group(1) + " " + m.group(2)
            out.append((last, {}))
        elif line.startswith("  ui: ") and out and out[-1][0] == last:
            out[-1] = (last, dict(kv.split("=", 1) for kv in line[6:].split() if "=" in kv))
    return out


def expect_ui(count, rules):
    """A check: `count` inputs with a ui line, and each rule (what, function of the [(input, ui)] list) holds."""
    def check(output):
        u = ui_lines(output)
        if len(u) != count or any(not d for _, d in u):
            return f"{len(u)} inputs ({sum(1 for _, d in u if d)} with a ui line), not {count}"
        for what, ok in rules:
            try:
                good = ok(u)
            except (KeyError, ValueError, IndexError):
                good = False
            if not good:
                return f"{what}: {u}"
        return None
    return check


RESIZE_DIALOG = re.compile(r"^resize: dialog (\d+) x (\d+), offset (-?\d+),(-?\d+); preview (\d+) x (\d+)\r?$", re.M)


def resize_values(output):
    """Crop or extend's values after each input: [(input, (w, h, x, y), preview size)] from the ui lines' resize=..."""
    out = []
    for what, ui in ui_lines(output):
        m = re.match(r"(\d+)x(\d+)@(-?\d+),(-?\d+)$", ui.get("resize", ""))
        if m:
            out.append((what, tuple(int(v) for v in m.groups()), ui.get("preview")))
    return out


def resize_shift_ok(x, y):
    """The offset is one that the resize uses (Editor::resizeShift): x even, x / 2 + y even."""
    return x % 2 == 0 and (x // 2 + y) % 2 == 0


def check_resize_dialog(output):
    """None when the dialog shows the map's size (128 x 128, no offset) and the preview of it."""
    m = RESIZE_DIALOG.search(output)
    if not m:
        return "no resize line (or a WRONG one)"
    if m.groups() != ("128", "128", "0", "0", "128", "128"):
        return f"the dialog shows {m.group(0)}"
    return None


def check_resize_drag(output):
    """None when the handle's drag gave 192 x 128 at offset 0,0, the move kept the size and gave an offset that the
    resize uses (up and to the left: the content moves right and down), and the last preview is of the last values."""
    v = resize_values(output)
    if len(v) != 2:
        return f"{len(v)} inputs with Crop or extend's values, not 2: {v}"
    if v[0][1] != (192, 128, 0, 0) or v[0][2] != "192x128":
        return f"after the handle's drag: {v[0]}"
    w, h, x, y = v[1][1]
    if (w, h) != (192, 128) or x <= 0 or y <= 0 or not resize_shift_ok(x, y):
        return f"after the move: {v[1]}"
    m = RESIZE_DIALOG.search(output)
    if not m or tuple(int(g) for g in m.groups()) != (w, h, x, y, w, h):
        return "the last preview is not of the last values"
    return None


def check_resize_keys(output):
    """None when Right, Right, Down moved the rectangle by 2 tiles each (the offsets that the resize uses), -32 typed in X
    gave X -32, and Tab went from the picture through the fields to the buttons."""
    v = [vals for _, vals, _ in resize_values(output)]
    if len(v) != 13:
        return f"{len(v)} inputs with Crop or extend's values, not 13"
    want = [(0, 0), (-2, -1), (-4, 0), (-4, -2)]
    if [(x, y) for _, _, x, y in v[:4]] != want:
        return f"the arrow keys gave {[(x, y) for _, _, x, y in v[:4]]}, not {want}"
    if (v[8][2], v[8][3]) != (-32, -2):
        return f"after -32 typed: {v[8]}"
    focus = re.findall(r"^  focus: (\w+(?: field)?) at", output, re.M)
    want_focus = ["view", "view", "view", "view", "dropdown", "dropdown", "text field", "text field", "text field", "text field",
                  "dropdown", "dropdown", "button"]
    if focus != want_focus:
        return f"the focus went {focus}"
    return None


def check_resize_apply(output):
    """None when the change made the map 192 x 128, the preview at OK is the map's minimap after it (the map is the
    preview's copy), and the units that stay are the units from before moved by the offset."""
    if not re.search(r"^resize: map 192 x 128 \(was 128 x 128\), preview 192 x 128; the preview is the minimap after the change: yes; "
                     r"the map is the preview's copy: yes", output, re.M):
        return "the map or its picture is not the preview's"
    m = re.search(r"^resize: units (\d+) before, (\d+) after, (\d+) expected, moved by (-?\d+),(-?\d+) px: yes", output, re.M)
    if not m:
        return "the units are not the units from before moved by the offset"
    if int(m.group(2)) >= int(m.group(1)) or m.group(4) == "0":
        return f"no unit went, or no offset: {m.group(0)}"
    return None


def check_resize_undo(output):
    """None when Enter made the map 192 x 128 and one Ctrl+Z made it 128 x 128 again."""
    sizes = {what: ui.get("size") for what, ui in ui_lines(output)}
    if sizes.get("click 945,224") != "192x128" and sizes.get("key Enter") != "192x128":
        return f"after Change size: {sizes.get('key Enter')}"
    if sizes.get("key Ctrl+Z") != "128x128":
        return f"after Ctrl+Z: {sizes.get('key Ctrl+Z')}"
    return None


def check_isom_select_combine(output):
    """None when Isometric's Select added tiles with Shift+drag and took some out with Ctrl+drag, and Ctrl picked no terrain."""
    def count(prefix):
        m = re.search(r"^" + re.escape(prefix) + r".*Selected (\d+) tiles", output, re.M)
        return int(m.group(1)) if m else -1
    added, removed = count("drag 700,640-780,700:Shift: "), count("drag 520,640-560,700:Ctrl: ")
    if "selected with Ctrl+click" in output:
        return "Ctrl+drag picked the terrain under the mouse"
    if added <= 0:
        return "Shift+drag added no tiles"
    if not 0 < removed < added:
        return f"Ctrl+drag left {removed} of {added} tiles"
    return None


def shape_check(tool, preview, inputs, first=1, undo=False, cancel=False, message=None):
    """A check of a shape case: `inputs` inputs, the shape tool picked by input `first`. A preview: the last state has the
    shape under way with tiles, and the map as it was. Else the map changed (and `message` is in the output), with no
    shape left; with `undo`, Undo then took the change back; with `cancel`, Esc stopped the shape with no change."""
    def check(output):
        def shape(st):
            return st.get("shape", "").split("/")
        rules = [("the key did not pick the tool", lambda s: s[first]["tool"] == str({"line": 5, "contour": 6, "polygon": 7}[tool]))]
        if preview:
            rules += [("no shape under way with tiles", lambda s: shape(s[-1])[0] == tool and int(shape(s[-1])[2]) > 0),
                      ("the map changed before the end", lambda s: s[-1]["terrain"] == s[first]["terrain"])]
        elif cancel:
            rules += [("the shape had no tiles before Esc", lambda s: int(shape(s[-2])[2]) > 0),
                      ("Esc left the shape or changed the map", lambda s: shape(s[-1])[0] == "none" and s[-1]["terrain"] == s[first]["terrain"]),
                      ("Esc did not say it stopped", lambda s: "Stopped the " + tool in output)]
        else:
            end = -2 if undo else -1
            rules += [("the shape did not change the map", lambda s: s[end]["terrain"] != s[first]["terrain"]),
                      ("a shape is left after the end", lambda s: shape(s[end])[0] == "none")]
            if message:
                rules.append((f"no \"{message}\" message", lambda s: message in output))
            if undo:
                rules.append(("one Undo did not take the shape back", lambda s: s[-1]["terrain"] == s[first]["terrain"]))
        return expect(output, inputs, rules)
    return check


def check_terrain_kind_key(output):
    """None when Ctrl+Alt+T did nothing in Units mode, then went to Rectangle, Tile and Custom in Terrain mode."""
    s = states(output)
    if len(s) != 5 or " mode=Units " not in s[0][1] or any(" mode=Terrain " not in st for _, st in s[1:]):
        return f"not Units, then 4 inputs in Terrain mode: {[st[:60] for _, st in s]}"
    got = [l.split(": ", 2)[-1][:9] for l in output.splitlines() if l.startswith("key Ctrl+Alt+T: ")][1:]
    return None if got == ["Rectangle", "Tile: the", "Custom: t"] else f"the status lines: {got}"


def check_overlay_toggles(output):
    """None when the second Ctrl+K, P and W hid the pathing and the terrain flags, and Turn off all overlays left none on."""
    status = [l.split(": ", 2)[-1] for l in output.splitlines() if re.match(r"key [PWO]: ", l)]
    if len(status) != 5:
        return f"{len(status)} status lines of P, W and O: {status}"
    if not status[1].startswith("Hid the pathing") or not status[3].startswith("Hid the terrain flags"):
        return f"the second P and W did not hide their overlay: {status[1][:40]!r}, {status[3][:40]!r}"
    on = [l for l in output.splitlines() if l.startswith("menubar: View > Display") and l.endswith("(checked)")]
    if not status[4].startswith("Turned off all overlays") or on:
        return f"Turn off all overlays: {status[4][:40]!r}, still on: {on}"
    return None


def check_find_command(output):
    """None when Enter on the found Connected areas turned that pathing view on (its menu item is checked)."""
    return None if "View > Display > Pathing > Connected areas [Ctrl+K, A] (checked)" in output else "Connected areas is not on"


def check_flags_decimal(output):
    """None when 16 typed into a flags cell made it 0x00000010."""
    m = re.search(r"selection text:\r?\n(\S+)", output)
    return None if m and m.group(1) == "0x00000010" else f"the cell: {m.group(1) if m else 'none'}"


def check_columns_group(output):
    """None when a click on the group's heading hid its columns, and a second one showed them again."""
    hid = re.search(r"^Hid the (\d+) columns of Combat", output, re.M)
    showed = re.search(r"^Showed the (\d+) columns of Combat", output, re.M)
    return None if hid and showed and hid.group(1) == showed.group(1) and int(hid.group(1)) > 1 else "the Combat heading did not hide and show its columns"


def check_loading_view(output):
    """None when the loading view lists the open's steps, from reading the scenario to the tab."""
    steps = re.findall(r"^loading: (.+?)   \d+ ms\r?$", output, re.M)
    want = ["Opening the map file\u2026", "Reading the map\u2026", "Loading the units and sprites\u2026", "Loading the terrain\u2026",
            "Showing the map\u2026"]
    return None if all(w in steps for w in want) else f"the steps: {steps}"


def check_find_command_list(output):
    """None when the list is open with the search typed."""
    return None if " quick=open " in output and 'text field at 53,19 "walk"' in output else "the list is not open with walk"


def check_building_snap(snapped):
    """None when the Command Center that was placed, then dragged, is on the tile grid (`snapped`) or off it each time."""
    def on_grid(st):
        x, y = (int(v) for v in re.search(r" lastat=(\d+),(\d+)", st).group(1, 2))
        return x % 32 == 0 and y % 32 == 16  # (its box, 128 x 96, on tile edges)

    def check(output):
        s = states(output)
        if len(s) != 6:
            return f"{len(s)} input lines, not 6"
        for i, what in ((3, "placed"), (5, "dragged")):
            if not re.search(r" lastat=\d+,\d+", s[i][1]):
                return f"no place of the {what} unit: {s[i][1]}"
            if on_grid(s[i][1]) != snapped:
                return f"the {what} Command Center is {'not ' if snapped else ''}on the tile grid: {s[i][1]}"
        if "59 units" not in output.split("click 701,651:")[1].split("\n")[0]:
            return "the Command Center was not placed"
        return None
    return check


def check_new_project_in(case, count, before):
    """A check: `count` inputs; the ui line of each input in `before` ({index: (what, function of the ui)}) holds; the last
    one is the new project in a tab of its own, made in the case's {newdir} (not in the projects folder)."""
    def check(output):
        u = ui_lines(output)
        if len(u) != count or any(not d for _, d in u):
            return f"{len(u)} inputs ({sum(1 for _, d in u if d)} with a ui line), not {count}"
        for i, (what, ok) in before.items():
            try:
                good = ok(u[i][1])
            except (KeyError, ValueError):
                good = False
            if not good:
                return f"{what}: {u[i]}"
        last = u[-1][1]
        if last.get("page") != "map" or last.get("project") != "yes":
            return f"Create did not make the project: {last}"
        if not re.search(r"Created the project \S+.* in .*" + re.escape(case) + "-", output):
            return "the project is not in the folder typed in Location"
        return None
    return check


def check_edit_elsewhere(ws, enabled, last_quick="no"):
    """A check: after Select all on the map, the inputs in workspace `ws` leave the map's units, doodads, locations and
    selection as they were, the quick picker closed, and the Edit commands in `enabled` on, the others gray."""
    names = ["cut", "copy", "paste", "dup", "del", "all", "rename", "quick"]

    def check(output):
        u = ui_lines(output)
        if len(u) < 3 or any(not d for _, d in u):
            return f"{len(u)} inputs with a ui line"
        first = u[0][1]
        if first.get("ws") != "map" or first.get("sel", "0").startswith("0,"):
            return f"Select all on the map selected nothing: {first}"
        for inp, d in u[1:]:
            if d.get("ws") != ws:
                return f"{inp}: not in {ws}: {d}"
            for k in ("units", "doodads", "locations", "sel"):
                if d.get(k) != first.get(k):
                    return f"{inp} changed the map's {k}: {first.get(k)} -> {d.get(k)}"
            want = last_quick if inp == u[-1][0] else "no"
            if d.get("quickopen") != want:
                return f"{inp}: the quick picker is {d.get('quickopen')}, not {want}, in {ws}"
            flags = dict(kv.split(":") for kv in d.get("edit", "").split(",") if ":" in kv)
            for n in names:
                if flags.get(n) != ("1" if n in enabled else "0"):
                    return f"{inp}: Edit's {n} is {'gray' if flags.get(n) == '0' else 'enabled'} in {ws}: {d.get('edit')}"
        return None
    return check


STACK_INPUT = re.compile(r"^(key|click|drag) (.*?): (\d+) units, \d+ doodads, (\d+) selected(?: \(the first at (\d+),(\d+)\))?: (.*)$")


def stack_steps(output):
    """The inputs of a stack case, in the order of their lines: input, units, selected, at (the first selected unit's
    place), message, the state line's stack fields, and the rows of a list picker that is open (None: none). (A click
    that opens the list writes its line when the list closes: after the keys in the list.)"""
    out = []
    for line in output.splitlines():
        m = STACK_INPUT.match(line)
        if m:
            out.append({"input": f"{m.group(1)} {m.group(2)}", "units": int(m.group(3)), "selected": int(m.group(4)),
                        "at": (int(m.group(5)), int(m.group(6))) if m.group(5) else None, "message": m.group(7), "rows": None})
        elif line.startswith("  state: ") and out:
            out[-1].update((k, v.strip('"')) for k, v in STATE_FIELD.findall(line) if k in ("stack", "stacksel", "stackcount"))
        elif line.startswith("  picker: ") and out:
            r = re.search(r"(\d+) rows", line)
            out[-1]["rows"] = int(r.group(1)) if r else None
    return out


def stack_placed(s):
    """None when the first inputs (the Marine picked, three clicks, Esc) made a stack of three units under the mouse."""
    if len(s) < 5:
        return f"{len(s)} inputs"
    if s[3]["units"] != s[0]["units"] + 3 or s[4].get("stack") != "3":
        return f"the three clicks did not make a stack of three: {s[0]['units']} -> {s[3]['units']} units, stack={s[4].get('stack')}"
    if s[4].get("stackcount") != "3":
        return f"the status bar does not count 3 units under the mouse: stackcount={s[4].get('stackcount')}"
    return None


def check_stack_list(output):
    """Alt+click: the list of the three units; a pick selects the second; Shift and a pick add the third."""
    s = stack_steps(output)
    if (bad := stack_placed(s)):
        return bad
    if len(s) != 11:
        return f"{len(s)} inputs, not 11"
    clicks = [d for d in s[5:] if d["input"].startswith("click")]
    keys = [d for d in s[5:] if d["input"].startswith("key")]
    if len(keys) != 4 or any(k["rows"] != 3 for k in keys):
        return "the list does not show the three units: " + ", ".join(f"{k['input']}: {k['rows']} rows" for k in keys)
    if len(clicks) != 2 or clicks[0]["selected"] != 1 or clicks[0].get("stacksel") != "2":
        return f"the pick did not select the second unit: {clicks[0] if clicks else None}"
    if clicks[1]["selected"] != 2 or clicks[1].get("stacksel") != "2,3" or "Added unit 3 of 3" not in clicks[1]["message"]:
        return f"Shift and the pick did not add the third unit: {clicks[1]}"
    return None


def check_stack_cycle(output):
    """Clicks again at the same point go through the stack (1, 2, 3, then 1 and 2); a drag moves the selected unit."""
    s = stack_steps(output)
    if (bad := stack_placed(s)):
        return bad
    if len(s) != 11:
        return f"{len(s)} inputs, not 11"
    order = [d.get("stacksel") for d in s[5:10]]
    if order != ["1", "2", "3", "1", "2"] or any(d["selected"] != 1 for d in s[5:10]):
        return f"the clicks did not go through the stack: the selected unit's place in it after each click: {order}"
    if "Selected unit 2 of 3 here" not in s[6]["message"]:
        return f"the status bar does not say which unit: {s[6]['message']}"
    d, before = s[10], s[9]
    if d["selected"] != 1 or not d["at"] or not before["at"] or d["at"] == before["at"] or d["units"] != before["units"]:
        return f"the drag did not move the selected unit: {before['at']} -> {d['at']}"
    if d.get("stack") != "1":  # (at the drag's end: the moved unit alone; the two others stay)
        return f"the drag moved more than the selected unit: {d.get('stack')} units at its new place"
    return None


def check_stack_menu(output):
    """The map's menu on a stack has "Select unit here..."; its list shows the three units; a pick selects the second."""
    if "submenu: Select unit here\u2026" not in output:
        return "the map's menu has no \"Select unit here...\""
    s = stack_steps(output)
    if (bad := stack_placed(s)):
        return bad
    if len(s) != 8:
        return f"{len(s)} inputs, not 8"
    keys = [d for d in s[5:] if d["input"].startswith("key")]
    if len(keys) != 2 or any(k["rows"] != 3 for k in keys):
        return "the list does not show the three units"
    last = s[-1]
    if not last["input"].startswith("click") or last["selected"] != 1 or last.get("stacksel") != "2":
        return f"the pick did not select the second unit: {last}"
    return None


def check_players_askosi(output):
    """In a Cosmonarchy map the race list is the game's races 0-7, then Askosi and Bloodsummon; up to the top (Zerg, whatever race the
    map gives player 1), eight steps down and Enter make player 1 Askosi (69)."""
    m = re.search(r"^players: races=([\d,]+) list=(.*)$", output, re.M)
    if not m:
        return "no players line"
    if m.group(2).strip() != "Zerg,Terran,Protoss,Independent,Neutral,User select,Random,Inactive,Askosi,Bloodsummon":
        return f"the race list is {m.group(2)}"
    if m.group(1).split(",")[0] != "69":
        return f"player 1's race is {m.group(1).split(',')[0]}, not Askosi (69)"
    if not re.search(r"^players notes: .*Player 1: a Scenario game cannot start with this race", output, re.M | re.S):
        return "no note that a Scenario game cannot start with player 1's race"
    return None


def check_import_settings(*wants):
    """None when the map's settings (--check mapsettings) have each text of wants."""
    def check(output):
        line = next((l for l in output.splitlines() if l.startswith("settings: ")), "")
        gone = [w for w in wants if w not in line]
        return f"{line or 'no settings line'}: not {gone}" if gone else None
    return check


def check_dev_features(on):
    """--check devfeatures: the menu items of mods (in every build), and the features of 1.0 (SHL-150). (Enabled: Map history and Timeline with a map open.)"""
    want = r"on; 11 mod commands in the menus, 2 enabled, .* immersive mode off, .* 3 themed looks, theme plain" if on else r"off; 11 mod commands in the menus, [02] enabled, timeline not shown, history not kept, immersive mode not there, .* 0 themed looks, theme plain"

    def check(output):
        m = re.search(r"^features of 1\.0: (.*)$", output, re.M)
        return None if m and re.match(want, m.group(1)) else f"features of 1.0: {m.group(1) if m else 'no line'}"
    return check


def check_public_mod(want):
    """A public build (--public) with a mod: it opened, and the menus have the commands of mods (SHL-150)."""
    def check(output):
        # (with a map of a mod: Mod lighting and Edit mod lighting too)
        return check_dev_features(False)(output.replace("; 13 mod commands", "; 11 mod commands")) or (None if want in output else f"no line {want!r}")
    return check


def check_iscript(part, undo=1, redo=0):
    """The IScript tab's last state: `part` in its steps, and the undo steps (SCR-76 to SCR-81)."""
    def check(output):
        lines = [line for line in output.splitlines() if line.startswith("  state: script ")]
        if not lines:
            return "no state of the IScript tab"
        want = f"; {undo} undo steps, {redo} redo steps"
        return None if part in lines[-1] and want in lines[-1] else f"not {part!r} with {want[2:]}: {lines[-1]}"
    return check


def check_map_history(entries, steps):
    """Edit > Map history (--check maphistory): so many entries, one for each undo step."""
    def check(output):
        m = re.search(r"^map history: on \[(.*)\] \d+ units, (\d+) undo steps, modified", output, re.M)
        if not m:
            return "no history on the map"
        n = len(m.group(1).split("; "))
        return None if (n, int(m.group(2))) == (entries, steps) else f"{n} entries, {m.group(2)} undo steps: {m.group(1)}"
    return check


def check_timeline(want, entries=17, names="7 Corners, 13 Terrain done", menu=()):
    """View > Panels > Timeline (--check timeline): the state that shows; so many entries in the history (the oldest first); the
    snapshots' names; the first items of the menu that a right click opened."""
    def check(output):
        m = re.search(r"^timeline: (.*?)(?:; names: (.*?))?\r?$", output, re.M)
        if not m or not re.fullmatch(want, m.group(1)):
            return f"{m.group(1) if m else 'no timeline line'}, not {want}"
        h = re.search(r"^map history: on \[(.*)\] ", output, re.M)
        n = len(h.group(1).split("; ")) if h and h.group(1) else 0
        if n != entries:
            return f"{n} entries in the history, not {entries}"
        if entries and m.group(2) is not None and m.group(2) != names:
            return f"the names are \"{m.group(2)}\", not \"{names}\""
        # (no "Help on": the timeline's help section is not in the pages yet)
        items = [x for x in re.findall(r"^menu: (.*?)\r?$", output, re.M) if not x.startswith("Help on ")]
        return None if not menu or items[-len(menu):] == list(menu) else f"the menu's items are {items}"
    return check


def check_timeline_gray(output):
    """With an earlier state: the commands that work on the map of now are gray, the history's are not."""
    lines = [l[len("menubar: "):] for l in output.splitlines() if l.startswith("menubar: ")]
    for name, gray in (("Edit > Undo", True), ("View > Panels > Unit list", True), ("Tools > Check pathing", True), ("Mode > Terrain", True),
                       ("Edit > History > Map history\u2026", False), ("View > Panels > Timeline", False)):
        line = next((l for l in lines if l == name or l.startswith((name + " [", name + " ("))), None)
        if line is None or ("(gray)" in line) != gray:
            return f"{name}: {line}"
    return None


def check_timeline_video(output):
    """Export video: an MP4 file with H.264 pictures and AAC sound (Windows; the other systems have no such menu item)."""
    if sys.platform != "win32":
        return None
    m = re.search(r'^dialog: save, title "Export video".*: (.*\.mp4)\r?$', output, re.M)
    frames = re.search(r"^timeline video: (\d+) frames", output, re.M)
    if not m or not frames:
        return "no video"
    with open(m.group(1), "rb") as f:
        data = f.read()
    if not all(k in data for k in (b"ftyp", b"moov", b"avc1", b"mp4a")) or int(frames.group(1)) < 300:
        return f"{frames.group(1)} frames, {len(data)} bytes: not a whole video"
    return "the .part file is still there" if os.path.exists(m.group(1)[:-4] + ".part.mp4") else None


def timeline_checks():
    past, now, changed = r"%s of 17, past, %s, %s units \(now 4\), %s tiles not as now, 128x128", r"%d of %d, now, paused, %d units \(now %d\), 0 tiles not as now, 128x128", r"[1-9]\d*"
    items = ["Name snapshot\u2026", "-", "Restore to this point", "Save as new map\u2026", "-", "Map history\u2026", "-", "Report feedback on Timeline\u2026"]
    here = now % (17, 17, 4, 4)
    view = lambda want: lambda output: None if re.search(rf"^timeline view: {want}\r?$", output, re.M) else \
        f"the view: {re.findall('^timeline view: .*', output, re.M)}, not {want}"
    also = lambda check, more: lambda output: check(output) or more(output)
    mode = lambda output: None if re.findall(r"^  state: .* mode=(\w+)", output, re.M)[-1:] == ["Doodads"] else "the click did not go to the Doodads button"
    said = lambda output: None if "Restore this snapshot to edit it" in output and "New layer" not in output and "menu: Rename" not in output else \
        "a new layer, a menu, or no message"
    return {
        "map-timeline-new": check_timeline(now % (0, 0, 0, 0), 0, names=""),
        "map-timeline-empty": also(lambda o: None if re.search(r"^timeline: no history\r?$", o, re.M) else "no empty strip", lambda o: None if "map history: off" in o else "the strip turned the history on"),
        "map-timeline-from-props": check_timeline(here),
        "map-timeline-list-from-props": lambda o: None if re.search(r"^map history: on \[(?:[^;\]]+; ){17}[^;\]]+\]", o, re.M) else "the window did not open, or did not restore an entry",
        "map-timeline-clear": check_timeline(now % (0, 0, 4, 4), 0, names=""),
        "map-timeline-button": check_timeline(now % (0, 0, 0, 0), 0, names=""),
        "map-timeline-button-hide": also(check_timeline("hidden", 0), lambda o: None if "map history: on []" in o else "the history went"),
        "map-timeline-forget": also(check_timeline("hidden", 0), lambda o: None if "map history: off" in o else "the history stayed"),
        "map-timeline": check_timeline(here),
        "map-timeline-past": check_timeline(past % (5, "paused", 0, changed)),
        "map-timeline-drag": check_timeline(past % (9, "paused", 0, changed)),
        "map-timeline-wheel": check_timeline(past % (15, "paused", 2, 0)),
        "map-timeline-way": lambda output: None if re.search(r"^timeline way: 289 161 33 0, playing\r?$", output, re.M) else
                            next((l for l in output.splitlines() if l.startswith("timeline way")), "no timeline way line"),
        "map-timeline-keys": check_timeline(past % (1, "paused", 0, changed)),
        "map-timeline-esc": check_timeline(here),
        "map-timeline-play": check_timeline(past % (4, "playing", 0, changed)),
        "map-timeline-start": check_timeline(past % (0, "paused", 0, changed)),
        "map-timeline-start-play": check_timeline(past % (0, "paused", 0, changed)),
        "map-timeline-pause": check_timeline(past % (4, "paused", 0, changed)),
        "map-timeline-end": check_timeline(here),
        "map-timeline-last": check_timeline(past % (17, "playing", 4, 0)),
        "map-timeline-speed": check_timeline(past % (10, "playing", 0, changed)),
        "map-timeline-immersive": also(check_timeline(past % (1, r"playing, tile [1-9]\d\d of [1-9]\d\d", 0, changed)), view(r"stays, borders yes, zoom .*")),
        "map-timeline-immersive-own": also(check_timeline(past % (1, r"playing, tile [1-9]\d\d of [1-9]\d\d", 0, changed)), view(r"stays, borders yes, zoom .*")),
        "map-timeline-immersive-off": check_timeline(past % (4, "playing", 0, changed)),
        "map-timeline-plain-edges": also(check_timeline(past % (1, r"playing, tile [1-9]\d\d of [1-9]\d\d", 0, changed)), view(r"stays, borders no, zoom .*")),
        "map-timeline-follow": also(check_timeline(past % (4, "playing", 0, changed)), view(r"follows, borders no, zoom .*")),
        "map-timeline-follow-left": also(check_timeline(past % (r"\d", "playing", 0, changed)), view(r"left, borders no, zoom .*")),
        "map-timeline-follow-size": view(r"follows, borders no, zoom .*"),
        "map-timeline-video": also(check_timeline(past % (5, "paused", 0, changed)), check_timeline_video),
        "map-timeline-tileset": check_timeline((past % (18, "playing", 4, 0)).replace("of 17", "of 18"), 18),
        "map-timeline-menu": check_timeline(past % (8, "paused", 0, changed), menu=items),
        "map-timeline-map-menu": check_timeline(past % (5, "paused", 0, changed), menu=items),
        "map-timeline-name": check_timeline(here, names="7 Four corners"),
        "map-timeline-restore": check_timeline(now % (18, 18, 0, 0), 18),
        "map-timeline-restore-undo": check_timeline(here),
        "map-timeline-restore-cancel": check_timeline(past % (9, "paused", 0, changed)),
        "map-timeline-restore-new": lambda o: None if "map history: off [] 0 units" in o else "the new map is not open",
        "map-timeline-held": check_timeline(past % (5, "paused", 0, changed)),
        "map-timeline-gray": also(check_timeline(past % (5, "paused", 0, changed)), check_timeline_gray),
        "map-timeline-layers": also(check_timeline(past % (5, "paused", 0, changed)), said),
        "map-timeline-location-menu": also(check_timeline((past % (6, "paused", 0, 4254)).replace("of 17", "of 18"), 18), said),
        "map-timeline-decorate": check_timeline(now % (18, 18, 4, 4), 18),
        "map-timeline-tab": also(check_timeline("hidden", 0), mode),
        "map-timeline-size": check_timeline((past % (6, "paused", 0, changed)).replace("of 17", "of 18"), 18),
        "map-timeline-hidden-location": lambda o: check_timeline(now % (18, 18, 4, 4), 18)(o) or (
            None if re.search(r"^hidden locations: 1 hidden, 0 of them show, 1 in the map's data", o, re.M) else "the location is not hidden"),
        "map-timeline-maponly": check_timeline(past % (4, "playing", 0, changed)),
        "map-timeline-close": check_timeline("hidden"),
    }


def check_est(want):
    """The establishing shot's page shown, the place of its text (1 Top, 6 Lower left) and each page's first line."""
    def check(output):
        m = re.search(r"^est: (.*?)\r?$", output, re.M)
        return None if m and m.group(1) == want else f"{m.group(1) if m else 'no est line'}, not {want}"
    return check


def check_est_colors(output):
    """Page 1 has the font file made for its picture, in the map; white text is white there and red text red."""
    m = re.search(r"^est fonts: est\\est_font\.pcx <04>=(\d+),(\d+),(\d+) <08>=(\d+),(\d+),(\d+)\r?$", output, re.M)
    if not m:
        return "no line of page 1's font file and its colors"
    v = [int(x) for x in m.groups()]
    return None if min(v[:3]) > 190 and v[3] > 200 and max(v[4:]) < 60 else f"the text colors are {v}"


def check_est_own_font(output):
    """The change went into the map (the text is at the top) and the page has the mapper's font as before."""
    if not re.search(r"^est: page=1/1 place=1 ", output, re.M):
        return "the text is not at the top"
    return None if re.search(r"^est fonts: est\\tfont\.pcx <04>=", output, re.M) else "the page's own font did not stay"


def check_players_classic(output):
    """A classic map's race list is the game's."""
    m = re.search(r"^players: races=[\d,]+ list=(.*)$", output, re.M)
    if not m:
        return "no players line"
    return None if m.group(1).strip() == "Zerg,Terran,Protoss,Independent,Neutral,User select,Random,Inactive" else f"the race list is {m.group(1)}"


def check_crig_quickadd(output):
    """Quick add put Set race after the selected action (row 1), the rest after it."""
    if not re.search(r"^action 1 \(CRIG\): Set race:", output, re.M):
        return "Quick add did not put Set race after the selected action"
    return None if re.search(r"^action 2 \(CRIG\): Set player name: \[Player 2\]", output, re.M) else "the rows after it moved wrong"


def check_crig_comment_condition(output):
    """The added condition is a row of the conditions, and no empty Comment stays in the actions."""
    if not re.search(r"^condition \d+ \(CRIG\): Deaths:", output, re.M):
        return "Add command did not put Deaths into the conditions"
    return "the empty Comment is still there" if re.search(r'^action \d+: Comment: \[""\]', output, re.M) else None


def check_crig_operation(output):
    """cmbw-crig-operation: a new format row, and a var row whose operation is toggle, with no value."""
    for row in (r"Format: \[name\], \[\"text\"\], \[.+\]", r"Var: \[name\], \[toggle\]"):
        if not re.search(r"^action \d+ \(CRIG\): " + row + r"\s*$", output, re.M):
            return "no row " + row
    return None


def check_crig_varname(output):
    """cmbw-crig-varname: the format row and the var row have the variable my_score, and the typed bank name is one word."""
    for row in (r"Format: \[my_score\], ", r"Var: \[my_score\], \[\+==\], \[25\]", r"Bank link var: \[my_bank\], \["):
        if not re.search(r"^action \d+ \(CRIG\): " + row, output, re.M):
            return "no row " + row
    return None


def check_crig_getter(output):
    """cmbw-crig-getter: a var row with the gas of Player 2."""
    if not re.search(r"^action \d+ \(CRIG\): Var: \[name\], \[=\], \[\[player_gas 2\]\]\s*$", output, re.M):
        return "no row Var: name = [player_gas 2]"
    return None


def check_crig_words(output):
    """Trigger 1's commands are rows; Add action's search found Set race first, Enter added it as a row, and the
    trigger's Comment of commands has it."""
    if not re.search(r"^action 0 \(CRIG\): Set player name: \[Player 1\]", output, re.M):
        return "trigger 1's first command is not a row (Set player name)"
    if not re.search(r'picker: search "set race", \d+ rows?: Set race', output):
        return "the Add action search did not find Set race first"
    if not re.search(r"^action \d+ \(CRIG\): Set race:", output, re.M):
        return "Enter did not add a Set race row"
    # (the map's trigger 1: the Comment of commands, then Set next scenario; the new row is after that action, so it
    # goes back into a Comment of its own after it, and the first Comment keeps its commands: MOD-39)
    written = dict((int(i), t) for i, t in re.findall(r"^written comment (\d+): (.*)$", output, re.M))
    first = written.get(0, "")
    # (a version of the map with no action after that Comment: the new row is the Comment's last line)
    if len(written) == 1 and re.search(r"set_player_name 1 .*/set_race 1 \w+\s*$", first):
        return None
    if "set_player_name 1" not in first or "set_race" in first:
        return f"the first Comment written is not the commands as they were: {first!r}"
    last = written.get(max(written), "") if written else ""
    if not last.startswith("set_race 1 "):
        return f"the Comment written last is not the new set_race command: {written}"
    return None


def check_layers_variations(output):
    """The variations were made, and the terrain is the same after the layers took the placed tile."""
    if output.count("Variation ") < 2 or "Placed " not in output:
        return "no variations or no placed tile"
    if "New layer" not in output:
        return "no new layer"
    hashes = re.findall(r"^  state: .* terrain=([0-9a-f]+)", output, re.M)
    if len(hashes) < 2 or hashes[-1] != hashes[-2]:
        return f"the variations are gone when the layers make the map again: {hashes[-2:]}"
    return None


def check_layers_hidden(output):
    """No new layer and no Map layers mode on a map without layers."""
    if "New layer" in output:
        return "a new layer on a map without layers, with the option off"
    modes = re.findall(r"^  state: .* mode=(\w+)", output, re.M)
    return None if modes and modes[-1] == "Terrain" else f"the mode is not Terrain: {modes[-1:]}"


def check_stack_pipette(output):
    """While the Marine is picked for placing, Alt+click on the stack of three is the pipette: no list, no new unit."""
    s = stack_steps(output)
    if len(s) != 6:
        return f"{len(s)} inputs, not 6"
    if s[3]["units"] != s[0]["units"] + 3 or s[3].get("stack") != "3":
        return f"the three clicks did not make a stack of three: {s[0]['units']} -> {s[3]['units']} units, stack={s[3].get('stack')}"
    alt, esc = s[4], s[5]
    if alt["rows"] is not None or esc["rows"] is not None:
        return "Alt+click while placing opened the list of the stack, not the pipette"
    if alt["units"] != s[3]["units"] or alt["selected"] != 0:
        return f"Alt+click while placing changed the units or the selection: {alt}"
    picked = re.search(r"^Placing ([^:]+): click to place", output, re.M)  # (the unit the palette's click picked: the stack's)
    if not picked or f"Placing {picked.group(1)}" not in alt["message"]:
        return f"the pipette did not pick the stack's unit ({picked.group(1) if picked else '?'}): {alt['message']}"
    return None


PALETTE_LINE = re.compile(r"^  palette: (docked|floating) (\w+)(.*)$")
PALETTE_INPUT = re.compile(r"^(key|click|wait|palette|rect|type|mode|command) (.*?): (\d+) units, \d+ doodads, \d+ selected")


def palette_steps(output):
    """The inputs of a floating palette case: input, message, units, the state line's palette (the pick), tool and
    tilepicked, and the palette line (of the active mode's palette): state (docked, floating, hidden: floating with no
    window), of (its palette: terrain, units, ...), size (w, h), keys (window or main), shows (list or tiles), side
    (docked: the palette is in the side bar), floating (the palettes that float)."""
    out = []
    for line in output.splitlines():
        m = PALETTE_INPUT.match(line)
        if m:
            out.append({"input": f"{m.group(1)} {m.group(2)}", "message": line.split(": ", 2)[-1], "units": int(m.group(3))})
        elif line.startswith("  state: ") and out:
            out[-1].update((k, v.strip('"')) for k, v in STATE_FIELD.findall(line) if k in ("palette", "tool", "tilepicked", "mode"))
        elif (p := PALETTE_LINE.match(line)) and out:
            rest = p.group(3)
            d = out[-1]
            d["state"] = "hidden" if "no window" in rest else p.group(1)
            d["of"] = p.group(2)
            d["floating"] = set((re.search(r"floating=([\w,]+)", rest) or [None, "none"])[1].split(",")) - {"none"}
            size = re.search(r"window (\d+)x(\d+) px", rest)
            d["size"] = (int(size.group(1)), int(size.group(2))) if size else None
            d["keys"] = (re.search(r"keys=(\w+)", rest) or [None, None])[1]
            d["shows"] = "tiles" if ", tiles;" in rest else "list" if ", list;" in rest else None
            d["side"] = ", in the side bar" in rest
    return out


def check_palette_float(output):
    """Floating: the window, a pick in it (High Platform, the brush), U and T from it, Dock, the close button, Rectangle
    mode's tiles in it and a tile picked there."""
    s = palette_steps(output)
    want = ["wait 0", "click pal=High Platform", "key U", "key T", "click 627,126", "wait 0", "palette close", "wait 0", "rect on", "click 386,412"]
    got = [d["input"] for d in s]
    if got != want:
        return f"the inputs are {got}, not {want}"
    w = s[0]
    if w.get("state") != "floating" or not w["size"] or w["size"][0] < 200 or w["size"][1] < 300 or w["shows"] != "list":
        return f"View > Panels > Floating palettes > Terrain palette did not open the palette's window with its list: {w}"
    pick = s[1]
    if pick.get("state") != "floating" or int(pick.get("palette", -1)) <= 0 or pick.get("tool") != "0" or "High Platform" not in pick["message"]:
        return f"the click in the floating palette did not pick High Platform for the brush: {pick}"
    if s[2].get("mode") != "Units" or s[2].get("state") != "docked" or not s[2]["side"] or s[2]["floating"] != {"terrain"}:
        return f"U (from the palette's window) did not go to Units mode (its palette docked) and close the window: {s[2]}"
    if s[3].get("mode") != "Terrain" or s[3].get("state") != "floating" or s[3]["keys"] != "window":
        return f"T did not go back to Terrain mode with the palette's window: {s[3]}"
    if s[4].get("state") != "docked" or not s[4]["side"]:
        return f"Dock did not put the palette back in the side bar: {s[4]}"
    if s[5].get("state") != "floating" or s[6].get("state") != "docked" or not s[6]["side"]:
        return f"the window's close button did not dock the palette: {s[5]} -> {s[6]}"
    if s[8].get("state") != "floating" or s[8]["shows"] != "tiles":
        return f"Rectangle mode does not show the Tiles list in the floating palette: {s[8]}"
    if s[9].get("tilepicked") in (None, "-1") or s[9].get("state") != "floating":
        return f"the click in the floating Tiles list picked no tile: {s[9]}"
    return None


def check_palette_keys(output):
    """A pick after typing in the window's search box: the search box loses the keyboard, F goes to the map (Fill) and
    the search keeps its text; the window on a screen of 150 % leaves the program's scale at 1."""
    s = palette_steps(output)
    want = ["wait 0", "click 400,349", "type plat", "click pal=High Platform", "key F", "palette scale 150"]
    got = [d["input"] for d in s]
    if got != want:
        return f"the inputs are {got}, not {want}"
    lines = {}
    for line in output.splitlines():
        if line.startswith("  palette: floating"):
            lines[len(lines)] = line
    search = [re.search(r'search="([^"]*)"( \(typing\))?', lines.get(i, "")) for i in range(len(s))]
    if not search[1] or not search[1].group(2):
        return f"the click did not give the keyboard to the window's search box: {lines.get(1)}"
    if not search[2] or search[2].group(1) != "plat":
        return f"the search box does not have the typed text: {lines.get(2)}"
    pick = s[3]
    if int(pick.get("palette", -1)) <= 0 or pick.get("tool") != "0" or "High Platform" not in pick["message"]:
        return f"the click on the filtered list did not pick High Platform for the brush: {pick}"
    if not search[3] or search[3].group(2):
        return f"after the pick the search box still has the keyboard: {lines.get(3)}"
    if s[4].get("tool") != "2" or not search[4] or search[4].group(1) != "plat":
        return f"F after the pick did not choose Fill (or went into the search box): {s[4]}, {lines.get(4)}"
    scale = re.search(r"^  palette scale: the program's scale ([\d.]+), ([\d.]+) before\s*$", output, re.M)
    if not scale or float(scale.group(1)) != float(scale.group(2)):
        return f"the window on a screen of 150 % changed the program's scale: {scale.group(0) if scale else 'no line'}"
    return None


def check_palette_docked(output):
    """On, then off again: the palette is in the side bar again."""
    s = palette_steps(output)
    if len(s) != 2:
        return f"{len(s)} inputs, not 2"
    if s[0].get("state") != "floating" or s[1].get("state") != "docked" or not s[1]["side"]:
        return f"the palette did not float and dock again: {s[0]} -> {s[1]}"
    return None


def check_palette_settings(output):
    """The settings file keeps the terrain palette's place at 320 x 480 and the unit palette's at 300 x 420 (and says they
    float: a map floats nothing until the user pops a palette out); popped out, each opens with its kept size and stays
    open in the other modes; the doodad palette is docked; the states of two palettes written to a new file come back."""
    s = palette_steps(output)
    got = [d["input"] for d in s]
    if got != ["wait 0", "wait 0", "mode units", "wait 0", "mode doodads", "mode terrain"]:
        return f"the inputs are {got}"
    if s[0].get("state") != "docked" or s[0]["floating"]:
        return f"a palette floats before the user popped one out: {s[0]}"
    for d, of, size, both in ((s[1], "terrain", (320, 480), {"terrain"}), (s[3], "units", (300, 420), {"terrain", "units"}),
                              (s[5], "terrain", (320, 480), {"terrain", "units"})):
        if d.get("state") != "floating" or d.get("of") != of or d["size"] != size or d["floating"] != both:
            return f"the {of} palette does not float at its kept {size[0]} x {size[1]}: {d}"
    if s[4].get("state") != "docked" or s[4].get("of") != "doodads" or not s[4]["side"] or s[4]["floating"] != {"terrain", "units"}:
        return f"the doodad palette is not docked in the side bar (with the others floating): {s[4]}"
    lines = [x for x in output.splitlines() if x.startswith("floatpalette: ")]
    if len(lines) != 4 or not all("(yes)" in x for x in lines):
        return f"--check floatpalette: {lines}"
    return None


def check_palette_second_pick(output):
    """A pick in the second palette (the other side's Terrain list) goes to Terrain and picks: a pick, then a paint on the map."""
    return expect(output, 2, [
        ("the pick in the second palette did not make Terrain the mode", lambda s: s[0]["mode"] == "Terrain"),
        ("the pick in the second palette was undone (no pick)", lambda s: int(s[0]["palette"]) > 0),
        ("the map click after it did not paint with the pick", lambda s: s[1]["terrain"] != s[0]["terrain"]),
    ])


def check_strip_other_side(output):
    """A click on the other side's tool strip: its mode is active, with the tool clicked (Terrain's Spray: 1)."""
    return expect(output, 1, [
        ("the click on the other side's tools did not make Terrain the mode", lambda s: s[0]["mode"] == "Terrain"),
        ("the click on the other side's Spray did not pick Spray", lambda s: s[0]["tool"] == "1"),
    ])


def check_location_multi(output):
    """Locations select, move, copy and delete together; the map and the list show the same selection."""
    # (Ctrl+V places the copy where the next click is, and again until Esc: the copies are the selection then)
    return expect(output, 18, [
        ("a click on Location 2 did not select it alone", lambda s: s[3]["locsel"] == "1"),
        ("Ctrl+click on Location 3 did not add it", lambda s: s[4]["locsel"] == "1,2"),
        ("Shift+click on Location 4 did not add it", lambda s: s[5]["locsel"] == "1,2,3"),
        ("the drag did not move the selected locations", lambda s: s[6]["locsel"] == "1,2,3" and s[6]["location"] != s[5]["location"]),
        ("the paste did not make three selected copies", lambda s: s[11]["locations"] == "7" and s[11]["locsel"] == "4,5,6"),
        ("Del did not delete the three copies", lambda s: s[12]["locations"] == "4" and s[12]["locsel"] == "-"),
        ("one Ctrl+Z did not give the three back", lambda s: s[13]["locations"] == "7"),
        ("Ctrl+A did not select every location", lambda s: s[14]["locsel"] == "0,1,2,3,4,5,6"),
        ("Esc did not clear the selection", lambda s: s[15]["locsel"] == "-"),
        ("a click in the list did not select its location", lambda s: s[16]["locsel"] == "0" and s[16]["listsel"] == "0"),
        ("Ctrl+click in the list did not add its location", lambda s: s[17]["locsel"] == "0,1" and s[17]["listsel"] == "0,1"),
    ])


def check_panels_own(output):
    """Each panel keeps its own Isometric or Rectangle, brush size and pick; the panel used last is the active one."""
    return expect(output, 7, [
        ("Rectangle in the window was not the window's own", lambda s: s[1]["active"] == "window1-Terrain" and s[1]["window1"].startswith("rect:") and s[1]["sideT"].startswith("iso:")),
        ("the window's + did not change only its brush", lambda s: s[2]["window1"].startswith("rect:3:") and s[2]["sideT"].startswith("iso:2:")),
        ("a pick in the side bar's list was not the side bar panel's", lambda s: s[3]["active"] == "side-Terrain" and s[3]["sideT"] == "iso:2:0:1:-1" and ":-1:" in s[3]["window1"]),
        ("the window's + did not make the window active again", lambda s: s[4]["active"] == "window1-Terrain" and s[4]["window1"].startswith("rect:4:") and s[4]["brush"].startswith("4x")),
        ("U did not go to the side bar's Units panel", lambda s: s[5]["active"] == "side-Units"),
        ("T did not go back to the Terrain panel used last", lambda s: s[6]["active"] == "window1-Terrain" and s[6]["brush"].startswith("4x")),
    ])


def check_panels_float(output):
    """Floating moves the side bar's panel's state into the window; docking moves the window's back."""
    return expect(output, 5, [
        ("the floating window did not take the side bar panel's Rectangle and size", lambda s: s[2]["active"] == "window1-Terrain" and s[2]["window1"].startswith("rect:3:")),
        # (Isometric and Rectangle keep their own sizes, GitHub #155: the window's Isometric is size 2)
        ("Isometric in the window was not its own", lambda s: s[3]["window1"].startswith("iso:2:")),
        ("docking did not bring the window's state back to the side bar", lambda s: s[4]["active"] == "side-Terrain" and s[4]["sideT"].startswith("iso:2:")),
    ])


def check_palette_float_shared(output):
    """The side bar's search goes to the unit palette's window as it floats, and the window's back as it docks."""
    if 'search="marine"' not in output.split("command view.floatPalette.units", 1)[-1].split("panel search", 1)[0]:
        return "the floating unit palette did not show the side bar's search (marine)"
    if not re.search(r'palette: docked units, in the side bar, search="goliath"', output.rsplit("wait 0", 1)[-1]):
        return "the side bar's palette did not show the window's search (goliath) after it docked"
    return None


def check_palette_float_multi(output):
    """Ctrl+click and Shift+click in the floating unit palette pick several units (the side bar's palette does)."""
    if "click 1100,502:Ctrl: " not in output or "Placing Terran SCV and 1 more" not in output:
        return "Ctrl+click in the floating unit palette did not add the SCV to the pick"
    if "Selected 3 units" not in output:
        return "Shift+click in the floating unit palette did not pick the units from the SCV to the Siege Tank"
    return None


def lines_of(output, name):
    return [ln[len(name) + 2:].strip() for ln in output.splitlines() if ln.startswith(name + ": ")]


def check_inspector_units(output):
    s = lines_of(output, "inspector")
    want = ["players 2", "hp 100", "hp 42", "hp 100", "owner (mixed) | hp 100 | resources (mixed)", "resources 9000", "resources (mixed)"]
    if len(s) != len(want):
        return f"{len(s)} Inspector lines, not {len(want)}"
    for got, w in zip(s, want):
        if w not in got:
            return f"the Inspector says {got!r}, not {w!r}"
    return None


def check_inspector_location(output):
    s = lines_of(output, "inspector")
    return None if s and "name Base one | edge 0 |" in s[-1] else f"the name or the left edge is not the typed one: {s}"


def check_inspector_flush(output):
    s = lines_of(output, "inspector")
    return None if s and "| hp 55 |" in s[-1] else f"the typed hit points are not in the map: {s}"


def check_inspector_doodads(output):
    s = lines_of(output, "inspector")
    ok = len(s) == 2 and "doodads selected" in s[0] and "doodad types" in s[0] and "tiles selected" in s[1]
    if ok and any("edit@" in ln for ln in s):
        return f"Edit properties shows for doodads or tiles: {s}"
    return None if ok else f"not the doodads, then the tiles: {s}"


def check_inspector_edit(output):
    s = lines_of(output, "inspector")
    if len(s) != 2 or not all("edit@" in ln for ln in s) or "name Location" not in s[0] or "players" not in s[1]:
        return f"no Edit properties for the location, then for the map: {s}"
    parts = output.split("inspector: ")
    if 'focus: text field at 80,80 ' not in parts[1]:
        return "Edit properties did not open Location properties"
    if "ws=props" not in parts[2]:
        return "Edit properties did not open the Map properties page"
    return None


def check_panels(want):
    """The dock lines, each with the wanted text; no panel over its group's edge."""
    def check(output):
        if "dock over: " in output:
            return "a panel lies over the group under it: " + lines_of(output, "dock over")[0]
        s = lines_of(output, "dock")
        if len(s) != len(want):
            return f"{len(s)} dock lines, not {len(want)}: {s}"
        for got, w in zip(s, want):
            if w not in got:
                return f"the panels are {got!r}, not {w!r}"
        return None
    return check


def check_selection_bar(output):
    b, s = lines_of(output, "selection bar"), lines_of(output, "inspector")
    if len(b) != 3 or b[0] != "none" or not re.match(r"player@\S+ properties@\S+ duplicate@\S+ copy@\S+ same-type@\S+( fight@\S+)? delete@\S+$", b[1]) or b[2] != "none":
        return f"the bar is {b}"
    if len(s) != 2 or not re.match(r"\d+ units selected \| Mineral Field", s[0]) or "players 2" not in s[1]:
        return f"Select same type or Delete did not work: {s}"
    return None


def check_palette_units(output):
    """The unit palette in its window (with the owner and section boxes: as wide as the side bar or more); a pick in it
    picks the Marine and a click on the map places one; the location list floats too: Locations mode shows its window,
    Units mode the unit palette's window again."""
    s = palette_steps(output)
    want = ["wait 0", "click 1100,442", "click 600,500", "mode locations", "mode units"]  # (a command has no input line)
    got = [d["input"] for d in s]
    if got != want:
        return f"the inputs are {got}, not {want}"
    w = s[0]
    if w.get("state") != "floating" or w.get("of") != "units" or not w["size"] or w["size"][0] < 260 or w["shows"] != "list":
        return f"View > Panels > Floating palettes > Unit palette did not open the unit palette's window with its list: {w}"
    pick = s[1]
    if pick.get("state") != "floating" or "Marine" not in pick["message"] or int(pick.get("palette", -1)) != 0:
        return f"the click in the floating unit palette did not pick the Marine: {pick}"
    if s[2]["units"] != pick["units"] + 1 or "Placed" not in s[2]["message"]:
        return f"the click on the map did not place the picked unit: {pick['units']} -> {s[2]['units']}, {s[2]['message']}"
    if s[3].get("of") != "locations" or s[3].get("state") != "floating" or s[3]["shows"] != "list" or s[3]["floating"] != {"units", "locations"}:
        return f"Locations mode did not show the location list's window (with the unit palette floating too): {s[3]}"
    if s[4].get("of") != "units" or s[4].get("state") != "floating" or s[4]["size"] != w["size"]:
        return f"Units mode did not show the unit palette's window again: {s[4]}"
    return None


def check_terrain_off_map(output):
    """Off the map: the cursor is No, and the press there says that terrain is edited on the map only (no edit)."""
    steps = re.split(r"\n(?=(?:move|click) \d)", output)
    moved = next((t for t in steps if t.startswith("move 350,500")), "")
    pressed = next((t for t in steps if t.startswith("click 350,500")), "")
    if "cursor=no" not in moved:
        return "the cursor off the map is not No"
    if "Terrain can be edited only inside the map" not in pressed:
        return "a press off the map did not say that terrain is edited on the map only"
    before, after = re.search(r" terrain=(\d+)", moved), re.search(r" terrain=(\d+)", pressed)
    if not before or not after:
        return "the state lines have no terrain= (the terrain's hash)"
    if before.group(1) != after.group(1):
        return "a press off the map changed the terrain"
    return None


CHECKS = {"map-terrain-fog": lambda o: None if "Fog of war: Player 3. Removed fog from" in o and "Fog of war: Player 3. Added fog to" in o
          else "Erase fog and Paint fog did not remove and add fog for Player 3",
          "map-revealers-place": lambda o: None if "command edit.revealers.place: ran (yes)" in o else "the place command did not run",
          "map-decorate-card": lambda o: None if re.search(r"decorate: preview [1-9]\d* \(map has", o) else "no preview on the map",
          "map-decorate-cancel": check_decorate_cancel,
          "start-scmscx-modonly": lambda o: None if "start search: the map opened" in o else "the map did not open with the mod's files",
          "start-scmscx-click": lambda o: None if o.count("start page: keys on search") == 2 else "the search box does not have the keyboard after a click and a space",
          "start-scmscx-click-tab": lambda o: None if re.findall(r"start page: keys on (.+?)\r?$", o, re.M) == ["recent 0", "card 0", "none"] else "Tab from the search box went wrong",
          "start-scmscx-click-icon": lambda o: None if "start page: keys on search" in o else "a click on the search icon does not give the box the keyboard",
          "start-scmscx-search": lambda o: None if re.search(r'start search "bottleneck": [1-8] suggestions, pop-out shown', o) else "no suggestions in the pop-out",
          "map-select-ground": lambda o: None if re.search(r"select terrain high ground: [1-9]\d* tiles, selection on", o) else "no high ground selected",
          "map-select-terrain-menu": lambda o: None if re.search(r"menu: picked High Plating[\s\S]*select terrain High Plating: 9\d\d tiles, selection on", o) else "the menu's High Plating did not select its tiles",
          "map-decorate-options": lambda o: None if re.search(r"Placed [1-9]\d* doodads where they fit the terrain", o)
          else "Decorate from its options placed no doodads",
          "map-creep": lambda o: ("no creep tiles under the Hatchery" if not re.search(r"creep: a Hatchery placed .*; (\d+) creep tiles.* \(yes\)", o)
                                  else None if re.search(r"creep: [1-9]\d* edge sprites in the scene, \d+ tiles with an edge.* \(yes\)", o)
                                  else "the creep edges are not one on each tile next to creep"),
          "map-drawfuncs": lambda o: (next((l for l in o.splitlines() if l.startswith("drawfuncs") and "(WRONG)" in l), None)
                                      or (None if len(re.findall(r"^drawfuncs \w+: \d+ .*\(yes\)", o, re.M)) >= 18 else "no draw function lines")),
          "map-revealers-hidden": lambda o: None if "command view.layer.revealers: ran (yes)" in o else "the layer command did not run",
          "map-units-list-pick": lambda o: None if "units=57" in o and re.findall(r"units=(\d+)", o)[-1] == "58"
          else "the picked unit was not deleted, or Ctrl+Z did not give it back (units 57, then 58 expected)",
          "map-view-fog": lambda o: None if "command view.fog: ran (yes)" in o and "Fog of war: " in o else "the fog did not show",
          "map-tiles-paste-mirror": lambda o: None if re.search(r"Mirrored the tiles left and right", o) else "M did not mirror the tiles",
          "map-tiles-paste-mirror-twice": lambda o: None if re.findall(r"Mirrored the tiles left and right.*", o)[-1:] in (["Mirrored the tiles left and right"], ["Mirrored the tiles left and right\r"]) else "M again did not give the same tiles back",
          "map-tiles-paste-symmetry": check_paste_symmetry, "map-terrain-paste-symmetry": check_paste_symmetry,
          "map-tiles-paste-center": check_tiles_paste_center, "map-tiles-paste-center-even": check_tiles_paste_center,
          "map-overlay-solid": check_overlay_look(True), "map-overlay-invisible": check_overlay_look(False),
          "map-overlay-clear": check_overlay_look(True, one=True), "map-overlay-own-transparency": check_overlay_look(True, one=True),
          "dialog-options-overlays-clear": check_options_tab, "dialog-options-overlays-own-transparency": check_options_tab,
          "map-overlay-old-setting": check_overlay_look(False),
          **{"map-terrain-flags-" + v: (lambda o, v=v: check_terrain_flags(o, v)) for v in ("walkable", "height", "sightHeight", "blocksview", "buildable")},
          "map-pathing-layer": lambda o: check_pathing_layer(o, False), "map-pathing-areas": lambda o: check_pathing_layer(o, True),
          "map-pathing-check": check_pathing_check, "map-pathing-fix": check_pathing_fix,
          "map-pathing-fix-shown": lambda o: check_pathing_fix(o, True), "map-pathing-fix-node": check_pathing_fix_node,
          "map-pathing-problems": check_pathing_problems, "map-pathing-problems-select": check_pathing_select,
          "map-palette-float": check_palette_float, "map-palette-docked": check_palette_docked,
          "map-palette-float-settings": check_palette_settings, "map-palette-float-units": check_palette_units, "map-palette-second-pick": check_palette_second_pick, "map-strip-other-side": check_strip_other_side, "map-palette-float-multi": check_palette_float_multi, "map-palette-float-shared": check_palette_float_shared, "map-location-multi": check_location_multi, "map-panels-own": check_panels_own, "map-panels-float": check_panels_float, "map-palette-float-keys": check_palette_keys,
          "map-stack-list": check_stack_list, "map-unit-warnings": check_unit_warnings, "map-hide-unit-warnings": check_hide_unit_warnings,
          "map-unit-warnings-off": check_unit_warnings_off, "map-unit-warnings-switch": check_unit_warnings_switch,
          "map-select-stacked": lambda o: None if steps(o)[-1]["selected"] >= 3 and "stacked units" in o else "the stacked units are not selected", "map-stack-cycle": check_stack_cycle, "map-stack-menu": check_stack_menu,
          "map-layers-variations": check_layers_variations, "map-layers-hidden": check_layers_hidden,
          "map-stack-pipette": check_stack_pipette, "cmbw-players-askosi": check_players_askosi,
          "cmbw-est-colors": check_est_colors, "cmbw-est-own-font": check_est_own_font,
          "map-help-no-undo": lambda o: None if re.search(r"^history: .*Delete", o, re.M) and " units=0 " in o.rsplit("history", 1)[0] else "the units came back",
          "map-classictext-apply": lambda o: None if re.search(r"^layout: .* as the map, note 1 trigger, text Trigger\(.Player 2.\)", o, re.M) else "the new text is not the map's triggers",
          "map-classictext-zoom": lambda o: None if "Text size 130%" in o and "Text size 140%" in o else "Ctrl+wheel over the text or its line numbers did not change the text size",
          "map-classictext-error": lambda o: None if re.search(r"^layout: .* changed, note Line 1: .*, text Trigger\(.Player 2.\)\{Conditions: Alwys", o, re.M) and not re.search(r"^map: .*Victory", o, re.M) else "the text with the error went",
          "map-classictext-focus": lambda o: None if re.search(r"^layout: .* changed, note .*//more", o, re.M) else "the pane lost the keyboard after Apply",
          "map-classictext-save": lambda o: None if re.search(r"^history: 1 done, .*: Change the triggers", o, re.M) and "is not in the map" not in o else "the Save left the text out",
          "map-classictext-undo": lambda o: None if re.search(r"^history: 0 done, 1 to redo", o, re.M) and re.search(r"^layout: .* changed, note No errors", o, re.M) else "Undo took the typed text",
          "map-classictext-plus": lambda o: None if re.search(r"^layout: .* as the map, note 1 trigger, text Trigger \{\|\s*players = \{", o, re.M) else "the text is not in the TrigEdit+ syntax",
          "map-classictext-narrow": lambda o: None if re.search(r"^layout: details off, code right", o, re.M) else "the details do not hide",
          "map-dev-features": check_dev_features(True),
          "map-public": check_dev_features(False), "start-public": check_dev_features(False),
          "mod-requirements": check_last_state("requirements 4: FF40(0,6) FF40(0,6)", "4 undo steps"),
          "mod-requirements-menu": check_last_state("requirements 4: FF0C(0,0) FF0C(0,0)", "1 undo steps"),
          "data-requirements-drag": check_last_state("requirements 4: FF0C(0,0) FF11(0,0)", "4 undo steps"),
          "mod-buttons-wheel": check_last_state("| 5,255,4358864,4338544,0,0,668,0; 2 undo steps"),
          "mod-buttons-keys": check_last_state("button 5 of 6 |", "| 5,255,4358864,4338544,0,0,668,0 | 6,255,4358864,4338544,0,0,668,0; 3 undo steps"),
          "mod-buttons-drag": check_last_state("button 6 of 11 |", "| 6,286,4363552,4342944,0,0,672,0 | 8,34,4361824,4338864,34,34,1290,1294 | 9,", "; 1 undo steps"),
          "mod-buttons-drag-other": check_last_state("button 6 of 11 |", "| 6,286,4363552,4342944,0,0,672,0 | 8,34,4361824,4338864,34,34,1290,1294 | 9,", "; 1 undo steps"),
          "mod-buttons-menu": check_last_state("button 5 of 6 |", "| 5,255,4358864,4338544,0,0,668,0 | 6,230,4362032,4342656,0,0,666,0;"),
          "mod-buttons-set": check_last_state("button 5 of 6 |", "| 7,243,4363376,4341616,3,3,336,348; 1 undo steps"),
          "mod-icon-new": check_last_state("| 9,390,4359392,"),
          "mod-script-copy": check_last_state("images 239: Iscript ID=412"),
          "data-strings-hotkey": check_last_state("strings 664: n<00>", "1 undo steps"),
          "mod-scripts-text": check_script_text("script text 78: saved, error line 0", "; 1 undo steps"),
          "mod-scripts-error": check_script_text("script text 78: changed, error line"),
          "mod-scripts-opcode": check_script_text("saved", "| imgulnextid 0 0 |"),
          "mod-mission-settings": check_mission(r"problems=0 steps=0 page=2 open=$"),
          "mod-mission-settings-own": check_mission(r"steps=0 page=2 .*terran_max=40.*stim=1200.*lighting.start.*unit_deaths=1: 1429.*upgrade.0.level.1.*aura=34.*sound_remaps.279"),
          "mod-mission-settings-edit": check_mission(r"steps=2 page=2 open= \{supplies.zerg_max=602\} \{orders.zerg_training=false\}$"),
          "mod-mission-settings-reset": check_mission(r"steps=1 page=2 open= \{timers.stim=1200\}"),
          "mod-mission-settings-gone": check_mission(r"steps=2 page=2 open=$"),
          "mod-mission-settings-sound-edit": check_mission(r"steps=1 .*sound_remaps.279=[^}]*\} \{sound_remaps.302=300\}$"),
          "mod-mission-settings-light": check_mission(r"steps=1 page=2 open= \{lighting.start=\(1.05, 1.0, 1.0\)\}$"),
          "mod-mission-settings-upgrades": check_mission(r"page=3 open= <upgrade.0.level.1 units=0; hp_regen=32;>"),
          "mod-mission-settings-upgrade-edit": check_mission(r"steps=1 page=3 open= .*\{upgrade.0.level.1=\}$"),
          "mod-mission-settings-auras": check_mission(r"page=4 open= <aura source_unit=34;"),
          "mod-mission-settings-aura-mod": lambda o: None if re.findall(r"state: mod plugins=.*", o)[-1:] and "page=4 open= " in re.findall(r"state: mod plugins=.*", o)[-1] else "not the aura on the Mod page",
          "mod-mission-settings-tooltips": check_mission(r"steps=0 page=5 open=i54,$"),
          "mod-mission-settings-tooltip-edit": check_mission(r"steps=1 page=5 open=t0, \{status_screen.special=STAT_TXT:FIRST_UNIT_STRING-9\}$"),
          "mod-mission-settings-tooltip-steps": check_mission(r"page=5 open=t0, \{status_screen.special=STAT_TXT:FIRST_UNIT_STRING-9\}$"),
          "mod-mission-settings-setting": check_mission(r"page=2 open= \{supplies"),
          "mod-mission-settings-off": check_mission(r"plugin off problems=0"),
          "mod-mission-settings-on": check_mission(r"settings: problems=0 steps=1 page=2.*\{"),
          "mod-mission-settings-broken": check_mission(r"settings: broken"),
          "mod-mission-settings-changes": check_list(r"\{Supply\|Terran maximum\|\|20\} \{Timers\|Stim Packs\|21 s\|50.4 s\}.*\{Unit effects\|Terran Infantry Armor\|\|Changed\}"),
          "mod-mission-settings-campaign": check_list(r"\{1  WASTELAND\|Settings\|\|\}"),
          "mod-values": check_values('aise off, 0 to undo'), "mod-values-add": check_values(r'"Marines rescued" number 0 v1 unit \d+ "Easy mode" number 0 v2 unit \d+; aise on, 2 to undo'),
          "mod-values-edit": check_values(r'"Marines rescued" number 1 v1 unit \d+ "Easy mode" on/off 0 v2 unit \d+; aise on, 4 to undo, 0 to redo'),
          "mod-values-undo": lambda o: check_values(r'"Marines rescued" number 0 v1 unit \d+; aise on, 1 to undo, 1 to redo')(o) or (None if '"Gold" number 0 v3 ' in o else "the key of Gold"),
          "mod-values-delete": check_values(r'"Marines rescued" number 0 v1 unit \d+; aise on, 3 to undo'),
          "mod-values-used": lambda o: check_values(r'"Marines rescued" number 1 v1 unit \d+; aise on, 5 to undo')(o) or (None if 'box: "Easy mode"' in o else "no question"),
          "mod-values-effects": check_effects("condition=deaths(5, 121) >= 2;"),
          "mod-values-effects-edit": check_effects("condition=deaths(5, 145) == 0 && deaths(5, 119) >= 1;", "condition=burrowed && deaths(5, 121) <= 5 && deaths(5, 119) >= 1;",
                                                   "condition=deaths(5, 121) >= 2 && (deaths(5, 145) >= 1 && deaths(5, 119) >= 1);"),
          "mod-values-effects-add": check_effects("condition=burrowed || (deaths(5, 121) >= 1 && deaths(5, 119) >= 1);"),
          "mod-values-aura-add": check_effects("source_condition=deaths(5, 145) == 0 && deaths(5, 119) >= 1 && deaths(5, 121) >= 1 && deaths(5, 119) >= 1;"),
          "mod-values-effects-mission": lambda o: None if re.findall(r"state: campaign: 67 missions, (\d+) maps", o)[-1:] == ["1"] and "condition=deaths(5, 145) == 0 && deaths(5, 119) >= 1;" in o else "the settings, or no map with the start",
          "mod-values-effects-used": lambda o: None if "Mod settings (Terran Marine, Aura of Terran Medic)" in o else "the box does not name the effects",
          "mod-values-refs-open": check_rows(r'deaths 214 6 = 1'), "mod-values-refs": check_values(r'used by: .*Terran'), "mod-values-refs-effects": check_values(r'used by: Mod settings / Terran Marine \| Mod settings / Terran Medic: '),
          "map-classictrig-addkeys": lambda o: None if re.search(r"Create \[7\] \[Terran Marine\] at \['Anywhere'\] for \[Player 2\]", o) else "no Create units with the typed values",
          "mod-values-map": lambda o: None if re.findall(r"state: classic triggers: (.*)", o)[-1:] and re.search(r"the page has 9, .*2 conditions, 3 actions.* type 45 location 0 number 3 .*the map has 10", re.findall(r"state: classic triggers: (.*)", o)[-1]) else "the triggers",
          "mod-values-amounts": lambda o: None if re.search(r"the page has 9, selected 1 \(players 18; 1 conditions, 5 actions\).* types 2 44 44 44 44.*; the map has 210:", (re.findall(r"state: classic triggers: (.*)", o) or [""])[-1]) else "the triggers",
          "mod-values-choice-set": check_rows(r'deaths 214 6 = 1 \| deaths \d+ 8 = 2 \|\|'),
          "mod-choices": lambda o: None if '-700/1 "Easy" 5 -700/2 "Hard" 1' in o else "the choices are not there",
          "mod-choices-add": lambda o: None if '-701/0 "Difficulty:" 0 -700/1 "Easy" 1 -700/2 "Normal" 1 -700/3 "Hard" 1' in o else "no new choices",
          "mod-choices-edit": check_rows(r'"Easy" 5 -700/2 "Hard" 1 -700/3 "Easy 2" 5 .*tech_availability 0 \[1\] = 0,1 .*2 to undo, 0 to redo'),
          "mod-choices-drag": check_rows(r'"Easy" 4 -700/2 "Hard" 2 .*deaths 214 6 = 2 \| spawn 0 1216 1312 3; at 1/1 of 1, 1 to undo'),
          "mod-choices-card": check_rows(r'-700/1 "Hard" 1 -700/2 "Easy" 5 .*; at 0/-1 of 0, 1 to undo'),
          "mod-choices-paste": check_rows(r'"Easy" 4 -700/2 "Hard" 4 .*2 to undo, 0 to redo'),
          "mod-choices-list": check_rows(r'"Easy" 5 .*0 to undo'), "mod-choices-place": check_rows(r'"Easy" 5 .*0 to undo'),
          "mod-campaign-film": check_list(r'own list of 5(?:, plugin off)?; list line 5 race -1; video 20 name 27; selected "Cinematic: The Fall of Fenix"'),
          "mod-campaign-film-wheel": check_list(r'own list of 5(?:, plugin off)?; list line 5 race -1; video 22 name 27'),
          "mod-campaign-film-pick": check_list(r'own list of 4(?:, plugin off)?; list line 3 race -1; video 6 name 12; selected "Cinematic: Wasteland Patrol"'),
          "mod-campaign-film-remove": check_list(r'own list of 3'),
          "mod-campaign-fit": check_list(r'(\(game\)).*; map problem: StarCraft campaigns cannot start this map\.'), "mod-campaign-convert": check_list(r'1 maps and 0 texts of the mod; (?!.*cannot start)'),
          "mod-campaign-content": check_list(r'; map problem: StarCraft campaigns cannot start a map with a Brood War tileset'),
          "mod-campaign-drag": check_list(r'own list of 4.*list line 3 .*selected "DUNES OF SHAKURAS"'),
          "mod-campaign-remove": check_list(r'own list of 3'), "mod-campaign-again": check_list(r'own list of 4.*list line \d+ race 1; selected "ESCAPE FROM AIUR"'),
          "mod-campaign-add": check_list(r'1 maps and 1 texts of the mod; own list of 5.*selected "MY FIRST MISSION" .*\(mod\), 1 pages .*map picture 512 x 512'),
          "mod-campaign-more": check_list(r'1 maps and 1 texts of the mod; own list of 80; list line \d+ race 1; selected "MY FIRST MISSION" .*, number 65'),
          "mod-lens": check_list(r'selected "WASTELAND".*changes: \[Units\] \{Terran Marine\|Hit points\|40\|50\} \{\|Build time\|360\|300\} 2 rows'),
          "mod-lens-campaign": check_list(r'texts of the mod; campaign 0;.* changes: \[Units\] \{Terran Marine.*\{Zerg Hydralisk\|Armor\|0\|3\} 3 rows'),
          "mod-lens-first": check_list(r'selected "WASTELAND".*changes: \[[^\]]+\] \{[^}]*Test Marine'),
          "mod-lens-other-languages": check_list(r'campaign 0;.* changes: .*Test Marine.*\[Other files\].*locales\\koKR\\Assets\\rez\\stat_txt\.json'),
          "mod-lens-language": check_list(r'selected "WASTELAND".*changes: \[[^\]]+\] \{[^}]*\uc2dc\ud5d8'),
          "mod-lens-data": lambda out: None if re.findall(r"state: (\w+): ", out)[-1:] == ["data"] else "Data does not show",
          "mod-lens-back": check_list(r'selected "WASTELAND".*changes: \[Units\] \{Terran Marine.* 2 rows'),
          "mod-lens-back-full": lambda out: None if re.findall(r"state: (\w+): ", out)[-1:] == ["data"] else "Data does not show",
          "mod-lens-back-full-twice": check_list(r'selected "WASTELAND".*changes: \[Units\] \{Terran Marine'),
          "mod-lens-mission": check_list(r'selected "\w'),
          "mod-lens-pictures": check_list(r'changes: \[Mod settings\] \{Unit effects.*\{Auras\|[^|]*\|\|Terran Medic\} \[Interface\] \{Arrow\|\|\|Changed\} 9 rows'),
          "mod-lens-mission-effects": check_list(r'selected "WASTELAND".*changes: .*\[Mod settings\] \{Unit effects.*\|Any unit\}'),
          "mod-lens-settings": lambda out: None if "page=4 open= <aura" in (re.findall(r"state: (.*)", out) or [""])[-1] else "The aura does not show",
          "mod-lens-screens": check_list(r'changes: \[Screens\] \{Main menu\|'),
          "mod-lens-screens-open": lambda out: None if "gluMain.ui.json (mod)" in (re.findall(r"state: (screens: .*)", out) or [""])[-1] else "The screen does not show",
          "mod-lens-extended": check_list(r'changes: \[Units\] \{Terran Marine\|Button set\|[^|]+\|[^|]+\} \{\|Linked button unit\|None\|Terran Ghost\}'),
          "mod-lens-extended-open": check_last_state("data: units 0: Button Set=2 (stock 1) Linked Button Unit=1 (stock 65535)"),
          "mod-sound-language": check_last_state("sfxdata 5: Priority=9 (stock 2); 1 undo steps"), "mod-sound-language-back": check_last_state("sfxdata 5: no changed values; 0 undo steps"),
          "mod-scripts-large": check_last_state("script 78: image 239, Walking, 16 steps", "| playfram 17 * 2 |"),
          "mod-lens-file": lambda out: None if re.search(r'mtl_campaign\.ini" \(mod', (re.findall(r"state: (files: .*)", out) or [""])[-1]) else "The file does not show",
          "mod-lens-file-back": check_list(r'campaign \d;.* changes: '),
          "mod-lens-unused": check_list(r'campaign \d;.* changes: .*\[Not used in the missions\].*\[Other files\] \{Mission list\|samase'),
          "mod-campaign-search": check_list(r'selected "[^"]*ESCAPE[^"]*".*; missions found by "escape"'),
          "mod-campaign-fold": check_list(r'campaign 1.*; closed: 0,'),
          "mod-campaign-unfold": check_list(r'selected "[^"]+" (?!.*closed)'),
          "mod-campaign-rename": lambda o: check_list(r'0 maps and 1 texts of the mod; selected "New home" ')(o) or (None if "Renamed the mission" in o else "no message"),
          "mod-campaign-rename-key": check_list(r'own list of 4.*selected "New home" '),
          "mod-campaign-remove-bonus": check_list(r'own list of \d+; .*selected "DARK ORIGIN'),
          "mod-campaign-film-new": check_list(r'own list of \d+; .*video \d+'),
          "mod-campaign-add-heading": check_list(r'own list of \d+; .*selected "First"'),
          "mod-campaign-move-new": check_list(r'own list of \d+; list line \d+ race 1; selected "WASTELAND"'),
          "mod-campaign-drag-new": check_list(r'own list of \d+; list line \d+ race 1; selected "WASTELAND"'),
          "mod-campaign-maps": check_list(r'2 maps and 2 texts of the mod(?!; own).*\{1  \(2\)Bottleneck.*\{2  \(2\)Challenger'),
          "mod-campaign-maps-undo": check_list(r'0 maps and 0 texts of the mod(?!; own).*changes: *0 rows'),
          "mod-campaign-maps-redo": check_list(r'2 maps and 2 texts of the mod(?!; own).*\{1  \(2\)Bottleneck.*\{2  \(2\)Challenger'),
          "mod-campaign-maps-undo-open": lambda o: check_list(r'2 maps and 2 texts')(o) or (None if "The map is open. Close it first." in o else "no box"),
          "mod-campaign-maps-values": check_list(r'2 maps and 2 texts of the mod(?!; own).*\{1  \(2\)Bottleneck'),
          "mod-campaign-maps-more-undo": check_list(r'0 maps and 0 texts'),
          "mod-campaign-maps-more": check_list(r'own list of \d+'),
          "mod-campaign-own": check_list(r'own list of \d+; list line \d+ hidden race 1; selected "WASTELAND"'),
          "mod-campaign-menu": lambda o: None if re.search(r"^menu: Remove from list", o, re.M) else "no menu",
          "mod-campaign-map": check_list(r'selected "WASTELAND" .*map picture \d\d\d x \d\d\d'),
          "mod-campaign-briefing": lambda o: None if re.search(r"state: briefing: \d+ briefings", o) else "no Briefing workspace",
          "mod-campaign-list": check_campaign_list, "mod-new": check_mod_new,
          "mod-scripts": check_iscript("| wait 7 | playfram 9 | wait 2 | playfram 0xDF", 2),
          "data-entry-removed": check_last_state("data: images 998: no changed values; 2 undo steps"),
          "data-entry-remove-not-last": check_last_state("data: images 999: no changed values; 2 undo steps"),
          "data-entry-remove-used": lambda o: None if re.search(r"Select another entry in:\r?\nUnits: [^\r\n]* #261\r?\n  state: data: weapons 131:", o) else "the box does not name only the unit, or the entry is gone",
          "mod-fields-unit": check_last_state("units 261: Other Rank Text=1 (stock 0) Cloak Energy Change=65522 (stock 0); 5 undo steps"),
          "mod-fields-image": check_last_state('selected "unit\\terran\\marine.grp" (game,'),
          "mod-scripts-wheel": check_iscript("| setfldirect 1 | playfram 0xDD | wait 13 | playfram 0xDE", 3),
          "mod-scripts-menu": check_iscript("| setfldirect 0 | playfram 0xDD | playfram 0xDD | wait 2 |"),
          "mod-scripts-keys": check_iscript("| wait 2 | setfldirect 0 | playfram 0xDD | playfram 0xDE |", 5),
          "mod-scripts-open": check_last_state("data: sprites 236"),
          "mod-sheet": check_has("sheet: 5x3 cells 64x90, frames 13, frame 0, layer diffuse, scale 4, all sizes, clear", "Imported frames: 13", "GRP File=930 (stock 245)"),
          "mod-sheet-undo": check_last_state("images 239: no changed values; 0 undo steps, 2 redo steps"),
          "mod-sheet-drop": check_has("sheet: 5x3 cells 64x90, frames 13, frame 0", "sheet: 6x3", "frame 1, layer"),
          "mod-unit-new": check_last_state("buttons 38: button", "| 4,34,4361824,4338864,34,34,1290,1294 | 5,0,4361824,4338864,261,261,", "| 6,286,"),
          "mod-unit-new-undo": check_last_state("no changed values; 0 undo steps"),
          "mod-unit-new-art": check_has("own, shadow", "Imported frames: 13", "units 261: Graphics=209 (stock 78) Ground Weapon=131"),
          "mod-unit-art": check_has("own, shadow", "Imported frames: 13", "Graphics=209 (stock 78)"),
          "mod-unit-art-undo": check_last_state("units 0: no changed values; 0 undo steps"),
          "mod-sheet-icons": check_has("sheet: 5x3 cells 64x90, frames 13, frame 0, new icons", "Imported icons: 13"),
          "mod-sheet-file": check_has("Saved marine sheet.png"),
          "mod-graphics-frame": check_last_state("frame 3 of 6"),
          "mod-interface-drop": check_last_state('interface 0 "Arrow": frame 0, changed 0; 3 files; 1 changed; 1 undo steps, 0 redo steps'),
          "mod-interface-all": check_last_state('frame 0, changed 0 1 2 3 4 5 6 7 8 9 10 11 12 13; 3 files; 1 changed; 1 undo steps, 0 redo steps'),
          "mod-interface-undo": check_last_state('frame 0, changed; 0 files; 0 changed; 0 undo steps, 1 redo steps'),
          "mod-interface-reset": check_last_state('frame 0, changed; 0 files; 0 changed; 2 undo steps, 0 redo steps'),
          "mod-interface-icon": check_last_state('interface 19 "Minerals": frame 0, changed 0; 3 files; 1 changed; 1 undo steps, 0 redo steps'),
          "mod-colors-set": check_last_state('colors 0 "Red": units 113, minimap 73; 2 files; 1 changed; 2 undo steps, 0 redo steps'),
          "mod-colors-reset-all": check_last_state('; 0 files; 0 changed; 3 undo steps, 0 redo steps'),
          "mod-interface-next": check_last_state('interface 3 "Over own unit": frame 0, changed; 0 files'),
          "mod-colors-undo": check_last_state('units 113, minimap 111; 1 files; 1 changed; 1 undo steps, 1 redo steps'),
          "mod-colors-reset": check_last_state('units 111, minimap 111; 0 files; 0 changed; 2 undo steps, 0 redo steps'),
          "mod-scripts-frame": check_iscript("| setfldirect 0 | playfram 0 | wait 2 | playfram 0xDE"),
          "mod-scripts-wait": check_iscript("| playfram 0xDD | wait 5 | playfram 0xDE"),
          "mod-scripts-undo": check_iscript("| playfram 0xDD | wait 2 | playfram 0xDE", 0, 1),
          "mod-scripts-move": check_iscript("| setfldirect 0 | wait 2 | playfram 0xDE | playfram 0xDD | wait 2 | playfram 0xDF"),
          "mod-scripts-add": check_iscript("step 2 | MarineDeath | playsndbtwn 276 277 | sethorpos 0 | MarineDeathInit |"),
          "mod-scripts-remove": check_iscript("| setfldirect 0 | wait 2 | playfram 0xDE"),
          "mod-scripts-plugin-values": check_iscript("| set unit.hitpoints = unit.hitpoints + 1536 | create_sprite 236 flingy.position_x + 3 flingy.position_y - 16 player 4 | create_unit 32 (unit.order_target_x) unit.order_target_y player with", 7),
          "mod-scripts-plugin-formula": check_iscript("| if shots >= kills + 1 && hitpoints < 10240 goto MarineHeal |"),
          "mod-scripts-plugin-if": check_iscript("| if shots >= 3 || burrowed goto MarineHeal |", 3),
          "mod-scripts-plugin-add": check_iscript("| create_unit 0 flingy.position_x flingy.position_y player | set unit.stim_timer = 0 | fireweapon_at unit.target 5", 2),
          "mod-scripts-plugin-sum": check_iscript("| set game.deaths(player, 1) = game.deaths(player, 1) + (kills * 2) |", 2),
          "mod-scripts-plugin-sum-back": check_iscript("| set game.deaths(player, 0) = kills * 2 |", 2),
          "mod-scripts-plugin-points": check_iscript("| set shots = shots + (kills>>1) | if shots >= 3 && hitpoints < 10240 + 1280 goto MarineHeal |", 2),
          "mod-scripts-plugin-first": check_iscript("| if hitpoints < 10240 goto MarineHeal |"),
          "mod-scripts-plugin-healer": check_iscript("| set unit.target.healer = unit |"),
          "mod-scripts-plugin-undo": check_iscript("| if shots >= 3 && hitpoints < 10240 goto MarineHeal |", 0, 1),
          "mod-scripts-plugin-several": check_iscript("| set shots = shots + 1 | if shots >= 3 && hitpoints < 10240 goto MarineHeal | set shots = shots + 1 | if shots >= 3 && hitpoints < 10240 goto MarineHeal |"),
          "mod-scripts-plugin-jump": check_iscript("Ground attack, 21 steps, step 8 |", 0),
          "mod-scripts-plugin-on": check_iscript("| playsndbtwn 276 277 | hide_unit unit | MarineDeathInit |"),
          "mod-scripts-plugin-off": check_iscript("| playsndbtwn 276 277 | MarineDeathInit |", 0),
          "mod-scripts-anim": check_iscript("Unused 2, 4 steps, step -1 | MarineUnused2 | playfram 0 | wait 2 | goto MarineUnused2"),
          "mod-public": check_public_mod("mod: open (yes)"), "map-mod-public": check_public_mod("map mod: light-mod"),
          "dialog-options-public": check_dev_features(False), "dialog-options-public-theme": check_dev_features(False),
          "map-history": check_map_history(3, 3),
          "map-history-restore": check_map_history(4, 4),
          "map-history-restore-undo": check_map_history(3, 3),
          "map-location-eye": lambda o: None if re.search(r"^hidden locations: 1 hidden, 0 of them show, 1 in the map's data, 0 far outside shown, 1 selected", o, re.M) else "the eye did not hide it alone",
          "map-location-eye-again": lambda o: None if re.search(r"^hidden locations: 0 hidden, 0 of them show, 0 in the map's data, 0 far outside shown, 1 selected", o, re.M) else "the eye did not show it again",
          "map-location-eye-selected": lambda o: None if re.search(r"^hidden locations: 2 hidden, 0 of them show, 2 in the map's data, 0 far outside shown, 0 selected", o, re.M) else "the eye did not hide the two selected ones",
          "map-location-hide": lambda o: None if re.search(r"^hidden locations: 1 hidden, 0 of them show, 1 in the map's data", o, re.M) else "the location is not hidden",
          "data-triggers-tree-multi": lambda o: None if "names: On map start: New trigger 2; On every trigger cycle: New trigger, New trigger 2, New trigger 2 2 2, New trigger 2 2;" in o else "not the order",
          "data-triggers-own-field": lambda o: None if "field:Property:Weapon=minRange; reads Set {field} now" in o and "act.prop.weapon(0,$field,SetTo,15)" in o and "own:Tune(cooldown)" in o else "the field parameter or its sentence",
          "data-triggers-own": lambda o: None if ('"Score"; 1 conditions: cond.always(); 1 actions: act.return(times * 10); own value times:Number=0' in o
                                                  and '"New trigger"; 1 conditions: own:Is ready(); 1 actions: act.setresources(Add,[own:Score(0)],Ore,[own:Score(0)])' in o) else "the own blocks",
          "own-params-order": check_own_params_order,
          "effect-edit": check_effect_edit,
          "effect-pattern-field": check_effect_field,
          "effect-direction": check_effect_direction,
          "effect-pattern-tiles": lambda output: None if re.search(r" fan of 9 size 64 angle 0 delay [1-3]\b", re.findall(r"image 218 .*", output)[-1]) else f"the layer: {re.findall(r'image 218 .*', output)[-1]}",
          "effect-area": lambda output: None if re.search(r" area of 16 size 64 angle 0 delay 3\b", re.findall(r"image 218 .*", output)[-1]) else f"the layer: {re.findall(r'image 218 .*', output)[-1]}",
          "effect-snow": lambda output: None if len(re.findall(r" area of 32 size 200 ", output)) == 3 else "the ready-made Snow is not in the effect",
          "effect-try": lambda output: None if re.search(r" original .* ring of 8 ", re.findall(r"image 218 .*", output)[-1]) else f"the layer: {re.findall(r'image 218 .*', output)[-1]}",
          "effect-dial": lambda output: None if "direction 16" in output else "the dial did not turn the preview down",
          "effect-sounds": lambda output: None if [int(x) for x in re.findall(r"sound sound.*Buzz.wav at (\d+)", output)[-1:]] > [6] else "the sound did not move",
          "element-edit": check_elements_open("Buy", "Buy2", "Sign", "Buy2", "Menu", "effect", "effect", "Menu"),
          "element-back": lambda output: None if 'triggers: "Buy a medic"' in re.findall(r"state: .*", output)[-1] else "Triggers did not select its trigger again",
          "effect-list-new": check_effect_list("firePortal newEffect slash effect", "firePortal newEffect slash", "firePortal newEffect slash effect"),
          "effect-list-delete": check_effect_list("firePortal newEffect slash", "firePortal slash", "firePortal slash", "firePortal newEffect slash"),
          "effect-list-duplicate": check_effect_list("firePortal newEffect slash firePortal2"),
          "effect-list-rename": check_effect_rename,
          "effect-undo-triggers": lambda output: None if re.findall(r" ws=(\w+)", output)[-2:] == ["elements", "triggers"] and "5 actions" in re.findall(r"state: .*", output)[-1] else "Undo in Elements did not show the trigger that it changed",
          "effect-undo-delete": lambda output: None if 'triggers: "waves"' in re.findall(r"state: .*", output)[-1] else "the tree does not have waves selected after the undo",
          "effect-list-focus": lambda output: None if "; effect firePortal" in re.findall(r"state: .*", output)[-1] else "Enter on the page pressed a row of the list",
          "effect-tree": lambda output: None if "5 in it: firePortal newEffect slash waves kills" in output else "waves is not before kills, after the effects that the tree does not show",
          "effect-ready-made": lambda output: None if re.findall(r"effect newEffect.*?\n((?:  image .*\n)*)", output)[-1].count("image") == 1 else "the ready-made effect and Del did not leave one layer",
          "data-triggers-find-uses": lambda o: None if "blocks: own:New action*" in o else "the use is not selected",
          "map-file-watch-tabs": lambda o: None if re.search(r'tab 0 \(open\) "Blood Bath"\s+filewatch: tab 1 "Bottleneck"\s+filewatch: tab 2 "Road War"', o) else "the tabs are not as they were",
          "data-triggers-tree-gap": lambda o: None if "names: On map start: New trigger 2, New trigger, New trigger 2 2;" in o else "not 2, 1, 3",
          "map-file-watch-history": lambda o: None if re.search(r"^map history: on \[Add 1 location; Changed in another program; Changed in another program\] \d+ units, 0 undo steps, modified", o, re.M) else
              next((l for l in o.splitlines() if l.startswith("map history")), "no map history line"),
          "triggers-file-load": lambda o: None if "the file has the other version" in o and "then is in the file" in o else "the changed file was not loaded",
          "triggers-file-keep": lambda o: None if "the file has the edits" in o and "then is in the file" in o else "the edits were not kept",
          "map-file-watch": lambda o: None if 'filewatch: unchanged stays, first check waits, then "Blood Bath", 1 tabs, message "Another program changed' in o else "not read again",
          "map-unit-create-location": lambda o: None if re.search(r"^ui after: .* locations=2 ", o, re.M) else "no second location",
          "map-briefing-listen": lambda o: None if '1 plays, last "sound\\bullet\\blastcan.wav"' in o.lower() else "the play is not there",
          "data-triggers-warning-sign": lambda o: None if "warning signs: 1, on a value: 0" in o else "the warning sign is on a value, or not there",
          "data-triggers-sound-comment": lambda o: None if 'trigger comment "One\nTwo"; 1 plays, last "sound\\bullet\\blastcan.wav"' in o.replace("\r", "") else "the comment or the play is not there",
          "map-import-settings": check_import_settings('title "Blood Bath"', "players 6/5/0/0 6/5/0/1 6/5/0/2 6/5/0/3 ", "; 1 undo steps"),
          "map-import-settings-undo": check_import_settings('title "Challenger"', "players 6/5/0/0 6/5/0/1 0/2/0/2 0/1/0/3 ", "; 0 undo steps"),
          "map-import-settings-file": check_import_settings('title "Blood Bath"', "players 6/5/0/0 6/5/0/1 6/5/0/2 6/5/0/3 ", "; 1 undo steps"),
          "cmbw-import-settings": check_import_settings('title "Clenched Fist"', '"Dominion Armed Forces" "Sigmaris Insurgency"', "rez\\est.txt:", ".pcx:", "; 1 undo steps"),
          "cmbw-est-pages": check_est("page=1/2 place=6 pages=MAP TITLE|NEW PAGE"),
          "cmbw-est-page-kept": check_est("page=2/2 place=1 pages=MAP TITLE|NEW PAGE"),
          "cmbw-est-text": check_est("page=1/1 place=6 pages=MAP TITLE X"),
          "cmbw-est-text-undo": check_est("page=1/1 place=6 pages=MAP TITLE"),
          "cmbw-est-page-move": check_est("page=2/2 place=6 pages=NEW PAGE|MAP TITLE"),
          "cmbw-est-page-keys": check_est("page=1/3 place=6 pages=NEW PAGE|MAP TITLE|NEW PAGE"),
          "cmbw-est-page-delete": check_est("page=1/1 place=6 pages=NEW PAGE"),
          "cmbw-est-page-undo": check_est("page=1/2 place=6 pages=MAP TITLE|NEW PAGE"),
          "map-players-races": check_players_classic, "cmbw-crig-words": check_crig_words, "cmbw-crig-operation": check_crig_operation, "cmbw-crig-getter": check_crig_getter, "cmbw-crig-varname": check_crig_varname, "cmbw-crig-quickadd": check_crig_quickadd, "cmbw-crig-comment-condition": check_crig_comment_condition,
          "map-terrain-lostdrag": check_terrain_lostdrag, "map-key-undo": check_undo, "map-save-edited": check_edited, "map-click-place": check_place,
          "map-drag-select": check_box_select, "map-mode-unselect": check_mode_unselect, "map-drag-unit": check_drag_unit,
          "map-history-keep": lambda o: None if re.search(r"^map history: on", o, re.M) else "the map keeps no history",
          "map-notes-draw": check_notes(None, None, "Added the line", None, None, None, None, "Added the shape", "Undo: Change the map notes", "Redo: Change the map notes"),
          "map-notes-text": check_notes(None, None, None, None, None, "Added the text"),
          "map-notes-select": check_notes(None, "Added the line", None, "Moved 1 note", "Copied 1 note", "Pasted 1 note", "Deleted 1 note"),
          "map-elements-menu": check_lines("Added the element Box", "Added the part to shopMenu", "Added the element Icon", "Added the element Text"),
          "map-elements-edit": check_lines("Added the element Button", "Changed the size", "Moved 1 element", "Copied 1 element", "Pasted 1 element", "Deleted 1 element", "Undo: Delete buy"),
          "map-elements-picture": check_lines("Put 1 element on the map"),
          "map-elements-rclick": check_lines("menu: Remove from map", "menu: Add triggers", "menu: Open element"),
          "map-elements-menu-tool": check_lines("Added the element Menu", "Duplicated the part", "Duplicated the part. The box cannot be higher than 100 pixels."),
          "map-elements-card": check_lines("Added the element Shop", "Renamed the element and 0 uses of it"),
          "elements-empty-card": check_lines("state: effects:; elements:; open Shop; used 1319; no effect"),
          "map-elements-new-mouse": check_lines("Click the map to put it there"),
          "map-elements-new-zoom": check_lines("Added the element Question"),
          "map-elements-new-title": check_lines("Added the element Resources", "Added the element Title"),
          "map-elements-screen": check_lines("Moved 1 element"),
          "map-elements-shows-none": check_lines("The map has no locations. Make one in Locations first."),
          "map-elements-triggers": check_lines("Added 3 triggers"),
          "map-elements-action": check_lines("block pick: act.setresources", "Added Change resources. Click it to change its values."),
          "map-elements-click-name": check_lines("main: Buy"),
          "map-elements-location": check_lines("Created Location 1", "Renamed the element and 0 uses of it"),
          "map-elements-turns": check_lines("2 elements show one at a time and share their sprites"),
          "map-elements-screen-zoom": check_lines("Fixed to the player's screen", "Fixed to the map"),
          "map-elements-icon-buttons": check_lines("Added the element IconShop"),
          "map-elements-inside": check_lines("Added the element Box", "Added the part to shop"),
          "elements-show-on-map": check_lines("Put 1 element on the map", "mode=Elements"),
          "map-elements-empty-help": check_lines('page map-objects, place "elements"'),
          "elements-empty-help": check_lines('page eud-triggers, place "elements"'),
          "map-elements-no-project": lambda o: "the mode is there" if "Elements" in o or "mode=Units" not in o else None,
          "map-notes-image-jpeg": lambda o: None if 'note image: "Photo" shows' in o else "the image does not show",
          "map-notes-image-photo": lambda o: None if 'note image: "Photo" shows' in o else "the image does not show",
          "map-notes-image-dialog": lambda o: None if 'note image: "Photo" shows' in o else "the image does not show",
          "map-notes-image-refused": lambda o: None if "Could not add the image. Use a PNG, JPEG, BMP or GIF file." in o else "it does not say why",
          "map-notes-image": check_notes(None, "Added the line", None, "Moved 1 note", "Undo: Change the map notes"), "map-doodad-place": check_doodad_place,
          "map-doodad-ghost": check_doodad_ghost, "map-doodad-ghost-copies": check_doodad_ghost_copies, "map-undo-hold": check_undo_hold, "map-sprite-place": check_sprite_place,
          "map-location-drag-id": lambda o: None if 'Moved "Location 2" to ID 1' in o and [(m[1], m[2]) for m in re.finditer(r' location=(\d+):\S+ name="([^"]*)"', o)][-2:] == [
              ("0", "Location 2"), ("1", "Location 2")] else "the drag did not give Location 2 the ID 1, or Undo did not take it back",
          "project-location-drag-id": lambda o: None if [m[1] for m in re.finditer(r"^key Ctrl\+3.*\n  state: triggers:.* act\.newvar\(Location,here,(\d+)\)", o, re.M)] == [
              "2", "1", "2"] else "the project's trigger did not follow the location's ID",
          "map-location-ids": lambda o: None if re.search(r'location=(\d+):.* listrow="(\d+) \u2022 Location \d+"', o) and all(
              int(m[1]) + 1 == int(m[2]) for m in re.finditer(r'location=(\d+):.* listrow="(\d+) \u2022 Location \d+"', o)) and re.search(
              r"location=\d+:.* locid=\d+\b", o) and all(int(m[1]) + 1 == int(m[2]) for m in re.finditer(r"location=(\d+):.* locid=(\d+)\b", o)) else "the row or Location properties does not have the location's ID",
          "map-location-make": check_location_make, "map-terrain-brush": check_terrain_brush,
          "map-terrain-rect-paint": check_rect_paint, "map-terrain-paste": check_terrain_paste,
          "map-terrain-rect-scroll": check_rect_scroll, "map-terrain-brush-over-tiles": check_brush_over_tiles,
          # (the panel less its scroll bar: 12 px, 18 px at the scale 1.5)
          "map-tiles-grid-240": check_tiles_grid(240 - 20), "map-tiles-grid-320": check_tiles_grid(320 - 20),
          "map-tiles-grid-480": check_tiles_grid(480 - 20), "map-tiles-grid-480-scale15": check_tiles_grid(480 - 30),
          "map-brush-diamond-height": check_diamond_height, "map-tiles-brush-diamond": check_tiles_brush("diamond", True, "3,7,7,3"),
          "map-tiles-brush-circle": check_tiles_brush("circle", True, "3,5,7,7,7,5,3"), "map-tiles-brush-square": check_tiles_brush("square", False, ",".join(["7"] * 7)),
          "map-terrain-select-square": check_select_square, "map-terrain-select-diamond": check_select_shape("diamond"), "map-terrain-select-circle": check_select_shape("circle"),
          "map-tiles-select-circle": check_select_shape("circle"),
          "map-terrain-select-square-drag": check_iso_select_outline(8), "map-terrain-select-add-drag": check_iso_select_outline(16),
          "map-terrain-select-added": check_iso_select_outline(16), "map-terrain-select-lasso": check_iso_select_outline(12),
          "map-tiles-select-diamond": check_select_shape("diamond"),
          "map-terrain-rect-quick": check_rect_quick, "map-terrain-rect-quick-scroll": check_rect_quick_scroll,
          "map-terrain-paste-ghost": check_terrain_paste_ghost, "map-paste-ghost": check_paste_ghost, "map-paste-snap": check_paste_snap,
          "map-paste-ghost-red": check_paste_ghost_red, "map-paste-placed": check_paste_placed, "map-paste-owner": check_paste_owner,
          "map-player-keys": check_player_keys, "map-terrain-keys": check_terrain_keys, "map-tabs": check_tabs, "map-quick-click": check_quick_click, "map-quick-typing": check_quick_typing, "map-terrain-brush-sizes": check_brush_sizes, "map-terrain-off-map": check_terrain_off_map, "map-terrain-paste-other-map": check_terrain_other_map, "map-units-paste-other-map": check_units_other_map,
          "newpage-create": check_newpage_create, "data-form-edits": check_data_edits, "cmbw-data-edit": check_cmbw_data, "cmbw-data-labels": check_cmbw_labels, "cmbw-data-sprite": check_cmbw_sprite,
          "cmbw-data-rename": lambda o: None if o.count("unit name: ") == 9 and "(WRONG)" not in o else "a new name of a unit", "mod-data-edit": check_mod_edit, "mod-page-edit": check_mod_page,
          "mod-effects": check_effects("steps=0 page=3"),
          "mod-effects-edit": check_effects("steps=4 ", "<upgrade.60.level.0 units=0, 32; hp_regen=8; condition=hitpoints_percent < 50;>", "cooldown=15; hp_regen=2; show_shields=1;>"),
          "mod-effects-switch": check_effects("<upgrade.18.level.1 units=0, 32; hp_regen=6;>"),
          "mod-effects-add": check_effects("steps=1 ", "<upgrade.57.level.0 units=32; hp_regen=32;>"),
          "mod-effects-copy": lambda o: None if "menu: Duplicate" in o else "no Duplicate in the menu",  # (it runs after the last state; the picture has the copy)
          "mod-effects-never": check_effects("larva_timer=-1;"),
          "mod-effects-change": check_effects("<upgrade.55.level.0 units=0; hp_regen=4;> <upgrade.55.level.1 units=0; hp_regen=8; set_unit_id=20;>", "<upgrade.50.level.1 units=3; hp_regen=4; set_unit_id=17;>"),
          "mod-effects-change-start": lambda o: None if "mtl.ini line 13: " in o and "cannot change into" in o else "Start mod does not name the change",
          "mod-effects-mission-wrong": check_mission(r"<upgrade\.0\.level\.1 units=0, 32; .*<upgrade\.0\.level\.2 .*<upgrade\.0\.level\.1 units=5; hp_regen=8;>"),
          "mod-effects-delete": check_effects("steps=1 ", "creep_spread_timer=-1;> <upgrade.57.level.0"),
          "mod-effects-condition": check_effects("condition=hitpoints_percent < 50 || deaths(11, 57) >= 1;"),
          "mod-effects-mission-aura": check_mission(r"steps=0 page=4"),
          "mod-effects-mission-back": check_mission(r"open= <upgrade.0.level.1 (?!.*<upgrade.7.level.1 .*<upgrade.7.level.1 ).*"),
          "mod-effects-mission": check_mission(r"<upgrade.0.level.1 .*<upgrade.7.level.1 units=0x20, 5; state=burrowed;> <upgrade.7.level.2 units=0; ground_cooldown=10;"),
          "mod-page-iscript": lambda o: None if r'selected "scripts\iscript.txt" (mod' in o else "Files does not show the file",
          "map-mod": check_map_mod("0.50,0.75,1.50"), "map-mod-nolight": check_map_mod("0.50,0.75,1.50"),
          "mod-group": check_mod_group,
          "mod-newmap": lambda o: None if "tabs=2/2" in o else "the new map has no tab",
          "mod-ai-big": check_ai_big,
          "mod-ai-many": lambda o: None if re.search(r"aiscripts=31 sel=30 .* found=31 side=[1-9]", o) else "the last of the 31 scripts does not show",
          "mod-ai-many-search": lambda o: None if re.search(r"aiscripts=31 sel=3 .* found=10 side=0", o) else "not the second of the 10 found scripts",
          "mod-ai": lambda o: None if "aiscripts=1 sel=0 problems=0 " in o else "the mod does not have its script", "mod-data-typing": check_mod_typing, "mod-data-add": check_mod_add, "mod-sound-add": lambda o: None if "Priority=9" in o and o.count("Added sound 1144") else "the sound was not added",
          "genpage-random": check_genpage_random, "genpage-remix": check_genpage_remix, "genpage-shapes": check_genpage_shapes, "genpage-image": check_genpage_image, "genpage-image-tiles": check_genpage_image_tiles, "genpage-image-light": check_genpage_image_light, "genpage-image-colors": check_genpage_image_colors, "genpage-image-hue": check_genpage_image_hue,
          "newpage-noise": check_newpage_noise, "newpage-melee-create": check_newpage_made, "newpage-copy": check_newpage_made, "newpage-zoom": check_newpage_zoom, "newpage-zoom-middle": check_newpage_zoom_middle, "newpage-noise-doodads": check_newpage_doodads,
          "map-overlay-names": lambda o: None if all("overlay: " + n in o for n in ("Grid", "Terrain", "Sight height", "Pathing regions", "Fog of war")) else "a row of the Display options card has no name",
          "newpage-number-wheel": check_newpage_number_wheel, "newpage-bases": check_newpage_bases, "newpage-base-drag": check_newpage_base_drag, "newpage-tall": check_newpage_tall, "newpage-base-size": check_newpage_base_size, "newpage-blank-bases": lambda o: check_newpage_bases(o, True), "newpage-field-handle": check_newpage_field_handle, "newpage-field-zero": check_newpage_field_zero, "cmbw-newpage-noise": check_newpage_cmbw_noise,
          "data-triggers-multi-delete": lambda o: None if "blocks: act.victory act.dotdraw\n" in o.replace("\r", "") else "the two actions chosen were not deleted",
          "typed-local-duplicate": lambda o: None if "act.newvar(Number,count,0) act.newvar(Number,total,0)" in states(o)[-1][1] and "act.setvar(Add,1,count)" in states(o)[-1][1]
          and "act.createunit(count," in states(o)[-1][1] else f"the duplicate's new name changed the actions of the first one: {states(o)[-1][1]}",
          "map-text-korean-old": lambda o: None if 'names: title "\ubcd1\ubaa9 \uc9c0\ub3c4" (legacy)' in o and 'names: unit 0 "SCV\ub97c \ub9c9\ub294 \ud574\ubcd1" (legacy)' in o
          else "the Korean title or unit name (CP949) does not show as Korean",
          "map-protected-open": lambda o: "the last line in the status bar is about a save or the isometric tools" if "StarDraft created it from the tiles" in o
          else None if "The map is protected: it is view only" in o else "the map did not open as protected",
          "typed-code-comment": lambda o: None if re.search(r"^trigger code: // [^|]* / Noted \| // The first line \| // and the second \| function [^|]*\|.*\| }\r?$", o, re.M) else "the code pane does not show the function of the trigger with a comment",
          "typed-code-check": lambda o: check_code_pane_item(o, True) or (None if re.search(r"^code pane: shown, \d+ lines, line numbers on", o, re.M) else "the code pane has no line numbers"),
          "typed-code-closed": lambda o: check_code_pane_item(o, False), "map-classictrig-code-check": lambda o: check_code_pane_item(o, True),
          "map-dyntrig-code-check": lambda o: check_code_pane_item(o, False),
          "typed-code-lines-off": lambda o: None if re.search(r"^code pane: shown, \d+ lines, line numbers off", o, re.M) else "the code pane still has line numbers",
          "typed-new-choice-now": lambda o: None if re.findall(r"picker: a dot at (\w+)", o) == ["add"] else "the new choice has no dot, or another one has",
          "typed-new-choice-taken": lambda o: None if "act.setvar(Add," in states(o)[-1][1] and "a dot at" in o and "a dot at" not in o[o.rindex("  picker: search"):]
          else "the choice was not taken, or it still has a dot",
          "typed-new-choice-none": lambda o: None if "  picker: search" in o and "a dot at" not in o else "a user with no such setting gets dots",
          "typed-code-zoom": lambda o: None if re.search(r"^code pane: text 150%, a line (2[3-9]|3\d) px, .*; the blocks 100%", o, re.M) else "Ctrl+wheel did not make the code's text larger",
          "typed-code-zoom-reset": lambda o: None if re.search(r"^code pane: text 100%, .*; the blocks 110%", o, re.M) else "Ctrl+0 over the code did not reset its text size only",
          "typed-code-zoom-blocks": lambda o: None if re.search(r"^code pane: text 150%, .*; the blocks 100%", o, re.M) else "Ctrl+0 over the blocks did not reset their zoom only",
          "typed-code-samename": lambda o: None if re.search(r"^trigger code: // [^|]* / Again / Noted \| function ", o, re.M) else "the code pane does not show the function of the second trigger with that name",
          "typed-local-rename": lambda o: None if "act.setvar(Add,1,total)" in states(o)[-1][1] and "act.createunit(total," in states(o)[-1][1]
          else f"the actions do not follow the new name: {states(o)[-1][1]}",
          "data-triggers-multi-drag": lambda o: None if "blocks: act.victory act.dotdraw act.gamespeed* act.defeat*" in o else "the two actions chosen are not at the end",
          "data-triggers-multi-copy": lambda o: None if "act.dotdraw act.gamespeed* act.victory*" in o else "the two actions copied are not after the last one",
          "data-triggers-edits": check_trigger_edits, "map-classictrig-edits": check_classic_edits,
          "map-classictrig-code": lambda o: None if re.search(r"^layout: details right, code right, sizes 3\d\dx\d+, as the map, note .*, text Trigger\(", o, re.M) else "the code pane is not at the right, 98 px narrower",
          "map-classictrig-layout": lambda o: None if re.search(r"^layout: details bottom, code bottom, .* text Trigger\(", o, re.M) else "the details and the code are not at the bottom",
          "map-classictrig-text": lambda o: check_classic_text(o, "Display Text Message", "4"), "cmbw-classictrig-text": lambda o: check_classic_text(o, "Display Text Message", "4"),
          "map-classictrig-objectives": lambda o: check_classic_text(o, "Set Mission Objectives", "3"), "cmbw-classictrig-objectives": lambda o: check_classic_text(o, "Set Mission Objectives", "3"),
          "map-classictrig-props": lambda o: None if "with the properties [cloaked, invincible]" in o else "the action does not show the properties picked", "map-dyntrig": check_dynamic_triggers,
          "map-dyntrig-repeat": lambda o: None if "actions 3, repeats 1" in o and "1 generated triggers, 16 generated actions" in o else "Show text is not in the repeat",
          "map-dyntrig-units": lambda o: None if "1 generated triggers, 8 generated actions" in o else "For each over unit types does not give 8 actions",
          "map-classictrig-shared": check_triggers_locked, "map-dyntrig-shared": check_triggers_locked, "project-trig-shared": check_triggers_locked,
          "map-dyntrig-tour-trigger": check_dynamic_tour, "map-dyntrig-tour-function": check_dynamic_tour, "map-dyntrig-tour-main": check_dynamic_tour,
          "map-dyntrig-tour-units": check_dynamic_tour,
          "map-dyntrig-timer": lambda o: None if "dynamic: page builds yes, 8 generated triggers" in o and ", 0 runner triggers" in o
          else "Start a timer does not give the timer's triggers and the hyper triggers",
          "map-dyntrig-fixrunner": lambda o: None if "dynamic: page builds yes" in o and "Player 8 runs" not in o and "warning at -1" not in o
          else "Fix did not make Player 8 run the triggers",
          "map-dyntrig-adddef": lambda o: None if "dynamic: functions 1," in o and "triggers 1, conditions 1, actions 2" in o and ", 0 runner triggers" in o
          and "dynamic: page builds yes" in o else "no function with Show text and a trigger that runs it, direct",
          "map-dyntrig-import": lambda o: None if "dynamic: tab 1; blocks 1 (read yes), triggers 0" in o and "dynamic: page builds no" in o
          and 'dynamic: error at 0.0.[].-1: Location "Beacon" not found' in o else "no code block with LangUMS's error on it", "map-classictrig-quickadd": check_classic_quickadd, "map-classictrig-find": check_classic_find, "map-classictrig-searchkey": check_classic_searchkey,
          "map-classictrig-players": lambda o: None if re.search(r"^players: All triggers \d+, \[Player 1 \d+\], Player 2 [1-9]", o, re.M) and "(players 1 2;" in (states(o) or [("", "")])[-1][1]
          else "not a trigger for Player 1 and 2 under Player 1",
          "map-classictrig-fold": lambda o: None if "2 conditions, 0 actions" in (states(o) or [("", "")])[-1][1] else "no second condition",
          "map-classictrig-comment": lambda o: None if "0 conditions, 1 actions" in (states(o) or [("", "")])[-1][1] else "no Comment action", "project-variable-help": lambda o: None if 'page trigger-variables, place "' in o else "F1 on a variable opened another page",
          "data-triggers-check-help": lambda o: None if 'page trigger-checks, place "scope"' in o else "F1 did not open Trigger checks at scope",
          "data-triggers-quickadd": lambda o: None if "1 actions: act.gamespeed" in o else "no Set the game speed in the actions",
          "map-mapdata-edits": check_mapdata_edits,
          "map-undo-history": check_undo_history, "data-undo-history": check_data_undo_history,
          "data-triggers-undo-history": check_trigger_undo_history,
          "map-files-search": check_files_search, "map-briefing-add": check_briefing_add, "map-briefing-keys": check_block_steps("briefkeys"),
          "map-dyntrig-keys": check_block_steps("dynkeys"), "map-classictrig-keys": check_block_steps("classickeys"), "mod-ai-keys": check_block_steps("aikeys"), "mod-ai-find": check_block_steps("aifind"),
          "map-image-quarter": check_map_image(1024, 1024), "map-image-region": check_map_image(1024, 768),
          "map-image-beacon": check_map_image_beacon, "map-image-parts": check_map_image_parts, "map-image-cancel": check_map_image_cancel,
          "map-dialog-mapimage-progress": check_map_image_progress,
          "start-noinstall": check_banner(True, "none", False),
          "start-noinstall-nodata": check_banner(True, "That folder has no StarCraft game data.", False),
          "start-noinstall-pick": check_banner(False, "none", True), "start-noinstall-keys": check_start_keys, "start-scale2": check_scale2,
          "map-wheel-zoom": check_zoom_at("wheel 700,500,0,1", 1.2),
          "map-wheel-smooth": per_system(check_pan("wheel 700,500,0,0.25:precise", 0, -0.25),
                                         check_zoom_at("wheel 700,500,0,0.25:precise", 1.2 ** 0.25)),
          "map-trackpad-pan": per_system(check_pan("wheel 700,500,1,-1.5:precise", 1, 1.5),
                                         check_zoom_at("wheel 700,500,1,-1.5:precise", 1.2 ** -1.5)),
          "map-trackpad-ctrl-zoom": per_system(check_zoom_at("wheel 700,500,0,2:precise:Ctrl", 1.2 ** 0.5),
                                               check_zoom_at("wheel 700,500,0,2:precise:Ctrl", 1.44)),
          "map-pinch": check_zoom_at("pinch 700,500,1.5", 1.5), "map-brush-pinch": check_brush_pinch, "start-menubar": check_menubar, "map-locations-paste": check_locations_paste,
          "check-window": check_window(False), "check-window-system": check_window(True), "start": check_start,
          "start-trackpad-scroll": check_trackpad_scroll, "map-smartzoom": check_smartzoom, "map-swipe": check_swipe,
          "assets-pictures": check_pictures("ready"), "assets-pictures-pixels": check_pictures("ready"), "assets-pictures-undo": lambda o: None if "state: pictures: no picture" in o and "Undo: Add picture" in o else "the undo left the picture",
          "assets-media-lists": check_media(["Added the dot image Logo"], ["music:music/Theme.wav", "dots:dots/Logo.png"]),
          "assets-media-korean": check_media(["Added the dot image \ub85c\uace0"], []),
          "assets-media-undo": check_media(["Undo: Add dot image"], []), "assets-media-redo": check_media(["Redo: Add dot image"], []),
          "drop-sound-assets": check_drop("Imported 1 sounds"), "drop-image-assets": check_drop("Did not import atlas-16.png"),
          "check-dock": check_dock, "map-check-desktop": check_desktop, "check-bundle": check_bundle,
          "map-check-preview": check_preview, "map-check-spotlight": check_spotlight,
          "cmbw-terrain-mapper-new": lambda o: None if re.search(r"^isom rules: Test, ", o, re.M) else "the mapper did not open the new terrain",
          "cmbw-terrain-mapper-repeat": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-badlands": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-platform": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-ash": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-jungle": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-mixed": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-new": lambda o: None if re.search(r"^repeat test: 760 tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-mixed-new": lambda o: None if re.search(r"^repeat test: 760 tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-fill-clicks": lambda o: None if "preview test: 0 of 19 previews differ" in o and re.search(r"mirror test: [1-9]\d+ tiles, 0 wrong", o) and re.search(r"refill test: [1-9]\d* rects, 0 wrong, 0 pairs wrong", o) and "paste test: 0 tiles after the clear, 760 pasted, 2 skipped, the same" in o and "clicks test: 19 clicks, 0 missed, 0 plain clicks changed other tiles; 760/760 tiles matched, 0 unjoined edges" in o else "the fill did not make the terrain",
          "cmbw-terrain-mapper-detailed": lambda o: None if "detailed test: right" in o else "Mark as detailed does not mark, undo or clear",
          "cmbw-terrain-mapper-fill": lambda o: None if (m := re.search(r"^fill test: half (\d+)/(\d+), variants (\d+)/(\d+), mirror (\d+)/(\d+)", o, re.M)) and all(int(m[k]) > 0 and int(m[k]) >= 0.9 * int(m[k + 1]) for k in (1, 3, 5)) and (s := re.search(r", suggested \d+/\d+, clear (\d+)/(\d+)", o)) and int(s[1]) > 100 and int(s[1]) >= 0.9 * int(s[2]) else "the fill puts in other tiles than the terrain has",
          "cmbw-terrain-mapper-unmapped": lambda o: None if len(re.findall(r"^unmapped set: \d+.+, .+", o, re.M)) > 5 and "pop-out: " in o else "Ctrl+U lists no unmapped sets",
          "cmbw-terrain-mapper-repeat-ice": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-repeat-twilight": lambda o: None if re.search(r"^repeat test: [1-9]\d+ tiles clicked, 0 have another tile, [1-9]\d* pieces repeat; wrong after: NULL 0, undo 0, clear 0, unique 0, shift 0, shift 0, shift 0, duplicate 0, grid 0, save 0, unnumbered NULL 0, unique 0, place 0, backwards 0\s*$", o, re.M) else str(re.findall(r"^repeat test: .*", o, re.M)),
          "cmbw-terrain-mapper-copy": lambda o: None if len(re.findall(r"^canvas: .* others: none", o, re.M)) == 2 and len(re.findall(r"^map: .*, 0 not of their rect", o, re.M)) == 2 else "the copy's canvas shows another ground",
          "cmbw-terrain-mapper-copy-mod": lambda o: None if len(re.findall(r"^canvas: .* others: none", o, re.M)) == 2 and len(re.findall(r"^map: .*, 0 not of their rect", o, re.M)) == 2 else "the copy's canvas shows another ground",
          "cmbw-terrain-mapper-stand-in": lambda o: None if re.search(r"^canvas: .* others: none", o, re.M) else "the canvas shows the stand-in's tiles",
          "cmbw-terrain-mapper-any-level": lambda o: None if re.search(r"^canvas: Water .* others: none", o, re.M) else "New terrain does not make Water on High Grass",
          "cmbw-terrain-mapper-ash-cliff": lambda o: None if re.search(r"^canvas: .* others: none", o, re.M) and "High Dirt (Dirt), 292 null, " in o else "Ash World's High Dirt has no rects beside Magma",
          "cmbw-terrain-mapper-file": lambda o: None if re.search(r"^isom rules: (?!no terrain)[^,]+, ", o, re.M) else "the mapper did not open the mod author's rules",
          "dialog-options-tab-general": check_options_tab, "dialog-options-tab-appearance": check_options_tab, "dialog-options-theme-dominion": check_options_tab, "dialog-options-theme-accent": check_options_tab, "dialog-options-theme-pick": lambda output: None if sys.platform != "win32" or "Theme: Dominion" in output else "a click on Dominion did not pick the theme", "dialog-options-immersive": check_options_tab, "dialog-options-tab-agents": check_agent_setup,
           "dialog-options-tab-map": check_options_tab, "dialog-options-tab-overlays": check_options_tab,
          "dialog-options-tab-shortcuts": check_options_tab, "dialog-options-tab-folders": check_options_tab,
          "dialog-options-tab-plugins": check_options_tab,
          "update-settings": check_update_settings, "update-checks": check_update_checks, "update-release": check_release,
          "update-registry": check_settings_read(LEGACY_LINES),
          "map-text-input": check_text_input, "map-text-korean-save": check_korean_save, "map-dialog-tab": check_dialog_tab,
          "map-tab-focus": check_main_tab, "map-tab-press": check_tab_press, "map-message-tab": check_message_tab,
          "map-inspector-units": check_inspector_units, "map-inspector-location": check_inspector_location,
          "map-inspector-doodads": check_inspector_doodads, "map-inspector-flush": check_inspector_flush, "map-inspector-edit": check_inspector_edit, "map-selection-bar": check_selection_bar,
          "map-dock-move": check_panels(["*minimap;*terrain,doodads,sprites,locations,notes,elements,layers|*units;*inspector; shows: minimap terrain units inspector",
                                       "*minimap;*terrain,doodads,sprites,locations,notes,elements,layers;*inspector|*units; shows",
                                       "*minimap;*terrain,sprites,locations,notes,elements,layers;*inspector|*doodads;*units; shows",
                                       "*minimap;terrain,*doodads,sprites,locations,notes,elements,layers;*inspector|*units; shows"]),
          "map-dock-float": check_panels(["floats: minimap inspector", "|*units;*inspector; shows: minimap terrain units inspector; floats: none"]),
          "map-dock-low": check_panels([";*units|*inspector; shows: minimap terrain units inspector"] * 2),
          "map-dock-copy": check_panels(["|*units;*copy1;*inspector; shows: minimap terrain units copy1 inspector"]),
          "map-dock-fold": check_panels(["folded: left", "shows: minimap terrain; floats: none; folded: right", "folded: right"]),
          "map-unitprops-cycle": check_dialog_cycle(["Invincible", "OK", "Cancel"]),
          "map-locprops-cycle": check_dialog_cycle(["Location 2", "Low ground", "High air", "OK", "Cancel"]),
          "map-prompt-cycle": check_dialog_cycle(["Location 2", "OK", "Cancel"]),
          "map-options-ctrltab": check_options_ctrltab,
          "map-options-cycle": check_dialog_cycle(["General", "Open last project on start", "Reset all settings…", "Close"]),
          "map-feedback-cycle": check_dialog_cycle(["StarDraft Discord server", "Add screenshot", "Cancel"], skip=45),
          "data-tree-typeahead": check_tree_typeahead, "data-file-dialogs": check_file_dialogs,
          "map-script-session": check_session, "map-script-dialogs": check_dialogs, "project-script-reopen": check_reopen,
          "text-input-cjk": check_text_cjk, "script-nodata": check_soak_nodata,
          "map-quit-tabs": check_quit_tabs, "map-save-typing": check_save_typing, "map-briefing-quit": check_briefing_quit,
          "map-program-files": check_program_files, "map-saveas-format": check_saveas_format, "map-saveas-chk": check_saveas_chk,
          "mod-story": check_story(r"HD, page 2 of 5: VIDEO=interstitials\\TR1020\.webm DISPLAYTIME=0 TEXTBOX$"),
          "mod-story-small": check_story(r"page 1 of 1: BACKGROUND=glue\\palta\\TerranA\.pcx .*SCREENLOWERLEFT$"),
          "mod-story-pictures": check_story(r"BACKGROUND=glue\\palpa\\Blank\.pcx ", "Changed the page"),
          "mod-story-video": check_story(r"\(plays\)$"), "mod-story-video-page": check_story(r"HD, page 2 of 6: VIDEO=\S+ DISPLAYTIME=0 TEXTBOX$", "Duplicated the page"), "mod-story-sd": check_story(r"HD, page 1 of 5: VIDEO=interstitials\\TR1010\.webm ", "Changed the story text"), "mod-story-own": check_story(r"BACKGROUND=glue\\screens\\\w+\.pcx ", "Changed the page"),
          "mod-story-values": check_story(r"DISPLAYTIME=7500 FADESPEED=100 SCREENTOP$"),
          "mod-story-place": check_story(r"FADESPEED=100 SCREENLOWERLEFT$"),
          "mod-story-wheel": check_story(r"FADESPEED=100 SCREENLOWERLEFT$", "Restored the previous version"),
          "mod-story-keys": check_story(r"HD, page 4 of 5: VIDEO=interstitials\\TR1020\.webm ", "Duplicated the page"),
          "mod-story-menu": check_story(r"HD, page 2 of 5: VIDEO=interstitials\\TR1010\.webm ", "Moved the page"),
          "mod-story-move": check_story(r"HD, page 5 of 5: VIDEO=interstitials\\TR1010\.webm ", "Moved the page"),
          "mod-story-pages": check_story(r"HD, page 2 of 4: VIDEO=interstitials\\TR1030\.webm ", "Restored the previous version"),
          "mod-campaign-language": check_list(r'texts of the mod; selected "WASTELAND"'),
          "mod-campaign-language-edit": check_campaign_languages,
          "mod-campaign": check_mod_campaign(0, 0, "REVOLUTION"), "mod-campaign-replace": check_mod_campaign(1, 1, "MY MISSION", "Replaced the map of WASTELAND"),
          "mod-campaign-refused": check_mod_campaign(0, 0, "WASTELAND", "Could not change the story text: A line cannot start with </"),
          "mod-campaign-reset": check_mod_campaign(0, 0, "WASTELAND", "Reset the story text"),
          "mod-campaign-edit": lambda o: None if re.search(r"^click 721,197: 49 units, .*Opened scenario\.chk", o, re.M) else "the mission's map did not open",
          "mod-files-edit": lambda o: None if re.search(r"files: all, 1 of the mod; .*EstT05\.txt\" \(mod", o) and "editing" in o else "the text is not in the mod",
          "mod-files-story": lambda o: check_story(r"SD, page 1 of 2: BACKGROUND")(o) or (None if 'selected "REVOLUTION"' in o else "not the mission of the text"),
          "mod-files-screen": check_screens(r"gluMain\.ui\.json \(game\)"),
          "mod-files-strings": lambda o: None if "state: strings 1: Terran Marine" in o else "not in Strings",
          "mod-files-language": lambda o: None if re.search(r'^  state: strings 1: .*language "deDE"', o, re.M) else "not in Strings with German",
          "mod-files-iscript": lambda o: None if "state: script 0:" in o else "not in IScript",
          "mod-files-ai": lambda o: None if "state: aiscripts=" in o else "not in AI Scripts",
          "mod-files-frame": lambda o: None if re.search(r"229 frames, frame 3,.*229 frames, frame 12,", o, re.S) else "not frame 3 with the wheel and then frame 12",
          "mod-files-copy": lambda o: None if "Copied unit\\terran\\marine.grp" in o else "no message Copied",
          "mod-files-video": lambda o: None if re.search(r"tmafid00\.webm\".* video \d+x\d+ of \d+ frames, \d+ a second", o, re.I) else "no video",
          "mod-files-back": lambda o: None if re.search(r"open folders, back 0, forward 1, .*selected \"[^\"]*marine\.grp", o, re.I) else "not back at the file before",
          "mod-screens": check_screens(r'gluMain\.ui\.json \(game\), 23 controls, HD, 11 pictures, 0 missing; selected FLCBTN 28 "gluMain-6" \[0,370,160,20\]', 0),
          "mod-language": check_languages('\uc2dc\ud5d8 \ud574\ubcd1 in "koKR" its own'),
          "mod-language-edit": check_languages('Terran Marine in ""', '\u041c\u043e\u0440\u043f\u0435\u0445 in "ruRU" its own', 'Terran Marine in ""'),
          "mod-screens-language": check_screens('language koKR; .*"gluMain-3".* text s\uac8c\uc784 \uc2dc\uc791; step 0 of 0'),
          "mod-screens-language-undo": check_screen_layouts("[200,40,300,20]", "[20,40,300,20]", "[200,40,300,20]", "[20,40,300,20]", "[200,40,300,20]", "[20,40,300,20]"),
          "mod-screens-language-edit": lambda o: check_screens(r'gluMain\.ui\.json \(game\).*"gluMain-6".* text c<04>C<01>ollections; step 0 of 0', 0)(o) or (None if "language zhCN" in o and "text c<04>\u9009\u9879; step 1 of 1" in o else "no Chinese text"),
          "mod-screens-small": check_screens(r"gluRdyT\.ui\.json \(game\), 21 controls, HD, 11 pictures, 0 missing"),
          "mod-screens-choice": check_screens(r"gluExpCmpgn\.ui\.json \(game\), 14 controls, HD, 15 pictures, 0 missing"),
          "mod-screens-match": check_screens(r"gamemenu\.ui\.json \(game\), 10 controls, HD, 12 pictures, 0 missing"),
          "mod-screens-sd": check_screens(r"gluMain\.ui\.json \(game\), 23 controls, SD, 22 pictures, 0 missing"),
          "mod-screens-move": check_screens(r'\(mod\).* 28 "gluMain-6" \[25,319,160,20\].*; step 2 of 2 "Move control"'),
          "mod-screens-resize": check_screens(r'\(mod\).* 28 "gluMain-6" \[0,370,195,37\].*; step 1 of 1 "Resize control"'),
          "mod-screens-undo": check_screens(r'\(mod\), 23 controls.*; step 1 of 2 "Move control"'),
          "mod-screens-text": check_screens(r"\(game\), 23 controls.* text c<04>Typed;", 1),
          "mod-screens-hide": check_screens(r'\(mod\).* 28 "gluMain-6" \[0,370,160,20\] hidden'),
          "mod-screens-copy": check_screens(r'gluLoad\.ui\.json \(mod\).* selected FLCBTN -2 "gluLoad-100".* text .*ollections; .*"Paste control"'),
          "mod-screens-copy-fast": check_screens(r"gluMain\.ui\.json \(game\)"),
          "mod-screens-copy-text": check_screens(r'selected FLCBTN 28 "gluMain-6".* text .*ollections; step 2 of 2 "Change text"'),
          "mod-screens-add": check_screens(r'\(mod\), 24 controls.* LTEXT -2 "gluMain-100" \[240,228,160,24\] text Text'),
          "mod-screens-picture": check_screens(r'\(mod\).* 12 pictures.* RECT 13 "glue\\mainmenu\\pcredit\.(?i:dds)"'),
          "mod-screens-replace": lambda o: check_screens(r'\(game\).* RECT 13 "glue\\mainmenu\\Lock\.dds"')(o) or (None if "Replaced glue\\mainmenu\\Lock.dds" in o else "no message Replaced"),
          "mod-screens-number": check_screens(r'"gluMain-6" \[2,380,160,20\].*"Move control"'),
          "mod-screens-order": check_screens(r'"gluMain-6" .*; step 1 of 1 "Bring forward"; place 13\b'),
          "mod-screens-menu": check_screens(r"\(game\), 23 controls"),
          "mod-screens-menu-empty": check_screens(r"\(game\), 23 controls"),
          "mod-screens-role": check_screens(r'\(mod\), 23 controls.*FLCBTN 28 "gluMain-100".* step 2 of 2 "Change ID"; place 22; added\b', 1),
          "mod-screens-role-undo": check_screens(r'24 controls.*FLCBTN -2 "gluMain-100".* step 1 of 2 .*; added\b'),
          "mod-screens-role-none": check_screens(r'24 controls.*FLCBTN 900 "gluMain-100".* step 4 of 4 "Change ID"; place 23; added\b'),
          "mod-screens-role-wheel": check_screens(r'24 controls.*FLCBTN 900 "gluMain-100".* step 2 of 2 "Change ID"; place 23; added\b'),
          "mod-screens-delete": check_screens(r'\(mod\), 23 controls.* 28 "gluMain-6" \[0,370,160,20\] hidden.*; step 1 of 1 "Hide control"'),
          "mod-screens-cut": check_screens(r'\(mod\), 24 controls.* selected FLCBTN -2 "gluMain-100".*; step 2 of 2 "Paste control"'),
          "mod-screens-role-back": check_screens(r'\(mod\), 24 controls.* 28 "gluMain-6" \[10,370,160,20\] text .*; step 4 of 4 "Change ID"; place 9\s*$'),
          "mod-screens-role-delete": check_screens(r'\(mod\), 23 controls.* 28 "gluMain-6" \[0,370,160,20\] text .*; step 3 of 3 "Delete control"; place 9\s*$'),
          "mod-screens-part": check_screens(r'\(game\), 23 controls.* selected (FLC|HOTBOX|TEXTBOX) .*; step 0 of 0'),
          "mod-screens-missing": check_screens(r'\(mod\), 2 controls.*; 22 of the game not there'),
          "mod-screens-start": lambda o: None if 'box: "Mod problems": Cancel' in o and "gluMain.ui.json: 22 controls of the game are missing" in o else "not the question with the screen",
          "mod-screens-start-anyway": lambda o: None if 'box: "Mod problems": Start' in o and "command mod.start: ran (yes): Starting the mod" in o else "Start does not start it",
          "mod-screens-role-again": check_screens(r'\(mod\), 23 controls.* selected RECT 13 "[^"]*Lock\.dds" .*; added'),
          "mod-screens-role-again-delete": check_screens(r'\(mod\), 23 controls.* selected RECT 13 "[^"]*Lock\.dds" .*"Delete control"; place \d+\s*$'),
          "mod-screens-role-previous": check_screens(r'\(mod\), 23 controls.* selected RECT 13 "[^"]*Lock\.dds" .*; step 4 of 4 "Previous version".*; added'),
          "mod-screens-role-reset-previous": check_screens(r'\(mod\), 23 controls.* selected RECT 13 "[^"]*Lock\.dds" .*; step 4 of 4 "Previous version".*; added'),
          "mod-screens-role-picture-undo": check_screens(r'\(mod\), 24 controls.* selected RECT -\d+ "[^"]*Lock\.dds" .*; step 1 of 2 .*; added'),
          "mod-screens-role-try": lambda o: "a warning while the wheel turns" if "of the game not there" in o else check_screens(r'\(mod\), 24 controls.* selected FLCBTN -2 ')(o),
          "mod-screens-role-reset": check_screens(r'\(game\), 23 controls.* 28 "gluMain-6" \[0,370,160,20\] text .*ollections; step 4 of 4 "Reset screen"'),
          "mod-screens-missing-back": check_screens(r'\(mod\), 24 controls, HD, \d+ pictures, \d+ missing; step 1 of 1 "Restore controls"'),
          "mod-screens-copy-undo": check_screens(r'selected RECT 7 "[^"]*pCredit\.dds".*; step 0 of 2; place \d+\s*$'),
          "mod-screens-order-edge": check_screens(r'"gluMain-6" .*; step 1 of 1 "Send backward"; place 1\b'),
          "mod-screens-back": check_screens(r'"gluMain-6" .*; step 1 of 1 "Move control"'),
          "mod-screens-picture-wheel": check_screens(r'RECT 13 "glue\\mainmenu\\pintro\.(?i:dds)".*; step 1 of 1 "Change picture"'),
          "mod-screens-wheel-undo": check_screens(r'"gluMain-6" \[0,370,160,20\].*; step 0 of 1'),
          "mod-screens-to-files": lambda o: None if re.search(r'state: files: .*selected "[^"]*Lock\.DDS"', o, re.I) else "not the file of the picture",
          "mod-screens-to-campaign": lambda o: None if "state: campaign: " in o else "not the Campaign page",
          "mod-screens-reset": check_screens(r'\(game\), 23 controls.*\[0,370,160,20\].*; step 2 of 2 "Reset screen"', 0),
          "mod-files-tree": lambda o: None if re.search(r"files: .*; 2 open folders", o) else "no two open folders",
          "mod-files-chk": lambda o: None if re.search(r"^click 680,188: 296 units, .*Opened scenario\.chk", o, re.M) else "the map file did not open", "map-reopen-format": check_reopen_format,
          "map-reopen-menu": check_reopen_menu, "newpage-format": check_newpage_format, "map-saveas-tab": check_saveas_tab, "map-undo-midstroke": check_undo_midstroke,
          "map-undo-saved": check_undo_saved, "map-undo-selection": check_undo_selection, "map-props-typing-undo": check_props_typing_undo,
          "dialog-screenshot": check_screenshot_dialog,
          "feedback-window-picture": lambda o: None if re.search(r"^window picture: taken \d+x\d+, (\d\d+) colors", o, re.M)
          else "no window picture of several colors",
          "map-dialog-resize": check_resize_dialog, "map-dialog-resize-drag": check_resize_drag, "map-dialog-resize-keys": check_resize_keys,
          "map-resize-apply": check_resize_apply, "map-resize-undo": check_resize_undo,
          "data-map-undo": check_data_map_undo, "data-map-undo-history": check_data_map_history, "data-value-insert": check_value_insert, "update-release-older": check_release_older,
          "update-release-token": check_release_token, "update-release-drafts": check_release_drafts, "html-view": check_html_view, "html-view-light": check_html_view, "html-view-long": check_html_long,
          "changelog": check_changelog, "changelog-light": check_changelog, "changelog-offline": check_changelog_offline,
          "update-topbar": check_update_topbar, "update-ask": check_update_ask, "update-ask-download": check_update_ask, "changelog-links": check_changelog_links,
          "newpage-noback": expect_ui(2, [
              ("a click where Back was closed the page (Back is there)", lambda u: u[0][1]["page"] == "new"),
              ("Esc did not close the New page", lambda u: u[1][1]["page"] == "start")]),
          "project-newproject": lambda output: expect_ui(6, [
              ("File > New (Ctrl+N) did not show the start page with a project open", lambda u: u[0][1]["page"] == "start"),
              ("the EUD map card did not show the New page", lambda u: u[1][1]["page"] == "new" and u[1][1]["new"] == "eud"),
              ("Create did not make the project in a tab of its own", lambda u: u[5][1]["page"] == "map" and u[5][1]["tabs"] == "2/2"
               and u[5][1]["project"] == "yes")])(output) or (
              None if re.search(r"Created the project .* in .*project-newproject-", output) else "the project is not in the folder typed"),
          "project-newpage-esc": expect_ui(6, [
              ("Ctrl+N did not show the start page", lambda u: u[0][1]["page"] == "start"),
              ("Esc did not close the start page", lambda u: u[1][1]["page"] == "map"),
              ("the tabs' + did not show the start page", lambda u: u[2][1]["page"] == "start"),
              ("Esc did not close the start page", lambda u: u[3][1]["page"] == "map"),
              ("Ctrl+Shift+N did not show the New page", lambda u: u[4][1]["page"] == "new" and u[4][1]["new"] == "eud"),
              ("Esc did not close the New page", lambda u: u[5][1]["page"] == "map" and u[5][1]["tabs"] == "1/1")]),
          "map-sidebar-resize": expect_ui(7, [
              ("no width cursor over the left side bar's edge", lambda u: u[0][1]["cursor"] == "width"),
              ("the drag did not make the left side bar 60 px wider", lambda u: u[1][1]["left"] == "340" and u[1][1]["right"] == "280"),
              ("no width cursor over the right side bar's edge", lambda u: u[2][1]["cursor"] == "width"),
              ("the drag did not make the right side bar 60 px wider", lambda u: u[3][1]["right"] == "340" and u[3][1]["left"] == "340"),
              ("the left side bar is not at most 640 px", lambda u: u[4][1]["left"] == "640"),
              ("the left side bar is not at least 200 px", lambda u: u[5][1]["left"] == "200"),
              ("the width cursor over the map", lambda u: u[6][1]["cursor"] != "width")]),
          "map-start-over-map": lambda output: expect_ui(4, [
              ("Ctrl+N did not show the start page over the map", lambda u: u[1][1]["page"] == "start"),
              ("Esc did not close the start page", lambda u: u[3][1]["page"] == "map")])(output) or (
              None if re.search(r"^key Del: 58 units", output, re.M) else "Del deleted units of the map under the start page"),
          "project-open-new": check_new_project_in("project-open-new", 7, {
              0: ("File > Open did not open the project", lambda d: d["project"] == "yes" and d["tabs"] == "1/1"),
              1: ("File > New project (Ctrl+N) did not show the start page", lambda d: d["page"] == "start"),
              2: ("the EUD map card did not show the New page", lambda d: d["page"] == "new" and d["new"] == "eud"),
              6: ("the new project is not in a second tab", lambda d: d["tabs"] == "2/2")}),
          "project-triggers-neweud": check_new_project_in("project-triggers-neweud", 5, {
              0: ("Project > New EUD map (Ctrl+Shift+N) in Triggers did not show the New page", lambda d: d["page"] == "new" and d["ws"] == "map"),
              4: ("the new project is not in a second tab", lambda d: d["tabs"] == "2/2")}),
          "project-close-new": check_new_project_in("project-close-new", 8, {
              0: ("the last tab closed in Data did not show the start page in Map", lambda d: d["page"] == "start" and d["ws"] == "map"),
              1: ("the EUD map card did not show the New page", lambda d: d["page"] == "new"),
              2: ("the side bar's Data left the New page", lambda d: d["page"] == "new" and d["ws"] == "map"),
              3: ("Ctrl+2 left the New page", lambda d: d["page"] == "new" and d["ws"] == "map"),
              7: ("the new project is not in the only tab", lambda d: d["tabs"] == "1/1")}),
          "project-newpage-locked": expect_ui(9, [
              ("Ctrl+Shift+N did not show the New page", lambda u: u[0][1]["page"] == "new"),
              ("the side bar's Data left the New page", lambda u: u[1][1]["page"] == "new" and u[1][1]["ws"] == "map"),
              ("Ctrl+2 left the New page", lambda u: u[2][1]["page"] == "new" and u[2][1]["ws"] == "map"),
              ("Ctrl+3 left the New page", lambda u: u[3][1]["page"] == "new" and u[3][1]["ws"] == "map"),
              ("Esc did not close the New page", lambda u: u[4][1]["page"] == "map"),
              ("Ctrl+N did not show the start page", lambda u: u[5][1]["page"] == "start"),
              ("the classic project card did not show the New page", lambda u: u[6][1]["page"] == "new" and u[6][1]["new"] == "classic"),
              ("the side bar's Data left the classic New page", lambda u: u[7][1]["page"] == "new" and u[7][1]["ws"] == "map"),
              ("Esc did not close the classic New page", lambda u: u[8][1]["page"] == "map" and u[8][1]["tabs"] == "1/1")]),
          "project-close-data": expect_ui(1, [("closing the last tab in Data did not show the start page in Map",
                                               lambda u: u[0][1]["page"] == "start" and u[0][1]["ws"] == "map")]),
          "project-close-triggers": expect_ui(1, [("closing the last tab in Triggers did not show the start page in Map",
                                                   lambda u: u[0][1]["page"] == "start" and u[0][1]["ws"] == "map")]),
          "project-close-briefing": expect_ui(1, [("closing the last tab in Briefing did not show the start page in Map",
                                                   lambda u: u[0][1]["page"] == "start" and u[0][1]["ws"] == "map")]),
          "map-close-project-data": expect_ui(2, [
              ("Ctrl+2 did not show the project's Data", lambda u: u[0][1]["ws"] == "data" and u[0][1]["tabs"] == "2/2"),
              ("the classic map's tab after the project's (closed in Data) does not show its map",
               lambda u: u[1][1]["ws"] == "map" and u[1][1]["page"] == "map" and u[1][1]["tabs"] == "1/1")]),
          "project-edit-data": check_edit_elsewhere("data", {"copy", "paste", "quick"}, "data"),
          "project-edit-triggers": check_edit_elsewhere("triggers", {"cut", "copy", "paste", "dup", "quick"}),
          "map-building-nosnap": check_building_snap(False), "map-building-snap": check_building_snap(True),
          "map-terrain-kind-key": check_terrain_kind_key, "map-isom-select-combine": check_isom_select_combine,
          "map-shape-line-preview": shape_check("line", True, 4), "map-shape-line": shape_check("line", False, 3, message="Painted the line"),
          "map-shape-line-undo": shape_check("line", False, 4, undo=True),
          "map-shape-contour-preview": shape_check("contour", True, 4), "map-shape-contour": shape_check("contour", False, 3, message="Filled the contour"),
          "map-shape-polygon-preview": shape_check("polygon", True, 6), "map-shape-polygon": shape_check("polygon", False, 6, message="Filled the polygon"),
          "map-shape-polygon-esc": shape_check("polygon", False, 7, cancel=True),
          "map-shape-tile-line": shape_check("line", False, 3, message="Placed"),
          "map-shape-line-click": shape_check("line", False, 3, message="Painted the line"),
          "map-shape-polygon-mode": lambda output: expect(output, 7, [
              ("the polygon had no 2 points before the mode changed", lambda s: s[3]["shape"].startswith("polygon/2/")),
              ("the polygon went on after the mode changed", lambda s: s[6]["shape"].startswith("polygon/1/") and s[6]["terrain"] == s[1]["terrain"])]),
          "map-overlay-toggles": check_overlay_toggles, "map-find-command": check_find_command, "map-find-command-list": check_find_command_list, "map-loading-view": check_loading_view, "data-columns-group": check_columns_group, "data-flags-decimal": check_flags_decimal,
          "data-form-to-string": quick_check("strings 1:", "a click on the jump icon after the pencil"),
          "data-quick-armor": quick_check("damage table armor 8;", "eight clicks on More armor"),
          "data-quick-toggle": quick_check("no changed values; 8 undo steps", "eight clicks on Shield enable"),
          "map-quick-arrow": quick_check(" brush=10x10", "the square, then eight clicks on the size's up arrow"),
          "data-turn-nohandle": check_no_still_handles, "data-range-handles": check_range_handles,
          "map-location-inverted": check_location_inverted,
          "map-props-caret": check_caret_lines(2), "data-text-caret": check_caret_lines(2),
          "files-double-click": check_double_click_rows(('selected "sound\\bullet\\dragbull.wav"', 'selected "sound\\bullet\\laserb.wav"'),
                                                        '1 plays, last "sound\\bullet\\laserb.wav"'),
          "data-sfx-double-click": check_double_click_rows(("list entry 3;", "list entry 5;"), '1 plays, last "sfx 5"'), "data-picker-typing": check_picker_typing,
          "project-player-turret-idle": check_player_follows(298, 296, 72), "project-player-scourge-air": check_player_follows(1, 0, 72),
          "project-player-turret-death": check_player_count(334, 1, 6),
          "data-player-dragoon-attack": check_player_bullets(110, [(t, t + 6, 57, 57) for t in (8, 32, 62, 92)]),
          "data-player-marine-attack": check_player_bullets(70, [(t, t, 45, 45) for t in (3, 16, 31, 46, 61)]),
          "data-player-goliath-missiles": check_player_bullets(60, [(t, t + 10, 49, 49) for t in (1, 1, 23, 23, 45, 45)]),
          "data-player-turret-missile": check_player_bullets(40, [(1, 14, 68, 68), (16, 29, 68, 68), (31, None, None, None)]),
          "data-player-zealot-melee": check_player_bullets(60, []),
          "project-form-2560": check_data_form("two columns"), "project-form-2560-scale15": check_data_form("two columns"),
          "project-form-1600": check_data_form("two columns"), "project-form-1600-weapon": check_data_form("two columns"),
          "project-form-1600-image": check_data_form("two columns"), "project-form-2560-scale2": check_data_form("two columns"),
          "project-form-1600-scale2": check_data_form("one column")}


HELP_PAGES = ["index", "getting-started", "map-view", "files", "program-options", "keyboard-shortcuts", "map-objects", "overlays",
              "symmetry-copies", "terrain-mirror", "remix-brush", "learned-terrain", "map-checks", "area-measurement",
              "values-and-units", "units-dat", "weapons-dat", "upgrades-dat", "techdata-dat", "flingy-dat", "sprites-dat",
              "images-dat", "sfxdata-dat", "portdata-dat", "orders-dat", "requirements-and-button-sets", "iscript-bin", "map-data",
              "classic-triggers", "dynamic-triggers", "eud-triggers", "trigger-variables", "trigger-checks", "trigger-behavior", "briefing", "assets",
              "map-settings", "eud-projects", "ai-scripts", "ai-script-blocks", "cunit", "corder", "cbullet", "cflingy", "cthingy", "csprite", "cimage",
              "credits"]  # (website/help/index.html's order)
# The index's groups: each group's heading, as a row of its own (no topic) before its first page. (A group of one page
# with the group's name has no heading row: Briefing, Assets.)
HELP_GROUPS = [("Start here", "getting-started"), ("Map", "map-objects"), ("Data", "values-and-units"),
               ("Triggers", "classic-triggers"), ("Properties", "map-settings"), ("Project", "eud-projects"),
               ("AI Scripts", "ai-scripts"), ("Reference", "cunit")]


def help_lines(output):
    """The help window's lines (sdl_help.inc: sdlHelpShotLines): its page and place, the scroll, the list's rows, the
    buttons, the links; None when there are none."""
    m = re.search(r'^help: the window opened (\d+) times, page (\S+), place "(.*?)", title "(.*?)"\s*$', output, re.M)
    if not m:
        return None
    h = {"opened": int(m.group(1)), "page": m.group(2), "place": m.group(3), "title": m.group(4)}
    m = re.search(r"^help: the place is at (-?\d+) px, the page scrolled to (\d+) px \(of (\d+)\)\s*$", output, re.M)
    h["at"], h["scroll"], h["max"] = (int(m.group(1)), int(m.group(2)), int(m.group(3))) if m else (None, None, None)
    m = re.search(r"^help: laid out (\d+) x (\d+) px, online (\S+)\s*$", output, re.M)
    h["height"], h["online"] = (int(m.group(2)), m.group(3)) if m else (0, "")
    m = re.search(r"^help: list of (\d+) rows \((search|pages)\), selected (-?\d+)\s*$", output, re.M)
    h["rows"], h["list"], h["selected"] = (int(m.group(1)), m.group(2), int(m.group(3))) if m else (0, "", -1)
    h["row"] = re.findall(r'^help: row \d+ "(.*?)" ?(\S*)\s*$', output, re.M)  # (a group's heading: no topic)
    m = re.search(r'^help: buttons (.*?); feedback names "(.*?)"\s*$', output, re.M)
    h["buttons"], h["feedback"] = (m.group(1), m.group(2)) if m else ("", "")
    m = re.search(r"^help: (\d+) links to help pages, (\d+) to other places\s*$", output, re.M)
    h["links"] = int(m.group(1)) if m else 0
    return h


def check_help_page(page, place, title, opened=None, rows="pages"):
    """None when the help window shows `page` at `place` (scrolled to its heading, or as far as the page goes), with
    the list of the pages (each page of website/help/index.html in its order, the page's row selected) or the search's
    list, its buttons, and the page's online address."""
    def check(output):
        h = help_lines(output)
        if not h:
            return "no help window lines"
        if opened is not None and h["opened"] != opened:
            return f"the window opened {h['opened']} times, not {opened}"
        if (h["page"], h["place"], h["title"]) != (page, place, title):
            return f"the window shows {h['page']}#{h['place']} \"{h['title']}\", not {page}#{place} \"{title}\""
        if h["height"] < 200:
            return f"the page is laid out {h['height']} px high"
        if place:
            if h["at"] is None or h["at"] < 0:
                return f"the place {place} is not on the page"
            if not (abs(h["scroll"] - max(0, h["at"] - 8)) <= 2 or h["scroll"] == h["max"]):
                return f"the page is at {h['scroll']} px, not at its place ({h['at']} px)"
        if h["online"] != "https://stardraft.app/help/" + page + ".html" + ("#" + place if place else ""):
            return f"the online address is {h['online']}"
        if h["list"] != rows:
            return f"the list has the {h['list']}, not the {rows}"
        if rows == "pages":
            # The pages' rows, and under the shown page's row its headings (h2 and h3), as on the web.
            pages = [t for _, t in h["row"] if t and "#" not in t]
            if pages != HELP_PAGES:
                return f"the list's pages are {pages}"
            groups = [(h["row"][k][0], h["row"][k + 1][1]) for k in range(len(h["row"]) - 1) if not h["row"][k][1]]
            if groups != HELP_GROUPS:
                return f"the list's groups are {groups}"
            topics = [t for _, t in h["row"]]
            at = topics.index(page)
            heads = []
            for t in topics[at + 1:]:
                if not t.startswith(page + "#"):
                    break
                heads.append(t)
            if len(topics) != len(HELP_PAGES) + len(HELP_GROUPS) + len(heads) or (page != "index" and not heads):
                return f"the list has {len(topics) - len(HELP_PAGES) - len(HELP_GROUPS)} heading rows, {len(heads)} under {page}"
            want = topics.index(page + "#" + place) if place and page + "#" + place in topics else at
            if h["row"][0][0] != "Contents" or h["selected"] != want:
                return f"the first row is \"{h['row'][0][0]}\", the row {h['selected']} is selected (not {want})"
        if "Send feedback about this page" not in h["buttons"] or "Open in browser" not in h["buttons"]:
            return f"the buttons are {h['buttons']}"
        if h["feedback"] != "Help page: " + title:
            return f"the feedback names \"{h['feedback']}\""
        if h["links"] < 1:
            return "the page has no links to other help pages"
        return None
    return check


def check_help_search(output):
    """None when the search for "cooldown" lists weapons.dat's Weapon cooldown first."""
    h = help_lines(output)
    if not h:
        return "no help window lines"
    if h["list"] != "search" or not h["row"] or h["row"][0] != ("Weapon cooldown", "weapons-dat#weapon-cooldown"):
        return f"the search's list: {h['list']}, {h['row'][:3]}"
    return None


def check_help_links(output):
    """None when --check helplinks has its six lines, each (yes)."""
    lines = [x for x in output.splitlines() if x.startswith("helplinks: ")]
    if len(lines) != 6 or not all(x.rstrip().endswith("(yes)") for x in lines):
        return f"--check helplinks: {lines}"
    return None


def check_converted(want):
    """None when the Data form (--check dataform) shows each field of `want` ({field: (raw, shown)}) with its converted
    value after the raw value."""
    def check(output):
        got = {f: (int(r), s) for f, r, s in re.findall(r'^form value: (.+?) raw (\d+), shown "(.*?)"\s*$', output, re.M)}
        for field, value in want.items():
            if got.get(field) != value:
                return f"{field}: {got.get(field)}, not {value}"
        return None
    return check


def custom_steps(output):
    """Each input and its state line's fields, in order: [(input, {name: value})]."""
    return [(inp, dict((k, v.strip('"')) for k, v in STATE_FIELD.findall(st))) for inp, st in states(output)]


def check_custom_terrain(output):
    """map-custom-terrain: the selection with Shift and Ctrl, Save as custom terrain and its Replace question, the list's
    rows, the placing of exactly its tiles, Undo, the quick picker, Rename and Delete (the files on the disk)."""
    steps = custom_steps(output)
    if len(steps) < 30:
        return f"{len(steps)} input lines, not 30 or more (the program stopped?)"
    by = lambda name, k=0: [f for i, f in steps if i == name][k]
    drag, shift, ctrl = by("drag 520,640-560,660"), by("click 600,700:Shift"), by("click 540,650:Ctrl")
    if drag.get("kind") != "custom":
        return f"the strip's choice is {drag.get('kind')}, not custom"
    n = int(drag.get("tselcount", 0))
    if n != 28 or int(shift.get("tselcount", 0)) != n + 1 or int(ctrl.get("tselcount", 0)) != n:
        return f"the selection: {n} tiles, after Shift+click {shift.get('tselcount')}, after Ctrl+click {ctrl.get('tselcount')} (not 28, 29, 28)"
    saves = [f for i, f in steps if i == "click 540,655:Menu8"]
    if len(saves) != 5 or saves[0].get("customfiles") != "Test_Bridges_Left:28":
        return f"the first save: files {saves[0].get('customfiles') if saves else '-'}, not Test_Bridges_Left:28"
    if 'box: "Save as custom terrain": &Replace' not in output or saves[1].get("customfiles") != "Test_Bridges_Left:28":
        return "the second save of the same name did not ask Replace? (or it made a second file)"
    rows = "Plain=Plain|Test_Bridges_Left=Test_Bridges_Left|Test_Bridges_Right=Test_Bridges_Right|Test_Ramp=Test_Ramp"
    if saves[4].get("customrows") != rows or saves[4].get("customshown") != "yes":
        return f"the list's rows: {saves[4].get('customrows')} (shown: {saves[4].get('customshown')}), not {rows}"
    cut, pick, place, undo = by("key Ctrl+X"), by("click custom=Test_Bridges_Left"), by("click 900,800"), by("key Ctrl+Z")
    if pick.get("custombrush") != "Test_Bridges_Left" or "(13 x 10, 28 tiles)" not in output:
        return f"a click on Left: the brush is {pick.get('custombrush')}, not Test_Bridges_Left of 13 x 10 with 28 tiles"
    if not re.search(r"^click 900,800: .*: Placed 28 tiles\r?$", output, re.M) or place.get("terrain") == cut.get("terrain"):
        return "the click did not place exactly the 28 tiles of the custom terrain (on null tiles: each one changes)"
    if undo.get("terrain") != cut.get("terrain"):
        return "Ctrl+Z did not take the placed tiles back"
    quick = [f for i, f in steps if i == "key Enter"][5]
    if quick.get("custombrush") != "Test_Bridges_Right":
        return f"the quick picker's pick: {quick.get('custombrush')}, not Test_Bridges_Right"
    renamed, deleted = by("click custom=Plain:Menu0"), by("click custom=Test_Ramp:Menu1")
    if renamed.get("customfiles") != "Renamed:28|Test_Bridges_Left:28|Test_Bridges_Right:28|Test_Ramp:28":
        return f"after Rename: files {renamed.get('customfiles')}"
    if 'box: "Delete custom terrain": &Delete' not in output:
        return "Delete did not ask first"
    if deleted.get("customfiles") != "Renamed:28|Test_Bridges_Left:28|Test_Bridges_Right:28" or "Ramp" in deleted.get("customrows", ""):
        return f"after Delete: files {deleted.get('customfiles')}, rows {deleted.get('customrows')} (Test_Ramp is there)"
    return None


def check_game_view_menu(on):
    """None when In-game view was on, and is `on` (the console on the map, the check in the View menu) after the last input."""
    def check(output):
        shown = [x != "-" for x in re.findall(r" gameconsole=(\S+)", output)]
        menu = [x == "on" for x in re.findall(r"^menubar shown: In-game view (on|off)", output, re.M)]
        return None if shown and shown[0] and shown[-1] == on and menu == [on] else f"In-game view: on the map {shown}, checked in the menu {menu}"
    return check


def check_custom_other_tileset(output):
    """map-custom-other-tileset: the custom terrain saved on Space Platform is not in Ash World's list (nor its files)."""
    steps = custom_steps(output)
    saved = [f for i, f in steps if i == "click 540,655:Menu8"]
    if not saved or not saved[0].get("customfiles", "").startswith("Platform_Piece:") or saved[0].get("customrows") != "Platform_Piece=Platform_Piece":
        return f"the save on Bottleneck: files {saved[0].get('customfiles') if saved else '-'}, rows {saved[0].get('customrows') if saved else '-'}"
    last = steps[-1][1]
    if not last.get("map", "").startswith("Ash World") and "map: Ash World" not in output:
        return "Volcanis (Ash World) did not open"
    if last.get("customfiles") or last.get("customrows") or last.get("kind") != "custom" or last.get("customshown") != "yes":
        return f"Ash World's Custom list: rows {last.get('customrows')!r}, files {last.get('customfiles')!r}, kind {last.get('kind')} (not empty)"
    return None


# Nonmodal symmetry controls: immediate settings, live map input, toggle and document close.
CASES.append(('symmetry-options-panel',['--dialog','symmetry-options','--check','symmetry-options'],'map'))
def check_panel(s):
 return None if 'symmetry-options: 17 checks, 0 failed' in s else 'quick controls failed'
def check_menu(row, *lines):  # the selected row, and the texts of the rows (the empty ones are left out)
    def check(output):
        got = re.findall(r"^  line (\d+): (.*)$", output[output.rfind("text menu row"):], re.M)
        at = re.findall(r"text menu row (-?\d+)", output)
        want = [(str(k), t) for k, t in lines]
        return None if at and at[-1] == str(row) and [(k, t.strip()) for k, t in got] == want else f"row {at[-1:]}, lines {got}"
    return check


def check_card(selected, *buttons):  # the place that is selected (0: none), and (place, words of its line) of each button
    def check(output):
        shown = output[output.rfind("command card units"):]
        got = re.findall(r"^  place (\d)(\*?): (.*)$", shown, re.M)
        at = [int(p) for p, star, _ in got if star]
        ok = [int(p) for p, _, _ in got] == [p for p, _ in buttons] and all(w in t for (_, _, t), (_, w) in zip(got, buttons)) and at == ([selected] if selected else [])
        return None if ok else f"the card: {got}"
    return check


HERO = {1: "game 1,228,", 2: "Dig for gold", 3: "Heal", 5: "Secret", 9: "More"}


def hero_card(selected, **changes):  # HERO with p<place>="words" changed (None: gone)
    card = {**HERO, **{int(k[1:]): v for k, v in changes.items()}}
    return check_card(selected, *sorted((p, w) for p, w in card.items() if w))


CHECKS.update({
    "cards-new": hero_card(4, p4="Fire"),
    "cards-drag": hero_card(7, p3=None, p7="Heal"),
    "cards-swap": hero_card(2, p2="Heal", p3="Dig for gold"),
    "cards-wheel": hero_card(3, p3='key "x"'),
    "cards-pick-game": hero_card(9, p9="game "),
    "cards-copy-unit": lambda o: None if re.search(r"command card units 0\r?\n(  place \d: icon \d+ key \"\" gray game .*\r?\n?){5,}", o) else "the marine's buttons are not in the card",
    "cards-delete": hero_card(0, p3=None),
    "cards-duplicate": hero_card(4, p4="Heal"),
    "cards-undo": hero_card(3),
    "cards-cost": hero_card(3, p3="minerals 50"),
    "cards-target": hero_card(3, p3="target place"),
})
SHOP_LINES = [(0, "<03>Shop: <04>{gold}<03> gold"), (2, "Marine: 50 gold"), (3, "Medic: 75 gold  <05>{stock} left"), (4, "More"), (5, "Close")]
CHECKS.update({
    "menus-type": check_menu(3, SHOP_LINES[0], (2, "Marine: 50 gold now"), (3, "Firebat"), (4, "Medic: 75 gold  <05>{stock} left"), (5, "More"), (6, "Close")),
    "menus-below": check_menu(7, *SHOP_LINES, (7, "Below")),
    "menus-back": check_menu(2, *SHOP_LINES),
    "menus-undo": check_menu(2, *SHOP_LINES),
    "menus-enter-undo": check_menu(2, *SHOP_LINES),
    "menus-undo-focus": lambda o: None if re.search(r"text menu row 2\b.*?line 2: Marine: 50 goldX", o, re.S) else "the caret did not go with Undo",
})


CHECKS.update(timeline_checks())
CHECKS['symmetry-options-panel']=check_panel
# The outlines' colors with symmetry: the brush white, its copies grey (Erase: red, a duller red); every copy has one.
CASES.append(('outline-colors', ['--check', 'outlines'], 'map'))
def check_outline_colors(s):
    lines = [l for l in s.splitlines() if l.startswith('outlines: ')]
    if len(lines) != 5:
        return f'{len(lines)} outline lines, not 5'
    wrong = [l for l in lines if not l.endswith('(yes)')]
    return wrong[0] if wrong else None
CHECKS['outline-colors'] = check_outline_colors
# (the Symmetry options card over the map: All copies' Default terrain grid, Selected copy's terrain grid and Place this copy)
SCRIPTS['symmetry_options_live']='history\nkey Alt+1\ncommand mode.symmetry.options\nwait 200\nclick 788,437\nclick 843,283\nclick 723,245\nclick 723,245\nclick 1000,800\nwait 200\nclick 740,437\ncommand mode.symmetry.options\nwait 200\ncommand mode.symmetry.options\nwait 200\nhistory\nclick 1000,800\nclick 160,43\nwait 200\n'
CASES.append(('symmetry-options-live',['--settings','{symmetrystartsettings}','--script','{script:symmetry_options_live}','--check','menus'],'map'))
def check_live(s):
 import re
 before_command = s.split('command mode.symmetry.options:', 1)[0]
 if 'symmetry-options: opened' in before_command:return 'a saved visibility flag opened Symmetry Options at startup'
 if s.count('symmetry-options: opened')!=2:return 'toggle did not reopen the nonmodal panel'
 if len(re.findall('symmetry-options: applied',s))<4:return 'live control changes did not apply'
 if 'enabled=0' not in s:return 'copy checkbox was not applied'
 states=re.findall(r'history: (\d+) done, (\d+) to redo, map ([0-9a-f]+)',s)
 return None if len(states)==2 and states[0]==states[1] else 'quick options changed the map or undo history'
CHECKS['symmetry-options-live']=check_live


CASES.append(("symmetry-source-profiles",["--check","symmetry-source-profiles"],"map"))
def check_source_profiles(output):
    return None if re.search(r"symmetry-source-profiles: [1-9]\d* checks, 0 failed",output) else "source profiles did not pass"
CHECKS["symmetry-source-profiles"]=check_source_profiles

CHECKS.update({
    "map-paste-objects-installation": lambda o: None if re.search(r"pasteobjects: done, [1-9]\d* doors", o) else "no door or trap was pasted",
    "map-paste-objects-space": lambda o: None if "pasteobjects: done" in o else "the check did not run to its end",
    "map-drag-keys": lambda o: None if "dragkeys: done" in o else "the check did not run to its end",
    "map-place-keys-units": lambda o: expect(o, 4, [
        ("a click placed a unit on another one", lambda s: s[1]["units"] == s[0]["units"] + 1 and s[2]["units"] == s[1]["units"]),
        ("Shift+click placed no unit on the other one", lambda s: s[3]["units"] == s[2]["units"] + 1)]),
    "map-place-keys-doodads": lambda o: expect(o, 4, [
        ("Shift+click placed no doodad where it does not fit", lambda s: s[1]["doodads"] == s[0]["doodads"] + 1),
        ("Shift+Ctrl+click did not make the doodad terrain", lambda s: s[2]["doodads"] == s[1]["doodads"] and s[2]["terrain"] != s[1]["terrain"]),
        ("one Undo did not take it back", lambda s: s[3]["doodads"] == s[1]["doodads"] and s[3]["terrain"] == s[1]["terrain"])]),
    "map-place-keys-locations": lambda o: expect(o, 3, [
        ("a drag did not snap to the grid", lambda s: all(v % 32 == 0 for v in location_box(s[0]))),
        ("Ctrl+drag did snap to the grid", lambda s: any(v % 32 for v in location_box(s[1]))),
        ("Shift+drag did not snap to the grid", lambda s: all(v % 32 == 0 for v in location_box(s[2])))]) or (
            None if "inverted" not in o.split("drag 700,640")[1].splitlines()[0] and "(inverted: it holds air units only)" in o
            else "Shift alone does not make the inverted location"),
    "map-tiles-add": lambda o: expect(o, 6, [
        ("the click in the list picked no tile", lambda s: s[0]["tilepicked"] == "40"),
        ("Ctrl+click did not pick the map's tile", lambda s: s[1]["tilepicked"] == s[1]["tile"])]) or (
            None if o.count("selected: Selected 2 tiles: the Brush") == 2 and o.count("selected: Selected 3 tiles: the Brush") == 1 else "Ctrl+click did not add the map's tile once"),
    "map-custom-spray": lambda o: (lambda s: None if len(s) > 8 and s[-6][1]["custompicks"] == "2" and s[-5][1]["terrain"] != s[-6][1]["terrain"]
                                   and s[-4][1]["terrain"] == s[-5][1]["terrain"] and int(s[-3][1]["customsprayed"]) >= 1
                                   and s[-3][1]["terrain"] != s[-4][1]["terrain"] and s[-2][1]["terrain"] == s[-4][1]["terrain"]
                                   and s[-1][1]["custompicks"] == "1" else f"the spray of two custom terrains: {[(i, d['custompicks'], d['customsprayed'], d['terrain']) for i, d in s[-7:]]}")(custom_steps(o)),
    "map-custom-names": lambda o: (lambda s: None if len(s) > 9 and s[-5][1]["customrows"] == "BB=BB|CC=CC|AA=AA"
                                   and [d["customnames"] for _, d in s[-5:]] == ["yes", "no", "no", "no", "yes"]
                                   else f"the order by size, then Names off and on: {[(i, d['customrows'], d['customnames']) for i, d in s[-5:]]}")(custom_steps(o)),
    "map-gameview-zoom": check_game_view_menu(False), "map-gameview-pan": check_game_view_menu(True),
    "cmbw-gameview-tab": lambda o: (lambda s: None if [d["gameconsole"] != "-" for _, d in s] == [False, True, False]
                                    else f"In-game view for each step: {[(i, d['gameconsole']) for i, d in s]}")(custom_steps(o)),
    "cmbw-gameview": lambda o: (lambda s: None if len(s) == 1 and s[0][1]["gameconsole"] in ("t", "z", "p", "a", "b") and s[0][1]["consoleparts"] == "1"
                                else f"the mod's console: {[(d['gameconsole'], d['consoleparts']) for _, d in s]}")(custom_steps(o)),
    "map-gameview": lambda o: (lambda s: None if len(s) == 5 and s[0][1]["gameconsole"] in ("t", "z", "p") and [d["consoleparts"] for _, d in s] == ["3", "0", "3", "3", "1"]
                               else f"the console's picture: {[(d['gameconsole'], d['consoleparts']) for _, d in s]}")(custom_steps(o)),
    "map-tiles-walkable": lambda o: expect(o, 22, [
        ("Fully walkable does not show fewer tiles", lambda s: s[2]["walk"] == "1" and 0 < int(s[2]["tileslisted"]) < int(s[0]["tileslisted"])),
        ("the pattern of the first block is not 1", lambda s: s[6]["walk"] == "5" and s[6]["walkpattern"] == "1"),
        ("the pattern of all blocks does not show the fully walkable tiles", lambda s: s[21]["walkpattern"] == "65535" and
         s[21]["tileslisted"] == s[2]["tileslisted"])]),
    "map-classictrig-ctrl": check_classic_ctrl,
    "map-classictrig-paste-menu": lambda o: None if "menu: Paste" in o and "Pasted the trigger" in o else "the empty space's Paste did not paste the trigger",
    "triggers-paste-menu": lambda o: None if "menu: Paste" in o and "Pasted Timers 2" in o else "the empty space's Paste did not paste the trigger",
    "map-custom-terrain": check_custom_terrain, "map-custom-other-tileset": check_custom_other_tileset,
    "map-solid-brush": check_solid_brush, "map-solid-size3": check_solid_size3, "map-solid-mirror": check_solid_mirror,
    "cmbw-dynamic-menu": lambda o: None if "menu: Hide border variants\n" in o.replace("\r", "") else "the list's menu has no Hide border variants, or it is on",
    "cmbw-dynamic-only": lambda o: None if "menu: Hide border variants (checked)" in o else "the menu's item did not turn Hide border variants on",
    "cmbw-dynamic-pipette": lambda o: None if "Painting High Dirt (Dynamic)" in o else "the pipette did not take the dynamic terrain",
    "cmbw-dynamic-kinds": lambda o: None if solid_steps(o)[-1][2].get("palette") == "65280" else "Isometric did not have the dynamic terrain picked",
    "cmbw-dynamic-kinds-only": lambda o: None if solid_steps(o)[-1][2].get("palette") == "65280" else "Isometric did not have the dynamic terrain picked",
    "cmbw-dynamic-pipette-only": lambda o: None if "Painting High Dirt (selected with Ctrl+click)" in o else "Ctrl+click did not take the dynamic terrain",
    "cmbw-solid-brush": check_cmbw_solid, "map-rect-variants": check_rect_variants(16), "map-terrain-kind-keys": check_terrain_kind_keys, "map-terrain-tools-file": check_terrain_tools("rect"),
    "map-terrain-tools-new": check_terrain_tools("rect"), "map-terrain-tools-computer": check_terrain_tools("iso"), "map-rect-variants-repeat": check_rect_variants_repeat, "cmbw-rect-variants": check_rect_variants(18),
    "help-index": check_help_page("index", "", "StarDraft 2 help"),
    # A right-click menu: "Help on <section>" just before "Report feedback on ...", in its group.
    "dialog-options-rclick": check_help_on("General"),
    "map-help-palette": check_help_on("Isometric"), "map-help-units-palette": check_help_on("Place units"),
    "map-help-minimap": check_help_on("Minimap"), "map-help-tools": check_help_on("Spray"),  # (the Units panel's fourth tool)
    "map-help-terrain-tools": check_help_on("Rectangle"), "map-help-map": check_help_on("The right-click menu"),
    "map-help-panel-tab": check_help_on("Doodads"), "map-help-symmetry": check_help_on("Symmetry"),
    "map-help-brushes": check_help_on("Symmetry"), "map-help-brush-size": check_help_on("Brush shape and size"),
    "map-help-overlays": check_help_on("Overlays"),
    "map-help-triggers-tabs": lambda o: None if re.search(r"^menu: Help on Classic triggers\r?$", o, re.M)
    else "the Triggers page's tabs have no Help on Classic triggers",
    **{n: check_feedback_name(name) for n, (_, name) in FEEDBACK_NAMES.items()},
    "map-help-players-page": lambda o: None if re.search(r"^menu: Help on Players and forces\r?\nmenu: Report feedback on Color \(Player 7\)", o, re.M)
    else "the Players page's menu has no Help on Players and forces and Report feedback on the Players page",
    "help-page": check_help_page("units-dat", "hit-points", "Units (units.dat)"),
    "help-light": check_help_page("getting-started", "", "Getting started"),
    "help-search": check_help_search, "help-links": check_help_links,
    "help-f1-start": check_help_page("index", "", "StarDraft 2 help", opened=1),
    "map-help-quick": check_help_page("units-dat", "sight-range", "Units (units.dat)", opened=1),
    "data-triggers-not": lambda o: None if "1 conditions: cond.not(){cond.always()}" in o else "NOT did not put the condition in a Not block",
    "data-help-f1": check_help_page("units-dat", "sight-range", "Units (units.dat)", opened=1),
    "data-help-icon": check_help_page("units-dat", "hit-points", "Units (units.dat)", opened=1),
    "data-form-units-converted": check_converted({"Hit Points": (10240, "stored as 10240"), "Build Time": (360, "= 15.12 s (fastest)"),
                                                  "Sight Range": (7, "= 224 pixels"), "Supply Required": (2, "= 1 supply")}),
    "data-form-flingy-converted": check_converted({"Speed": (1707, "= 158.761 pixels/s (fastest)"), "Halt Distance": (13616, "= 53.188 pixels"),
                                                   "Turn Radius": (40, "= 1339.286 degrees/s (fastest)")}),
})

# GitHub's answer for the newest release ({release}; /releases/latest, shortened): a release with a download for each
# system, as tools/release.py and the macos-release job make it, indented as GitHub gives it to a request without a
# token (core/releases.inc: compactJson).
RELEASE_DOWNLOAD = "https://github.com/stardraft-editor/stardraft/releases/download/v9.9.9.9/"
RELEASE_DOWNLOADS = {"win32": "StarDraft-9.9.9.9-win64.zip", "darwin": "StarDraft-9.9.9.9-macos-arm64.dmg",
                     "linux": "StarDraft-9.9.9.9-x86_64.AppImage"}
RELEASE_JSON = json.dumps({
    "url": "https://api.github.com/repos/stardraft-editor/stardraft/releases/1",
    "html_url": "https://github.com/stardraft-editor/stardraft/releases/tag/v9.9.9.9", "id": 1,
    "author": {"login": "stardraft-editor", "url": "https://api.github.com/users/stardraft-editor",
               "html_url": "https://github.com/stardraft-editor"},
    "tag_name": "v9.9.9.9", "name": "StarDraft 2 - v9.9.9.9 (build 0123abc)", "draft": False, "prerelease": False,
    "published_at": "2030-01-01T00:00:00Z",
    "assets": [{"url": f"https://api.github.com/repos/stardraft-editor/stardraft/releases/assets/{11 + k}", "name": name,
                "browser_download_url": RELEASE_DOWNLOAD + name} for k, name in enumerate(RELEASE_DOWNLOADS.values())],
    "body": "Release notes",
    # (the notes as GitHub gives them with Accept: application/vnd.github.html+json: the release notes window shows them)
    "body_html": '<div class="markdown-heading"><h2 class="heading-element">Release notes</h2><a id="user-content-what-is-new" class="anchor" '
                 'href="#what-is-new"><svg class="octicon"></svg></a></div><ul><li>The <strong>release notes</strong> window, with '
                 '<code>Install</code></li><li>A link to <a href="https://github.com/stardraft-editor/stardraft/releases/tag/v9.9.9.8">the '
                 'release before</a></li></ul><p>See <a href="https://github.com/stardraft-editor/stardraft/pull/1">the pull request</a> '
                 '\u2014 \ud55c\uad6d\uc5b4 too.</p>'}, indent=2) + "\n"

# The HTML view's test page ({htmlpage}; html-view): each kind of content that GitHub's release notes and the help
# pages have. Its image is HTML_IMAGE (a PNG that write_html_page writes beside it).
HTML_PAGE = """<!doctype html>
<html><head><title>HTML view test</title></head><body>
<h1>StarDraft 2 help</h1>
<p>This page tests the <strong>HTML view</strong>: <em>text</em>, <code>inline code</code> and <a href="https://example.com/start">a link</a>.
A long sentence wraps to the next line when the view is narrow, as a paragraph of a help page does.</p>
<h2 id="a-list">A list</h2>
<ul><li>First item</li><li>Second item, with <a href="second.html">a relative link</a></li><li>Third item<ul><li>A nested item</li></ul></li></ul>
<ol><li>One</li><li>Two</li></ol>
<h2>A table</h2>
<table><tr><th>Unit</th><th>Hit points</th></tr><tr><td>Terran Marine</td><td>40</td></tr><tr><td>Zerg Zergling</td><td>35</td></tr></table>
<h2>Code</h2>
<pre><code>function onPluginStart() {
    SetResources(P1, SetTo, 50, Ore);
}</code></pre>
<h3>An image</h3>
<p><img src="html-view-image.png" alt="A test image"></p>
<blockquote><p>A quote: <a href="https://github.com/stardraft-editor/stardraft">the repository</a>.</p></blockquote>
<hr>
<p><a href="#a-list">Back to the list</a></p>
</body></html>
"""


def write_html_page(path):
    """HTML_PAGE in `path`, and its image beside it (html-view-image.png: 96 x 48, a gradient)."""
    with open(path, "w", encoding="utf-8") as f:
        f.write(HTML_PAGE)
    w, h = 96, 48
    rows = b"".join(b"\0" + bytes(c for x in range(w) for c in (x * 255 // w, y * 255 // h, 160, 255)) for y in range(h))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    png = PNG_SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
    with open(os.path.join(os.path.dirname(path), "html-view-image.png"), "wb") as f:
        f.write(png)

# A release published in 2020 ({releaseold}), before any commit of this build: never newer than this build.
RELEASE_OLD_JSON = json.dumps({
    "url": "https://api.github.com/repos/stardraft-editor/stardraft/releases/0",
    "html_url": "https://github.com/stardraft-editor/stardraft/releases/tag/v0.0.0.1", "id": 0,
    "tag_name": "v0.0.0.1", "name": "StarDraft 2 - v0.0.0.1 (build 0000abc)", "published_at": "2020-01-01T00:00:00Z",
    "assets": [{"url": "https://api.github.com/repos/stardraft-editor/stardraft/releases/assets/1", "name": name,
                "browser_download_url": RELEASE_DOWNLOAD + name} for name in RELEASE_DOWNLOADS.values()],
    "body": "An old release"}, indent=2) + "\n"

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


# {e2s}: an EUD Editor 2 project (.e2s, its text format) of the map {map}.
IMPORT_E2S = """S_ProjectSET
Version : 0.18.1.7
InputMap : {map}
OutputMap : C:\\Maps\\built.scx
UsedSetting5 : True
E_ProjectSET
S_DatEditSET
0,0,0,40
0,7,0,10
1,3,0,5
E_DatEditSET
S_FireGraftSET
E_FireGraftSET
S_BtnSET
BtnUse0 : True
BtnData0 : 1,228,4361824,4341744,0,0,663,0,
E_BtnSET
S_ReqSET
ReqUse0,0 : 2
E_ReqSET
S_GRPEditorSET
GRPEditorDATCount : 2
E_GRPEditorSET
S_FileManagerSET
stattextdicCount : 1
stattextdickey0 : 0
stattextdicvalue0 : <4>Hero Marine
wireuse : True
wireframData0 : 6
E_FileManagerSET
S_TriggerEditorSET
&AddText&
Type:23,False,False,False

ElementsCount:0
END

&functions&
Type:15,False,False,False
ElementsCount:0
END

&GlobalVar&
Type:0,False,False,False
ElementsCount:0
END

&RawTriggers&
Type:25,False,False,False
ElementsCount:0
END

&onPluginStart&
Type:0,False,False,False
ElementsCount:1
Type:23,False,False,False
// the trigger editor's code
ElementsCount:0
END
END

&beforeTriggerExec&
Type:0,False,False,False
ElementsCount:0
END

&afterTriggerExec&
Type:0,False,False,False
ElementsCount:0
END

E_TriggerEditorSET
S_PluginSET
unlimiter : True
eudTurbo : True
E_PluginSET
"""


def write_wav(path):
    """A short sound (0.1 s of a 440 Hz tone, 16-bit mono at 22050 Hz) for the drop cases ({wav})."""
    import math
    import wave
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(22050)
        w.writeframes(b"".join(struct.pack("<h", int(8000 * math.sin(2 * math.pi * 440 * i / 22050))) for i in range(2205)))


def write_shot_pcx(path):
    """An establishing shot's picture ({shotpcx}): 1920 x 1080, 8-bit; bands of blue-gray, white, red and turquoise whose
    palette places are not the game's."""
    palette = [(i, i, min(255, i + 40)) for i in range(200)] + [(255 - i, 0, 0) for i in range(28)] + [(0, 200 + i, 230 + i // 2) for i in range(28)]
    head = bytearray(128)
    head[0:4] = bytes((10, 5, 1, 8))
    struct.pack_into("<HHHH", head, 4, 0, 0, 1919, 1079)
    head[65] = 1
    struct.pack_into("<HH", head, 66, 1920, 1)
    rows = []
    for y in range(1080):
        i = y * 256 // 1080
        rows.append(bytes((0xC0 | 60, i)) * 32)
    with open(path, "wb") as f:
        f.write(bytes(head) + b"".join(rows) + bytes((12,)) + bytes(v for c in palette for v in c))


def write_music_wav(path):
    """A music track for the Assets cases ({musicwav}): 3 seconds of a 440 Hz tone, 16-bit mono at 22050 Hz."""
    import math
    import wave
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(22050)
        w.writeframes(b"".join(struct.pack("<h", int(8000 * math.sin(2 * math.pi * 440 * i / 22050))) for i in range(3 * 22050)))


def write_dot_png(path):
    """A dot image for the Assets cases ({dotpng}): 16 x 12 pixels, bands of EUD Editor 3's dot colors on white."""
    colors = [0xf70400, 0x3a57cc, 0x249824, 0x982e66, 0x8d4e12, 0x808080]
    rows = b""
    for y in range(12):
        rows += b"\0"
        for x in range(16):
            c = 0xffffff if (x + y) % 5 == 0 else colors[(x // 3 + y // 4) % len(colors)]
            rows += bytes([c >> 16, (c >> 8) & 0xFF, c & 0xFF])

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 12, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) +
                chunk(b"IEND", b""))


def write_sheet_png(path):
    """A sprite sheet ({sheetpng}): 13 pictures of 64 x 84 pixels in 5 columns on one color, with an edge of 10 pixels and gaps of 6."""
    w, h = 354, 274
    rows = b""
    for y in range(h):
        rows += b"\0"
        for x in range(w):
            i, u, v = max(0, y - 10) // 90 * 5 + max(0, x - 10) // 70, (x - 10) % 70, (y - 10) % 90
            on = i < 13 and x >= 10 and y >= 10
            pole, ball = on and 30 <= u < 35 and 4 <= v < 30, on and ((u - 31.5) / 23.5) ** 2 + ((v - 42) / 28) ** 2 < 1
            rows += bytes((250, 220, 90) if pole else (40 + 15 * i, 120, 200) if ball else (255, 0, 255))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) +
                chunk(b"IEND", b""))


# A JPEG picture, 16 x 16 pixels ({photojpg}).
PHOTO_JPG = (
    "/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAA0JCgsKCA0LCgsODg0PEyAVExISEyccHhcgLikxMC4pLSwzOko+MzZGNywtQFdBRkxOUlNSMj5aYV"
    "pQYEpRUk//2wBDAQ4ODhMREyYVFSZPNS01T09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT09PT0//wAARCAAQ"
    "ABADASIAAhEBAxEB/8QAFQABAQAAAAAAAAAAAAAAAAAABAX/xAAXEAADAQAAAAAAAAAAAAAAAAAAAwRh/8QAFAEBAAAAAAAAAAAAAAAAAAAAAv"
    "/EABcRAAMBAAAAAAAAAAAAAAAAAAAEBTH/2gAMAwEAAhEDEQA/AJypMGqkwoKkwaqTBUGdDObw/9k=")


def write_photo_png(path):
    """A picture like a photo ({photopng}): 200 x 200 pixels with no transparent part, and grain, so that a JPEG of it is smaller."""
    side, seed, rows = 200, 1, b""
    for y in range(side):
        rows += b"\0"
        for x in range(side):
            seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
            grain = (seed >> 16) % 24
            rows += bytes([40 + x // 2 + grain, 60 + y // 2 + grain, 180 - x // 2 + grain])

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", side, side, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def write_photo_jpg(path):
    with open(path, "wb") as f:
        f.write(base64.b64decode(PHOTO_JPG))


def write_wire_png(path):
    """A picture for a wireframe ({wirepng}): 200 x 140 pixels, a gray ship with bright lines on nothing."""
    w, h = 200, 140
    rows = b""
    for y in range(h):
        rows += b"\0"
        for x in range(w):
            u, v = (x + 0.5) / w * 2 - 1, (y + 0.5) / h * 2 - 1
            body, wing = u * u / 0.8 + v * v / 0.25, abs(v) / 0.95 + abs(u) * 0.9
            line = 0.84 < body < 1 or (0.9 < wing < 1 <= body) or 0.1 < body < 0.17 or (abs(u) < 0.03 and body < 1)
            rows += bytes([240 if line else 110] * 3 + [255 if body < 1 or wing < 1 else 0])

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) +
                chunk(b"IEND", b""))


def write_old_settings(path, out):
    """The settings file of StarDraft 0.5.0.8, the last Win32 release, as its code wrote it ({oldsettings}): values that
    are not the defaults, so that each one read shows."""
    import json
    values = {
        "Accent": 3, "AskedMapsDefault": 1, "CheckUpdates": 0, "CrashReports": 2, "DataPins/units": "0,7,37", "Language": "es",
        "Layout/DataListWidth": 333, "Layout/DoodadsRight": 1, "Layout/GridHeight": 16, "Layout/GridWidth": 48, "Layout/GridX": 3,
        "Layout/GridY": 5, "Layout/LeftWidth": 411, "Layout/LocationsRight": 1, "Layout/LogHeight": 294, "Layout/MinimapHidden": 1,
        "Layout/MinimapRight": 1, "Layout/RightWidth": 248, "Layout/ScriptPreview": 1, "Layout/SpritesRight": 1, "Layout/TerrainRight": 1,
        "Layout/TriggerCode": 1, "Layout/TriggerZoom": 90, "Layout/UnitNames": 1, "Layout/UnitsRight": 0, "Layout/Volume": 40,
        "LightTheme": 1, "MiddleDrag": 1, "OpenLastProject": 1, "ProjectsFolder": os.path.join(out, "projects"),
        "RecentMaps": ["C:\\Maps\\(2)Bottleneck.scm", "/home/user/maps/Ice \uc5bc\uc74c.scx"], "RecentProjects": ["C:\\StarDraft\\AshenCrown"],
        "Settings/AllowStacking": 1, "Settings/BrushShape": 1, "Settings/Carbot": 1, "Settings/LayerDoodads": 0,
        "Settings/PaletteViews": 12345, "Settings/Quality": 1, "Settings/ShowGrid": 1, "Settings/SnapUnits": 1,
        "UnitLimitClassic": 2000, "UnitLimitEud": 1500}
    with open(path, "w", encoding="utf-8") as f:
        json.dump(values, f, ensure_ascii=False, indent=2)


def write_legacy_hive(path):
    """A registry file of its own (Windows) with Software\\StarDraft as StarDraft 0.5.0.7 and older kept the settings
    ({legacyhive}); the user's registry is never opened."""
    import ctypes
    import winreg
    advapi = ctypes.WinDLL("advapi32")
    key = ctypes.c_void_p()
    if advapi.RegLoadAppKeyW(ctypes.c_wchar_p(path), ctypes.byref(key), winreg.KEY_ALL_ACCESS, 0, 0) != 0:
        raise OSError("RegLoadAppKey failed: " + path)
    values = {"": {"RecentMaps": ["C:\\Maps\\(2)Bottleneck.scm", "C:\\Maps\\Ice \uc5bc\uc74c.scx"], "RecentProjects": ["C:\\StarDraft\\AshenCrown"],
                   "ProjectsFolder": "C:\\StarDraft Projects", "OpenLastProject": 1, "CheckUpdates": 0, "CrashReports": 1, "MiddleDrag": 1,
                   "UnitLimitClassic": 2500, "UnitLimitEud": 1200, "Language": "ko", "LightTheme": 1, "Accent": 6, "AskedMapsDefault": 1},
              "\\Layout": {"MinimapRight": 1, "UnitsRight": 0, "LeftWidth": 350, "Volume": 25, "TriggerZoom": 150, "GridWidth": 64},
              "\\Settings": {"Quality": 0, "ShowGrid": 1, "PaletteViews": 777, "BrushShape": 1},
              "\\DataPins": {"units": "5,6", "weapons": "1"}}
    try:
        for sub, items in values.items():
            k = winreg.CreateKeyEx(key.value, "Software\\StarDraft" + sub, 0, winreg.KEY_ALL_ACCESS)
            for name, v in items.items():
                kind = winreg.REG_MULTI_SZ if isinstance(v, list) else winreg.REG_SZ if isinstance(v, str) else winreg.REG_DWORD
                winreg.SetValueEx(k, name, 0, kind, v)
            winreg.CloseKey(k)
    finally:
        advapi.RegCloseKey(key)


def png_check(path):
    """None when the PNG is good; else the reason. Good: it decodes and its pixels are not all one color."""
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError as e:
        return f"no PNG ({e.strerror})"
    if not data:
        return "the PNG is empty"
    if not data.startswith(PNG_SIGNATURE):
        return "not a PNG"
    pos, ihdr, idat = 8, None, []
    while pos + 8 <= len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        elif kind == b"IEND":
            break
        pos += 12 + length
    if not ihdr or not idat:
        return "the PNG has no IHDR or no IDAT"
    width, height, depth, color, _, _, interlace = ihdr
    if width == 0 or height == 0:
        return "the PNG has no pixels"
    channels = {0: 1, 2: 3, 4: 2, 6: 4}.get(color)
    if depth != 8 or channels is None or interlace:
        return None  # (only 8-bit, not interlaced, no palette is read; the program writes RGBA 8-bit)
    try:
        raw = zlib.decompress(b"".join(idat))
    except zlib.error as e:
        return f"the PNG does not decode ({e})"
    bpp, stride = channels, width * channels
    if len(raw) < height * (stride + 1):
        return "the PNG's data is short"
    prev = bytearray(stride)
    first = None
    for y in range(height):
        start = y * (stride + 1)
        ftype, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        if ftype == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 0xFF
        elif ftype == 2:
            line = bytearray((a + b) & 0xFF for a, b in zip(line, prev))
        elif ftype == 3:
            for i in range(stride):
                left = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b, c = prev[i], prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pred) & 0xFF
        elif ftype != 0:
            return f"the PNG has a bad filter ({ftype})"
        if first is None:
            first = bytes(line[:bpp])
        if bytes(line) != first * width:
            return None  # two colors: good
        prev = line
    return f"the picture is one flat color ({first.hex()})"

# The Magic wand (W): a click selects what is reachable (Isometric: that terrain with the tiles round it; Tile: the tiles
# of that terrain next to each other), a second click elsewhere replaces it, Shift+click adds; Ctrl+C copies its shape.
CASES += [("map-select-reachable-iso", ["--mode", "terrain", "--key", "W", "--click", "700,440", "--click", "620,640:Shift", "--key", "Ctrl+C", "--key", "Ctrl+V", "--move", "900,700"], "map"),
          ("map-select-reachable-tile", ["--mode", "terrain", "--click", "246,427", "--wait", "200", "--key", "W", "--click", "700,440", "--click", "620,640:Shift"], "map")]
# Edges (Shift+W): the edges of the terrain area at the click, fewer tiles than the wand's area; then Change selection's
# commands: each count follows from the ones before it (TER-135).
CASES += [("map-select-edges", ["--mode", "terrain", "--key", "W", "--click", "700,440", "--key", "Shift+W", "--click", "700,440"], "map"),
          ("map-select-change", ["--script", "{script:selectchange}"], "map")]
SCRIPTS["selectchange"] = """mode terrain
key W
click 700,440
command select.change.edges
command select.change.invert
command select.change.invert
command select.change.edges
command select.change.inside
command select.change.grow
command select.change.shrink
key W
click 700,440
command select.change.inside
"""
def check_select_edges(output):
    counts = [int(n) for n in dict.fromkeys(re.findall(r"Selected (\d+) tiles\. Shift\+click adds", output))]
    if not (len(counts) == 2 and 0 < counts[1] < counts[0]):
        return f"the wand's tiles, then the edges: {counts}"
    lines = [int(n) for n in re.findall(r"tsellines=(\d+)", output)]
    return None if lines and lines[-1] > 200 else f"the outline is not on the edges' tiles ({lines[-1:]} lines)"
def check_select_change(output):
    area = re.search(r"Selected (\d+) tiles\. Shift\+click adds", output)
    got = [(k, int(n)) for k, n in re.findall(r"select terrain (edges|inverted|without edges|grown|shrunk): (\d+) tiles, selection on", output)]
    if [k for k, _ in got] != ["edges", "inverted", "inverted", "edges", "grown", "shrunk", "without edges"] or not area:
        return f"the changes: {got}"
    edges, inverted, back, again, grown, shrunk, inside = [n for _, n in got]
    if not (inverted + edges == 128 * 128 and back == edges == again and grown > edges and edges <= shrunk < grown and inside + edges == int(area[1])):
        return f"the counts do not fit each other: {int(area[1])}, {got}"
    return None if "The selection has only edges" in output else "Without edges on edges alone did not say so"
def check_select_reachable(output):
    counts = [int(n) for n in re.findall(r"Selected (\d+) tiles\. Shift\+click adds", output)]
    counts = sorted(set(counts))  # (a message shows twice in the output)
    return None if len(counts) == 2 and 50 < counts[0] < counts[1] else f"the wand's selections: {counts}, not what is reachable, then more"
CHECKS.update({
    "map-select-reachable-iso": check_select_reachable,
    "map-select-reachable-tile": check_select_reachable,
    "map-select-edges": check_select_edges,
    "map-select-change": check_select_change,
    "map-protect-terrain": lambda o: (
        "the protected tiles changed, or none is protected" if not re.search(r"protect: [1-9]\d* protected tiles, 0 of them changed \(yes\); [1-9]\d* other tiles changed", o)
        else "the menu has no Unprotect terrain" if "Unprotect terrain" not in o.replace("&", "") else None),
    "map-protect-selectall": lambda o: (
        None if re.search(r"Selected all the terrain \(128 x 128 tiles\)", o) and re.search(r"protect: 0 protected tiles, 0 of them changed \(none protected\).*; undo: Unprotect the terrain \(\d+ tiles\)", o)
        else "Ctrl+A did not select all the terrain, or Unprotect terrain did not unprotect it"),
    "map-protect-upto": lambda o: (
        None if re.search(r"protect: [1-9]\d* protected tiles, 0 of them changed \(yes\); [1-9]\d* other tiles changed", o) and "Turned on paint to protected terrain" in o
        else "Paint to protected terrain was not turned on, or the protected tiles changed"),
    "data-triggers-favorite": lambda o: None if "1 actions: act.modifyresource(" in o else "Enter in Favorites did not add the favorite",
    "map-protect-undo": lambda o: (
        None if re.search(r"protect: ([1-9]\d*) protected tiles, 0 of them changed \(yes\).*; undo: Protect the terrain \(\1 tiles\)", o)
        else "Ctrl+Z and Ctrl+Y did not give back the protected tiles as one step"),
})


# The simulation bar (Tools > Simulate, experimental): mining after 900 game frames (the bar with its timeline, each
# base's workers), rush distance after 400 frames (the workers on their way, their lines) and at its end (the bar's
# result: the shortest and longest walk; the lines stay), and the reports of mining and rush distance.
# A fight of one player's units, from the selection bar's button (SVC-126): three Marines placed, then selected; it plays at once.
# A disabled Zergling sprite can stop the game at the start of the map (OBJ-118): Check map says so, and Enable them (Enter) ends it.
SCRIPTS["checkdisabled"] = """mode sprites
click 153,560
type zergling
wait 200
click 118,727
click 830,470
key V
click 830,470
wait 100
click 1437,846
wait 100
key Ctrl+Shift+K
key C
key Enter
wait 100
key Ctrl+Shift+K
key C
wait 100
"""
SCRIPTS["simcombatone"] = """mode units
click 1390,434
click 700,520
click 760,520
click 820,520
key V
drag 640,470-880,570
wait 100
selbar
click 899,922
wait 100
simstep 60
"""
# The overlays while the mining runs: the eye in the tool bar opens the Display card beside the simulation's card.
SCRIPTS["simoverlays"] = """command edit.simulate.mining
command view.hitboxes
simstep 300
click 433,78
wait 200
"""
# The Display card: a click on its Transparency slider (10%), then its settings button (Program options > Overlays).
SCRIPTS["displaycard"] = """command view.flags.buildable
click 433,78
wait 100
click 480,173
wait 100
click 576,134
wait 200
"""
SCRIPTS["simmining"] = """command edit.simulate.mining
simstep 900
"""
# Gas (SVC-124, {simgassettings}: Mine gas with 3 workers): the label over the base's gas building.
SCRIPTS["simgas"] = """command edit.simulate.mining
simstep 2400
simstate
"""
# The Mod lighting card: the sliders of a light that has two colors, then Change over time off and Undo.
SCRIPTS["lightcard"] = """command tools.modLight
wait 50
lostdrag 525,230-600,230
move 500,230
drag 487,202-600,202
drag 525,314-600,314
click 380,398
wait 50
click 440,325
wait 50
"""
# Zoomed in on Bottleneck's active start: each mineral field's numeric cycle label.
SCRIPTS["simminingzoom"] = """command edit.simulate.mining
simstep 1800
wheel 1198,594,0,12
wheel 1100,650,50,0:precise:mac
"""
# The persistent mining panel; a manual cycle search of 6 seconds with 1 worker for each
# mineral field, Protoss ({simboostsettings}), then the game from its start with the boosts: zoomed in on the base at
# the bottom middle, the cycles' numbered arrows. The rush's fog of war ({rushfogsettings}): what all players see. The rush
# between two points (the gear's Two points of the map; the command edit.simulate.rushpoints: A and B at the start
# locations, B dragged to the top right) with a Vulture
# ({rushunitsettings}), the fog of war on (what all players see), at its end; and its report.
SCRIPTS["simpanel"] = """command edit.simulate.mining
simstep 300
simstate
"""
# The bar (SVC-125): Report shows once the mining has results; its "..." menu.
SCRIPTS["simbar"] = """command edit.simulate.mining
click 880,134
simstep 2400
wait 100
simstate
click 1001,914:Pick0
wait 200
"""
# A new game waits for Play: the bar with Play filled (Space plays it), the game at 0:00.
SCRIPTS["simwaits"] = """command edit.simulate.mining
wait 500
"""
SCRIPTS["simcycle"] = """command edit.simulate.mining
click 835,607
wait 9000
simstep 1
wheel 1198,594,0,12
wheel 1100,650,50,0:precise:mac
simstep 1800
simstate
"""
SCRIPTS["simworkbench"] = """history
command edit.simulate.mining
click 745,491
key Ctrl+A
type 1
key Enter
click 745,549
key Ctrl+A
type 2
key Enter
click 745,607
key Ctrl+A
type 3
key Enter
simstep 6000
simstate
click 673,350
click 688,491
click 688,549
click 688,607
click 1100,650
simstate
history
"""
SCRIPTS["simspawns"] = """history
command edit.simulate.mining
simstate
click 712,380
simstate
click 745,491
key Ctrl+A
type 1
key Enter
click 835,491
simstate
wait 7000
simstep 1
simstate
click 590,380
click 712,380
click 428,179
simstate
click 712,380
click 428,179
simstate
history
"""
# Map layers (the 0.9.0 release's picture): a new layer with Solar Array painted on it, its linked duplicate (Ctrl+Alt+D)
# moved down with Move layer, in the Map layers mode ({layersinfosettings}: the one-time note seen).
# Tile variations (Alt+wheel) on a map with a layer, then a tile placed twice at the same place: the second click takes the
# first one into the layers, which makes the map again; the variations stay (OBJ-71). The last two states: the same terrain.
SCRIPTS["layersvariations"] = """mode terrain
key Ctrl+Alt+N
wait 300
key Esc
wheel 700,500,0,1:Alt
wheel 860,500,0,1:Alt
rect
click tile16
key B
click 1000,650
click 1000,650
"""
# A map with no layers: Ctrl+Alt+N makes none and the mode does not change (OBJ-109).
SCRIPTS["layershidden"] = """mode terrain
key Ctrl+Alt+N
key Y
"""
SCRIPTS["layersshot"] = """mode terrain
key Ctrl+Alt+N
wait 300
click 196,785
wait 200
drag 700,430-760,470
drag 760,470-820,510
drag 820,510-880,550
key Ctrl+Alt+D
wait 300
key Y
wait 300
drag 790,480-790,720
wait 300
"""
# Old saved fog preferences do not enable vision for a new A-to-B session. The visible toggle is immediate.
SCRIPTS["simrushfog"] = """command edit.simulate.rush
simstep 400
simstate
click 820,234
simstep 1
simstate
click 820,234
simstep 1
simstate
"""
SCRIPTS["simrushpoints"] = """command edit.simulate.rushpoints
click 867,458
drag 463,601-1180,250
wait 300
simstep 300
simstep 3000
command sim.settings
"""
SCRIPTS["simrush"] = """command edit.simulate.rush
simstep 400
simstate
"""
SCRIPTS["simrushend"] = """command edit.simulate.rush
simstep 20000
"""
SCRIPTS["simfloating"] = """history
command edit.simulate.mining
simstep 900
simstate
click 880,134
simstate
command sim.settings
simstate
command edit.simulate.rush
simstep 400
simstate
click 880,134
simstate
command sim.settings
simstate
history
"""
CASES += [("map-sim-floating-windows", ["--script", "{script:simfloating}"], "map"),
          ("map-sim-overlays", ["--script", "{script:simoverlays}"], "map"),
          ("map-display-card", ["--script", "{script:displaycard}"], "map"),
          ("map-sim-mining", ["--script", "{script:simmining}"], "map"),
          ("map-sim-bar", ["--script", "{script:simbar}"], "map"),
          ("map-check-disabled", ["--script", "{script:checkdisabled}"], "map"),
          # Start locations of Players 9 and 12 (MOD-142): Check map warns on a Cosmonarchy map, and not on a StarCraft map.
          ("cmbw-check-starts", ["--cmbw", "--box", "0", "--command", "scen.check", "{startsmap}"], "cmbw"),
          ("map-check-starts", ["--key", "Ctrl+Shift+K", "--key", "C", "{startsmap}"], "map"),
          ("map-sim-combat-one", ["--script", "{script:simcombatone}"], "map"),
          ("map-sim-mining-gas", ["--settings", "{simgassettings}", "--script", "{script:simgas}"], "map"),
          ("map-sim-mining-zoom", ["--script", "{script:simminingzoom}"], "map"),
          ("map-sim-mining-panel", ["--script", "{script:simpanel}"], "map"),
          ("map-sim-mining-workbench", ["--script", "{script:simworkbench}"], "map"),
          ("map-sim-mining-spawns", ["--script", "{script:simspawns}"], "map"),
          ("map-sim-waits", ["--script", "{script:simwaits}"], "map"),
          ("map-sim-mining-cycle", ["--settings", "{simboostsettings}", "--script", "{script:simcycle}"], "map"),
          ("map-sim-rush-fog", ["--settings", "{rushfogsettings}", "--script", "{script:simrushfog}"], "map"),
          ("map-layers-variations", ["--settings", "{layersinfosettings}", "--script", "{script:layersvariations}"], "map"),
          ("map-layers-hidden", ["--script", "{script:layershidden}"], "map"),
          ("map-layers-shot", ["--settings", "{layersinfosettings}", "--script", "{script:layersshot}"], "map"),
          ("map-sim-rush-points", ["--settings", "{rushunitsettings}", "--script", "{script:simrushpoints}"], "map"),
          ("map-sim-rush", ["--script", "{script:simrush}"], "map"),
          ("map-sim-rush-end", ["--script", "{script:simrushend}"], "map"),
          ("map-simreport-mining", ["--dialog", "simreport:mining"], "map"),
          # The bar's gear: 1 worker for each mineral field, Zerg (the report's Workers column: each base's own count).
          ("map-simreport-mining-fields", ["--settings", "{simfieldsettings}", "--dialog", "simreport:mining"], "map"),
          ("map-simreport-rush", ["--dialog", "simreport:rush"], "map")]
def check_sim_step(want_end):
    def check(output):
        frames = [int(n) for n in re.findall(r"simstep: frame (-?\d+)", output)]
        if not frames or frames[-1] <= 0:
            return "the simulation did not start"
        if want_end and frames[-1] >= 20000:
            return "the rush did not end"
        return None
    return check
CHECKS.update({
    "map-sim-mining": check_sim_step(False),
    "map-sim-overlays": lambda o: check_sim_step(False)(o) or (None if "overlays: opened" in o else "the eye did not open the Display card during the simulation"),
    "map-display-card": lambda o: None if "overlays: opened" in o and "options tab 4" in o else "the eye or the card's settings button did not work",
    **dict.fromkeys(["typed-item-list"], lambda o: None if re.search(r"value pop: Item of scores[^\n]*: Players \| current player \|[^\n]* waveType \|", o) else "Change a list item does not ask as Change a variable"),
    **{name: (lambda now: lambda o: None if f"list pop: Which player of gold: 10 items, now {now}: the current player | Player 1 |" in o else "the block does not ask which player as the others")(now)
       for name, now in [("typed-item-players", "1"), ("typed-item-players-set", "current player"), ("typed-item-players-text", "1")]},
    "typed-gamestop": lambda o: None if "StarCraft stopped with an EUD error (0x6F03395B): Bonus, Set a technology" in o and "blocks: act.listset act.setmemory act.tech*" in o else "the block where the game stopped is not named and selected",
    "typed-euderror-pick": lambda o: None if "blocks: act.listset act.setmemory* act.tech" in o else "the second cause in the list is not the selected block",
    "typed-list-item-set": lambda o: None if re.search(r"value pop: Item of scores[^\n]*: Players \| current player \|[^\n]* waveType \|", o) else "the item's pop-out does not suggest the current player and the variables",
    "map-check-starts": lambda o: None if "StarCraft can start this map" in o else "Check map did not accept the StarCraft map",
    "cmbw-check-starts": lambda o: None if re.search(r"box text: Cosmonarchy can stop [^\n]*\r?\n\r?\nPlayer 9\r?\nPlayer 12\b", o) else "Check map did not warn about the start locations of Players 9 and 12",
    "map-check-disabled": lambda o: None if 0 <= o.find("Changed the sprite") < o.find("Sprites enabled: 1") < o.find("StarCraft can start this map") else "Check map did not find the disabled Zergling, or did not enable it",
    "map-sim-combat-one": lambda o: None if "fight@899,922" in o and re.search(r"simstep: frame 6[1-9]", o) else "no fight from the selection bar, or it did not play at once",
    "map-sim-bar": lambda o: check_sim_step(False)(o) or (None if "sim-bar: report=1" in o and "menu: Restart" in o and "menu: Report feedback on simulation" in o else "no Report on the bar, or no menu from its ..."),
    "map-sim-mining-gas": lambda o: check_sim_step(False)(o) or (None if re.search(r"^sim-gas-value: \S+ [1-9][\d.]* gas/min \| .* \d+ / \d+ / \d+", o, re.M) else "no gas income and trips over the gas building"),
    "map-sim-mining-zoom": check_sim_step(False),
    "map-sim-mining-panel": check_sim_step(False),
    "map-sim-waits": lambda o: None,
    "map-sim-floating-windows": lambda o: None if all(x in o for x in (
        "panel=1 frame=900", "panel=0 frame=900", "panel=1 frame=400", "panel=0 frame=400",
        "sim-panel: 361,154 540x502", "history: 0 done, 0 to redo")) else "hiding or reopening a tool lost its simulation",

    "map-sim-mining-cycle": lambda o: None if re.search(r"simstep: frame 18\d\d", o) and re.search(r"sim-search: kind=2 running=0 finished=1", o) else "the manual cycle search did not finish",
    "map-sim-mining-spawns": lambda o: None if all(x in o for x in (
        "selected=1 bases=1 playing=0 notice=0 players=1,", "selected=3 bases=2", "notice=1 players=1,2,",
        "selected=0 bases=0 playing=0", "selected=2 bases=1 playing=1", "history: 0 done, 0 to redo"))
        else "spawn defaults, multiple selection, empty selection, playback or shared-budget notice failed",
    "map-sim-mining-workbench": lambda o: None if all(x in o for x in (
        "panel=1 frame=6000 limit=0 done=0 metric=0 budgets=1,2,3 guides=111",
        "panel=1 frame=6000 limit=0 done=0 metric=1 budgets=1,2,3 guides=000",
        "history: 0 done, 0 to redo")) and re.search(r"sim-values: (?:\d+\.\d+ ?)+", o) else "budgets, guide switches, patch income or continuous mining failed",
    "map-sim-rush-fog": lambda o: check_sim_step(False)(o) or (None if
        re.findall(r"sim-rush-ui: points=(\d) vision=(\d) routes=(\d+)", o) ==
        [("1","0","1"),("1","1","1"),("1","0","1")] else "A-to-B defaults or the player-vision toggle failed"),
    "map-sim-rush-points": check_sim_step(True),
    "map-sim-rush": lambda o: check_sim_step(False)(o) or (None if "sim-timer: 16.80 s at " in o else "the moving workers have no travel-time labels"),
    "map-sim-rush-end": check_sim_step(True),
    "map-simreport-mining": lambda o: None if "simreport: ended" in o else "the mining did not end",
    "map-simreport-mining-fields": lambda o: None if "simreport: ended" in o else "the mining did not end",
    "map-simreport-rush": lambda o: None if "simreport: ended" in o else "the rush did not end",
})

def pick_lines(output):
    """The input lines with the state line and the ui line after each: [(input, state, {name: value})]."""
    states_ = dict(states(output))
    return [(inp, states_.get(inp, ""), ui) for inp, ui in ui_lines(output)]


def check_pick_classic(output, esc=False):
    """None when "Select on map..." showed the Map workspace with the card and the locations (Locations mode), and
    then a click set Location 2 (esc: Esc left Anywhere) and the Classic triggers page and the mode came back."""
    s = pick_lines(output)
    picking = [ui for _, _, ui in s if ui.get("pick") == "location"]
    if not picking:
        return "no input line during the pick"
    p = picking[-1]
    if p.get("ws") != "map" or p.get("showlocs") != "1" or "Location: Create unit" not in output:
        return f"during the pick: {p}"
    _, last, ui = s[-1]
    want = "location 64" if esc else "location 2 "
    if "entry action 1 type 44 " + want not in last:
        return f"after the pick: {last} (not {want.strip()})"
    before = s[0][2].get("showlocs")  # (Show locations as it was before the pick: on by default since VIEW-79)
    if ui.get("pick") != "none" or ui.get("ws") != "classictriggers" or ui.get("showlocs") != before or ui.get("uimode") != "Locations":
        return f"after the pick: {ui}"
    return None


def check_locmenu_find(output):
    """None when Copy edges put the location's edges on the clipboard and Find in triggers opened the Classic triggers
    page's Find with only the trigger and its action that use Location 2."""
    if not re.search(r'^clipboard: "\d+, \d+, \d+, \d+"', output, re.M):
        return "no edges on the clipboard"
    ui = re.search(r"^ui after: (.*)$", output, re.M)
    if not ui:
        return "no ui line"
    u = ui.group(1)
    if "ws=classictriggers" not in u or "quickrows=2" not in u or 'quickcue="Triggers that use Location 2"' not in u:
        return "after Find in triggers: " + u
    return None


def check_unitmenu_find(workspace, found):
    """None when the unit's menu opened `workspace` and, when `found`, its Find with only the trigger and its action
    that use the Marine (else no Find)."""
    def check(output):
        ui = re.search(r"^ui after: (.*)$", output, re.M)
        if not ui:
            return "no ui line"
        u = ui.group(1)
        want = 'quickrows=2 quickcue="Triggers that use Terran Marine"' if found else "quickopen=no"
        return None if "ws=" + workspace + " " in u and want in u else "after the unit's Find: " + u
    return check


def check_trig_pick(output, want, undone=None):
    """None when the block's values match `want` after the pick (and `undone` after Ctrl+Z), back in the Triggers
    workspace."""
    s = pick_lines(output)
    vals = [(st, ui) for _, st, ui in s if st.startswith("triggers:")]
    if not vals:
        return "no trigger states"
    after = vals[-2] if undone else vals[-1]
    if not re.search(want, after[0]):
        return "after the pick: " + after[0]
    if undone and undone not in vals[-1][0]:
        return "after Ctrl+Z: " + vals[-1][0]
    if after[1].get("pick") != "none" or after[1].get("ws") != "triggers":
        return f"not back in the Triggers workspace: {after[1]}"
    return None


def check_pickunit_hidden(output):
    """None when the pick took the click on the hidden layer's unit (@serial), Delete removed no unit, and the layer and
    the palette's unit came back."""
    s = pick_lines(output)
    during = [ui for _, _, ui in s if ui.get("pick") == "unit"]
    if not during or during[0].get("unitslayer") != "1" or during[0].get("uipalette") != "-1":
        return f"during the pick: {during[0] if during else 'none'}"
    if s[-1][2].get("units") != "1":
        return "the unit is not there: " + s[-1][2].get("units", "-")
    _, last, ui = s[-1]
    if not re.search(r"act\.unitorderxy\(@\d+,", last):
        return "the unit was not set: " + last
    if ui.get("unitslayer") != "0" or ui.get("uipalette") != "0" or ui.get("uimode") != "Units":
        return f"after the pick: {ui}"
    return None


CHECKS.update({
    "map-classictrig-pickloc": check_pick_classic,
    "map-classictrig-pickloc-esc": lambda o: check_pick_classic(o, True),
    "map-classictrig-textundo": lambda output: None if re.search(r'^action 0: .*\["act one"\]', output, re.M) else "the text did not stay after undo",
    "map-locmenu-find": check_locmenu_find,
    "map-unitmenu-findtype": check_unitmenu_find("classictriggers", True),
    "data-unitmenu-findtype": check_unitmenu_find("triggers", True),
    "data-unitmenu-find": check_unitmenu_find("triggers", False),
    "map-menu-copypos": lambda o: None if re.search(r'^clipboard: "\d+, \d+"', o, re.M) else "no position on the clipboard",
    "data-trig-pickloc": lambda o: check_trig_pick(o, r"act\.setloc\(2,0,0,keep\)"),
    "data-trig-pickpoint": lambda o: check_trig_pick(o, r"act\.setloc\(1,[1-9]\d*,[1-9]\d*,keep\)", "act.setloc(1,0,0,keep)"),
    "data-trig-pickunit-hidden": check_pickunit_hidden,
    "map-dyntrig-pickloc": lambda o: None if "Selected testend" in o and "dynamic: tab 1; blocks 1" in o and (ui_lines(o) or [("", {})])[-1][1].get("ws") == "classictriggers"
    else "the location was not set on the Dynamic triggers page",
    "cmbw-crig-pickarea": lambda o: None if 'line "layouts_assign "Enemy Terran" 1 *"' in ((states(o) or [("", "")])[-1][1]) else "the area is not Enemy Terran",
})


def cmbw_install(cmbwmap):
    """The mod's folder (the one with Prerelease or Release, or with mpq itself) above the map --cmbwmap gives; empty: none."""
    d = os.path.dirname(os.path.abspath(cmbwmap)) if cmbwmap else ""
    while d and os.path.dirname(d) != d:
        if any(os.path.isfile(os.path.join(d, c, "mpq", "arr", "units.datex")) for c in ("Prerelease", "Release", "")):
            return d
        d = os.path.dirname(d)
    return ""


def crig_map(cmbwmap):
    """The mod's map whose trigger 1 has a Comment with CRIGs: in the mod's map folders, above the map --cmbwmap (else that map)."""
    folder = os.path.dirname(cmbwmap)
    while folder and os.path.dirname(folder) != folder:
        path = os.path.join(folder, "campaign", "Butcher's Ballad", "01. Clenched Fist.scx")
        if os.path.isfile(path):
            return path
        folder = os.path.dirname(folder)
    return cmbwmap



# Keyboard shortcuts (roadmap R57, core/keymap.inc, core/views_shortcuts.inc; docs/spec/shell.md SHL-128 to SHL-137).
# The tab at 720 x 480 with "save" in its search: Save's key chip is at 620,149, its x at 653,149, its + at 679,149; a
# conflict's Use here at 564,384; after the x, Reset at 671,149 (--check shortcuts prints the parts' places). Each run prints the commands that show
# ("shortcuts: Save [Ctrl+S]") and the line under the list ("shortcuts: notice: ...").
SHORTCUTS_SAVE = ["--dialog", "options:2", "--size", "720x480", "--click", "shortcut=search", "--type", "save"]


def mac_keys(text):
    """On macOS the keys of a text as the program shows them there: Ctrl+Shift+Q is ⇧⌘Q (Ctrl is Cmd)."""
    if sys.platform != "darwin":
        return text
    def one(m):
        mods = m.group(1).split("+")[:-1]
        return "".join(sym for name, sym in (("Alt", "⌥"), ("Shift", "⇧"), ("Ctrl", "⌘")) if name in mods) + m.group(2)
    return re.sub(r"\b((?:(?:Ctrl|Shift|Alt)\+)+)([A-Za-z0-9]+)\b", one, text)


def check_shortcuts(want, never=()):
    """None when the output has each line of `want` and none of `never` (the tab's "shortcuts: " lines); on macOS
    with its key symbols (mac_keys)."""
    want, never = [mac_keys(w) for w in want], [mac_keys(n) for n in never]
    def check(output):
        lines = [l.rstrip("\r") for l in output.splitlines()]
        for w in want:
            if w not in lines:
                return f"no line {w!r}"
        for n in never:
            if n in lines:
                return f"a line {n!r}"
        return None
    return check


CASES += [
    ("dialog-options-tab-shortcuts-light", ["--dialog", "options:2", "--size", "720x480", "--theme", "light"], ""),
    ("dialog-options-shortcuts-search", SHORTCUTS_SAVE, ""),
    ("dialog-options-shortcuts-searchkey", ["--dialog", "options:2", "--size", "720x480", "--click", "shortcut=search", "--type", "ctrl+d"], ""),
    ("dialog-options-shortcuts-record", SHORTCUTS_SAVE + ["--click", "shortcut=chip@file.save@0", "--key", "Ctrl+Shift+Q"], ""),
    ("dialog-options-shortcuts-conflict", SHORTCUTS_SAVE + ["--click", "shortcut=chip@file.save@0", "--key", "Ctrl+D"], ""),
    ("dialog-options-shortcuts-usehere", SHORTCUTS_SAVE + ["--click", "shortcut=chip@file.save@0", "--key", "Ctrl+D", "--click", "shortcut=usehere"], ""),
    ("dialog-options-shortcuts-fixed", SHORTCUTS_SAVE + ["--click", "shortcut=chip@file.save@0", "--key", "T"], ""),
    ("dialog-options-shortcuts-reserved", SHORTCUTS_SAVE + ["--click", "shortcut=chip@file.save@0", "--key", "Tab"], ""),
    ("dialog-options-shortcuts-altgr", SHORTCUTS_SAVE + ["--click", "shortcut=chip@file.save@0", "--key", "RAlt+L"], ""),
    ("dialog-options-shortcuts-twokey", SHORTCUTS_SAVE + ["--click", "shortcut=add@file.save", "--key", "Ctrl+J", "--key", "Q"], ""),
    ("dialog-options-shortcuts-remove", SHORTCUTS_SAVE + ["--click", "shortcut=remove@file.save@0"], ""),
    ("dialog-options-shortcuts-reset", SHORTCUTS_SAVE + ["--click", "shortcut=remove@file.save@0", "--click", "shortcut=reset@file.save"], ""),
    # The keymap's own rules (no conflict among the default keys, each menu item has an id).
    ("start-keymap", ["--check", "keymap"], ""),
    # The keymap in the window: a key that --bind gives runs and shows in the menu; right Alt (AltGr) with it runs
    # nothing; a text field with the keyboard gets Ctrl+Alt first; a two-key shortcut that --bind gives runs.
    ("map-keys-bind", ["--bind", "view.grid=Ctrl+Alt+G", "--key", "Ctrl+Alt+G", "--check", "menus"], "map"),
    ("map-keys-altgr", ["--bind", "view.grid=Ctrl+Alt+G", "--key", "RAlt+G", "--check", "menus"], "map"),
    ("map-keys-field", ["--bind", "view.grid=Ctrl+Alt+G", "--click", "1410,248", "--key", "Ctrl+Alt+G", "--check", "menus"], "map"),
    ("map-keys-sequence", ["--bind", "view.grid=Ctrl+J, Q", "--key", "Ctrl+J", "--key", "Q", "--check", "menus"], "map"),
    ("map-keys-unbound", ["--bind", "view.grid=", "--key", "G", "--check", "menus"], "map"),
    # Saved keys that are fixed keys are left out (a Log line names them): R still turns, Save has no key.
    ("map-keys-saved-fixed", ["--settings", "{keyssettings}", "--key", "R", "--check", "menus"], "map"),
]
CHECKS.update({
    "dialog-options-shortcuts-search": check_shortcuts(["shortcuts: Save [Ctrl+S]", "shortcuts: Save as\u2026 [Ctrl+Shift+S]"]),
    "dialog-options-shortcuts-searchkey": check_shortcuts(["shortcuts: Duplicate [Ctrl+D]"], ["shortcuts: Save [Ctrl+S]"]),
    "dialog-options-shortcuts-record": check_shortcuts(["shortcuts: Save [Ctrl+Shift+Q] (changed)"]),
    "dialog-options-shortcuts-conflict": check_shortcuts(["shortcuts: Save [Ctrl+S]", "shortcuts: notice: Ctrl+D: also the key of Duplicate (Edit)"]),
    "dialog-options-shortcuts-usehere": check_shortcuts(["shortcuts: Save [Ctrl+D] (changed)"]),
    "dialog-options-shortcuts-fixed": check_shortcuts(["shortcuts: Save [Ctrl+S]", "shortcuts: notice: T: a fixed key (Classic triggers, Modes)"]),
    "dialog-options-shortcuts-reserved": check_shortcuts(["shortcuts: Save [Ctrl+S]", "shortcuts: notice: " + ("⇥" if sys.platform == "darwin" else "Tab") + ": a fixed key (Window keys)"]),
    "dialog-options-shortcuts-altgr": check_shortcuts(["shortcuts: Save [Ctrl+S]",
                                                       "shortcuts: notice: Right Alt (AltGr) types characters on many keyboards. Use the left Alt key."]),
    "dialog-options-shortcuts-twokey": check_shortcuts(["shortcuts: Save [Ctrl+S | Ctrl+J, Q] (changed)"]),
    "dialog-options-shortcuts-remove": check_shortcuts(["shortcuts: Save [] (changed)"]),
    "dialog-options-shortcuts-reset": check_shortcuts(["shortcuts: Save [Ctrl+S]"], ["shortcuts: Save [] (changed)"]),
    "start-keymap": lambda o: None if re.search(r"^keymap: \d+ commands, \d+ fixed keys, 0 problems\r?$", o, re.M) else "the keymap has problems",
    "map-keys-bind": check_shortcuts(["menubar: View > Grid > Show grid [Ctrl+Alt+G] (checked)"]),
    "map-keys-altgr": check_shortcuts(["menubar: View > Grid > Show grid [Ctrl+Alt+G]"]),
    "map-keys-field": check_shortcuts(["menubar: View > Grid > Show grid [Ctrl+Alt+G]"]),
    "map-keys-sequence": check_shortcuts(["menubar: View > Grid > Show grid [Ctrl+J, Q] (checked)"]),
    "map-keys-unbound": check_shortcuts(["menubar: View > Grid > Show grid"]),
    "map-keys-saved-fixed": check_shortcuts(["menubar: View > Grid > Show grid [Ctrl+Alt+G]", "menubar: File > Save"]),
})


def write_protected_map(path):
    # A 64 x 64 jungle map of tiles only, with part of a section header at its end: a protection trick.
    def section(name, data):
        return name + struct.pack("<I", len(data)) + data

    with open(path, "wb") as f:
        f.write(section(b"TYPE", b"RAWB") + section(b"VER ", struct.pack("<H", 205)) + section(b"DIM ", struct.pack("<HH", 64, 64)) +
                section(b"ERA ", struct.pack("<H", 4)) + section(b"MTXM", struct.pack("<H", 32) * 64 * 64) + b"END")


def write_starts_map(path):
    # A 64 x 64 jungle map with start locations of Players 1, 2, 9 and 12.
    def section(name, data):
        return name + struct.pack("<I", len(data)) + data

    units = b"".join(struct.pack("<IHHHHHHBBBBIHHII", i + 1, 400 + 320 * i, 1008, 214, 0, 0, 0, owner, 100, 100, 100, 0, 0, 0, 0, 0)
                     for i, owner in enumerate((0, 1, 8, 11)))
    slots = bytes([6] * 2 + [0] * 10)
    with open(path, "wb") as f:
        f.write(section(b"TYPE", b"RAWB") + section(b"VER ", struct.pack("<H", 205)) + section(b"IOWN", slots) + section(b"OWNR", slots) +
                section(b"DIM ", struct.pack("<HH", 64, 64)) + section(b"ERA ", struct.pack("<H", 4)) +
                section(b"MTXM", struct.pack("<H", 32) * 64 * 64) + section(b"UNIT", units))


def write_beacon_map(path):
    # A 64 x 64 jungle map: a Terran Beacon with a Marine behind its middle, and the beacon alone.
    def section(name, data):
        return name + struct.pack("<I", len(data)) + data

    units = b"".join(struct.pack("<IHHHHHHBBBBIHHII", i + 1, x, y, kind, 0, 0, 0, 0, 100, 100, 100, 0, 0, 0, 0, 0)
                     for i, (kind, x, y) in enumerate([(0, 500, 582), (195, 500, 600), (195, 1700, 600)]))
    with open(path, "wb") as f:
        f.write(section(b"TYPE", b"RAWB") + section(b"VER ", struct.pack("<H", 205)) + section(b"DIM ", struct.pack("<HH", 64, 64)) +
                section(b"ERA ", struct.pack("<H", 4)) + section(b"MTXM", struct.pack("<H", 32) * 64 * 64) + section(b"UNIT", units))


def write_korean_map(path):
    # A 64 x 64 jungle map whose title and Marine's name are Korean in CP949, as editors before UTF-8 wrote them.
    def section(name, data):
        return name + struct.pack("<I", len(data)) + data

    texts = [t.encode("cp949") for t in ("\ubcd1\ubaa9 \uc9c0\ub3c4", "SCV\ub97c \ub9c9\ub294 \ud574\ubcd1")]
    at, offsets, data = 2 + 2 * 1024, [], b"\0"
    for t in texts:
        offsets.append(at + len(data))
        data += t + b"\0"
    strings = struct.pack("<H", 1024) + struct.pack("<1024H", *(offsets + [at] * (1024 - len(offsets)))) + data
    # UNIx: 228 "uses the default" bytes, then hit points, shields, armor, build time, minerals, gas, name; 130 x 2 weapon words
    units = (b"\0" + b"\1" * 227 + struct.pack("<I", 40 * 256) * 228 + bytes(2 * 228) + bytes(228) + struct.pack("<H", 360) * 228 +
             bytes(2 * 228) * 2 + struct.pack("<228H", 2, *([0] * 227)) + bytes(2 * 130) * 2)
    with open(path, "wb") as f:
        f.write(section(b"TYPE", b"RAWB") + section(b"VER ", struct.pack("<H", 205)) + section(b"DIM ", struct.pack("<HH", 64, 64)) +
                section(b"ERA ", struct.pack("<H", 4)) + section(b"MTXM", struct.pack("<H", 32) * 64 * 64) +
                section(b"SPRP", struct.pack("<HH", 1, 0)) + section(b"UNIx", units) + section(b"STR ", strings))


def write_typed_project(folder, map_path, here="spawn"):
    # Typed variables, and a trigger with local variables.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Typed.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Typed\nmap: Typed.scx\noutput: Typed_EUD.scx\n\n[generated/triggers.eps]\n")

    def variable(name, kind, holds, initial, **more):
        return {"kind": "variable", "name": name, "type": kind, "holds": holds, "initial": initial, **more}

    def block(kind, **values):
        return {"type": kind, "args": values}

    trigger = {"kind": "trigger", "name": "Typed", "conditions": [block("cond.compare", a="waveType", cmp="==", b="37")], "actions": [
        block("act.newvar", type="Number", name="count", value="0"),
        block("act.setvar", var="waveType", mod="SetTo", value="0"),
        block("act.newvar", type="Location", name="here", value=here),
        block("act.newvar", type="UnitRef", name="target", value=""),
        block("act.setvar", var="count", mod="Add", value="1"),
        block("act.showtext", text="Score: {scores[2]}", where="line1", to="all"),
        block("act.createunit", n="count", unit="waveType", where="here", player="owner")]}
    noted = {"kind": "trigger", "name": "Noted", "conditions": [], "actions": [block("act.setvar", var="waveType", mod="SetTo", value="1")]}
    items = {"kind": "trigger", "name": "Items", "conditions": [], "actions": [  # (an item of a list, and a player's value: TRG-355)
        block("act.listset", list="scores", index="1", mod="Add", value="1"), block("act.listset", list="gold", index="1", mod="Add", value="1"),
        block("act.setvar", var="gold", mod="Add", value="1"), block("act.showtext", text="Gold: {gold[1]}", where="line1", to="all")]}
    # Blocks that can cause the game's EUD error: an item of a list, an address and a technology that the game calculates (TRG-380).
    bonus = {"kind": "trigger", "name": "Bonus", "conditions": [], "actions": [
        block("act.listset", list="scores", index="waveType + 1", mod="Add", value="1"), block("act.setmemory", mod="SetTo", n="1", addr="waveType * 4"),
        block("act.tech", tech="waveType", state="1", player="P1")]}
    doc = {"format": "stardraft-triggers", "version": 9, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [
            variable("waveType", "number", "UnitType", "37"), variable("spawn", "number", "Location", "64"),
            variable("waves", "array", "UnitType", "37", size=4), variable("owner", "number", "Player", "P2"),
            variable("gun", "number", "Dat:weapons", "0"), variable("scores", "array", "", "0", size=8),
            variable("wave_units", "array", "UnitType", "228", size=5, values=["40", "0", "3"]), variable("long_list", "array", "", "7", size=4096, values=["5", "", "20"]), variable("gold", "perplayer", "", "0")]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": []},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [
            trigger, {**noted, "comment": "The first line\nand the second"}, {"kind": "folder", "name": "Again", "children": [noted]}, items, bonus]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


def write_own_project(folder, map_path):
    # An own action and an own condition with parameters, and a trigger that uses them.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Defense.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Defense\nmap: Defense.scx\noutput: Defense_EUD.scx\n\n[generated/triggers.eps]\n")

    def block(kind, **values):
        return {"type": kind, "args": values}

    who = {"name": "who", "type": "Player", "default": "P1"}
    reward = {"kind": "trigger", "name": "Reward", "conditions": [block("cond.always")],
              "params": [who, {"name": "minerals", "type": "Number", "default": "50"}, {"name": "unit", "type": "UnitType", "default": "0"}],
              "actions": [block("act.setresources", mod="Add", n="minerals", res="Ore", player="who"),
                          block("act.createunit", n="1", unit="unit", where="64", player="who")]}
    rich = {"kind": "trigger", "name": "Is rich", "own": "condition", "actions": [],
            "params": [who, {"name": "minerals", "type": "Number", "default": "500"}],
            "conditions": [block("cond.accumulate", player="who", cmp="AtLeast", n="minerals", res="Ore")]}
    trigger = {"kind": "trigger", "name": "Wave bonus", "conditions": [block("own:Is rich", **{"$who": "P1", "$minerals": "500"})],
               "actions": [block("own:Reward", **{"$who": "P1", "$minerals": "100", "$unit": "0"}), block("own:Reward", **{"$who": "P2", "$minerals": "250", "$unit": "37"})]}
    doc = {"format": "stardraft-triggers", "version": 4, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [reward, rich]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": []},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [trigger]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


def write_effects_project(folder, map_path):
    # An effect with two layers, one with none, and a trigger that shows, moves and hides them.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Portal.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Portal\nmap: Portal.scx\noutput: Portal_EUD.scx\n\n[eudTurbo]\n\n[generated/triggers.eps]\n")

    def layer(image, first, last, step, look, x, y, move_y, start, length):
        return {"image": image, "first": first, "last": last, "step": step, "look": look, "x": x, "y": y, "moveX": 0, "moveY": move_y, "start": start, "length": length}

    def effect(name, repeat, layers, **more):
        return {"kind": "variable", "name": name, "type": "effect", "size": 1, "repeat": repeat, "layers": layers, "initial": "", **more}

    def block(kind, **values):
        return {"type": kind, "args": values}

    trigger = {"kind": "trigger", "name": "Hero at the gate", "once": True, "conditions": [block("cond.always")],
               "actions": [block("act.effectshow", effect="firePortal", where="64"), block("act.effectmove", effect="firePortal", where="64"),
                           block("act.effecthide", effect="firePortal"), block("act.effectface", effect="slash", where="64", a="64"), block("act.effectshow", effect="", where="64")]}
    doc = {"format": "stardraft-triggers", "version": 11, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [
            effect("firePortal", True, [layer(215, 0, 8, 3, "red", 0, 10, 0, 0, 48), layer(218, 3, 3, 2, "original", 0, -10, -40, 8, 40)]), effect("newEffect", False, []),
            effect("slash", False, [layer(151, 0, 0, 2, "original", 0, -30, -60, 0, 30)], sounds=[{"sound": "sound\\Misc\\Buzz.wav", "start": 4}])] +
            [{"kind": "variable", "name": name, "type": "number", "initial": "0"} for name in ("kills", "waves")]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": []},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [trigger]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


def write_hero_project(folder, map_path):
    # A unit variable with one unit for each player, one with one unit, and a trigger with both.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Heroes.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Heroes\nmap: Heroes.scx\noutput: Heroes_EUD.scx\n\n[generated/triggers.eps]\n")

    def block(kind, **values):
        return {"type": kind, "args": values}

    trigger = {"kind": "trigger", "name": "Heroes", "conditions": [block("cond.unitalive", unit="hero")], "actions": [
        block("act.unitgive", unit="hero[1]", player="P1"), block("act.setunitvar", unit="hero", var="boss"),
        block("act.createunitvar", unit="0", where="64", player="CurrentPlayer", var="hero")]}
    doc = {"format": "stardraft-triggers", "version": 8, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [
            {"kind": "variable", "name": "hero", "type": "unit", "per": "player", "initial": "", "values": ["@0", "", "", "", "", "", "", ""]},
            {"kind": "variable", "name": "boss", "type": "unit", "initial": "@0"}]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": []},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [trigger]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


def write_button_project(folder, map_path):
    # A trigger with Replace a button: place 1, icon 0.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Buttons.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Buttons\nmap: Buttons.scx\noutput: Buttons_EUD.scx\n\n[generated/triggers.eps]\n")
    trigger = {"kind": "trigger", "name": "Buttons", "conditions": [], "actions": [
        {"type": "act.btnreplace", "args": {"set": "0", "index": "0", "button": "1,0,4359520,4359520,0,0,0,0"}}]}
    doc = {"format": "stardraft-triggers", "version": 5, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": []},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": [trigger]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


# SHL-142: the wheel over a dropdown that a page paints itself. The briefing's Music (Terran, Zerg, Terran) and the unit of a
# block; the Display card's grid (32 pixels, then the size after it); Replace a button's Place and Icon, then OK. (That no page
# leaves a dropdown out: each snapshot checks the ones it paints, kitpaint::dropdownWheelCheck.)
SCRIPTS["wheelcard"] = """command view.grid
click 434,78
wait 200
wheel 470,236,0,-1
"""
SCRIPTS["wheelbutton"] = """click 800,328
wheel 1100,474,0,-2
wheel 1100,502,0,-1
click 1170,652
"""
CASES += [("map-wheel-briefing", ["--workspace", "briefing", "--size", "1600x1000", "--briefing", "demo:4", "--wheel", "1500,807,0,-1",
                                  "--wheel", "1500,807,0,-1", "--wheel", "1500,807,0,1"], "map"),
          ("map-wheel-display-card", ["--size", "1600x1000", "--script", "{script:wheelcard}"], "map"),
          ("map-wheel-replace-button", ["--workspace", "triggers", "--size", "1600x1000", "--trig", "1:0", "--trigsel", "0", "--script", "{script:wheelbutton}", "{buttons}"], "map")]
CHECKS.update({
    "map-wheel-briefing": lambda o: None if o.rfind("; preview music 1") > o.rfind("; preview music 0") >= 0 else "the wheel did not step the preview's music",
    "map-wheel-display-card": lambda o: None if re.search(r"overlays: stepped to \S", o) else "the wheel did not step the grid's size",
    "map-wheel-replace-button": lambda o: None if "act.btnreplace(0,0,3,1," in o else "the wheel did not step the button's place and icon",
})


def write_menu_project(folder, map_path):
    # A shop whose lines cost gold, a second page with a centered line, and a trigger that opens the shop.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Shop.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Shop\nmap: Shop.scx\noutput: Shop_EUD.scx\n\n[eudTurbo]\n\n[generated/triggers.eps]\n")

    def block(kind, **values):
        return {"type": kind, "args": values}

    def line(text, conditions=(), actions=()):
        return {"kind": "line", "text": [block("act.showtext", text=text, where="line0", to="current")], "conditions": list(conditions), "actions": list(actions)}

    def buy(cost, unit):
        return ([block("cond.compare", a="gold", cmp=">=", b=str(cost))],
                [block("act.setvar", mod="Subtract", value=str(cost), var="gold"), block("act.createunit", n="1", unit=str(unit), loc="64", player="CurrentPlayer")])

    def menu(name, lines):
        return {"kind": "variable", "name": name, "type": "menu", "size": 8, "initial": "", "children": lines}

    def draw_button(text, y, key, frame="brackets", color="green"):
        return block("act.drawbutton", name=text, text=text, x="0", y=y, w="96", h="20", font="10", color="green", frame=frame, framecolor=color, outline="off", key=key)

    hide = block("act.menuhide", to="current")
    medic = line("Medic: 75 gold  \x05{stock} left", *buy(75, 34))  # (a stock that all players share)
    medic["conditions"].append(block("cond.compare", a="stock", cmp=">=", b="1"))
    medic["actions"].append(block("act.setvar", mod="Subtract", value="1", var="stock"))
    doc = {"format": "stardraft-triggers", "version": 10, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [
            {"kind": "variable", "name": "gold", "type": "perplayer", "size": 8, "initial": "0", "values": ["200"] * 8},
            menu("shop", [line("\x03Shop: \x04{gold}\x03 gold"), line(""), line("Marine: 50 gold", *buy(50, 0)), medic,
                          line("More", (), [block("act.menushow", menu="help", to="current")]), line("Close", (), [hide])]),
            menu("help", [line("\x13\x03Help"), line("\x13Back to the shop", (), [block("act.menushow", menu="shop", to="current")]), line("\x12Close", (), [hide])]),
            {"kind": "variable", "name": "stock", "type": "number", "size": 8, "initial": "3"},
            {"kind": "variable", "name": "Power", "type": "drawing", "initial": "", "slot": "slot1", "comment": "The player's power and medics", "actions": [
                block("act.drawbox", fill="frame", x="0", y="0", w="130", h="42", color="green", outline="thin"),
                block("act.drawicon", icon="237", x="4", y="4", pixels="bright", color="white", outline="strong"),
                block("act.drawtext", name="Count", text="Medics: {stock}", x="46", y="14", font="10", color="green", outline="thin")]},
            {"kind": "variable", "name": "Buy", "type": "drawing", "initial": "", "actions": [
                block("act.drawtext", name="Count", text="Medics: {stock}", x="0", y="0", font="10", color="white", outline="off"),
                draw_button("Buy a medic", "20", "b"), draw_button("Close", "44", "esc", "frame", "blue")]},
            {"kind": "variable", "name": "Sign", "type": "drawing", "initial": "", "slot": "slot1", "actions": [
                block("act.drawtext", name="Label", text="Shop", x="0", y="0", font="16", color="white", outline="thin")]}]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": [
            {"kind": "trigger", "name": "Title", "conditions": [block("cond.always")], "actions": [
                block("act.textfx", **{"text": "\x13\x03Shop wars: \x04{stock} medics left", "where": "line3", "to": "all", "in": "sweep", "ms": "800", "colors": "fire",
                                       "hold": "still", "s": "4", "out": "fade"}),
                block("act.textfxhide", where="line3", to="all", out="fade", ms="800")]},
            {"kind": "trigger", "name": "Power", "conditions": [block("cond.always")], "actions": [
                block("act.drawshow", drawing="Power", x="8", y="40", to="P1"),
                block("act.drawshowat", drawing="Sign", where="64", to="all"),
                block("act.drawhide", drawing="Power", to="P2"),
                block("act.drawshow", drawing="Buy", x="8", y="90", to="P2")]}]},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [
            {"kind": "trigger", "name": "Open the shop with B", "conditions": [block("cond.keydown", player="P1", key="B"), block("cond.menuopen", menu="shop", player="P1")],
             "actions": [block("act.menushow", menu="shop", to="P1")]},
            {"kind": "trigger", "name": "Buy a medic", "conditions": [block("cond.drawclick", player="P2", button="Buy/Buy a medic")], "actions": [
                block("act.setvar", mod="Subtract", value="1", var="stock"), block("act.drawsettext", label="Power/Count", text="Medics: {stock} left", to="all"),
                block("act.drawturn", state="off", button="Buy/Buy a medic", to="P2")]}]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


def write_card_project(folder, map_path):
    # A hero's command card (a game button, a price, a hidden button, a second page), and a trigger that opens the second page.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Cards.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Cards\nmap: Cards.scx\noutput: Cards_EUD.scx\n\n[eudTurbo]\n\n[generated/triggers.eps]\n")

    def block(kind, **values):
        return {"type": kind, "args": values}

    def button(place, icon, text, key="", off="gray", game="", conditions=(), actions=()):
        return {"kind": "button", "text": [block("act.cardbutton", text=text, place=str(place), icon=str(icon), key=key, off=off, game=game)],
                "conditions": list(conditions), "actions": list(actions)}

    def card(name, units, buttons):
        return {"kind": "variable", "name": name, "type": "card", "size": 8, "initial": "", "values": [str(u) for u in units], "children": buttons}

    def have(n):
        return block("cond.compare", a="gold", cmp=">=", b=str(n))

    def change(how, n, var):
        return block("act.setvar", mod=how, value=str(n), var=var)

    doc = {"format": "stardraft-triggers", "version": 10, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [
            {"kind": "variable", "name": "gold", "type": "perplayer", "size": 8, "initial": "0"},
            card("hero", [0, 20], [
                button(1, 228, "", game="1,228,4358080,4334656,0,0,664,0"),
                button(2, 236, "\x04Dig for gold\nYou have \x03{gold}\x04 gold.", key="q", actions=[change("Add", 10, "gold")]),
                button(3, 238, "\x04Heal: 30 gold", key="w", conditions=[have(30)], actions=[change("Subtract", 30, "gold")]),
                button(5, 240, "\x04Secret", key="e", off="hide", conditions=[have(500)]),
                button(9, 241, "\x04More", key="r", actions=[block("act.cardshow", card="more", to="current")])]),
            card("more", [], [button(9, 236, "\x04Back", key="esc", actions=[block("act.cardback", to="current")])]),
            card("empty", [], [])]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": []},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [
            {"kind": "trigger", "name": "Open more", "conditions": [block("cond.cardopen", card="more", player="P1")],
             "actions": [block("act.cardshow", card="more", to="P1"), block("act.cardset", unit="0", card="hero", to="P1"), block("act.cardreset", unit="0", to="all")]}]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


def write_timer_project(folder, map_path):
    # Three timers (one that nothing starts and that is shorter than a cycle) and a trigger with each of their blocks.
    if os.path.exists(folder):
        return
    os.makedirs(folder)
    shutil.copyfile(map_path, os.path.join(folder, "Timers.scx"))
    with open(os.path.join(folder, "project.stardraft"), "w", encoding="utf-8") as f:
        f.write("[project]\nname: Timers\nmap: Timers.scx\noutput: Timers_EUD.scx\n\n[generated/triggers.eps]\n")

    def timer(name, length, unit, end, start, per, comment=""):
        return {"kind": "variable", "name": name, "comment": comment, "type": "timer", "initial": length, "unit": unit, "end": end, "start": start, "per": per}

    def block(kind, **values):
        return {"type": kind, "args": values}

    trigger = {"kind": "trigger", "name": "Timers", "conditions": [block("cond.timer", timer="waveTimer", state="ends", player="CurrentPlayer")], "actions": [
        block("act.timerdo", do="start", timer="waveTimer", len="10", unit="s", player="CurrentPlayer"),
        block("act.timerdo", do="start", timer="waveTimer", len="", unit="s", player="CurrentPlayer"),
        block("act.timerdo", do="pause", timer="spellCooldown", len="", unit="s", player="P2"),
        block("act.timertime", timer="waveTimer", player="CurrentPlayer", mod="Add", n="5", unit="s"),
        block("act.showtext", text="Next wave: {waveTimer:m}", where="line1", to="all")]}
    doc = {"format": "stardraft-triggers", "version": 5, "categories": [
        {"kind": "category", "id": "definitions", "name": "Definitions", "children": [
            timer("waveTimer", "30", "s", "again", "map", "game", "Time until the next wave"), timer("blink", "10", "f", "stop", "trigger", "game"),
            timer("spellCooldown", "8", "s", "stop", "map", "player")]},
        {"kind": "category", "id": "map_start", "name": "On map start", "children": []},
        {"kind": "category", "id": "trigger_cycle", "name": "On every trigger cycle", "children": [trigger]}]}
    with open(os.path.join(folder, "triggers.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


# Terrain's Move leaves the most common terrain around it (TER-30): a whole hill selected, Move (its button), a drag of the
# selection; the mouse over the place it left, the low ground now. Ctrl+Z gives the hill back. In Tile and in Isometric, and
# in Tile with Options > Terrain move leaves null tiles.
MOVE_HILL = ["--histbox", "mouse,2,2", "--key", "V", "--drag", "700,102-838,232", "--click", "89,463", "--move", "775,160",
             "--drag", "775,160-900,640", "--move", "775,160", "--key", "Ctrl+Z"]
SCRIPTS["movenull"] = "command options.movenull\n"
CASES += [("map-tiles-move-ground", ["--rect"] + MOVE_HILL, "map"), ("map-terrain-move-ground", ["--mode", "terrain"] + MOVE_HILL, "map"),
          ("map-tiles-move-null", ["--script", "{script:movenull}", "--rect"] + MOVE_HILL, "map")]


def check_terrain_move(ground):  # ground: the most common terrain around it fills the place (its two tile groups), else null tiles
    def check(output):
        tiles = lambda d: {int(t.split(":")[0]) >> 4 for t in d["tilehist"].split("|") if t}  # noqa: E731 (the tile groups)
        return expect(output, 7, [
            ("nothing is at the mouse", lambda s: tiles(s[3]) - {0}),
            ("the place that the hill left has the wrong tiles", lambda s: s[5]["tilehist"] != s[3]["tilehist"] and
             (tiles(s[5]) <= {min(tiles(s[5])), min(tiles(s[5])) + 1} and min(tiles(s[5])) > 0 if ground else tiles(s[5]) <= {0})),
            ("Undo did not give the hill back", lambda s: s[6]["tilehist"] == s[3]["tilehist"]),
        ])
    return check


CHECKS.update({"map-tiles-move-ground": check_terrain_move(True), "map-terrain-move-ground": check_terrain_move(True),
               "map-tiles-move-null": check_terrain_move(False)})


# Select in Rectangle, Tile and Custom, and with Isometric's square (TER-30), at 100 %: each tile that the drag touches; with
# Options > Snap terrain selection to nearest tile edges, each side on the tile edge nearest to it. The last drag stays in
# one tile: that tile.
SELECT_EDGES = ["--key", "V", "--key", "Ctrl+0", "--drag", "700,302-838,432", "--drag", "709,310-713,314"]
SCRIPTS["selnearest"] = "command options.selnearest\n"
# A small window (SHL-7): the minimap gives its room to the Terrain palette, whose list has Platform to click.
CASES += [("map-terrain-list-short", ["--mode", "terrain", "--size", "1000x600", "--click", "170,517"], "map")]
CHECKS["map-terrain-list-short"] = lambda o: None if re.search(r"^click 170,517: .*: Painting Platform", o, re.M) else "the list has no Platform to click"
# VIEW-101: a gun trap that is a unit's sprite shows dormant as it is placed (not disabled).
CASES += [("map-sprite-trap", ["--mode", "sprites", "--size", "1300x1000", "--click", "150,558", "--type", "trap", "--wait", "300", "--wheel", "200,750,0,-20",
                               "--wait", "300", "--click", "118,812", "--click", "500,450", "--key", "Esc"], "map")]
CHECKS["map-sprite-trap"] = lambda o: None if re.search(r"^click 500,450: .*: Placed sprite Floor Gun Trap  #209", o, re.M) and " spritesoff=1 " in states(o)[-1][1] + " " \
    else "the trap is not placed, or not dormant"


def check_crig_row(row):
    return lambda output: None if re.search(r"^(?:condition|action) \d+ \(CRIG\): " + re.escape(row) + r"\s*$", output, re.M) else "no row " + row


CHECKS.update({"cmbw-crig-parts": check_crig_row("Var: [name], [=], [10 * (5 + 1)]"),
               "cmbw-crig-wheel": check_crig_row("Set race: [Player 2], [protoss]"),
               "cmbw-crig-wheel-number": check_crig_row("Deaths: [Anywhere], [Player 1], [all units], [>= 4], [<= 2s]"),
               "cmbw-crig-operator-kept": check_crig_row("Deaths: [Anywhere], [Player 1], [all units], [<= 1], [<= 1s]")})
CASES += [("map-select-touched", ["--rect"] + SELECT_EDGES, "map"),
          ("map-select-nearest", ["--script", "{script:selnearest}", "--rect"] + SELECT_EDGES, "map"),
          ("map-select-nearest-kept", ["--settings", "{setting:Settings/SelectNearestEdges=1}", "--rect"] + SELECT_EDGES, "map")]


def check_select_edges(box):  # box: the selection of the first drag, in tiles
    def check(output):
        tiles = lambda d: [int(v) / 32 for v in d["tsel"].split(",")]  # noqa: E731
        return expect(output, 4, [
            ("the drag did not select the right tiles", lambda s: tiles(s[2]) == box),
            ("a short drag did not select the tile under it", lambda s: tiles(s[3])[2] - tiles(s[3])[0] == 1 and tiles(s[3])[3] - tiles(s[3])[1] == 1),
        ])
    return check


CHECKS.update({"map-select-touched": check_select_edges([59, 57, 65, 62]), "map-select-nearest": check_select_edges([60, 57, 64, 61]),
               "map-select-nearest-kept": check_select_edges([60, 57, 64, 61])})


# The middle button held on the Tiles list moves it (TER-132): Drag map, by the mouse's way; Pan map, toward the mouse while
# it is down. No tile is selected.
CASES += [("map-tiles-middle-drag", ["--settings", "{setting:MiddleDrag=1}", "--rect", "--wheel", "200,750,0,-20", "--drag", "200,800-200,700:Middle",
                                     "--drag", "200,700-200,750:Middle"], "map"),
          ("map-tiles-middle-pan", ["--settings", "{setting:MiddleDrag=0}", "--rect", "--wheel", "200,750,0,-20", "--drag", "200,700-200,760:Middle+Hold", "--wait", "400"], "map")]


def check_tiles_middle(drag):
    def check(output):
        s = state_lines(output)
        at = [int(d["tilescroll"].split("/")[0]) for d in s]
        if len(at) != 3 or not at[0]:
            return f"the list was at {at}"
        if any(d["tilepicked"] != "-1" for d in s):
            return "the middle button selected a tile"
        if drag and (at[1] - at[0], at[2] - at[1]) != (100, -50):
            return f"the list did not follow the mouse: {at}"
        return "the list did not move toward the mouse" if not drag and at[2] <= at[0] else None
    return check


CHECKS.update({"map-tiles-middle-drag": check_tiles_middle(True), "map-tiles-middle-pan": check_tiles_middle(False)})


# The Ramp brush with the left-right mirror (TER-133, feedback #165): the ground made flat on both sides of the axis, an
# Elevated Catwalk plateau on each side, and one click on the right one's edge: a ramp there and the opposite ramp on the left
# (the tiles round the mouse at both, before and after). With Remastered's files and with those of StarCraft 1.16.1, whose
# ramps are doodads. ramp_test checks that they are each other's mirror image.
RAMP_SIZE = ["--wheel", "880,640,0,1:Alt"]
RAMP_LOOK = ["--move", "712,685", "--move", "852,685"]
CASES += [("map-ramp-mirror", ["--size", "1500x950", "--mode", "terrain", "--histbox", "mouse,2,2", "--key", "Alt+1", "--click", "125,698"] + RAMP_SIZE * 8 +
           ["--click", "880,650", "--click", "880,590"] + ["--wheel", "880,640,0,-1:Alt"] * 4 +
           ["--wheel", "125,800,0,-20", "--click", "125,820", "--click", "880,640", "--key", "J"] + RAMP_LOOK + ["--click", "905,690"] + RAMP_LOOK +
           ["--key", "Ctrl+Z", "--key", "Ctrl+Y"], "map")]
CHECKS["map-ramp-mirror"] = lambda output: expect(output, 14, [
    ("one click did not make a ramp on each side", lambda s: s[-3]["tilehist"] != s[-6]["tilehist"] and s[-4]["tilehist"] != s[-7]["tilehist"]),
    ("Undo did not take both ramps away", lambda s: s[-2]["doodads"] == s[-6]["doodads"] and s[-2]["terrain"] == s[-6]["terrain"]),
    ("Redo did not bring both ramps back", lambda s: s[-1]["doodads"] == s[-3]["doodads"] and s[-1]["terrain"] == s[-3]["terrain"]),
])


# The Ramp tool before the click (TER-73): on a plateau's edge the ramp shows on the map, which does not change; the click
# then changes it. On flat ground, with no cliff under the brush, no ramp fits (with Remastered's files and 1.16.1's).
CASES += [("map-ramp-preview", ["--size", "1500x950", "--mode", "terrain", "--click", "125,698"] + RAMP_SIZE * 8 +
           ["--click", "880,650", "--click", "880,590"] + ["--wheel", "880,640,0,-1:Alt"] * 4 +
           ["--wheel", "125,800,0,-20", "--click", "125,820", "--click", "880,640", "--key", "J", "--move", "789,250", "--wait", "300",
            "--move", "905,690", "--wait", "300", "--click", "905,690"], "map")]
CHECKS["map-ramp-preview"] = lambda output: expect(output, 11, [
    ("a ramp fits on flat ground", lambda s: s[-4]["ramphover"] == "none/0"),
    ("no preview of a ramp on the edge", lambda s: s[-2]["ramphover"].startswith("fits/") and s[-2]["ramphover"] != "fits/0"),
    ("the preview changed the map", lambda s: s[-2]["terrain"] == s[-4]["terrain"]),
    ("the click made no ramp", lambda s: s[-1]["terrain"] != s[-2]["terrain"]),
])
# Several tiles picked in Tile (feedback): Shift down shows the brush's own size before a click, Shift up the pattern again; V
# keeps the picked tiles, a right click and Esc clear them with the brush (VIEW-12).
TILES_PICKED = "mode terrain\nclick 246,427\nkey B\ndrag 75,700-160,760\nmove 700,400\n"
SCRIPTS.update({"tilesshift": TILES_PICKED + "wait 100\nhold Shift\nwait 100\nhold None\nwait 100\n",
                "tilesunpick": TILES_PICKED + "key V\nkey B\nrclick 700,400\nwait 100\ndrag 75,700-160,760\nkey Esc\n"})
CASES += [("map-tiles-shift-preview", ["--script", "{script:tilesshift}"], "map"), ("map-tiles-unpick", ["--script", "{script:tilesunpick}"], "map")]
CHECKS["map-tiles-shift-preview"] = lambda output: expect(output, 7, [
    ("no pattern before Shift", lambda s: s[-3]["tilescatter"] == "no" and not s[-3]["tilepreview"].startswith("0/")),
    ("Shift did not show the brush's size", lambda s: s[-2]["tilescatter"] == "yes" and s[-2]["tilepreview"].startswith("0/") and s[-2]["tilepreview"] != "0/0"),
    ("the pattern did not come back", lambda s: s[-1]["tilepreview"] == s[-3]["tilepreview"]),
])
CHECKS["map-tiles-unpick"] = lambda output: expect(output, 9, [
    ("V cleared the picked tiles", lambda s: s[-4]["tilepicked"] != "-1"),
    ("the right click did not clear them", lambda s: s[-3]["tilepicked"] == "-1" and s[-3]["tool"] == s[-5]["tool"]),
    ("Esc did not clear them", lambda s: s[-2]["tilepicked"] != "-1" and s[-1]["tilepicked"] == "-1"),
])
# A held Spray goes on at one rate (VIEW-16): 2.4 seconds are at most 15 sprays of 4 units after the first; the old rate gave twice as many.
CASES += [("map-spray-hold", ["--mode", "units", "--click", "1430,433", "--key", "A", "--drag", "700,420-701,420:Hold", "--wait", "2400"], "map")]
CHECKS["map-spray-hold"] = lambda output: (lambda n: None if len(n) == 2 and 74 < n[1] <= 74 + 15 * 4 else f"units after the click and 2.4 seconds: {n}")(
    [int(m) for m in re.findall(r"^(?:drag 700,420-701,420:Hold|wait 2400): (\d+) units", output, re.M)])


# A failed build's line in the Log is a link to its trigger (PRJ-129), with a stand-in for euddraft that says that a line has
# an error (Linux: a script can be the program there). The build shows the trigger, also when the Triggers workspace was not
# open before; then Data, a drag on the line (it selects text), and a click on it.
STAND_IN = {"triggers-log-link"}
if sys.platform.startswith("linux"):
    CASES += [("triggers-log-link", ["--size", "1600x1000", "--workspace", "project", "--log", "--box", "0", "--key", "Ctrl+B", "--wait", "3000", "--click", "47,199",
                                     "--drag", "300,894-500,894", "--click", "400,894", "--wait", "500", "{errproject}"], "map")]


def write_stand_in(home):
    folder = os.path.join(home, "StarDraft", "euddraft", "0.9.9")
    os.makedirs(folder)
    with open(os.path.join(folder, "VERSION"), "w") as f:
        f.write("0.9.9\n")
    with open(os.path.join(folder, "euddraft"), "w") as f:
        f.write(f"#!{sys.executable} -I\nimport sys\nlines = open('generated/triggers.eps', encoding='utf-8').read().split('\\n')\n"
                "n = next(i for i, l in enumerate(lines) if 'sd_timerPause(v_spell' in l) + 1\n"
                "print(f'[Error] Module \"triggers\" Line {n} : Compile failed')\nsys.exit(1)\n")
    os.chmod(os.path.join(folder, "euddraft"), 0o755)


def check_log_link(output):
    u = [d.get("ws") for _, d in ui_lines(output)]
    if "of the triggers' code: Timers, Start, stop or pause a timer" not in output:
        return "the error did not name its trigger and block"
    want = [u[0] if u else "", "triggers", "data", "data", "triggers", "triggers"]
    return None if u == want else f"the workspaces were {u}, not {want}"


CHECKS["triggers-log-link"] = check_log_link


# Each map has its own display (VIEW-131): the grid on in the second map, off in the first, on again in the second; then in the
# first map alone.
CASES += [("map-display-each", ["--settings", "{setting:SmoothPan=0}", "{map}", "--drop", "{map2}", "--wait", "300", "--key", "G", "--key", "Ctrl+Tab", "--key", "Ctrl+Tab",
                                "--key", "G", "--key", "Ctrl+Tab", "--key", "G", "--key", "Ctrl+Tab"], "map")]


def check_display_each(output):
    got = [(d.get("tabs"), d.get("showgrid")) for _, d in ui_lines(output)]
    want = [("2/2", "0"), ("2/2", "1"), ("1/2", "0"), ("2/2", "1"), ("2/2", "0"), ("1/2", "0"), ("1/2", "1"), ("2/2", "0")]
    if got != want:
        return f"the tabs and their grids were {got}, not {want}"
    kept = os.path.join(os.path.dirname(re.search(r"^wrote (.+\.png)\r?$", output, re.M).group(1)), "map-display-each-settings", "Maps")
    grids = {}
    for folder in os.listdir(kept):
        with open(os.path.join(kept, folder, "map.json"), encoding="utf-8") as f:
            grids[folder.rsplit("-", 1)[0]] = "grid=1" in json.load(f)["Display"]
    return None if sorted(grids.values()) == [False, True] else f"the maps' files keep the grids {grids}"


CHECKS["map-display-each"] = check_display_each


# The UI font is another one on each system (check_fonts), so a row of chips is not equally wide: on Linux (Noto Sans) these
# cases click the same control at another place than on Windows (Segoe UI).
LINUX_PLACES = {
    "mod-effects-edit": {"583,288:Pick22": "566,288:Pick22"},  # the + of the first effect
    "mod-effects-condition": {"653,586:Pick1": "606,586:Pick1", "505,586": "471,586"},  # "and", then "Hit points %"
    "mod-effects-mission-wrong": {"975,284": "963,284"},  # the + of the effect
    "mod-values-effects-add": {"583,288": "567,288", "597,288,0,-1": "573,288,0,-1"},  # the +, then "and"
    "mod-values-effects-edit": {"558,288,0,-1": "543,288,0,-1", "518,336,0,1": "509,336,0,1", "675,336,0,-1": "668,336,0,-1",  # "on", "or", "at least"
                                "715,336,0,1": "706,336,0,1", "697,384": "685,384"},  # the number, the + of the third effect
    "mod-values-effects-mission": {"974,250,0,-1": "959,250,0,-1"},  # "on"
    "mod-values-edit": {"303,271": "400,271", "323,241,0,1": "350,241,0,1"},  # the row beside its chips, then the first value's start
    "mod-values-used": {"303,271": "400,271", "323,241,0,1": "350,241,0,1"},
    "mod-scripts-plugin-values": {"772,957": "761,957"},  # the first number of the offset
}
if sys.platform.startswith("linux"):
    for at, (case, options, need) in enumerate(CASES):
        places = LINUX_PLACES.get(case, {})
        if gone := set(places) - set(options):
            sys.exit(f"LINUX_PLACES: {case} has no {sorted(gone)}")
        CASES[at] = (case, [places.get(x, x) for x in options], need)


# The cases of the features of 1.0, which public builds before it do not have (docs/spec/shell.md SHL-150).
NOT_PUBLIC = "not in a public build before 1.0"
DEV_CASES = {name for name, _, _ in CASES if name.startswith("map-timeline-immersive")} | {
    "map-timeline-plain-edges", "map-timeline-video", "dialog-options-immersive", "map-dev-features", "start-theme-swarm", "dialog-options-theme-dominion",
    "dialog-options-theme-accent", "dialog-options-theme-pick"}


def main():
    # (the cases' text is not all ASCII: Korean, Chinese, emoji; a Windows console's code page cannot show it all)
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", help="the SDL program (on macOS: stardraft.app/Contents/MacOS/stardraft)")
    ap.add_argument("--out", help="the folder for the PNGs, the output of each run and summary.txt")
    ap.add_argument("--install", help="a StarCraft: Remastered install (the cases that need game data)")
    ap.add_argument("--map", help="a map to open (the cases that need a map; needs --install)")
    ap.add_argument("--project", help="a project to open (the cases that need a project)")
    ap.add_argument("--cmbwmap", help="a Cosmonarchy BW map (the cases that need the mod; its install must be there)")
    ap.add_argument("--only", help="only these cases (names, comma-separated)")
    ap.add_argument("--scale", default="1", help="the UI scale (default 1, so that the sizes are the same everywhere)")
    ap.add_argument("--timeout", type=int, default=120, help="seconds for each run (default 120)")
    ap.add_argument("--jobs", type=int, default=1, help="runs at the same time (default 1)")
    ap.add_argument("--compare", action="store_true", help="with the repository's map and project: only new failures count")
    ap.add_argument("--no-game-files", action="store_true", help="the cases that need a map or a project but no game files")
    ap.add_argument("--write-list", action="store_true", help="with one of the two: write its list from this run's results")
    ap.add_argument("--list", action="store_true", help="show the cases and exit")
    a = ap.parse_args()

    if a.compare and a.no_game_files:
        ap.error("--compare or --no-game-files, not both")
    if a.compare and not a.install:
        ap.error("--compare needs --install")
    if a.write_list and (a.only or not (a.compare or a.no_game_files)):
        ap.error("--write-list goes with --compare or --no-game-files, and without --only")
    listed = set()
    if a.compare or a.no_game_files:
        if not a.out:
            ap.error("--out is necessary")
        a.map = os.path.join(TEST_DATA, "map.scx")
        # (a copy: some cases change the project)
        a.project = os.path.join(tempfile.mkdtemp(prefix="project-", dir=made_folder(a.out)), "project", "project.stardraft")
        shutil.copytree(os.path.join(TEST_DATA, "project"), os.path.dirname(a.project))
        listed = read_list(KNOWN_FAILURES if a.compare else NO_GAME_FILES)
    if a.no_game_files:
        a.install = tempfile.mkdtemp(prefix="no-game-files-", dir=a.out)
        a.only = a.only or (None if a.write_list else ",".join(sorted(listed)))
    have = {"": True, "data": bool(a.install), "map": bool(a.map and a.install), "project": bool(a.project), "cmbw": bool(a.cmbwmap)}
    only = set(a.only.split(",")) if a.only else None
    if only:
        unknown = only - {name for name, _, _ in CASES}
        if unknown:
            ap.error("no such case: " + ", ".join(sorted(unknown)))
    if a.list:
        for name, args, needs in CASES:
            print(f"{name:24} {' '.join(args):50} {needs or '-'}")
        return 0
    if not a.exe or not a.out:
        ap.error("--exe and --out are necessary")
    os.makedirs(a.out, exist_ok=True)
    a.out = os.path.abspath(a.out)  # (the {out} of a case: the program may run in another folder)
    CHECKS["dialog-options-agents-set-up"] = check_agents_set_up(os.path.join(a.out, "agent programs"))
    a.exe = os.path.abspath(a.exe)  # (Windows starts no program by a relative path with "/": build/Release/x.exe)
    # The cases open a copy of --map, never the file itself: one that saves (or whose Save as failed: a full disk) must not
    # write over an installed map.
    mapfolder = os.path.dirname(a.map or "")
    if a.map:
        copies = os.path.join(a.out, "map")
        os.makedirs(copies, exist_ok=True)
        a.map = shutil.copyfile(a.map, os.path.join(copies, os.path.basename(a.map)))
    env = dict(os.environ)
    if sys.platform != "darwin":  # (on macOS the offscreen driver has no Metal device: SDL's own driver, no window)
        env.setdefault("SDL_VIDEODRIVER", "offscreen")
    if a.install:
        env["STARDRAFT_INSTALL"] = a.install
    # Linux: Noto Sans, not the desktop's UI font (canvas_imgui.cpp), so that the text and the places the cases click
    # are the same on each computer.
    env.setdefault("STARDRAFT_FONT", "noto")

    no_loader = os.path.join(a.out, "no-loader.txt")  # (NO_LOADER: a text file in the place of the program that starts mods)
    if any(name in NO_LOADER for name, _, _ in CASES if not only or name in only):
        with open(no_loader, "w", encoding="utf-8") as f:
            f.write("not a program\n")
    # First each case's command and files, one after the other (the files that runs share are written once); then
    # the runs, --jobs at the same time.
    planned, written = [], set()

    def write_once(path, write):
        if path not in written:
            write()
            written.add(path)

    for name, args, needs in CASES:
        if only and name not in only:
            continue
        # (the cases of a mod need StarCraft: Remastered's files; mod-public only opens the mod, with the files of any version)
        if not have[needs] or (name in NO_LOADER and sys.platform != "win32") or ((a.no_game_files or (a.compare and name != "mod-public")) and needs and name.startswith("mod-")):
            planned.append((name, None))
            continue
        png = os.path.join(a.out, name + ".png")
        if os.path.exists(png):
            os.replace(png, png + ".old")  # (a PNG from an earlier run does not count; never deleted)
        cmd = [a.exe]
        given = any("{map}" in x or "{project}" in x or x in ("{watchmap}", "{snapmap}", "{protectedmap}", "{koreanmap}", "{startsmap}", "{beaconmap}", "{timers}", "{effects}", "{menus}", "{cards}", "{buttons}", "{errproject}", "{typed}", "{typededit}", "{typedlocs}", "{defense}", "{ownorder}", "{heroes}") for x in args)  # (the path is in the options)
        # {newdir}: a new empty folder in --out for each run (a folder is never deleted)
        newdir = tempfile.mkdtemp(prefix=name + "-", dir=a.out) if any("{newdir}" in x for x in args) else ""
        # {kodir}: the same, its name in Korean with spaces (a path that is not ASCII: the save and the open)
        kodir = tempfile.mkdtemp(prefix=name + " \ud55c\uad6d \ud3f4\ub354 ", dir=a.out) if any("{kodir}" in x for x in args) else ""
        # {pfdir}: a new folder named "Program Files" in --out (a map there: File > Save asks for another place)
        pfdir = ""
        if any("{pfdir}" in x for x in args):
            pfdir = os.path.join(tempfile.mkdtemp(prefix=name + "-", dir=a.out), "Program Files")
            os.makedirs(pfdir)
        wav = os.path.join(a.out, "drop-sound.wav")
        if any("{wav}" in x for x in args) and not os.path.exists(wav):
            write_wav(wav)
        wirepng = os.path.join(a.out, "Ship.png")
        photojpg, photopng = os.path.join(a.out, "Photo.jpg"), os.path.join(a.out, "Photo.png")
        musicwav, dotpng = os.path.join(a.out, "Theme.wav"), os.path.join(a.out, "Logo.png")
        sheetpng = os.path.join(a.out, "Sheet.png")
        komusicwav, kodotpng = os.path.join(a.out, "\ud14c\ub9c8.wav"), os.path.join(a.out, "\ub85c\uace0.png")
        shotpcx = os.path.join(a.out, "shot.pcx")
        if any("{shotpcx}" in x for x in args):
            write_once(shotpcx, lambda: write_shot_pcx(shotpcx))
        if any("{komusicwav}" in x for x in args):
            write_once(komusicwav, lambda: write_music_wav(komusicwav))
        if any("{kodotpng}" in x for x in args):
            write_once(kodotpng, lambda: write_dot_png(kodotpng))
        if any("{musicwav}" in x for x in args):
            write_once(musicwav, lambda: write_music_wav(musicwav))
        if any("{wirepng}" in x for x in args):
            write_once(wirepng, lambda: write_wire_png(wirepng))
        if any("{photojpg}" in x for x in args):
            write_once(photojpg, lambda: write_photo_jpg(photojpg))
        if any("{photopng}" in x for x in args):
            write_once(photopng, lambda: write_photo_png(photopng))
        if any("{sheetpng}" in x or "modsheetdrop" in x or "modunitart" in x for x in args):
            write_once(sheetpng, lambda: write_sheet_png(sheetpng))
        if any("{dotpng}" in x for x in args):
            write_once(dotpng, lambda: write_dot_png(dotpng))
        release = os.path.join(a.out, "release-latest.json")
        e2s = os.path.join(a.out, "import-sample.e2s")

        def write_text(path, text):
            def write():
                with open(path, "w", encoding="utf-8") as f:
                    f.write(text)
            return write
        if any("{release}" in x for x in args):
            write_once(release, write_text(release, RELEASE_JSON))
        if any("{e2s}" in x for x in args):
            write_once(e2s, write_text(e2s, IMPORT_E2S.replace("{map}", a.map or "")))  # (text mode: CRLF on Windows, as EUD Editor 2 writes)
        agents = os.path.join(a.out, "agent programs")  # {agents}: stand-ins for the programs of Claude Code and Codex
        if any("{agents}" in x for x in args):
            write_once(agents, lambda: write_agents(agents))
        timers = os.path.join(a.out, "timers")
        errproject = os.path.join(a.out, name + "-errproject")  # {errproject}: {timers} for one case (it builds), and the stand-in for euddraft
        if any("{errproject}" in x for x in args):
            write_once(errproject, lambda: (write_timer_project(errproject, a.map), write_stand_in(errproject + "-euddraft")))
        map2 = os.path.join(a.out, name + "-map2.scx")  # {map2}: a copy of the map with another name
        if any("{map2}" in x for x in args):
            shutil.copyfile(a.map, map2)
        buttons = os.path.join(a.out, "buttons")
        if any("{buttons}" in x for x in args):
            write_once(buttons, lambda: write_button_project(buttons, a.map))
        menus = os.path.join(a.out, "menus")
        if any("{menus}" in x for x in args):
            write_once(menus, lambda: write_menu_project(menus, a.map))
        cards = os.path.join(a.out, "cards")
        if any("{cards}" in x for x in args):
            write_once(cards, lambda: write_card_project(cards, a.map))
        if any("{timers}" in x for x in args):
            write_once(timers, lambda: write_timer_project(timers, a.map))
        typed = os.path.join(a.out, "typed")
        if any("{typed}" in x for x in args):
            write_once(typed, lambda: write_typed_project(typed, a.map))
        typededit = os.path.join(a.out, name + "-project")  # (the case changes it: one of its own)
        if any("{typededit}" in x for x in args):
            shutil.rmtree(typededit, ignore_errors=True)
            write_typed_project(typededit, a.map)
        if any("{typedlocs}" in x for x in args):  # (a trigger that uses location 1)
            shutil.rmtree(typededit, ignore_errors=True)
            write_typed_project(typededit, a.map, "1")
        effects = os.path.join(a.out, "effects")
        if any("{effects}" in x for x in args):
            write_once(effects, lambda: write_effects_project(effects, a.map))
        defense = os.path.join(a.out, "defense")
        if any("{defense}" in x for x in args):
            write_once(defense, lambda: write_own_project(defense, a.map))
        ownorder = os.path.join(a.out, "ownorder")  # (the case changes it)
        if any("{ownorder}" in x for x in args):
            shutil.rmtree(ownorder, ignore_errors=True)
            write_own_project(ownorder, a.map)
        heroes = os.path.join(a.out, "heroes")
        if any("{heroes}" in x for x in args):
            write_once(heroes, lambda: write_hero_project(heroes, a.map))
        htmllong = os.path.join(a.out, "html-view-long.html")
        if any("{htmllong}" in x for x in args):  # (items of every length: some wrap at one of the two widths only)
            items = "".join(f"<li>{'word ' * 8}{'i' * n}{' word' * 6}</li>\n" for n in range(1, 90))
            write_once(htmllong, write_text(htmllong, f'<html><body><ul>{items}<li><a href="https://example.com/last">The last line</a></li></ul></body></html>'))
        htmlpage = os.path.join(a.out, "html-view-page.html")
        if any("{htmlpage}" in x for x in args):
            write_once(htmlpage, lambda: write_html_page(htmlpage))
        releaseold = os.path.join(a.out, "release-older.json")
        if any("{releaseold}" in x for x in args):
            write_once(releaseold, write_text(releaseold, RELEASE_OLD_JSON))
        oldsettings, legacyhive = os.path.join(a.out, "old-settings.json"), os.path.join(a.out, "legacy-settings.hive")
        sdsettings = os.path.join(a.out, "sd-settings.json")  # {sdsettings}: standard definition graphics
        nosnapsettings = os.path.join(a.out, "nosnap-settings.json")  # {nosnapsettings}: Snap buildings to tiles off
        floatpalsettings = os.path.join(a.out, "floatpal-settings.json")  # {floatpalsettings}: the terrain palette floats
        if any("{floatpalsettings}" in x for x in args):
            write_once(floatpalsettings, write_text(floatpalsettings, json.dumps(
                {"Layout/TerrainPaletteFloating": 1, "Layout/TerrainPaletteX": 400, "Layout/TerrainPaletteY": 200,
                 "Layout/TerrainPaletteWidth": 320, "Layout/TerrainPaletteHeight": 480, "Layout/UnitPaletteFloating": 1,
                 "Layout/UnitPaletteX": 700, "Layout/UnitPaletteY": 220, "Layout/UnitPaletteWidth": 300,
                 "Layout/UnitPaletteHeight": 420})))
        simfieldsettings = os.path.join(a.out, "simfield-settings.json")  # {simfieldsettings}: mining with 1 worker for each mineral field, Zerg
        simboostsettings = os.path.join(a.out, "simboost-settings.json")  # {simboostsettings}: 1 worker for each mineral field, Protoss, the cycle boost on (6 s)
        if any("{simboostsettings}" in x for x in args):
            write_once(simboostsettings, write_text(simboostsettings, json.dumps({"SimWorkerKind": 0, "SimWorkersPerField": 1, "SimRaces": 2, "SimSearchCycle": 6, "SimBoostCycle": 1})))
        rushunitsettings = os.path.join(a.out, "rushunit-settings.json")  # {rushunitsettings}: the rush's unit: a Vulture (Terran), the fog of war: what all players see
        layersinfosettings = os.path.join(a.out, "layersinfo-settings.json")  # {layersinfosettings}: the map layers' one-time note seen, Map layers on
        if any("{layersinfosettings}" in x for x in args):
            write_once(layersinfosettings, write_text(layersinfosettings, json.dumps({"MapLayersInfoShown": 1, "Settings/ShowMapLayers": 1})))
        symmetrystartsettings = os.path.join(a.out, "symmetry-start-settings.json")
        if any("{symmetrystartsettings}" in x for x in args):
            write_once(symmetrystartsettings, write_text(symmetrystartsettings, json.dumps({"Settings/SymmetryOptions": 1})))
        rushfogsettings = os.path.join(a.out, "rushfog-settings.json")  # {rushfogsettings}: the rush's fog of war: what all players see
        if any("{rushfogsettings}" in x for x in args):
            write_once(rushfogsettings, write_text(rushfogsettings, json.dumps({"SimRushFog": -2})))
        if any("{rushunitsettings}" in x for x in args):
            write_once(rushunitsettings, write_text(rushunitsettings, json.dumps({"SimRushUnit": 2, "SimRaces": 1, "SimRushFog": -2})))
        simgassettings = os.path.join(a.out, "simgas-settings.json")  # {simgassettings}: Mine gas with 3 workers
        if any("{simgassettings}" in x for x in args):
            write_once(simgassettings, write_text(simgassettings, json.dumps({"SimMineGas": 1, "SimGasWorkers": 3})))
        if any("{simfieldsettings}" in x for x in args):
            write_once(simfieldsettings, write_text(simfieldsettings, json.dumps({"SimWorkerKind": 0, "SimWorkersPerField": 1, "SimRaces": 3})))
        keyssettings = os.path.join(a.out, "keys-settings.json")  # {keyssettings}: saved keys, two of them fixed keys (R, Esc)
        if any("{keyssettings}" in x for x in args):
            write_once(keyssettings, write_text(keyssettings, json.dumps({"Keys/Version": 1, "Keys/view.grid": ["R", "Ctrl+Alt+G"], "Keys/file.save": ["Esc"]})))
        if any("{sdsettings}" in x for x in args):
            write_once(sdsettings, write_text(sdsettings, json.dumps({"Settings/Quality": 0})))
        if any("{nosnapsettings}" in x for x in args):
            write_once(nosnapsettings, write_text(nosnapsettings, json.dumps({"Settings/SnapBuildings": 0})))
        if any("{oldsettings}" in x for x in args):
            write_once(oldsettings, lambda: write_old_settings(oldsettings, a.out))
        if any("{legacyhive}" in x for x in args):
            write_once(legacyhive, lambda: write_legacy_hive(legacyhive))
        # {maps}: the game's maps folder (Maps, or StarCraft/Maps, in the install; else the folder of --map)
        maps = next((d for d in (os.path.join(a.install or "", "Maps"), os.path.join(a.install or "", "StarCraft", "Maps"))
                     if a.install and os.path.isdir(d)), mapfolder)
        # {mapperfile}: the mod author's terrain rules (src/mods/cmbw_mapper_rules.inc) as a .isom file in --out
        mapperfile = os.path.join(a.out, "mapper_cm.isom")
        if any("{mapperfile}" in x for x in args):
            def write_mapper():
                text = open(os.path.join(ROOT, "src", "mods", "cmbw_mapper_rules.inc"), encoding="ascii").read()
                body = "".join(l for l in text.splitlines() if not l.startswith("//"))
                with open(mapperfile, "wb") as f:
                    f.write(bytes(int(x) for x in re.findall(r"(\d+),", body)))
            write_once(mapperfile, write_mapper)
        protectedmap = os.path.join(a.out, "protected.chk")
        if any("{protectedmap}" in x for x in args):
            write_once(protectedmap, lambda: write_protected_map(protectedmap))
        startsmap = os.path.join(a.out, "starts.chk")
        if any("{startsmap}" in x for x in args):
            write_once(startsmap, lambda: write_starts_map(startsmap))
        beaconmap = os.path.join(a.out, "beacons.chk")
        if any("{beaconmap}" in x for x in args):
            write_once(beaconmap, lambda: write_beacon_map(beaconmap))
        koreanmap = os.path.join(a.out, "korean.chk")
        if any("{koreanmap}" in x for x in args):
            write_once(koreanmap, lambda: write_korean_map(koreanmap))
        watchmap = os.path.join(a.out, f"{name}-watch-map.scm")  # (the case writes over it)
        if a.install and any("{watchmap}" in x for x in args) and os.path.exists(os.path.join(maps, "(2)Challenger.scm")):
            shutil.copyfile(os.path.join(maps, "(2)Challenger.scm"), watchmap)
        lightmod = os.path.join(a.out, name + "-lightmod")  # {lightmod}: a copy of tools/tests/data/light-mod (the case writes in it)
        if any("{lightmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "light-mod"), lightmod, dirs_exist_ok=True)
        listmod = os.path.join(a.out, name + "-listmod")  # {listmod}: a mod with its own mission list
        if any("{listmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "list-mod"), listmod, dirs_exist_ok=True)
        fitmod = os.path.join(a.out, name + "-fitmod")  # {fitmod}: a mod with two missions of Brood War in a StarCraft campaign
        if any("{fitmod}" in x for x in args):
            os.makedirs(os.path.join(fitmod, "samase"), exist_ok=True)
            with open(os.path.join(fitmod, "samase", "mtl_campaign.ini"), "wb") as f:
                f.write(b"[terran]\r\nmap = 57, 49, terran\r\nmap = 58, 33, terran\r\n")
        langmod = os.path.join(a.out, name + "-langmod")  # {langmod}: a mod with texts for all languages, and Korean, Russian and Chinese ones
        aicemod = os.path.join(a.out, name + "-aicemod")  # {aicemod}: a mod with the plugin aice and one script with its commands
        if any("{aicemod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "aice-mod"), aicemod, dirs_exist_ok=True)
        bigaicemod = os.path.join(a.out, name + "-bigaicemod")  # {bigaicemod}: the same with 90 KB of scripts before it, and one with a problem behind it
        if any("{bigaicemod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "aice-mod"), bigaicemod, dirs_exist_ok=True)
            script = os.path.join(bigaicemod, "scripts", "iscript.txt")
            head = ".headerstart\nIsId {0}\nType 1\nInit Large{0}\nDeath [NONE]\n.headerend\n\nLarge{0}:\n"
            with open(script, encoding="utf-8", newline="") as f:
                text = f.read()
            with open(script, "w", encoding="utf-8", newline="") as f:
                f.write("".join(head.format(n) + "\twait 1\n" * 15000 + "\tend\n\n" for n in (2000, 2001, 2002)) + text + "\n" + head.format(2003) + "\tno_command\n\tend\n")
        if any("{langmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "lang-mod"), langmod, dirs_exist_ok=True)
        xmlmod = os.path.join(a.out, name + "-xmlmod")  # {xmlmod}: a mod with its texts in a stat_txt.xml
        if any("{xmlmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "xml-mod"), xmlmod, dirs_exist_ok=True)
        screenmod = os.path.join(a.out, name + "-screenmod")  # {screenmod}: a mod whose main menu has two controls
        if any("{screenmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "screen-mod"), screenmod, dirs_exist_ok=True)
        setmod = os.path.join(a.out, name + "-setmod")  # {setmod}: a mod with settings of every kind
        if any("{setmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "settings-mod"), setmod, dirs_exist_ok=True)
        bigmod = os.path.join(a.out, name + "-bigmod")  # {bigmod}: a mod with one AI script of 25 KB: 1,500 parts, each with a jump to another
        if any("{bigmod}" in x for x in args):
            os.makedirs(os.path.join(bigmod, "scripts"), exist_ok=True)
            code = b"".join(struct.pack("<BBHBBBHBHBHH", 0x06, k % 200 + 1, 106, 80, 0x4C, k % 9 + 1, 0, 0x02, k + 1, 0x01, 7, 4 + (k * 7) % 1500 * 17) for k in range(1500)) + b"\x24"
            with open(os.path.join(bigmod, "scripts", "aiscript.bin"), "wb") as f:
                f.write(struct.pack("<I", 4 + len(code)) + code + b"SDbg" + struct.pack("<III", 4, 0, 0) + bytes(4))
        effectmod = os.path.join(a.out, name + "-effectmod")  # {effectmod}: a mod with unit effects of every kind
        if any("{effectmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "effects-mod"), effectmod, dirs_exist_ok=True)
        valuesmod = os.path.join(a.out, name + "-valuesmod")  # {valuesmod}: a mod with saved values, and unit effects that ask for them
        if any("{valuesmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "values-mod"), valuesmod, dirs_exist_ok=True)
        missionmod = os.path.join(a.out, name + "-missionmod")  # {missionmod}: the same, and its first Terran mission has settings of its own
        if any("{missionmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "settings-mod"), missionmod, dirs_exist_ok=True)
            with open(os.path.join(missionmod, "samase", "mtl.ini"), "a", newline="") as f:
                f.write("\n[sound_remaps]\n300 = 301\n302 = 303\n304 = 305\n")
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "mission-settings"), os.path.join(missionmod, "campaign", "terran", "terran01", "samase"), dirs_exist_ok=True)
        wrongmod = os.path.join(a.out, name + "-wrongmod")  # {wrongmod}: the same, with a mission's settings that mtl does not take
        if any("{wrongmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "settings-mod"), wrongmod, dirs_exist_ok=True)
            os.makedirs(os.path.join(wrongmod, "campaign", "terran", "terran01", "samase"), exist_ok=True)
            with open(os.path.join(wrongmod, "campaign", "terran", "terran01", "samase", "mtl_map.ini"), "w", newline="") as f:
                f.write("[timers]\nnonsense = 1\n\n[upgrade.60.level.0]\nunits = 5\nhp_regen = 8\n")
        changemod = os.path.join(a.out, name + "-changemod")  # {changemod}: effects at level 0 and for each level, and an aura with values that do nothing
        if any("{changemod}" in x for x in args):
            os.makedirs(os.path.join(changemod, "samase"), exist_ok=True)
            with open(os.path.join(changemod, "samase", "plugins"), "w", newline="") as f:
                f.write("samase/mtl.dll\n")
            with open(os.path.join(changemod, "samase", "mtl.ini"), "w", newline="") as f:
                f.write("[upgrade.55.level.0]\nunits = 0\nhp_regen = 4\n\n[upgrade.55.level.1]\nunits = 0\nhp_regen = 8\n\n[upgrade.54.level.0]\nunits = 3\nhp_regen = 4\n\n"
                        "[upgrade.53.level.1]\nunits = 5\nset_unit_id = 6\n\n[aura]\nsource_unit = 34\nradius = bw_circle 128\naffected_players = 13\nshow_energy = 1\ncooldown = 5 + upgrade(player, 52)\n\n"
                        "[sound_remaps]\n300 = 301 if upgrade(player, 51) >= 1\n")
        brokenmod = os.path.join(a.out, name + "-brokenmod")  # {brokenmod}: the same, with a mission's file that is no text
        if any("{brokenmod}" in x for x in args):
            shutil.copytree(os.path.join(ROOT, "tools", "tests", "data", "settings-mod"), brokenmod, dirs_exist_ok=True)
            os.makedirs(os.path.join(brokenmod, "campaign", "terran", "terran01", "samase"), exist_ok=True)
            with open(os.path.join(brokenmod, "campaign", "terran", "terran01", "samase", "mtl_map.ini"), "wb") as f:
                f.write("[timers]\r\nstim = 5\r\n".encode("utf-16"))
        paths = dict(map2=map2, snapmap=os.path.join(ROOT, "tools", "tests", "data", "snapshots", "map.scx"), errproject=errproject, brokenmod=brokenmod, changemod=changemod, wrongmod=wrongmod, valuesmod=valuesmod, missionmod=missionmod, lightmod=lightmod, fitmod=fitmod, screenmod=screenmod, langmod=langmod, xmlmod=xmlmod, aicemod=aicemod, bigaicemod=bigaicemod, setmod=setmod, effectmod=effectmod, bigmod=bigmod, listmod=listmod, agents=agents, protectedmap=protectedmap, koreanmap=koreanmap, startsmap=startsmap, beaconmap=beaconmap, watchmap=watchmap, maps=maps, map=a.map or "", mapperfile=mapperfile, cmbwmap=a.cmbwmap or "", cmbwinstall=cmbw_install(a.cmbwmap or ""), crigmap=crig_map(a.cmbwmap or ""), project=a.project or "", install=a.install or "", root=ROOT, out=a.out, newdir=newdir,
                     kodir=kodir, wav=wav, shotpcx=shotpcx, musicwav=musicwav, sheetpng=sheetpng, dotpng=dotpng, wirepng=wirepng, photojpg=photojpg, photopng=photopng, komusicwav=komusicwav, kodotpng=kodotpng, release=release, oldsettings=oldsettings, legacyhive=legacyhive, pfdir=pfdir,
                     releaseold=releaseold, htmllong=htmllong, symmetrystartsettings=symmetrystartsettings, nosnapsettings=nosnapsettings, sdsettings=sdsettings, keyssettings=keyssettings, simfieldsettings=simfieldsettings, simgassettings=simgassettings, simboostsettings=simboostsettings, rushunitsettings=rushunitsettings, rushfogsettings=rushfogsettings, layersinfosettings=layersinfosettings, floatpalsettings=floatpalsettings, htmlpage=htmlpage, e2s=e2s,
                     timers=os.path.join(timers, "project.stardraft"), effects=os.path.join(effects, "project.stardraft"), menus=os.path.join(menus, "project.stardraft"), cards=os.path.join(cards, "project.stardraft"), buttons=os.path.join(buttons, "project.stardraft"), typed=os.path.join(typed, "project.stardraft"), typededit=os.path.join(typededit, "project.stardraft"), typedlocs=os.path.join(typededit, "project.stardraft"), defense=os.path.join(defense, "project.stardraft"), ownorder=os.path.join(ownorder, "project.stardraft"),
                     heroes=os.path.join(heroes, "project.stardraft"))

        def script(m):  # {script:<name>}: SCRIPTS[name] with the paths, as a file in --out
            path = os.path.join(a.out, f"{name}-{m.group(1)}.txt")
            with open(path, "w", encoding="utf-8") as f:
                f.write(SCRIPTS[m.group(1)].replace("{n}", "\0").format(**paths).replace("\0", "{n}"))
            return path.replace("{", "{{").replace("}", "}}")
        def leftwidth(m):  # {leftwidth:<n>}: a settings file with the left side bar n px wide (96 dpi)
            path = os.path.join(a.out, f"leftwidth-{m.group(1)}-settings.json")
            write_once(path, write_text(path, json.dumps({"Layout/LeftWidth": int(m.group(1))})))
            return path.replace("{", "{{").replace("}", "}}")
        def setting(m):  # {setting:<name>=<number>,...}: a settings file with only those settings
            path = os.path.join(a.out, f"{re.sub('[/=,]', '-', m.group(1))}-settings.json")
            write_once(path, write_text(path, json.dumps({k: int(v) for k, v in (x.split("=") for x in m.group(1).split(","))})))
            return path.replace("{", "{{").replace("}", "}}")
        def knownchoices(m):  # {knownchoices:<type>=<codes>}: the setting KnownChoices with that type's choices (no codes: with none)
            path = os.path.join(a.out, f"knownchoices-{m.group(1) or 'none'}-{m.group(2).replace(',', '-')[:60]}-settings.json")
            lists = ["\t".join([m.group(1)] + m.group(2).split(","))] if m.group(1) else []
            write_once(path, write_text(path, json.dumps({"KnownChoices": lists} if lists else {})))
            return path.replace("{", "{{").replace("}", "}}")
        def recentgrid(m):  # {recentgrid:<rows>}: 12 of the maps folder's maps as the recent maps, as cards in that many rows
            path = os.path.join(a.out, f"recentgrid-{m.group(1)}-settings.json")
            found = sorted(os.path.join(maps, f) for f in os.listdir(maps) if f.lower().endswith((".scm", ".scx")))[:12] if os.path.isdir(maps) else []
            write_once(path, write_text(path, json.dumps({"RecentMaps": found, "Layout/RecentList": 0, "Layout/RecentRows": int(m.group(1))})))
            return path.replace("{", "{{").replace("}", "}}")
        args = [re.sub(r"\{recentgrid:(\d+)\}", recentgrid, x) for x in args]
        args = [re.sub(r"\{knownchoices:(\w*)=([^}]*)\}", knownchoices, x) for x in args]
        args = [re.sub(r"\{setting:([\w/]+=\d+(?:,[\w/]+=\d+)*)\}", setting, x) for x in args]
        args = [re.sub(r"\{leftwidth:(\d+)\}", leftwidth, re.sub(r"\{script:(\w+)\}", script, x)).format(**paths) for x in args]
        # The mining controls write preferences. Never let a snapshot change the user's settings.
        if name.startswith("map-sim") and "--settings" not in args:
            settings = os.path.join(a.out, name + "-settings.json")
            write_once(settings, write_text(settings, "{}"))
            args += ["--settings", settings]
        # A settings file is the case's own, in its own folder: the program keeps each map's display and tools in Maps beside it.
        if "--settings" in args:
            at = args.index("--settings") + 1
            own = os.path.join(made_folder(os.path.join(a.out, name + "-settings")), os.path.basename(args[at]))
            if os.path.exists(args[at]):
                shutil.copyfile(args[at], own)
            args[at] = own
        if needs == "map" and not given:
            cmd.append(a.map)
        elif needs == "project" and not given:
            cmd.append(a.project)
        cmd += ["--snapshot", png, "--scale", a.scale]
        if a.install:
            cmd += ["--install", a.install]
        cmd += args
        if name in DEV_CASES:
            cmd.append("--dev-features")  # (a public build says that it does not have them, and the case is skipped)
        planned.append((name, (cmd, png)))

    lock = threading.Lock()  # (one run's output at a time)

    def run_case(name, cmd, png):
        if a.jobs <= 1:
            print(f"::group::{name}: {' '.join(cmd)}", flush=True)
        try:
            run = subprocess.run(cmd, env={**env, "STARDRAFT_SAMASE": no_loader} if name in NO_LOADER else {**env, "XDG_DATA_HOME": os.path.join(a.out, name + "-errproject-euddraft")} if name in STAND_IN else env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=a.timeout)
            output, code = run.stdout.decode("utf-8", "replace"), run.returncode
        except subprocess.TimeoutExpired as e:
            output, code = (e.stdout or b"").decode("utf-8", "replace") + f"\n(timed out after {a.timeout} s)", None
        except OSError as e:
            output, code = f"could not start: {e}", None
        with open(os.path.join(a.out, name + ".txt"), "w", encoding="utf-8") as f:
            f.write(" ".join(cmd) + "\n\n" + output)
        if name in DEV_CASES and code == 0 and "features of 1.0: not in this build" in output:
            with lock:
                print(f"{name}: skipped (not in a public build before 1.0)", flush=True)
            return NOT_PUBLIC
        problem = f"exit code {code}" if code != 0 else png_check(png)
        if not problem and "(WRONG)" in output:  # (a check the run prints, as --cursors)
            problem = "a check printed (WRONG)"
        if not problem and name in CHECKS:
            try:
                problem = CHECKS[name](output)
            except (IndexError, KeyError, ValueError, AttributeError, TypeError) as e:  # (output that the check does not know)
                problem = f"the check stopped: {type(e).__name__}: {e}"
        with lock:
            if a.jobs > 1:
                print(f"::group::{name}: {' '.join(cmd)}")
            print(output, end="" if output.endswith("\n") else "\n")
            print("::endgroup::", flush=True)
            print(f"{name}: FAILED ({problem})" if problem else f"{name}: passed", flush=True)
        return problem

    runs = [(name, plan) for name, plan in planned if plan]
    if a.jobs <= 1:
        problems = {name: run_case(name, *plan) for name, plan in runs}
    else:
        with ThreadPoolExecutor(max_workers=a.jobs) as pool:
            futures = {name: pool.submit(run_case, name, *plan) for name, plan in runs}
            problems = {name: f.result() for name, f in futures.items()}

    if a.compare or a.no_game_files:  # a new failure once more, alone (a busy computer can be too slow for a case)
        for name, plan in runs:
            if problems[name] and problems[name] != NOT_PUBLIC and (a.write_list or a.no_game_files or name not in listed):
                problems[name] = run_case(name, *plan)
    # The results in the cases' order (the same picture as an earlier case: by that order too).
    results, failed, skipped, hashes = [], [], [], {}
    for name, plan in planned:
        if not plan:
            needs = next(n for c, _, n in CASES if c == name)
            skipped.append(name)
            results.append(f"{name}: skipped (needs {'Windows' if have[needs] and name in NO_LOADER and sys.platform != 'win32' else needs})")
            continue
        if problems[name] == NOT_PUBLIC:
            skipped.append(name)
            results.append(f"{name}: skipped (not in a public build before 1.0)")
            continue
        if problems[name]:
            failed.append(name)
            results.append(f"{name}: FAILED ({problems[name]})")
            continue
        with open(plan[1], "rb") as f:
            digest = hashlib.sha256(f.read()).hexdigest()
        same = hashes.setdefault(digest, name)
        note = f" (the same picture as {same})" if same != name else ""
        results.append(f"{name}: passed{note}")

    summary = "\n".join(results) + f"\n\n{len(results) - len(failed) - len(skipped)} passed, {len(failed)} failed, " \
                                    f"{len(skipped)} skipped\n"
    with open(os.path.join(a.out, "summary.txt"), "w", encoding="utf-8") as f:
        f.write(summary)
    print(summary, end="")
    if a.write_list:
        passed = [n for n, _ in planned if n not in failed and n not in skipped]
        write_list(KNOWN_FAILURES, failed) if a.compare else write_list(NO_GAME_FILES, [n for n in passed if needs_of(n)])
        return 0
    if a.compare:
        ran = {n for n, _ in runs}
        new, fixed = [n for n in failed if n not in listed], sorted((listed & ran) - set(failed) - set(skipped))
        print(f"{len(failed) - len(new)} known failures (tools/tests/data/snapshots/known_failures.txt)")
        if fixed:
            print("known failures that pass now: " + ", ".join(fixed))
        print("NEW FAILURES: " + ", ".join(new) if new else "no new failures")
        return 1 if new else 0
    if failed:
        print("failed: " + ", ".join(failed))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
