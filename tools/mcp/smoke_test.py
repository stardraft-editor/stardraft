"""Exercise the server and native CLI through the MCP Python client."""

import argparse
import asyncio
import base64
from datetime import timedelta
import hashlib
import json
from pathlib import Path
import sys
import shutil
import subprocess
import tempfile

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client


async def run(executable: Path, install: Path | None, released_cli: bool):
    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-test-") as directory:
        workspace = Path(directory)
        server = Path(__file__).with_name("server.py")
        args = [str(server), "--cli", str(executable), "--workspace", str(workspace)]
        if install:
            args.extend(["--install", str(install)])
        params = StdioServerParameters(command=sys.executable, args=args)
        async with stdio_client(params) as (read, write):
            async with ClientSession(read, write) as session:
                await session.initialize()
                tools = {tool.name for tool in (await session.list_tools()).tools}

                async def call(name, /, expect_error=False, **arguments):
                    assert name in tools, name
                    result = await session.call_tool(name, arguments)
                    assert bool(result.isError) == expect_error, (name, result)
                    return result

                async def data(name, /, **arguments):
                    return (await call(name, **arguments)).structuredContent

                ops = {op["op"] for op in (await data("map_operations"))["ops"]}
                assert {"paint_area", "place_unit", "set_scenario"} <= ops
                assert (await call("map_apply", expect_error=True, map="invalid")).content
                preview = await data("feedback_preview", text="--draft only")
                assert not preview["sent"]
                m = "- Test Δ.scx"
                await data("map_new", map=m, size=[64, 64])
                await data("map_open", map=m)
                current = (await data("map_status", map=m))["change"]
                edit = {"op": "set_scenario", "name": "MCP smoke test"}
                dry = await data("map_apply", map=m, ops=[edit], expect=current, dry_run=True)
                assert dry["changed"] and dry["change"] == current
                result = await data("map_apply", map=m, ops=[edit], expect=current)
                assert result["changed"] and result["change"] > current

                stale = await call("map_apply", expect_error=True, map=m, ops=[edit], expect=current)
                assert "the map changed" in stale.structuredContent["error"]
                change = result["change"]
                await call("map_apply", expect_error=True, map=m, expect=change,
                           ops=[{"op": "set_scenario", "name": "not persisted"}, {"op": "invalid"}])
                assert (await data("map_status", map=m))["change"] == change

                await data("map_undo", map=m)
                await data("map_redo", map=m)
                await data("map_add_file", map=m, name="test.txt", file=__file__)
                files = await data("map_get", map=m, parts=["files"])
                assert any(f["name"] == "test.txt" for f in files["files"])
                await data("map_remove_file", map=m, name="test.txt")

                if not released_cli:
                    assert {"remix_terrain", "protect_terrain", "set_fog"} <= ops
                    area = [64, 64, 160, 160]
                    await data("map_apply", map=m, ops=[
                        {"op": "protect_terrain", "area": area},
                        {"op": "set_fog", "area": area, "players": [1, 8], "unexplored": False},
                    ])
                    state = await data("map_get", map=m, parts=["fog", "terrain-protection"])
                    assert state["fog"][2][2] == 126 and state["fog"][1][1] == 255
                    assert state["terrain-protection"][2][2] == 1
                    await call("map_apply", expect_error=True, map=m,
                               ops=[{"op": "remix_terrain", "area": area}])
                    painted = [224, 224, 960, 960]
                    await data("map_apply", map=m, ops=[{"op": "paint_area", "area": painted, "terrain": "High Dirt"}])
                    for mode in ("tiles", "isometric"):
                        result = await data("map_apply", map=m, dry_run=True, ops=[
                            {"op": "remix_terrain", "area": painted, "seed": 117, "mode": mode},
                        ])
                        assert result["results"][0]["mode"] == mode, result
                    await data("map_undo", map=m, steps=2)
                    state = await data("map_get", map=m, parts=["fog", "terrain-protection"])
                    assert state["terrain-protection"][2][2] == 0 and state["fog"][2][2] == 255
                    await data("map_redo", map=m, steps=2)

                result = await call("map_render", map=m, size=[256, 256])
                image = next(item for item in result.content if item.type == "image")
                assert base64.b64decode(image.data).startswith(b"\x89PNG\r\n\x1a\n")
                assert "file" not in result.structuredContent
                await data("map_save", map=m, anyway=True)
                await data("map_close", map=m)
                if not released_cli:
                    state = await data("map_get", map=m, parts=["fog", "terrain-protection"])
                    assert state["terrain-protection"][2][2] == 1 and state["fog"][2][2] == 126
                    await data("map_open", map=m)
                    await data("map_apply", map=m, ops=[{"op": "protect_terrain", "area": area, "protected": False}])
                    await data("map_save", map=m, anyway=True)
                    await data("map_close", map=m)
                    state = await data("map_get", map=m, parts=["terrain-protection"])
                    assert state["terrain-protection"][2][2] == 0

                project = (await data("project_new", folder="projects", name="Smoke EUD", map=m))["project"]
                await data("project_triggers", project=project)
                await data("project_data", project=project)
                await data("project_check", project=project)
                await data("campaign_new", folder="campaign", name="Smoke")
                campaign = await data("campaign_apply", campaign="campaign", ops=[{"op": "add_map", "file": m}])
                assert len(campaign["maps"]) == 1
                await data("campaign_build", campaign="campaign", check=True)
    print(f"StarDraft MCP smoke test passed ({len(tools)} tools discovered)")


