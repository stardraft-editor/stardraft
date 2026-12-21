"""MCP tools for the native editor session and downloading map files."""

import asyncio
import filecmp
import hashlib
import json
import re
from pathlib import Path
import subprocess
import tempfile
from urllib.parse import quote, urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener

from mcp.types import Tool, ToolAnnotations

from catalog import FLAG, GAS_WORKERS, STRING, described, enum


MAP = described(STRING, "Local .scm, .scx or .chk path, relative to the workspace or absolute.")
MAP_SUFFIXES = {".scm", ".scx", ".chk"}
MAX_MAP_BYTES = 64 * 1024 * 1024
ARCHIVE = "https://scmscx.com"


def tool(name, description, properties, required=(), *, read_only=False, **schema):
    return Tool(
        name=name, description=description,
        inputSchema={
            "type": "object", "properties": properties, "required": list(required),
            "additionalProperties": False, **schema,
        },
        annotations=ToolAnnotations(readOnlyHint=read_only, destructiveHint=False),
    )


SEARCH = tool(
    "map_search", "Search the SCMSCX archive by scenario name or filename. Returns distinct maps "
    "with their archive IDs and known filenames. Pass an archive ID to map_download.",
    {"query": {**STRING, "maxLength": 200}, "offset": {"type": "integer", "minimum": 0},
     "limit": {"type": "integer", "minimum": 1, "maximum": 100}},
    ("query",), read_only=True,
)
DOWNLOAD = tool(
    "map_download", "Download a StarCraft map using an archive ID from map_search or a direct HTTPS URL. "
    "StarDraft validates the file before saving. An identical existing file is reused.",
    {"url": described(STRING, "Direct HTTPS map download URL."),
     "archive_id": {"type": "string", "pattern": "^[A-Za-z0-9]{8}$"}, "map": MAP}, ("map",),
    oneOf=[{"required": ["url"]}, {"required": ["archive_id"]}],
)
EDITOR_TOOLS = {entry.name: entry for entry in (
    tool("editor_map_open", "Open or activate a map in the managed StarDraft editor through its native API. "
         "Starts the editor when needed. Returns the active map and its start locations in map pixels.",
         {"map": MAP}, ("map",)),
    tool("editor_mining_open", "Open Mining Lab for the active map and select one player start and race. "
         "Use editor_map_open first. The default opens the lab at frame zero, ready to play.",
         {"map": MAP, "player": {"type": "integer", "minimum": 1, "maximum": 8},
          "race": enum("zerg", "terran", "protoss", "map"),
          "gas": described(FLAG, "Enable gas mining. Defaults to the current editor setting."),
          "gas_workers": described(GAS_WORKERS, "Workers per gas source. Enables gas mining if gas is omitted."),
          "play": described(FLAG, "Start playback immediately. Defaults to false.")},
         ("map", "player", "race")),
    tool("editor_state", "Read the managed StarDraft editor's active map, starts and Mining Lab state. "
         "Starts the editor when needed.", {}),
)}


def map_path(workspace: Path, value: str) -> Path:
    path = (workspace / value).resolve()
    if path.suffix.lower() not in MAP_SUFFIXES:
        raise ValueError("Use a .scm, .scx or .chk map path.")
    return path


def require_https(url: str):
    target = urlsplit(url)
    if target.scheme != "https" or not target.hostname or target.username is not None:
        raise ValueError("Use a direct HTTPS URL without embedded credentials.")


class HttpsRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        require_https(newurl)
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def https_get(url: str, accept: str):
    require_https(url)
    opener = build_opener(HttpsRedirect())
    request = Request(url, headers={"User-Agent": "StarDraft-MCP/0.2", "Accept": accept})
    return opener.open(request, timeout=30)


def archive_json(path: str) -> dict:
    with https_get(ARCHIVE + path, "application/json") as source:
        payload = source.read(2 * 1024 * 1024 + 1)
    if len(payload) > 2 * 1024 * 1024:
        raise ValueError("The SCMSCX response is too large.")
    data = json.loads(payload)
    if not isinstance(data, dict):
        raise ValueError("SCMSCX returned invalid map data.")
    return data


def search_maps(query: str, offset: int = 0, limit: int = 50) -> dict:
    query = query.strip()
    if not query:
        raise ValueError("Enter a map name or filename.")
    data = archive_json(f"/api/uiv2/search/{quote(query, safe='')}?sort=relevancy&offset={offset}")
    rows = data.get("maps")
    if not isinstance(rows, list):
        raise ValueError("SCMSCX returned invalid search results.")
    matches = {}
    for row in rows:
        archive_id = row.get("id")
        if not isinstance(archive_id, str) or not re.fullmatch(r"[A-Za-z0-9]{8}", archive_id):
            continue
        name = "".join(c for c in (row.get("scenario_name") or "") if c >= " ").strip()
        match = matches.setdefault(archive_id, {
            "archive_id": archive_id, "name": name, "filenames": [], "source": f"{ARCHIVE}/map/{archive_id}",
        })
        filename = row.get("filename")
        if filename and filename not in match["filenames"]:
            match["filenames"].append(filename)
    def title_key(name: str) -> str:
        name = re.sub(r"^\(\d+\)\s*|\.(scx|scm|chk)$", "", name.casefold())
        return "".join(c for c in name if c.isalnum())

    wanted = title_key(query)
    results = sorted(matches.values(), key=lambda row: all(
        title_key(name) != wanted for name in (row["name"], *row["filenames"])
    ))
    total = data.get("total_results")
    next_offset = offset + len(rows) if type(total) is int and offset + len(rows) < total else None
    return {"ok": True, "results": results[:limit], "total_rows": total, "next_offset": next_offset}


