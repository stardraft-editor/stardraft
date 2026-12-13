"""EUD Editor 2 corpus: every action and condition of the trigger editor, imported and built with euddraft.

Usage: python -I tools/tests/ee2_corpus.py <build dir> <scratch dir> <a .scx map> [name ...]

It writes an .e2s whose beforeTriggerExec holds each action once and an if with each condition once, with a plain value
of each value kind. It imports the .e2s with stardraft-cli and builds the project (euddraft, as StarDraft runs it). When
euddraft stops at a line of TriggerEditor.eps, the case above that line is taken out and the rest is built again, until
the build passes. The result lists the cases that do not build and those that the import made a comment (reported).
With names (act:SetSwitch, con:Briefing, or a bare name), each of those cases is built on its own instead, and its
error is printed. Each run uses a new folder under the scratch dir.
"""
import json
import pathlib
import re
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import gen_ee2_triggers as gen  # noqa: E402  (its reader of EUD Editor 2's action and condition files)

SEP = "ஐ"  # (the separator of values in a saved element)

# A plain value for each value kind (as the .e2s keeps it: an index, a number, a name or a quoted text).
VALUES = {
    "Offset": "0x58A364", "Epd": "EPD(0x58A364)", "Bitmask": "0xFF", "UnitEPD": "u", "UnitPTR": "u", "Variable": "x",
    "Label": '"hi"', "Text": '"hi"', "ScenarioName": '"hi"', "CText": '"hi {P1_N}"', "RawString": "x = x;",
    "WAVName": '"sound\\Misc\\Buzz.wav"', "Script": '"TMCx"', "Where": "64", "Location": "64",
    "DestLocation": "64", "StartLocation": "64", "Line": "1", "BtnData": "0,0,0,0,0,0,0,0", "Comparison": "0",
    "Number": "1", "Count": "1", "Amount": "1", "Goal": "1", "Add": "1", "NewValue": "1", "Percent": "1", "Time": "1",
    "DValue": "1", "SValue": "1",
}


def value(kind, case, k, condition=False):
    if kind == "RawString" and condition:
        return "x == x"
    if kind == "Name":
        return "n%d_%d" % (case, k)
    return VALUES.get(kind, "0")


def element(kind_type, head, kids=(), disabled=False):
    out = ["Type:%d,%s,False,False" % (kind_type, "True" if disabled else "False")]
    for h in head:
        out += h.split("\n") if h else [""]
    out.append("ElementsCount:%d" % len(kids))
    for k in kids:
        out += k
    out.append("END")
    return out


def cases():
    src = ROOT / "third_party" / "eud-editor-2"
    out = []
    for file, kind in (("action.json", "act"), ("condition.json", "con")):
        base = gen.load_json(src / "Data" / "TriggerEditor" / file)
        names = {a["Name"] for a in base}
        later = [a for a in gen.load_json(src / "Data" / "TriggerEditor-0.18.1.7" / file) if a["Name"] not in names]
        for a in base + later:
            out.append((kind, a["Name"], a.get("ValuesDef") or ["None"]))
    return out


def tree(chosen):
    body = []
    for i, (kind, name, defs) in chosen:
        vals = "None" if defs == ["None"] else SEP.join(value(d, i, k, kind == "con") for k, d in enumerate(defs))
        body.append(element(8, ["act:RawCode", "// case %d %s %s" % (i, kind, name)]))
        if kind == "act":
            body.append(element(8, ["act:" + name, vals]))
        else:  # an if with the condition, then nothing
            cond = element(3, ["And"], [element(7, ["con:" + name, vals])])
            body.append(element(1, [], [cond, element(5, [], [element(8, ["act:RawCode", "x = x;"])])]))
    globals_ = [element(8, ["act:CreateVariable", SEP.join(["x", "0"])]), element(8, ["act:CreateVariable", SEP.join(["u", "0"])])]
    parts = [("&AddText&", element(23, [""])), ("&functions&", element(15, [])), ("&GlobalVar&", element(0, [], globals_)),
             ("&RawTriggers&", element(25, [])), ("&onPluginStart&", element(0, [])), ("&beforeTriggerExec&", element(0, [], body)),
             ("&afterTriggerExec&", element(0, []))]
    lines = []
    for key, e in parts:
        lines += [key] + e + [""]
    return lines


