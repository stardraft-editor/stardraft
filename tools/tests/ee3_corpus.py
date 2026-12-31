"""EUD Editor 3 corpus: writes .e3s projects that stress the importer, and checks each one.

For every case:
1. the project is written with tools/nrbf_write.py (BinaryFormatter, the .e3s format);
2. nrbf_roundtrip_test (src/nrbf.cpp) reads the file back, and every leaf value must equal the value written;
3. stardraft-cli import brings it in, and the counts it reports must match what the project holds.

Usage: python -I tools/tests/ee3_corpus.py <build dir with nrbf_roundtrip_test.exe and stardraft-cli.exe> <scratch dir> <a .scx map>
Exit 0: every case passed. Each case prints one line; a failure prints what differs.
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, ".."))
import nrbf_write as W  # noqa: E402

SAVE_NAME = "EUD_Editor_3.SaveableData"
DAT_FILES = ["units", "weapons", "flingy", "sprites", "images", "upgrades", "techdata", "orders", "portdata", "sfxdata"]


# ---- the project tree (EE3's classes, with the members the importer reads; names as EE3 writes them) ----

def ver(major, minor, build, revision):
    return W.Ver(major, minor, build, revision)


def dat_file(name_index, params):
    """SCDatFiles+CDatFile: FIleName, Paramaters (CParamater: ParamaterName, VarStart, Values (Value))."""
    return W.Obj("EUD_Editor_3.SCDatFiles+CDatFile", [
        ("CodeGroup", W.Arr("string", [])),
        ("FIleName", DAT_FILES[name_index]),
        ("Paramaters", W.List("EUD_Editor_3.SCDatFiles+CDatFile+CParamater", [
            W.Obj("EUD_Editor_3.SCDatFiles+CDatFile+CParamater", [
                ("FIleName", DAT_FILES[name_index]),
                ("ParamaterName", pname),
                ("Size", W.Byte(4)),
                ("VarStart", W.UInt32(start)),
                ("VarEnd", W.UInt32(start + len(vals))),
                ("VarArray", W.UInt32(0)),
                ("VarIndex", W.UInt32(0)),
                ("ValueType", W.Enum("EUD_Editor_3.SCDatFiles+DatFiles", name_index)),
                ("InitVar", -1),
                ("Enabled", True),
                ("Values", W.List("EUD_Editor_3.SCDatFiles+CDatFile+CParamater+Value", [
                    W.Obj("EUD_Editor_3.SCDatFiles+CDatFile+CParamater+Value",
                          [("_Data", W.Int64(d)), ("_Enabled", True), ("_IsDefault", d == 0)])
                    for d in vals])),
            ]) for pname, start, vals in params
        ])),
    ])


def dat_section(edits):
    """edits: {dat index: [(param name, VarStart, [values])]}; every table is present (EE3 always writes 10)."""
    files = [dat_file(i, edits.get(i, [])) for i in range(10)]
    return W.Obj("EUD_Editor_3.SCDatFiles", [
        ("Datfile", W.List("EUD_Editor_3.SCDatFiles+CDatFile", files)),
    ])


def script_file(name, file_type, text, folder=False, files=(), folders=()):
    scripter = None
    if not folder:
        scripter = W.Obj("EUD_Editor_3.RawTextScriptEditor", [
            ("foldedData", W.List("System.Int32", [])),
            ("_String", text),
            ("LastBuildText", None),
            ("_ConnectFile", None),
            ("_ConnectRelativeFile", None),
        ])
    return W.Obj("EUD_Editor_3.TEFile", [
        ("ParentPage", None),
        ("_IsExpaned", True),
        ("CreateDate", W.DateTime(0)),
        ("pLastDate", W.DateTime(0)),
        ("_Scripter", scripter),
        ("IsTopFile", False),
        ("_Folders", W.List("EUD_Editor_3.TEFile", list(folders))),
        ("ParentFolder", None),
        ("_Files", W.List("EUD_Editor_3.TEFile", list(files))),
        ("_FileType", W.Enum("EUD_Editor_3.TEFile+EFileType", file_type)),
        ("_FileName", name),
    ])


def project(map_open, map_save, dat_edits, strings, scripts_root, bgm=(), eds=()):
    tree = W.Obj("EUD_Editor_3.TriggerEditorData", [
        ("UseMSQC", False),
        ("UseChatEvent", False),
        ("MouseLocation", None),
        ("_BGMData", W.Obj("EUD_Editor_3.BGMData", [
            ("BGMList", W.List("EUD_Editor_3.BGMData+BGMFile", [
                W.Obj("EUD_Editor_3.BGMData+BGMFile", [("_BGMName", n), ("_BGMPath", p), ("_BGMRelativePath", p)])
                for n, p in bgm])),
            ("_SCABGMList", W.List("EUD_Editor_3.BGMData+BGMFile", [])),
        ])),
        ("_DotDatas", W.List("EUD_Editor_3.DotData", [])),
        ("_SCAImageDatas", W.List("EUD_Editor_3.SCAScriptImageData", [])),
        ("_MainFile", scripts_root[1]),
        ("ProjectFile", scripts_root[0]),
    ])
    edsblock = W.Obj("EUD_Editor_3.BuildData+EdsBlock", [
        ("pBlocks", W.List("EUD_Editor_3.BuildData+EdsBlock+EdsBlockItem", [
            W.Obj("EUD_Editor_3.BuildData+EdsBlock+EdsBlockItem", [("BType", W.Enum("EUD_Editor_3.BuildData+EdsBlockType", t)), ("pTexts", s)])
            for t, s in eds])),
    ])
    return W.Obj(SAVE_NAME, [
        ("mOpenMapName", map_open),
        ("mSaveMapName", map_save),
        ("mRelativeOpenMapName", "map.scx"),
        ("mRelativeSaveMapName", "out.scx"),
        ("mTempFileLoc", "0"),
        ("mUseCustomTbl", True),
        ("mAutoBuild", False),
        ("mViewLog", False),
        ("mLastVersion", ver(0, 19, 6, 0)),
        ("Dat", dat_section(dat_edits)),
        ("ExtraDat", W.Obj("EUD_Editor_3.ExtraDatFiles", [("_Stat_txt", W.Arr("string", strings))])),
        ("TEData", tree),
        ("EdsBlocks", edsblock),
    ])


# ---- expected leaves: the same lines nrbf_roundtrip_test prints ----

def _esc(s):
    return s.replace("\\", "\\\\").replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t")


def expected_leaves(root):
    out = []

    def leaf(v, path):
        if v is None:
            out.append(f"{path}\tnull\t")
        elif isinstance(v, bool):
            out.append(f"{path}\tbool\t{1 if v else 0}")
        elif isinstance(v, W.Int64):
            out.append(f"{path}\tint\t{int(v)}")
        elif isinstance(v, W.UInt32) or isinstance(v, W.Byte):
            out.append(f"{path}\tuint\t{int(v)}")
        elif isinstance(v, int):
            out.append(f"{path}\tint\t{v}")
        elif isinstance(v, float):
            out.append(f"{path}\treal\t{v:.17g}")
        elif isinstance(v, str):
            out.append(f"{path}\tstr\t{_esc(v)}")
        elif isinstance(v, W.Ver):
            for n, p in zip(["_Major", "_Minor", "_Build", "_Revision"], v.parts):
                out.append(f"{path}.{n}\tint\t{p}")
        elif isinstance(v, W.Enum):
            out.append(f"{path}.value__\tint\t{v.value}")
        elif isinstance(v, W.List):
            out.append(f"{path}.count\tint\t{len(v.items)}")
            for i, x in enumerate(v.items):
                leaf(x, f"{path}[{i}]")
        elif isinstance(v, W.Arr):
            if v.kind == "byte":
                out.append(f"{path}\tbytes\t{len(v.items)}")
            else:
                out.append(f"{path}.count\tint\t{len(v.items)}")
                for i, x in enumerate(v.items):
                    leaf(x, f"{path}[{i}]")
        elif isinstance(v, W.Obj):
            for n, x in v.members:
                leaf(x, f"{path}.{n}")
        else:
            raise ValueError(repr(v))

    leaf(root, "root")
    return out


def read_leaves(build, file):
    r = subprocess.run([os.path.join(build, "nrbf_roundtrip_test.exe"), file], capture_output=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        raise RuntimeError("nrbf_roundtrip_test: " + r.stderr.strip())
    return [line.rstrip("\r") for line in r.stdout.split("\n") if line.rstrip("\r") != ""]


def import_report(build, file, folder, name):
    r = subprocess.run([os.path.join(build, "stardraft-cli.exe"), "import", file, folder, name], capture_output=True, encoding="utf-8", errors="replace")
    return json.loads(r.stdout[r.stdout.index("{"):])


# ---- cases ----

def case_basic():
    dat = {
        0: [("Hit Points", 10, [1, -1, 255, 65535]), ("Shield Enable", 40, [0, 1])],
        1: [("Target Flags", 3, [12345])],
        9: [("Priority", 0, [-39])],
    }
    strings = ["한글 이름 <10>줄바꿈", "", "Cafe \u00e9 \u00df", "A" * 300]
    root = project(
        "C:\\Maps\\한글 맵.scx", "C:\\Maps\\out.scx", dat, strings,
        scripts_root=(script_file("TriggerEditor", 0, None, folder=True, files=[
            script_file("main", 1, "function a() {\r\n    return 1;\r\n}\r\n"),
        ]), script_file("main", 1, "")),
    )
    expect = {"units": 5, "weapons": 1, "portdata": 0, "sfxdata": 1, "text": len(strings)}  # (the 0 of Cost is EE3's default)
    return "basic", root, expect


def case_scripts():
    """Nested folders, Korean and duplicate file names, Python and Lua files, BGM entries, EDS text blocks."""
    dat = {0: [("Hit Points", 0, [5, 6, 7])], 6: [("Race", 2, [1])]}
    inner = script_file("함수 모음", 1, "function b() {\r\n}\r\n")
    dup = script_file("main", 1, "// second main\r\n")
    py = script_file("helper", 2, "print('hi')\r\n")
    lua = script_file("macro", 7, "function Foo()\r\nend\r\n")
    sub = script_file("sub", 0, None, folder=True, files=[inner])
    root_folder = script_file("TriggerEditor", 0, None, folder=True, files=[dup, py, lua], folders=[sub])
    root = project(
        "{MAP}", "{MAP}", dat, ["Korean \u4e2d\u6587", "tab\there"],
        scripts_root=(root_folder, dup),
        bgm=[("music1", "C:\\BGM\\music1.ogg"), ("한국어 음악", "C:\\BGM\\ko.ogg")],
        eds=[(0, "// user plugin text\r\n"), (6, "print(1)\r\n")],
    )
    expect = {"units": 3, "techdata": 1, "text": 2}
    return "scripts", root, expect


CASES = [case_basic, case_scripts]
MAP_SOURCE = ""  # set by main: a map that the importer can open (any .scx)


def check_case(build, scratch, name, root, expect):
    # The importer needs the map: the case gets its own copy, and the project names that copy.
    folder = os.path.join(scratch, name)
    os.makedirs(folder, exist_ok=True)
    mapfile = os.path.join(folder, "map.scx")
    with open(MAP_SOURCE, "rb") as src, open(mapfile, "wb") as dst:
        dst.write(src.read())
    for i, (k, v) in enumerate(root.members):
        if k in ("mOpenMapName", "mSaveMapName") and v:
            root.members[i] = (k, mapfile if k == "mOpenMapName" else mapfile)
    path = os.path.join(scratch, name + ".e3s")
    with open(path, "wb") as f:
        f.write(W.dumps(root))
    want = expected_leaves(root)
    got = read_leaves(build, path)
    if got != want:
        for i, (a, b) in enumerate(zip(want, got)):
            if a != b:
                print("%s: leaf %d differs\n  wrote: %s\n  read:  %s" % (name, i, a, b))
                break
        else:
            print("%s: %d leaves written, %d read" % (name, len(want), len(got)))
        return False
    rep = import_report(build, path, os.path.join(scratch, name + "-out"), name)
    imported = rep.get("imported", [])
    ok = True
    for dname, n in [(k, v) for k, v in expect.items() if k != "text"]:
        hit = [x for x in imported if x.endswith(" of %s.dat" % dname)]
        got = int(hit[0].split(" ")[0]) if hit else 0
        if got != n:
            print("%s: %s.dat wrote %d, imported %d (%s)" % (name, dname, n, got, hit or "nothing"))
            ok = False
    if expect.get("text") and not any(x.startswith("%d texts of stat_txt" % expect["text"]) for x in imported):
        print("%s: stat_txt wrote %d, imported %s" % (name, expect["text"], [x for x in imported if "stat_txt" in x]))
        ok = False
    # The project builds with euddraft, as StarDraft runs it.
    project_file = os.path.join(scratch, name + "-out", name, "project.stardraft")
    r = subprocess.run([os.path.join(build, "stardraft-cli.exe"), "project-build", project_file], capture_output=True, encoding="utf-8",
                       errors="replace", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    res = json.loads(r.stdout[r.stdout.index("{"):]) if "{" in r.stdout else {}
    if not res.get("built"):
        print("%s: the build fails: %s %s" % (name, (res.get("errors") or [r.stdout[-300:]])[:2], res.get("script_error")))
        ok = False
    if ok:
        print("%s: ok (%d leaves, %d imported items, %d problems, built)" % (name, len(want), len(imported), len(rep.get("notImported", []))))
    return ok


def main():
    global MAP_SOURCE
    build, scratch, MAP_SOURCE = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(scratch, exist_ok=True)
    failed = 0
    for case in CASES:
        name, root, expect = case()
        if not check_case(build, scratch, name, root, expect):
            failed += 1
    print("PASSED" if not failed else "FAILED (%d)" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
