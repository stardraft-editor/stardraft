#!/usr/bin/env python3
"""Makes the help pages of the triggers: website/help/classic-triggers.html (the conditions and actions of the Classic
triggers page) and website/help/eud-triggers.html (the blocks of the Triggers workspace of an EUD project).

usage: python -I tools/trigger_help_pages.py [--cli <stardraft-cli.exe>] [--check]   (in the repository folder)
  --cli    the command line program that gives the triggers (default: build/Release/stardraft-cli.exe)
  --check  only tell: exit code 1 when a page is not the one these sources make (nothing is written)

The sources:
  - the triggers and their values, from the program: `stardraft-cli trigger-types` (classic) and
    `stardraft-cli trigger-blocks` (EUD: the block library, src/data/trigger_blocks.inc, with each value's type);
  - the texts of the classic triggers: tools/trigger_help/classic_trigger_docs.json (what each does, its values, uses,
    an example and notes), by the trigger's number;
  - the texts of the EUD blocks' values: tools/trigger_help/trigger_param_docs_conditions.json and
    trigger_param_docs_actions.json (block id -> value name -> text). The blocks' own texts (what each does, the example
    and what to watch out for) are in the block library (src/data/trigger_blocks.inc).
Change those files, then run this again: do not edit the pages by hand. Only the standard library."""
import argparse
import html
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, "tools", "trigger_help")
HELP = os.path.join(ROOT, "website", "help")
CLASSIC_PAGE = os.path.join(HELP, "classic-triggers.html")
EUD_PAGE = os.path.join(HELP, "eud-triggers.html")


def esc(s):
    return html.escape(s, quote=False)


def load(name):
    with open(os.path.join(DATA, name), encoding="utf-8") as f:
        return json.load(f)


def cli(exe, command):
    out = subprocess.run([exe, command], capture_output=True, check=True).stdout.decode("utf-8")
    j = json.loads(out)
    if not j.get("ok", True):
        sys.exit("%s %s failed: %s" % (exe, command, out[:300]))
    return j


def sentence_html(sentence):
    """The sentence with each value's place as its name in brackets: "[player] has [cmp] [n] [unit]"."""
    out, i = [], 0
    while i < len(sentence):
        if sentence[i] == "{":
            end = sentence.find("}", i)
            if end > i:
                out.append("<em>[" + esc(sentence[i + 1:end]) + "]</em>")
                i = end + 1
                continue
        out.append(esc(sentence[i]))
        i += 1
    return "".join(out)


def first_upper(s):
    return s[:1].upper() + s[1:]


def sentence_end(s):
    s = s.strip()
    return s if s.endswith((".", "!", "?", ":")) else s + "."


CREDITS = """<h2 id="sources-and-credits">Sources and credits</h2>
<p>The triggers, their values and their order come from the program's trigger library. The wording, the values and the
order of the classic triggers follow StarEdit and the community's trigger documentation. The game's behavior was checked
in StarCraft: Remastered. Tell us when a part of this page is not correct (Send feedback about this page).</p>
"""


# --- Classic triggers ------------------------------------------------------------------------------------------------

