"""Right-click sweep: right-clicks on a grid over the editor window in each mode, workspace and the Program options
dialog, and lists each "Report feedback on X" with its "Help on Y" (out/pairs.tsv: state, Report's name, Help's
section, count, places), to check that Help on opens the section of what was clicked.

py -3 -I tools/help_rclick_sweep.py <exe> <StarCraft install> <map> <outdir> [step, 20]  (SWEEP_ONLY=terrain,units...)
Each grid row is one run (--rclick x,y:99: the menu's items go to the output, none runs; STARDRAFT_RCLICK_ECHO
prints the place of each click). About 10 minutes for all the states at step 20."""
import collections
import os
import re
import subprocess
import sys

EXE, INSTALL, MAP, OUT = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
STEP = int(sys.argv[5]) if len(sys.argv) > 5 else 20
W, H = 1600, 1000
SCEN = {
    "terrain": ["--mode", "terrain", MAP],
    "units": ["--mode", "units", MAP],
    "doodads": ["--mode", "doodads", MAP],
    "sprites": ["--mode", "sprites", MAP],
    "locations": ["--mode", "locations", MAP],
    "layers": ["--mode", "layers", MAP],
    "start": [],
    "data": ["--workspace", "data", MAP],
    "mapdata": ["--workspace", "classic", MAP],
    "triggers": ["--workspace", "classictriggers", MAP],
    "briefing": ["--workspace", "briefing", MAP],
    "properties": ["--workspace", "props", MAP],
    "players": ["--workspace", "players", MAP],
    "help": ["--workspace", "help", MAP],
    "assets": ["--workspace", "assets", MAP],
    "options": ["--dialog", "options", "--size", "720x480"],
}
only = os.environ.get("SWEEP_ONLY")
env = dict(os.environ, SDL_VIDEODRIVER="offscreen", STARDRAFT_FONT="noto", STARDRAFT_INSTALL=INSTALL, STARDRAFT_RCLICK_ECHO="1")
os.makedirs(OUT, exist_ok=True)
rows = []
for name, args in SCEN.items():
    if only and name not in only.split(","):
        continue
    w, h = (720, 480) if "--dialog" in args else (W, H)
    # one run for each row of the grid: each click stands alone as much as it can (a click can change the state)
    for y in range(STEP // 2, h, STEP):
        clicks = []
        for x in range(STEP // 2, w, STEP):
            clicks += ["--rclick", "%d,%d:99" % (x, y)]
        cmd = [EXE, "--snapshot", os.path.join(OUT, "%s.png" % name), "--scale", "1", "--install", INSTALL] + args + clicks
        try:
            r = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300)
            out = r.stdout.decode("utf-8", "replace")
        except subprocess.TimeoutExpired:
            out = ""
            print("timeout", name, y, file=sys.stderr)
        cur = None
        for line in out.splitlines():
            m = re.match(r"rclick (\d+),(\d+)$", line)
            if m:
                cur = {"scen": name, "x": int(m.group(1)), "y": int(m.group(2)), "help": "", "report": ""}
                rows.append(cur)
                continue
            if cur is None:
                continue
            if line.startswith("menu: Help on "):
                cur["help"] = line[len("menu: Help on "):]
            elif line.startswith("menu: Help for "):
                cur["help"] = "(own) " + line[len("menu: "):]
            elif line.startswith("menu: Report feedback on "):
                cur["report"] = line[len("menu: Report feedback on "):].rstrip("\u2026")
    print(name, "done", file=sys.stderr)
with open(os.path.join(OUT, "sweep.tsv"), "w", encoding="utf-8") as f:
    for r in rows:
        f.write("%s\t%d\t%d\t%s\t%s\n" % (r["scen"], r["x"], r["y"], r["report"], r["help"]))
pairs = collections.OrderedDict()
for r in rows:
    if not r["report"] and not r["help"]:
        continue
    k = (r["scen"], r["report"], r["help"])
    pairs.setdefault(k, []).append((r["x"], r["y"]))
with open(os.path.join(OUT, "pairs.tsv"), "w", encoding="utf-8") as f:
    for (s, rep, hp), pts in pairs.items():
        f.write("%s\t%s\t%s\t%d\t%s\n" % (s, rep, hp, len(pts), " ".join("%d,%d" % p for p in pts[:3])))
print(len(rows), "clicks", len(pairs), "pairs")