async def run_pathing_repair(executable: Path, install: Path | None, request_path: Path):
    repair = json.loads(request_path.read_text(encoding="utf-8-sig"))
    source = (request_path.parent / repair["map"]).resolve()
    source_digest = hashlib.sha256(source.read_bytes()).digest()
    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-repair-test-") as directory:
        workspace = Path(directory)
        server = Path(__file__).with_name("server.py")
        args = [str(server), "--cli", str(executable), "--workspace", str(workspace)]
        if install:
            args.extend(["--install", str(install)])
        params = StdioServerParameters(command=sys.executable, args=args)
        async with stdio_client(params) as (read, write):
            async with ClientSession(read, write, read_timeout_seconds=timedelta(seconds=270)) as client:
                await client.initialize()
                assert "map_repair_pathing" in {tool.name for tool in (await client.list_tools()).tools}
                repair.update(map=str(source), out="handoff")
                reply = await client.call_tool("map_repair_pathing", repair)
                data = reply.structuredContent
                assert not reply.isError, data
                assert data["ground_distances_match"] and not data["new_pathing_problems"]
                assert all(row["common_before"] <= row["common_after"] for row in data["modeled_mining"])
                assert data["edits"], "Choose a fixture with a repairable region split"
                for key in ("map", "plan", "verification"):
                    assert Path(data[key]).parent == workspace / "handoff"
                    assert Path(data[key]).is_file()
                images = [item for item in reply.content if item.type == "image"]
                assert len(images) == len(data["images"]) == 2
                for item, path in zip(images, data["images"], strict=True):
                    assert item.mimeType == "image/png"
                    assert base64.b64decode(item.data) == Path(path).read_bytes()
                duplicate = await client.call_tool("map_repair_pathing", repair)
                assert duplicate.isError and "new repair output folder" in duplicate.structuredContent["error"]
    assert hashlib.sha256(source.read_bytes()).digest() == source_digest
    print("StarDraft pathing repair and two-image MCP handoff passed")


