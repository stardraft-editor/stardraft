// The opt-in MCP editor session (docs/spec/agent.md). The server owns a private directory and publishes one request
// at a time. The editor handles requests on its main thread, through the same map and simulation operations as its
// commands.
//
// Security (AGT rules): the session folder is new, empty, the user's own and not a link; each request carries the
// session's key (STARDRAFT_MCP_KEY, given in the environment, never on the command line, and taken out of it at once);
// the files the editor reads or writes for a request are in the session folder, and the maps it opens or saves are in
// the workspace (STARDRAFT_MCP_ROOT); only listed commands run; nothing runs while the user is in a dialog, a drag or
// an open list.
#include "../../src/json.h"
#include <cwctype>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
fs::path gMcpSession;       // (--mcp-session: canonical once mcpSessionCheck passed)
fs::path gMcpRoot;          // the workspace: the maps that the session opens and saves are in it
std::string gMcpKey;        // the session's key (64 hex digits)
std::string gMcpUnsent;     // a response that could not be written yet (written again before the next request)
int gMcpBadKeys = 0;        // requests with a wrong key: after 3 the session ends

// A path's components equal, letter case aside on Windows (its file names are not case-sensitive).
bool mcpSameName(const fs::path& a, const fs::path& b) {
#ifdef _WIN32
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
#else
    return a == b;
#endif
}
// True when the item at `p` is a link of any kind (a symbolic link, a junction, another reparse point).
bool mcpIsLink(const fs::path& p) {
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(p, ec))) return true;
#ifdef _WIN32
    const DWORD a = GetFileAttributesW(p.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
#endif
    return false;
}
// `p` (absolute, on a local drive: no \\server, \\?\ or \\.\ form) is inside `base` (canonical), after its links
// resolve; no folder between them is a link. Gives the canonical path in `out`.
bool mcpWithin(const fs::path& p, const fs::path& base, fs::path& out) {
    if (base.empty() || !p.is_absolute()) return false;
    const std::wstring raw = p.wstring();
    if (raw.size() >= 2 && (raw[0] == L'\\' || raw[0] == L'/') && (raw[1] == L'\\' || raw[1] == L'/')) return false;
    if (raw.find(L'\0') != std::wstring::npos) return false;
    std::error_code ec;
    const fs::path c = fs::weakly_canonical(p, ec);
    if (ec || c.empty()) return false;
    auto b = base.begin(), i = c.begin();
    for (; b != base.end(); ++b, ++i)
        if (i == c.end() || !mcpSameName(*b, *i)) return false;
    if (i == c.end()) return false;  // (the base itself)
    fs::path walk = base;
    for (; i != c.end(); ++i) {
        walk /= *i;
        if (fs::exists(fs::symlink_status(walk, ec)) && mcpIsLink(walk)) return false;
    }
    out = c;
    return true;
}
// A plain name: letters, digits, '.', '-', '_', not starting with '.'.
bool mcpPlainName(const std::wstring& name) {
    if (name.empty() || name.size() > 64 || name[0] == L'.') return false;
    for (wchar_t ch : name)
        if (!(std::iswalnum(ch) && ch < 128) && ch != L'.' && ch != L'-' && ch != L'_') return false;
    return true;
}
// A file of this request in the session folder: a plain name in it or in a folder of it (one level), and not one of
// the session's own files.
bool mcpSessionFile(const fs::path& p, fs::path& out) {
    if (!mcpWithin(p, gMcpSession, out)) return false;
    const fs::path rel = out.lexically_relative(gMcpSession);
    const size_t parts = size_t(std::distance(rel.begin(), rel.end()));
    if (parts < 1 || parts > 2) return false;
    for (const fs::path& part : rel)
        if (!mcpPlainName(part.wstring())) return false;
    for (const wchar_t* own : {L"request.json", L"working.json", L"response.json", L"ready.json", L"editor.tmp", L"request.tmp"})
        if (parts == 1 && mcpSameName(rel, own)) return false;
    return true;
}
bool mcpSuffixIn(const fs::path& p, std::initializer_list<const wchar_t*> suffixes) {
    std::wstring e = p.extension().wstring();
    for (wchar_t& ch : e) ch = wchar_t(std::towlower(ch));
    return std::any_of(suffixes.begin(), suffixes.end(), [&](const wchar_t* s) { return e == s; });
}
// The same length and letters, compared in a time that does not depend on where they differ.
bool mcpKeyMatches(const std::string& given) {
    if (gMcpKey.empty() || given.size() != gMcpKey.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < given.size(); ++i) diff |= static_cast<unsigned char>(given[i] ^ gMcpKey[i]);
    return diff == 0;
}
// An environment value, taken out of the environment (the programs that the editor starts do not get it).
std::string mcpTakeEnv(const char* name) {
    std::string v;
#ifdef _WIN32
    const std::wstring wide(name, name + std::strlen(name));  // (UTF-8: a folder's name can have any letter)
    if (const wchar_t* p = _wgetenv(wide.c_str())) v = narrow(p);
    _putenv_s(name, "");
#else
    if (const char* p = std::getenv(name)) v = p;
    unsetenv(name);
#endif
    return v;
}
// At the start, before a window: the session folder (new, empty, not a link, a folder of its own), the workspace and
// the key. False (and a line on stderr): the program ends.
bool mcpSessionCheck() {
    auto fail = [](const char* why) { std::fprintf(stderr, "MCP session refused: %s\n", why); return false; };
    gMcpKey = mcpTakeEnv("STARDRAFT_MCP_KEY");
    const std::string root = mcpTakeEnv("STARDRAFT_MCP_ROOT");
    if (gMcpKey.size() != 64 || !std::all_of(gMcpKey.begin(), gMcpKey.end(), [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; }))
        return fail("no session key (STARDRAFT_MCP_KEY: 64 hex digits)");
    std::error_code ec;
    if (!gMcpSession.is_absolute() || mcpIsLink(gMcpSession) || !fs::is_directory(fs::symlink_status(gMcpSession, ec)))
        return fail("the session folder is not an absolute folder");
    if (!fs::is_empty(gMcpSession, ec) || ec) return fail("the session folder is not new and empty");
    gMcpSession = fs::canonical(gMcpSession, ec);
    if (ec) return fail("the session folder cannot be read");
    const fs::path r = fs::u8path(root);
    if (root.empty() || !r.is_absolute() || mcpIsLink(r) || !fs::is_directory(fs::symlink_status(r, ec)))
        return fail("no workspace folder (STARDRAFT_MCP_ROOT)");
    gMcpRoot = fs::canonical(r, ec);
    if (ec) return fail("the workspace folder cannot be read");
#ifdef _WIN32
    // (the session folder is the user's own: its owner is this program's user, or the owner that this program gives
    // the files it makes: the Administrators group when it runs as administrator)
    {
        HANDLE token = nullptr;
        bool own = false;
        PSECURITY_DESCRIPTOR sd = nullptr;
        PSID owner = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) &&
            GetNamedSecurityInfoW(gMcpSession.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &sd) == ERROR_SUCCESS) {
            for (TOKEN_INFORMATION_CLASS kind : {TokenUser, TokenOwner}) {
                DWORD n = 0;
                GetTokenInformation(token, kind, nullptr, 0, &n);
                std::vector<BYTE> buf(n);
                if (!n || !GetTokenInformation(token, kind, buf.data(), n, &n)) continue;
                const PSID sid = kind == TokenUser ? reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid
                                                   : reinterpret_cast<TOKEN_OWNER*>(buf.data())->Owner;
                own = own || (owner && EqualSid(owner, sid));
            }
            LocalFree(sd);
        }
        if (!own) {
            if (token) CloseHandle(token);
            return fail("the session folder is not the user's own");
        }
        // (no one else may write, add, delete or change the rights in it: only this user, its default owner, SYSTEM and the
        // Administrators; also the rights that its files inherit)
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR dsd = nullptr;
        bool privateDacl = false;
        if (GetNamedSecurityInfoW(gMcpSession.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &dsd) == ERROR_SUCCESS) {
            privateDacl = dacl != nullptr;  // (a null DACL: everyone may do everything)
            std::vector<std::vector<BYTE>> allowed;
            for (TOKEN_INFORMATION_CLASS kind : {TokenUser, TokenOwner}) {
                DWORD n = 0;
                GetTokenInformation(token, kind, nullptr, 0, &n);
                std::vector<BYTE> buf(n);
                if (!n || !GetTokenInformation(token, kind, buf.data(), n, &n)) continue;
                const PSID sid = kind == TokenUser ? reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid
                                                   : reinterpret_cast<TOKEN_OWNER*>(buf.data())->Owner;
                allowed.emplace_back(static_cast<BYTE*>(sid), static_cast<BYTE*>(sid) + GetLengthSid(sid));
            }
            for (WELL_KNOWN_SID_TYPE known : {WinLocalSystemSid, WinBuiltinAdministratorsSid, WinCreatorOwnerSid, WinCreatorOwnerRightsSid}) {
                DWORD n = SECURITY_MAX_SID_SIZE;
                std::vector<BYTE> buf(n);
                if (CreateWellKnownSid(known, nullptr, buf.data(), &n)) buf.resize(n), allowed.push_back(std::move(buf));
            }
            constexpr ACCESS_MASK kWrite = FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA |
                                           FILE_WRITE_ATTRIBUTES | FILE_DELETE_CHILD | DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;
            for (DWORD i = 0; privateDacl && i < dacl->AceCount; ++i) {
                void* ace = nullptr;
                if (!GetAce(dacl, i, &ace)) { privateDacl = false; break; }
                const auto* header = static_cast<ACE_HEADER*>(ace);
                if (header->AceType == ACCESS_DENIED_ACE_TYPE) continue;
                if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) { privateDacl = false; break; }  // (callback and object rights: not known here)
                const auto* allow = static_cast<ACCESS_ALLOWED_ACE*>(ace);
                if (!(allow->Mask & kWrite)) continue;
                const PSID sid = const_cast<DWORD*>(&allow->SidStart);
                privateDacl = std::any_of(allowed.begin(), allowed.end(), [&](const std::vector<BYTE>& a) { return EqualSid(sid, const_cast<BYTE*>(a.data())); });
            }
            LocalFree(dsd);
        }
        if (token) CloseHandle(token);
        if (!privateDacl) return fail("other users may write in the session folder");
    }
