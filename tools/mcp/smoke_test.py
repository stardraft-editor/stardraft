"""Test the MCP server of stardraft-cli (`stardraft-cli mcp`) through the MCP Python client (requirements.txt)."""

import argparse
import asyncio
import base64
from datetime import timedelta
import hashlib
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import tempfile

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client


def server_parameters(executable: Path, install: Path | None, workspace: Path, *more: str) -> StdioServerParameters:
    args = ["mcp", "--workspace", str(workspace), *more]
    if install:
        args.extend(["--install", str(install)])
    return StdioServerParameters(command=str(executable), args=args)


def run_protocol(executable: Path):
    """The protocol itself: broken messages, unknown methods, arguments that do not fit, a ping and a cancel."""
    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-protocol-") as directory:
        def call(id, name, arguments):
            return json.dumps({"jsonrpc": "2.0", "id": id, "method": "tools/call", "params": {"name": name, "arguments": arguments}})
        lines = [
            "not json", "[1, 2]", "{\"jsonrpc\": \"2.0\", \"id\": 1}", "[" * 100000,
            json.dumps({"jsonrpc": "2.0", "id": "a", "method": "initialize", "params": {"protocolVersion": "2025-03-26"}}),
            json.dumps({"jsonrpc": "2.0", "method": "notifications/initialized"}),
            json.dumps({"jsonrpc": "2.0", "id": 2, "method": "ping"}),
            json.dumps({"jsonrpc": "2.0", "id": 3, "method": "resources/list"}),
            json.dumps({"jsonrpc": "2.0", "id": 4, "method": "tools/list"}),
            call(5, "map_status", {}), call(6, "map_status", {"map": "a.scx", "other": 1}), call(7, "map_status", {"map": 5}),
            call(8, "map_render", {"map": "a.scx", "area": [0, 0, 1, 1], "center": [0, 0]}), call(9, "map_download", {"map": "a.scx"}),
            call(10, "no_such_tool", {}), call(11, "project_build", {"project": "p"}),
            '{"jsonrpc":"2.0","id":12,"method":"tools/call","params":{"name":"map_status","arguments":{"map":"a.scx","map":"../b.scx"}}}',
            call(13, "map_status", {"map": "a\u0000.scx"}), call(14, "map_operations", {}), call(15, "feedback_preview", {"text": "\U0001F600 \u00e9"}),
        ]
        done = subprocess.run([str(executable), "mcp", "--workspace", directory, "--no-editor"], input="\n".join(lines).encode() + b"\n",
                              stdout=subprocess.PIPE, timeout=120)
        assert done.returncode == 0, done.returncode
        replies = [json.loads(line) for line in done.stdout.decode("utf-8").splitlines()]
        by_id = {r["id"]: r for r in replies if r["id"] is not None}
        assert sum(r["id"] is None and "error" in r for r in replies) == 3 and by_id[1]["error"]["code"] == -32600, replies[:5]
        assert by_id["a"]["result"]["protocolVersion"] == "2025-03-26" and by_id[2]["result"] == {}
        assert by_id[3]["error"]["code"] == -32601
        names = [t["name"] for t in by_id[4]["result"]["tools"]]
        assert "map_get" in names and "project_build" not in names and not any(n.startswith("editor_") for n in names)
        assert not any({"cli", "editor"} & t.keys() for t in by_id[4]["result"]["tools"])
        for i in range(5, 14):
            assert by_id[i]["result"]["isError"], by_id[i]
        assert not by_id[14]["result"]["isError"]
        assert "\U0001F600 \u00e9" in by_id[15]["result"]["structuredContent"]["body"]
    print("StarDraft MCP protocol test passed")


