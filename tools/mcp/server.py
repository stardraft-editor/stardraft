"""Local StarDraft MCP server backed by one headless StarDraft session."""

import argparse
import asyncio
import base64
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import anyio
from filelock import AsyncFileLock
from mcp.server import Server
from mcp.server.stdio import stdio_server
from mcp.types import CallToolResult, ImageContent, TextContent

from catalog import COMMANDS
from editor_api import DOWNLOAD, EDITOR_TOOLS, SEARCH, EditorSession, fetch_map, map_path, publish_map, search_maps

from pathing_repair import REPAIR, run_repair


class StarDraftError(Exception):
    """The CLI could not provide a complete response."""


class StarDraft:
    def __init__(self, executable: str, workspace: Path, install: str | None):
        self.executable = executable
        self.workspace = workspace
        self.install = install
        self.process: asyncio.subprocess.Process | None = None
        self.lock = asyncio.Lock()
        user = f"-{os.getuid()}" if hasattr(os, "getuid") else ""
        self.file_lock = AsyncFileLock(Path(tempfile.gettempdir()) / f"stardraft-mcp{user}.lock")

    async def close(self):
        process, self.process = self.process, None
        if process is None:
            return
        if process.stdin is not None:
            process.stdin.close()
        try:
            # Let the CLI finish its current disk operation before stopping it.
            await asyncio.wait_for(process.communicate(), timeout=5)
        except asyncio.TimeoutError:
            if process.returncode is None:
                process.kill()
            await process.communicate()

    async def request(self, name: str, arguments: dict, *, staged_scenario: Path | None = None) -> dict:
        request = COMMANDS[name].request(arguments, self.install)
        if staged_scenario is not None:
            request["argv"].insert(1, f"--stage={staged_scenario}")
        async with self.lock:
            # A cancelled MCP call still needs to read its own reply before
            # releasing the lock. Otherwise the next call receives that reply.
            async with self.file_lock:
                with anyio.CancelScope(shield=True):
                    return await self.exchange(request)

    async def exchange(self, request: dict) -> dict:
        data = (json.dumps(request, ensure_ascii=False, allow_nan=False) + "\n").encode("utf-8")
        try:
            if self.process is None or self.process.returncode is not None:
                self.process = await asyncio.create_subprocess_exec(
                    self.executable, "serve", cwd=self.workspace,
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                    creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
                    limit=64 * 1024 * 1024,
                )
            self.process.stdin.write(data)
            await self.process.stdin.drain()
            reply = await self.process.stdout.readline()
            if not reply.endswith(b"\n"):
                raise StarDraftError("stardraft-cli exited before returning a complete reply.")
            result = json.loads(reply)
            if not isinstance(result, dict) or type(result.get("ok")) is not bool:
                raise StarDraftError("stardraft-cli returned an invalid response.")
            return result
        except (OSError, ValueError, StarDraftError) as error:
            await self.close()
            raise StarDraftError(
                f"StarDraft request failed. Check the target before retrying an edit. {error}"
            ) from error


def tool_result(result: dict, image: bytes | None = None, *, images: tuple[bytes, ...] = ()) -> CallToolResult:
    content = [TextContent(type="text", text=json.dumps(result, ensure_ascii=False))]
    for png in ((image,) if image is not None else ()) + images:
        content.append(ImageContent(type="image", mimeType="image/png",
                                    data=base64.b64encode(png).decode("ascii")))
    return CallToolResult(content=content, structuredContent=result, isError=not result["ok"])


async def render(backend: StarDraft, arguments: dict) -> CallToolResult:
    with tempfile.TemporaryDirectory(prefix="stardraft-render-") as directory:
        keep = arguments.get("out")
        path = backend.workspace / keep if keep else Path(directory) / "map.png"
        result = await backend.request("map_render", {**arguments, "out": str(path)})
        if not result["ok"]:
            return tool_result(result)
        if not keep:
            result.pop("file", None)
        return tool_result(result, path.read_bytes())