def classic_page(types, docs):
    out = ['<h1 id="classic-triggers">Classic triggers</h1>',
           '<p>This page tells what each condition and action of the Classic triggers page does, what each value is for, '
           'and how maps use it. These are the triggers of StarEdit: each map can have them, and each player in the game '
           'runs them.</p>',
           '<h2 id="how-triggers-run">How triggers run</h2>',
           '<ul>',
           '<li>A trigger belongs to one or more players. A trigger for a force or for All players runs once for each '
           'player in it. That player is the <strong>current player</strong>.</li>',
           '<li>The game checks the triggers about each 2 seconds (each 12 frames at the Fastest speed). It checks the '
           'triggers of Player 1 first, then Player 2, and so on.</li>',
           '<li>When all the conditions of a trigger are true, its actions run. A trigger runs only once, unless it has '
           'Preserve trigger.</li>',
           '<li>Wait holds up the other triggers of the same player until it is complete.</li>',
           '<li>In each value, <em>[name]</em> shows where the value goes in the trigger\'s sentence.</li>',
           '</ul>',
           '<h2 id="add-with-the-keyboard">Add with the keyboard</h2>',
           '<p>Press T to add a trigger, C to add a condition, or A to add an action. Type a part of its name and press Enter. Its first value opens: type or select a value, then press Enter to go to the next one. Enter with nothing typed keeps the value. Press Esc to stop. In the text box of a message, Enter makes a new line and Ctrl+Enter goes on.</p>',
           '<h2 id="edit-triggers-as-text">Edit triggers as text</h2>',
           '<p>Click the code button (&lt;/&gt;) at the top right, or Edit &gt; Triggers &gt; Edit triggers as text. The pane has all the triggers of the map as text, and you can edit it or replace all of it. Then click Apply (Ctrl+Enter).</p>',
           '<ul>',
           '<li>While you type, the line under the text tells what is wrong and in which line. A text with an error does not change the triggers.</li>',
           "<li>Apply sets the triggers in one undo step. Revert gives the text of the map's triggers again.</li>",
           '<li>Import file reads triggers from a text file, and Export file saves them to one.</li>',
           '<li>Select a trigger in the list to go to its text.</li>',
           '</ul>']
    for part, title, key in (("conditions", "Conditions", "conditions"), ("actions", "Actions", "actions")):
        out.append('<h2 id="%s">%s</h2>' % (part, title))
        defs = sorted(types[key], key=lambda d: d["type"])
        for d in defs:
            doc = docs[key].get(str(d["id"]))
            if doc is None:
                sys.exit("tools/trigger_help/classic_trigger_docs.json: no text for %s %d (%s)" % (key, d["id"], d["type"]))
            out.append('<h3 id="%s-%s">%s</h3>' % (part[:-1], anchor(d["type"]), esc(d["type"])))
            out.append("<p><em>%s</em></p>" % sentence_html(d["sentence"]))
            out.append("<p>%s</p>" % esc(doc["does"]))
            if d["params"]:
                out.append("<p><strong>Values</strong></p>")
                out.append("<ul>")
                for p in d["params"]:
                    text = doc["args"].get(p["name"])
                    if not text:
                        sys.exit("tools/trigger_help/classic_trigger_docs.json: %s %d has no text for the value %s" % (key, d["id"], p["name"]))
                    out.append("<li><strong>[%s]</strong> (%s): %s</li>" % (esc(p["name"]), esc(p["values"]), esc(text)))
                out.append("</ul>")
            if doc.get("uses"):
                out.append("<p><strong>Uses</strong></p>")
                out.append("<ul>")
                out.extend("<li>%s</li>" % esc(u) for u in doc["uses"])
                out.append("</ul>")
            if doc.get("example"):
                out.append("<p><strong>Example:</strong> %s</p>" % esc(doc["example"]))
            if doc.get("notes"):
                out.append("<p><strong>Watch out:</strong> %s</p>" % esc(doc["notes"]))
    out.append(CREDITS)
    return "\n".join(out) + "\n"


def anchor(text):
    """tools/help_build.py: anchor."""
    import re
    return "-".join(re.findall(r"[A-Za-z0-9]+", text)).lower()


# --- EUD triggers ----------------------------------------------------------------------------------------------------

KINDS = [("condition", "Conditions", "A condition is true or false. A trigger runs its actions when its conditions are true."),
         ("action", "Actions", "An action does something in the game: it creates units, changes values, shows text."),
         ("value", "Values", "A value block gives a number from the game. Put it in a number value of another block.")]


def effect_texts(b):
    """apps/editor/core/views_triggers_help.inc: blockEffectTexts."""
    e = set(b["effects"])
    names = [p["name"] for p in b["params"]]
    out = []
    if "local" in e:
        out.append("Only the player on this computer sees or hears it.")
    if "cp" in e:
        out.append("It acts for the player that you select. The current player has a value only in For each player." if "who" in names
                   else "It acts for the current player. Put it in For each player.")
    if "memory" in e:
        out.append("It reads or writes game memory at an address.")
    if "unitloop" in e:
        out.append("It goes through units, up to 1,700 each time it runs.")
    if "theunit" in e:
        out.append('Inside it, "the unit" is the unit that the loop handles now.')
    if "counter" in e:
        out.append("Inside it, counter is the round number (0 is the first), the number, or the index of the item.")
    if "curplayer" in e:
        out.append("Inside it, the current player is the player that the current run is for.")
    if "differs" in e:
        out.append("Its value is not the same on each computer. Use it only for what a player sees or hears.")
    return out


def default_text(p):
    d = p.get("default", "")
    if d == "" or p["type"].startswith("ValueOf:"):
        return ""
    for c in p.get("choices", []):
        if c["code"] == d:
            return c["label"]
    if p["type"] == "Location" and d == "64":
        return "Anywhere"
    if p["type"] in ("Number", "Count", "Seconds", "Milliseconds", "Percent", "Index", "Switch"):
        return d
    return ""


