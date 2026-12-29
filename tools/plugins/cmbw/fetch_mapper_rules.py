"""Gets the Cosmonarchy mod author's terrain rules file (mapper_cm.isom, the Mod terrain mapper's, on Google Drive) and
makes src/mods/cmbw_mapper_rules.inc from it: the ISOM terrain rules that Cosmonarchy BW maps use (src/mods/cmbw.cpp).
The author updates the file: the release check runs this each time (tools/release.py), so a release has the newest.

usage: python -I tools/plugins/cmbw/fetch_mapper_rules.py [--check] [--file <mapper_cm.isom>]  (in the repository folder)
  --check   only tell: exit code 1 when the file on Google Drive is not the one in the program (nothing is written)
  --file    use this file, not the download (no network)
Prints "unchanged" or "updated" (and the size and SHA-256)."""
import hashlib
import os
import sys
import urllib.request

DRIVE_ID = "1dJeF4NT5SieYNO_re3OtwWhtLA9Mr9Nj"
URL = f"https://drive.google.com/uc?export=download&id={DRIVE_ID}"
OUT = os.path.join("src", "mods", "cmbw_mapper_rules.inc")


def download():
    req = urllib.request.Request(URL, headers={"User-Agent": "stardraft-build"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def inc_text(data, sha):
    lines = [
        "// The Cosmonarchy mod author's terrain rules (mapper_cm.isom, the Mod terrain mapper's), the ISOM terrains of",
        "// Cosmonarchy BW maps (src/mods/cmbw.cpp: loadTileset). Program options > Plugins > Terrain rules override replaces them.",
        f"// From Google Drive file {DRIVE_ID}; SHA-256 {sha}.",
        "// Do not edit by hand: tools/plugins/cmbw/fetch_mapper_rules.py makes it again from the newest file (the release",
        "// check runs it).",
        "",
    ]
    for i in range(0, len(data), 32):
        lines.append(",".join(str(b) for b in data[i:i + 32]) + ",")
    return "\n".join(lines) + "\n"


def main(args):
    if "--file" in args:
        data = open(args[args.index("--file") + 1], "rb").read()
    else:
        data = download()
    if data[:4] != b"SDTR":
        print(f"not a terrain rules file ({len(data)} bytes; is the Google Drive file still shared?)")
        return 2
    sha = hashlib.sha256(data).hexdigest()
    old = open(OUT, "rb").read().decode("ascii") if os.path.exists(OUT) else ""
    if f"SHA-256 {sha}." in old:
        print(f"unchanged: {len(data)} bytes, SHA-256 {sha}")
        return 0
    if "--check" in args:
        print(f"newer file on Google Drive: {len(data)} bytes, SHA-256 {sha}")
        return 1
    nl = "\r\n" if "\r\n" in old else "\n"
    open(OUT, "wb").write(inc_text(data, sha).replace("\n", nl).encode("ascii"))
    print(f"updated: {OUT}, {len(data)} bytes, SHA-256 {sha}")
    print("now run cmbw_neighbors --inc: the pieces changed (docs/dev/cmbw-update.md)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
