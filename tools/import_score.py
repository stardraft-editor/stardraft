#!/usr/bin/env python3
"""How well File > Import project takes real EUD Editor 2 and 3 projects: a score out of 100 for each project.

usage: python -I tools/import_score.py [--cli <stardraft-cli>] [--samples <folder>] [--out <folder>] [--json FILE] [--check]
                                      [project ...]
--check: the test: exit 1 when a project does not import or does not build.

The projects: each .e2s, .e3s and .eds in the samples folder (default ~/devel/EUDEditor-testdata, or the variable
STARDRAFT_IMPORT_SAMPLES), its subfolders included, and each project given. For each one the program imports it
(stardraft-cli import) into a new folder and builds it (stardraft-cli project-build, StarDraft's own euddraft).

The parts of the score:
  imports   10  the import ends without an error
  builds    30  the build makes the map, with no errors
  data      20  the import report's parts: imported (also with a change) / (those + not imported)
  triggers  30  the old editor's triggers are in the Triggers workspace (15), and the share of their conditions and
                actions that are blocks, not epScript (15); a project whose triggers stay code gets 0
  report    10  the report says nothing false: a line that says code needs the old editor's build, or does not
                build, while the build has no errors, takes 1 point (at most 10)
The total is the mean of the projects' scores (tools/kpi.py: the KPI import_score).
"""

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SAMPLES = Path(os.environ.get("STARDRAFT_IMPORT_SAMPLES", Path.home() / "devel" / "EUDEditor-testdata"))
TRIGGERS = re.compile(r"(\d+) triggers?: (\d+) conditions and actions, (\d+) as blocks, (\d+) as epScript")
FALSE_BUILD = re.compile(r"needs? EUD Editor [23]'s build|does not build|need EUD Editor [23]'s build")


def projects(samples, given):
    found = []
    if samples.is_dir():
        for p in sorted(samples.rglob("*")):
            if p.suffix.lower() in (".e2s", ".e3s", ".eds") and p.is_file() and ".reference-files" not in p.parts:
                found.append(p)
    return found + [Path(g) for g in given]


def run(cmd, cwd=None, timeout=1800):
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout,
                           stdin=subprocess.DEVNULL)
        return r.returncode, r.stdout
    except subprocess.TimeoutExpired:
        return None, ""


def as_json(text):
    i = text.find("{")
    try:
        return json.loads(text[i:]) if i >= 0 else None
    except ValueError:
        return None


def score(cli, project, out, n):
    name = f"p{n}"
    row = {"project": project.name, "imports": 0, "builds": 0, "data": 0, "triggers": 0, "report": 0}
    code, text = run([str(cli), "import", str(project), str(out), name])
    rep = as_json(text)
    if code != 0 or not rep or not (out / name / "project.stardraft").exists():
        row["note"] = "the import stops"
        return row
    row["imports"] = 10
    imported, missing = rep.get("imported", []), rep.get("notImported", [])
    came = len(imported) + len(rep.get("changed", []))  # (with a change: it came in all the same)
    row["data"] = round(20 * came / max(1, came + len(missing)), 1)
    code, text = run([str(cli), "project-build", "project.stardraft"], cwd=out / name)
    b = as_json(text) or {}
    built = bool(b.get("built")) and not b.get("errors")
    row["builds"] = 30 if built else 0
    if not built:
        row["note"] = "does not build: " + json.dumps(b.get("script_error") or "", ensure_ascii=False)[:200]
    m = next((TRIGGERS.search(l) for l in imported if TRIGGERS.search(l)), None)
    if m:
        blocks, mapped = int(m.group(2)), int(m.group(3))
        row["triggers"] = round(15 + 15 * mapped / max(1, blocks), 1)
        row["trigger_count"], row["blocks"], row["mapped"] = int(m.group(1)), blocks, mapped
    false = sum(1 for l in missing if FALSE_BUILD.search(l)) if built else 0
    row["report"] = max(0, 10 - false)
    row["total"] = round(sum(row[k] for k in ("imports", "builds", "data", "triggers", "report")), 1)
    return row


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("projects", nargs="*")
    ap.add_argument("--cli", default=str(ROOT / "build" / "Release" / ("stardraft-cli.exe" if os.name == "nt" else "stardraft-cli")))
    ap.add_argument("--samples", default=str(DEFAULT_SAMPLES))
    ap.add_argument("--out", help="the folder for the imports (default: a new folder in the temporary folder)")
    ap.add_argument("--json", help="write the rows and the total to this file")
    ap.add_argument("--check", action="store_true", help="exit 1 when a project does not import or build")
    a = ap.parse_args()
    cli = Path(a.cli)
    if not cli.exists():
        raise SystemExit(f"no {cli}: build stardraft_cli first")
    todo = projects(Path(a.samples), a.projects)
    if not todo:
        raise SystemExit(f"no projects in {a.samples} and none given")
    out = Path(a.out) if a.out else Path(tempfile.mkdtemp(prefix="import-score-"))
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    t = time.time()
    for n, p in enumerate(todo, 1):
        row = score(cli, p, out, n)
        row.setdefault("total", round(sum(row[k] for k in ("imports", "builds", "data", "triggers", "report")), 1))
        rows.append(row)
        print(f"{row['total']:5.1f}  {p.name}" + (f"  ({row['note']})" if row.get("note") else ""), flush=True)
    print("\n| Project | Imports /10 | Builds /30 | Data /20 | Triggers /30 | Report /10 | Total |")
    print("|---|---|---|---|---|---|---|")
    for r in rows:
        print(f"| {r['project']} | {r['imports']} | {r['builds']} | {r['data']} | {r['triggers']} | {r['report']} | {r['total']} |")
    total = round(sum(r["total"] for r in rows) / len(rows), 1)
    for kind in (".e2s", ".e3s"):
        part = [r for r in rows if r["project"].lower().endswith(kind)]
        if part:
            print(f"{'EUD Editor 2' if kind == '.e2s' else 'EUD Editor 3'}: {round(sum(r['total'] for r in part) / len(part), 1)} / 100 "
                  f"({len(part)} projects)")
    print(f"All: {total} / 100 ({len(rows)} projects, {round(time.time() - t)} s; imports in {out})")
    if a.json:
        Path(a.json).write_text(json.dumps({"total": total, "rows": rows}, indent=1) + "\n", encoding="utf-8")
    failed = [r["project"] for r in rows if r["imports"] == 0 or r["builds"] == 0]
    if a.check:
        print("FAILED: " + ", ".join(failed) if failed else f"PASSED: all {len(rows)} projects import and build")
        return 1 if failed else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