async def run(executable: Path, install: Path | None, released_cli: bool):
    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-test-") as directory:
        workspace = Path(directory)
        params = server_parameters(executable, install, workspace, "--no-editor")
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
                # (a working folder that names a map elsewhere, and a link that leads out)
                (workspace / "planted.work").mkdir()
                (workspace / "planted.work" / "work.json").write_text(json.dumps({
                    "version": 1, "source": outside, "step": 0, "next_change": 2, "saved_change": 1, "stamp": "",
                    "steps": [{"change": 1, "what": "open"}]}), encoding="utf-8")
                # (a map copied with its working folder, which is of the map at the old place)
                old = Path(directory).parent / (Path(directory).name + "-old.scx")
                shutil.copy(workspace / m, old)
                before_old = old.read_bytes()
                shutil.copy(workspace / m, workspace / "moved.scx")
                shutil.copytree(workspace / (m + ".work"), workspace / "moved.scx.work")
                work = json.loads((workspace / "moved.scx.work" / "work.json").read_text(encoding="utf-8"))
                work["source"] = str(old)
                (workspace / "moved.scx.work" / "work.json").write_text(json.dumps(work), encoding="utf-8")
                if os.name == "nt":
                    subprocess.run(["cmd", "/c", "mklink", "/J", str(workspace / "link"), str(Path(__file__).parent)],
                                   check=True, stdout=subprocess.DEVNULL)
                else:
                    (workspace / "link").symlink_to(Path(__file__).parent)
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
                    ("map_download", {"url": "https://[::1]/map.scx", "map": "local3.scx"}),
                    ("map_download", {"url": "https://2130706433/map.scx", "map": "local4.scx"}),
                    ("map_download", {"url": "https://169.254.169.254/map.scx", "map": "local5.scx"}),
                    ("map_download", {"url": "https://example.com\\@127.0.0.1/map.scx", "map": "local6.scx"}),
                    ("map_save", {"map": "moved.scx", "anyway": True, "force": True}),
                    ("map_get", {"map": "moved.scx"}),
                    ("map_close", {"map": "moved.scx", "discard": True}),
                    ("map_get", {"map": "planted.work"}),
                    ("map_save", {"map": "planted", "anyway": True}),
                    ("map_get", {"map": "link/outside.scx"}),
                    ("map_new", {"map": "link/new.scx"}),
                    ("map_new", {"map": "nul.scx" if os.name == "nt" else "../nul.scx"}),
                ):
                    reply = await session.call_tool(name, arguments)
                    assert reply.isError, (name, arguments, reply)
                assert old.read_bytes() == before_old
                old.unlink()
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
                           {"op": "add_script", "path": "../../../escape.eps"},
                           {"op": "set_plugin", "section": "//127.0.0.1/share/x.eps"},
                           {"op": "set_plugin", "section": outside[:-3] + ".eps"},
                           {"op": "set_section", "section": "MSQC", "lines": ["a : b", " [//127.0.0.1/share/x.eps]"]},
                           {"op": "set_section", "section": "MSQC", "lines": ["a : b\n[C:/x.eps]"]},
                           {"op": "set_section", "section": "MSQC\n[C:/x.eps", "lines": ["a : b"]},
                           {"op": "set_section", "section": "main", "lines": ["input : " + outside]},
                           {"op": "set_section", "section": "main", "lines": ["output: ../../../x.scx"]}):
                    await call("project_apply", expect_error=True, project=project, ops=[op])
                await data("project_apply", project=project, ops=[{"op": "add_script", "path": "inside.eps"}])
                await data("campaign_new", folder="camp2", name="Rel", source="src", output="out")
                assert (workspace / "camp2" / "src").is_dir() and not (workspace / "src").exists()
                await data("campaign_apply", campaign="camp2", ops=[{"op": "set_output", "folder": "build"}])
                assert (await data("campaign_get", campaign="camp2"))["output"].replace("\\", "/").endswith("camp2/build")
                await call("campaign_apply", expect_error=True, campaign="camp2", ops=[{"op": "set_output", "folder": "../../x"}])
                refused = await call("campaign_apply", expect_error=True, campaign="camp2",
                                     ops=[{"op": "add_decision", "name": "D", "map": "//127.0.0.1/share/x.scx", "outcomes": ["A", "B"]}])
                assert "Network" in refused.structuredContent["error"]
                await call("project_new", expect_error=True, folder="projects", name="..", map=m)
                await data("campaign_new", folder="campaign", name="Smoke")
                campaign = await data("campaign_apply", campaign="campaign", ops=[{"op": "add_map", "file": m}])
                assert len(campaign["maps"]) == 1
                await data("campaign_build", campaign="campaign", check=True)
                (workspace / "link").rmdir() if os.name == "nt" else (workspace / "link").unlink()
    print(f"StarDraft MCP smoke test passed ({len(tools)} tools discovered)")


