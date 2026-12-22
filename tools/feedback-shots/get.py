"""Download a feedback screenshot by the name in its issue ("Screenshot: <name>").

Usage: python -I tools/feedback-shots/get.py <name> [--out FILE]

The host serves a picture only with the read key (README.md). The key is in the file `.shots-read-key` at the
repository's root (not in git), or in the environment variable STARDRAFT_SHOTS_READ_KEY. The picture goes to FILE
(default: <name>.png in the current folder), and the script prints its path.
"""
import argparse
import os
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path

HOST = "https://shots.stardraft.app"


def read_key() -> str:
    key = os.environ.get("STARDRAFT_SHOTS_READ_KEY", "").strip()
    if key:
        return key
    path = Path(__file__).resolve().parents[2] / ".shots-read-key"
    if path.exists():
        return path.read_text(encoding="utf-8").strip()
    sys.exit("No read key: put it in .shots-read-key at the repository's root or in STARDRAFT_SHOTS_READ_KEY")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("name", help="the picture's name from the issue (32 hex digits; a full address also works)")
    ap.add_argument("--out", help="the file to write (default: <name>.png)")
    a = ap.parse_args()
    m = re.search(r"([0-9a-f]{32})", a.name.lower())
    if not m:
        sys.exit("The name must be 32 hex digits")
    name = m.group(1)
    req = urllib.request.Request(f"{HOST}/{name}.png", headers={"Authorization": f"Bearer {read_key()}", "User-Agent": "stardraft-shots-get"})
    try:
        with urllib.request.urlopen(req, timeout=30) as r:
            data = r.read()
    except urllib.error.HTTPError as e:
        sys.exit(f"{e.code}: no such picture (deleted after 30 days), or a wrong read key" if e.code == 404 else f"HTTP {e.code}")
    out = Path(a.out or f"{name}.png")
    out.write_bytes(data)
    print(out.resolve())
    return 0


if __name__ == "__main__":
    sys.exit(main())
