// The opt-in MCP editor session. The server owns a private directory and publishes one request at a time.
// The editor handles requests on its main thread, through the same map and simulation operations as its commands.
#include "../../src/json.h"

namespace {
fs::path gMcpSession;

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
    state += ",\"theme\":" + stardraft::quote(gThemeAuto ? "system" : gLightTheme ? "light" : "dark");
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
    state += "{\"race\":" + stardraft::quote(races[simSettings().races]);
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
        const fs::path path = fs::u8path(file);
        if (file.find('\0') != std::string::npos || !path.is_absolute()) return mcpError("An absolute path is required.");
        Editor& ed = *gState.ed;
        if (command == "editor_map_snapshot") return mcpSnapshotMap(request, ed, path);
        if (command == "editor_map_commit") return mcpCommitMap(request, ed, path);
        if (command == "editor_map_render") return mcpRenderMap(request, path);
        typingFlush();
        if (!mcpCurrentRevision(request, ed)) return mcpError("The active map changed. Inspect it again before saving.");
        if (ed.inStroke() || gState.drag != Drag::None) return mcpError("The current map gesture is still in progress.");
        if (ed.isProtectedMap() || collabGuest()) return mcpError("The active map cannot be saved from this editor.");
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
    const fs::path path = fs::u8path(map);
    if (!path.is_absolute()) return mcpError("The editor requires an absolute map path.");
    if (command == "editor_map_open") {
        std::error_code ec;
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
    std::string error;
    if (!openMiningLab(player, int(choice - std::begin(races)), &error))
        return mcpError(error.empty() ? "Could not open Mining Lab." : error);
    if (request.boolean("play", false) && !gSim.playing) simPlayPause();
    return mcpEditorState();
}

bool mcpPublish(const char* name, const std::string& message) {
    const fs::path staging = gMcpSession / "editor.tmp";
    {
        std::ofstream out(staging, std::ios::binary);
        out << message;
        out.close();
        if (!out) return false;
    }
    std::error_code ec;
    fs::rename(staging, gMcpSession / name, ec);
    return !ec;
}

void mcpPoll() {
    std::error_code ec;
    if (!fs::is_directory(gMcpSession, ec)) return;  // the server ended; the editor remains open
    if (!sdlUiWaits()) {
        const fs::path claimed = gMcpSession / "working.json";
        fs::rename(gMcpSession / "request.json", claimed, ec);
        if (!ec) {
            std::string result;
            try {
                std::ifstream in(claimed, std::ios::binary);
                constexpr size_t limit = 2 * 1024 * 1024;
                std::string text(limit + 1, '\0');
                in.read(text.data(), text.size());
                text.resize(size_t(in.gcount()));
                result = text.size() <= limit ? mcpEditorRequest(text) : mcpError("Editor request is too large.");
            } catch (const std::exception& error) {
                result = mcpError(error.what());
            }
            if (mcpPublish("response.json", result)) fs::remove(claimed, ec);
        }
    }
    gHost->timer(125, mcpPoll);
}

bool mcpStart() {
    if (!mcpPublish("ready.json", "{\"protocol\":2}")) return false;
    gHost->timer(125, mcpPoll);
    return true;
}
}  // namespace
