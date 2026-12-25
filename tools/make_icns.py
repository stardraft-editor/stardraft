"""The macOS app icon (apps/editor/res/stardraft.icns) from the Windows icon (apps/editor/res/stardraft.ico).

usage: python -I tools/make_icns.py [--check]

The picture at each size (32 to 512 px) is the .ico's globe on a black tile with Apple's icon shape (824 of 1024 px, round
corners). macOS 26 puts an icon that has no tile of its own on a light one. A size is also the Retina picture of the size half
as large (32 px as 16 px @2x, and so on). The .icns is made again after a change to the .ico; --check exits with 1 when
the pixels of the .icns are not the ones that the .ico makes. Needs only Python.
"""

import argparse
import math
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ICO = ROOT / "apps" / "editor" / "res" / "stardraft.ico"
ICNS = ROOT / "apps" / "editor" / "res" / "stardraft.icns"

# The .icns types: the size in pixels, and its types (at 1x, then at 2x of half the size). None for 16 and 32 px
# at 1x: macOS 26 shows a PNG there (icp4, icp5) as noise, and puts an ARGB picture (ic04, ic05) on a light tile. It makes them from the
# Retina pictures.
TYPES = {32: [b"ic11"], 64: [b"ic12"], 128: [b"ic07"], 256: [b"ic08", b"ic13"],
         512: [b"ic09", b"ic14"]}

# The tile, in parts of the picture's side (Apple's grid: a tile of 824 px in 1024 px, corners of 185.4 px), and the globe in it.
TILE, CORNER, GLOBE = 824 / 1024, 185.4 / 1024, 660 / 1024
BLACK = (0, 0, 0)


def ico_pngs(data: bytes) -> dict:
    """The PNG pictures of an .ico, by their width (pictures in the old BMP format are not used)."""
    _, kind, count = struct.unpack_from("<HHH", data, 0)
    if kind != 1:
        raise ValueError("not an icon file")
    out = {}
    for i in range(count):
        w, _, _, _, _, _, size, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        png = data[offset:offset + size]
        if png[:8] == b"\x89PNG\r\n\x1a\n":
            out[w or 256] = png
    return out


def read_png(data: bytes):
    """The side of a square PNG picture (8-bit RGBA, not interlaced) and its rows, each a list of (r, g, b, a) with the colors times alpha."""
    pos, packed, side = 8, b"", 0
    while pos < len(data):
        n, kind = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IHDR":
            side, h, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if (side, depth, color, interlace) != (h, 8, 6, 0):
                raise ValueError("the picture is not a square 8-bit RGBA PNG")
        elif kind == b"IDAT":
            packed += body
    raw, stride = zlib.decompress(packed), side * 4
    rows, last = [], bytearray(stride)
    for y in range(side):
        kind = raw[y * (stride + 1)]
        row = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            left, up, corner = row[i - 4] if i >= 4 else 0, last[i], last[i - 4] if i >= 4 else 0
            if kind == 1:
                add = left
            elif kind == 2:
                add = up
            elif kind == 3:
                add = (left + up) // 2
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                add = left if pa <= pb and pa <= pc else up if pb <= pc else corner
            else:
                add = 0
            row[i] = (row[i] + add) & 255
        last = row
        rows.append([(row[i] * row[i + 3] / 255, row[i + 1] * row[i + 3] / 255, row[i + 2] * row[i + 3] / 255, row[i + 3]) for i in range(0, stride, 4)])
    return side, rows


def write_png(side: int, rows) -> bytes:
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + bytes(v for px in row for v in px) for row in rows)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", side, side, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def weights(src: int, dst: int, size: float) -> list:
    """For each of `dst` pixels: the pixels of `src` and their weights, when `src` pixels are drawn `size` pixels wide in the middle."""
    scale, first = src / size, (dst - size) / 2
    reach, out = max(1.0, scale), []
    for i in range(dst):
        at = (i + 0.5 - first) * scale - 0.5
        near = [(k, 1 - abs(k - at) / reach) for k in range(math.floor(at - reach), math.ceil(at + reach) + 1) if abs(k - at) < reach]
        total = sum(w for _, w in near)
        out.append([(k, w / total) for k, w in near if 0 <= k < src])  # (outside the picture: transparent)
    return out


def tile_cover(side: int, x: int, y: int) -> float:
    """How much of a pixel the tile covers, 0 to 1."""
    half, corner = side * TILE / 2, side * CORNER
    dx, dy = abs(x + 0.5 - side / 2) - (half - corner), abs(y + 0.5 - side / 2) - (half - corner)
    distance = math.sqrt(max(dx, 0) ** 2 + max(dy, 0) ** 2) + min(max(dx, dy), 0) - corner
    return min(max(0.5 - distance, 0.0), 1.0)


def on_tile(pngs: dict, side: int) -> list:
    """The rows of the picture of `side` pixels, (r, g, b, a): the globe on the black tile, from the .ico's smallest picture that is large enough."""
    globe = side * GLOBE
    src, rows = read_png(pngs[min((s for s in pngs if s >= globe), default=max(pngs))])
    near = weights(src, side, globe)
    wide = [[tuple(sum(row[k][c] * w for k, w in ks) for c in range(4)) for ks in near] for row in rows]
    out = []
    for y in range(side):
        line = []
        for x in range(side):
            r, g, b, a = (sum(wide[k][x][c] * w for k, w in near[y]) for c in range(4))
            cover, rest = tile_cover(side, x, y), 1 - a / 255
            alpha = a + 255 * cover * rest
            line.append(tuple(min(255, round((v + t * cover * rest) * 255 / alpha)) for v, t in zip((r, g, b), BLACK)) + (round(alpha),) if alpha >= 0.5 else (0, 0, 0, 0))
        out.append(line)
    return out


def make_icns(pngs: dict) -> bytes:
    body = b""
    for size, kinds in TYPES.items():
        png = write_png(size, on_tile(pngs, size))
        for kind in kinds:
            body += kind + struct.pack(">I", 8 + len(png)) + png
    return b"icns" + struct.pack(">I", 8 + len(body)) + body


def pixels(icns: bytes) -> list:
    """The types and pixels of an .icns that this tool made (two versions of zlib pack the same pixels in different bytes)."""
    out, pos = [], 8
    while pos < len(icns):
        kind, n = struct.unpack_from(">4sI", icns, pos)
        out.append((kind, read_png(icns[pos + 8:pos + n])))
        pos += n
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="exit with 1 when the .icns is not the one the .ico makes")
    args = ap.parse_args()
    icns = make_icns(ico_pngs(ICO.read_bytes()))
    if args.check:
        same = ICNS.exists() and pixels(ICNS.read_bytes()) == pixels(icns)
        print(f"{ICNS.relative_to(ROOT)}: {'up to date' if same else 'not the one the .ico makes: run tools/make_icns.py'}")
        return 0 if same else 1
    ICNS.write_bytes(icns)
    print(f"wrote {ICNS.relative_to(ROOT)} ({len(icns)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
