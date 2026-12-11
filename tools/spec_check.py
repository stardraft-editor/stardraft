"""Check the specs in docs/spec/ against the code (docs/spec/README.md).

    python -I tools/spec_check.py                 # all checks; exit 1 on a problem
    python -I tools/spec_check.py --changed HEAD~3..HEAD   # the specs to read for the files of a change
    python -I tools/spec_check.py --changed --staged       # the same for the staged files

Checks:
- Each rule number (TER-12) is defined one time only.
- Each source file (src, include, apps, shaders) is in the code map of at least one spec. A path in a "Code map"
  section covers that file (and a header in include/stardraft/ with the name of a covered src/ file); a folder (ending in /) covers all files under it; a bare file name covers each file
  with that name.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SPEC = ROOT / "docs" / "spec"
SOURCE_DIRS = ("src", "include", "apps", "shaders")
SOURCE_EXT = {".cpp", ".h", ".inc", ".mm", ".hlsl", ".c", ".glsl", ".metal"}
RULE_DEF = re.compile(r"^\s*(?:[-*]|\d+\.)?\s*(?:\*\*)?([A-Z]{2,4}-[A-Z]?\d+)(?:\*\*)?\s*[:.]", re.M)
PATH = re.compile(r"(?<![\w/.-])((?:src|include|apps|shaders|tools)/[\w./*-]+|[\w-]+\.(?:cpp|h|inc|mm|hlsl|c))")


def specs():
    """All spec documents (the product-level ones have upper-case names and no code map)."""
    return sorted(p for p in SPEC.glob("*.md") if p.name != "README.md")


def area(p):
    return p.name == p.name.lower()


def code_map(text):
    """The text of the "Code map" section (to the next heading of the same or a higher level)."""
    m = re.search(r"^(#+)\s*(?:\d+\.\s*)?Code map\s*$", text, re.M | re.I)
    if not m:
        return ""
    level = len(m.group(1))
    rest = text[m.end():]
    end = re.search(rf"^#{{1,{level}}}\s", rest, re.M)
    return rest[: end.start()] if end else rest


def source_files():
    out = subprocess.run(["git", "ls-files", *SOURCE_DIRS], cwd=ROOT, capture_output=True, text=True, check=True).stdout
    return [f for f in out.splitlines() if Path(f).suffix in SOURCE_EXT and "/third_party/" not in f]


def covers(entries, f):
    """A header of include/stardraft/ goes with its source file in src/ (terrain_gen.h with terrain_gen.cpp)."""
    if f.startswith("include/stardraft/") and f.endswith(".h"):
        stem = f[len("include/stardraft/"):-2]
        if _covers(entries, f"src/{stem}.cpp"):
            return True
    return _covers(entries, f)


def _covers(entries, f):
    name = f.rsplit("/", 1)[-1]
    for e in entries:
        e = e.rstrip(".,;:)")
        if "/" not in e:
            if e == name:
                return True
        elif "*" in e:
            if Path(f).match(e):
                return True
        elif f == e or (e.endswith("/") and f.startswith(e)) or f.startswith(e.rstrip("/") + "/"):
            return True
    return False


def load():
    maps, rules = {}, {}
    for p in specs():
        text = p.read_text(encoding="utf-8")
        if area(p):
            maps[p.name] = [m.group(1) for m in PATH.finditer(code_map(text))]
        for m in RULE_DEF.finditer(text):
            rules.setdefault(m.group(1), []).append(p.name)
    return maps, rules


def changed_files(args):
    cmd = ["git", "diff", "--name-only"] + (["--cached"] if args.staged else [args.changed] if args.changed not in (True, None) else [])
    return [f for f in subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, check=True).stdout.splitlines() if f]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--changed", nargs="?", const=True, help="a git range (default: the working tree's changes)")
    ap.add_argument("--staged", action="store_true", help="with --changed: the staged files")
    a = ap.parse_args()
    maps, rules = load()
    if a.changed or a.staged:
        files = changed_files(a)
        hit = {}
        for f in files:
            for spec, entries in maps.items():
                if covers(entries, f):
                    hit.setdefault(spec, []).append(f)
        for spec in sorted(hit):
            print(f"docs/spec/{spec}: {', '.join(hit[spec])}")
        none = [f for f in files if Path(f).suffix in SOURCE_EXT and not any(f in v for v in hit.values())]
        if none:
            print("in no spec's code map: " + ", ".join(none))
        return 0
    problems = 0
    for rule, where in sorted(rules.items()):
        if len(where) > 1:
            print(f"rule {rule} is defined {len(where)} times: {', '.join(where)}")
            problems += 1
    for spec, entries in maps.items():
        if not entries:
            print(f"docs/spec/{spec} has no code map")
            problems += 1
    missing = [f for f in source_files() if not any(covers(e, f) for e in maps.values())]
    for f in missing:
        print(f"not in a spec's code map: {f}")
    problems += len(missing)
    print(f"{len(specs())} specs, {len(rules)} rules, {len(missing)} source files in no code map")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
