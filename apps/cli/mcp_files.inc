// The MCP server's files (mcp.inc): the paths that an agent may name, the maps it downloads, and the editor's session.

Json* jfind(Json& j, const std::string& key) {
    for (JsonField& f : j.fields)
        if (f.first == key) return &f.second;
    return nullptr;
}
void jset(Json& j, const std::string& key, Json value) {
    if (Json* at = jfind(j, key)) *at = std::move(value);
    else j.fields.push_back({key, std::move(value)});
}
Json jtake(Json& j, const std::string& key) {
    Json out;
    for (size_t i = 0; i < j.fields.size(); ++i)
        if (j.fields[i].first == key) {
            out = std::move(j.fields[i].second);
            j.fields.erase(j.fields.begin() + std::ptrdiff_t(i));
            break;
        }
    return out;
}

// A new folder in `in`, private to the user, removed with all in it.
struct TempFolder {
    fs::path path;
    TempFolder(const fs::path& in, const std::string& prefix) {
        for (int i = 0; i < 16; ++i)
            if (const fs::path p = in / (prefix + mcp::randomHex(8)); mcp::makePrivateFolder(p)) {
                path = p;
                return;
            }
        fail("cannot make a folder in " + ustr(in));
    }
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
};

// --- The workspace (SVC-117) ----------------------------------------------------------------------------------------------

