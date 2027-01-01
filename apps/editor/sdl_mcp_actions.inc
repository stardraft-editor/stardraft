// Native editor operations for MCP. Included in the editor bridge's namespace.
std::string mcpEditorState();

std::string mcpRevision(const Editor& ed) {
    return narrow(gMcpSession.filename().wstring()) + ":" + std::to_string(ed.revision());
}

struct McpNamedCommand { const char* name; int id; };
constexpr McpNamedCommand kMcpNamedCommands[] = {
    {"edit.undo", ID_EDIT_UNDO}, {"edit.redo", ID_EDIT_REDO},
    {"view.towns", ID_VIEW_TOWNS}, {"view.log", ID_VIEW_LOG},
    {"options.theme.light", ID_THEME_LIGHT}, {"options.theme.dark", ID_THEME_DARK},
    {"options.theme.dominion", ID_THEME_SKIN},
    {"options.theme.templar", ID_THEME_SKIN + 1}, {"options.theme.swarm", ID_THEME_SKIN + 2},
    {"options.tintIcons", ID_OPT_TINTICONS}, {"options.diagnostics", ID_OPT_DIAGNOSTICS},
    {"options.manyStartLocations", ID_OPT_MANYSTARTS},
};

std::string mcpCommandName(int id) {
    for (const auto& entry : kMcpNamedCommands) if (entry.id == id) return entry.name;
    const auto it = gCommandIds.find(id);
    return it == gCommandIds.end() ? "" : it->second;
}

int mcpCommandId(const std::string& name) {
    for (const auto& entry : kMcpNamedCommands) if (entry.name == name) return entry.id;
    for (const auto& [id, key] : gCommandIds) if (key == name) return id;
    return 0;
}

// Commands with a complete noninteractive path. Dialog commands get typed tools that can take their inputs.
bool mcpCanInvoke(std::string_view name) {
    return name == "edit.undo" || name == "edit.redo" || name == "view.towns" ||
        name == "view.grid" || name == "view.locations" || name == "view.fog" || name == "view.minimap" ||
        name == "view.mapOnly" || name == "view.log" || name == "view.fit" || name == "view.actualSize" ||
        name == "view.zoomIn" || name == "view.zoomOut" || name == "view.sd" || name == "view.hd2" ||
        name == "view.hd" || name == "view.carbot" || name == "view.switchHd" || name == "view.overlays.off" ||
        name == "view.psiPower" || name == "view.hitboxes" || name == "view.resourceDepot" || name == "view.resourceNode" ||
        name.starts_with("view.layer.") || name.starts_with("view.pathing.") || name.starts_with("view.flags.") ||
        name.starts_with("options.theme.") || name == "options.tintIcons" ||
        name == "options.diagnostics" ||
        name == "sim.play" || name == "sim.slower" || name == "sim.faster" || name == "sim.close";
}

std::optional<bool> mcpChecked(int id) {
    if (id == ID_THEME_DARK) return !gThemeAuto && !gLightTheme && gSkin < 0;
    if (id == ID_THEME_LIGHT) return !gThemeAuto && gLightTheme;
    if (const auto* c = tableCommand(id); c && c->checked) return c->isChecked();
    const int value = mapMenuCheck(id);
    if (value >= 0) return value == 1;
    for (const ProgramOptionRow& option : sdlProgramOptionRows()) if (option.id == id) return option.on;
    return std::nullopt;
}

std::string mcpFold(std::string text) {
    for (char& ch : text) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return text;
}

