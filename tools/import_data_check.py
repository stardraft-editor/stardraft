#!/usr/bin/env python3
"""The .dat data of an imported EUD Editor 2 project against what EUD Editor 2's own build writes.

usage: python -I tools/import_data_check.py [--cli <stardraft-cli>] [--samples <folder>] [--out <folder>] [--json FILE]

For each .e2s in the samples folder (default ~/devel/EUDEditor-testdata, or STARDRAFT_IMPORT_SAMPLES) whose folder has
.reference-files/EUDEditor.py (EUD Editor 2's build: its memory writes at the map's start), the program imports the
project, makes a new project on the same map (the game's values), and reads both projects' .dat values (stardraft-cli
project-data, through serve). It then applies EUD Editor 2's writes (SetMemory with SetTo, Add or Subtract on the
game's values) to the memory of the .dat tables (src/data/dat_schema.inc: each field's address) and compares each byte
with the imported project's value.

For each project it prints the bytes compared, the bytes that differ (by table and field, with a few examples), and the
writes it does not compare: those outside the .dat tables, and a pointer to new data (Db(...): requirement lists).
EUD Editor 2 writes each change as an Add or Subtract from its own defaults (StarCraft 1.16's). Where a default is not
the game's, the change goes past the field's bytes on the game's values (a value that wraps): those bytes are counted
apart. There the imported value is the one the project holds, and EUD Editor 2's build would write the wrapped one.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from collections import Counter, defaultdict
from pathlib import Path

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SAMPLES = Path(os.environ.get("STARDRAFT_IMPORT_SAMPLES", Path.home() / "devel" / "EUDEditor-testdata"))
FIELD = re.compile(r'\{"(\w+)", (\d+), "([^"]*)", (\d+), (\d+), (\d+), (\d+), (\d+), (0x[0-9A-Fa-f]+), (0x[0-9A-Fa-f]+),')
WRITE = re.compile(r"SetMemory\((0x[0-9A-Fa-f]+|\d+), (SetTo|Add|Subtract), (-?(?:0x[0-9A-Fa-f]+|\d+))\)")


def schema():
    """(table, field name) -> (size, first, last, stride, address)."""
    out = {}
    for m in FIELD.finditer((ROOT / "src" / "data" / "dat_schema.inc").read_text(encoding="utf-8")):
        table, _, name, size, first, last, count, _, _, addr = m.groups()
        size, count = int(size), int(count)
        out[(table, name)] = (size, int(first), int(last), size * count, int(addr, 16))
    return out


def serve(cli, requests):
    """The answers of stardraft-cli serve to the requests (argv lists), in order."""
    text = "".join(json.dumps({"argv": r}) + "\n" for r in requests)
    r = subprocess.run([str(cli), "serve"], input=text, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=3600)
    return [json.loads(l) for l in r.stdout.splitlines() if l.startswith("{")]


def memory(cli, project, fields):
    """address -> byte, for each .dat field of the project."""
    tables = serve(cli, [["project-data", str(project)]])[0].get("tables", [])
    reqs = [(t["table"], e) for t in tables for e in range(t["entries"])]
    answers = serve(cli, [["project-data", str(project), t, "--entry", str(e)] for t, e in reqs])
    mem = {}
    for (table, entry), a in zip(reqs, answers):
        for f in a.get("fields", []):
            spec = fields.get((table, f["field"]))
            if not spec or not isinstance(f.get("value"), int):
                continue
            size, first, last, stride, addr = spec
            if not first <= entry <= last:
                continue
            at = addr + (entry - first) * stride
            v = f["value"] & ((1 << (8 * size)) - 1)
            for k in range(size):
                mem[at + k] = (v >> (8 * k)) & 0xFF
    return mem


def owner(fields):
    """address -> (table, field), to name the bytes that differ."""
    out = {}
    for (table, name), (size, first, last, stride, addr) in fields.items():
        for e in range(first, last + 1):
            for k in range(size):
                out[addr + (e - first) * stride + k] = (table, name, e)
    return out


# The map's own settings (UNIx, UPGx, TECx) as .dat fields: the game puts them in place of the .dat values when the map
# starts, before EUD Editor 2's writes. (stardraft-cli get: hit points in whole points.) The weapons are not compared.
SETTINGS = {
    "unit-settings": ("units", "unit", [("hit_points", "Hit Points", 256), ("shields", "Shield Amount", 1), ("armor", "Armor", 1),
                                         ("build_time", "Build Time", 1), ("minerals", "Mineral Cost", 1), ("gas", "Vespene Cost", 1)]),
    "upgrade-settings": ("upgrades", "upgrade", [("minerals", "Mineral Cost Base", 1), ("minerals_per_level", "Mineral Cost Factor", 1),
                                                  ("gas", "Vespene Cost Base", 1), ("gas_per_level", "Vespene Cost Factor", 1),
                                                  ("time", "Research Time Base", 1), ("time_per_level", "Research Time Factor", 1)]),
    "tech-settings": ("techdata", "tech", [("minerals", "Mineral Cost", 1), ("gas", "Vespene Cost", 1), ("time", "Resarch Time", 1),
                                          ("energy", "Energy Required", 1)]),
}


def map_settings(cli, chk_map, fields, mem):
    """Put the map's own settings into `mem` (address -> byte); the count of entries."""
    n = 0
    for part, (table, key, pairs) in SETTINGS.items():
        r = subprocess.run([str(cli), "get", str(chk_map), part], capture_output=True, text=True, encoding="utf-8", errors="replace")
        try:
            rows = json.loads(r.stdout[r.stdout.find("{"):]).get(part, [])
        except ValueError:
            continue
        for row in rows:
            if row.get("use_default", True):
                continue
            n += 1
            for k, field, scale in pairs:
                spec = fields.get((table, field))
                if not spec or k not in row:
                    continue
                size, first, last, stride, addr = spec
                e = row[key]
                if not first <= e <= last:
                    continue
                v = int(round(row[k] * scale)) & ((1 << (8 * size)) - 1)
                for b in range(size):
                    mem[addr + (e - first) * stride + b] = (v >> (8 * b)) & 0xFF
    return n


