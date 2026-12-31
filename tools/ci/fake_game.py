#!/usr/bin/env python3
"""Makes a folder that StarDraft reads as a StarCraft 1.16.1 folder, with made-up files (no content of the game).

usage: python3 -I tools/ci/fake_game.py <folder>

CI has no StarCraft, and the editor opens a map only with game data. The files here have the right formats and sizes and
nothing of the game in them: each tile is one flat color, and each value of the .dat files is 0. They are enough to
open, edit, save and build a map (tools/ci/open_save_build.py). They are not enough to look at one.
"""

import os
import struct
import sys

# The size of each .dat file of the 1.16.1 format, in bytes.
DAT_SIZES = {"units": 19876, "weapons": 5460, "flingy": 3135, "sprites": 3229, "images": 37962, "upgrades": 1281,
             "techdata": 836, "orders": 4158, "sfxdata": 10296, "portdata": 1320}
# The number of strings of each .tbl file.
TBL_COUNTS = {"stat_txt": 1548, "images": 1000, "sfxdata": 1144, "portdata": 220}
# Each tileset, and how many terrain types it has (the isometric terrain needs a tile group of each type).
TILESETS = {"badlands": 35, "platform": 21, "install": 15, "ashworld": 17, "jungle": 35, "desert": 35, "ice": 35,
            "twilight": 35}


def _crypt_table():
    table, seed = [0] * 0x500, 0x00100001
    for i in range(0x100):
        for k in range(5):
            seed = (seed * 125 + 3) % 0x2AAAAB
            high = (seed & 0xFFFF) << 16
            seed = (seed * 125 + 3) % 0x2AAAAB
            table[i + k * 0x100] = high | (seed & 0xFFFF)
    return table


CRYPT = _crypt_table()


def mpq_hash(name, kind):
    a, b = 0x7FED7FED, 0xEEEEEEEE
    for c in name.upper().encode("ascii"):
        a = CRYPT[(kind << 8) + c] ^ ((a + b) & 0xFFFFFFFF)
        b = (c + a + b + (b << 5) + 3) & 0xFFFFFFFF
    return a


def encrypt(data, key):
    out, seed = [], 0xEEEEEEEE
    for (v,) in struct.iter_unpack("<I", data):
        seed = (seed + CRYPT[0x400 + (key & 0xFF)]) & 0xFFFFFFFF
        out.append(v ^ ((key + seed) & 0xFFFFFFFF))
        key = (((~key << 21) + 0x11111111) & 0xFFFFFFFF) | (key >> 11)
        seed = (v + seed + (seed << 5) + 3) & 0xFFFFFFFF
    return struct.pack("<%dI" % len(out), *out)


def write_mpq(path, files):
    """An MPQ (format 1) with the files as they are: not compressed, not encrypted."""
    slots = 16
    while slots < 2 * len(files) + 2:
        slots *= 2
    hashes, blocks, body = [(0xFFFFFFFF,) * 4] * slots, [], b""
    for name, data in files.items():
        at = mpq_hash(name, 0) % slots
        while hashes[at][3] != 0xFFFFFFFF:
            at = (at + 1) % slots
        hashes[at] = (mpq_hash(name, 1), mpq_hash(name, 2), 0, len(blocks))  # (language and platform 0: neutral)
        blocks.append((32 + len(body), len(data), len(data), 0x81000000))  # (the file exists, in one piece)
        body += data
    table = encrypt(b"".join(struct.pack("<4I", *h) for h in hashes), mpq_hash("(hash table)", 3))
    index = encrypt(b"".join(struct.pack("<4I", *b) for b in blocks), mpq_hash("(block table)", 3))
    head = struct.pack("<4sIIHHIIII", b"MPQ\x1a", 32, 32 + len(body) + len(table) + len(index), 0, 3, 32 + len(body),
                       32 + len(body) + len(table), slots, len(blocks))
    with open(path, "wb") as f:
        f.write(head + body + table + index)


def tbl(count, text):
    """A string table: the count, the offset of each string, the strings."""
    strings = [text(i).encode("ascii") + b"\0" for i in range(count)]
    at, offsets = 2 + 2 * count, []
    for s in strings:
        offsets.append(at)
        at += len(s)
    return struct.pack("<H%dH" % count, count, *offsets) + b"".join(strings)


def grp():
    """A sprite of one frame of 1 x 1 pixel."""
    head = struct.pack("<3H", 1, 1, 1) + struct.pack("<4BI", 0, 0, 1, 1, 14)
    return head + struct.pack("<H", 2) + bytes([0x01, 0x07])  # (one row: a run of one pixel with the color 7)


# The links of the tile groups that a terrain type needs for the sides of its isometric diamonds: left, top, right, bottom.
# (IsomApi.h, ShapeDefinitions: the hard links BL, TR, BR, TL, FR and FL are 49 to 54.)
BL, TR, BR, TL, FR, FL = range(49, 55)
SHAPES = [(0, 0, BR, BR), (BR, BR, 0, 0), (0, 0, BR, FR),  # the north-west side
          (BL, 0, 0, BL), (BL, 0, 0, FL), (0, BL, BL, 0),  # north-east
          (0, 0, TL, TL), (TL, FL, 0, 0), (TL, TL, 0, 0),  # south-east
          (0, FR, TR, 0), (TR, 0, 0, TR), (0, TR, TR, 0)]  # south-west


def cv5(types):
    """The tile groups: two for each terrain type and shape. Tile k of each group is the megatile k (0: the empty tile)."""
    pairs = [(0, (0, 0, 0, 0))]
    for t in range(1, types + 1):
        pairs += [(t, (t, t, t, t))] + ([(t, s) for s in SHAPES] if t > types // 2 else [])
    pairs += [(0, (0, 0, 0, 0))] * (850 - len(pairs))
    return b"".join(struct.pack("<HBB8H16H", t, 0, 0, *links, 0, 0, 0, 0, *range(16)) * 2 for t, links in pairs)


def files():
    out = {}
    for name, size in DAT_SIZES.items():
        out["arr\\" + name + ".dat"] = bytes(size)
    for name, count in TBL_COUNTS.items():
        folder = "rez\\" if name == "stat_txt" else "arr\\"
        text = (lambda i: "fake.grp") if name == "images" else (lambda i: "")
        out[folder + name + ".tbl"] = tbl(count, text)
    out["unit\\fake.grp"] = grp()
    palette = b"".join(bytes([i, i, i, 0]) for i in range(256))
    for t, types in TILESETS.items():
        base = "tileset\\" + t
        tiles = 16
        out[base + ".cv5"] = cv5(types)
        out[base + ".vx4"] = b"".join(struct.pack("<16H", *[2 * m] * 16) for m in range(tiles))
        out[base + ".vr4"] = b"".join(bytes([16 * m] * 64) for m in range(tiles))
        out[base + ".vf4"] = struct.pack("<16H", *[1] * 16) * tiles  # (units can walk on each)
        out[base + ".wpe"] = palette
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = sys.argv[1]
    os.makedirs(folder, exist_ok=True)
    write_mpq(os.path.join(folder, "StarDat.mpq"), files())
    write_mpq(os.path.join(folder, "BrooDat.mpq"), {})
    print("a made-up game folder: " + folder)


if __name__ == "__main__":
    main()
