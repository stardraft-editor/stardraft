// stardraft-cli mcp: the MCP server for AI agents (SVC-116 to SVC-123; docs/dev/agent-interface.md). JSON-RPC over stdin
// and stdout, one message a line. The tools are apps/cli/mcp_tools.json: most are this program's own commands ("cli": the
// command and which arguments are its words and options); the others are here, in mcp_files.inc and in mcp_repair.inc.
// Nothing else may write to stdout while it runs.

// --- The tools' arguments: what mcp_tools.json says of them (the part of JSON Schema that it uses) -----------------------

bool jsonSame(const Json& a, const Json& b) { return a.type == b.type && jsonText(a) == jsonText(b); }

// Why `v` does not fit `schema`, empty when it does. `where`: the argument's name.
std::string schemaProblem(const Json& schema, const Json& v, const std::string& where) {
    using T = Json::Type;
    const std::string name = where.empty() ? "the arguments" : where;
    const auto num = [&](const char* key, double& n) {
        const Json* j = schema.get(key);
        if (!j || j->type != T::Number) return false;
        n = j->n;
        return true;
    };
    double n = 0;
    if (const std::string t = schema.str("type"); !t.empty()) {
        const bool fits = t == "object"    ? v.type == T::Object
                          : t == "array"   ? v.type == T::Array
                          : t == "string"  ? v.type == T::String
                          : t == "boolean" ? v.type == T::Bool
                          : t == "number"  ? v.type == T::Number
                                           : v.type == T::Number && v.n == std::floor(v.n);
        if (!fits) return name + " must be " + (t == "integer" ? "a whole number" : t == "object" ? "an object" : t == "array" ? "an array" : "a " + t);
    }
    if (const Json* c = schema.get("const"); c && !jsonSame(*c, v)) return name + " has another value than " + jsonText(*c);
    if (const Json* e = schema.get("enum"); e && std::none_of(e->items.begin(), e->items.end(), [&](const Json& x) { return jsonSame(x, v); }))
        return name + " must be one of " + jsonText(*e);
    if (v.type == T::Number) {
        if (num("minimum", n) && v.n < n) return name + " must be at least " + jsonText(jnum(n));
        if (num("maximum", n) && v.n > n) return name + " must be at most " + jsonText(jnum(n));
    }
    if (v.type == T::String) {
        const auto letters = std::count_if(v.s.begin(), v.s.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; });
        if (num("minLength", n) && double(letters) < n) return name + " is empty";
        if (num("maxLength", n) && double(letters) > n) return name + " is too long";
        // (the two patterns that the file has: any text with no zero byte, and an archive ID)
        if (schema.str("pattern").find("{8}") != std::string::npos && !archiveId(v.s)) return name + " must have 8 letters and digits";
        if (v.s.find('\0') != std::string::npos) return name + " has a zero byte";
    }
    if (v.type == T::Array) {
        if (num("minItems", n) && double(v.items.size()) < n) return name + " needs at least " + jsonText(jnum(n)) + " values";
        if (num("maxItems", n) && double(v.items.size()) > n) return name + " takes at most " + jsonText(jnum(n)) + " values";
        if (const Json* one = schema.get("items"))
            for (size_t i = 0; i < v.items.size(); ++i)
                if (std::string why = schemaProblem(*one, v.items[i], name + "[" + std::to_string(i) + "]"); !why.empty()) return why;
    }
    if (v.type == T::Object) {
        const Json* known = schema.get("properties");
        for (const JsonField& f : v.fields) {
            const Json* of = known ? known->get(f.first) : nullptr;
            if (!of) {
                if (!schema.boolean("additionalProperties", true)) return "there is no argument \"" + f.first + "\"";
                continue;
            }
            if (std::string why = schemaProblem(*of, f.second, where.empty() ? f.first : where + "." + f.first); !why.empty()) return why;
        }
        if (const Json* need = schema.get("required"))
            for (const Json& k : need->items)
                if (!v.get(k.s)) return "\"" + k.s + "\" is missing" + (where.empty() ? "" : " in " + where);
    }
    if (const Json* no = schema.get("not"); no && schemaProblem(*no, v, where).empty()) return "these arguments do not go together: " + jsonText(*no);
    if (const Json* one = schema.get("oneOf")) {
        const auto fit = std::count_if(one->items.begin(), one->items.end(), [&](const Json& s) { return schemaProblem(s, v, where).empty(); });
        if (fit != 1) return "give exactly one of " + jsonText(*one);
    }
    if (const Json* cond = schema.get("if"))
        if (const Json* then = schema.get(schemaProblem(*cond, v, where).empty() ? "then" : "else")) return schemaProblem(*then, v, where);
    return {};
}
// A name twice in one object: it would be checked with one value and could run with the other.
bool jsonNamesTwice(const Json& v) {
    std::set<std::string> seen;
    for (const JsonField& f : v.fields)
        if (!seen.insert(f.first).second || jsonNamesTwice(f.second)) return true;
    return std::any_of(v.items.begin(), v.items.end(), jsonNamesTwice);
}

