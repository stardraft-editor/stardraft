"""Make and validate a starting-base pathing repair handoff."""
import asyncio
from collections import Counter
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

import anyio
from mcp.types import Tool, ToolAnnotations
from PIL import Image, ImageDraw, ImageFont

from catalog import STRING
from editor_api import confine, map_path

TILE_RECT = {
    "type": "array", "minItems": 4, "maxItems": 4,
    "items": {"type": "integer", "minimum": 0, "maximum": 255},
}
REPAIR = Tool(
    name="map_repair_pathing",
    description=(
        "Search and prune starting-base pathing-region repairs using an SCV and Command Center model. "
        "Validate a separate map copy and return two inline PNGs showing the starting bases before and after "
        "and all tile edits. Use map_render to review terrain before providing exposed areas. Keep ramps, bridges, "
        "narrow passages, and their approaches outside exposed areas. The source archive is read-only."
    ),
    inputSchema={
        "type": "object", "additionalProperties": False, "required": ["map", "out"],
        "properties": {
            "map": {**STRING, "description": "Saved Brood War .scx or .scm archive."},
            "out": {**STRING, "description": "New folder for the repaired map, plan, verification, and both PNGs."},
            "exposed_areas": {
                "type": "array", "maxItems": 64, "items": TILE_RECT,
                "description": "Reviewed quiet ground as inclusive zero-based [left, top, right, bottom] tile "
                               "rectangles. Omit for resource-covered changes only. A 15-tile spawn buffer still applies.",
            },
            "protected_areas": {
                "type": "array", "maxItems": 64, "items": TILE_RECT,
                "description": "Inclusive zero-based tile rectangles excluded from every edit.",
            },
        },
    },
    annotations=ToolAnnotations(readOnlyHint=False, destructiveHint=False, openWorldHint=False),
)

BASE_IMAGE = "Starting-base pathfinding.png"
EDITS_IMAGE = "Edited tile locations.png"
BG, WHITE, DIM = "#101819", "#edf3ee", "#adbbb6"
MINT, GOLD, CORAL, BLUE = "#62edc1", "#ffbc66", "#ff947a", "#92bbff"


def font(size, bold=False):
    for name in (("segoeuib.ttf", "DejaVuSans-Bold.ttf") if bold else ("segoeui.ttf", "DejaVuSans.ttf")):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default(size=size)


def label(draw, point, text, size, color=WHITE, bold=False, anchor=None):
    draw.text(point, text, fill=color, font=font(size, bold), anchor=anchor)


def grid(path, width, height):
    return struct.unpack(f"<{width * height}H", path.read_bytes())


