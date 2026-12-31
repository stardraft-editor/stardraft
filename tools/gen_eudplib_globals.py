"""Make src/data/eudplib_globals.inc: the names that eudplib exports (eudplib.__all__).

Usage: python -I tools/gen_eudplib_globals.py <euddraft folder> <a .scx map>

epScript refuses a global of a script whose name is one of these ("Name collision with eudplib global"). Code that an
old editor wrote for an older euddraft can use such a name (a variable Gas); the importers rename it.

The names come from euddraft itself: a small plugin writes eudplib.__all__ to a file while euddraft loads it. euddraft
runs in a new temporary folder, with no window and no input (its build then stops; that is expected).
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile

PROBE = """import eudplib, io
with io.open("all.txt", "w", encoding="utf-8", newline="\\n") as f:
    f.write("\\n".join(sorted(set(eudplib.__all__))) + "\\n")
def onPluginStart():
    pass
"""


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    euddraft = pathlib.Path(sys.argv[1])
    version = (euddraft / "VERSION").read_text(encoding="utf-8").strip() if (euddraft / "VERSION").exists() else "?"
    work = pathlib.Path(tempfile.mkdtemp(prefix="eudplib-globals-"))
    shutil.copyfile(sys.argv[2], work / "in.scx")
    (work / "probe.py").write_text(PROBE, encoding="utf-8")
    (work / "probe.eds").write_text("[main]\ninput: in.scx\noutput: out.scx\n\n[probe.py]\n", encoding="utf-8")
    subprocess.run([str(euddraft / "euddraft.exe"), "probe.eds"], cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=300)
    names = (work / "all.txt").read_text(encoding="utf-8").split()
    if len(names) < 100:
        sys.exit("euddraft gave too few names: %d" % len(names))
    root = pathlib.Path(__file__).resolve().parent.parent
    lines = ["// Made by tools/gen_eudplib_globals.py from euddraft %s: eudplib.__all__. Do not edit." % version, "",
             "const char* const kEudplibGlobals[] = {"]
    lines += ['    "%s",' % n for n in names]
    lines += ["};", ""]
    out = root / "src" / "data" / "eudplib_globals.inc"
    out.write_bytes("\n".join(lines).encode("utf-8"))
    print(out, len(names))


if __name__ == "__main__":
    main()