// --- The server ---------------------------------------------------------------------------------------------------------

// What a tool gives: its result as JSON, and the pictures that the agent sees.
struct McpReply {
    Json result;
    std::vector<Bytes> images;
};

class McpServer {
public:
    McpServer(Session& s, fs::path workspace, std::string install, fs::path editor, std::vector<std::string> editorArgs, bool allowBuild)
        : s_(s), workspace_(std::move(workspace)), install_(std::move(install)), editorExe_(std::move(editor)), allowBuild_(allowBuild),
          editor_(editorExe_, workspace_, install_, std::move(editorArgs)) {
        tools_ = parseJson(std::string(reinterpret_cast<const char*>(kMcpTools), sizeof kMcpTools), "the tools");
#ifdef _WIN32
        lockFile_ = fs::temp_directory_path() / "stardraft-mcp.lock";
#else
        lockFile_ = fs::temp_directory_path() / ("stardraft-mcp-" + std::to_string(getuid()) + ".lock");
#endif
    }
    McpEditor& editor() { return editor_; }

    // The tool with this name, null when the agent has none.
    const Json* tool(const std::string& name) const {
        for (const Json& t : tools_.items)
            if (t.str("name") == name && offered(t)) return &t;
        return nullptr;
    }
    Json list() const {
        Json out = jarr();
        for (const Json& t : tools_.items) {
            if (!offered(t)) continue;
            Obj o;
            for (const JsonField& f : t.fields)
                if (f.first != "cli" && f.first != "editor") o.add(f.first, f.second);
            out.items.push_back(o);
        }
        return Obj().add("tools", out);
    }
    Json call(const std::string& name, const Json& given) {
        McpReply r;
        try {
            r = run(name, given);
        } catch (const std::exception& e) {
            r.result = failure(e.what()), r.images.clear();
        }
        // The system does not let the agent's program use the workspace (macOS: Documents, Desktop and Downloads, until the
        // user allows it): the answer says so, as the tool's own error only names a file.
        if (!r.result.boolean("ok", false)) {
            std::error_code ec;
            fs::directory_iterator(workspace_, ec);
            if (ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted)
                r.result = failure(r.result.str("error") + " The system does not let this program use the workspace " + ustr(workspace_) +
                                   ". Allow it (macOS: System Settings > Privacy & Security > Files and Folders, for the program that started the agent), or use another folder.");
        }
        Json content = jarr();
        content.items.push_back(Obj().add("type", "text").add("text", jsonText(r.result)));
        for (const Bytes& png : r.images) content.items.push_back(Obj().add("type", "image").add("mimeType", "image/png").add("data", base64(png)));
        return Obj().add("content", content).add("structuredContent", r.result).add("isError", !r.result.boolean("ok", false));
    }

private:
    static std::string base64(const Bytes& b) {
        static const char* const k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve((b.size() + 2) / 3 * 4);
        for (size_t i = 0; i < b.size(); i += 3) {
            const uint32_t v = uint32_t(b[i]) << 16 | (i + 1 < b.size() ? uint32_t(b[i + 1]) << 8 : 0u) | (i + 2 < b.size() ? uint32_t(b[i + 2]) : 0u);
            out += k[v >> 18], out += k[v >> 12 & 63], out += i + 1 < b.size() ? k[v >> 6 & 63] : '=', out += i + 2 < b.size() ? k[v & 63] : '=';
        }
        return out;
    }
    // (project_build runs the project's own plugins: only when the user allowed it)
    bool offered(const Json& t) const { return (allowBuild_ || t.str("name") != "project_build") && (!editorExe_.empty() || !t.get("editor")); }

