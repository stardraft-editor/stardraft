#!/usr/bin/env python3
"""The real program opens, edits, saves and builds a map: the test for each system that StarDraft 2 supports.

usage: python3 -I tools/ci/open_save_build.py --exe <program> --out <folder> [--install <StarCraft folder>] [--no-build]

The steps, each in a new run of the program (so that nothing stays in memory between them):
1. Open the map of tools/tests/data/snapshots and save it: the saved map is the same.
2. Delete all units and save the map. Open the saved map: it has 0 units, and the rest is the same.
3. Paint terrain and save the map. Open the saved map: it has other tiles than the first one.
4. Open the project of tools/tests/data/snapshots and build it with euddraft: the built map is there. Open it.

With no --install, the game folder is made up (tools/ci/fake_game.py): CI has no StarCraft. The settings, the logs and
euddraft go into --out, not into the user's folders. Step 4 downloads the newest euddraft for this system from GitHub,
as the program does on the first build (GITHUB_TOKEN, when it is set, raises GitHub's limit of requests).
The pictures, the output of each run and the maps stay in --out. The script exits with 1 when a step fails.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "tools" / "tests" / "data" / "snapshots"
SYSTEM = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")


class Failed(Exception):
    pass


def data_folder(home):
    """The folder where the program keeps its own euddraft (src/euddraft.cpp, localData)."""
    if SYSTEM == "windows":
        return home / "local"
    return home / "Library" / "Application Support" if SYSTEM == "macos" else home / ".local" / "share"


def environment(home):
    env = dict(os.environ, HOME=str(home))
    if SYSTEM == "windows":
        env.update(LOCALAPPDATA=str(home / "local"), APPDATA=str(home / "roaming"))
    for name in ("XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME", "STARDRAFT_INSTALL"):
        env.pop(name, None)
    if SYSTEM != "macos":  # (macOS: the offscreen driver gives no GPU device)
        env.setdefault("SDL_VIDEODRIVER", "offscreen")
    return env


def get_euddraft(home):
    """The newest euddraft of this system, in the folder where the program keeps it."""
    if any((data_folder(home) / "StarDraft" / "euddraft").glob("*/euddraft*")):
        return
    headers = {"Accept": "application/vnd.github+json", "User-Agent": "StarDraft-CI"}
    if os.environ.get("GITHUB_TOKEN"):
        headers["Authorization"] = "Bearer " + os.environ["GITHUB_TOKEN"]
    url = "https://api.github.com/repos/armoha/euddraft/releases/latest"
    with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=60) as r:
        release = json.load(r)
    files = [a["browser_download_url"] for a in release["assets"] if a["name"].endswith(".zip")]
    match = [f for f in files if f.endswith("-" + SYSTEM + ".zip")]
    if not match and SYSTEM == "windows":  # (older releases: the zip with no system in its name)
        match = [f for f in files if not re.search("-(linux|macos|windows)", f)]
    if not match:
        raise Failed(f"euddraft {release['tag_name']} has no download for {SYSTEM}: {files}")
    folder = data_folder(home) / "StarDraft" / "euddraft" / release["tag_name"].lstrip("v")
    folder.mkdir(parents=True, exist_ok=True)
    archive = folder.parent / "euddraft.zip"
    urllib.request.urlretrieve(match[0], archive)
    if SYSTEM == "windows":
        with zipfile.ZipFile(archive) as z:
            z.extractall(folder)
    else:  # (as the program: Python's zipfile keeps no links)
        tool = ["tar", "-xf", str(archive), "-C"] if SYSTEM == "macos" else ["unzip", "-o", "-q", str(archive), "-d"]
        subprocess.run([*tool, str(folder)], check=True)
    archive.unlink()
    exe = "euddraft.exe" if SYSTEM == "windows" else "euddraft"
    if not (folder / exe).is_file():  # (a zip with one folder in it)
        found = list(folder.glob("*/" + exe))
        if not found:
            raise Failed(f"no {exe} in {match[0]}")
        for f in list(found[0].parent.iterdir()):
            shutil.move(str(f), str(folder / f.name))
    if SYSTEM != "windows":
        (folder / exe).chmod(0o755)
    print(f"euddraft {release['tag_name']}: {match[0]}")


class Program:
    def __init__(self, exe, out, install):
        self.exe, self.out, self.install = exe, out, install
        self.home = out / "home"
        self.home.mkdir()
        self.env = environment(self.home)

    def run(self, name, *args, seconds=120):
        """One run of the program with these arguments; its output. The picture and the output go into --out."""
        command = [str(self.exe), *map(str, args), "--install", str(self.install), "--snapshot", str(self.out / (name + ".png"))]
        try:
            r = subprocess.run(command, capture_output=True, env=self.env, timeout=seconds)
        except subprocess.TimeoutExpired as e:
            raise Failed(f"{name}: no end after {seconds} seconds\n" + (e.stdout or b"").decode("utf-8", "replace")) from e
        text = (r.stdout + r.stderr).decode("utf-8", "replace").replace("\r\n", "\n")
        (self.out / (name + ".txt")).write_text(text, encoding="utf-8")
        if r.returncode or "(WRONG)" in text or "crash: report" in text:
            raise Failed(f"{name}: exit code {r.returncode}\n{text}")
        return text

    def save(self, name, source, *args):
        """Opens the map, does what `args` say and saves it as <name>.scx; the saved map's counts and its path."""
        target = self.out / (name + ".scx")
        text = self.run(name, source, *args, "--saveas", target)
        m = re.search(r"^save round-trip: .*: (\d+) units, (\d+) doodads, (\d+) sprites, (\d+) locations, (\d+ x \d+): "
                      r"the saved map is the same \(yes\)$", text, re.M)
        if not m or not target.is_file():
            raise Failed(f"{name}: the map is not saved\n{text}")
        return m.groups(), target


