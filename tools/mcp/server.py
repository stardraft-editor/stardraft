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
from editor_api import (DOWNLOAD, EDITOR_TOOLS, SEARCH, EditorSession, confine, fetch_map, map_path, publish_map,
                        search_maps)

from pathing_repair import REPAIR, run_repair


class StarDraftError(Exception):
    """The CLI could not provide a complete response."""


# The arguments that name files or folders: an agent's value must be inside the workspace (editor_api.confine).
PATH_ARGUMENTS = {"map", "out", "to", "file", "folder", "project", "campaign", "build"}
# Arguments that the CLI reads from the campaign's folder (campaign_new's source and output) or from the working folder
# (dynamic_compile's source): checked inside the workspace from there, and given as the agent wrote them.
RELATIVE_ARGUMENTS = {"source", "output"}
# Tools that run code from the files they read (euddraft runs a project's Python plugins): only with --allow-build.
CODE_TOOLS = {"project_build"}


# The operations whose fields name files or folders on disk (stardraft-cli's map, project and campaign ops).
OP_PATHS = {
    "copy_players": ("from",),            # map: the players of another map
    "link_script": ("path",),             # project: a script file
    "set_output": ("path",),              # project: the output map
    "add_map": ("file",),                 # campaign: a map file
}
# Fields that the CLI reads from the project's or the campaign's folder: checked from there and kept as written.
OP_RELATIVE = {
    "add_script": ("path",),              # project: a new script section (a path from the project's folder)
    "set_section": ("section",),          # project: a section's lines (a new name is a new script)
    "set_output": ("folder",),            # campaign: the output folder
}


def folder_of(value: str | None, workspace: Path) -> Path:
    """The folder that a project or campaign argument names (its folder, or the folder of its file)."""
    if value is None:
        return workspace
    path = Path(value)
    return path.parent if path.is_file() or path.suffix.lower() in {".json", ".stardraft"} else path


def confine_from(workspace: Path, base: Path, value) -> str:
    """`value` (relative to `base`, or absolute) must be inside the workspace; gives it as written when relative."""
    if not isinstance(value, str) or not value:
        raise ValueError("A path must be text.")
    confine(workspace, str(Path(base) / value))
    return value if not Path(value).is_absolute() and not Path(value).drive else str(confine(workspace, value))


def confined_ops(workspace: Path, ops, base: Path):
    """The operations with each file field inside the workspace. A project's script section and a campaign's output
    folder are paths from the project's or campaign's folder (`base`): they must stay inside the workspace too."""
    if not isinstance(ops, list):
        raise ValueError("ops must be a list of operations.")
    out = []
    for op in ops:
        if not isinstance(op, dict):
            raise ValueError("Each operation must be an object.")
        op = dict(op)
        for key in OP_PATHS.get(op.get("op"), ()):
            if key in op:
                op[key] = str(confine(workspace, op[key]))
        for key in OP_RELATIVE.get(op.get("op"), ()):
            if key in op:
                op[key] = confine_from(workspace, base, op[key])
        out.append(op)
    return out


def confined(workspace: Path, arguments: dict) -> dict:
    """The arguments with each path made absolute inside the workspace (ValueError for one outside it)."""
    out = dict(arguments)
    for key in PATH_ARGUMENTS & out.keys():
        out[key] = str(confine(workspace, out[key]))
    base = folder_of(out.get("project") or out.get("campaign") or (out.get("folder") if "name" in out else None), workspace)
    for key in RELATIVE_ARGUMENTS & out.keys():
        out[key] = confine_from(workspace, base, out[key])
    if "ops" in out:
        out["ops"] = confined_ops(workspace, out["ops"], base)
    return out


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

    async def request(self, name: str, arguments: dict, *, staged_scenario: Path | None = None,
                      trusted: bool = False) -> dict:
        # (an agent's arguments: their paths inside the workspace; trusted: the server's own temporary files)
        request = COMMANDS[name].request(arguments if trusted else confined(self.workspace, arguments), self.install)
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
        path = confine(backend.workspace, keep) if keep else Path(directory) / "map.png"
        if path.suffix.lower() != ".png":
            raise ValueError("Choose a .png output file.")
        arguments = {**confined(backend.workspace, {k: v for k, v in arguments.items() if k != "out"}), "out": str(path)}
        result = await backend.request("map_render", arguments, trusted=True)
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
        validation = await backend.request("map_get", {"map": str(staged), "parts": ["summary"]}, trusted=True)
        if not validation["ok"]:
            return {"ok": False, "error": f"StarDraft could not read the downloaded map: {validation['error']}"}
        reused = await anyio.to_thread.run_sync(publish_map, staged, path)
        return {"ok": True, "map": str(path), "bytes": size, "reused": reused,
                "source": source, "summary": validation["summary"]}


