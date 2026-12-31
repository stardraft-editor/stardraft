#!/usr/bin/env python3
"""What a right click names in "Report feedback on ...", everywhere in the program: runs cases of tools/sdl_snapshots.py
with a right click on each point of a grid over the window on top (STARDRAFT_RCLICK_GRID, sdl_menus.inc:
sdlRightClickGrid), and lists the points with no Report feedback and those with only a general name.

usage: python3 -I tools/feedback_names.py --exe <stardraft> --out <folder> --install <install> [--step 24] [--jobs 3]
                                          [--only <case>,...] [--read] [--all]
--read: the results of the run before, with no new run. --all: each name, not only the problems.
The right clicks change some states (a row gets selected): the cases' own checks do not count here. Exits with 1 when a
point has no Report feedback. (tools/help_rclick_sweep.py lists the Help on item in the same way.)"""
import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# One case for each page, dialog, panel and pop-out of the program.
CASES = """start start-noinstall ws-data ws-triggers newpage-classic newpage-eud newpage-mod map-genpage
dialog-options-tab-general dialog-options-tab-appearance dialog-options-tab-shortcuts dialog-options-tab-map
dialog-options-tab-overlays dialog-options-tab-plugins dialog-options-tab-agents dialog-options-tab-folders
dialog-newproject dialog-import-1 dialog-import-2 dialog-import-3 dialog-import-4 dialog-kitgallery-steps dialog-prompt
dialog-listpick dialog-message dialog-error dialog-screenshot dialog-about dialog-valuepop dialog-valuepop-number
dialog-blockpick dialog-steppick dialog-mod-unit data-units data-images data-strings map-ws-map map-ws-data map-ws-triggers
map-ws-assets map-ws-project map-ws-briefing map-ws-files map-ws-aiscripts map-ws-props map-ws-players
map-ws-classictriggers map-ws-classic map-mode-units map-mode-terrain map-mode-doodads map-mode-sprites map-mode-locations
map-classictrig map-classictext map-dialog-unitprops map-dialog-locprops map-dialog-mapimage map-dialog-mapimage-progress
map-dialog-prompt map-dialog-quick map-dialog-message-build map-dialog-revealers map-dialog-decorate map-decorate-card
map-dialog-resize map-dialog-history map-import-settings project-topbar project-scriptpreview project-trig-gametext
project-briefing project-trigpop-text project-trigpop-colors project-trigpop-number project-trigpop-unit project-varpop-kind
project-form-1600-weapon map-pie map-log map-units-list map-measure-card map-pathing-fix map-pathing-problems-card
map-notes-draw map-notes-image-dialog map-location-multi map-palette-float map-panels-float map-tiles-stamp-shot
map-inspector-units map-inspector-location map-inspector-doodads map-selection-bar map-mapdata map-mapdata-table
data-table data-triggers-quickadd map-dyntrig map-dyntrig-units map-timeline map-timeline-past map-history
map-sim-mining map-sim-mining-panel map-sim-bar map-simreport-mining map-simreport-rush symmetry-options-panel
symmetry-options-live map-layers-shot map-options-menu help-index help-page changelog assets-media-lists map-help-quick
timers-form typed-form typed-list own-params effect-page heroes-form map-find-command html-view map-players-races map-props-players
map-rect-variants map-custom-terrain""".split()
# A name that says only where the click was: the page or the window, not the part.
GENERAL = re.compile(r"^(the .*(workspace|page|pages|panel|list)|StarDraft 2|the map|Program options)$", re.I)


def read(path):
    """The lines of one case: (points, place, name, where it is, view)."""
    rows = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("feedback at\t"):
                _, n, at, name, inside, view = line.rstrip("\n").split("\t")
                rows.append((int(n), at, name.rstrip("\u2026"), inside, re.sub(r"^[0-9N]+", "", view)))
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe")
    ap.add_argument("--out", required=True)
    ap.add_argument("--install")
    ap.add_argument("--step", type=int, default=24)
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--only")
    ap.add_argument("--read", action="store_true")
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args()
    cases = a.only.split(",") if a.only else CASES
    if not a.read:
        cmd = [sys.executable, "-I", os.path.join(ROOT, "tools", "sdl_snapshots.py"), "--exe", a.exe, "--out", a.out, "--compare",
               "--install", a.install, "--only", ",".join(cases), "--jobs", str(a.jobs)]
        subprocess.run(cmd, env=dict(os.environ, STARDRAFT_RCLICK_GRID=str(a.step)), stdout=subprocess.DEVNULL)
    bad = 0
    for case in cases:
        path = os.path.join(a.out, case + ".txt")
        rows = read(path) if os.path.exists(path) else []
        if not rows:
            print(f"== {case}: no result")
            continue
        total = sum(r[0] for r in rows)
        none = [r for r in rows if r[2] in ("(no menu)", "(no feedback)")]
        general = [r for r in rows if GENERAL.match(r[2])]
        bad += sum(r[0] for r in none)
        print(f"== {case}: {total} points, {sum(r[0] for r in none)} without feedback, {sum(r[0] for r in general)} with a general name")
        for n, at, name, inside, view in sorted(rows if a.all else none + general, reverse=True):
            print(f"   {n:5} {at:>10}  {name}  [{view}]" + (f"  in: {inside}" if a.all else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
