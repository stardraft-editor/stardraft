"""Render the release video's cards (cards.html) to PNGs with headless Chrome or Edge.

    python -I tools/video_cards/make_cards.py title <out.png> --version 0.9.4 --items "Overlays|Map only|Start page"
    python -I tools/video_cards/make_cards.py caption <out.png> --text "View > Map only [F11]: only the map" [--label New]
    python -I tools/video_cards/make_cards.py end <out.png> --version 0.9.4
    python -I tools/video_cards/make_cards.py feature <out.png> --category "Ramps" --number 01.03 --text "One line" [--label New]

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


def browser():
    for b in BROWSERS:
        if os.path.isabs(b) and os.path.exists(b):
            return b
    return BROWSERS[-2]


def render(card, out, **params):
    query = urllib.parse.urlencode({"card": card, **{k: v for k, v in params.items() if v}}, quote_via=urllib.parse.quote)
    url = "file:///" + os.path.join(HERE, "cards.html").replace("\\", "/") + "?" + query
    subprocess.run([browser(), "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1",
                    "--default-background-color=00000000", "--virtual-time-budget=4000", "--window-size=1600,1016",
                    "--screenshot=" + os.path.abspath(out), url], check=True, capture_output=True)
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("card", choices=["title", "feature", "caption", "end"])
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
