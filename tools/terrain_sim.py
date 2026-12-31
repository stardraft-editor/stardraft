"""Runs terrain_sim for all tilesets at once and gives one table: hard terrain edits, each checked, also against the Mod
terrain mapper's rules. The checks and the edits' text are described in tools/terrain_sim.cpp.

usage: python -I tools/terrain_sim.py --exe <terrain_sim> --mod <mod install> [--game <StarCraft install>]
           [--modes cases,pairs,random,symmetry,old,dynamic] [--eras 0,3,5] [--seconds 40] [--seed 0] [--rules <mapper file, .isom>]
           [--jobs N] [--out <folder>] [--save <file.json>] [--compare <file.json>] [--pictures]

--save keeps the numbers; --compare shows them beside those of an earlier run (another build, or before a change).
--out has every line of each run and failures.txt: the failed edits as cases, ready for tools/tests/data/terrain_sim_cases.txt.
--pictures: before and after pictures of up to 12 failures in <out>/pictures. Exit code 1: a case that must pass fails, or
more pairs fail than in --compare. (Random edits: compare the "per 1000 edits" numbers; the runs are limited by time.)
"""

import argparse
import collections
import concurrent.futures
import json
import os
import subprocess
import sys
import tempfile

KINDS = ["invalid", "lost", "runaway", "unmapped", "empty", "height", "undo", "reopen", "uneven", "mixed"]
TILESETS = ["Badlands", "Space", "Installation", "Ash World", "Jungle", "Desert", "Ice", "Twilight"]
CASES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "tests", "data", "terrain_sim_cases.txt")
SHARDS = 3  # (the pairs of a mod's tileset, in this many programs)


def run(job):
    key, cmd = job
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    return key, p.returncode, p.stdout, p.stderr


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--mod")
    ap.add_argument("--game")
    ap.add_argument("--modes", default="cases,pairs,random,symmetry,old,dynamic")
    ap.add_argument("--eras", default="0,1,2,3,4,5,6,7")
    ap.add_argument("--seconds", default="40")
    ap.add_argument("--seed", default="0")
    ap.add_argument("--rules")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 4))
    ap.add_argument("--out")
    ap.add_argument("--save")
    ap.add_argument("--compare")
    ap.add_argument("--pictures", action="store_true")
    a = ap.parse_args()
    if not a.mod and not a.game:
        ap.error("give --mod or --game")
    out = a.out or tempfile.mkdtemp(prefix="terrain-sim-")
    os.makedirs(out, exist_ok=True)
    modes, eras = a.modes.split(","), [int(e) for e in a.eras.split(",")]
    extra = ["--rules", a.rules] if a.rules else []

    jobs = []
    for name, folder in (("mod", a.mod), ("game", a.game)):
        if not folder:
            continue
        base = [os.path.abspath(a.exe), folder, "--" + name]
        if "cases" in modes and name == "mod":
            for era in eras:
                jobs.append((("mod", "cases", era, 0), base + ["cases", "--cases", CASES, "--era", str(era)] + extra))
        for era in eras:
            for mode in ("pairs", "random", "symmetry") + (("old", "dynamic") if name == "mod" else ()):
                if mode not in modes:
                    continue
                for shard in range(SHARDS if mode == "pairs" and name == "mod" else 1):
                    more = ["--shard", "%d/%d" % (shard, SHARDS if name == "mod" else 1)] if mode == "pairs" else ["--seconds", a.seconds, "--seed", a.seed] + (["--dynamic", "1"] if mode == "dynamic" else ["--symmetry", "1"] if mode == "symmetry" else []) if mode in ("random", "symmetry") else ["--seed", a.seed]
                    jobs.append(((name, mode, era, shard), base + ["random" if mode in ("symmetry", "dynamic") else mode, "--era", str(era)] + more + (extra if name == "mod" else [])))

    totals, gaps, failures, broken = collections.defaultdict(collections.Counter), collections.defaultdict(set), [], []
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for (name, mode, era, shard), code, text, err in pool.map(run, jobs):
            with open(os.path.join(out, "%s-%s-%d-%d.txt" % (name, mode, era, shard)), "w", encoding="utf-8") as f:
                f.write(text + err)
            key = "%s %s %s" % (name, mode, TILESETS[era] if era >= 0 else "all")
            done = False
            for line in text.splitlines():
                part = line.split("\t")
                if part[0] == "total":
                    done = True
                    for p in part[1:]:
                        k, v = p.split("=")
                        totals[key][k] += int(v)
                elif part[0] == "gaps" and part[2]:
                    gaps[TILESETS[era]].update(part[2].split(", "))
                elif part[0] == "FAIL":
                    failures.append((name, part[1], part[3]))
                if mode == "cases" and part[0] in ("FAIL", "fixed"):
                    print("%s  %s\n      %s" % (part[0], part[3], part[1]))
            if not done:  # (a crash is a finding too)
                broken.append("%s: the program ended with code %d. %s" % (key, code, err.strip()[-300:]))

    before = json.load(open(a.compare, encoding="utf-8")) if a.compare else {}
    print("%-26s %7s %7s %6s  %s%s" % ("", "edits", "failed", "/1000", "  ".join("%8s" % k for k in KINDS), "   before /1000" if before else ""))
    worse = False
    for key, t in totals.items():
        per = 1000.0 * t["failed"] / max(1, t["edits"])
        note = ""
        if key in before:
            old = before[key]
            note = "   %d of %d, %.1f" % (old["failed"], old["edits"], 1000.0 * old["failed"] / max(1, old["edits"]))
            worse = worse or (" pairs " in key and t["failed"] > old["failed"])
        print("%-26s %7d %7d %6.1f  %s%s" % (key, t["edits"], t["failed"], per, "  ".join("%8d" % t[k] for k in KINDS), note))
    for tileset, names in gaps.items():
        print("no tile in the mapper yet, %s: %s" % (tileset, ", ".join(sorted(names))))
    for b in broken:
        print("BROKEN  " + b)

    with open(os.path.join(out, "failures.txt"), "w", encoding="utf-8", newline="\n") as f:
        for name, what, case in failures:
            f.write("# %s, %s\n%s\n" % (name, what, case))
    if a.pictures and failures:
        folder = os.path.join(out, "pictures")
        os.makedirs(folder, exist_ok=True)
        mod = [case for name, _, case in failures if name == "mod"]
        pick = os.path.join(folder, "cases.txt")
        with open(pick, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(mod[:: max(1, len(mod) // 12)][:12]) + "\n")
        subprocess.run([os.path.abspath(a.exe), a.mod, "--mod", "show", "--cases", pick, "--pictures", folder] + extra, stdout=subprocess.DEVNULL)
    if a.save:
        with open(a.save, "w", encoding="utf-8", newline="\n") as f:
            json.dump({k: dict(v) for k, v in totals.items()}, f, indent=1)
    print("all lines: " + out)
    must = sum(t["failed"] - t["known"] for k, t in totals.items() if " cases " in k)
    return 1 if must or worse or broken else 0


if __name__ == "__main__":
    sys.exit(main())
