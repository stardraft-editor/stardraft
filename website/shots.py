#!/usr/bin/env python3
"""Takes the screenshots of the website (website/assets/shots and assets/social.jpg) with the program as it is now.

usage: python3 -I website/shots.py --exe <stardraft> --cli <stardraft-cli> --install <StarCraft folder> --maps <folder>
                                   [--portraits <StarCraft folder>] [--only map,quick,...] [--out <folder>]

--maps has the maps that the captions name: "(2)Crescent Dyne.scm" (scmscx.com/map/hksRyYbr), "Cave Wars v012.scx"
(scmscx.com/map/3pV5r4BV) and "(1)Underdogs03.scx" (scmscx.com/map/zHpYG5Gy). The project AshenCrown (the triggers and
the Data workspace) is made here, on a copy of Crescent Dyne. --portraits: another game folder for the briefing, when
--install has no portraits. Needs Pillow. Each picture is a window of 1890 x 1260; the features that are not public yet
stay hidden (--public). The briefing shows the time that the caption names, and korean.webp is Program options in Korean
over the triggers in Korean.

Look at each picture before a push: the captions and the alt texts (EN and KO in website/build.py) must fit it.
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageEnhance, ImageFilter

HERE = Path(__file__).resolve().parent
SIZE = (1890, 1260)
HERO = "20"  # Jim Raynor (Marine)


def block(name, args=None, *lists):
    return {"block": name, "args": args or {}, "lists": list(lists)}


def text(words):
    return block("act.showtext", {"text": words})


def trigger(parent, name, actions, conditions=None):
    op = {"op": "add_trigger", "parent": parent, "name": name, "actions": actions}
    return dict(op, conditions=conditions) if conditions else op


def units(n, unit):
    return block("act.createunit", {"n": str(n), "unit": unit, "player": "P8"})


def few(n, unit, compare="AtMost"):
    return [block("cond.bring", {"player": "P8", "cmp": compare, "n": str(n), "unit": unit})]


# The triggers of AshenCrown. The one that triggers.webp shows is "Hero power: Second Wind (Q)" (2:1).
TRIGGERS = [
    {"op": "add_variable", "parent": "0", "name": "level", "initial": "1"},
    trigger("1", "Welcome the heroes", [text("Welcome to the Ashen Crown.")]),
    trigger("1", "Create the heroes", [block("act.foreachplayer", {"players": "Force1"}, [
        block("act.createunit", {"n": "1", "unit": HERO, "player": "CurrentPlayer"})])]),
    trigger("1", "Wake the Behemoth", [units(1, "48")]),
    trigger("2", "Healing shrine", [block("act.modifyhp", {"player": "Force1", "pct": "100"})],
            [block("cond.bring", {"player": "P1", "unit": HERO})]),
    trigger("2", "Hero power: Second Wind (Q)", [block("act.foreachplayer", {"players": "Force1"}, [block(
        "act.if", None,
        [block("cond.keydown", {"player": "CurrentPlayer", "key": "Q"}),
         block("cond.accumulate", {"player": "CurrentPlayer", "n": "25"})],
        [block("act.setresources", {"mod": "Subtract", "n": "25", "player": "CurrentPlayer"}),
         block("act.modifyhp", {"unit": HERO, "player": "CurrentPlayer"}), text("Second Wind! The hero is healed.")],
        [text("Second Wind needs 25 minerals.")])])]),
    trigger("2", "Respawn the crawlers", [units(6, "37")], few(2, "37")),
    trigger("2", "Respawn the spitters", [units(4, "38")], few(1, "38")),
    trigger("2", "The Behemoth falls", [block("act.once", None, [
        text("The Ashen Behemoth falls. The land is free."), block("act.victory", {"who": "Force1"})])],
        few(0, "48", "Exactly")),
]
DATA = [{"op": "set_field", "table": "units", "entry": int(HERO), "field": "Hit Points", "value": 1200},
        {"op": "set_field", "table": "units", "entry": int(HERO), "field": "Armor", "value": 4}]


def make_project(a, folder):
    def cli(*args):
        r = subprocess.run([a.cli, "--install", a.install, *map(str, args)], capture_output=True, text=True, encoding="utf-8")
        if not r.stdout.startswith('{"ok": true'):
            sys.exit(f"stardraft-cli {args[0]}: {r.stdout}{r.stderr}")
    cli("project-new", folder, "AshenCrown", Path(a.maps) / "(2)Crescent Dyne.scm")
    for name, ops in (("project-triggers-apply", TRIGGERS), ("project-data-apply", DATA)):
        (folder / "ops.json").write_text(json.dumps(ops), encoding="utf-8")
        cli(name, folder / "AshenCrown", folder / "ops.json")
    return folder / "AshenCrown" / "project.stardraft"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("--exe", "--cli", "--install", "--maps"):
        p.add_argument(name, required=True)
    p.add_argument("--portraits")
    p.add_argument("--only")
    p.add_argument("--out", default=str(HERE / "assets"))
    a = p.parse_args()
    maps, out = Path(a.maps), Path(a.out)
    (out / "shots").mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    if sys.platform != "darwin":
        env.setdefault("SDL_VIDEODRIVER", "offscreen")
    with tempfile.TemporaryDirectory() as t:
        work = Path(t)
        project = make_project(a, work)
        (work / "korean.json").write_text('{"Language": "ko"}', encoding="utf-8")
        triggers, data = [project, "--workspace", "triggers", "--trig", "2:1", "--trigcode"], [project, "--workspace", "data", "--data"]
        shots = {
            "map": [maps / "(2)Crescent Dyne.scm", "--mode", "units", "--wheel", "950,760,0,3:Ctrl"],
            "quick": [maps / "Cave Wars v012.scx", "--mode", "units", "--wheel", "950,500,0,5:Ctrl", "--key", "Q", "--type", "protoss"],
            "generate": ["--newpage", "generate", "--wait", "4000"],
            "triggers": triggers,
            "data": [*data, "units:" + HERO],
            "weapons": [*data, "weapons:0"],
            "buttons": [*data, "buttons:51"],
            "images": [*data, "images:239", "--wait", "1500"],
            "briefing": [maps / "(1)Underdogs03.scx", "--workspace", "briefing", "--briefing", "14:19000", "--wait", "1500"],
            "korean": [*triggers, "--lang", "ko"],
        }
        if a.only:
            shots = {k: v for k, v in shots.items() if k in a.only.split(",")}

        def run(name, args, size=SIZE):
            png = work / (name + ".png")
            install = a.portraits if name == "briefing" and a.portraits else a.install
            command = [a.exe, *map(str, args), "--install", install, "--public", "--size", "%dx%d" % size, "--snapshot", str(png)]
            r = subprocess.run(command, capture_output=True, env=env, timeout=170)
            if r.returncode or not png.is_file():
                raise SystemExit(f"{name}: exit code {r.returncode}\n" + (r.stdout + r.stderr).decode("utf-8", "replace"))
            return Image.open(png).convert("RGB")

        with ThreadPoolExecutor(3) as pool:
            pictures = dict(zip(shots, pool.map(lambda n: run(n, shots[n]), shots)))
        if "korean" in pictures:
            window = run("options", ["--settings", work / "korean.json", "--lang", "ko", "--dialog", "options"], (1040, 700))
            page = ImageEnhance.Brightness(pictures["korean"]).enhance(0.55)
            at = ((page.width - window.width) // 2, (page.height - window.height) // 2)
            shadow = Image.new("L", page.size, 0)
            shadow.paste(200, (at[0], at[1] + 10, at[0] + window.width, at[1] + window.height + 10))
            page.paste((0, 0, 0), (0, 0), shadow.filter(ImageFilter.GaussianBlur(24)))
            page.paste((70, 74, 80), (at[0] - 1, at[1] - 1, at[0] + window.width + 1, at[1] + window.height + 1))
            page.paste(window, at)
            pictures["korean"] = page
        for name, picture in pictures.items():
            picture.save(out / "shots" / (name + ".webp"), quality=88, method=6)
        if "map" in pictures:
            pictures["map"].resize((1200, 800), Image.LANCZOS).save(out / "social.jpg", quality=85)
    print("written: " + ", ".join(shots))


if __name__ == "__main__":
    main()
