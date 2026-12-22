"""Checks that the .e3s files that tools/tests/ee3_corpus.py writes use only the classes, members and member types that
EUD Editor 3 declares. BinaryFormatter reads a member by name and type, so a name or type that EUD Editor 3 does not
declare would be refused by its load code (Load.vb: bf.Deserialize into SaveableData).

The declarations come from EUD Editor 3's own assembly, read by reflection (nothing in it runs). Make the list with
PowerShell (it writes one line per type and field, "TYPE <full name> ..." and "  F <name> : <type>"):

    $asm = [System.Reflection.Assembly]::ReflectionOnlyLoadFrom("<EUD Editor 3.exe>")
    $types = @(); try { $types = $asm.GetTypes() } catch [System.Reflection.ReflectionTypeLoadException] { $types = $_.Exception.Types | Where-Object { $_ -ne $null } }
    # then for each type whose full name starts with EUD_Editor_3: "TYPE " + FullName, and each field from
    # GetFields('Instance,Public,NonPublic,DeclaredOnly') as "  F " + Name + " : " + FieldType.FullName

Usage: python -I tools/tests/ee3_schema_check.py <dump.txt> <build dir>
The corpus cases are the ones in ee3_corpus.CASES. Exit 0 when every class, member and value fits.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(HERE, ".."))
import nrbf_write as W  # noqa: E402
import ee3_corpus  # noqa: E402

PRIM_TYPE = {W.Int64: "System.Int64", W.UInt32: "System.UInt32", W.Byte: "System.Byte", W.DateTime: "System.DateTime",
             bool: "System.Boolean", int: "System.Int32", float: "System.Double"}


def load_dump(path):
    types = {}
    cur = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if line.startswith("TYPE "):
                cur = line[5:].split(" serializable=")[0]
                types[cur] = {}
            elif line.startswith("  F ") and cur is not None:
                name, _, typ = line[4:].partition(" : ")
                types[cur][name] = typ.strip()
    return types


def check_value(v, decl, where, errors):
    """v must fit the declared type decl (a .NET type name)."""
    if v is None:
        return
    if isinstance(v, str):
        if decl != "System.String":
            errors.append("%s: a string where %s is declared" % (where, decl))
    elif isinstance(v, bool) or isinstance(v, (int, float)) and not isinstance(v, W.Enum):
        want = PRIM_TYPE[type(v)] if type(v) in PRIM_TYPE else PRIM_TYPE.get(bool if isinstance(v, bool) else int)
        if decl != want:
            errors.append("%s: %s where %s is declared" % (where, want, decl))
    elif isinstance(v, W.Ver):
        if decl != "System.Version":
            errors.append("%s: System.Version where %s is declared" % (where, decl))
    elif isinstance(v, W.Enum):
        if decl != v.type_name:
            errors.append("%s: enum %s where %s is declared" % (where, v.type_name, decl))
    elif isinstance(v, W.List):
        if not decl.startswith("System.Collections.Generic.List`1[["):
            errors.append("%s: a List where %s is declared" % (where, decl))
    elif isinstance(v, W.Arr):
        if not decl.endswith("[]"):
            errors.append("%s: an array where %s is declared" % (where, decl))


def check_tree(types, v, where, errors):
    if isinstance(v, W.Obj):
        if v.type_name not in types:
            errors.append("%s: class %s is not declared by EUD Editor 3" % (where, v.type_name))
            return
        decl = types[v.type_name]
        for name, mv in v.members:
            if name not in decl:
                errors.append("%s: member %s is not a field of %s" % (where, name, v.type_name))
                continue
            check_value(mv, decl[name], where + "." + name, errors)
            check_tree(types, mv, where + "." + name, errors)
    elif isinstance(v, W.Enum):
        if v.type_name not in types:
            errors.append("%s: enum %s is not declared by EUD Editor 3" % (where, v.type_name))
    elif isinstance(v, W.List):
        for i, x in enumerate(v.items):
            check_tree(types, x, "%s[%d]" % (where, i), errors)
    elif isinstance(v, W.Arr):
        for i, x in enumerate(v.items):
            check_tree(types, x, "%s[%d]" % (where, i), errors)


def main():
    types = load_dump(sys.argv[1])
    failed = 0
    for case in ee3_corpus.CASES:
        name, root, _ = case()
        errors = []
        check_tree(types, root, name, errors)
        for e in errors[:20]:
            print("  " + e)
        if errors:
            failed += 1
            print("%s: %d problem(s)" % (name, len(errors)))
        else:
            print("%s: every class, field and value is declared by EUD Editor 3" % name)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