    // One of this program's commands with a tool's arguments, whose paths are inside the workspace (confined) or are the
    // server's own temporary files. `stage`: map_apply also writes the map's CHK there.
    Json command(const std::string& name, const Json& a, const fs::path& stage = {}) {
        const Json* t = tool(name);
        const Json* cli = t ? t->get("cli") : nullptr;
        if (!cli) fail("there is no tool " + name);
        const auto one = [](const Json& v) { return v.type == Json::Type::String ? v.s : jsonText(v); };
        const auto word = [&](const Json& v) {
            if (v.type != Json::Type::Array) return one(v);
            std::string s;
            for (size_t i = 0; i < v.items.size(); ++i) s += (i ? "," : "") + one(v.items[i]);
            return s;
        };
        std::vector<std::string> argv{"stardraft-cli", cli->str("verb")};
        if (!stage.empty()) argv.push_back("--stage=" + ustr(stage));
        if (!install_.empty()) argv.push_back("--install=" + install_);
        for (const Json& k : cli->get("options")->items) {
            const Json* v = a.get(k.s);
            if (!v || (v->type == Json::Type::Bool && !v->b)) continue;
            std::string option = "--" + k.s;
            std::replace(option.begin(), option.end(), '_', '-');
            argv.push_back(option + "=" + (v->type == Json::Type::Bool ? std::string() : word(*v)));
        }
        if (const Json* add = cli->get("add"))
            for (const Json& w : add->items) argv.push_back(w.s);
        argv.push_back("--");  // (a path or a name that begins with "-" is no option)
        for (const Json& k : cli->get("positionals")->items) {
            const Json* v = a.get(k.s);
            if (!v) continue;
            if (v->type == Json::Type::Array)
                for (const Json& w : v->items) argv.push_back(one(w));
            else argv.push_back(one(*v));
        }
        std::optional<Json> ops;
        if (cli->get("ops")) {
            ops = *a.get("ops");
            if (const Json* options = a.get("options")) ops = Json(Obj().add("ops", *ops).add("options", *options));
        }
        const mcp::SharedLock lock(lockFile_);
        return request(s_, argv, ops ? &*ops : nullptr);
    }
    // The same for a step of a tool: its error is the tool's.
    Json step(const std::string& name, const Json& a) {
        Json r = command(name, a);
        if (!r.boolean("ok", false)) fail(r.str("error"));
        return r;
    }

    McpReply run(const std::string& name, const Json& given) {
        const Json* t = tool(name);
        if (!t) fail(name == "project_build" ? "project_build runs code from the project: start the server with --allow-build to use it" : "There is no StarDraft tool " + name);
        if (jsonNamesTwice(given)) fail("Wrong arguments: a name is there twice in one object");
        if (const std::string why = schemaProblem(*t->get("inputSchema"), given, {}); !why.empty()) fail("Wrong arguments: " + why);
        if (name == "map_search") return {searchMaps(given.str("query"), given.integer("offset", 0), given.integer("limit", 50)), {}};
        const Json a = confined(workspace_, name, given);
        if (name == "map_download") return {download(a), {}};
        if (name == "editor_map_get" || name == "editor_map_apply") return {liveMap(name == "editor_map_apply", a), {}};
        if (name == "editor_map_render") return liveRender(a);
        if (t->get("editor")) {
            if (const Json* map = a.get("map")) mapFile(upath(map->s));
            return {editor_.request(name, a), {}};
        }
        if (name == "map_repair_pathing") return repair(a);
        if (name == "map_render") return renderMap(a);
        return {command(name, a), {}};
    }

