#!/usr/bin/env python3
"""A short video of a feature, for the release notes: the real program in a real window, used with a real mouse and keys.

The screen is recorded and cropped to the window, so that menus, context menus and popups show as they do for a user.
AutoHotkey moves the mouse and types, so this uses the desktop while it runs. It stops at once when a person touches the
mouse or the keyboard, or when another program's window comes to the front. It starts the program it is given, on a copy
of the map with a settings file of its own, and ends only that program.

A demo is a JSON file. Places are in the window's client area:

    {"map": "<map file, or none: the start page>", "size": [1600, 1000], "steps": [
        {"text": "Pick a Marine", "click": [1386, 429]},
        {"rclick": [700, 650]}, {"altclick": [120, 668]}, {"shiftclick": [700, 650]}, {"ctrlclick": [700, 650]}, {"move": [700, 650]},
        {"drag": [640, 560, 820, 700]}, {"wheel": [145, 491, 3]}, {"key": "^a"}, {"wait": 500}]}

"pos": [-8, 0] puts the window at that place of the screen (default 40, 40: a window as large as the screen needs another). "altwheel": [x, y, n] turns the wheel n notches with Alt held ("ctrlwheel": with Ctrl held). "caption_at": [x, top, width] places the caption
box. A step's "text" is the caption from that step on ("label": a word over it, as New, for the video tools' captions);
"hold" is how long the step stays, in ms (default 900). Each caption's time (ms from the recording's start), label and
text go to <out>.captions.tsv; "draw_captions": false leaves them off the recording, for tools/video_cards/stitch.py to
draw them.

    python -I tools/demo_video.py <exe> <demo.json> <out.mp4>
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

AHK = r"C:\Program Files\AutoHotkey\v2\AutoHotkey64.exe"

HEADER = r'''#Requires AutoHotkey v2
#SingleInstance Off
InstallKeybdHook
InstallMouseHook
SetTitleMatchMode 2
CoordMode "Mouse", "Client"
SendMode "Event"
SetDefaultMouseSpeed 18
SetKeyDelay 40, 40
pid := {pid}
win := "ahk_pid " pid
if !WinWait(win, , 30)
    ExitApp 2
Sleep 4000
main := 0
Loop 100 {{  ; the main window (not a tooltip or a splash of the same program)
    for hwnd in WinGetList(win) {{
        WinGetPos , , &ww, &wh, hwnd
        if ww >= 400 && wh >= 300 {{
            main := hwnd
            break
        }}
    }}
    if main
        break
    Sleep 100
}}
if !main
    ExitApp 2
win := "ahk_id " main
WinActivate win
WinMove {px}, {py}, , , win
WinMove {px}, {py}, {w} + 16, {h} + 39 + 16, win
Sleep 800
WinGetClientPos &cx, &cy, &cw, &ch, win
FileAppend cx " " cy " " cw " " ch, "{rect}"
while !FileExist("{go}")
    Sleep 50
started := A_TickCount  ; (the recording's start: the captions' times are from it)
MouseGetPos &homeX, &homeY
caption := Gui("+AlwaysOnTop -Caption +ToolWindow +E0x20")
caption.BackColor := "101010"
if FileExist("{font}")  ; (the font the program ships: fonts/NotoSans-Regular.ttf, loaded for this script only)
    DllCall("gdi32\AddFontResourceEx", "Str", "{font}", "UInt", 0x10, "Ptr", 0)
caption.SetFont("s26 cWhite", FileExist("{font}") ? "Noto Sans" : "Segoe UI")
caption.MarginX := 0, caption.MarginY := 0
label := caption.AddText("Center x0 y12 w{capw} h48", "")
Guard() {{
    if A_TimeIdlePhysical < 200
        ExitApp 3
    ; (another window: it stops, unless the program's own window comes back within a second: between two of its
    ; dialogs, no window or another one is in front for a moment)
    loop 10 {{
        if WinExist("A") && WinGetPID("A") = pid
            return
        Sleep 100
    }}
    ExitApp 4
}}
Say(text, tag := "") {{
    FileAppend (A_TickCount - started) "`t" tag "`t" text "`n", "{captions}", "UTF-8"  ; (the captions' timeline: the video tools draw them)
    if !{draw}
        return
    label.Value := text
    if text = ""
        caption.Hide()
    else
        caption.Show("x" (cx + {capx} - {capw} // 2) " y" (cy + {capy}) " w{capw} h72 NoActivate")
}}
Sleep 600
'''


def quoted(text):
    return '"' + text.replace('`', '``').replace('"', '`"') + '"'


def step_code(step):
    lines = ["Guard()"]
    if "text" in step:
        lines.append(f"Say({quoted(step['text'])}, {quoted(step.get('label', ''))})")
    if "move" in step:
        lines.append("MouseMove {}, {}".format(*step["move"]))
    for name, button, mods in (("click", "Left", ""), ("rclick", "Right", ""), ("altclick", "Left", "Alt"), ("shiftclick", "Left", "Shift"), ("ctrlclick", "Left", "Ctrl")):
        if name in step:
            x, y = step[name]
            lines += [f"MouseMove {x}, {y}", "Sleep 250", "Guard()"]
            if mods:
                lines.append(f'Send "{{{mods} down}}"')
            lines.append(f'Click "{button}"')
            if mods:
                lines.append(f'Send "{{{mods} up}}"')
    if "drag" in step:
        x0, y0, x1, y1 = step["drag"][:4]
        speed = step["drag"][4] if len(step["drag"]) > 4 else 70  # (0 fastest, 100 slowest)
        lines += [f"MouseMove {x0}, {y0}", "Sleep 250", "Guard()", 'Click "Down"', f"MouseMove {x1}, {y1}, {speed}", "Sleep 150", 'Click "Up"']
    if "sweep" in step:  # the button held while the mouse goes along the points: [[x, y], ...] (each move at speed 8)
        pts = step["sweep"]
        lines += [f"MouseMove {pts[0][0]}, {pts[0][1]}", "Sleep 200", "Guard()", 'Click "Down"']
        lines += [f"MouseMove {x}, {y}, 8" for x, y in pts[1:]]
        lines += ["Sleep 100", 'Click "Up"']
    if "wheel" in step:
        x, y, n = step["wheel"]
        lines += [f"MouseMove {x}, {y}", "Sleep 500", "Guard()"]
        lines += [f'Click "{"WheelUp" if n > 0 else "WheelDown"}"', "Sleep 120"] * abs(n)
    if "altwheel" in step:  # Alt held while the wheel turns (the program must see Alt down first)
        x, y, n = step["altwheel"]
        lines += [f"MouseMove {x}, {y}", "Sleep 300", "Guard()", 'Send "{Alt down}"', "Sleep 200"]
        lines += [f'Click "{"WheelUp" if n > 0 else "WheelDown"}"', "Sleep 700"] * abs(n)
        lines += ["Sleep 100", 'Send "{Alt up}"']
    if "ctrlwheel" in step:  # Ctrl held while the wheel turns (palettes: bigger or smaller items)
        x, y, n = step["ctrlwheel"]
        lines += [f"MouseMove {x}, {y}", "Sleep 300", "Guard()", 'Send "{Ctrl down}"', "Sleep 200"]
        lines += [f'Click "{"WheelUp" if n > 0 else "WheelDown"}"', "Sleep 160"] * abs(n)
        lines += ["Sleep 100", 'Send "{Ctrl up}"']
    if "key" in step:
        lines.append(f"Send {quoted(step['key'])}")
    lines.append(f"Sleep {step.get('hold', step.get('wait', 900))}")
    return "\n".join(lines) + "\n"


def main():
    exe, demo_path, out = (os.path.abspath(p) for p in sys.argv[1:4])
    with open(demo_path, encoding="utf-8") as f:
        demo = json.load(f)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import ui_text_lint
    if bad := ui_text_lint.caption_problems([s["text"] for s in demo["steps"] if s.get("text")]):
        sys.exit("captions that break the text rules (docs/dev/PRINCIPLES.md, Text):\n  " + "\n  ".join(bad))
    w, h = demo.get("size", [1600, 1000])
    code = 1
    with tempfile.TemporaryDirectory() as folder:
        # (no "map": the program starts on its start page. "copy": false opens the map where it is, not a copy in a
        # temporary folder: a path the video shows, as the start page's recent list does)
        map_copy = None
        if demo.get("map"):
            map_copy = demo["map"] if demo.get("copy") is False else os.path.join(folder, "demo" + os.path.splitext(demo["map"])[1])
            if map_copy != demo["map"]: shutil.copy(demo["map"], map_copy)
        settings = os.path.join(folder, "settings.json")
        with open(settings, "w", encoding="utf-8") as f:
            json.dump(demo.get("settings", {}), f)
        rect, go = os.path.join(folder, "rect.txt"), os.path.join(folder, "go")
        # ("args": more of the program's options; "--clipboard" with a file: a Copy writes the text there, for a second
        # program such as tools/collab_demo_peer.cpp)
        program = subprocess.Popen([exe, *([map_copy] if map_copy else []), "--settings", settings, "--silent", "--demo", *demo.get("args", [])], cwd=folder)
        script = os.path.join(folder, "demo.ahk")
        with open(script, "w", encoding="utf-8") as f:
            capx, capy, capw = demo.get("caption_at", [w // 2, h - 120, 1200])  # the caption box's middle and top, in the client area
            captions = os.path.splitext(out)[0] + ".captions.tsv"
            if os.path.exists(captions): os.remove(captions)
            f.write(HEADER.format(pid=program.pid, w=w, h=h, rect=rect, go=go, px=demo.get("pos", [40, 40])[0], py=demo.get("pos", [40, 40])[1], capx=capx, capy=capy, capw=capw,
                                  captions=captions, draw="true" if demo.get("draw_captions", True) else "false",
                                  font=os.path.join(os.path.dirname(exe), "fonts", "NotoSans-Regular.ttf")))
            for step in demo["steps"]:
                f.write(step_code(step))
            f.write('Say("")\nSleep 500\nMouseMove homeX, homeY, 0\nExitApp 0\n')
        driver = subprocess.Popen([AHK, script])
        recorder = None
        try:
            while not os.path.exists(rect):
                if driver.poll() is not None:
                    sys.exit(f"no window (AutoHotkey ended with {driver.returncode})")
                time.sleep(0.1)
            time.sleep(0.1)
            with open(rect, encoding="utf-8") as f:
                x, y, cw, ch = (int(v) for v in f.read().split())
            cw, ch = cw & ~1, ch & ~1
            recorder = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "gdigrab", "-framerate", "30", "-draw_mouse", "1", "-offset_x", str(x), "-offset_y", str(y),
                                         "-video_size", f"{cw}x{ch}", "-i", "desktop", "-c:v", "libx264", "-preset", "veryfast", "-pix_fmt", "yuv420p", "-crf", "20", "-movflags", "+faststart", out],
                                        stdin=subprocess.PIPE)
            time.sleep(1.0)
            open(go, "w").close()
            code = driver.wait()
        finally:
            if recorder:
                recorder.communicate(b"q", timeout=20)
            if driver.poll() is None:
                driver.kill()
            program.kill()
            program.wait()
    reasons = {3: "stopped: someone used the mouse or the keyboard", 4: "stopped: another program's window came to the front"}
    if code:
        sys.exit(reasons.get(code, f"AutoHotkey ended with {code}"))
    print(out)


if __name__ == "__main__":
    main()
