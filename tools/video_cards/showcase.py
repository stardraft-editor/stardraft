"""The feature showcase: one short card and one short video for each feature of the program, from one script file.

    python -I tools/video_cards/showcase.py check  [--script <SCRIPT.md>] [--dir <folder of the recordings>]
    python -I tools/video_cards/showcase.py list   [--category 03] [--tag new] [--todo]
    python -I tools/video_cards/showcase.py json   <out.json>            (the website's Features section reads it)
    python -I tools/video_cards/showcase.py demos  [<id>...]             (a demo JSON skeleton for each scene with none)
    python -I tools/video_cards/showcase.py card   <id> <out.png>        (the feature's card)
    python -I tools/video_cards/showcase.py still  <id> <frame.png>      (the feature's still -> stills/<id>.png and .webp)
    python -I tools/video_cards/showcase.py build  <id>... | --all       (card + recorded clips -> <id>.mp4)
    python -I tools/video_cards/showcase.py category <NN>                (its features' videos -> NN.mp4)

The script (default tools/video_cards/showcase/SCRIPT.md) has a part for each category and one for each feature:

    ## 01 Paint terrain
    Chips: Brushes and cliffs | Fill and spray | Ramps and remix

    ### 01.03 Ramps
    Card: A ramp on any straight cliff edge, in one click.
    Tags: melee, ums, new
    Map: plateau40
    1. "Ramps along a cliff" - Ramp tool; click the plateau's south-west edge.
    2. "..." - ...
    Still: the ramp close up.

Card is the one line of the feature's card (on the page and in the video). Tags name the audiences (melee, ums, eud,
mods) and the states (tour: in the tour video; new, experimental, needs-mod, windows, network). Map names a map of
tools/video_cards/showcase/maps (MAPS below; "none": the start page). Each numbered line is a scene: its caption (the text on the screen, [Q] = a key cap), then
what the recording does. A scene is recorded with tools/demo_video.py from <dir>/<id>/<n>.json ("draw_captions": false),
which gives <n>.mp4 and <n>.captions.tsv; build puts the card before the clips.
"""
import argparse
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DIR = os.path.join(ROOT, "research", "showcase")
AUDIENCES = {"melee", "ums", "eud", "mods"}
STATES = {"tour", "new", "experimental", "needs-mod", "windows", "network"}
MAPS = {"none", "blank40", "plateau40", "sym40", "melee64", "ladder", "space40", "umsmap", "probe", "ashen", "modmap"}
CARD_MAX, CAPTION_MAX, TITLE_MAX, SCENES_MAX = 80, 48, 30, 3
SCENE_S = 5.0  # a scene's planned length, for the estimates


def parse(path):
    """([category], [problem]); a category is {id, name, chips, features}, a feature {id, name, card, tags, map,
    scenes: [(caption, action)], still, line}."""
    cats, problems, cat, feat = [], [], None, None
    with open(path, encoding="utf-8") as f:
        for no, line in enumerate(f, 1):
            line = line.rstrip()
            m = re.match(r"^## (\d\d) (.+)$", line)
            if m:
                cat = {"id": m[1], "name": m[2], "chips": [], "features": []}
                cats.append(cat)
                feat = None
                continue
            m = re.match(r"^### (\d\d)\.(\d\d) (.+)$", line)
            if m:
                feat = {"id": f"{m[1]}.{m[2]}", "name": m[3], "card": "", "tags": [], "map": "", "scenes": [], "still": "",
                        "line": no}
                if not cat or cat["id"] != m[1]:
                    problems.append(f"{path}:{no}: feature {feat['id']} is not in category {m[1]}")
                else:
                    cat["features"].append(feat)
                continue
            if line.startswith("#"):
                feat = None  # another heading ends the feature, and a # or ## heading the category too
                if line.startswith("# ") or line.startswith("## "):
                    cat = None
                continue
            m = re.match(r"^(Chips|Card|Tags|Map|Still): *(.*)$", line)
            if m and m[1] == "Chips" and cat and not feat:
                cat["chips"] = [c.strip() for c in m[2].split("|")]
            elif m and feat:
                if m[1] == "Tags":
                    feat["tags"] = [t.strip() for t in m[2].split(",") if t.strip()]
                else:
                    feat[m[1].lower()] = m[2]
            else:
                m = re.match(r'^\d+\. "([^"]*)" - (.+)$', line)
                if m and feat:
                    feat["scenes"].append((m[1], m[2]))
                elif feat and re.match(r"^\d+\. ", line):
                    problems.append(f"{path}:{no}: a scene is: N. \"caption\" - what the recording does")
    return cats, problems