def tiles(program, name, path):
    """The tiles of a map, as the program counts them after it opens the map (value:count|...)."""
    m = re.search(r" tilehist=(\S+)", program.run(name, path, "--histbox", "0,0,255,255", "--key", "Esc"))
    if not m:
        raise Failed(f"{name}: the output has no tiles")
    return m.group(1)


def same(name, got, want):
    if got != want:
        raise Failed(f"{name}: {got}, not {want}")
    print(f"ok: {name}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--install")
    p.add_argument("--no-build", action="store_true", help="leave out step 4")
    a = p.parse_args()
    out = Path(a.out).resolve()
    if out.exists() and any(out.iterdir()):
        sys.exit(f"{out} is not empty")
    out.mkdir(parents=True, exist_ok=True)
    install = Path(a.install).resolve() if a.install else out / "game"
    if not a.install:
        subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "ci" / "fake_game.py"), str(install)], check=True)
    program = Program(Path(a.exe).resolve(), out, install)
    try:
        first, saved = program.save("1-saved", DATA / "map.scx")
        if int(first[0]) == 0:
            raise Failed("the map of the test has no units")
        same("1. the map opens and saves", program.save("1-again", saved)[0], first)

        edited, target = program.save("2-no-units", saved, "--mode", "units", "--key", "Ctrl+A", "--key", "Del")
        same("2. an edit is in the saved map", program.save("2-again", target)[0], ("0", *first[1:]))
        same("2. the edited map is the one that opens", edited, ("0", *first[1:]))

        painted = program.save("3-painted", saved, "--mode", "terrain", "--rect", "--click", "tile40", "--drag", "700,400-900,600")[1]
        before, after = tiles(program, "3-before", saved), tiles(program, "3-after", painted)
        same("3. painted terrain is in the saved map", before != after, True)

        if not a.no_build:
            get_euddraft(program.home)
            project = out / "project"
            shutil.copytree(DATA / "project", project)
            text = program.run("4-build", project / "project.stardraft", "--workspace", "project", "--log", "--build", seconds=420)
            built = project / "project_EUD.scx"
            if "build: built (yes)" not in text or not built.is_file():
                raise Failed("4-build: no built map\n" + text)
            print(f"ok: 4. the project builds ({built.stat().st_size} bytes)")
            program.run("4-open-built", built)
            print("ok: 4. the built map opens")
    except Failed as e:
        print(f"FAILED: {e}")
        return 1
    finally:  # (the pictures, the output and the maps stay)
        shutil.rmtree(out / "home", ignore_errors=True)
        if not a.install:
            shutil.rmtree(install, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