std::string mcpCommands(const stardraft::Json& request) {
    const std::string query = mcpFold(request.str("query"));
    std::string rows;
    std::set<int> seen;
    const auto row = [&](int id, const std::string& label, const std::string& menu, bool enabled, bool checked) {
        const std::string name = mcpCommandName(id);
        if (!query.empty() && mcpFold(name + " " + label + " " + menu).find(query) == std::string::npos) return;
        if (!rows.empty()) rows += ',';
        rows += "{\"id\":" + (name.empty() ? std::string("null") : stardraft::quote(name)) +
            ",\"label\":" + stardraft::quote(label) + ",\"menu\":" + stardraft::quote(menu) +
            ",\"enabled\":" + (enabled ? "true" : "false") +
            ",\"native\":" + (mcpCanInvoke(name) ? "true" : "false") +
            ",\"checked\":" + (checked ? "true" : "false") + "}";
    };
    const auto walk = [&](auto&& self, const MenuModel& items, const std::string& parent) -> void {
        for (const MenuItem& item : items) {
            const std::string label = narrow(accessFree(item.label));
            if (item.kind == MenuItem::Kind::Popup && item.recent.empty()) {
                self(self, item.items, parent.empty() ? label : parent + " > " + label);
            } else if (item.kind == MenuItem::Kind::Command && item.id) {
                seen.insert(item.id);
                row(item.id, label, parent, !item.grayed && sdlEnabled(item.id),
                    item.checked || mcpChecked(item.id).value_or(false));
            }
        }
    };
    walk(walk, buildMenuModel(), "");
    for (const auto& [id, name] : gCommandIds) {
        if (seen.contains(id)) continue;
        if (const auto* c = gCommands.find(name))
            row(id, narrow(accessFree(widen(c->label))), c->menu, sdlEnabled(id), c->isChecked());
    }
    for (const ProgramOptionRow& option : sdlProgramOptionRows()) {
        if (!seen.contains(option.id))
            row(option.id, narrow(tr(option.name)), "Options > " + narrow(tr(option.tab)), true, option.on);
    }
    return "{\"ok\":true,\"commands\":[" + rows + "]}";
}

std::string mcpRunCommand(const stardraft::Json& request) {
    const std::string name = request.str("id");
    const int id = mcpCommandId(name);
    if (!id || !mcpCanInvoke(name)) return mcpError("This command needs a dedicated native tool.");
    if (!sdlEnabled(id)) return mcpError("The requested command is unavailable in the current editor state.");
    if (id == ID_EDIT_UNDO || id == ID_EDIT_REDO) {
        if (gWorkspace != Workspace::Map || !docOpen())
            return mcpError("Use the Map workspace for native map undo and redo.");
        typingFlush();
        if (request.str("expect") != mcpRevision(*gState.ed))
            return mcpError("The active map changed. Inspect it again before using undo or redo.");
    }
    if (const auto* value = request.get("checked")) {
        const auto checked = mcpChecked(id);
        if (value->type != stardraft::Json::Type::Bool || !checked)
            return mcpError("This command has no settable on/off state.");
        const auto* c = tableCommand(id);
        if (!value->b && ((c && c->radio) || id == ID_THEME_LIGHT || id == ID_THEME_DARK || (id >= ID_THEME_SKIN && id < ID_THEME_SKIN + 3)))
            return mcpError("Select the desired option in this group by setting it to true.");
        if (*checked == value->b)
            return std::string("{\"ok\":true,\"changed\":false,\"checked\":") + (*checked ? "true}" : "false}");
    }
    command(id);
    const auto checked = mcpChecked(id);
    return std::string("{\"ok\":true,\"changed\":true,\"checked\":") +
        (checked ? (*checked ? "true}" : "false}") : "null}");
}

constexpr const char* kMcpWorkspaces[] = {
    "map", "data", "triggers", "assets", "project", "briefing", "files", "help", "ai_scripts", "screens", "elements",
    "properties", "players", "classic_triggers", "classic_settings",
};
constexpr const char* kMcpModes[] = {"terrain", "units", "doodads", "locations", "sprites", "layers", "notes", "elements"};
static_assert(std::size(kMcpWorkspaces) == size_t(Workspace::ClassicSettings) + 1, "a name for each workspace (core/ids.inc)");
static_assert(std::size(kMcpModes) == size_t(Mode::Elements) + 1, "a name for each mode (core/ids.inc)");

