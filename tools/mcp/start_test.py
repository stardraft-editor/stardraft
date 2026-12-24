"""Whether the MCP server starts from a package: `start_test.py -- <the words that start stardraft-cli>`, for example
`start_test.py -- ./StarDraft-x86_64.AppImage stardraft-cli`. It asks for the tools (the editor's too: StarDraft 2 is beside the
server) and makes a map. No window, and only Python's own library (smoke_test.py tests the server itself)."""

import json
import os
import subprocess
import sys
import tempfile

start = sys.argv[sys.argv.index("--") + 1:]
start[0] = os.path.abspath(start[0]) if os.path.exists(start[0]) else start[0]
with tempfile.TemporaryDirectory(prefix="stardraft mcp start ") as folder:
    def ask(id, method, params):
        return json.dumps({"jsonrpc": "2.0", "id": id, "method": method, "params": params})
    lines = [ask(1, "initialize", {"protocolVersion": "2025-06-18"}), ask(2, "tools/list", {}),
             ask(3, "tools/call", {"name": "map_new", "arguments": {"map": "new.scx"}})]
    done = subprocess.run([*start, "mcp", "--workspace", folder], input="\n".join(lines).encode() + b"\n", stdout=subprocess.PIPE, timeout=120)
    replies = {r["id"]: r for r in map(json.loads, done.stdout.decode("utf-8").splitlines())}
    names = [t["name"] for t in replies[2]["result"]["tools"]]
    assert done.returncode == 0 and replies[1]["result"]["serverInfo"]["name"] == "stardraft", done
    assert "map_new" in names and "editor_map_open" in names, names
    assert not replies[3]["result"]["isError"] and os.path.getsize(os.path.join(folder, "new.scx")) > 0, replies[3]
print(f"MCP server: {len(names)} tools, and it made a map")