def check(cats, problems, path):
    seen = set()
    for c in cats:
        if not c["chips"]:
            problems.append(f"{path}: category {c['id']} has no Chips")
        for k, f in enumerate(c["features"], 1):
            at = f"{path}:{f['line']}: {f['id']}"
            if f["id"] in seen:
                problems.append(f"{at} is there twice")
            seen.add(f["id"])
            if f["id"] != f"{c['id']}.{k:02d}":
                problems.append(f"{at} should be {c['id']}.{k:02d} (in order, no gaps)")
            if len(f["name"]) > TITLE_MAX:
                problems.append(f"{at}: the name has {len(f['name'])} characters (at most {TITLE_MAX})")
            if not f["card"] or len(f["card"]) > CARD_MAX:
                problems.append(f"{at}: Card has {len(f['card'])} characters (1 to {CARD_MAX})")
            if not 1 <= len(f["scenes"]) <= SCENES_MAX:
                problems.append(f"{at}: {len(f['scenes'])} scenes (1 to {SCENES_MAX})")
            for cap, _ in f["scenes"]:
                if not cap or len(cap) > CAPTION_MAX:
                    problems.append(f"{at}: caption \"{cap}\" has {len(cap)} characters (1 to {CAPTION_MAX})")
            bad = [t for t in f["tags"] if t not in AUDIENCES | STATES]
            if bad or not set(f["tags"]) & AUDIENCES:
                problems.append(f"{at}: Tags need an audience ({', '.join(sorted(AUDIENCES))}); unknown: {bad}")
            if f["map"] not in MAPS:
                problems.append(f"{at}: Map \"{f['map']}\" is not one of {', '.join(sorted(MAPS))}")
            if not f["still"]:
                problems.append(f"{at}: no Still")
    return problems


def features(cats):
    return [f for c in cats for f in c["features"]]


def clips(f):
    """The recorded clips of a feature, in scene order; None when one is missing. A demo file may record several scenes
    (its captions say which), so a clip counts for each of its captions."""
    d, out, n = os.path.join(DIR, f["id"]), [], 0
    while n < len(f["scenes"]):
        clip = os.path.join(d, f"{n + 1}.mp4")
        tsv = os.path.join(d, f"{n + 1}.captions.tsv")
        if not (os.path.exists(clip) and os.path.exists(tsv)):
            return None
        out.append(clip)
        with open(tsv, encoding="utf-8-sig") as t:
            n += max(1, sum(1 for line in t if line.rstrip("\n").split("\t")[2:3] not in ([], [""])))
    return out


def video(f):
    return os.path.join(DIR, "out", f["id"] + ".mp4")


def state(f):
    """to do, recorded (all clips are there), video (built, no still yet) or done (the video and the still)."""
    if os.path.exists(video(f)):
        return "done" if os.path.exists(os.path.join(DIR, "stills", f["id"] + ".webp")) else "video"
    return "recorded" if clips(f) else "to do"


def seconds(f):
    return 1.8 + SCENE_S * len(f["scenes"])


def cmd_list(cats, a):
    total = 0
    for c in cats:
        rows = [f for f in c["features"] if (not a.tag or a.tag in f["tags"]) and (not a.todo or state(f) != "done")]
        if (a.category and c["id"] != a.category) or not rows:
            continue
        print(f"{c['id']} {c['name']}  ({len(rows)} features, about {sum(map(seconds, rows)):.0f} s)")
        for f in rows:
            print(f"  {f['id']}  {f['name']:<{TITLE_MAX}}  {len(f['scenes'])} sc  {state(f):<8}  {', '.join(f['tags'])}")
        total += len(rows)
    every = features(cats)
    print(f"{total} features shown; {len(every)} in all, about {sum(map(seconds, every)) / 60:.0f} min; "
          f"{sum(state(f) == 'done' for f in every)} done")


def cmd_json(cats, out):
    data = [{"id": c["id"], "name": c["name"], "chips": c["chips"], "features": [
        {"id": f["id"], "name": f["name"], "card": f["card"], "tags": f["tags"], "captions": [s[0] for s in f["scenes"]],
         "video": f["id"] + ".mp4" if os.path.exists(video(f)) else None,
         "still": f["id"] + ".webp" if os.path.exists(os.path.join(DIR, "stills", f["id"] + ".webp")) else None} for f in c["features"]]} for c in cats]
    with open(out, "w", encoding="utf-8", newline="\n") as fp:
        json.dump(data, fp, ensure_ascii=False, indent=1)
    print(out)