std::string mcpView(const stardraft::Json& request) {
    const auto* workspace = request.get("workspace");
    const auto* mode = request.get("mode");
    const auto* center = request.get("center");
    const auto* zoom = request.get("zoom");
    const bool fit = request.boolean("fit", false);
    const auto ws = std::find(std::begin(kMcpWorkspaces), std::end(kMcpWorkspaces), request.str("workspace"));
    const auto m = std::find(std::begin(kMcpModes), std::end(kMcpModes), request.str("mode"));
    if ((workspace && ws == std::end(kMcpWorkspaces)) || (mode && m == std::end(kMcpModes)))
        return mcpError("Unknown workspace or map tool mode.");
    if ((fit && (zoom || center)) || (zoom && (zoom->type != stardraft::Json::Type::Number || zoom->n < 0.0625 || zoom->n > 16)))
        return mcpError("Use fit or an explicit center and zoom from 0.0625 to 16.");
    if (center && (center->type != stardraft::Json::Type::Array || center->items.size() != 2 ||
        std::any_of(center->items.begin(), center->items.end(), [](const auto& item) {
            return item.type != stardraft::Json::Type::Number || std::abs(item.n) > 65536;
        }))) return mcpError("Center must be two map pixel coordinates.");
    if ((mode || center || zoom || fit) && (!docOpen() || (workspace && *ws != std::string_view("map"))))
        return mcpError("The requested map view needs an open map in the Map workspace.");
    if (workspace) setWorkspace(Workspace(ws - std::begin(kMcpWorkspaces)));
    if (mode || center || zoom || fit) setWorkspace(Workspace::Map);
    if (mode) setMode(Mode(m - std::begin(kMcpModes)));
    if (fit) fitMap();
    if (center || zoom) {
        mapZoomGlideStop();
        gState.gameView = false;
        int w = 0, h = 0;
        viewSize(w, h);
        const float x = center ? float(center->items[0].n) : gState.camX + w / (2 * gState.zoom);
        const float y = center ? float(center->items[1].n) : gState.camY + h / (2 * gState.zoom);
        if (zoom) gState.zoom = float(zoom->n);
        gState.camX = x - w / (2 * gState.zoom);
        gState.camY = y - h / (2 * gState.zoom);
        clampCamera();
        gState.dirty = true;
    }
    return mcpEditorState();
}

bool mcpCurrentRevision(const stardraft::Json& request, const Editor& ed) {
    return request.str("expect") == mcpRevision(ed);
}