async def run_live(executable: Path, editor: Path | None, pid: int | None):
    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-ui-test-") as directory:
        workspace = Path(directory)
        process = None
        if editor:
            app = workspace / editor.name
            shutil.copy2(editor, app)
            # A separate editor instance with test settings and no network reports.
            process = subprocess.Popen([str(app), "--silent", "--settings", str(workspace / "settings.json")])
            live_args = ["--editor-exe", str(app)]
        else:
            live_args = ["--editor-pid", str(pid)]
        try:
            server = Path(__file__).with_name("server.py")
            params = StdioServerParameters(
                command=sys.executable,
                args=[str(server), "--cli", str(executable), "--workspace", str(workspace), *live_args],
            )
            async with stdio_client(params) as (read, write):
                async with ClientSession(read, write) as session:
                    await session.initialize()
                    for _ in range(40):
                        windows = await session.call_tool("editor_windows", {})
                        if not windows.isError and windows.structuredContent["windows"]:
                            break
                        await asyncio.sleep(0.25)
                    assert not windows.isError and windows.structuredContent["windows"], windows
                    window = windows.structuredContent["windows"][0]["window"]
                    initial = await session.call_tool("editor_screenshot", {"window": window})
                    assert not initial.isError and any(item.type == "image" for item in initial.content), initial

                    # A second app must never accept input through this attachment.
                    other = await session.call_tool("editor_key", {"window": 1, "key": "Escape"})
                    assert other.isError, other

                    # Dismiss any menu left open in a previous foreground test.
                    await session.call_tool("editor_key", {"window": window, "key": "Escape"})
                    key = await session.call_tool("editor_key", {"window": window, "key": "Ctrl+P"})
                    if key.isError and process and "foreground" in key.structuredContent["error"]:
                        print("Live UI screenshots and window scoping passed. Windows denied foreground activation.")
                        return
                    assert not key.isError, key
                    for _ in range(20):
                        await asyncio.sleep(0.1)
                        shown = await session.call_tool("editor_windows", {})
                        menus = [item for item in shown.structuredContent["windows"] if item["owner"] == window]
                        if menus:
                            break
                    assert menus, "Ctrl+P did not open the command palette"
                    popup = menus[0]
                    handle = popup["window"]
                    initial = await session.call_tool("editor_screenshot", {"window": handle})
                    assert not initial.isError and initial.structuredContent["width"] == popup["width"]
                    clicked = await session.call_tool("editor_click", {
                        "window": handle, "point": [popup["width"] // 5, popup["height"] // 20],
                    })
                    assert not clicked.isError, clicked
                    typed = await session.call_tool("editor_type", {"window": handle, "text": "Test Δ"})
                    assert not typed.isError, typed
                    await asyncio.sleep(0.25)
                    after = await session.call_tool("editor_screenshot", {"window": handle})
                    assert not after.isError, after
                    pixels = lambda reply: next(item.data for item in reply.content if item.type == "image")
                    assert pixels(after) != pixels(initial), "Typing did not change the command palette view"
                    escape = await session.call_tool("editor_key", {"window": handle, "key": "Escape"})
                    assert not escape.isError, escape

        finally:
            if process:
                process.terminate()
                process.wait(timeout=10)
    print("StarDraft live UI smoke test passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--install", type=Path)
    parser.add_argument("--repair-request", type=Path, help="Also test a pathing repair from request JSON.")
    parser.add_argument("--released-cli", action="store_true", help="Skip operations added after the release.")
    live = parser.add_mutually_exclusive_group()
    live.add_argument("--editor-exe", type=Path, help="Also test a separate Windows editor instance.")
    live.add_argument("--editor-pid", type=int, help="Also test keyboard input on an isolated foreground editor.")
    args = parser.parse_args()
    asyncio.run(run(args.cli.resolve(), args.install, args.released_cli))

    if args.repair_request:
        asyncio.run(run_pathing_repair(args.cli.resolve(), args.install, args.repair_request.resolve()))
    if args.editor_exe or args.editor_pid:
        asyncio.run(run_live(args.cli.resolve(), args.editor_exe, args.editor_pid))
