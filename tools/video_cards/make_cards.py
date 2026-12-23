"""Render the release video's cards (cards.html) to PNGs with headless Chrome or Edge.

    python -I tools/video_cards/make_cards.py title <out.png> --version 0.9.4 --items "Overlays|Map only|Start page"
    python -I tools/video_cards/make_cards.py caption <out.png> --text "View > Map only [F11]: only the map" [--label New]
    python -I tools/video_cards/make_cards.py end <out.png> --version 0.9.4
    python -I tools/video_cards/make_cards.py feature <out.png> --category "Ramps" --number 01.03 --text "One line" [--label New]

stitch.py animates the title card with title_frames (the page's t=: the logo and the texts fade in).

A caption is transparent around its bar (it goes over a clip). The page loads its fonts from Google Fonts, as the website
does; a key in brackets ([F11]) is drawn as a key cap.
"""
import argparse
import os
import subprocess
import sys
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
BROWSERS = [r"C:\Program Files\Google\Chrome\Application\chrome.exe", r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
            "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", "google-chrome", "chromium"]


# The cards' size in pixels; the page is always 1600 wide, drawn larger for a larger video (stitch.py sets it).
W, H = 1600, 1016


def browser():
    for b in BROWSERS:
        if os.path.isabs(b) and os.path.exists(b):
            return b
    return BROWSERS[-2]


def render(card, out, **params):
    query = urllib.parse.urlencode({"card": card, **{k: v for k, v in params.items() if v}}, quote_via=urllib.parse.quote)
    url = "file:///" + os.path.join(HERE, "cards.html").replace("\\", "/") + "?" + query
    subprocess.run([browser(), "--headless=new", "--disable-gpu", "--hide-scrollbars", f"--force-device-scale-factor={W / 1600:g}",
                    "--default-background-color=00000000", "--virtual-time-budget=4000", f"--window-size=1600,{round(H * 1600 / W)}",
                    "--screenshot=" + os.path.abspath(out), url], check=True, capture_output=True)
    return out


def title_frames(folder, seconds, fps, **params):
    """The title card's animation as PNGs folder/f0000.png ... (cards.html with t=), a few at a time; the pattern. The first
    frame is the finished card (a video's preview is its first frame; 1/30 s does not show when it plays)."""
    from concurrent.futures import ThreadPoolExecutor
    n = int(round(seconds * fps))
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(lambda i: render("title", os.path.join(folder, f"f{i:04d}.png"), t=f"{(i if i else n - fps // 2) / fps:.4f}", **params), range(n)))
    return os.path.join(folder, "f%04d.png")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("card", choices=["title", "feature", "list", "caption", "end"])
    p.add_argument("out")
    p.add_argument("--version")
    p.add_argument("--items")
    p.add_argument("--text")
    p.add_argument("--label")
    p.add_argument("--category")
    p.add_argument("--number")
    a = p.parse_args()
    print(render(a.card, a.out, version=a.version, items=a.items, text=a.text, label=a.label, category=a.category,
                 number=a.number))


if __name__ == "__main__":
    sys.exit(main())