async def run_pathing_repair(executable: Path, install: Path | None, request_path: Path):
    repair = json.loads(request_path.read_text(encoding="utf-8-sig"))
    source = (request_path.parent / repair["map"]).resolve()
    source_digest = hashlib.sha256(source.read_bytes()).digest()
    with tempfile.TemporaryDirectory(prefix="stardraft-mcp-repair-test-") as directory:
        workspace = Path(directory)
        params = server_parameters(executable, install, workspace, "--no-editor")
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

        extra = ["--noactivate", "--size", "640x400", "--settings", str(settings)]
        params = server_parameters(executable, install, workspace, "--editor", str(editor_exe), "--close-editor",
                                   "--editor-args", json.dumps(extra))
        async with stdio_client(params) as (read, write):
            async with ClientSession(read, write) as session:
                await session.initialize()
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

        # The session's own files: requests with a wrong key, paths outside the session folder, and broken requests are
        # refused, and the session keeps answering.
        folder = root / "session"
        folder.mkdir()
        key = secrets.token_hex(32)
        editor = subprocess.Popen(
            [str(editor_exe), "--mcp-session", str(folder), *extra, *(["--install", str(install)] if install else [])],
            env={**env, "STARDRAFT_MCP_KEY": key, "STARDRAFT_MCP_ROOT": str(workspace.resolve())},
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

        async def wait_json(path: Path, seconds: int) -> dict:
            for _ in range(seconds * 20):
                try:
                    return json.loads(path.read_text(encoding="utf-8"))
                except (FileNotFoundError, PermissionError):
                    assert editor.poll() is None, editor.returncode
                    await asyncio.sleep(0.05)
            raise TimeoutError(path)

        async def raw(text: str | bytes) -> dict:
            staging = folder / "request.tmp"
            staging.write_bytes(text if isinstance(text, bytes) else text.encode())
            staging.replace(folder / "request.json")
            reply = await wait_json(folder / "response.json", 45)
            (folder / "response.json").unlink()
            return reply

        try:
            assert (await wait_json(folder / "ready.json", 30))["protocol"] == 3
            opened = await raw(json.dumps({"command": "editor_map_open", "map": str(workspace / "live.scx"), "key": key}))
            assert opened["ok"], opened
            revision = (await raw(json.dumps({"command": "editor_state", "key": key})))["revision"]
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
                {"command": "editor_map_save", "path": "\\\\server\\share\\x.scx", "expect": revision, "key": key},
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
            (folder / "request.json").write_text(json.dumps({"command": "editor_state", "key": key}), encoding="utf-8")
            await asyncio.sleep(1.5)
            assert not (folder / "response.json").exists(), "the session answered after wrong keys"
            assert editor.poll() is None
        finally:
            if editor.poll() is None:
                editor.terminate()
                editor.wait(timeout=10)
        assert settings.read_bytes() == before_settings, "the managed editor changed its settings file"
        recent = [p for p in root.iterdir() if p.name not in {"workspace", "refused", "session", "settings.json", "outside.scx"}]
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
        run_protocol(args.cli.resolve())
        asyncio.run(run(args.cli.resolve(), args.install, args.released_cli))

    if args.repair_request:
        asyncio.run(run_pathing_repair(args.cli.resolve(), args.install, args.repair_request.resolve()))
    if args.editor_api_exe:
        asyncio.run(run_editor(args.cli.resolve(), args.install, args.editor_api_exe.resolve()))
