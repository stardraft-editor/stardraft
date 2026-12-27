#!/usr/bin/env python3
"""Makes src/data/samase_defaults.inc: the fields that a whole set of Samase's extended .dat files has and the game's files do not.

The values are the defaults of Tatti 3 by Neive (https://github.com/neivv/tatti3), used with permission: GameData.cs (the
values of the extended fields), Resources/firegraft.fgp (the requirements), Resources/buttons.bin (the button sets) and
Resources/mapdata.dat. Run: python -I tools/gen_samase_defaults.py <a checkout of tatti3>
"""
import struct
import sys
from pathlib import Path

UNITS, UPGRADES, TECHS, ORDERS = 261, 62, 45, 189


def pack(width, values):
    return b"".join((v & ((1 << 8 * width) - 1)).to_bytes(width, "little") for v in values)


def bits(table, base=0):
    out = [base] * UNITS
    for unit, value in table:
        out[unit] |= value
    return out


def each(value, table=(), n=UNITS):
    out = [value] * n
    for i, v in table:
        out[i] = v
    return out


def lists(n, entries, place, length, columns):
    """A list for each entry: `entries` is (entry, value of column 1, ...), `columns` (field, width)."""
    offsets, lengths, data, at = [], [], [[] for _ in columns], 0
    for e in range(n):
        own = [x[1:] for x in entries if x[0] == e]
        offsets.append(at)
        lengths.append(len(own))
        at += len(own)
        for row in own:
            for k, v in enumerate(row):
                data[k].append(v)
    return [(place, 4, offsets), (length, 1, lengths)] + [(f, w, d) for (f, w), d in zip(columns, data)]


def requirements(fgp, tag, n, place, field, more=()):
    """The lists of a section of the .fgp file: for each entry its number, its codes and 0xFFFF, after one 0; 0xFFFF at the end."""
    pos, body = 0, None
    while pos < len(fgp):
        ident, size = fgp[pos:pos + 4], struct.unpack_from("<I", fgp, pos + 4)[0]
        if ident == tag:
            body = fgp[pos + 8:pos + 8 + size]
        pos += 8 + size
    found, pos = {}, 2
    for _ in range(struct.unpack_from("<H", body)[0]):
        entry, count = body[pos], body[pos + 1]
        codes = list(struct.unpack_from(f"<{count}H", body, pos + 2))
        if body[pos + 2 + 2 * count]:
            found[entry] = codes
        pos += 3 + 2 * count
    assert pos == len(body)
    for entry, codes in more:
        found[entry] = [c for c in found.get(entry, []) if c != 0xFFFF] + codes
    offsets, words = [0] * n, [0]
    for entry in sorted(found):
        codes = found[entry]
        words.append(entry)
        offsets[entry] = len(words)
        words += codes if codes and codes[-1] == 0xFFFF else codes + [0xFFFF]
    return [(place, 2, offsets), (field, 2, words + [0xFFFF])]


def button_sets(b):
    """The units' button sets and linked units, and buttons.dat."""
    sets, count = struct.unpack_from("<HH", b)
    pos = 4
    own = list(b[pos:pos + 250]) + [0] * (UNITS - 250)
    pos += 250
    linked = list(struct.unpack_from("<250H", b, pos)) + [0xFFFF] * (UNITS - 250)
    pos += 500
    starts = struct.unpack_from(f"<{sets}H", b, pos)
    pos += 2 * sets
    lengths = b[pos:pos + sets]
    pos += 2 * sets  # (then the number of each set in the game: not used)
    fields = [(0, 4, starts), (1, 1, lengths), (2, 1, b[pos:pos + count])]
    pos += count
    for f in range(3, 10):
        fields.append((f, 2, struct.unpack_from(f"<{count}H", b, pos)))
        pos += 2 * count
    assert pos == len(b), (pos, len(b))
    return [(0x44, 2, own), (0x45, 2, linked)], sets, fields


