// Protected terrain (core.inc): the map's tiles that no terrain edit changes (Editor::protectTiles). The terrain
// selection's right-click menu protects and unprotects them; View > Map content > Protected terrain shows them over the map.
// The game does not read them: they are in the map's data in its archive (Editor::mapValue "ProtectedTerrain"), which
// the open reads and each save writes, so they go with the map file.

// The right-click menu of a terrain selection: Protect terrain, Unprotect terrain (its tiles).
int protectedInSelection(const Editor& ed) {
    int n = 0;
    for (auto [x, y] : terrainSelTiles()) n += ed.tileProtected(x, y);
    return n;
}
void protectSelection(bool on) {
    AppState& app = shellState();
    if (!app.ed) return;
    const int n = app.ed->protectTiles(terrainSelTiles(), on);
    if (n) {
        std::wstring t = n == 1 ? tr(on ? L"Protected 1 tile" : L"Unprotected 1 tile") : tr(on ? L"Protected %d tiles" : L"Unprotected %d tiles");
        if (const size_t at = t.find(L"%d"); at != std::wstring::npos) t.replace(at, 2, std::to_wstring(n));
        setMessage(t);
    }
    shellMenusChanged();
    app.dirty = true;
}

// View > Map content > Protected terrain: a yellow fill over the protected tiles, put together into rectangles (the same run
// of tiles on rows one under the other: one rectangle). Made again when the mask or the theme changes. Only in Terrain
// mode (the protection is for the terrain tools).
struct ProtectedLayer {
    const Editor* editor = nullptr;
    uint64_t revision = 0;
    bool light = false;
    std::vector<render::RectDraw> fills;
} gProtectedLayer;

void shellRelayout();  // (the shell)
void addProtectedLayer(const Editor& ed, render::Scene& s) {
    if (static bool had = false; ed.isOpen() && had != ed.hasProtectedTiles()) {  // (the tool strip's Paint to protected terrain comes and goes)
        had = ed.hasProtectedTiles();
        shellPost([] { shellRelayout(), shellToolsChanged(); });
    }
    if (!gLayers.protectedTerrain || shellState().mode != Mode::Terrain || !ed.isOpen() || !ed.hasProtectedTiles()) return;
    ProtectedLayer& l = gProtectedLayer;
    if (l.editor != &ed || l.revision != ed.protectedRevision() || l.light != gLightTheme) {
        l.editor = &ed, l.revision = ed.protectedRevision(), l.light = gLightTheme;
        l.fills.clear();
        const uint32_t fill = gLightTheme ? 0xE8C00040u : 0xFFE05040u;
        // The rectangles: each row's runs, joined with the same run of the row above.
        struct Box {
            int x0, x1, y0;
        };
        std::vector<Box> open, next;
        auto emit = [&](const Box& b, int y1) {
            const float left = b.x0 * 32.0f, right = b.x1 * 32.0f, top = b.y0 * 32.0f, bottom = y1 * 32.0f;
            render::RectDraw d;
            d.x0 = left, d.y0 = top, d.x1 = right, d.y1 = bottom, d.rgba = fill, d.fill = true;
            l.fills.push_back(d);
        };
        const int w = ed.width(), h = ed.height();
        for (int y = 0; y <= h; ++y) {
            next.clear();
            size_t i = 0;
            for (int x = 0; y < h && x < w;) {
                if (!ed.tileProtected(x, y)) {
                    ++x;
                    continue;
                }
                int e = x;
                while (e < w && ed.tileProtected(e, y)) ++e;
                Box run{x, e, y};
                while (i < open.size() && open[i].x0 < x) emit(open[i], y), ++i;
                if (i < open.size() && open[i].x0 == x && open[i].x1 == e) run.y0 = open[i].y0, ++i;
                next.push_back(run);
                x = e;
            }
            for (; i < open.size(); ++i) emit(open[i], y);
            std::swap(open, next);
        }
    }
    addRectsInView(s.rects, l.fills);  // (only those the view shows: core/map_edit.inc)
}

// View > Map content > Protected terrain.
void toggleProtectedLayer() {
    gLayers.protectedTerrain = !gLayers.protectedTerrain;
    setMessage(gLayers.protectedTerrain ? std::wstring(tr(L"Protected terrain shows"))
                                        : std::wstring(tr(L"Protected terrain is hidden (View > Map content shows it again)")));
    shellMenusChanged();
    shellState().dirty = true;
}

// --check protect (the snapshot test): the protected tiles, how many of them have other tiles (MTXM or TILE) than the
// map file has, how many other tiles do, and the next undo step's name.
bool protectCheck(const std::string& what, std::string& out) {
    if (what != "protect") return false;
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return out = "protect: no map open (WRONG)\n", true;
    const Editor& ed = *app.ed;
    Bytes raw;
    std::string err;
    if (!readMapFile(ed.path(), raw, err)) return out = "protect: could not read the map file: " + err + " (WRONG)\n", true;
    const Chk file = Chk::parse(raw);
    const TerrainLayer fileMtxm = readTerrain(file, "MTXM"), fileTile = readTerrain(file, file.has("TILE") ? "TILE" : "MTXM");
    const TerrainLayer mtxm = readTerrain(ed.chk(), "MTXM"), tile = readTerrain(ed.chk(), ed.chk().has("TILE") ? "TILE" : "MTXM");
    int n = 0, changed = 0, others = 0;
    for (int y = 0; y < ed.height(); ++y)
        for (int x = 0; x < ed.width(); ++x) {
            const size_t i = size_t(y) * ed.width() + size_t(x);
            if (i >= mtxm.tiles.size() || i >= fileMtxm.tiles.size() || i >= tile.tiles.size() || i >= fileTile.tiles.size()) continue;
            const bool differs = mtxm.tiles[i] != fileMtxm.tiles[i] || tile.tiles[i] != fileTile.tiles[i];
            if (ed.tileProtected(x, y)) ++n, changed += differs;
            else others += differs;
        }
    const Editor::StepName step = ed.canUndo() ? ed.undoStepName(0) : Editor::StepName{};
    std::string name = step.text;
    if (const size_t at = name.find("%d"); at != std::string::npos) name.replace(at, 2, std::to_string(step.count));
    out = "protect: " + std::to_string(n) + " protected tiles, " + std::to_string(changed) + " of them changed" +
          (changed ? " (WRONG)" : n ? " (yes)" : " (none protected)") + "; " + std::to_string(others) + " other tiles changed; " +
          std::to_string(protectedInSelection(ed)) + " protected in the selection; layer " + (gLayers.protectedTerrain ? "on" : "off") +
          "; undo: " + (name.empty() ? "none" : name) + "\n";
    return true;
}