async def download_map(backend: StarDraft, arguments: dict) -> dict:
    path = map_path(backend.workspace, arguments["map"])
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".stardraft-download-", dir=path.parent) as directory:
        staged = Path(directory) / path.name
        size, source = await anyio.to_thread.run_sync(
            fetch_map, staged, arguments.get("url"), arguments.get("archive_id"),
        )
        validation = await backend.request("map_get", {"map": str(staged), "parts": ["summary"]})
        if not validation["ok"]:
            return {"ok": False, "error": f"StarDraft could not read the downloaded map: {validation['error']}"}
        reused = await anyio.to_thread.run_sync(publish_map, staged, path)
        return {"ok": True, "map": str(path), "bytes": size, "reused": reused,
                "source": source, "summary": validation["summary"]}


async def live_map_query(backend: StarDraft, editor: EditorSession, name: str, arguments: dict) -> dict:
    applying = name == "editor_map_apply"
    with tempfile.TemporaryDirectory(prefix="stardraft-live-map-") as directory:
        snapshot = str(Path(directory) / "snapshot.scx")
        target = {"path": snapshot, "editable": applying, "expect": arguments.get("expect")}
        state = await editor.request("editor_map_snapshot", target)
        if not state["ok"]:
            return state
        if not applying:
            result = await backend.request("map_get", {**arguments, "map": snapshot})
            if result["ok"]:
                result.update(map=state["map"], revision=state["revision"], modified=state["modified"])
            return result
        opened = await backend.request("map_open", {"map": snapshot})
        if not opened["ok"]:
            return opened
        staged = Path(directory) / "edited.chk"
        edit = {key: value for key, value in arguments.items() if key != "expect"}
        result = await backend.request("map_apply", {**edit, "map": snapshot}, staged_scenario=staged)
        if not result["ok"]:
            return result
        protection = result.pop("protection", None)
        if protection is None:
            return {"ok": False, "error": "The configured CLI does not support preparing a live map batch."}
        if result["changed"] and not result["dry_run"]:
            state = await editor.request("editor_map_commit", {
                "path": str(staged), "expect": state["revision"], "protection": protection,
            })
            if not state["ok"]:
                return state
        return {**result, "map": state["map"], "revision": state["revision"], "modified": state["modified"]}


async def live_map_render(backend: StarDraft, editor: EditorSession, arguments: dict) -> CallToolResult:
    keep = (backend.workspace / arguments["out"]).resolve() if "out" in arguments else None
    if keep is not None and keep.suffix.lower() != ".png":
        raise ValueError("Choose a .png output file.")
    if keep is not None:
        keep.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="stardraft-live-render-", dir=keep.parent if keep else None) as directory:
        path = Path(directory) / "render.png"
        request = {key: value for key, value in arguments.items() if key != "out"}
        result = await editor.request("editor_map_render", {**request, "path": str(path)})
        if not result["ok"]:
            return tool_result(result)
        if keep is not None:
            await anyio.to_thread.run_sync(publish_map, path, keep)
            result["file"] = str(keep)
        return tool_result(result, path.read_bytes())


