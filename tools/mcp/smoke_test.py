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
                (workspace / "test.txt").write_text("smoke", encoding="utf-8")
                await data("map_add_file", map=m, name="test.txt", file="test.txt")
                # Agents reach no file outside the workspace (AGT rules: docs/spec/agent.md).
                outside = str(Path(__file__).resolve())
                for name, arguments in (
                    ("map_add_file", {"map": m, "name": "x.txt", "file": outside}),
                    ("map_add_file", {"map": m, "name": "x.txt", "file": "../x.txt"}),
                    ("map_get", {"map": "../outside.scx"}),
                    ("map_get", {"map": "\\\\server\\share\\a.scx"}),
                    ("map_get", {"map": "//?/C:/a.scx"}),
                    ("map_save", {"map": m, "to": "../escape.scx"}),
                    ("map_save", {"map": m, "to": "x.scx:stream"}),
                    ("map_render", {"map": m, "out": "../escape.png"}),
                    ("map_apply", {"map": m, "ops": [{"op": "copy_players", "from": outside}]}),
                    ("campaign_new", {"folder": "..", "name": "Escape"}),
                    ("project_import_scan", {"file": outside}),
                    ("map_download", {"url": "https://127.0.0.1/map.scx", "map": "local.scx"}),
                    ("map_download", {"url": "http://example.com/map.scx", "map": "plain.scx"}),
                    ("map_download", {"url": "https://user:pw@example.com/map.scx", "map": "cred.scx"}),
                    ("map_download", {"url": "https://localhost/map.scx", "map": "local2.scx"}),
                ):
                    reply = await session.call_tool(name, arguments)
                    assert reply.isError, (name, arguments, reply)
                assert "project_build" not in tools  # (runs the project's plugins: --allow-build only)
                assert not any((workspace.parent / n).exists() for n in ("escape.scx", "escape.png", "Escape"))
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
                for op in ({"op": "set_section", "section": outside[:-3] + ".eps", "lines": ["x"]},
                           {"op": "set_section", "section": "../../../outside.eps", "lines": ["x"]},
                           {"op": "add_script", "path": "../../../escape.eps"}):
                    await call("project_apply", expect_error=True, project=project, ops=[op])
                await data("project_apply", project=project, ops=[{"op": "add_script", "path": "inside.eps"}])
                await data("campaign_new", folder="camp2", name="Rel", source="src", output="out")
                assert (workspace / "camp2" / "src").is_dir() and not (workspace / "src").exists()
                await data("campaign_apply", campaign="camp2", ops=[{"op": "set_output", "folder": "build"}])
                assert (await data("campaign_get", campaign="camp2"))["output"].replace("\\", "/").endswith("camp2/build")
                await call("campaign_apply", expect_error=True, campaign="camp2", ops=[{"op": "set_output", "folder": "../../x"}])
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
        shutil.copy2(source, workspace / source.name)  # (the map in the workspace: agents reach no file outside it)
        async with stdio_client(params) as (read, write):
            async with ClientSession(read, write, read_timeout_seconds=timedelta(seconds=270)) as client:
                await client.initialize()
                assert "map_repair_pathing" in {tool.name for tool in (await client.list_tools()).tools}
                repair.update(map=source.name, out="handoff")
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