def value_kind(p):
    kind = p.get("label") or ("a value of the variable's type" if p["type"] == "ValueOf:type" else "a value of the property's type" if p["type"].startswith("ValueOf:") else p["type"])
    parts = [kind]
    if "min" in p and p["max"] >= p["min"]:
        parts.append("%d to %d" % (p["min"], p["max"]))
    d = default_text(p)
    if d:
        parts.append("default: " + d)
    return ", ".join(parts)


def eud_page(data, pdocs):
    blocks = data["blocks"]
    out = ['<h1 id="eud-triggers">EUD triggers</h1>',
           '<p>This page tells what each block of the Triggers workspace of an EUD project does, what each value is for, '
           'and gives an example. Press F1 with a block selected to see its help in the program.</p>',
           '<h2 id="how-to-read-this-page">How to read this page</h2>',
           '<ul>',
           '<li>The line in <em>italics</em> is the block as it reads in a trigger. <em>[name]</em> shows where each value '
           'goes.</li>',
           '<li>Each value has its kind (a player, a number, a location), its range and its default value.</li>',
           '<li>A block marked <strong>advanced</strong> changes game memory or needs care. Test the map in the game.</li>',
           '<li>The classic conditions and actions are blocks here too. Their pages are in '
           '<a href="classic-triggers.html">Classic triggers</a>.</li>',
           '<li>What each kind of variable is for: <a href="trigger-variables.html">Variables in triggers</a>.</li>',
           '</ul>',
           '<h2 id="own-blocks">Blocks of your own</h2>',
           '<p>In Definitions you can make your own actions, conditions and values. Right-click Definitions, or use the buttons on '
           'its page. They show in the lists with the other blocks, first, in My blocks.</p>',
           '<ul>',
           '<li>An action does what its actions do. Use it to write the same steps only once.</li>',
           '<li>A condition is true when its conditions are true. It goes into a trigger or an If. Return true or false gives '
           'the result immediately.</li>',
           '<li>A value is the number that <a href="#act-return">Return a value</a> gives. It goes wherever a number goes, for example '
           'in Change a variable.</li>',
           '<li>Add parameter gives the block a value that each use fills in: a number, a player, a unit type, a location, a unit, '
           'a switch, yes or no, a text, or an entry of a .dat file such as an upgrade or a weapon.</li>',
           '<li>A parameter can also be a field, for example field of weapons.dat. Each use then chooses the stat, such as damage or '
           'cooldown, and the block reads or changes that one.</li>',
           '<li>Default is the value that a new use of the block starts with. Each use then has its own value: a change '
           'of the default does not change the uses that are there.</li>',
           '<li>Uses says how many times the block\'s conditions and actions use the parameter. A parameter with 0 uses '
           'does nothing, and you can remove it.</li>',
           '<li>Drag the grip at the left of a parameter to move it. The triggers that use the block keep their values. '
           'When the block has a sentence of its own, the parameters follow the order of the sentence.</li>',
           '<li>Sentence says how the block reads in a trigger. Put each parameter where it belongs, for example Give {amount} '
           'minerals to {player}. With no sentence it reads as its name and then its values.</li>',
           '</ul>',
           '<p><strong>Example:</strong> an action Reward with the parameters player and amount: Change resources, add amount '
           'minerals for player. In a trigger it reads Reward: player Player 1, amount 50.</p>',
           '<h2 id="timers">Timers</h2>',
           '<p>A timer is a variable that counts by itself. Right-click Definitions, then New variable, and set Kind to timer. A map '
           'can have as many as you need.</p>',
           '<ul>',
           '<li><strong>Length</strong>: seconds (0.5 is possible) or frames. A frame is 42 ms at Fastest. A constant can be '
           'the length too.</li>',
           '<li><strong>When it ends</strong>: repeats starts the next round immediately, and the rounds do not drift. Stops runs the timer '
           'once.</li>',
           '<li><strong>Starts</strong>: at map start, or when a trigger starts it with <a href="#act-timerdo">Start, stop or pause a '
           'timer</a>.</li>',
           '<li><strong>One for</strong>: the whole game, or each player. With each player, all 8 players have their own time.</li>',
           '</ul>',
           '<p>The condition <a href="#cond-timer">Timer</a> with ends is true in the one trigger cycle in which the time is over. '
           'In a number, the name of a timer is its seconds left. In a text, {waveTimer} shows the seconds left and {waveTimer:m} '
           'shows minutes and seconds (1:05).</p>',
           '<p><strong>Example:</strong> a timer waveTimer of 30 seconds that repeats. A trigger in On every trigger cycle with the '
           'condition timer waveTimer ends creates the next wave of enemies.</p>',
           '<p><strong>Watch out:</strong> turn on EUD Turbo on the Project page for timers shorter than 31 frames (1.3 seconds) and '
           'for frames passed. A project with a timer does not save in older versions of StarDraft.</p>',
           '<h2 id="elements">Elements</h2>',
           '<p>The Elements tab has everything that your map shows over the game: texts, icons, menus with buttons, <a href="assets.html#pictures">pictures</a> and <a href="#effects">effects</a>. Define an element there one time. Then triggers show it, hide it, and say what a click does.</p>',
           '<ul>',
           '<li><strong>New element</strong>: a ready-made menu, question, shop, resources or title, or only a text or an icon. Add part adds more labels, icons, boxes and buttons to it. Drag a part in the preview to move it.</li>',
           '<li><strong>Add triggers</strong>: makes a trigger that shows the element at map start, and one for each button. Put your actions in them. Later, the button lists the triggers that use the element.</li>',
           '<li><strong>Buttons</strong>: a click or the hotkey makes the condition <a href="#cond-drawclick">Button clicked</a> true. <a href="#act-drawturn">Turn a button on or off</a> sets if players can click it.</li>',
           '<li><strong>Labels</strong>: a text can have values, which stay up to date. <a href="#act-drawsettext">Set the text of a label</a> changes the text.</li>',
           "<li><strong>Sprites</strong>: the bar at the top shows how many of the game's 2500 sprites the elements take. Units and shots use the others. Outlines and filled boxes take the most. A shadow takes fewer than a thin outline.</li>",
           '<li><strong>Share sprites</strong>: drag a menu on another one in the list. Then a player sees one of them at a time, and only the larger one counts. Use it for submenus.</li>',
           '</ul>',
           '<p><strong>On the map</strong>: in the <a href="map-objects.html#elements">Elements mode of the map</a>, you put elements directly on the map. They show there at map start, or when <a href="#act-drawshowhere">Show an element at its place</a> shows them.</p>',
           '<p>The actions <a href="#act-drawshow">Show an element on the screen</a>, <a href="#act-drawshowat">Show an element on the map</a> and <a href="#act-drawhide">Hide an element</a> use texts, icons and menus. Each player can see a different one.</p>',
           '<p><a href="#act-drawstay">Show an element permanently</a> puts an element on the map until the game ends, for example a grave where a hero died. It takes no sprites from the other elements.</p>',
           '<p><strong>Watch out:</strong> elements need EUD Turbo, on the Project page. The fog of war hides them.</p>',
           '<h2 id="effects">Effects</h2>',
           '<p>An effect is images of the game in layers, for example a red explosion under a rising flame. Open Elements, and '
           'click New element, then Effect. Start with one of the ready-made effects or with Add image. Pond, Wake, Rain, Snow and Shade are scenery for a map.</p>',
           '<ul>',
           '<li><strong>Layers</strong>: up to 8. The first one in the list is on top. Drag a layer to change the order.</li>',
           '<li><strong>Color</strong>: the original colors, see-through, a shadow, blue, white, or one flat color.</li>',
           '<li><strong>Frames</strong>: click a frame for a still picture, or drag over several to play them. A flat color can show only '
           'the frames 0 to 16.</li>',
           '<li><strong>Place</strong>: drag the layer in the preview. Drag its round handle to make it move while it shows.</li>',
           '<li><strong>Timeline</strong>: drag a bar to change when the layer starts, and its ends to change how long it shows.</li>',
           '<li><strong>Pattern</strong>: right-click a layer to repeat it in a ring, a cross, a fan, a spiral, a trail or an area. Drag the '
           'yellow handle in the preview to set its size and direction. Click or drag over the dots to set the number of copies. Drag the '
           'yellow handle in the timeline to start the copies one after the other. An area with a delay goes on without a break while the effect repeats, as in Rain and Snow.</li>',
           '<li><strong>Sound</strong>: right-click the preview or the timeline to add a sound. Drag it in the timeline to change when it plays.</li>',
           '<li><strong>Repeat</strong>: the effect plays until a trigger hides it.</li>',
           '</ul>',
           '<p>Make an effect as it looks upward. <a href="#act-effectface">Show an effect in a direction</a> turns it, for example the way '
           'that a hero looks. To see another direction in the preview, press the keys , and . (or right-click and select Preview direction).</p>',
           '<p>The actions <a href="#act-effectshow">Show an effect</a>, <a href="#act-effectmove">Move an effect</a> and '
           '<a href="#act-effecthide">Hide an effect</a> use it in the game: select it by its name. New effect in that list makes one.</p>',
           '<p><strong>Watch out:</strong> effects need EUD Turbo, on the Project page. Each frame of each layer, and of each copy in a pattern, takes one of the 2500 sprites '
           'that the game has, for the whole game. A project with an effect does not open in older '
           'versions of StarDraft.</p>']
    for kind, title, intro in KINDS:
        cats = [c["category"] for c in data["categories"] if c["kind"] == kind]
        mine = [b for b in blocks if b["kind"] == kind]
        if not mine:
            continue
        out.append('<h2 id="%ss">%s</h2>' % (kind, title))
        out.append("<p>%s</p>" % esc(intro))
        for cat in cats + sorted({b["category"] for b in mine} - set(cats)):
            in_cat = [b for b in mine if b["category"] == cat]
            if not in_cat:
                continue
            out.append("<p><strong>%s</strong>: %s.</p>" % (esc(cat), ", ".join(
                '<a href="#%s">%s</a>' % (block_anchor(b), esc(b["title"])) for b in in_cat)))
        for cat in cats + sorted({b["category"] for b in mine} - set(cats)):
            for b in [b for b in mine if b["category"] == cat]:
                out.extend(block_html(b, pdocs.get(b["id"], {})))
    out.append(CREDITS)
    return "\n".join(out) + "\n"