    McpReply renderMap(Json a) {
        const TempFolder temp(fs::temp_directory_path(), "stardraft-render-");
        const bool keep = a.get("out") != nullptr;
        const fs::path file = keep ? upath(a.str("out")) : temp.path / "map.png";
        if (lower(ustr(file.extension())) != ".png") fail("Choose a .png output file.");
        jset(a, "out", jstr(ustr(file)));
        McpReply r{command("map_render", a), {}};
        if (!r.result.boolean("ok", false)) return r;
        if (!keep) jtake(r.result, "file");
        r.images.push_back(readBytes(file));
        return r;
    }

    Json download(const Json& a) {
        const fs::path file = mapFile(upath(a.str("map")));
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        const TempFolder temp(file.parent_path(), ".stardraft-download-");
        const fs::path staged = temp.path / file.filename();
        std::string source;
        const uint64_t size = fetchMap(staged, a.str("url"), a.str("archive_id"), source);
        Json parts = jarr();
        parts.items.push_back(jstr("summary"));
        const Json read = command("map_get", Obj().add("map", ustr(staged)).add("parts", parts));
        if (!read.boolean("ok", false)) fail("StarDraft could not read the downloaded map: " + read.str("error"));
        const bool reused = publishFile(staged, file);
        return answer(Obj().add("map", ustr(file)).add("bytes", double(size)).add("reused", reused).add("source", source).add("summary", *read.get("summary")));
    }

    // The editor's map as it is now, in a copy in the session folder: read, or edited there and given to the editor in one step.
    Json liveMap(bool apply, Json a) {
        const TempFolder temp(editor_.folder(), "live-");
        const std::string snapshot = ustr(temp.path / "snapshot.scx");
        Obj ask;
        ask.add("path", snapshot).add("editable", apply);
        if (Json expect = jtake(a, "expect"); expect.type != Json::Type::Null) ask.add("expect", std::move(expect));
        Json state = editor_.request("editor_map_snapshot", ask);
        if (!state.boolean("ok", false)) return state;
        jset(a, "map", jstr(snapshot));
        const auto now = [&](Json r) {
            for (const char* k : {"map", "revision", "modified"})
                if (const Json* v = state.get(k)) jset(r, k, *v);
            return r;
        };
        if (!apply) {
            const Json r = command("map_get", a);
            return r.boolean("ok", false) ? now(r) : r;
        }
        step("map_open", Obj().add("map", snapshot));
        const fs::path staged = temp.path / "edited.chk";
        Json r = command("map_apply", a, staged);
        if (!r.boolean("ok", false)) return r;
        const Json protection = jtake(r, "protection");
        if (r.boolean("changed", false) && !r.boolean("dry_run", false)) {
            const Json* revision = state.get("revision");
            state = editor_.request("editor_map_commit", Obj().add("path", ustr(staged)).add("expect", revision ? *revision : Json{}).add("protection", protection));
            if (!state.boolean("ok", false)) return state;
        }
        return now(r);
    }
    McpReply liveRender(Json a) {
        const std::string out = jtake(a, "out").s;
        const fs::path keep = out.empty() ? fs::path() : upath(out);
        if (!keep.empty() && lower(ustr(keep.extension())) != ".png") fail("Choose a .png output file.");
        const TempFolder temp(editor_.folder(), "render-");
        const fs::path file = temp.path / "render.png";
        jset(a, "path", jstr(ustr(file)));
        McpReply r{editor_.request("editor_map_render", a), {}};
        if (!r.result.boolean("ok", false)) return r;
        r.images.push_back(readBytes(file));
        if (!keep.empty()) {
            std::error_code ec;
            fs::create_directories(keep.parent_path(), ec);
            publishFile(file, keep);
            jset(r.result, "file", jstr(ustr(keep)));
        }
        return r;
    }

#include "mcp_repair.inc"