def unit_fields():
    ghosts, wraiths = (0x01, 0x10, 0x63, 0x64, 0x68, 0x33), (0x08, 0x15)
    gradual = {0x3B, 0x3E, 0x3F, 0x44, 0x4C, 0x67, 0xAD, 0xBB, 0xBC, 0xC2, 0xC5, 0xC9, 0xD8, 0xDC, 0xE2, 0xE3,
               *range(0x23, 0x3A), *range(0x59, 0x62), *range(0x82, 0x99), *range(0xB0, 0xB3)}
    flags = bits([(0x36, 1)] + [(u, 2) for u in (0x01, 0x10, 0x64, 0x63, 0x68)] + [(0x52, 8), (0x1C, 0x10), (0x1D, 0x10), (0x0F, 0x18), (0x0D, 0x18),
                 (0x2F, 0x20), (0x32, 0x20)] + [(u, 0x40) for u in (0x6A, 0x6F, 0x71, 0x72, 0x82, 0x83, 0x84, 0x85, 0x9A, 0xA0, 0xA7, 0x9B)] +
                 [(u, 4) for u in (0x6C, 0xA0, 0xA7)] + [(0x2A, 0x180), (0x23, 0x100), (0x24, 0x100)] +
                 [(u, 0x200) for u in (0x7C, 0x7D, 0x8F, 0x90, 0x92, 0x9C, 0xA2)] + [(0x28, 0x400)])
    ai = bits([(0x05, 0x2), (0x47, 0x4), (0x6D, 0x8), (0x7D, 0x691690), (0x7C, 0x481920), (0x83, 0x3C4040), (0x6A, 0x3C4000), (0x9A, 0x3C4000),
               (0x9C, 0x8C8000), (0x8F, 0x4A2600), (0x92, 0x2200), (0x90, 0x2000), (0xA2, 0x481800), (0x6F, 0x400), (0x71, 0x800), (0xA0, 0x800),
               (0x9B, 0x800)])
    guards = [(0x7C, 1, 0, 4), (0x7D, 5, 60, 0), (0x7D, 1, 60, 0)]
    return [
        (0x41, 1, [int(u in gradual) for u in range(UNITS)]), (0x42, 2, range(UNITS)), (0x43, 2, range(UNITS)),
        (0x46, 2, each(1024, [(0x30, 1536), (0x35, 1536), (0x36, 1536), (0x39, 4102), (0x4D, 1536), (0x50, 1366), (0x58, 1366), (0x67, 1536)])),
        (0x47, 4, flags), (0x48, 1, each(128, [(0x04, 32), (0x12, 32)])), (0x49, 2, each(0x40)), (0x4A, 2, each(0, [(0x28, 1800)])),
        (0x4B, 2, each(0, [(0x52, 0x23C), (0x1C, 0x23B), (0x1D, 0x23B)])), (0x4C, 4, each(200 * 256)), (0x4D, 1, each(50)),
        *lists(UNITS, guards, 0x4E, 0x4F, [(0x50, 2), (0x51, 4), (0x52, 2)]),
        (0x53, 2, each(0x2C, [(u, 0x09) for u in wraiths] + [(u, 0x0A) for u in ghosts])),
        (0x54, 2, each(0, [(u, -13) for u in wraiths] + [(u, -10) for u in ghosts])),
        (0x55, 4, ai),  # (and 1, burrow when idle, for each unit that can burrow: src/dat_extended.cpp)
    ]


def upgrade_fields():
    owners = [(0x10, 0x00), (0x14, 0x01), (0x15, 0x01), (0x11, 0x02), (0x16, 0x08), (0x13, 0x09), (0x17, 0x0C), (0x18, 0x2A), (0x19, 0x2A),
              (0x1A, 0x2A), (0x1B, 0x25), (0x1C, 0x25), (0x1D, 0x26), (0x1E, 0x26), (0x1F, 0x2D), (0x20, 0x2E), (0x21, 0x42), (0x22, 0x41),
              (0x23, 0x53), (0x24, 0x53), (0x25, 0x45), (0x26, 0x54), (0x27, 0x54), (0x28, 0x43), (0x29, 0x46), (0x2A, 0x46), (0x2B, 0x48),
              (0x2C, 0x47), (0x36, 0x03), (0x35, 0x27), (0x34, 0x27), (0x33, 0x22), (0x31, 0x3F), (0x2F, 0x3C)]
    speed = [(0x11, 0x02, 0, 512), (0x11, 0x13, 0, 512), (0x1A, 0x2A, 0, 3078), (0x1B, 0x25, 0, 512), (0x1C, 0x25, 1, 0), (0x1D, 0x26, 0, 512),
             (0x22, 0x41, 0, 512), (0x25, 0x45, 0, 512), (0x27, 0x54, 0, 512), (0x2A, 0x46, 0, 342), (0x35, 0x27, 0, 512)]
    reach = [(0x10, 0x00, 2, 0x20, 0x82, 1), (0x1E, 0x26, 2, 0x20, 0x82, 1), (0x21, 0x42, 2, 0x40, 0x82, 1), (0x21, 0x4E, 2, 0x40, 0x82, 0),
             (0x36, 0x03, 2, 0x60, 0x08, 1), (0x36, 0x04, 2, 0x60, 0x08, 1), (0x36, 0x11, 2, 0x60, 0x0A, 0), (0x36, 0x12, 2, 0x60, 0x0A, 0),
             # Sight: the value is 11 less the unit's sight (src/dat_extended.cpp).
             (0x14, 0x01, 3, 0, 0, 1), (0x19, 0x2A, 3, 0, 0, 1), (0x26, 0x54, 3, 0, 0, 1), (0x29, 0x46, 3, 0, 0, 1)]
    energy = [(0x13, 0x09), (0x15, 0x01), (0x16, 0x08), (0x17, 0x0C), (0x1F, 0x2D), (0x20, 0x2E), (0x28, 0x43), (0x2C, 0x47), (0x2F, 0x3C),
              (0x31, 0x3F), (0x33, 0x22)]
    # An effect: the upgrade, its type, the first and last level, the unit, the value, the second value.
    effects = ([(up, kind, 1, 255, unit, value, 0) for up, unit, kind, value in speed] +
               [(up, kind, level, 255, unit, value, weapon) for up, unit, kind, value, weapon, level in reach] +
               [(up, 4, 1, 255, unit, 50 * 256, 0) for up, unit in energy])
    return (lists(UPGRADES, owners, 0x11, 0x12, [(0x13, 2)]) +
            lists(UPGRADES, effects, 0x14, 0x15, [(0x16, 1), (0x17, 1), (0x18, 1), (0x19, 2), (0x1A, 4), (0x1B, 4)]))