def block_anchor(b):
    return anchor(b["id"])


def block_html(b, pdoc):
    out = ['<h3 id="%s">%s</h3>' % (block_anchor(b), esc(b["title"]))]
    out.append("<p><em>%s</em></p>" % sentence_html(first_upper(b["sentence"])))
    if b["tier"] == "advanced":
        out.append("<p><strong>Advanced.</strong> %s</p>" % esc(b["docs"]))
    else:
        out.append("<p>%s</p>" % esc(b["docs"]))
    if b["params"]:
        out.append("<p><strong>Values</strong></p>")
        out.append("<ul>")
        for p in b["params"]:
            text = pdoc.get(p["name"])
            if not text:
                sys.exit("tools/trigger_help/trigger_param_docs_*.json: %s has no text for the value %s" % (b["id"], p["name"]))
            out.append("<li><strong>[%s]</strong> (%s): %s</li>" % (esc(p["name"]), esc(value_kind(p)), esc(text)))
        out.append("</ul>")
    if b["lists"]:
        out.append("<p><strong>It holds:</strong> %s.</p>" % esc(", ".join(
            l["title"] + (" (conditions)" if l["condition"] else " (actions)") for l in b["lists"])))
    effects = effect_texts(b)
    if effects:
        out.append("<p>%s</p>" % esc(" ".join(effects)))
    if b["example"]:
        out.append("<p><strong>Example:</strong> %s</p>" % esc(sentence_end(b["example"])))
    if b["pitfalls"]:
        out.append("<p><strong>Watch out:</strong> %s</p>" % esc(sentence_end(b["pitfalls"])))
    return out


# --- Main ------------------------------------------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default=os.path.join(ROOT, "build", "Release", "stardraft-cli.exe"))
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    classic = classic_page(cli(a.cli, "trigger-types"), load("classic_trigger_docs.json"))
    pdocs = {}
    for name in ("trigger_param_docs_conditions.json", "trigger_param_docs_actions.json"):
        pdocs.update(load(name))
    eud = eud_page(cli(a.cli, "trigger-blocks"), pdocs)
    changed = []
    for path, text in ((CLASSIC_PAGE, classic), (EUD_PAGE, eud)):
        old = open(path, "rb").read().decode("utf-8").replace("\r\n", "\n") if os.path.exists(path) else None  # (a checkout may have CRLF)
        if old != text:
            changed.append(os.path.relpath(path, ROOT))
            if not a.check:
                with open(path, "wb") as f:
                    f.write(text.encode("utf-8"))
    if a.check:
        print("not up to date: " + ", ".join(changed) if changed else "up to date")
        return 1 if changed else 0
    print("written: " + ", ".join(changed) if changed else "unchanged")
    return 0


if __name__ == "__main__":
    sys.exit(main())