async def live_map_query(backend: StarDraft, editor: EditorSession, name: str, arguments: dict) -> dict:
    applying = name == "editor_map_apply"
    # (the agent's arguments: their paths, also in the operations, inside the workspace; the snapshot and the staged
    # file are the server's own, in the editor's session folder)
    arguments = confined(backend.workspace, arguments)
    folder = await editor.folder()  # (the editor reads and writes only in its session folder)
    with tempfile.TemporaryDirectory(prefix="live-", dir=folder) as directory:
        snapshot = str(Path(directory) / "snapshot.scx")
        target = {"path": snapshot, "editable": applying, "expect": arguments.get("expect")}
        state = await editor.request("editor_map_snapshot", target)
        if not state["ok"]:
            return state
        if not applying:
            result = await backend.request("map_get", {**arguments, "map": snapshot}, trusted=True)
            if result["ok"]:
                result.update(map=state["map"], revision=state["revision"], modified=state["modified"])
            return result
        opened = await backend.request("map_open", {"map": snapshot}, trusted=True)
        if not opened["ok"]:
            return opened
        staged = Path(directory) / "edited.chk"
        edit = {key: value for key, value in arguments.items() if key != "expect"}
        result = await backend.request("map_apply", {**edit, "map": snapshot}, staged_scenario=staged, trusted=True)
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
    keep = confine(backend.workspace, arguments["out"]) if "out" in arguments else None
    if keep is not None and keep.suffix.lower() != ".png":
        raise ValueError("Choose a .png output file.")
    if keep is not None:
        keep.parent.mkdir(parents=True, exist_ok=True)
    folder = await editor.folder()
    with tempfile.TemporaryDirectory(prefix="render-", dir=folder) as directory:
        path = Path(directory) / "render.png"
        request = {key: value for key, value in arguments.items() if key != "out"}
        result = await editor.request("editor_map_render", {**request, "path": str(path)})
        if not result["ok"]:
            return tool_result(result)
        if keep is not None:
            await anyio.to_thread.run_sync(publish_map, path, keep)
            result["file"] = str(keep)
        return tool_result(result, path.read_bytes())


def make_server(backend: StarDraft, editor_api: EditorSession | None = None, *, allow_build: bool = False) -> Server:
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
        return [SEARCH, DOWNLOAD, REPAIR, *(command.tool for name, command in COMMANDS.items()
                                            if allow_build or name not in CODE_TOOLS), *native_editor_tools]

    @server.call_tool()
    async def call_tool(name: str, arguments: dict):
        try:
            if not isinstance(arguments, dict):
                raise ValueError("The tool's arguments must be an object.")
            if name in CODE_TOOLS and not allow_build:
                raise ValueError(f"{name} runs code from the project; start the server with --allow-build to use it.")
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
    parser.add_argument("--editor-api-exe", type=Path,
                        help="StarDraft build with --mcp-session support for native editor operations.")
    parser.add_argument("--allow-build", action="store_true",
                        help="Offer project_build, which runs euddraft and the project's plugins (code from the project).")
    parser.add_argument("--editor-arg", action="append", default=[],
                        help="An extra argument for the managed editor (tests: --noactivate).")
    args = parser.parse_args()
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
    editor_api = EditorSession(api_exe, workspace, install, tuple(args.editor_arg)) if api_exe else None
    try:
        server = make_server(backend, editor_api, allow_build=args.allow_build)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    asyncio.run(serve(server, backend, editor_api))


if __name__ == "__main__":
    main()
