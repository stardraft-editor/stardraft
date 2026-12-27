"""A release video from the demo clips (tools/demo_video.py with "draw_captions": false): the title card, each clip with
its captions as caption bars (from <clip>.captions.tsv), then the end card. Cards: cards.html, rendered by make_cards.py.

    python -I tools/video_cards/stitch.py --version 0.9.4 --out whats-new.mp4 <clip.mp4>... [--items "Overlays|Map only|..."]
    python -I tools/video_cards/stitch.py --category "Paint terrain" --number 01 --out 01.mp4 <clip.mp4>... [--items ...]

    python -I tools/video_cards/stitch.py --feature "Ramps" --number 01.08 --line "One line" --out 01.08.mp4 <clip.mp4>...

With --feature (one feature's short video, from tools/video_cards/showcase.py), a short card with the feature's name,
number and one line comes first, and there is no end card.
With --category (a feature showcase video: the website's Features section and the tour video), the title card has the
feature's name and number in place of the version, and there is no end card.

Each clip runs from its first caption (less a moment) to its end; a caption bar fades in when its caption starts and
out when the next one does (at the top of the video when its label starts with ^). Segments fade from and to black. The video has the clips' size (all the same); record them at
the full resolution of the screen. A .png in place of a clip (make_cards.py list) shows for --still seconds.
"""
import argparse
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_cards  # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import ui_text_lint  # noqa: E402

W, H, FPS = 1600, 1016, 30  # (W and H: the clips', main)
TITLE_S, FEATURE_S, END_S, FADE = 4.2, 1.8, 3.0, 0.35