def make_server(backend: StarDraft, editor_pid: int | None, editor_exe: Path | None,
                editor_api: EditorSession | None = None) -> Server:
    editor = None
    live_tools = {}
    if editor_pid or editor_exe:
        from live_windows import LiveEditor, TOOLS, find_editor

        live_tools = TOOLS
        if editor_pid:
            editor = LiveEditor(editor_pid)
    server = Server(
        "stardraft", version="0.3.0",
        instructions=(
            "Use map_open before map_apply. Inspect with map_get and map_status, "
            "then use map_apply with expect and map_save to commit. Relative paths "
            "are resolved from the configured workspace. Edits use a headless working "
            "copy. Use map_search to find a map by name and map_download to save it "
            "from the archive or a direct URL. Use editor_map_open to open the saved "
            "map and editor_state to inspect it. Use editor_map_get, editor_map_apply, "
            "editor_map_render, and editor_map_save to work on the live map, including "
            "unsaved work. Discover editor settings and actions with editor_commands, "
            "and set the live camera with editor_view. editor_mining_open configures Mining Lab. "
            "Use map_repair_pathing for starting-base region repairs and show both returned handoff images inline."
        ),
    )

    @server.list_tools()
    async def list_tools():
        native_editor_tools = EDITOR_TOOLS.values() if editor_api else ()
        return [SEARCH, DOWNLOAD, REPAIR, *(command.tool for command in COMMANDS.values()),
                *native_editor_tools, *live_tools.values()]

    @server.call_tool()
    async def call_tool(name: str, arguments: dict):
        nonlocal editor
        try:
            if name == SEARCH.name:
                return tool_result(await anyio.to_thread.run_sync(
                    search_maps, arguments["query"], arguments.get("offset", 0), arguments.get("limit", 50),
                ))
            if name == DOWNLOAD.name:
                return tool_result(await download_map(backend, arguments))
            if editor_api and name in EDITOR_TOOLS:
                with anyio.CancelScope(shield=True):
                    if name in {"editor_map_get", "editor_map_apply"}:
                        return tool_result(await live_map_query(backend, editor_api, name, arguments))
                    if name == "editor_map_render":
                        return await live_map_render(backend, editor_api, arguments)
                    return tool_result(await editor_api.request(name, arguments))
            if name in live_tools:
                async with backend.file_lock:
                    if editor_exe and (editor is None or not editor.alive()):
                        editor = find_editor(editor_exe)
                    result, image = await anyio.to_thread.run_sync(editor.run, name, arguments)
                    return tool_result(result, image)
            if name == REPAIR.name:
                result, images = await run_repair(backend, arguments)
                return tool_result(result, images=tuple(images))
            if name == "map_render":
                return await render(backend, arguments)
            if name in COMMANDS:
                return tool_result(await backend.request(name, arguments))
            raise ValueError(f"Unknown StarDraft tool: {name}")
        except (StarDraftError, OSError, ValueError) as error:
            return tool_result({"ok": False, "error": str(error)})

    return server


async def serve(server: Server, backend: StarDraft, editor_api: EditorSession | None):
    try:
        async with stdio_server() as (incoming, outgoing):
            await server.run(incoming, outgoing, server.create_initialization_options())
    finally:
        if editor_api:
            editor_api.close()
        await backend.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", default=os.environ.get("STARDRAFT_CLI", "stardraft-cli"),
                        help="Path to stardraft-cli (default: STARDRAFT_CLI or PATH).")
    parser.add_argument("--workspace", type=Path, default=Path.cwd(),
                        help="Directory used to resolve relative map and project paths.")
    parser.add_argument("--install", type=Path, help="Override the StarCraft game data directory.")
    live = parser.add_mutually_exclusive_group()
    live.add_argument("--editor-pid", type=int, help="Enable Windows UI tools for this running StarDraft process.")
    live.add_argument("--editor-exe", type=Path, help="Enable Windows UI tools for this StarDraft executable.")
    parser.add_argument("--editor-api-exe", type=Path,
                        help="StarDraft build with --mcp-session support for native editor operations.")
    args = parser.parse_args()
    if (args.editor_pid is not None or args.editor_exe) and os.name != "nt":
        parser.error("Live editor tools require Windows.")
    if args.editor_pid is not None and args.editor_pid <= 0:
        parser.error("--editor-pid must be a positive PID.")
    editor_exe = args.editor_exe.resolve() if args.editor_exe else None
    if editor_exe and not editor_exe.is_file():
        parser.error(f"Cannot find the StarDraft editor at {editor_exe}.")
    executable = shutil.which(args.cli)
    if executable is None and Path(args.cli).is_file():
        executable = args.cli
    if executable is None:
        parser.error(f"Cannot find {args.cli!r}. Pass --cli with the path to stardraft-cli.")
    workspace = args.workspace.resolve()
    if not workspace.is_dir():
        parser.error(f"Workspace directory does not exist: {workspace}")
    install = str(args.install.resolve()) if args.install else None
    backend = StarDraft(str(Path(executable).resolve()), workspace, install)
    api_exe = args.editor_api_exe.resolve() if args.editor_api_exe else None
    if api_exe and not api_exe.is_file():
        parser.error(f"Cannot find the native MCP editor at {api_exe}.")
    editor_api = EditorSession(api_exe, workspace, install) if api_exe else None
    try:
        server = make_server(backend, args.editor_pid, editor_exe, editor_api)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    asyncio.run(serve(server, backend, editor_api))


if __name__ == "__main__":
    main()