def e2s(map_path, lines):
    return "\r\n".join(["S_ProjectSET", "Version : 0.18.1.7", "InputMap : " + str(map_path), "OutputMap : out.scx", "E_ProjectSET",
                        "S_TriggerEditorSET"] + lines + ["E_TriggerEditorSET", "S_PluginSET", "eudTurbo : False", "E_PluginSET", ""])


def run(cli, args):
    r = subprocess.run([str(cli)] + args, capture_output=True, encoding="utf-8", errors="replace",
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    text = r.stdout
    return json.loads(text[text.index("{"):]) if "{" in text else {"error": text + r.stderr}


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    build, scratch, map_src = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    cli = build / "Release" / "stardraft-cli.exe"
    work = scratch / ("ee2-corpus-%d" % int(time.time() * 1000))
    work.mkdir(parents=True)
    shutil.copyfile(map_src, work / "map.scx")
    chosen = list(enumerate(cases()))
    if len(sys.argv) > 4:  # each named case on its own
        want = set(sys.argv[4:])
        for i, (kind, name, defs) in chosen:
            if name not in want and "%s:%s" % (kind, name) not in want:
                continue
            folder = work / ("case%d" % i)
            folder.mkdir()
            (folder / "corpus.e2s").write_bytes(e2s(work / "map.scx", tree([(i, (kind, name, defs))])).encode("utf-8"))
            imp = run(cli, ["import", str(folder / "corpus.e2s"), str(folder), "p"])
            res = run(cli, ["project-build", str(folder / "p" / "project.stardraft")])
            notes = [p for p in imp.get("notImported", []) if kind + "ion " + name in p or "condition " + name in p or "action " + name in p]
            if res.get("built"):
                print("%s %s: builds%s" % (kind, name, "; " + notes[0][:150] if notes else ""))
                continue
            se = res.get("script_error")
            why = se.get("message") if isinstance(se, dict) else next((e for e in res.get("errors", []) if e), "?")
            tail = [l for l in res.get("log", []) if l.strip() and not l.startswith(("  File", "    "))]
            print("%s %s: FAILS: %s | %s" % (kind, name, str(why).strip()[:200], " / ".join(tail[-3:])[:300]))
        return
    failing, commented = [], []
    for attempt in range(80):
        folder = work / ("try%d" % attempt)
        folder.mkdir()
        (folder / "corpus.e2s").write_bytes(e2s(work / "map.scx", tree(chosen)).encode("utf-8"))
        imp = run(cli, ["import", str(folder / "corpus.e2s"), str(folder), "p"])
        if attempt == 0:
            commented = [p for p in imp.get("notImported", []) + imp.get("problems", []) if "comment" in p]
        res = run(cli, ["project-build", str(folder / "p" / "project.stardraft")])
        if res.get("built"):
            break
        eps = (folder / "p" / "triggers" / "TriggerEditor.eps").read_text(encoding="utf-8", errors="replace").split("\n")
        line = None
        se = res.get("script_error")
        if isinstance(se, dict) and "TriggerEditor" in str(se.get("file", "")):
            line = se.get("line")
        else:  # a Python error: the last place in TriggerEditor.eps of its trace
            for l in res.get("log", []):
                m = re.search(r'TriggerEditor\.eps", line (\d+)', l)
                if m:
                    line = int(m.group(1))
        if not line:
            print("the build fails outside TriggerEditor.eps:", (res.get("errors") or [res.get("error")])[:2])
            break
        case = None
        for l in reversed(eps[:line]):
            m = re.search(r"// case (\d+) (\w+) (\S+)", l)
            if m:
                case = int(m.group(1))
                break
        if case is None:
            print("the build fails at line %d, above every case: %s" % (line, eps[line - 1].strip()[:160]))
            break
        why = (se.get("message") if isinstance(se, dict) else None) or next((e for e in res.get("errors", []) if e), "?")
        kind, name, _ = dict(chosen)[case]
        failing.append((kind, name, why.strip()[:160], eps[line - 1].strip()[:160]))
        chosen = [c for c in chosen if c[0] != case]
    total = len(cases())
    print("cases: %d; built: %d; do not build: %d" % (total, len(chosen), len(failing)))
    for kind, name, why, code in failing:
        print("  FAILS %s %s: %s\n        %s" % (kind, name, why, code))
    print("made a comment (reported): %d" % len(commented))
    for p in commented:
        print("  " + p[:200])
    print("folder:", work)


if __name__ == "__main__":
    main()