async def run_editor(executable: Path, install: Path | None, editor_exe: Path):
    """The native editor session in a small window that never takes the focus or comes to the front (--noactivate, as
    tools/sdl_window_test.py): it plays no sound and writes nothing in the user's settings. Also the session's attack
    cases (AGT rules)."""
    import os
    from mcp.shared.memory import create_connected_server_and_client_session
    from editor_api import EditorSession
    from server import StarDraft, make_server

    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-editor-test-") as directory:
        root = Path(directory)
        workspace = root / "workspace"
        workspace.mkdir()
        settings = root / "settings.json"
        settings.write_text('{"Layout/Grid": 0}\n', encoding="utf-8")
        before_settings = settings.read_bytes()
        env = dict(os.environ)

        # The editor refuses a session with no key, a folder in use, or no workspace.
        refused = root / "refused"
        refused.mkdir()
        for extra_env, prepare in (
            ({}, None),
            ({"STARDRAFT_MCP_KEY": "00" * 32, "STARDRAFT_MCP_ROOT": str(workspace)}, "used"),
            ({"STARDRAFT_MCP_KEY": "00" * 32}, None),
            ({"STARDRAFT_MCP_KEY": "short", "STARDRAFT_MCP_ROOT": str(workspace)}, None),
        ):
            if prepare == "used":
                (refused / "request.json").write_text("{}", encoding="utf-8")
            clean = {k: v for k, v in env.items() if not k.startswith("STARDRAFT_MCP_")}
            code = subprocess.run([str(editor_exe), "--mcp-session", str(refused), "--noactivate"],
                                  env={**clean, **extra_env}, timeout=60, stdout=subprocess.DEVNULL,
                                  stderr=subprocess.PIPE).returncode
            assert code != 0, ("the editor accepted a bad session", extra_env, prepare)
            (refused / "request.json").unlink(missing_ok=True)
        assert not (refused / "ready.json").exists()

        backend = StarDraft(str(executable), workspace, str(install) if install else None)
        editor = EditorSession(editor_exe, workspace, str(install) if install else None,
                               ("--noactivate", "--size", "640x400", "--settings", str(settings)))
        server = make_server(backend, editor)
        try:
            async with create_connected_server_and_client_session(server) as session:
                tools = {tool.name for tool in (await session.list_tools()).tools}
                assert {"editor_state", "editor_map_apply", "editor_map_save"} <= tools
                assert not {"editor_click", "editor_key", "editor_type", "editor_screenshot"} & tools

                async def call(name, /, expect_error=False, **arguments):
                    reply = await session.call_tool(name, arguments)
                    assert bool(reply.isError) == expect_error, (name, arguments, reply.content[0].text[:300])
                    return reply

                async def data(name, /, **arguments):
                    return (await call(name, **arguments)).structuredContent

                await data("map_new", map="live.scx", size=[64, 64])
                state = await data("editor_map_open", map="live.scx")
                # Maps outside the workspace and other files do not open.
                (root / "outside.scx").write_bytes((workspace / "live.scx").read_bytes())
                for bad in ("../outside.scx", str(root / "outside.scx"), "settings.json", "//server/share/a.scx"):
                    await call("editor_map_open", expect_error=True, map=bad)

                got = await data("editor_map_get", parts=["summary"])
                revision = got["revision"]
                applied = await data("editor_map_apply", expect=revision,
                                     ops=[{"op": "set_scenario", "name": "Editor session"}])
                assert applied["revision"] != revision
                stale = await call("editor_map_apply", expect_error=True, expect=revision,
                                   ops=[{"op": "set_scenario", "name": "stale"}])
                # A live batch reaches no file outside the workspace either.
                await call("editor_map_apply", expect_error=True, expect=applied["revision"],
                           ops=[{"op": "copy_players", "from": str(root / "outside.scx")}])
                revision = (await data("editor_state"))["revision"]
                assert revision == applied["revision"], "a refused batch changed the map"

                render = await call("editor_map_render", area="whole", pixels_per_tile=4)
                assert any(item.type == "image" for item in render.content)
                await call("editor_map_render", expect_error=True, area="whole", pixels_per_tile=4, out="../x.png")
                await data("editor_map_render", area="whole", pixels_per_tile=4, out="kept.png")
                assert (workspace / "kept.png").is_file()

                # Only listed commands run; options change in this run only (the settings file stays as it was).
                await data("editor_command", id="view.grid", checked=True)
                for bad in ("file.exit", "file.open", "help.feedback", "options.settingsFolder", "view.grid/../file.exit"):
                    await call("editor_command", expect_error=True, id=bad)

                await call("editor_map_save", expect_error=True, expect=revision, map="../escape.scx", anyway=True)
                await call("editor_map_save", expect_error=True, expect=revision, map="saved.chk", anyway=True)
                (workspace / "other.scx").write_bytes(b"not the same map")
                await call("editor_map_save", expect_error=True, expect=revision, map="other.scx", anyway=True)
                assert (workspace / "other.scx").read_bytes() == b"not the same map"
                await data("editor_map_save", expect=revision, map="saved.scx", anyway=True)
                assert (workspace / "saved.scx").is_file() and not (root / "escape.scx").exists()

                # The session's own files: requests with a wrong key, paths outside the session folder, and broken
                # requests are refused, and the session keeps answering.
                folder = await editor.folder()
                key = editor.key

                async def raw(text: str | bytes) -> dict:
                    async with editor.lock:
                        staging = folder / "request.tmp"
                        (staging.write_bytes if isinstance(text, bytes) else
                         lambda t: staging.write_text(t, encoding="utf-8"))(text)
                        staging.replace(folder / "request.json")
                        reply = await editor.wait_json(folder / "response.json", 45)
                        (folder / "response.json").unlink()
                        return reply

                assert (await raw(json.dumps({"command": "editor_state", "key": key})))["ok"]
                for own in ("response.json", "ready.json", "editor.tmp"):  # (the session's own files: never a target)
                    reply = await raw(json.dumps({"command": "editor_map_snapshot", "path": str(folder / own),
                                                  "expect": revision, "key": key}))
                    assert reply["ok"] is False, (own, reply)
                for bad in (
                    {"command": "editor_map_snapshot", "path": str(workspace / "snap.scx"), "expect": revision, "key": key},
                    {"command": "editor_map_snapshot", "path": str(folder / ".." / "snap.scx"), "expect": revision, "key": key},
                    {"command": "editor_map_commit", "path": str(workspace / "live.scx"), "expect": revision, "key": key},
                    {"command": "editor_map_render", "path": str(root / "x.png"), "key": key},
                    {"command": "editor_map_save", "path": str(root / "escape.scx"), "expect": revision, "anyway": True, "key": key},
                    {"command": "editor_map_save", "path": "\\\\\\\\server\\\\share\\\\x.scx", "expect": revision, "key": key},
                    {"command": "editor_map_open", "map": str(root / "outside.scx"), "key": key},
                    {"command": "editor_command", "id": "file.exit", "key": key},
                ):
                    reply = await raw(json.dumps(bad))
                    assert reply["ok"] is False, (bad, reply)
                assert not (workspace / "snap.scx").exists() and not (root / "snap.scx").exists()
                assert not (root / "x.png").exists() and not (root / "escape.scx").exists()
                for broken in (b"not json", b"{\"command\":", b"[1,2]", b"{\"command\":\"editor_state\"}x",
                               b"[" * 100000, b"{\"command\":\"editor_state\",\"key\":\"" + b"a" * (3 * 1024 * 1024) + b"\"}"):
                    reply = await raw(broken)
                    assert reply["ok"] is False, (broken[:40], reply)
                assert (await raw(json.dumps({"command": "editor_state", "key": key})))["ok"]
                # A request whose key is wrong: refused; three of them and the session stops answering.
                for wrong in ("", "0" * 64, key[:-1] + ("0" if key[-1] != "0" else "1")):
                    reply = await raw(json.dumps({"command": "editor_state", "key": wrong}))
                    assert reply["ok"] is False and "key" in reply["error"], reply
                async with editor.lock:
                    (folder / "request.json").write_text(json.dumps({"command": "editor_state", "key": key}), encoding="utf-8")
                    await asyncio.sleep(1.5)
                    assert not (folder / "response.json").exists(), "the session answered after wrong keys"
                    assert editor.process.poll() is None
        finally:
            if editor.process is not None and editor.process.poll() is None:
                editor.process.terminate()
                editor.process.wait(timeout=10)
            editor.close()
            await backend.close()
        assert settings.read_bytes() == before_settings, "the managed editor changed its settings file"
        recent = [p for p in root.iterdir() if p.name not in {"workspace", "refused", "settings.json", "outside.scx"}]
        assert not recent, recent
    print("StarDraft native editor session test passed (with its attack cases)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--install", type=Path)
    parser.add_argument("--repair-request", type=Path, help="Also test a pathing repair from request JSON.")
    parser.add_argument("--released-cli", action="store_true", help="Skip operations added after the release.")
    parser.add_argument("--editor-api-exe", type=Path,
                        help="Also test the native editor session (off screen, it never takes the focus).")
    parser.add_argument("--editor-only", action="store_true", help="Only the native editor session test.")
    args = parser.parse_args()
    if not args.editor_only:
        asyncio.run(run(args.cli.resolve(), args.install, args.released_cli))

    if args.repair_request:
        asyncio.run(run_pathing_repair(args.cli.resolve(), args.install, args.repair_request.resolve()))
    if args.editor_api_exe:
        asyncio.run(run_editor(args.cli.resolve(), args.install, args.editor_api_exe.resolve()))