std::string mcpSelect(const stardraft::Json& request) {
    if (!docOpen()) return mcpError("No map is open in the managed editor.");
    Editor& ed = *gState.ed;
    typingFlush();
    if (!mcpCurrentRevision(request, ed)) return mcpError("The active map changed. Inspect it again before selecting objects.");
    if (ed.inStroke() || gState.drag != Drag::None) return mcpError("The current map gesture is still in progress.");
    const std::string kind = request.str("kind");
    if (kind == "terrain") {
        std::vector<std::pair<int, int>> tiles;
        if (const auto* area = request.get("area")) {
            if (area->type != stardraft::Json::Type::Array || area->items.size() != 4 ||
                std::any_of(area->items.begin(), area->items.end(), [](const auto& v) {
                    return v.type != stardraft::Json::Type::Number || v.n < 0 || v.n > 65536 || std::floor(v.n) != v.n;
                })) return mcpError("Use four nonnegative map pixel coordinates.");
            const int l = int(area->items[0].n), t = int(area->items[1].n);
            const int r = int(area->items[2].n), b = int(area->items[3].n);
            if (l >= r || t >= b || r > ed.width() * 32 || b > ed.height() * 32) return mcpError("The selection must be inside the map.");
            for (int y = t / 32; y * 32 < b; ++y)
                for (int x = l / 32; x * 32 < r; ++x) tiles.emplace_back(x, y);
        }
        setWorkspace(Workspace::Map);
        setMode(Mode::Terrain);
        setTerrainSelTiles(tiles);
        gState.dirty = true;
        return "{\"ok\":true,\"selected\":" + std::to_string(tiles.size()) + "}";
    }
    const auto* ids = request.get("ids");
    if (!ids || ids->type != stardraft::Json::Type::Array) return mcpError("Supply the list of selected object IDs.");
    Mode mode;
    size_t size;
    if (kind == "unit_indices") mode = Mode::Units, size = ed.units().size();
    else if (kind == "doodads") mode = Mode::Doodads, size = ed.doodads().size();
    else if (kind == "sprites") mode = Mode::Sprites, size = ed.sprites().size();
    else if (kind == "locations") mode = Mode::Locations, size = ed.locationCount();
    else return mcpError("Unknown selection kind.");
    std::vector<int> selected;
    for (const auto& value : ids->items) {
        const double index = value.n - (mode == Mode::Locations ? 1 : 0);
        if (value.type != stardraft::Json::Type::Number || index < 0 || index >= double(size) ||
            std::floor(index) != index || (mode == Mode::Locations && !ed.locationUsed(int(index))))
            return mcpError("An object in the selection does not exist.");
        selected.push_back(int(index));
    }
    std::sort(selected.begin(), selected.end());
    selected.erase(std::unique(selected.begin(), selected.end()), selected.end());
    setWorkspace(Workspace::Map);
    setMode(mode);
    if (mode == Mode::Units) {
        ed.clearSelection();
        for (const int index : selected) ed.select(index, true);
    } else if (mode == Mode::Locations) {
        ed.selectLocation(-1);
        for (const int index : selected) ed.addLocationSelection(index);
    } else if (mode == Mode::Doodads) gState.selDoodads = selected;
    else gState.selSprites = selected;
    gState.dirty = true;
    shellMenusChanged();
    return "{\"ok\":true,\"selected\":" + std::to_string(selected.size()) + "}";
}

std::string mcpEditable(const Editor& ed) {
    if (ed.isProtectedMap()) return "This editor has opened the map as view-only.";
    if (ed.inStroke() || gState.drag != Drag::None) return "The current map gesture is still in progress.";
    if (collabMapShared()) return "This map uses StarDraft's shared-session editing rules.";
    if (modTab()) return "Live batches for modded maps require the mod's edit engine.";
    if (ed.archiveFile(kLayersFile)) return "Live batches for maps with editable layers require a target layer.";
    return {};
}

std::string mcpSnapshotMap(const stardraft::Json& request, Editor& ed, const fs::path& path) {
    typingFlush();
    if (ed.isProtectedMap()) return mcpError("This editor has opened the map as view-only.");
    if (ed.inStroke() || gState.drag != Drag::None) return mcpError("The current map gesture is still in progress.");
    if (request.boolean("editable", false)) {
        const std::string error = mcpEditable(ed);
        if (!error.empty()) return mcpError(error);
        if (!mcpCurrentRevision(request, ed)) return mcpError("The active map changed. Inspect it again before editing.");
    }
    std::vector<ArchiveFile> files = ed.archiveFiles();
    // The disk settings can lag behind edits to the live mask. Give the CLI the active mask with the exact CHK.
    const auto previous = std::find_if(files.begin(), files.end(), [](const ArchiveFile& f) { return f.name == kMapSettingsFile; });
    std::map<std::string, Settings::Value> settings;
    std::map<std::string, std::string> foreign;
    if (previous != files.end()) Settings::fromText(std::string(previous->data.begin(), previous->data.end()), settings, &foreign);
    const auto protection = Editor::protectedTilesText(ed.protectedTiles(), ed.width(), ed.height());
    foreign.erase("ProtectedTerrain");
    if (protection.empty()) settings.erase("ProtectedTerrain");
    else settings["ProtectedTerrain"] = protection;
    const auto text = Settings::toText(settings, &foreign);
    if (previous != files.end()) previous->data.assign(text.begin(), text.end());
    else if (!protection.empty()) files.push_back({kMapSettingsFile, Bytes(text.begin(), text.end())});
    std::string error;
    if (!writeMap(path, ed.chk().serialize(), files, error)) return mcpError(error);
    return mcpEditorState();
}