    Session& s_;
    fs::path workspace_;
    std::string install_;
    fs::path editorExe_;
    bool allowBuild_;
    McpEditor editor_;
    Json tools_;
    fs::path lockFile_;
};

const char* const kMcpInstructions =
    "Use map_open before map_apply. Inspect with map_get and map_status, then use map_apply with expect and map_save to commit. "
    "Relative paths are resolved from the configured workspace. Edits use a headless working copy. Use map_search to find a map by "
    "name and map_download to save it from the archive or a direct URL. When the editor tools are offered: use editor_map_open to "
    "open the saved map and editor_state to inspect it. Use editor_map_get, editor_map_apply, editor_map_render, and "
    "editor_map_save to work on the live map, including unsaved work. Discover editor settings and actions with editor_commands, "
    "and set the live camera with editor_view. editor_mining_open configures Mining Lab. Use map_repair_pathing for starting-base "
    "region repairs and show both returned handoff images inline.";

// The messages between the client and the server. A thread reads them, so that a ping has its answer and a cancel arrives
// while a tool runs. (Shared: the thread can still wait for a line when the server ends.)
struct McpWire {
    std::mutex out, m;
    std::condition_variable more;
    std::deque<Json> waiting;         // the requests in their order
    std::set<std::string> cancelled;  // ids (as JSON) of requests that the client does not wait for any more
    std::string running;              // the id of the one that runs
    bool ended = false;

    void send(const Json& message) {
        std::string line = jsonText(message) + "\n";
        // (a name or an error of the system in another encoding would make the message unreadable)
        if (std::any_of(line.begin(), line.end(), [](char ch) { return static_cast<unsigned char>(ch) >= 0x80; })) line = text::narrow(text::widenLegacy(line));
        const std::lock_guard<std::mutex> lock(out);
        std::fwrite(line.data(), 1, line.size(), stdout);
        std::fflush(stdout);
    }
    void result(const Json& id, Json r) { send(Obj().add("jsonrpc", "2.0").add("id", id).add("result", std::move(r))); }
    void error(const Json& id, int code, const std::string& why) {
        send(Obj().add("jsonrpc", "2.0").add("id", id).add("error", Obj().add("code", code).add("message", why)));
    }
    void take(const std::string& text) {
        if (text.find_first_not_of(" \t\r") == std::string::npos) return;
        Json message;
        try {
            message = parseJson(text, "the message");
        } catch (const std::exception& e) {
            return error(Json{}, -32700, e.what());
        }
        const std::string method = message.str("method");
        const Json* id = message.get("id");
        if (message.type != Json::Type::Object || (method.empty() && !message.get("result") && !message.get("error")))
            return error(id ? *id : Json{}, -32600, "Not a request");
        if (method == "ping" && id) return result(*id, Obj());
        const std::lock_guard<std::mutex> lock(m);
        if (method == "notifications/cancelled") {
            const Json* params = message.get("params");
            const Json* which = params ? params->get("requestId") : nullptr;
            if (!which) return;
            const std::string key = jsonText(*which);
            if (key == running || std::any_of(waiting.begin(), waiting.end(), [&](const Json& w) { return jsonText(*w.get("id")) == key; })) cancelled.insert(key);
        } else if (id && !method.empty()) {
            waiting.push_back(std::move(message)), more.notify_one();
        }
    }
    void read() {
        constexpr size_t kMaxLine = 64u * 1024 * 1024;
        std::string line;
        bool tooLong = false;
        for (int ch; (ch = std::getchar()) != EOF;) {
            if (ch != '\n') {
                if (line.size() < kMaxLine) line += char(ch);
                else tooLong = true;
                continue;
            }
            if (tooLong) error(Json{}, -32600, "The message is too long");
            else take(line);
            line.clear(), tooLong = false;
        }
        const std::lock_guard<std::mutex> lock(m);
        ended = true, more.notify_one();
    }
};