#else
    struct stat st {};
    if (::stat(gMcpSession.c_str(), &st) != 0 || st.st_uid != ::getuid() || (st.st_mode & 077) != 0)
        return fail("the session folder is not the user's own (mode 700)");
#endif
    return true;
}

std::string mcpError(const std::string& message) {
    return "{\"ok\":false,\"error\":" + stardraft::quote(message) + "}";
}

#include "sdl_mcp_actions.inc"

std::string mcpEditorState() {
    const bool activeMap = gState.ed && gState.ed->isOpen();
    std::string state = "{\"ok\":true,\"map\":";
    state += activeMap && !gState.ed->path().empty() ? stardraft::quote(narrow(gState.ed->path().wstring())) : "null";
    state += ",\"revision\":";
    state += activeMap ? stardraft::quote(mcpRevision(*gState.ed)) : "null";
    state += ",\"modified\":";
    state += activeMap && gState.ed->modified() ? "true" : "false";
    state += ",\"workspace\":" + stardraft::quote(kMcpWorkspaces[int(gWorkspace)]);
    state += ",\"mode\":" + stardraft::quote(kMcpModes[int(gState.mode)]);
    state += ",\"theme\":" + stardraft::quote(gThemeAuto ? "system" : gSkin >= 0 ? kSkinNames[gSkin] : gLightTheme ? "light" : "dark");
    int w = 0, h = 0;
    viewSize(w, h);
    const float zoom = gState.zoom > 0 ? gState.zoom : 1;
    state += ",\"camera\":{\"zoom\":" + std::to_string(zoom) + ",\"center\":["
        + std::to_string(gState.camX + w / (2 * zoom)) + "," + std::to_string(gState.camY + h / (2 * zoom)) + "]}";
    state += ",\"tabs\":[";
    bool firstTab = true;
    for (int i = 0; i < int(gDocs.size()); ++i) {
        const Editor* ed = docEditor(i);
        if (!ed || !ed->isOpen() || gDocs[size_t(i)].page) continue;
        if (!firstTab) state += ',';
        firstTab = false;
        state += "{\"title\":" + stardraft::quote(narrow(docTitle(i, false))) +
            ",\"map\":" + (ed->path().empty() ? "null" : stardraft::quote(narrow(ed->path().wstring()))) +
            ",\"active\":" + (i == gActive ? "true" : "false") +
            ",\"modified\":" + (ed->modified() ? "true" : "false") + "}";
    }
    state += "],\"starts\":[";
    bool first = true;
    if (activeMap) {
        for (const Unit& unit : gState.ed->units()) {
            if (unit.type != 214 || unit.owner >= 8) continue;  // start locations supported by Mining Lab
            if (!first) state += ',';
            first = false;
            state += "{\"player\":" + std::to_string(unit.owner + 1) + ",\"x\":" + std::to_string(unit.x)
                + ",\"y\":" + std::to_string(unit.y) + "}";
        }
    }
    state += "],\"mining\":";
    if (!activeMap || !gSim.shown || gSim.ed != gState.ed.get() || gSim.combat || gSim.rush) return state + "null}";
    const char* const races[] = {"map", "terran", "protoss", "zerg"};
    const SimSettings settings = simSettings();
    state += "{\"race\":" + stardraft::quote(races[settings.races]);
    state += ",\"gas\":"; state += settings.gas ? "true" : "false";
    state += ",\"gas_workers\":" + std::to_string(settings.gasWorkers);
    state += ",\"panel_open\":"; state += gSimPanel.open ? "true" : "false";
    state += ",\"playing\":"; state += gSim.playing ? "true" : "false";
    state += ",\"frame\":" + std::to_string(simEngine().frame()) + ",\"selected_bases\":[";
    first = true;
    const unsigned selected = simSelectedBases();
    for (size_t i = 0; i < gSimBaseEntries.size(); ++i) {
        if (!(selected & (1u << i))) continue;
        const SimBaseEntry& base = gSimBaseEntries[i];
        if (!first) state += ',';
        first = false;
        state += "{\"player\":" + std::to_string(base.player + 1) + ",\"start\":"
            + (base.start ? "true" : "false") + ",\"x\":" + std::to_string(base.x) + ",\"y\":" + std::to_string(base.y) + "}";
    }
    return state + "]}}";
}