def tech_fields():
    owners = [(0x06, 0x09), (0x07, 0x09), (0x02, 0x09), (0x01, 0x01), (0x0A, 0x01), (0x03, 0x02), (0x09, 0x08), (0x08, 0x0C), (0x0C, 0x2D),
              (0x12, 0x2D), (0x0D, 0x2D), (0x11, 0x2D), (0x0E, 0x2E), (0x0F, 0x2E), (0x10, 0x2E), (0x17, 0x43), (0x13, 0x43), (0x14, 0x43),
              (0x15, 0x47), (0x16, 0x47), (0x22, 0x22), (0x18, 0x22), (0x1E, 0x22), (0x19, 0x3C), (0x1C, 0x3D), (0x1B, 0x3F), (0x1D, 0x3F),
              (0x1F, 0x3F), (0x00, 0x00), (0x00, 0x20), (0x05, 0x05), (0x05, 0x1E), (0x0B, 0x25), (0x0B, 0x26), (0x0B, 0x29), (0x0B, 0x2E),
              (0x0B, 0x32), (0x20, 0x26), (0x20, 0x67)]
    return lists(TECHS, owners, 0x12, 0x13, [(0x14, 2)])


def defaults(tatti3):
    """(file, entries, [(field, bytes for a value, values)]): the fields that are not in the game's file."""
    res = Path(tatti3) / "Resources"
    fgp = (res / "firegraft.fgp").read_bytes()
    buttons, sets, set_fields = button_sets((res / "buttons.bin").read_bytes())
    maps = (res / "mapdata.dat").read_bytes()
    return [
        ("units", UNITS, requirements(fgp, b"UntR", UNITS, 0x2B, 0x40) + buttons + unit_fields()),
        ("upgrades", UPGRADES, requirements(fgp, b"UpgR", UPGRADES, 0x06, 0x10) + upgrade_fields()),
        ("techdata", TECHS, requirements(fgp, b"TecR", TECHS, 0x04, 0x10) + requirements(fgp, b"TecU", TECHS, 0x05, 0x11) + tech_fields()),
        ("orders", ORDERS, requirements(fgp, b"OrdR", ORDERS, 0x11, 0x20, [(0x24, [0xFF0C]), (0x66, [0xFF13])])),
        ("mapdata", len(maps) // 4, [(0, 4, struct.unpack(f"<{len(maps) // 4}I", maps))]),
        ("buttons", sets, set_fields),
    ]


def main():
    out = ["// Made by tools/gen_samase_defaults.py from Tatti 3 by Neive (https://github.com/neivv/tatti3), with permission.", ""]
    rows, blob = [], b""
    for name, entries, fields in defaults(sys.argv[1]):
        for field, width, values in fields:
            data = pack(width, values)
            rows.append(f'    {{"{name}", {entries}, 0x{field:02x}, {width}, {len(blob)}, {len(data)}}},')
            blob += data
    out += ["const SamaseDefault kSamaseDefaults[] = {", *rows, "};", "", f"const uint8_t kSamaseData[{len(blob)}] = {{"]
    for i in range(0, len(blob), 32):
        out.append("    " + " ".join(f"{b}," for b in blob[i:i + 32]))
    out += ["};", ""]
    target = Path(__file__).resolve().parent.parent / "src" / "data" / "samase_defaults.inc"
    target.write_bytes("\n".join(out).encode())
    print(f"{target.name}: {len(rows)} fields, {len(blob)} bytes")


if __name__ == "__main__":
    main()