int runMcp(Session& s) {
    const auto stop = [](const std::string& why) {
        std::fprintf(stderr, "stardraft-cli mcp: %s\n", why.c_str());
        return 2;
    };
    std::error_code ec;
    const fs::path workspace = fs::canonical(s.args.has("workspace") ? upath(s.args.get("workspace")) : fs::current_path(), ec);
    if (ec || !fs::is_directory(workspace, ec)) return stop("--workspace is not a folder: " + s.args.get("workspace"));
    const std::string install = s.args.has("install") ? ustr(fs::absolute(upath(s.args.get("install")))) : std::string();
    // The program beside this one, as in a release, has the editor's tools; --editor names another.
    fs::path editor;
    if (s.args.has("editor")) {
        editor = fs::absolute(upath(s.args.get("editor")));
        if (!fs::is_regular_file(editor, ec)) return stop("--editor is not a program: " + s.args.get("editor"));
    } else if (!s.args.has("no-editor")) {
#ifdef _WIN32
        editor = mcp::ownProgram().parent_path() / "StarDraft 2.exe";
#else
        editor = mcp::ownProgram().parent_path() / "stardraft";
#endif
        if (!fs::is_regular_file(editor, ec)) editor.clear();
    }
    std::vector<std::string> editorArgs;
    if (s.args.has("editor-args")) {
        try {
            for (const Json& w : parseJson(s.args.get("editor-args"), "--editor-args").items) editorArgs.push_back(w.s);
        } catch (const std::exception& e) {
            return stop(e.what());
        }
    }
    const bool allowBuild = s.args.has("allow-build"), closeEditor = s.args.has("close-editor");
    fs::current_path(workspace, ec);  // (a project's or a campaign's own relative paths)
    if (ec) return stop("the workspace cannot be used: " + ec.message());
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY), _setmode(_fileno(stdout), _O_BINARY);
#endif
    McpServer server(s, workspace, install, editor, editorArgs, allowBuild);
    const auto wire = std::make_shared<McpWire>();
    std::thread([wire] { wire->read(); }).detach();
    // The tools run here, one after the other.
    for (;;) {
        Json message;
        std::string key;
        {
            std::unique_lock<std::mutex> lock(wire->m);
            wire->more.wait(lock, [&] { return wire->ended || !wire->waiting.empty(); });
            if (wire->waiting.empty()) break;  // (the client went; what it had asked is done)
            message = std::move(wire->waiting.front()), wire->waiting.pop_front();
            key = jsonText(*message.get("id"));
            if (wire->cancelled.erase(key)) continue;
            wire->running = key;
        }
        const Json id = *message.get("id"), params = message.get("params") ? *message.get("params") : Json(Obj());
        const std::string method = message.str("method");
        std::optional<Json> result;
        std::string why;
        int code = 0;
        if (method == "initialize") {
            // (the client's version of the protocol when it is one of these, else the newest of them)
            std::string version = params.str("protocolVersion");
            if (version != "2024-11-05" && version != "2025-03-26" && version != "2025-06-18") version = "2025-06-18";
            result = Json(Obj().add("protocolVersion", version)
                              .add("capabilities", Obj().add("tools", Obj()))
                              .add("serverInfo", Obj().add("name", "stardraft").add("version", STARDRAFT_VERSION_NAME))
                              .add("instructions", kMcpInstructions));
        } else if (method == "tools/list") {
            result = server.list();
        } else if (method == "tools/call") {
            const Json* a = params.get("arguments");
            if (params.str("name").empty()) code = -32602, why = "tools/call needs the tool's name";
            else result = server.call(params.str("name"), a ? *a : Json(Obj()));
        } else {
            code = -32601, why = "There is no method " + method;
        }
        bool gone = false;
        {
            const std::lock_guard<std::mutex> lock(wire->m);
            wire->running.clear();
            gone = wire->cancelled.erase(key) != 0;
        }
        if (gone) continue;
        if (result) wire->result(id, std::move(*result));
        else wire->error(id, code, why);
    }
    server.editor().end(closeEditor);
    return 0;
}