std::string mcpEditorRequest(const std::string& text) {
    stardraft::JsonParser parser{text};
    const stardraft::Json request = parser.value();
    parser.ws();
    if (!parser.ok || parser.i != text.size() || request.type != stardraft::Json::Type::Object)
        return mcpError("Invalid editor request.");
    const std::string command = request.str("command");
    if (command == "editor_state") return mcpEditorState();
    if (command == "editor_commands") return mcpCommands(request);
    if (command == "editor_command") return mcpRunCommand(request);
    if (command == "editor_view") return mcpView(request);
    if (command == "editor_select") return mcpSelect(request);
    if (command == "editor_map_snapshot" || command == "editor_map_commit" ||
        command == "editor_map_render" || command == "editor_map_save") {
        if (!docOpen()) return mcpError("No map is open in the managed editor.");
        const std::string file = request.str("path");
        if (file.empty() || file.find('\0') != std::string::npos || !fs::u8path(file).is_absolute()) return mcpError("An absolute path is required.");
        fs::path path;
        if (command == "editor_map_save") {
            if (!mcpWithin(fs::u8path(file), gMcpRoot, path) || !mcpSuffixIn(path, {L".scm", L".scx"}))
                return mcpError("Save as a .scm or .scx map inside the workspace.");
        } else if (!mcpSessionFile(fs::u8path(file), path))
            return mcpError("The file must be in the editor session's folder.");
        Editor& ed = *gState.ed;
        if (command == "editor_map_snapshot") return mcpSnapshotMap(request, ed, path);
        if (command == "editor_map_commit") return mcpCommitMap(request, ed, path);
        if (command == "editor_map_render") return mcpRenderMap(request, path);
        typingFlush();
        if (!mcpCurrentRevision(request, ed)) return mcpError("The active map changed. Inspect it again before saving.");
        if (ed.inStroke() || gState.drag != Drag::None) return mcpError("The current map gesture is still in progress.");
        if (ed.isProtectedMap() || collabGuest()) return mcpError("The active map cannot be saved from this editor.");
        if (activeProject()) return mcpError("A project's map is saved with its project. Open the map file itself to save it.");
        if (modTab()) return mcpError("A Cosmonarchy BW map cannot be saved from an agent session.");
        if (!request.boolean("anyway", false)) {
            const auto problems = ed.startLocationProblems();
            if (!problems.empty()) return mcpError(problems.front());
        }
        std::error_code ec;
        if (!samePath(ed.path(), path) && fs::exists(path, ec))
            return mcpError("This save target already exists. Choose a new filename.");
        std::string error;
        if (!saveMapFile(path, error)) return mcpError(error);
        return mcpEditorState();
    }
    const std::string map = request.str("map");
    if (map.empty() || map.find('\0') != std::string::npos) return mcpError("A map path is required.");
    fs::path path = fs::u8path(map);
    if (!path.is_absolute()) return mcpError("The editor requires an absolute map path.");
    if (command == "editor_map_open") {
        std::error_code ec;
        if (!mcpWithin(fs::u8path(map), gMcpRoot, path) || !mcpSuffixIn(path, {L".scm", L".scx", L".chk"}))
            return mcpError("Open a .scm, .scx or .chk map inside the workspace.");
        if (!fs::is_regular_file(path, ec)) return mcpError("No map file exists at " + map + ".");
        std::string error;
        openMap(path.wstring(), true, false, &error);
        if (!error.empty()) return mcpError(error);
        return mcpEditorState();
    }
    if (command != "editor_mining_open") return mcpError("Unknown editor command.");
    if (!gState.ed || !gState.ed->isOpen() || !samePath(gState.ed->path(), path))
        return mcpError("The requested map is not active. Call editor_map_open first.");
    const stardraft::Json* playerValue = request.get("player");
    if (!playerValue || playerValue->type != stardraft::Json::Type::Number ||
        playerValue->n < 1 || playerValue->n > 8 || std::floor(playerValue->n) != playerValue->n)
        return mcpError("Player must be an integer from 1 to 8.");
    const int player = int(playerValue->n);
    const auto& units = gState.ed->units();
    if (std::none_of(units.begin(), units.end(), [player](const Unit& unit) {
        return unit.type == 214 && unit.owner + 1 == player;
    })) return mcpError("This map has no start location for Player " + std::to_string(player) + ".");
    const std::string race = request.str("race");
    const std::string_view races[] = {"map", "terran", "protoss", "zerg"};
    const auto choice = std::find(std::begin(races), std::end(races), race);
    if (choice == std::end(races)) return mcpError("Unknown mining race.");
    std::optional<bool> gas;
    if (const auto* value = request.get("gas")) {
        if (value->type != stardraft::Json::Type::Bool) return mcpError("Gas must be true or false.");
        gas = request.boolean("gas", false);
    }
    std::optional<int> gasWorkers;
    if (const auto* value = request.get("gas_workers")) {
        if (value->type != stardraft::Json::Type::Number || value->n < 1 ||
            value->n > sim::kMaxGasWorkers || std::floor(value->n) != value->n)
            return mcpError("Gas workers must be an integer from 1 to " + std::to_string(sim::kMaxGasWorkers) + ".");
        gasWorkers = int(value->n);
        if (!gas) gas = true;
    }
    std::string error;
    if (!openMiningLab(player, int(choice - std::begin(races)), &error, gas, gasWorkers))
        return mcpError(error.empty() ? "Could not open Mining Lab." : error);
    if (request.boolean("play", false) && !gSim.playing) simPlayPause();
    return mcpEditorState();
}