def base_panel(image, map_size, region_grid, base, edits, side):
    map_w, map_h = map_size
    crop = min(704, map_w, map_h)
    left = min(max(0, (base["x"] - crop // 2) // 8 * 8), map_w - crop)
    top = min(max(0, (base["y"] - crop // 2) // 8 * 8), map_h - crop)
    sx, sy = image.width / map_w, image.height / map_h
    panel = image.resize((side, side), Image.Resampling.BICUBIC,
                         box=(left * sx, top * sy, (left + crop) * sx, (top + crop) * sy)).convert("RGBA")
    overlay = Image.new("RGBA", panel.size)
    draw = ImageDraw.Draw(overlay)
    scale = side / crop
    origin_x, origin_y = left // 8, top // 8
    stride = map_w // 8
    size = crop // 8
    dominant = base["region"] + 1

    def point(x, y):
        return (round((x - left) * scale), round((y - top) * scale))

    for y in range(size):
        for x in range(size):
            c = region_grid[(origin_y + y) * stride + origin_x + x]
            if c == (32768 | dominant) and dominant:
                a = point(left + x * 8, top + y * 8)
                b = point(left + (x + 1) * 8, top + (y + 1) * 8)
                draw.rectangle((a, (max(a[0], b[0] - 1), max(a[1], b[1] - 1))), fill=(98, 237, 193, 46))

    for y in range(size):
        for x in range(size):
            i = (origin_y + y) * stride + origin_x + x
            c = region_grid[i]
            a = point(left + x * 8, top + y * 8)
            b = point(left + (x + 1) * 8, top + (y + 1) * 8)
            if x and c != region_grid[i - 1] and (c | region_grid[i - 1]) & 32768:
                draw.line((a, (a[0], b[1])), fill=(255, 255, 255, 110))
            if y and c != region_grid[i - stride] and (c | region_grid[i - stride]) & 32768:
                draw.line((a, (b[0], a[1])), fill=(255, 255, 255, 110))
    panel.alpha_composite(overlay)
    draw = ImageDraw.Draw(panel, "RGBA")
    l, t, r, b = base["hall"]
    draw.rounded_rectangle((point(l, t), point(r, b)), radius=3, outline=BLUE, width=2)
    for kind, rx, ry, gx, gy, dx, dy, region in base["routes"]:
        paired = region >= 0 and region == base["region"]
        x, y = point(gx, gy) if gx and gy else point(rx, ry)
        if paired:
            draw.line(((x, y), point(dx, dy)), fill="#469282", width=1)
        radius = 4 if kind == 188 else 3
        draw.ellipse((x - radius, y - radius, x + radius, y + radius),
                     fill=MINT if paired else CORAL, outline=BG)
    for edit in edits:
        x, y = edit["x"] * 32, edit["y"] * 32
        if left <= x < left + crop and top <= y < top + crop:
            draw.rectangle((point(x, y), point(x + 32, y + 32)), outline=GOLD, width=2)
    draw.rectangle((0, 0, side - 1, side - 1), outline="#52635f")
    return panel


def starting_bases(before, after, data, maps, output):
    starts = list(zip(data["before"]["starts"], data["after"]["starts"], strict=True))
    size = data["width"] * 32, data["height"] * 32
    grids = [grid(p, size[0] // 8, size[1] // 8) for p in (before, after)]
    starts.sort(key=lambda pair: (pair[0]["y"] >= size[1] / 2, pair[0]["x"], pair[0]["y"]))
    side, left, top, spacing = 278, 34, 128, 22
    cols = min(2, len(starts))
    block = side * 2 + spacing
    row_size = side + 64
    width = left * 2 + cols * block + (cols - 1) * 42
    height = top + math.ceil(len(starts) / cols) * row_size + 30
    canvas = Image.new("RGB", (width, height), BG)
    draw = ImageDraw.Draw(canvas)
    label(draw, (left, 15), "Starting-base pathfinding", 31, bold=True)
    label(draw, (left, 58), "Original and repaired map · SCV approaches", 18, DIM)
    label(draw, (left, 87), "Mint · Common region   Coral · Other trips   White · Region edge   Amber · Edited tile",
          14, DIM)
    for i, pair in enumerate(starts):
        x, y = left + (i % cols) * (block + 42), top + (i // cols) * row_size
        original = pair[0]
        north = original["y"] < size[1] / 2
        west = original["x"] < size[0] / 2
        compass = ("North" if north else "South") + ("west" if west else "east")
        label(draw, (x, y), f"{compass} · P{original['player']}", 20, bold=True)
        for version, base in enumerate(pair):
            px = x + version * (side + spacing)
            name = "After" if version else "Before"
            label(draw, (px, y + 28), f"{name} · {base['common']}/{base['resources']} in one region",
                  15, MINT if version else DIM)
            panel = base_panel(maps[version], size, grids[version], base, data["edits"], side)
            canvas.paste(panel, (px, y + 51))
    label(draw, (left, height - 23), "Blue outline marks the Command Center. Mining routes are modeled.", 14, DIM)
    canvas.save(output)


def edit_markers(image, data, output):
    edge, top, extent = 24, 83, 900
    scale = min(extent / image.width, extent / image.height)
    map_w, map_h = round(image.width * scale), round(image.height * scale)
    img = image.resize((map_w, map_h), Image.Resampling.LANCZOS).convert("RGB")
    edits = data["edits"]
    cols, width = 7, extent + 2 * edge
    height = top + map_h + 47 + 23 * max(0, math.ceil(len(edits) / cols) - 1)
    canvas = Image.new("RGB", (width, height), BG)
    draw = ImageDraw.Draw(img)
    sx, sy = map_w / data["width"], map_h / data["height"]
    for start in data["before"]["starts"]:
        x, y = start["x"] * sx / 32, start["y"] * sy / 32
        rx, ry = 15 * sx, 15 * sy
        box = (x - rx, y - ry, x + rx, y + ry)
        for angle in range(0, 360, 6):
            draw.arc(box, angle, angle + 3, fill=BLUE, width=2)
        draw.ellipse((x - 3, y - 3, x + 3, y + 3), fill=BLUE)
    markers = [((e["x"] + .5) * sx, (e["y"] + .5) * sy) for e in edits]
    placed = []
    for i, (x, y) in enumerate(markers):
        placements = [
            (x + radius * math.cos(angle), y + radius * math.sin(angle))
            for radius in (31, 45, 59, 76, 97, 124)
            for angle in (k * math.pi / 8 for k in range(16))
        ]
        legal = [
            (cx, cy) for cx, cy in placements if 14 <= cx < map_w - 14 and 14 <= cy < map_h - 14
            and all(math.hypot(cx - mx, cy - my) >= 17 for mx, my in markers)
        ]
        point = next(((cx, cy) for cx, cy in legal
                      if all(math.hypot(cx - mx, cy - my) >= 26 for mx, my in placed)),
                     legal[0] if legal else (min(max(x, 14), map_w - 15), min(max(y, 14), map_h - 15)))
        placed.append(point)
    for (x, y), (cx, cy), edit in zip(markers, placed, edits, strict=True):
        color = GOLD if edit["kind"] == "covered" else CORAL
        draw.line(((x, y), (cx, cy)), fill=color, width=2)
        draw.ellipse((x - 4, y - 4, x + 4, y + 4), fill=color, outline=BG)
    for i, ((cx, cy), edit) in enumerate(zip(placed, edits, strict=True), 1):
        color = GOLD if edit["kind"] == "covered" else CORAL
        draw.ellipse((cx - 11, cy - 11, cx + 11, cy + 11), fill=BG, outline=color, width=2)
        label(draw, (cx, cy - 1), str(i), 12, color, bold=True, anchor="mm")
    canvas.paste(img, (edge + (extent - map_w) // 2, top))
    draw = ImageDraw.Draw(canvas)
    label(draw, (edge, 12), "Edited tile locations", 28, bold=True)
    label(draw, (edge, 50), "Blue dashes · 15-tile spawn buffers   Amber · Covered edit   Coral · Exposed edit", 15, DIM)
    if not edits:
        label(draw, (edge, top + map_h + 17), "No terrain edits selected.", 15, DIM)
    for i, edit in enumerate(edits):
        fx, fy = edge + i % cols * (extent // cols), top + map_h + 17 + i // cols * 23
        label(draw, (fx, fy), str(i + 1), 14, GOLD if edit["kind"] == "covered" else CORAL, bold=True)
        label(draw, (fx + 28, fy), f"({edit['x']}, {edit['y']})", 14, DIM)
    canvas.save(output)


def problem_counts(pathing):
    return Counter(json.dumps(p, sort_keys=True) for p in pathing["problems"])


async def native_search(backend, source, stage, config):
    words = [backend.executable, "pathing-repair"]
    if backend.install:
        words.append(f"--install={backend.install}")
    words.extend(("--", str(source), str(stage), str(config)))
    process = await asyncio.create_subprocess_exec(
        *words, cwd=backend.workspace, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
    )
    try:
        stdout, stderr = await asyncio.wait_for(process.communicate(), timeout=240)
    finally:
        if process.returncode is None:
            process.kill()
            with anyio.CancelScope(shield=True):
                await process.wait()
    try:
        result = json.loads(stdout)
    except ValueError as error:
        raise ValueError(f"StarDraft returned no repair result. {stderr.decode(errors='replace').strip()}") from error
    if not result.get("ok"):
        raise ValueError(result.get("error", "StarDraft could not search the map"))
    return result


async def checked(backend, name, **args):
    result = await backend.request(name, args)
    if not result["ok"]:
        raise ValueError(result["error"])
    return result


def make_handoff(temp, saved, raw, before, after):
    maps = []
    for name in ("before.png", "after.png"):
        with Image.open(temp / name) as image:
            maps.append(image.convert("RGB"))
    starting_bases(saved / "before-regions.dat", saved / "after-regions.dat",
                   raw, maps, saved / BASE_IMAGE)
    edit_markers(maps[1], raw, saved / EDITS_IMAGE)
    (saved / "before-regions.dat").unlink()
    (saved / "after-regions.dat").unlink()
    rows = []
    for a, b in zip(raw["before"]["starts"], raw["after"]["starts"], strict=True):
        rows.append({"player": a["player"], "resources": a["resources"], "paired_before": a["paired"],
                     "paired_after": b["paired"], "common_before": a["common"], "common_after": b["common"]})
    verification = {
        "profile": "SCV and Command Center", "modeled_mining": rows,
        "all_starts_in_one_region": all(row["common_after"] == row["resources"] for row in rows),
        "regions_before": before["pathing"]["regions"], "regions_after": after["pathing"]["regions"],
        "ground_distances_match": True, "new_pathing_problems": 0, "map_check_passed": True,
        "in_game_mining_checked": False,
    }
    (saved / "Verification.json").write_text(json.dumps(verification, indent=2) + "\n", encoding="utf-8")
    return verification


async def run_repair(backend, arguments):
    source = map_path(backend.workspace, arguments["map"])
    out = confine(backend.workspace, arguments["out"])
    if source.suffix.lower() not in {".scx", ".scm"} or not source.is_file():
        raise ValueError("Choose a saved .scm or .scx map.")
    if out.exists():
        raise ValueError("Choose a new repair output folder.")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".stardraft-pathing-", dir=out.parent) as directory:
        temp = Path(directory)
        original = temp / ("Original" + source.suffix.lower())
        await anyio.to_thread.run_sync(shutil.copyfile, source, original)
        saved = temp / "handoff"
        saved.mkdir()
        config = {k: arguments[k] for k in ("exposed_areas", "protected_areas") if k in arguments}
        before = await checked(backend, "map_get", map=str(original), parts=["distances", "pathing"])
        config_path = temp / "options.json"
        config_path.write_text(json.dumps(config), encoding="utf-8")
        try:
            result = await native_search(backend, original, saved, config_path)
        except TimeoutError as error:
            raise ValueError("The bounded repair search exceeded 240 seconds. Try smaller reviewed areas.") from error
        repaired = saved / ("Repaired" + original.suffix)
        check = await checked(backend, "map_check", map=str(repaired))
        if not check["passed"]:
            raise ValueError(f"The repaired copy did not pass StarDraft validation: {check.get('problems', [])}")
        after = await checked(backend, "map_get", map=str(repaired), parts=["distances", "pathing"])
        if before["distances"] != after["distances"]:
            raise ValueError("The selected patch changes StarDraft ground distances or base reachability. Refine the reviewed areas.")
        if after["pathing"].get("more", 0) or before["pathing"].get("more", 0):
            raise ValueError("StarDraft truncated the pathing problem list, so new problems cannot be checked.")
        if problem_counts(after["pathing"]) - problem_counts(before["pathing"]):
            raise ValueError("The selected patch introduces new pathing problems. Refine the reviewed areas.")
        for name, archive in (("before", original), ("after", repaired)):
            await checked(backend, "map_render", map=str(archive), out=str(temp / f"{name}.png"), size=[1024, 1024])
        verification = await anyio.to_thread.run_sync(make_handoff, temp, saved, result, before, after)
        images = [(saved / name).read_bytes() for name in (BASE_IMAGE, EDITS_IMAGE)]
        # Exclusive directory creation prevents a concurrent call from replacing an existing handoff.
        out.mkdir()
        published = []
        try:
            for file in saved.iterdir():
                destination = out / file.name
                file.rename(destination)
                published.append(destination)
        except OSError:
            for file in published:
                file.unlink()
            out.rmdir()
            raise
        return {
            "ok": True, **verification, "map": str(out / repaired.name), "plan": str(out / "Pathing repair.plan"),
            "verification": str(out / "Verification.json"),
            "images": [str(out / name) for name in (BASE_IMAGE, EDITS_IMAGE)],
            "edits": result["edits"], "pruned_tiles": result["pruned_tiles"],
            "candidates_per_start": result["candidates_per_start"],
        }, images
