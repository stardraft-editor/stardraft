"""Whether the MCP server starts from a package: `start_test.py -- <the words that start stardraft-cli>`, for example
`start_test.py -- ./StarDraft-x86_64.AppImage stardraft-cli`. It asks for the tools (the editor's too: StarDraft 2 is beside the
server) and for the operations on maps. No window, no StarCraft, and only Python's own library (smoke_test.py tests the server itself)."""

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
             ask(3, "tools/call", {"name": "map_operations", "arguments": {}})]
    done = subprocess.run([*start, "mcp", "--workspace", folder], input="\n".join(lines).encode() + b"\n", stdout=subprocess.PIPE, timeout=120)
    replies = {r["id"]: r for r in map(json.loads, done.stdout.decode("utf-8").splitlines())}
    names = [t["name"] for t in replies[2]["result"]["tools"]]
    assert done.returncode == 0 and replies[1]["result"]["serverInfo"]["name"] == "stardraft", done
    assert "map_new" in names and "editor_map_open" in names, names
    assert not replies[3]["result"]["isError"] and "place_unit" in json.dumps(replies[3]["result"]), replies[3]
print(f"MCP server: {len(names)} tools, and it lists the operations")