def cmd_demos(cats, ids):
    """A demo JSON skeleton for each scene that has none: the caption is in, the steps are to write."""
    for f in features(cats):
        if ids and f["id"] not in ids:
            continue
        d = os.path.join(DIR, f["id"])
        os.makedirs(d, exist_ok=True)
        for n, (cap, action) in enumerate(f["scenes"], 1):
            path = os.path.join(d, f"{n}.json")
            if os.path.exists(path):
                continue
            demo = {"map": "" if f["map"] == "none" else "tools/video_cards/showcase/maps/" + f["map"], "size": [1600, 1000],
                    "draw_captions": False, "todo": action, "steps": [{"text": cap, "wait": 400}, {"text": "", "wait": 300}]}
            with open(path, "w", encoding="utf-8", newline="\n") as fp:
                json.dump(demo, fp, ensure_ascii=False, indent=1)
            print(path)


def find(cats, fid):
    for f in features(cats):
        if f["id"] == fid:
            return f
    sys.exit(f"no feature {fid} in the script")


def label(f):
    return " · ".join(t.capitalize() for t in ("new", "experimental") if t in f["tags"])


def cmd_build(cats, ids):
    os.makedirs(os.path.join(DIR, "out"), exist_ok=True)
    for fid in ids:
        f = find(cats, fid)
        got = clips(f)
        if not got:
            print(f"{fid}: not all scenes are recorded ({os.path.join(DIR, fid)}); left out")
            continue
        subprocess.run([sys.executable, "-I", os.path.join(HERE, "stitch.py"), "--feature", f["name"], "--number", f["id"],
                        "--line", f["card"], "--label", label(f), "--out", video(f), *got], check=True)


def cmd_category(cats, cid):
    c = next((c for c in cats if c["id"] == cid), None) or sys.exit(f"no category {cid}")
    vids = [video(f) for f in c["features"] if os.path.exists(video(f))]
    if not vids:
        sys.exit(f"no feature of {cid} has a video yet")
    sys.path.insert(0, HERE)
    import make_cards
    out = os.path.join(DIR, "out", cid + ".mp4")
    title = make_cards.render("title", os.path.join(DIR, "out", cid + ".title.png"), category=c["name"], number=cid,
                              items="|".join(c["chips"]))
    ins = ["-loop", "1", "-t", "3.2", "-i", title]
    for v in vids:
        ins += ["-i", v]
    graph = "[0:v]fps=30,format=yuv420p,setsar=1[t];[t]" + "".join(f"[{i}:v]" for i in range(1, len(vids) + 1)) + \
            f"concat=n={len(vids) + 1}:v=1:a=0[out]"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", *ins, "-filter_complex", graph, "-map", "[out]", "-c:v", "libx264",
                    "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out], check=True)
    print(out)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("command", choices=["check", "list", "json", "demos", "card", "still", "build", "category"])
    p.add_argument("args", nargs="*")
    p.add_argument("--script", default=os.path.join(HERE, "showcase", "SCRIPT.md"))
    p.add_argument("--dir", help="the folder of the recordings and the videos (default: research/showcase)")
    p.add_argument("--category")
    p.add_argument("--tag")
    p.add_argument("--todo", action="store_true")
    p.add_argument("--all", action="store_true")
    a = p.parse_args()
    if a.dir:
        globals()["DIR"] = os.path.abspath(a.dir)
    cats, problems = parse(a.script)
    problems = check(cats, problems, a.script)
    if a.command == "check" or problems:
        for line in problems:
            print(line)
        every = features(cats)
        print(f"{len(cats)} categories, {len(every)} features, {sum(len(f['scenes']) for f in every)} scenes, "
              f"about {sum(map(seconds, every)) / 60:.0f} min; {len(problems)} problems")
        return 1 if problems else 0
    if a.command == "list":
        cmd_list(cats, a)
    elif a.command == "json":
        cmd_json(cats, a.args[0])
    elif a.command == "demos":
        cmd_demos(cats, a.args)
    elif a.command == "card":
        sys.path.insert(0, HERE)
        import make_cards
        f = find(cats, a.args[0])
        print(make_cards.render("feature", a.args[1], category=f["name"], number=f["id"], text=f["card"], label=label(f)))
    elif a.command == "still":
        f = find(cats, a.args[0])
        os.makedirs(os.path.join(DIR, "stills"), exist_ok=True)
        base = os.path.join(DIR, "stills", f["id"])
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", a.args[1], "-vf", "scale=1600:1016", base + ".png"], check=True)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", base + ".png", "-quality", "82", base + ".webp"], check=True)
        print(base + ".webp")
    elif a.command == "build":
        cmd_build(cats, [f["id"] for f in features(cats)] if a.all else a.args)
    elif a.command == "category":
        cmd_category(cats, a.args[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
