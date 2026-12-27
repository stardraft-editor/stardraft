#!/usr/bin/env python3
"""Makes the help of the AI scripts workspace's blocks: website/help/ai-script-blocks.html (a page with every block) and
src/data/ai_block_docs.inc (the same texts for the program: the panel under the blocks, stardraft::aiscript::blockDoc).

usage: python -I tools/ai_help_pages.py [--cli <stardraft-cli.exe>] [--check]   (in the repository folder)
  --cli    the command line program that gives the blocks (default: build/Release/stardraft-cli.exe)
  --check  only tell: exit code 1 when a file is not the one these sources make (nothing is written)

The sources:
  - the blocks and their values, from the program: `stardraft-cli ai-blocks` (src/ai_script.cpp's commands and
    src/ai_blocks.cpp's blocks that hold blocks);
  - the texts: tools/ai_help/ai_block_docs.json, {"commands": {name: doc}, "blocks": {key: doc}}, where a doc is
    {"does": text, "values": {value name: text}, "waits": text, "watch": text}.
Change those files, then run this again: do not edit the page or the .inc by hand. Only the standard library."""
import argparse
import html
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "tools", "ai_help", "ai_block_docs.json")
PAGE = os.path.join(ROOT, "website", "help", "ai-script-blocks.html")
INC = os.path.join(ROOT, "src", "data", "ai_block_docs.inc")

# The command table's groups, in the page's order (src/ai_script.cpp), with a line about each.
GROUPS = [
    ("Flow", "Waits, jumps and threads: the order in which the script runs its lines."),
    ("Town", "Start and run the town: the base that the script manages."),
    ("Build and research", "What the town builds, trains and researches."),
    ("Attack", "The attack group: its units, when it gathers and when it attacks."),
    ("Defense", "The units that defend the town and what they defend against."),
    ("At the location", "Commands that use the location of Run AI script at location."),
    ("Other", "Other commands."),
    ("aise: values and banks", "Only in a mod of StarCraft: Remastered with the aise plugin (by Neive): compare and change values."),
    ("aise: units", "Only with the aise plugin: orders and groups of units."),
    ("aise: towns", "Only with the aise plugin: what a town builds and where."),
    ("aise: flow and game", "Only with the aise plugin: scripts, texts and settings."),
]


def esc(t):
    return html.escape(t, quote=False)


def anchor(t):
    return re.sub(r"[^a-z0-9]+", "-", t.lower()).strip("-")


def sentence_html(sentence):
    return esc(sentence).replace("{", "<em>[").replace("}", "]</em>")


def doc_html(out, doc, values):
    if doc.get("does"):
        out.append("<p>%s</p>" % esc(doc["does"]))
    vtexts = doc.get("values", {})
    rows = [(v["name"], v["kind"], vtexts.get(v["name"], "")) for v in values]
    if rows:
        out.append("<ul>")
        for name, kind, text in rows:
            out.append("<li><strong>%s</strong> (%s)%s</li>" % (esc(name), esc(kind), (": " + esc(text)) if text else ""))
        out.append("</ul>")
    if doc.get("waits"):
        out.append("<p><strong>Waits</strong>: %s</p>" % esc(doc["waits"]))
    if doc.get("watch"):
        out.append("<p><strong>Watch out</strong>: %s</p>" % esc(doc["watch"]))