bool mcpPublish(const char* name, const std::string& message) {
    const fs::path staging = gMcpSession / "editor.tmp";
    std::error_code ec;
    if (mcpIsLink(staging) || mcpIsLink(gMcpSession / name)) return false;  // (never through a link put there)
    {
        std::ofstream out(staging, std::ios::binary | std::ios::trunc);
        out << message;
        out.close();
        if (!out) return false;
    }
    fs::rename(staging, gMcpSession / name, ec);
    return !ec;
}

// The user is in the middle of something: a dialog, a drag, an open list, a brush stroke. Requests wait.
bool mcpUserBusy() {
    return sdlUiWaits() || gState.drag != Drag::None || kitui::ItemDrag::sActive || stardraft::kit::Dropdown::anyListOpen() ||
           (gState.ed && gState.ed->inStroke());
}

// A request: its text, its key, then its command. A wrong key gets no answer but an error; three end the session.
std::string mcpHandle(const std::string& text) {
    stardraft::JsonParser parser{text};
    const stardraft::Json request = parser.value();
    parser.ws();
    if (!parser.ok || parser.i != text.size() || request.type != stardraft::Json::Type::Object) return mcpError("Invalid editor request.");
    if (!mcpKeyMatches(request.str("key"))) {
        ++gMcpBadKeys;
        return mcpError("The request has no valid session key.");
    }
    return mcpEditorRequest(text);
}