std::string mcpCommitMap(const stardraft::Json& request, Editor& ed, const fs::path& path) {
    typingFlush();
    const std::string reason = mcpEditable(ed);
    if (!reason.empty()) return mcpError(reason);
    if (!mcpCurrentRevision(request, ed)) return mcpError("The active map changed while the batch was prepared. Inspect it and retry.");
    std::error_code ec;
    if (const auto size = fs::file_size(path, ec); ec || size > 64 * 1024 * 1024)
        return mcpError("The prepared scenario could not be read.");
    std::ifstream in(path, std::ios::binary);
    if (!in) return mcpError("The prepared scenario could not be opened.");
    const Bytes raw((std::istreambuf_iterator<char>(in)), {});
    Editor edited(ed.gameData());
    std::string error;
    if (!edited.openChk(Chk::parse(raw), error)) return mcpError(error);
    const std::string protection = request.str("protection");
    std::vector<uint8_t> mask;
    if (!protection.empty() && !Editor::protectedTilesFromText(protection, edited.width(), edited.height(), mask))
        return mcpError("Invalid prepared terrain mask.");
    edited.setProtectedTiles(std::move(mask));
    const auto doodads = ed.doodads();
    const auto sprites = ed.sprites();
    const bool sizeChanged = ed.width() != edited.width() || ed.height() != edited.height();
    if (!ed.takeBatchEdit(edited)) return mcpError("The active map could not accept this batch.");
    if (gSim.shown) simClose();
    keepItemSelection(gState, doodads, sprites);
    gState.terrainRev = 0;
    rebuildList(gState);
    shellPaletteRebuilt();
    shellPaletteChanged();
    if (sizeChanged) fitMap();
    shellMenusChanged();
    gState.dirty = true;
    updateTitle();
    return mcpEditorState();
}

std::string mcpRenderMap(const stardraft::Json& request, const fs::path& path) {
    if (gState.ed->isProtectedMap()) return mcpError("This editor has opened the map as view-only.");
    MapImageOptions options;
    const std::string area = request.str("area", "whole");
    if (area == "view") options.area = MapImageArea::View;
    else if (area == "selection") options.area = MapImageArea::Selection;
    else if (area != "whole") return mcpError("Choose whole, view, or selection.");
    options.px = request.integer("pixels_per_tile", 8);
    if (std::none_of(std::begin(kMapImageScales), std::end(kMapImageScales),
                     [&](const auto& scale) { return scale.px == options.px; }))
        return mcpError("Choose 4, 8, 16, 32, or 64 pixels per tile.");
    options.units = request.boolean("units", true);
    options.doodads = request.boolean("doodads", true);
    options.sprites = request.boolean("sprites", true);
    options.grid = request.boolean("grid", false);
    options.locations = request.boolean("locations", false);
    const auto size = mapImageSize(options);
    if (size.x <= 0 || size.y <= 0 || int64_t(size.x) * size.y > 32000000)
        return mcpError("Render a smaller area or use fewer pixels per tile.");
    std::string error;
    auto job = shellMapImageJob(options, path, error);
    if (!job) return mcpError(error);
    while (job->done() < job->parts()) if (!job->step(error)) return mcpError(error);
    if (!job->finish(error)) return mcpError(error);
    return "{\"ok\":true,\"width\":" + std::to_string(size.x) + ",\"height\":" + std::to_string(size.y) + "}";
}