def make_page(blocks, docs):
    out = ['<h1 id="ai-script-blocks">AI script blocks</h1>',
           '<p>This page tells what each block of the <a href="ai-scripts.html">AI Scripts workspace</a> does, what each value is for, '
           'and whether the script waits at the block. Select a block in the workspace to see the same text under the blocks.</p>',
           '<h2 id="how-to-read-this-page">How to read this page</h2>',
           '<ul>',
           '<li>The line in <em>italics</em> is the block as it reads in a script. <em>[name]</em> shows where each value goes.</li>',
           '<li><strong>Waits</strong> tells whether the script stops at the block. Most blocks only give the computer an order: the script goes on at once, and the town does the work later.</li>',
           '<li>A count is a total of the town (the units it has included), not a number of new units.</li>',
           '<li>Times show in seconds at Fastest speed. The game keeps them in frames: 1 second is about 23.81 frames.</li>',
           '</ul>']
    kdocs, cdocs = docs.get("blocks", {}), docs.get("commands", {})
    out.append('<h2 id="blocks-that-hold-blocks">Blocks that hold blocks</h2>')
    out.append("<p>These blocks hold other blocks, or stand for a usual group of the game's commands.</p>")
    for k in blocks["blocks"]:
        out.append('<h3 id="block-%s">%s</h3>' % (anchor(k["key"]), esc(k["title"])))
        out.append("<p><em>%s</em></p>" % sentence_html(k["sentence"]))
        doc = kdocs.get(k["key"]) or {"does": k["help"]}
        doc_html(out, doc, k["values"])
    by_group = {}
    for c in blocks["commands"]:
        by_group.setdefault(c["group"], []).append(c)
    conds = [c for c in blocks["commands"] if c["condition"] and not c["group"].startswith("aise")]
    if conds:
        out.append('<h2 id="conditions">Conditions of If</h2>')
        out.append("<p>An If block checks one of these. Each is also a command of its own (a jump), in its group below.</p>")
        out.append("<ul>")
        for c in conds:
            out.append('<li><a href="#%s"><em>If %s</em></a></li>' % (anchor(c["name"]), sentence_html(c["condition"])))
        out.append("</ul>")
    groups = [g for g, _ in GROUPS] + sorted(set(by_group) - {g for g, _ in GROUPS})
    lines = dict(GROUPS)
    for g in groups:
        if g not in by_group:
            continue
        hidden = g.startswith("aise")  # (mods of StarCraft: Remastered: not in the public builds yet, docs/spec/shell.md SHL-150)
        if hidden:
            out.append("<!-- Not in the public builds yet (docs/spec/shell.md SHL-150):")
        out.append('<h2 id="group-%s">%s</h2>' % (anchor(g), esc(g)))
        if lines.get(g):
            out.append("<p>%s</p>" % esc(lines[g]))
        for c in by_group[g]:
            out.append('<h3 id="%s">%s</h3>' % (anchor(c["name"]), esc(c["name"])))
            out.append("<p><em>%s</em></p>" % sentence_html(c["sentence"]))
            doc = dict(cdocs.get(c["name"]) or {"does": c["help"]})
            if c["location"] and "location" not in (doc.get("watch", "") + doc.get("does", "")).lower():
                doc["watch"] = (doc.get("watch", "") + " Needs Run AI script at location.").strip()
            doc_html(out, doc, [v for v in c["values"] if v["kind"] != "block"] + [v for v in c["values"] if v["kind"] == "block"])
        if hidden:
            out.append("-->")
    out.append('<h2 id="sources-and-credits">Sources and credits</h2>')
    out.append("<p>The StarDraft 2 developers wrote this page from the game's own scripts (aiscript.bin and bwscript.bin), "
               "OpenBW's game code (what each command does and whether it waits), PyMS (PyAI), and the community's AI command "
               "reference (by Nekron, Neiv and Heinermann).</p>")
    return "\n".join(out) + "\n"


def c_str(t):
    return '"' + t.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def make_inc(blocks, docs):
    out = ["// Generated by tools/ai_help_pages.py from tools/ai_help/ai_block_docs.json (do not edit by hand).",
           "// key, what it does, its values (\"name: text\" lines), whether the script waits, what to watch out for"]
    names = {c["name"]: c for c in blocks["commands"]}
    kinds = {k["key"]: k for k in blocks["blocks"]}
    for group, table in (("blocks", kinds), ("commands", names)):
        for key, doc in sorted(docs.get(group, {}).items()):
            if key not in table:
                continue
            vals = "\n".join("%s: %s" % (n, t) for n, t in doc.get("values", {}).items() if t)
            out.append("{%s, %s, %s, %s, %s}," % (c_str(key), c_str(doc.get("does", "")), c_str(vals), c_str(doc.get("waits", "")), c_str(doc.get("watch", ""))))
    return "\n".join(out) + "\n"


def brackets(docs):
    """A doc text's {name} (a value of another block) as [name], as the page shows values."""
    def fix(v):
        if isinstance(v, str):
            return re.sub(r"\{(\w+)\}", r"[\1]", v)
        if isinstance(v, dict):
            return {k: fix(x) for k, x in v.items()}
        return v
    return fix(docs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default=os.path.join(ROOT, "build", "Release", "stardraft-cli.exe"))
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    blocks = json.loads(subprocess.run([a.cli, "ai-blocks"], capture_output=True, text=True, encoding="utf-8", check=True).stdout)
    docs = brackets(json.load(open(DOCS, encoding="utf-8"))) if os.path.exists(DOCS) else {}
    missing = [c["name"] for c in blocks["commands"] if c["name"] not in docs.get("commands", {}) and not c.get("plugin")]
    missing += [k["key"] for k in blocks["blocks"] if k["key"] not in docs.get("blocks", {})]
    if missing:
        print("no help text for %d blocks: %s" % (len(missing), ", ".join(missing)))
    bad = 0
    for path, text in ((PAGE, make_page(blocks, docs)), (INC, make_inc(blocks, docs))):
        old = open(path, encoding="utf-8").read().replace("\r\n", "\n") if os.path.exists(path) else None
        if old == text:
            continue
        if a.check:
            print("not up to date:", os.path.relpath(path, ROOT))
            bad = 1
        else:
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
            print("wrote", os.path.relpath(path, ROOT))
    return bad


if __name__ == "__main__":
    sys.exit(main())