void mcpPoll() {
    std::error_code ec;
    if (!fs::is_directory(gMcpSession, ec) || mcpIsLink(gMcpSession)) return;  // the server ended; the editor remains open
    if (gMcpBadKeys >= 3) {  // (someone else writes requests: the session stops answering)
        std::fprintf(stderr, "MCP session ended: requests with a wrong key\n");
        return;
    }
    if (!gMcpUnsent.empty()) {  // (the last response could not be written: again, before any new request)
        if (mcpPublish("response.json", gMcpUnsent)) gMcpUnsent.clear(), fs::remove(gMcpSession / "working.json", ec);
    } else if (!mcpUserBusy()) {
        const fs::path claimed = gMcpSession / "working.json";
        if (!mcpIsLink(gMcpSession / "request.json")) fs::rename(gMcpSession / "request.json", claimed, ec);
        else ec = std::make_error_code(std::errc::operation_not_permitted), fs::remove(gMcpSession / "request.json", ec);
        if (!ec) {
            std::string result;
            try {
                constexpr size_t limit = 2 * 1024 * 1024;
                std::string text;
                if (fs::file_size(claimed, ec) <= limit && !ec) {
                    std::ifstream in(claimed, std::ios::binary);
                    text.assign(std::istreambuf_iterator<char>(in), {});
                    result = mcpHandle(text);
                } else result = mcpError("Editor request is too large.");
            } catch (const std::exception& error) {
                result = mcpError(error.what());
            }
            if (mcpPublish("response.json", result)) fs::remove(claimed, ec);
            else gMcpUnsent = result;
        }
    }
    gHost->timer(125, mcpPoll);
}

bool mcpStart() {
    if (!mcpPublish("ready.json", "{\"protocol\":3}")) return false;
    gHost->timer(125, mcpPoll);
    return true;
}
}  // namespace