def check(cli, e2s, out, n, fields, names):
    ref = e2s.parent / ".reference-files" / "EUDEditor.py"
    name = f"d{n}"
    r = subprocess.run([str(cli), "import", str(e2s), str(out), name], capture_output=True, text=True, encoding="utf-8", errors="replace")
    proj = out / name / "project.stardraft"
    if not proj.exists():
        return {"project": e2s.name, "error": "the import stops"}
    maps = [p for p in (out / name).iterdir() if p.suffix.lower() in (".scx", ".scm") and "_EUD" not in p.stem]
    blank = out / (name + "-game")
    subprocess.run([str(cli), "project-new", str(blank), "game", str(maps[0])], capture_output=True, text=True)
    game = memory(cli, blank / "game" / "project.stardraft", fields)
    ours = memory(cli, proj, fields)

    # EUD Editor 2's writes on the game's values with the map's own settings (dwords, little-endian). The import moves
    # those settings into the .dat values; the map it imported is the one that its report names, beside the .e2s.
    theirs = dict(game)
    rep = r.stdout[r.stdout.find("{"):]
    original = None
    try:
        for item in json.loads(rep).get("imported", []):
            if item.startswith("the map ") and (e2s.parent / item[len("the map "):]).exists():
                original = e2s.parent / item[len("the map "):]
                break
    except ValueError:
        pass
    own = map_settings(cli, original, fields, theirs) if original else 0
    outside, pointers = 0, 0
    wrapped = set()  # bytes where an Add or Subtract goes past its field's bytes: EUD Editor 2's default is not the game's
    for line in ref.read_text(encoding="utf-8", errors="replace").splitlines():
        if "SetMemory(" in line and "Db(" in line:
            pointers += 1
            continue
        m = WRITE.search(line)
        if not m:
            continue
        addr, mod, val = int(m.group(1), 0), m.group(2), int(m.group(3), 0)
        if not all(addr + k in game for k in range(4)):
            if not any(addr + k in game for k in range(4)):
                outside += 1
                continue
        cur = sum(theirs.get(addr + k, 0) << (8 * k) for k in range(4))
        if mod != "SetTo" and val & 0xFFFFFFFF:
            v = val & 0xFFFFFFFF
            lo = (v & -v).bit_length() - 1 >> 3
            hi = (v.bit_length() - 1) >> 3
            mask = (1 << (8 * (hi - lo + 1))) - 1
            part, d = (cur >> (8 * lo)) & mask, v >> (8 * lo)
            if (part + d > mask) if mod == "Add" else (part < d):
                wrapped.update(addr + k for k in range(lo, 4))
        cur = val if mod == "SetTo" else cur + val if mod == "Add" else cur - val
        cur &= 0xFFFFFFFF
        for k in range(4):
            if addr + k in game:
                theirs[addr + k] = (cur >> (8 * k)) & 0xFF
    # (bytes that two fields share in memory, as techdata.dat's Unknown 4 and Vespene Cost: their value depends on the
    # order the fields are read in, so they are not compared)
    seen, shared = set(), set()
    for (size, first, last, stride, addr) in fields.values():
        for e in range(first, last + 1):
            for k in range(size):
                a = addr + (e - first) * stride + k
                (shared if a in seen else seen).add(a)
    diff = [a for a in sorted(game) if theirs.get(a) != ours.get(a) and a not in shared]
    wraps = [a for a in diff if a in wrapped]
    diff = [a for a in diff if a not in wrapped]
    by_field = Counter((names[a][0], names[a][1]) for a in diff if a in names)
    examples = defaultdict(list)
    for a in diff:
        t, f, e = names[a]
        if len(examples[(t, f)]) < 3:
            examples[(t, f)].append(f"entry {e}: EUD Editor 2 {theirs.get(a)}, imported {ours.get(a)}, game {game.get(a)} (byte 0x{a:06X})")
    changed = sum(1 for a in game if theirs.get(a) != game.get(a))
    return {"project": e2s.name, "bytes": len(game), "map_settings": own, "changed_by_ee2": changed, "differ": len(diff), "wrapped": len(wraps), "outside": outside, "pointers": pointers,
            "fields": [{"table": t, "field": f, "bytes": c, "examples": examples[(t, f)]} for (t, f), c in by_field.most_common()]}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--cli", default=str(ROOT / "build" / "Release" / ("stardraft-cli.exe" if os.name == "nt" else "stardraft-cli")))
    ap.add_argument("--samples", default=str(DEFAULT_SAMPLES))
    ap.add_argument("--out")
    ap.add_argument("--json")
    a = ap.parse_args()
    cli = Path(a.cli)
    samples = sorted(p for p in Path(a.samples).rglob("*.e2s") if (p.parent / ".reference-files" / "EUDEditor.py").exists())
    if not samples:
        raise SystemExit(f"no .e2s with .reference-files/EUDEditor.py in {a.samples}")
    out = Path(a.out) if a.out else Path(tempfile.mkdtemp(prefix="import-data-"))
    out.mkdir(parents=True, exist_ok=True)
    fields = schema()
    names = owner(fields)
    rows = []
    for n, p in enumerate(samples, 1):
        row = check(cli, p, out, n, fields, names)
        rows.append(row)
        if "error" in row:
            print(f"{p.name}: {row['error']}")
            continue
        print(f"{p.name}: {row['bytes']} bytes of .dat data, the map's own settings of {row['map_settings']} entries, {row['changed_by_ee2']} changed by them and EUD Editor 2's build; {row['differ']} differ "
              f"(and {row['wrapped']} where EUD Editor 2's build goes past a field: its default is not the game's); "
              f"not compared: {row['outside']} writes outside the .dat tables, {row['pointers']} pointers to new data")
        for f in row["fields"][:8]:
            print(f"    {f['table']} / {f['field']}: {f['bytes']} bytes, e.g. {f['examples'][0]}")
    if a.json:
        Path(a.json).write_text(json.dumps(rows, indent=1) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