def captions(clip):
    """[(seconds, label, text)] of a clip; the last one (an empty text) is the clip's end."""
    out = []
    with open(os.path.splitext(clip)[0] + ".captions.tsv", encoding="utf-8-sig") as f:
        for line in f:
            ms, label, text = (line.rstrip("\n").split("\t") + ["", ""])[:3]
            out.append((int(ms) / 1000, label, text))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("clips", nargs="+")
    p.add_argument("--version")
    p.add_argument("--category", help="a feature showcase video: the feature's name (no end card)")
    p.add_argument("--number", help="the feature's number, with --category or --feature")
    p.add_argument("--feature", help="one feature's short video: the feature's name (a short card, no end card)")
    p.add_argument("--line", help="the feature card's one line, with --feature")
    p.add_argument("--label", help="New or Experimental on the feature card, with --feature")
    p.add_argument("--out", required=True)
    p.add_argument("--items", help="the clips' names on the title card, with |")
    p.add_argument("--sub", help="the line under the version on the title card (default: What's new)")
    p.add_argument("--still", type=float, default=6, help="the seconds that a .png shows (default 6)")
    a = p.parse_args()
    if not a.version and not a.category and not a.feature:
        p.error("--version, --category or --feature is needed")
    bad = ui_text_lint.caption_problems([c[2] for f in a.clips if not f.endswith(".png") for c in captions(f) if c[2]] + ([a.line] if a.line else []))
    bad += ui_text_lint.caption_problems((a.items or "").split("|") if a.items else [], card=True)
    if bad:
        sys.exit("captions that break the text rules (docs/dev/PRINCIPLES.md, Text):\n  " + "\n  ".join(bad))
    title_s = FEATURE_S if a.feature else TITLE_S
    global W, H
    size = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height", "-of", "csv=p=0",
                           next(c for c in a.clips if not c.endswith(".png"))], capture_output=True, text=True, check=True).stdout
    W, H = (int(v) for v in size.strip().split(","))
    make_cards.W, make_cards.H = W, H
    with tempfile.TemporaryDirectory() as tmp:
        inputs, chains, parts, n = [], [], [], 0

        def add_input(args):
            nonlocal n
            inputs.extend(args)
            n += 1
            return n - 1

        def part(label):
            """The inputs and chains so far, which end in [label], as a file of its own (all in one run would need the
            memory of every clip's frames), for the join at the end."""
            nonlocal n
            graph = ";".join(chains)
            if "format=yuv420p" not in chains[-1]:
                graph = graph[:-len(f"[{label}]")] + f",format=yuv420p[{label}]"
            parts.append(os.path.join(tmp, f"part{len(parts):03d}.mp4"))
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", *inputs, "-filter_complex", graph, "-map", f"[{label}]", "-r", str(FPS),
                            "-c:v", "libx264", "-preset", "slow", "-crf", "21", "-pix_fmt", "yuv420p", parts[-1]], check=True)
            inputs.clear(), chains.clear()
            n = 0

        if a.feature:
            # a feature's card: there from the first frame (a video's preview is its first frame), with a slow push in
            title = make_cards.render("feature", os.path.join(tmp, "title.png"), category=a.feature, number=a.number,
                                      text=a.line, label=a.label)
            i = add_input(["-loop", "1", "-t", f"{title_s}", "-i", title])
            chains.append(f"[{i}:v]scale={W * 2}:{H * 2},zoompan=z='1+0.035*on/({title_s}*{FPS})':x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)'"
                          f":d=1:s={W}x{H}:fps={FPS},fade=t=out:st={title_s - FADE}:d={FADE},setsar=1[s0]")
        else:
            # the title card, animated (make_cards.title_frames): the logo comes into focus, then the texts fade up
            frames = os.path.join(tmp, "title")
            os.makedirs(frames)
            pattern = make_cards.title_frames(frames, title_s, FPS, version=a.version, items=a.items, sub=a.sub, category=a.category,
                                              number=a.number)
            i = add_input(["-framerate", str(FPS), "-i", pattern])
            chains.append(f"[{i}:v]scale={W}:{H},fps={FPS},fade=t=out:st={title_s - FADE}:d={FADE},setsar=1[s0]")
        part("s0")
        for k, clip in enumerate(a.clips, 1):
            if clip.endswith(".png"):
                v = add_input(["-loop", "1", "-t", f"{a.still}", "-i", clip])
                chains.append(f"[{v}:v]scale={W}:{H},fps={FPS},setsar=1,fade=t=in:d={FADE},fade=t=out:st={a.still - FADE:.2f}:d={FADE},format=yuv420p[s{k}]")
                part(f"s{k}")
                continue
            caps = captions(clip)
            texts = [c for c in caps if c[2]]
            start, stop = max(0.0, texts[0][0] - 0.4), caps[-1][0] + 0.2
            dur = stop - start
            v = add_input(["-ss", f"{start:.2f}", "-t", f"{dur:.2f}", "-i", clip])
            base = f"[{v}:v]scale={W}:{H},setsar=1,fps={FPS},setpts=PTS-STARTPTS[c{k}_0]"
            chains.append(base)
            cur = f"c{k}_0"
            for j, (t, label, text) in enumerate(texts):
                t0 = t - start
                t1 = (texts[j + 1][0] if j + 1 < len(texts) else caps[-1][0]) - start
                png = make_cards.render("caption", os.path.join(tmp, f"cap{k}_{j}.png"), text=text, label=label.lstrip("^"),
                                        at="top" if label.startswith("^") else None)
                c = add_input(["-loop", "1", "-t", f"{t1 - t0:.2f}", "-i", png])
                fade_out = max(0.0, t1 - t0 - 0.2)
                chains.append(f"[{c}:v]format=rgba,fade=t=in:d=0.25:alpha=1,fade=t=out:st={fade_out:.2f}:d=0.2:alpha=1,"
                              f"setpts=PTS-STARTPTS+{t0:.2f}/TB[o{k}_{j}]")
                chains.append(f"[{cur}][o{k}_{j}]overlay=0:0:eof_action=pass[c{k}_{j + 1}]")
                cur = f"c{k}_{j + 1}"
            chains.append(f"[{cur}]fade=t=in:d={FADE},fade=t=out:st={dur - FADE:.2f}:d={FADE},format=yuv420p[s{k}]")
            part(f"s{k}")
        if not a.category and not a.feature:
            end = make_cards.render("end", os.path.join(tmp, "end.png"), version=a.version)
            e = add_input(["-loop", "1", "-t", f"{END_S}", "-i", end])
            chains.append(f"[{e}:v]scale={W}:{H},fps={FPS},fade=t=in:d={FADE},setsar=1,format=yuv420p[s{len(a.clips) + 1}]")
            part(f"s{len(a.clips) + 1}")
        listed = os.path.join(tmp, "parts.txt")
        with open(listed, "w", encoding="utf-8") as f:
            f.writelines("file '" + q.replace("\\", "/") + "'\n" for q in parts)
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", listed, "-c", "copy", "-movflags", "+faststart", a.out],
                       check=True)
    print(a.out)


if __name__ == "__main__":
    main()
