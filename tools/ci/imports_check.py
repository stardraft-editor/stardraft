"""Checks that a Windows program starts on a computer with no Visual C++ Redistributable: none of the DLLs that it loads
(its import table and its delay-load table) is a part of the Visual C++ runtime. Needs only Python.

usage: python -I tools/ci/imports_check.py <program.exe>...
"""

import re
import struct
import sys

# The redistributable's DLLs, and the C runtime's (a part of Windows 10, but the static runtime has it too, so an import of
# it says that a library was compiled with /MD).
RUNTIME = re.compile(r"^(vcruntime|msvcp|msvcr|concrt|vccorlib|vcomp|mfc|ucrtbase|api-ms-win-crt-)", re.I)


def imports(data):
    """The names of the DLLs in the import table and the delay-load table."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    sections, opt_size = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    dirs = opt + (112 if struct.unpack_from("<H", data, opt)[0] == 0x20B else 96)  # (PE32+ or PE32: the data directories)
    sect = opt + opt_size

    def offset(rva):
        for i in range(sections):
            vsize, va, rawsize, raw = struct.unpack_from("<IIII", data, sect + i * 40 + 8)
            if va <= rva < va + max(vsize, rawsize):
                return raw + rva - va
        raise ValueError(f"no section has RVA {rva:#x}")

    names = []
    for index, size, field in ((1, 20, 12), (13, 32, 4)):  # (each table: its directory, an entry's size, the name's place in it)
        rva = struct.unpack_from("<I", data, dirs + index * 8)[0]
        if not rva:
            continue
        pos = offset(rva)
        while name := struct.unpack_from("<I", data, pos + field)[0]:
            at = offset(name)
            names.append(data[at:data.index(b"\0", at)].decode("ascii", "replace"))
            pos += size
    return names


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    bad = False
    for path in sys.argv[1:]:
        with open(path, "rb") as f:
            names = imports(f.read())
        print(f"{path} loads {', '.join(sorted(names, key=str.lower))}")
        if not names:
            print("no imports were found: the check cannot read this program")
            bad = True
        for name in names:
            if RUNTIME.match(name):
                print(f"{name} is a part of the Visual C++ runtime (CMAKE_MSVC_RUNTIME_LIBRARY in CMakeLists.txt)")
                bad = True
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