bool sameName(const fs::path& a, const fs::path& b) {
#ifdef _WIN32
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
#else
    return a == b;
#endif
}
#ifdef _WIN32
// Windows has these devices in every folder ("nul.txt" too), and drops a dot or a space at the end of a name.
bool plainWindowsName(const std::string& part) {
    if (part.find(':') != std::string::npos || part.back() == '.' || part.back() == ' ') return false;
    std::string stem = lower(part.substr(0, part.find('.')));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    for (const char* device : {"con", "prn", "aux", "nul", "conin$", "conout$"})
        if (stem == device) return false;
    return !((stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && stem.size() >= 4 && stem.size() <= 5 && !std::isalpha(static_cast<unsigned char>(stem[3])) &&
             (stem.size() == 4 || static_cast<unsigned char>(stem[3]) >= 0x80));  // (com1 to com9, and with a superscript digit)
}
#endif
// The path inside the workspace that `value` names, from `base` (a folder in it) or absolute: no ".." that leaves it, no
// link on the way, no network or device path, no file stream.
fs::path confine(const fs::path& workspace, const fs::path& base, const std::string& value) {
    if (value.empty() || value.find('\0') != std::string::npos) fail("Give a path inside the workspace.");
    std::string plain = value;
    std::replace(plain.begin(), plain.end(), '\\', '/');
    if (plain.rfind("//", 0) == 0) fail("Network and device paths are not allowed. Use a path inside the workspace.");
#ifndef _WIN32
    plain = value;  // (a backslash is a letter of a name there)
#endif
    const std::string shown = "The path \"" + value + "\"";
    const fs::path path = (base / upath(plain)).lexically_normal();
    auto at = path.begin();
    for (const fs::path& part : workspace) {
        if (part.empty()) continue;  // (the end of a root folder)
        if (at == path.end() || !sameName(*at, part)) fail(shown + " is outside the workspace.");
        ++at;
    }
    fs::path walk = workspace;
    for (; at != path.end(); ++at) {
        if (at->empty() || *at == ".") continue;
        if (*at == "..") fail(shown + " is outside the workspace.");
#ifdef _WIN32
        if (!plainWindowsName(ustr(*at))) fail(shown + " has a name that Windows does not keep as it is, or a file stream.");
#endif
        walk /= *at;
        if (mcp::isLink(walk)) fail(shown + " goes through a link.");
    }
    return walk;
}
std::string pathText(const Json& v) {
    if (v.type != Json::Type::String) fail("A path must be text.");
    return v.s;
}
// `value`, which the program reads from the folder `base`: inside the workspace from there, and as it was given when it is
// relative.
std::string confineFrom(const fs::path& workspace, const fs::path& base, const Json& value) {
    const fs::path given = upath(pathText(value)), p = confine(workspace, base, value.s);
    if (given.has_root_name() || given.has_root_directory()) return ustr(p);
    // (with "..", the path that was checked: a system can follow a link before it goes up)
    if (std::find(given.begin(), given.end(), fs::path("..")) == given.end()) return value.s;
    const std::u8string s = p.lexically_relative(base).generic_u8string();
    return s.empty() ? ustr(p) : std::string(s.begin(), s.end());
}
// A map that is open in a working folder: the folder is no link, and it is of a map in the workspace (a save writes that map).
void confineWork(const fs::path& workspace, const fs::path& map) {
    if (mcp::isLink(fs::path(map.native() + fs::path(".work").native()))) fail("The map's working folder is a link.");
    const Target t = resolve(ustr(map));
    if (t.open) confine(workspace, workspace, ustr(loadWork(t).source));
}

// A project operation's texts go into the project file, one line each: none can be a line of its own there, or begin another
// section. The main section's map and output are paths (`inside` gives them back checked).
template <class Inside>
void projectLines(Json& op, const Inside& inside) {
    const auto plain = [](const std::string& s) {
        if (s.find_first_of("\r\n") != std::string::npos) fail("A text of a project operation has more than one line.");
    };
    for (const JsonField& f : op.fields)
        if (f.second.type == Json::Type::String) plain(f.second.s);
    Json* lines = jfind(op, "lines");
    if (!lines) return;
    for (Json& l : lines->items) {
        if (l.type != Json::Type::String) continue;
        plain(l.s);
        const size_t from = l.s.find_first_not_of(" \t");
        if (from == std::string::npos) continue;
        if (l.s[from] == '[') fail("A line of a section cannot begin with \"[\": use set_section or set_plugin for another section.");
        const size_t colon = l.s.find_first_of(":=", from);
        if (colon == std::string::npos) continue;
        std::string key = lower(l.s.substr(from, colon - from));
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
        if (key != "input" && key != "output" && key != "map") continue;
        const size_t value = l.s.find_first_not_of(" \t", colon + 1);
        if (value != std::string::npos) l.s = l.s.substr(0, value) + inside(l.s.substr(value, l.s.find_last_not_of(" \t") + 1 - value));
    }
}

// The arguments with each path in them absolute and inside the workspace, also in the operations that name files.
Json confined(const fs::path& workspace, const std::string& tool, Json a) {
    const auto whole = [&](Json* v) {
        if (v) *v = jstr(ustr(confine(workspace, workspace, pathText(*v))));
    };
    for (const char* key : {"map", "out", "to", "file", "folder", "project", "campaign", "build"}) whole(jfind(a, key));
    for (const char* key : {"map", "file", "to"})
        if (const Json* v = a.get(key)) confineWork(workspace, upath(v->s));
    // The project's or the campaign's folder: some paths are from there.
    fs::path base = workspace;
    for (const std::string key : {"folder", "campaign", "project"}) {
        const Json* v = a.get(key);
        if (!v || (key == "folder" && !a.get("name"))) continue;
        const fs::path p = upath(v->s);
        const std::string e = lower(ustr(p.extension()));
        std::error_code ec;
        base = fs::is_regular_file(p, ec) || e == ".json" || e == ".stardraft" ? p.parent_path() : p;
    }
    const auto fromBase = [&](Json* v) {
        if (v) *v = jstr(confineFrom(workspace, base, *v));
    };
    for (const char* key : {"source", "output"}) fromBase(jfind(a, key));
    if ((tool == "project_new" || tool == "project_import") && a.get("name")) confine(workspace, base, a.str("name"));  // (its folder's name)
    if (Json* ops = jfind(a, "ops"))
        for (Json& op : ops->items) {
            const std::string name = op.str("op");
            if (tool == "project_apply") projectLines(op, [&](const std::string& path) { return confineFrom(workspace, base, jstr(path)); });
            if (name == "copy_players") whole(jfind(op, "from"));                          // map: another map
            if (name == "link_script" || name == "set_output") whole(jfind(op, "path"));   // project: a script, the output map
            if (name == "add_map") whole(jfind(op, "file"));                               // campaign: a map
            if (name == "add_script") fromBase(jfind(op, "path"));                         // project: a new script
            if (tool == "project_apply") fromBase(jfind(op, "section"));                   // project: a script (a new name makes one) or a plugin
            if (name == "add_decision") fromBase(jfind(op, "map"));                        // campaign: one of its maps
            if (name == "set_output") fromBase(jfind(op, "folder"));                       // campaign: the output folder
        }
    return a;
}

const fs::path& mapFile(const fs::path& p) {
    const std::string e = lower(ustr(p.extension()));
    if (e != ".scm" && e != ".scx" && e != ".chk") fail("Use a .scm, .scx or .chk map path.");
    return p;
}

// `staged` becomes the new file `to`. True: the same file is there already. Another file there stays, and is an error.
bool publishFile(const fs::path& staged, const fs::path& to) {
    std::error_code ec;
    fs::create_hard_link(staged, to, ec);
    if (!ec) return false;
    if (fs::exists(fs::symlink_status(to, ec))) {
        if (!mcp::isLink(to) && fs::is_regular_file(to, ec) && readBytes(to) == readBytes(staged)) return true;
        fail("A different file already exists at " + ustr(to) + ".");
    }
    const Bytes b = readBytes(staged);  // (another drive: a copy, also never over a file)
#ifdef _WIN32
    std::FILE* f = _wfopen(to.c_str(), L"wbx");
#else
    std::FILE* f = std::fopen(to.c_str(), "wbx");
#endif
    if (!f) fail("cannot write " + ustr(to));
    const bool wrote = std::fwrite(b.data(), 1, b.size(), f) == b.size();
    if (std::fclose(f) != 0 || !wrote) {
        fs::remove(to, ec);
        fail("cannot write " + ustr(to));
    }
    return false;
}

// --- Maps from the web ------------------------------------------------------------------------------------------------------

std::string sha256(const Bytes& data) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74,
        0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d,
        0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e,
        0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
        0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    Bytes b = data;
    b.push_back(0x80);
    while (b.size() % 64 != 56) b.push_back(0);
    for (int i = 7; i >= 0; --i) b.push_back(uint8_t(uint64_t(data.size()) * 8 >> (i * 8)));
    const auto turn = [](uint32_t v, int n) { return v >> n | v << (32 - n); };
    for (size_t at = 0; at < b.size(); at += 64) {
        uint32_t w[64], v[8];
        for (size_t i = 0; i < 16; ++i) w[i] = uint32_t(b[at + i * 4]) << 24 | uint32_t(b[at + i * 4 + 1]) << 16 | uint32_t(b[at + i * 4 + 2]) << 8 | uint32_t(b[at + i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const uint32_t a = turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ (w[i - 15] >> 3), c = turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + a + w[i - 7] + c;
        }
        std::copy(h, h + 8, v);
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = v[7] + (turn(v[4], 6) ^ turn(v[4], 11) ^ turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const uint32_t t2 = (turn(v[0], 2) ^ turn(v[0], 13) ^ turn(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            for (int j = 7; j > 0; --j) v[j] = v[j - 1];
            v[4] += t1, v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    std::string out;
    for (const uint32_t v : h)
        for (int i = 28; i >= 0; i -= 4) out += "0123456789abcdef"[v >> i & 15];
    return out;
}

const std::string kMapArchive = "https://scmscx.com";
constexpr uint64_t kMaxMapBytes = 64u * 1024 * 1024;

// Where a redirect of `url` goes. (Its host is checked as the first one's: only https, only a public server.)
std::string redirected(const std::string& url, const std::string& to) {
    if (to.rfind("//", 0) == 0) return "https:" + to;
    if (to.find("://") != std::string::npos) return to;
    const std::string origin = url.substr(0, url.find_first_of("/?#", 8));
    if (to[0] == '/') return origin + to;
    const std::string page = url.substr(0, url.find_first_of("?#"));
    return page.substr(0, std::max(origin.size(), page.size() > origin.size() ? page.rfind('/') : size_t(0))) + "/" + to;
}
// Only public servers, directly, with each redirect checked too (apps/common/public_address.h).
void webGet(std::string url, const char* accept, uint64_t maxBytes, std::string* text, const fs::path* file) {
    for (int hop = 0; hop < 10; ++hop) {
        platform::HttpRequest q;
        q.url = url, q.accept = accept, q.userAgent = "StarDraft-MCP/1.0", q.followRedirects = false, q.publicOnly = true, q.maxBytes = maxBytes;
        const platform::HttpReply r = platform::httpRequest(q, text, file);
        if (r.refused) fail("Use a direct HTTPS URL of a public server, with no user name in it.");
        if (r.status == 200 && r.complete) return;
        if (r.status == 200) fail("The download stopped before its end, or it is larger than " + std::to_string(maxBytes / (1024 * 1024)) + " MiB.");
        if (r.status < 300 || r.status >= 400 || r.location.empty()) fail(r.status ? "The server answered with HTTP " + std::to_string(r.status) + "." : "The server did not answer.");
        url = redirected(url, r.location);
    }
    fail("The server sent the request on too many times.");
}
Json archiveJson(const std::string& path) {
    std::string text;
    webGet(kMapArchive + path, "application/json", 2u * 1024 * 1024, &text, nullptr);
    Json j = parseJson(text, "the archive's answer");
    if (j.type != Json::Type::Object) fail("The map archive gave no map data.");
    return j;
}
bool archiveId(const std::string& id) {
    return id.size() == 8 && std::all_of(id.begin(), id.end(), [](unsigned char ch) { return ch < 128 && std::isalnum(ch); });
}

Json searchMaps(const std::string& query, int offset, int limit) {
    const size_t from = query.find_first_not_of(" \t\r\n");
    if (from == std::string::npos) fail("Enter a map name or filename.");
    const std::string wanted = query.substr(from, query.find_last_not_of(" \t\r\n") + 1 - from);
    std::string coded;
    for (const unsigned char ch : wanted) {
        if (ch < 128 && (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~')) coded += char(ch);
        else coded += '%', coded += "0123456789ABCDEF"[ch >> 4], coded += "0123456789ABCDEF"[ch & 15];
    }
    const Json data = archiveJson("/api/uiv2/search/" + coded + "?sort=relevancy&offset=" + std::to_string(offset));
    const Json* rows = data.get("maps");
    if (!rows || rows->type != Json::Type::Array) fail("The map archive gave no search results.");
    struct Found {
        std::string id, name;
        std::vector<std::string> files;
    };
    std::vector<Found> found;
    for (const Json& row : rows->items) {
        const std::string id = row.str("id"), file = row.str("filename");
        if (!archiveId(id)) continue;
        auto it = std::find_if(found.begin(), found.end(), [&](const Found& f) { return f.id == id; });
        if (it == found.end()) {
            std::string name = row.str("scenario_name");
            std::erase_if(name, [](char ch) { return static_cast<unsigned char>(ch) < 0x20; });
            found.push_back({id, name, {}}), it = found.end() - 1;
        }
        if (!file.empty() && std::find(it->files.begin(), it->files.end(), file) == it->files.end()) it->files.push_back(file);
    }
    // The maps with the name itself come first ("(2)Lost Temple.scx" is Lost Temple).
    const auto title = [](std::string n) {
        n = lower(n);
        if (n.size() > 4)
            if (const std::string e = n.substr(n.size() - 4); e == ".scx" || e == ".scm" || e == ".chk") n.resize(n.size() - 4);
        if (const size_t end = n.find(')'); !n.empty() && n[0] == '(' && end != std::string::npos && end > 1 && n.find_first_not_of("0123456789", 1) == end) n.erase(0, end + 1);
        std::erase_if(n, [](unsigned char ch) { return ch < 128 && !std::isalnum(ch); });
        return n;
    };
    const std::string key = title(wanted);
    std::stable_partition(found.begin(), found.end(), [&](const Found& f) {
        return title(f.name) == key || std::any_of(f.files.begin(), f.files.end(), [&](const std::string& n) { return title(n) == key; });
    });
    Json results = jarr();
    for (size_t i = 0; i < found.size() && int(i) < limit; ++i) {
        Json files = jarr();
        for (const std::string& f : found[i].files) files.items.push_back(jstr(f));
        results.items.push_back(Obj().add("archive_id", found[i].id).add("name", found[i].name).add("filenames", files).add("source", kMapArchive + "/map/" + found[i].id));
    }
    const Json* total = data.get("total_results");
    const double next = double(offset) + double(rows->items.size());
    const bool more = total && total->type == Json::Type::Number && next < total->n;
    return answer(Obj().add("results", results).add("total_rows", total ? *total : Json{}).add("next_offset", more ? jnum(next) : Json{}));
}

// The map of an address or of the archive goes to `staged`. Its size.
uint64_t fetchMap(const fs::path& staged, std::string url, const std::string& id, std::string& source) {
    std::string expected;
    source = url;
    if (!id.empty()) {
        const Json data = archiveJson("/api/uiv2/map_info/" + id);
        const Json* meta = data.get("meta");
        expected = meta ? meta->str("mpq_hash") : std::string();
        if (expected.size() != 64 || expected.find_first_not_of("0123456789abcdef") != std::string::npos) fail("The map archive has no file for this map ID.");
        url = kMapArchive + "/api/maps/" + expected, source = kMapArchive + "/map/" + id;
    }
    webGet(url, "application/octet-stream, */*", kMaxMapBytes, nullptr, &staged);
    const Bytes b = readBytes(staged);
    if (!expected.empty() && sha256(b) != expected) fail("The file did not match the map archive's checksum.");
    return b.size();
}

// --- The editor (SVC-118 to SVC-123) ----------------------------------------------------------------------------------------

// A StarDraft 2 that this server starts with a new private folder and a random key. Requests and answers are files there.
class McpEditor {
public:
    McpEditor(fs::path program, fs::path workspace, std::string install, std::vector<std::string> args)
        : program_(std::move(program)), workspace_(std::move(workspace)), install_(std::move(install)), args_(std::move(args)) {}

    // The session folder, with the editor started.
    const fs::path& folder() {
        if (!child_ || !child_->running()) {
            pending_ = false;
            child_.reset(), session_.reset();
            session_ = std::make_unique<TempFolder>(fs::temp_directory_path(), "stardraft-editor-");
            key_ = mcp::randomHex(32);
            std::vector<std::string> words{ustr(program_), "--mcp-session", ustr(session_->path)};
            words.insert(words.end(), args_.begin(), args_.end());
            if (!install_.empty()) words.push_back("--install"), words.push_back(install_);
            child_ = mcp::Child::start(words, program_.parent_path(), {{"STARDRAFT_MCP_KEY", key_}, {"STARDRAFT_MCP_ROOT", ustr(workspace_)}});
            if (!child_) fail("StarDraft 2 did not start: " + ustr(program_));
        }
        Json ready;
        if (!waitFor(session_->path / "ready.json", 30, ready)) fail("StarDraft 2 did not start its session. Use the program of the same release as stardraft-cli.");
        if (ready.integer("protocol", 0) != 3) fail("StarDraft 2 is of another release than stardraft-cli.");
        return session_->path;
    }
    Json request(const std::string& command, Json a) {
        const fs::path dir = folder(), incoming = dir / "request.json", outgoing = dir / "response.json", staging = dir / "request.tmp";
        std::error_code ec;
        if (pending_) {  // (an answer that came after the wait for it)
            if (!fs::exists(outgoing, ec)) fail("The previous editor request is still in progress.");
            fs::remove(outgoing, ec), pending_ = false;
        }
        if (command == "editor_map_save") jset(a, "path", jtake(a, "map"));
        jset(a, "command", jstr(command)), jset(a, "key", jstr(key_));
        {
            std::ofstream out(staging, std::ios::binary);
            out << jsonText(a);
            out.close();
            if (!out) fail("cannot write in the session folder");
        }
        fs::rename(staging, incoming, ec);
        if (ec) fail("cannot write in the session folder");
        pending_ = true;
        Json r;
        if (!waitFor(outgoing, 45, r)) {
            if (!fs::remove(incoming, ec)) fail("The editor accepted the request and is still processing it. Check editor_state before retrying.");
            pending_ = false;
            fail("The editor did not accept the request. Close any blocking dialog and retry.");
        }
        fs::remove(outgoing, ec), pending_ = false;
        const Json* ok = r.get("ok");
        if (!ok || ok->type != Json::Type::Bool) fail("StarDraft returned an invalid editor response.");
        return r;
    }
    // The server ends. The editor and its open maps stay for the user, unless `close` (tests).
    void end(bool close) {
        if (close && child_) child_->kill();
        session_.reset();
    }

private:
    // The file's JSON when it is there within so many seconds. An editor that ended is an error.
    bool waitFor(const fs::path& file, int seconds, Json& out) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        for (;;) {
            const bool running = child_->running();
            std::error_code ec;
            if (fs::exists(file, ec)) {
                bool read = false;
                try {
                    out = parseJson(readText(file), "the editor's answer"), read = true;
                } catch (const std::exception&) {  // (another program, such as a virus scanner, has it open now)
                }
                if (read) return true;
            }
            if (!running) fail("StarDraft 2 ended (code " + std::to_string(child_->exitCode()) + ").");
            if (std::chrono::steady_clock::now() > until) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
    }

    fs::path program_, workspace_;
    std::string install_;
    std::vector<std::string> args_;
    std::unique_ptr<TempFolder> session_;
    std::unique_ptr<mcp::Child> child_;
    std::string key_;
    bool pending_ = false;
};