def fetch_map(staged: Path, url: str | None = None, archive_id: str | None = None) -> tuple[int, str]:
    expected = None
    if archive_id:
        if not re.fullmatch(r"[A-Za-z0-9]{8}", archive_id):
            raise ValueError("Invalid SCMSCX map ID.")
        data = archive_json(f"/api/uiv2/map_info/{archive_id}")
        expected = (data.get("meta") or {}).get("mpq_hash", "")
        if not re.fullmatch(r"[a-f0-9]{64}", expected):
            raise ValueError("SCMSCX has no downloadable file for this map ID.")
        url = f"{ARCHIVE}/api/maps/{expected}"
    digest = hashlib.sha256()
    with https_get(url, "application/octet-stream, */*") as source, staged.open("wb") as target:
        size = 0
        while chunk := source.read(64 * 1024):
            size += len(chunk)
            if size > MAX_MAP_BYTES:
                raise ValueError("The map download exceeds 64 MiB.")
            target.write(chunk)
            digest.update(chunk)
    if expected and digest.hexdigest() != expected:
        raise ValueError("The file did not match the SCMSCX archive checksum.")
    return size, f"{ARCHIVE}/map/{archive_id}" if archive_id else url


def publish_map(staged: Path, path: Path) -> bool:
    try:
        path.hardlink_to(staged)
        return False
    except FileExistsError:
        if path.is_file() and filecmp.cmp(staged, path, shallow=False):
            return True
        raise ValueError(f"A different file already exists at {path}.")


class EditorSession:
    def __init__(self, executable: Path, workspace: Path, install: str | None):
        self.executable = executable
        self.workspace = workspace
        self.install = install
        self.lock = asyncio.Lock()
        self.process: subprocess.Popen | None = None
        self.directory: tempfile.TemporaryDirectory | None = None
        self.pending = False

    def close(self):
        # The editor and its open tabs remain available to the user.
        if self.directory is not None:
            self.directory.cleanup()
            self.directory = None
        self.pending = False

    async def wait_json(self, path: Path, timeout: int) -> dict:
        loop = asyncio.get_running_loop()
        deadline = loop.time() + timeout
        while True:
            try:
                return json.loads(path.read_text(encoding="utf-8"))
            except FileNotFoundError:
                if self.process.poll() is not None:
                    raise ValueError(f"The managed StarDraft editor exited (code {self.process.returncode}).")
                if loop.time() >= deadline:
                    raise TimeoutError(f"Timed out waiting for StarDraft's {path.stem}.")
                await asyncio.sleep(0.1)

    async def start(self) -> Path:
        if self.process is None or self.process.poll() is not None:
            self.close()
            self.directory = tempfile.TemporaryDirectory(prefix="stardraft-editor-")
            args = [self.executable, "--mcp-session", self.directory.name]
            if self.install:
                args.extend(["--install", self.install])
            try:
                self.process = subprocess.Popen(
                    args, cwd=self.executable.parent, stdin=subprocess.DEVNULL,
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                )
            except OSError:
                self.close()
                raise
        folder = Path(self.directory.name)
        try:
            ready = await self.wait_json(folder / "ready.json", 30)
        except TimeoutError as error:
            raise ValueError("The editor did not start a native MCP session. "
                             "Check --editor-api-exe and use a build with --mcp-session support.") from error
        if ready.get("protocol") != 1:
            raise ValueError("The editor uses an unsupported MCP bridge protocol.")
        return folder

    async def request(self, command: str, arguments: dict) -> dict:
        async with self.lock:
            folder = await self.start()
            incoming = folder / "request.json"
            outgoing = folder / "response.json"
            if self.pending:
                if not outgoing.exists():
                    raise ValueError("The previous editor request is still in progress.")
                outgoing.unlink()
                self.pending = False
            args = dict(arguments)
            if "map" in args:
                args["map"] = str(map_path(self.workspace, args["map"]))
            staging = folder / "request.tmp"
            staging.write_text(json.dumps({"command": command, **args}, ensure_ascii=False), encoding="utf-8")
            staging.replace(incoming)
            self.pending = True
            try:
                result = await self.wait_json(outgoing, 45)
            except TimeoutError as error:
                try:
                    incoming.unlink()
                except FileNotFoundError:
                    raise ValueError("The editor accepted the request and is still processing it. "
                                     "Check editor_state before retrying.") from error
                self.pending = False
                raise ValueError("The editor did not accept the request. Close any blocking dialog and retry.") from error
            outgoing.unlink()
            self.pending = False
            if not isinstance(result, dict) or type(result.get("ok")) is not bool:
                raise ValueError("StarDraft returned an invalid editor response.")
            return result
