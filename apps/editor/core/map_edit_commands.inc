void mapLayersDragStop();
void mapLayersDelete();
void mapLayersCurrentDuplicate();
void mapLayersCurrentRename();
void mapLayersSync();
bool mapLayersOnLayer();
void mapLayersSelectAll();
bool mapLayersHaveStack(const Editor& ed);
bool mapLayersActiveRefuses();
bool mapLayersMoveTerrain(Editor& ed, const std::vector<std::pair<int, int>>& cells, bool iso, int rx, int ry, int tileDx, int tileDy);
bool mapLayersActiveLocked();
bool mapLayersDeleteSelection(const std::vector<std::pair<int, int>>& tiles);  // (core/map_layers.inc)
// The Map workspace's Edit and Options commands (portable, core.inc; moved from main.cpp's commandBody): copy, cut,
// paste, duplicate, delete and select all of the active mode, the snap and place rules of each kind, the terrain copy,
// View > Grid size and the town areas, the player keys (1 to 0; in Terrain mode they pick a terrain), the tool keys (V, B, A, F), the side bar's keys
// (Ctrl+1 to Ctrl+9), File > Close and Close all, the next and previous tab, and Help > Report an issue. Both programs'
// command() call commandMapEdit after commandPortable. mapMenuCheck and mapMenuGrayed are these items' checks and gray
// rules for both programs' menus. The keys of the commands are in core/keymap.inc.

void command(int id);
void setMessage(const std::wstring& m);
void setPlayer(AppState& app, int i);
void rebuildList(AppState& app);
void fillToolCombo(AppState& app);
void setTerrainRect(bool rect);
void stripToolByKey(int key);
void pathOverlayToggle(int id);
void pathOverlaySize(int id);
void saveDock();
void setMode(Mode m);
void cancelMirroredCopy();
void renameSelectedLocation();
AppState::LocationCopy locationCopyOf(const Editor& ed, int l);
std::wstring locationsText(const Editor& ed, const std::vector<int>& locs);
void deleteSelectedLocations();
bool spriteIsOverlay(const AppState& app, int i);
bool closeDoc(int i);
void activateDoc(int i);
void openStartPage();
bool confirmDiscard();
void mapPageClose();
void forgetProject(const EudProject* pr);
int railItemId(size_t n);
std::wstring issueNewUrl();  // core/feedback_send.inc: the repository's new issue page

// Closes all the tabs (each asks to be saved first; Cancel stops it). `reopen`: each closed tab's project folder or map
// file, as it is after its save question (an untitled map saved then has its new name). False: canceled.
bool closeAllDocs(std::vector<std::wstring>* reopen = nullptr) {
    AppState& app = shellState();
    mapPickCancel(true);  // (a trigger value's pick on the map stops first: its mode, layers and workspace come back)
    while (!gDocs.empty()) {
        int i = gActive >= 0 ? gActive : 0;
        activateDoc(i);
        if (!confirmDiscard()) return false;
        if (const auto& mod = gDocs[size_t(i)].mod; reopen && mod) reopen->push_back(mod->folder().wstring());
        if (reopen && !gDocs[size_t(i)].page) {
            if (const auto& pr = gDocs[size_t(i)].project) reopen->push_back(pr->folder().wstring());
            else if (app.ed && !app.ed->path().empty()) reopen->push_back(app.ed->path().wstring());
        }
        mapPageClose();
        mapLayersDragStop();  // (before its editor goes; core/map_layers.inc)
        app.ed.reset();
        shellForgetAnims();
        forgetProject(gDocs[size_t(i)].project.get());
        forgetGameMod(gDocs[size_t(i)].mod.get());
        gDocs.erase(gDocs.begin() + i);
        gActive = -1;
        if (!gDocs.empty()) activateDoc(std::min(i, int(gDocs.size()) - 1));
    }
    updateTitle();  // (no tab: the closed maps' names go from the title bar)
    return true;
}

// The terrain or tiles copied last, in any map (Copy, Cut, R in Terrain mode): a paste in another map of the same tileset
// pastes them too (GitHub #146). One copy for all maps, as the system's clipboard.
struct SharedTerrainCopy {
    Editor::TerrainCopies copies;
    uint16_t era = 0;
    bool any = false;
};
SharedTerrainCopy gTerrainCopy;
extern const wchar_t* kTilesetNames[8];  // (palette_items.inc)
// After a copy (or a turn of it) in `ed`: it is the copy of all maps.
uint64_t gTerrainCopyRevision = 0;  // (each copy, cut or turn of the terrain copy: the paste's preview is made again)
void shareTerrainCopy(const Editor& ed) { cancelMirroredCopy(); gTerrainCopy = {ed.terrainCopies(), ed.era(), true}, ++gTerrainCopyRevision; }
// The copy of all maps into `ed` (a map that shows, or a paste): nothing when it is of another tileset. True when the
// copy is of another tileset.
bool takeTerrainCopy(Editor& ed) {
    if (!gTerrainCopy.any) return false;
    if (gTerrainCopy.era != ed.era()) return ed.setTerrainCopies({}), true;
    ed.setTerrainCopies(gTerrainCopy.copies);
    return false;
}
// The units copied last, in any map (Copy, Cut, Duplicate, and a turn or owner of the copy): a paste in another map
// pastes them too, as the terrain's copy. Doodads, sprites and locations: the app's (one for all maps already).
struct SharedUnitCopy {
    std::vector<Unit> units;
    bool any = false;
};
SharedUnitCopy gUnitCopy;
void shareUnitCopy(const Editor& ed) { gUnitCopy = {ed.clipboard(), true}; }
// A turn or owner of the copy while it pastes in `ed`: the same to the copy of all maps (its units of unit types that
// `ed` does not have too, which ed's copy leaves out).
void turnUnitCopy(int turn, bool upDown) {
    for (Unit& u : gUnitCopy.units) {
        const int x = int16_t(u.x), y = int16_t(u.y);
        const int nx = turn > 0 ? -y : turn < 0 ? y : upDown ? x : -x, ny = turn > 0 ? x : turn < 0 ? -x : upDown ? -y : y;
        u.x = uint16_t(int16_t(nx)), u.y = uint16_t(int16_t(ny));
    }
}
void ownerUnitCopy(const Editor& ed, uint8_t owner) {
    for (Unit& u : gUnitCopy.units)
        if (u.type < ed.unitTypes().size() && u.owner != owner && !ed.staysNeutral(u.type))
            u.owner = owner, u.validProps = uint16_t(u.validProps | UnitProp::Owner);
}
// The units' copy of all maps into `ed` (a map that shows, or a paste); those of unit types it does not have stay out.
void takeUnitCopy(Editor& ed) {
    if (gUnitCopy.any) ed.setClipboard(gUnitCopy.units);
}

// A pasted location's name, so that each location has its own (Discord #dev feedback #152). The copy keeps the original name:
// another map may not have it (GitHub feedback #401).
std::string pastedLocationName(const Editor& ed, const std::string& name) {
    std::set<std::string> used;
    for (int i = 0; i < ed.locationCount(); ++i)
        if (ed.locationUsed(i)) used.insert(ed.locationName(i));
    return stardraft::pastedLocationName(name, used);
}

// Pasting locations: a click puts the copied locations with the copy's middle at the mouse. Each whole location (its
// size, inversion and elevations, a name of its own); one undo step. The pasted ones are selected.
void pasteLocationsAt(AppState& app, float wx, float wy) {
    int dx, dy;
    locationPasteShift(app, wx, wy, dx, dy);
    std::vector<int> made;
    app.ed->beginStroke();
    for (const auto& c : app.locationClip) {
        const Rect r{c.rect.left + dx, c.rect.top + dy, c.rect.right + dx, c.rect.bottom + dy};
        const int i = app.ed->createLocation(r, c.inverted != 0, c.inverted, pastedLocationName(*app.ed, c.name), c.elevation);
        if (i < 0) break;
        made.push_back(i);
    }
    app.ed->endStroke();
    app.ed->selectLocation(-1);
    for (int i : made) app.ed->addLocationSelection(i);
    rebuildList(app);
    app.dirty = true;
    if (made.empty()) return setMessage(L"All location slots are in use");
    setMessage(tr(L"Pasted ") + locationsText(*app.ed, made) +
               (made.size() < app.locationClip.size() ? tr(L" (all location slots are in use: ") + std::to_wstring(app.locationClip.size() - made.size()) + tr(L" not pasted)")
                                                       : L". To stop, right-click or press Esc."));
}

// Edit > Paste in the active mode: the copy follows the mouse (click to place it; again for more; right-click or Esc
// stops).
bool stampsPasteText();  // (stamps.inc: custom terrain as text on the clipboard)
void pasteMapCopy(AppState& app) {
    cancelMirroredCopy();
    if (app.ed && (app.mode == Mode::Doodads || app.mode == Mode::Sprites)) {  // the copy follows the mouse: click to place it
        const bool dd = app.mode == Mode::Doodads;
        if ((dd ? app.doodadClip : app.spriteClip).empty())
            return setMessage(dd ? tr(L"Nothing copied: select doodads and press Ctrl+C") : tr(L"Nothing copied: select sprites and press Ctrl+C"));
        if (dd && app.doodadClipEra != app.ed->era())  // (another map's: its tileset's doodads)
            return setMessage(tr(L"The copied doodads are ") + std::wstring(tr(kTilesetNames[app.doodadClipEra & 7])) +
                              L" doodads. They paste only into a map of that tileset.");
        app.toolByMode[int(app.mode)] = 0;
        app.palette = -1, shellPaletteChosen().clear();
        app.pastingItems = true;
        shellPaletteChanged(), fillToolCombo(app);
        app.dirty = true;
        setMessage(L"Click to place the copy. R turns it, M mirrors it, Esc stops.");
        return;
    }
    if (app.ed && app.mode == Mode::Locations) {  // the copy follows the mouse: click to paste it (Discord #dev feedback #151)
        if (app.locationClip.empty()) return setMessage(L"Nothing copied: select a location and press Ctrl+C");
        app.pastingItems = true;
        app.dirty = true;
        setMessage(L"Click to place the copy. Esc stops.");
        return;
    }
    if (app.ed && app.mode == Mode::Terrain && stampsPasteText()) return;  // (custom terrain as text: the Brush)
    if (app.ed && app.mode == Mode::Terrain) {
        // The copy of the other terrain mode (tiles copied in Rectangle, terrain in Isometric): to that mode, then paste
        // it (GitHub feedback #83: Ctrl+V did nothing).
        const bool otherTileset = takeTerrainCopy(*app.ed);  // (the copy of another map)
        if (app.terrainRect ? !app.ed->hasTileClipboard() : !app.ed->hasTerrainClipboard()) {
            if (otherTileset)
                return setMessage(tr(L"The copied terrain is ") + std::wstring(tr(kTilesetNames[gTerrainCopy.era & 7])) +
                                  L" terrain. It pastes only into a map of that tileset.");
            if (!(app.terrainRect ? app.ed->hasTerrainClipboard() : app.ed->hasTileClipboard()))
                return setMessage(L"Nothing copied: select terrain with the Select tool and press Ctrl+C");
            setTerrainRect(!app.terrainRect);
        }
        app.toolByMode[int(Mode::Terrain)] = TSelect;
        fillToolCombo(app);
        app.terrainPasting = true;
        setTerrainSelTiles({});  // (the selection goes: the copy follows the mouse)
        app.dirty = true;
        if (mapLayersOnLayer() && (app.terrainRect || (!app.ed->mirrors() && app.ed->turns() <= 1))) return setMessage(L"Paste on the layer: click to place it, and then drag to move it. R turns it, M mirrors it. Right-click or Esc stops.");
        setMessage(app.terrainRect ? L"Click to place the tiles. R turns them, M mirrors them, Esc stops."
                                   : L"Click to place the terrain. R turns it, M mirrors it, Esc stops.");
        return;
    }
    if (app.ed) takeUnitCopy(*app.ed);  // (the copy of another map)
    if (!app.ed || !app.ed->canPaste()) return;
    if (app.mode != Mode::Units) return;  // the units' copy pastes in Units
    app.ed->clearSelection();  // (the selection goes: the copy follows the mouse; 1 to 9 give it to a player)
    app.pasting = true;
    app.dirty = true;
    setMessage(tr(L"Paste ") + std::to_wstring(app.ed->clipboard().size()) +
               L" units: click to place them. R turns them, M mirrors them, Esc stops.");
}

// Rectangle's copy of the terrain selection (the tile clipboard): the tiles of its box, those outside its shape or (a
// selection made with Shift and Ctrl) its mask left out. False: nothing to copy.
bool copySelectedTiles(Editor& ed) {
    cancelMirroredCopy();
    const AppState& app = appState();
    const Rect& r = app.terrainSel;
    const bool masked = !app.terrainSelMask.empty();
    if (!app.hasTerrainSel || !ed.copyTiles(r.left / 32, r.top / 32, (r.right - 1) / 32, (r.bottom - 1) / 32, masked ? Editor::SelectShape::Rect : selectShape()))
        return false;
    if (!masked) return true;
    Editor::TerrainCopies c = ed.terrainCopies();  // (each of its tiles: the map's tile it came from, as copyTiles clamps the box)
    const int x0 = std::max(0, r.left / 32), y0 = std::max(0, r.top / 32), w = c.tiles.width;
    for (size_t i = 0; i < c.tiles.values.size() && w > 0; ++i)
        if (!terrainSelHas(x0 + int(i % size_t(w)), y0 + int(i / size_t(w)))) c.tiles.values[i] = 0xFFFF;
    ed.setTerrainCopies(c);
    return true;
}

#include "mirrored_copy.inc"

// Edit > Copy in the active mode (the terrain selection, the tiles, the doodads, the sprites, the location or the units).
std::string shellClipboardText();  // (shell_sdl.inc)
extern std::string gClipboardAtCopy;  // (stamps.inc: the clipboard's text at the map's last Ctrl+C)
extern bool gMapCopied;
// Isometric's copy of the terrain selection: its box in its shape, or (a selection of any form: its mask) its tiles.
bool copySelectedTerrainOf(Editor& ed, const AppState& app, const Rect& r) {
    if (app.terrainSelMask.empty()) return ed.copyTerrain(r, app.copyUnitsWithTerrain, app.copyDoodadsWithTerrain, selectShape());
    return ed.copyTerrain(r, app.copyUnitsWithTerrain, app.copyDoodadsWithTerrain, Editor::SelectShape::Rect, [](int x, int y) { return terrainSelHas(x, y); });
}
bool copySelectedTerrain(AppState& app, const Rect& r) { return copySelectedTerrainOf(*app.ed, app, r); }
void copyMapSelection(AppState& app) {
    cancelMirroredCopy();
    if (app.mode == Mode::Terrain) gClipboardAtCopy = shellClipboardText(), gMapCopied = true;  // (newer than that text)
    if (app.mode == Mode::Terrain && app.terrainRect) {
        if (!copySelectedTiles(*app.ed))
            setMessage(L"Select an area with the Select tool first");
        else if (gTiles->solid)  // (Solid: the Brush places the terrain; Ctrl+V pastes the copy)
            shareTerrainCopy(*app.ed), setMessage(tr(L"Copied ") + std::to_wstring(app.ed->tileClipboardWidth()) + L" x " + std::to_wstring(app.ed->tileClipboardHeight()) + tr(L" tiles"));
        else
            shareTerrainCopy(*app.ed), tilesStampFromCopy();  // the copy is the Brush's stamp too (Discord feedback #49)
    } else if (app.mode == Mode::Terrain) {
        if (app.hasTerrainSel && copySelectedTerrain(app, app.terrainSel))
            shareTerrainCopy(*app.ed), setMessage(L"Copied the terrain selection");
        else if (app.hasTerrainSel && copySelectedTiles(*app.ed)) {
            // (no whole diamond in the selection, or no ISOM there to copy: its tiles, in Rectangle; GitHub #235)
            void setTerrainKind(int kind);  // (views_toolstrip.inc)
            const std::vector<std::pair<int, int>> tiles = terrainSelTiles();  // (in Isometric's shape: the tiles copied)
            shareTerrainCopy(*app.ed);
            setTerrainKind(3);
            setTerrainSelTiles(tiles);  // (the selection stays: those tiles, in Rectangle)
            setMessage(tr(L"Copied ") + std::to_wstring(app.ed->tileClipboardWidth()) + L" x " + std::to_wstring(app.ed->tileClipboardHeight()) +
                       L" tiles, in Rectangle: the selection has no whole isometric diamond. Ctrl+V pastes them.");
        } else
            setMessage(L"Select an area with the Select tool first");
    } else if (app.mode == Mode::Doodads || app.mode == Mode::Sprites) {
        const bool dd = app.mode == Mode::Doodads;
        std::vector<Editor::ItemAt> items;
        for (int i : dd ? app.selDoodads : app.selSprites) {
            if (dd && i >= 0 && i < int(app.ed->doodads().size())) {
                const Doodad& d = app.ed->doodads()[size_t(i)];
                items.push_back({d.id, d.x, d.y, d.owner, app.ed->doodadDisabled(i) ? SpriteFlag::Disabled : uint16_t(0)});  // (a disabled door stays one)
            } else if (!dd && i >= 0 && i < int(app.ed->sprites().size())) {
                const MapSprite& sp = app.ed->sprites()[size_t(i)];
                items.push_back({sp.id, sp.x, sp.y, sp.owner, uint16_t(sp.flags & (SpriteFlag::DrawAsSprite | SpriteFlag::Disabled))});
            }
        }
        if (items.empty()) return setMessage(dd ? L"Select doodads first" : L"Select sprites first");
        // From the middle of the group: a paste puts the middle at the mouse.
        int cx = 0, cy = 0;
        for (const auto& it : items) cx += it.x, cy += it.y;
        cx /= int(items.size()), cy /= int(items.size());
        for (auto& it : items) it.x -= cx, it.y -= cy;
        (dd ? app.doodadClip : app.spriteClip) = items;
        if (dd) app.doodadClipEra = app.ed->era();
        setMessage(tr(L"Copied ") + std::to_wstring(items.size()) + (dd ? tr(L" doodads") : tr(L" sprites")));
    } else if (app.mode == Mode::Locations) {
        const std::vector<int> locs = app.ed->selectedLocations();
        if (locs.empty()) return setMessage(L"Select location first");
        app.locationClip.clear();
        for (int l : locs) app.locationClip.push_back(locationCopyOf(*app.ed, l));
        setMessage(tr(L"Copied ") + locationsText(*app.ed, locs));
    } else {
        if (app.ed->selection().empty()) return setMessage(L"Select units first");  // (the copy of all maps stays)
        app.ed->copySelection(), shareUnitCopy(*app.ed), setMessage(tr(L"Copied ") + std::to_wstring(app.ed->selection().size()) + tr(L" units"));
    }
}

// Edit > Cut in the active mode: its copy, then its delete (terrain: null tiles in its place).
void cutMapSelection(AppState& app) {
    cancelMirroredCopy();
    if (app.mode == Mode::Units) {
        if (app.ed->selection().empty()) return setMessage(L"Select units first");  // (the copy of all maps stays)
        app.ed->copySelection(), shareUnitCopy(*app.ed), app.ed->deleteSelection();
        return;
    }
    if (app.mode != Mode::Terrain) {
        command(ID_EDIT_COPY), command(ID_EDIT_DELETE);
        return;
    }
    if (!app.hasTerrainSel) return setMessage(L"Select an area with the Select tool first");
    if (mapLayersActiveLocked()) return setMessage(L"The layer is locked: nothing changed");
    // Terrain: copy it, then null tiles in its place (black; nothing can walk or build there).
    const Rect& r = app.terrainSel;
    const bool copied = app.terrainRect ? copySelectedTiles(*app.ed) : copySelectedTerrain(app, r);
    if (!copied) return setMessage(L"Nothing to cut there: make the selection larger");  // (a small diamond with no corner)
    shareTerrainCopy(*app.ed);
    app.ed->beginStroke();  // the units and the tiles: one undo step
    if (app.copyUnitsWithTerrain && !app.terrainRect) {  // the copied units go too (air units: the null tiles would not remove them)
        app.ed->clearSelection();
        for (int i = 0; i < int(app.ed->units().size()); ++i)
            if (const Unit& u = app.ed->units()[size_t(i)]; app.terrainSelMask.empty() ? Editor::inSelectShape(r, selectShape(), u.x, u.y) : terrainSelHas(u.x / 32, u.y / 32))
                app.ed->select(i, true);
        app.ed->deleteSelection();
    }
    const std::vector<std::pair<int, int>> cells = terrainSelTiles();  // the tiles whose middle is in the selection's shape (or its mask)
    const int n = app.ed->placeTileCells(cells, 0);  // tile 0: the null tile
    app.ed->endStroke();
    app.ed->takeUnitsRemovedByTerrain();  // (the next paint's message counts only what it removes)
    mapLayersSync();  // (on a layer: NULL in its place, at once; core/map_layers.inc)
    setMessage(mapLayersOnLayer() ? L"Cut the terrain"
                                  : tr(L"Cut the terrain: ") + std::to_wstring(n) + tr(L" null tiles in its place"));
    app.dirty = true;
}

// The ground for the place that a move leaves (TER-30): for each piece of `cells`, the terrain that most of the cells round
// it have (`terrainOf`: 0 or less where a cell shows no plain terrain, as a cliff's). When none next to the piece has one,
// the cells farther out decide; the Erase terrain when none within 8 has, and in a tie that it is part of.
std::map<std::pair<int, int>, uint16_t> movedGround(const Editor& ed, const std::set<std::pair<int, int>>& cells, const std::vector<std::pair<int, int>>& steps,
                                                    const std::function<int(int, int)>& terrainOf) {
    std::map<std::pair<int, int>, uint16_t> out;
    const uint16_t erase = eraseTerrain(ed);
    for (const auto& first : cells) {
        if (out.count(first)) continue;
        std::vector<std::pair<int, int>> piece{first}, ring;
        out[first] = erase;
        std::set<std::pair<int, int>> seen;
        const auto around = [&](const std::vector<std::pair<int, int>>& from, bool grow) {
            std::vector<std::pair<int, int>> next;
            for (size_t i = 0; i < from.size(); ++i) {
                for (const auto& [dx, dy] : steps) {
                    const std::pair<int, int> at{from[i].first + dx, from[i].second + dy};
                    if (cells.count(at)) {
                        if (grow && out.emplace(at, erase).second) piece.push_back(at);
                    } else if (seen.insert(at).second) {
                        next.push_back(at);
                    }
                }
            }
            return next;
        };
        for (size_t i = 0; i < piece.size(); ++i)
            for (const auto& at : around({piece[i]}, true)) ring.push_back(at);
        uint16_t ground = 0;
        for (int steps = 0; steps < 8 && !ground && !ring.empty(); ++steps) {
            std::map<int, int> count;
            for (const auto& [x, y] : ring)
                if (const int t = terrainOf(x, y); t > 0) ++count[t];
            int most = 0;
            for (const auto& [t, n] : count)
                if (n > most || (n == most && t == erase)) most = n, ground = uint16_t(t);
            if (!ground) ring = around(ring, false);
        }
        if (ground)
            for (const auto& at : piece) out[at] = ground;
    }
    return out;
}

// The move itself: the copy (of the selection, just made) goes there, and the selection's place gets the ground round it.
void terrainMoveApply(Editor& ed, const std::vector<std::pair<int, int>>& cells, bool iso, int rx, int ry, int tileX, int tileY) {
    const auto origin = ed.terrainCopyOrigin();
    if (iso && !mapLayersOnLayer()) {
        std::set<std::pair<int, int>> rects;
        for (const auto& [tx, ty] : cells) rects.insert({tx / 2, ty});
        std::vector<CornerValue> corners;
        std::set<std::pair<int, int>> seen;
        for (const auto& [cx, cy] : rects)
            for (const auto& at : {std::pair{cx, cy}, {cx + 1, cy}, {cx, cy + 1}, {cx + 1, cy + 1}})
                if (((at.first + at.second) & 1) && seen.insert(at).second) corners.push_back({at.first, at.second, 0});
        const auto ground = movedGround(ed, seen, {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}}, [&](int x, int y) { return int(ed.isomGrid().terrainAt(x, y)); });
        for (CornerValue& c : corners) c.terrain = ground.at({c.x, c.y});
        ed.setTerrainCorners(corners);
    } else {
        // Rectangle and Tile: whole tiles of the ground round it there, with no edges fitted (TER-30). A tile that it has no ground for is
        // a null tile, and so are all of them with Options > Terrain move leaves null tiles.
        std::vector<Editor::TileAt> ground;
        if (!iso && !appState().moveLeavesNull) {
            const std::set<std::pair<int, int>> only(cells.begin(), cells.end());
            std::vector<std::pair<int, int>> rects;
            for (const auto& [tx, ty] : cells) rects.push_back({tx >> 1, ty});
            const auto terrain = movedGround(ed, only, {{-1, 0}, {1, 0}, {0, -1}, {0, 1}}, [&](int x, int y) {
                return x < 0 || y < 0 || x >= int(ed.width()) || y >= int(ed.height()) ? 0 : solidInsideTerrain(ed.terrain().tiles[size_t(y) * size_t(ed.width()) + size_t(x)]);
            });
            ground = solidTiles(rects, &only, [&](int x, int y) {
                const auto left = terrain.find({x * 2, y});
                return left != terrain.end() ? left->second : terrain.at({x * 2 + 1, y});
            }, &ed);
        }
        ed.placeTileCells(cells, 0);
        ed.placeTileValues(ground);
    }
    if (iso) ed.pasteTerrain((origin.first + rx) * 64, (origin.second + ry) * 32, appState().correction);
    else ed.pasteTiles(tileX, tileY);
}

// Terrain's Move: the selected terrain goes (dx, dy) pixels on, one undo step. Isometric: on the diamonds' grid, the terrain
// fitted there. The other kinds: the tiles as they are. The place it leaves gets the ground round it (movedGround), on a
// layer NULL, with moveLeavesNull null tiles. The copy that Ctrl+V pastes stays. Mirrors and turns do not repeat a move.
void moveSelectedTerrain(AppState& app, int dx, int dy) {
    if (!app.ed || !app.hasTerrainSel || (!dx && !dy)) return;
    Editor& ed = *app.ed;
    if (mapLayersActiveLocked()) return setMessage(L"The layer is locked: nothing changed");
    const bool iso = !app.terrainRect;
    if (iso && !ed.canPaintTerrain()) return setMessage(L"The map has no isometric terrain data: use Rectangle or Tile");
    int rx = 0, ry = 0, tileDx, tileDy;
    if (iso) {
        snapLayerMove(dx, dy, rx, ry);
        tileDx = rx * 2, tileDy = ry;
    } else {
        tileDx = int(std::lround(dx / 32.0)), tileDy = int(std::lround(dy / 32.0));
    }
    if (!tileDx && !tileDy) return;
    const std::vector<std::pair<int, int>> cells = terrainSelTiles();
    const auto selectMoved = [&] {
        std::vector<std::pair<int, int>> moved;
        for (const auto& [tx, ty] : cells) moved.push_back({tx + tileDx, ty + tileDy});
        std::erase_if(moved, [&ed](const auto& c) { return c.first < 0 || c.second < 0 || c.first >= int(ed.width()) || c.second >= int(ed.height()); });
        setTerrainSelTiles(moved);
        setMessage(L"Moved the terrain");
        app.terrainRev = 0;
        app.dirty = true;
    };
    mapLayersSync();
    if (mapLayersHaveStack(ed)) {  // (in the active layer only)
        if (!mapLayersMoveTerrain(ed, cells, iso, rx, ry, tileDx, tileDy)) return setMessage(L"The selection has no terrain on this layer");
        return selectMoved();
    }
    const Editor::TerrainCopies held = ed.terrainCopies();
    const int mirrors = ed.mirrors(), turns = ed.turns();
    const bool copied = iso ? copySelectedTerrain(app, app.terrainSel) : copySelectedTiles(ed);
    if (!copied) {
        ed.setTerrainCopies(held);
        return setMessage(L"Nothing to move there: make the selection larger");
    }
    const int tileX = iso ? 0 : app.terrainSel.left / 32 + tileDx, tileY = iso ? 0 : app.terrainSel.top / 32 + tileDy;
    ed.setMirrors(0), ed.setTurns(1);
    ed.beginStroke();  // one undo step
    if (iso && app.copyUnitsWithTerrain) {  // the copied units go with it
        ed.clearSelection();
        const Rect& r = app.terrainSel;
        for (int i = 0; i < int(ed.units().size()); ++i)
            if (const Unit& u = ed.units()[size_t(i)]; app.terrainSelMask.empty() ? Editor::inSelectShape(r, selectShape(), u.x, u.y) : terrainSelHas(u.x / 32, u.y / 32))
                ed.select(i, true);
        ed.deleteSelection();
    }
    terrainMoveApply(ed, cells, iso, rx, ry, tileX, tileY);
    ed.endStroke();
    ed.takeUnitsRemovedByTerrain();
    ed.setMirrors(mirrors), ed.setTurns(turns);
    ed.setTerrainCopies(held);
    selectMoved();
    mapLayersSync();
}

// The commands above. True when `id` is one of them (it ran); the menus follow and the map is drawn again then.
bool commandMapEdit(AppState& app, int id) {
    if (areaMeasureCommand(id)) return true;
    const bool open = app.ed && app.ed->isOpen();
    mapLayersSync();  // (the last edit is in its layer before the next one: core/map_layers.inc)
    if (notesCommand(id)) return true;  // (Notes mode: core/notes_tool.inc)
    if (elementsCommand(id)) return true;  // (Elements mode: core/elements_tool.inc)
    if (app.mode == Mode::Layers && id == ID_EDIT_DUPLICATE) return mapLayersCurrentDuplicate(), true;
    if (app.mode == Mode::Layers && id == ID_EDIT_RENAME) return mapLayersCurrentRename(), true;
    if (app.mode == Mode::Layers && id == ID_EDIT_SELECTALL) return mapLayersSelectAll(), true;
    if (app.mode == Mode::Layers && (id == ID_EDIT_CUT || id == ID_EDIT_COPY)) return true;
    if (app.mode == Mode::Layers && id == ID_EDIT_PASTE) {  // (the copy goes on the selected layer: in the mode that pastes it)
        if (!open || !(app.ed->hasTerrainClipboard() || app.ed->hasTileClipboard())) return true;
        setMode(Mode::Terrain);
    }
    if (app.mode == Mode::Layers && id == ID_EDIT_DELETE) return mapLayersDelete(), true;
    auto done = [&app] {
        shellMenusChanged();
        app.dirty = true;
        return true;
    };
    if (id == ID_CREATE_MIRRORED) {
        createMirroredVersion();
        return true;
    }
    if (id >= ID_PLAYER_1 && id < ID_PLAYER_1 + 12) {
        // While placing, the key picks the owner of what you are about to place. Otherwise, with units
        // selected (Units mode), it gives them to that player and nothing else changes. With neither, it
        // picks the player for the next placement.
        const int player = id - ID_PLAYER_1;
        // Terrain mode: the key picks the palette's terrain at that place (1 the first, 0 the tenth; the headers do not
        // count), as a click on its row does.
        if (app.ed && app.mode == Mode::Terrain && isFogTool(currentTool(app))) {  // the fog tools: 1 to 8 add or remove that player, 9 all 8
            if (player < 8) {
                const uint8_t bits = uint8_t(fogToolBits() ^ (1u << player));
                gFogTool.players = bits ? bits : fogToolBits();  // (one player at least)
            } else if (player == 8) {
                gFogTool.players = 0xFF;
            }
            if (player <= 8) {
                setMessage(fogText(tr(L"Fog of war: %ls")));
                shellToolsChanged();
                app.dirty = true;
            }
            return true;
        }
        if (app.ed && app.mode == Mode::Terrain) {
            int nth = 0;
            for (size_t i = 0; i < app.items.size(); ++i)
                if (app.items[i] >= 0 && nth++ == player) {
                    pickUnit(app, app.items[i], false);
                    setListSel(int(i));
                    shellPaletteReveal(app.items[i]);
                    return true;
                }
            return true;  // (fewer terrains listed: the key does nothing)
        }
        const bool placing = app.palette >= 0;
        if (app.ed && app.mode == Mode::Units && app.pasting) {  // pasting units: the copy goes to that player
            const size_t copied = app.ed->clipboard().size();
            app.ed->setClipboardOwner(uint8_t(player));
            ownerUnitCopy(*app.ed, uint8_t(player));
            size_t neutral = 0;  // (the copied units that stay neutral)
            for (const Unit& u : app.ed->clipboard()) neutral += app.ed->staysNeutral(u.type);
            setMessage(tr(L"Paste ") + std::to_wstring(copied) + tr(L" units for Player ") + std::to_wstring(player + 1) +
                       (neutral ? tr(L" (resources and critters stay neutral)") : L"") +
                       tr(L". Click to place them. Esc stops."));
            app.dirty = true;
            return true;
        }
        if (app.ed && app.mode == Mode::Units && !placing && !app.ed->selection().empty()) {
            const size_t selected = app.ed->selection().size();
            const int n = app.ed->setSelectionOwner(uint8_t(player));
            size_t neutral = 0;  // (the selected units that stay neutral)
            for (int i : app.ed->selection()) neutral += i >= 0 && size_t(i) < app.ed->units().size() && app.ed->staysNeutral(app.ed->units()[size_t(i)].type);
            setMessage(tr(L"Gave ") + std::to_wstring(n) + tr(L" of ") + std::to_wstring(selected) + tr(L" selected units to Player ") +
                       std::to_wstring(player + 1) + (neutral ? tr(L" (resources and critters stay neutral)") : L""));
            return true;
        }
        setPlayer(app, player);
        return true;
    }
    // Options menu: Snap to the grid of units, sprites or locations (the grid of View > Grid).
    if (id >= ID_SNAP_UNITS && id <= ID_SNAP_LOCATIONS) {
        const int kind = id - ID_SNAP_UNITS;
        bool& on = kind == 0 ? app.snapUnits : kind == 1 ? app.snapSprites : app.snapLocations;
        on = !on;
        static const wchar_t* const kinds[3][2] = {{L"Turned off snap to grid for units", L"Turned on snap to grid for units"},
                                                   {L"Turned off snap to grid for sprites", L"Turned on snap to grid for sprites"},
                                                   {L"Turned off snap to grid for locations", L"Turned on snap to grid for locations"}};
        setMessage(kinds[kind][on]);
        return done();
    }
    if (id >= ID_GRID_SIZE && id < ID_GRID_SIZE + int(std::size(kGridPresets))) {  // View > Grid: a preset
        const GridPreset& g = kGridPresets[id - ID_GRID_SIZE];
        gDock.gridW = g.px, gDock.gridH = g.h(), gDock.gridX = gDock.gridY = 0;
        app.showGrid = true, app.dirty = true;
        saveDock();
        setMessage(tr(L"Grid: ") + std::to_wstring(g.px) + (g.py ? L" x " + std::to_wstring(g.py) : std::wstring()) + tr(L" pixels"));
        return done();
    }
    if (id == ID_SYMMETRY_OPTIONS) { toggleSymmetryOptions(); return true; }
    if (id >= ID_MIRROR_KEY && id < ID_MIRROR_KEY + 7) {  // (as the tool strip's mirror buttons: in the modes that have them)
        if (!app.ed || !app.ed->isOpen() || !stripHasMirrors()) return done();
        static const int kFlags[7] = {0, Mirror::LeftRight, Mirror::TopBottom, Mirror::Diagonal, Mirror::AntiDiagonal, Mirror::IsoDiagonal, Mirror::IsoAntiDiagonal};
        static const wchar_t* const kNames[7] = {L"none", L"left and right", L"top and bottom", L"top left to bottom right", L"top right to bottom left", L"the 2:1 line from top left to bottom right", L"the 2:1 line from bottom left to top right"};
        const int k = id - ID_MIRROR_KEY, flag = kFlags[k];
        app.ed->setMirrors(flag ? app.ed->mirrors() ^ flag : 0);
        if (!flag) {
            app.ed->setTurns(1);
            auto options = app.ed->copyOptions();
            options.opposite = options.mirroredRotations = false;
            app.ed->setCopyOptions(options);
        }
        shellToolsChanged();
        app.dirty = true;
        setMessage(!flag ? std::wstring(L"Turned off the symmetry")
                         : std::wstring(tr((app.ed->mirrors() & flag) ? L"Turned on the symmetry: " : L"Turned off the symmetry: ")) + tr(kNames[k]));
        return done();
    }
    if (id >= ID_RAIL_KEY && id < ID_RAIL_KEY + 9) {
        // The side bar's items as it shows them (a classic map: Map, Map data, Map triggers, ...; a project: Map, Data,
        // Triggers, ...), so Ctrl+n goes to the n-th, in each mode.
        shellRailUpdateNow();  // (the items of this tab)
        if (const int item = railItemId(size_t(id - ID_RAIL_KEY))) command(item);
        return true;
    }
    switch (id) {
    case ID_FILE_CLOSE: closeDoc(gActive); break;
    case ID_FILE_CLOSEALL:
        if (closeAllDocs()) openStartPage();  // always keep one tab open: the start page
        break;
    case ID_TAB_NEXT:
    case ID_TAB_PREV:
        if (gDocs.size() > 1) activateDoc((gActive + (id == ID_TAB_NEXT ? 1 : int(gDocs.size()) - 1)) % int(gDocs.size()));
        break;
    case ID_HELP_ISSUE: shellOpenUrl(issueNewUrl()); return true;
    case ID_EDIT_COPY:
        if (open && app.ed->isProtectedMap()) setMessage(tr(L"The map is protected: it cannot be copied from"));
        else if (open) copyMapSelection(app);
        break;
    case ID_EDIT_TERRAINUNITS: app.copyUnitsWithTerrain = !app.copyUnitsWithTerrain; break;
    case ID_OPT_LOCWRAP: app.locationWrap = !app.locationWrap, app.dirty = true; break;
    case ID_EDIT_MOVENULL: app.moveLeavesNull = !app.moveLeavesNull, app.dirty = true; break;
    case ID_EDIT_SELNEAREST: app.selectNearestEdges = !app.selectNearestEdges, app.dirty = true; break;
    case ID_EDIT_TERRAINDOODADS: app.copyDoodadsWithTerrain = !app.copyDoodadsWithTerrain; break;
    case ID_EDIT_CUT:  // the mode's copy, then its delete
        if (open && app.ed->isProtectedMap()) setMessage(tr(L"The map is protected: it cannot be copied from"));
        else if (open) cutMapSelection(app);
        break;
    case ID_EDIT_PASTE: pasteMapCopy(app); break;
    case ID_EDIT_DUPLICATE:
        cancelMirroredCopy();
        // The active mode's copy, then its paste (the copy follows the mouse; locations: at the mouse).
        if (open && app.ed->isProtectedMap()) {  // (its copy would go to the clipboard)
            setMessage(tr(L"The map is protected: it cannot be copied from"));
            break;
        }
        if (open && app.mode != Mode::Units && app.mode != Mode::Terrain) {
            command(ID_EDIT_COPY), pasteMapCopy(app);
            break;
        }
        if (!open || app.ed->selection().empty()) {
            setMessage(L"Select units to duplicate");
            break;
        }
        setMode(Mode::Units);
        app.ed->copySelection(), shareUnitCopy(*app.ed);
        pasteMapCopy(app);
        break;
    case ID_EDIT_DELETE:
        if (!open) break;
        if (app.mode == Mode::Locations) deleteSelectedLocations();
        else if (app.mode == Mode::Sprites) {
            if (app.ed->deleteSprites(app.selSprites)) setMessage(tr(L"Deleted ") + std::to_wstring(app.selSprites.size()) + tr(L" sprites"));
            app.selSprites.clear();
        } else if (app.mode == Mode::Doodads) {
            if (app.ed->deleteDoodads(app.selDoodads)) setMessage(tr(L"Deleted ") + std::to_wstring(app.selDoodads.size()) + tr(L" doodads"));
            app.selDoodads.clear();
        } else if (app.mode != Mode::Terrain || !app.hasTerrainSel || !mapLayersDeleteSelection(terrainSelTiles())) app.ed->deleteSelection();
        break;
    case ID_EDIT_SELECTALL:  // the active mode's things
        if (!open) break;
        if (app.mode == Mode::Doodads) {
            app.selDoodads.clear();
            for (int i = 0; i < int(app.ed->doodads().size()); ++i) app.selDoodads.push_back(i);
            setMessage(tr(L"Selected ") + std::to_wstring(app.selDoodads.size()) + tr(L" doodads"));
        } else if (app.mode == Mode::Sprites) {
            app.selSprites.clear();
            for (int i = 0; i < int(app.ed->sprites().size()); ++i)
                if (!spriteIsOverlay(app, i)) app.selSprites.push_back(i);
            setMessage(tr(L"Selected ") + std::to_wstring(app.selSprites.size()) + tr(L" sprites"));
        } else if (app.mode == Mode::Units) app.ed->selectAll();
        else if (app.mode == Mode::Terrain) {  // every tile of the map (to unprotect all of it, copy it, ...)
            std::vector<std::pair<int, int>> tiles;
            tiles.reserve(size_t(app.ed->width()) * app.ed->height());
            for (int y = 0; y < app.ed->height(); ++y)
                for (int x = 0; x < app.ed->width(); ++x) tiles.push_back({x, y});
            setTerrainSelTiles(tiles);
            setMessage(tr(L"Selected all the terrain (") + std::to_wstring(app.ed->width()) + L" x " + std::to_wstring(app.ed->height()) + tr(L" tiles)"));
        } else if (app.mode == Mode::Locations) {
            app.ed->selectLocation(-1);
            for (int i = 0; i < app.ed->locationCount(); ++i)
                if (i != kAnywhereLocation) app.ed->addLocationSelection(i);
            setMessage(tr(L"Selected ") + std::to_wstring(app.ed->selectedLocations().size()) + tr(L" locations"));
        }
        break;
    case ID_EDIT_CORRECTION: app.correction = !app.correction; break;
    case ID_OPT_DRAGBACK: app.dragSnapBack = !app.dragSnapBack; break;
    case ID_OPT_DRAGOBJECTS:
        app.dragObjects = !app.dragObjects;
        setMessage(app.dragObjects ? L"Turned on dragging of units, doodads, sprites and locations" : L"Turned off dragging of units, doodads, sprites and locations");
        break;
    case ID_OPT_FUNMODE:
        if (!immersiveMode()) break;
        app.funMode = !app.funMode;
        setMessage(app.funMode ? L"Turned on immersive mode" : L"Turned off immersive mode");
        break;
    case ID_OPT_SNAPBUILDINGS:  // buildings on tile edges, or where they are placed (the unit snap is for the other units)
        app.snapBuildings = !app.snapBuildings;
        setBuildingSnap(app.snapBuildings);
        setMessage(app.snapBuildings ? L"Turned on snap to tiles for buildings" : L"Turned off snap to tiles for buildings");
        break;
    case ID_OPT_RANDOMFACING:
        app.randomFacing = !app.randomFacing;
        shellForgetAnims();  // (the animations keep the direction they started with)
        setMessage(app.randomFacing ? L"Turned on random unit direction" : L"Turned off random unit direction");
        break;
    case ID_DOODAD_KEEP:
        app.keepDoodads = !app.keepDoodads;
        for (auto& d : gDocs)
            if (d.ed) d.ed->setKeepDoodads(app.keepDoodads);
        if (app.ed) app.ed->setKeepDoodads(app.keepDoodads);
        setMessage(app.keepDoodads ? L"Turned on keep doodads when painting" : L"Turned off keep doodads when painting");
        break;
    case ID_TERRAIN_TOPROTECTED:
        app.paintToProtected = !app.paintToProtected;
        for (auto& d : gDocs)
            if (d.ed) d.ed->setPaintToProtected(app.paintToProtected);
        if (app.ed) app.ed->setPaintToProtected(app.paintToProtected);
        shellToolsChanged();  // (its check on the Terrain tool strip)
        setMessage(app.paintToProtected ? L"Turned on paint to protected terrain" : L"Turned off paint to protected terrain");
        break;
    case ID_DOODAD_TO_TERRAIN:
        app.doodadsToTerrain = !app.doodadsToTerrain;
        setMessage(app.doodadsToTerrain ? L"Turned on auto convert to terrain" : L"Turned off auto convert to terrain");
        break;
    case ID_OPT_RESDIST:
        app.resourceDistance = !app.resourceDistance;
        for (auto& d : gDocs)
            if (d.ed) d.ed->setResourceDistance(app.resourceDistance);
        if (app.ed) app.ed->setResourceDistance(app.resourceDistance);
        setMessage(app.resourceDistance ? L"Turned on the 3-tile resource distance" : L"Turned off the 3-tile resource distance");
        break;
    case ID_OPT_STACK:
        app.allowStacking = !app.allowStacking;
        for (auto& d : gDocs)
            if (d.ed) d.ed->setAllowStacking(app.allowStacking);
        if (app.ed) app.ed->setAllowStacking(app.allowStacking);
        setMessage(app.allowStacking ? L"Turned on unit stacking" : L"Turned off unit stacking");
        break;
    case ID_OPT_ANIMATE:
        app.animate = !app.animate;
        shellForgetAnims();
        app.dirty = true;
        break;
    case ID_OPT_ANIMATESPRITES:  // (View > Graphics > Animate sprites: core/map_scene.inc mapSpriteAnim)
        app.animateSprites = !app.animateSprites;
        shellForgetAnims();
        setMessage(app.animateSprites ? L"Turned on sprite animations" : L"Turned off sprite animations");
        app.dirty = true;
        break;
    case ID_OPT_ANIMATEWATER:
        app.animateWater = !app.animateWater;
        setMessage(app.animateWater ? L"Turned on water and lava animations" : L"Turned off water and lava animations");
        app.dirty = true;
        break;
    case ID_OPT_SNAPVALID:
    case ID_OPT_STRICT:
    case ID_OPT_ILLEGAL:
        app.correction = id == ID_OPT_SNAPVALID;
        app.allowIllegalUnits = id == ID_OPT_ILLEGAL;
        for (auto& d : gDocs)
            if (d.ed) d.ed->setAllowIllegalUnits(app.allowIllegalUnits);
        if (app.ed) app.ed->setAllowIllegalUnits(app.allowIllegalUnits);
        setMessage(id == ID_OPT_ILLEGAL ? L"Units: place anywhere"
                   : id == ID_OPT_STRICT ? L"Units: place only where valid"
                                         : L"Units: move to nearest valid place");
        break;
    case ID_EDIT_DOODADCHECK: app.doodadCheck = !app.doodadCheck, app.doodadNearest = false; break;
    case ID_EDIT_SNAPLOC: command(ID_SNAP_LOCATIONS); return true;
    case ID_EDIT_SNAPUNITS: command(ID_SNAP_UNITS); return true;
    case ID_DOODAD_FIT:
    case ID_DOODAD_NEAREST:
    case ID_DOODAD_ANYWHERE:
        app.doodadCheck = id != ID_DOODAD_ANYWHERE, app.doodadNearest = id == ID_DOODAD_NEAREST;
        setMessage(id == ID_DOODAD_ANYWHERE ? L"Doodads: place anywhere"
                   : id == ID_DOODAD_NEAREST ? L"Doodads: move to nearest valid place"
                                             : L"Doodads: place only where valid");
        break;
    case ID_TOOL_KEY:
    case ID_TOOL_KEY + 1:
    case ID_TOOL_KEY + 2:
    case ID_TOOL_KEY + 3: stripToolByKey(id - ID_TOOL_KEY); break;
    case ID_SHAPE_KEY:
    case ID_SHAPE_KEY + 1:
    case ID_SHAPE_KEY + 2:
    case ID_SHAPE_KEY + 3:
    case ID_SHAPE_KEY + 4:
    case ID_SHAPE_KEY + 5:
    case ID_SHAPE_KEY + 6:
    case ID_SHAPE_KEY + 7:
    case ID_SHAPE_KEY + 8:
    case ID_SHAPE_KEY + 9:
        if (id == ID_SHAPE_KEY + 9 && cursorTurnable(app)) {  // (M: what is on the cursor mirrors)
            mapMirrorPaste(app, false);
            break;
        }
        [[fallthrough]];
    case ID_SHAPE_KEY + 10:
    case ID_SHAPE_KEY + 11:
    case ID_SHAPE_KEY + 12:
    case ID_SHAPE_KEY + 13:
    case ID_SHAPE_KEY + 14:
    case ID_SHAPE_KEY + 15:
    case ID_SHAPE_KEY + 16:
    case ID_SHAPE_KEY + 17:
    case ID_SHAPE_KEY + 18: stripToolByKey(4 + id - ID_SHAPE_KEY); break;
    case ID_TERRAIN_KIND_NEXT:  // (the Terrain tool strip's choice: another mode has none)
        if (app.mode == Mode::Terrain) setTerrainKind(nextTerrainKind(terrainKind()));
        break;
    case ID_GRID_CUSTOM: {  // the grid's width, height and offset, in map pixels
        std::vector<NumberAsk> asks{{tr(L"Width"), tr(L"pixels"), double(gDock.gridW), 1, 8192},
                                    {tr(L"Height"), tr(L"pixels"), double(gDock.gridH), 1, 8192},
                                    {tr(L"X offset"), tr(L"pixels"), double(gDock.gridX), 0, 8191},
                                    {tr(L"Y offset"), tr(L"pixels"), double(gDock.gridY), 0, 8191}};
        if (!shellAskNumbers(tr(L"Custom grid"), asks)) break;
        gDock.gridW = int(asks[0].value), gDock.gridH = int(asks[1].value), gDock.gridX = int(asks[2].value), gDock.gridY = int(asks[3].value);
        app.showGrid = true, app.dirty = true;
        saveDock();
        setMessage(tr(L"Grid: ") + std::to_wstring(gDock.gridW) + L" x " + std::to_wstring(gDock.gridH) + tr(L" pixels, offset ") + std::to_wstring(gDock.gridX) +
                   L", " + std::to_wstring(gDock.gridY));
        break;
    }
    case ID_VIEW_WALK:
    case ID_VIEW_PATHS:
    case ID_VIEW_TOWNS: pathOverlayToggle(id); break;
    case ID_PATHSIZE_SMALL:
    case ID_PATHSIZE_MEDIUM:
    case ID_PATHSIZE_LARGE: pathOverlaySize(id); break;
    default: return false;
    }
    return done();
}

// The check of one of these menu items now: 1 checked, 0 not, -1 the item has no check here (the Options menu's snaps
// and rules, the terrain copy, the names in locations, the grid's size, the pathing overlays).
bool dataTableViewOn();  // (core/data_table.inc: the Data workspace shows its Table view)
extern bool gClassicTableOn;  // (classic_table.inc: Map data's Form | Table)
bool collabMinimapShown();  // (sdl_collab.inc: View > Collaborators on the minimap)
bool collabFlashesShown();  // (sdl_collab.inc: View > Collaborators > Collaborators' changes)
bool trigCodePaneShown();  // (sdl_map_pages.inc: the code pane of the triggers page that shows)
int mapMenuCheck(int id) {
    const AppState& app = shellState();
    if (id == ID_COLLAB_MINIMAP) return collabMinimapShown();
    if (id == ID_COLLAB_FLASHES) return collabFlashesShown();
    if (id == ID_SNAP_UNITS) return app.snapUnits;
    if (id == ID_SNAP_SPRITES) return app.snapSprites;
    if (id == ID_SNAP_LOCATIONS) return app.snapLocations;
    bool preset = false;
    for (int k = 0; k < int(std::size(kGridPresets)); ++k) {
        const bool on = gDock.gridW == kGridPresets[k].px && gDock.gridH == kGridPresets[k].h() && !gDock.gridX && !gDock.gridY;
        if (id == ID_GRID_SIZE + k) return on;
        preset |= on;
    }
    switch (id) {
    case ID_GRID_CUSTOM: return !preset;
    case ID_OPT_STRICT: return !app.allowIllegalUnits && !app.correction;
    case ID_OPT_SNAPVALID: return !app.allowIllegalUnits && app.correction;
    case ID_OPT_ILLEGAL: return app.allowIllegalUnits;
    case ID_DOODAD_FIT: return app.doodadCheck && !app.doodadNearest;
    case ID_DOODAD_NEAREST: return app.doodadCheck && app.doodadNearest;
    case ID_DOODAD_ANYWHERE: return !app.doodadCheck;
    case ID_OPT_STACK: return app.allowStacking;
    case ID_OPT_RESDIST: return app.resourceDistance;
    case ID_DOODAD_KEEP: return app.keepDoodads;
    case ID_DOODAD_TO_TERRAIN: return app.doodadsToTerrain;
    case ID_TERRAIN_TOPROTECTED: return app.paintToProtected;
    case ID_OPT_RANDOMFACING: return app.randomFacing;
    case ID_OPT_MANYSTARTS: {
        bool manyStartLocations();  // (views_tabs.inc)
        return manyStartLocations();
    }
    case ID_OPT_ANIMATE: return app.animate;
    case ID_OPT_ANIMATESPRITES: return app.animateSprites;
    case ID_OPT_ANIMATEWATER: return app.animateWater;
    case ID_OPT_SNAPBUILDINGS: return app.snapBuildings;
    case ID_OPT_DRAGBACK: return app.dragSnapBack && !app.allowIllegalUnits;
    case ID_OPT_DRAGOBJECTS: return app.dragObjects;
    case ID_OPT_FUNMODE: return app.funMode;
    case ID_EDIT_TERRAINUNITS: return app.copyUnitsWithTerrain;
    case ID_OPT_LOCWRAP: return app.locationWrap;
    case ID_EDIT_MOVENULL: return app.moveLeavesNull;
    case ID_EDIT_SELNEAREST: return app.selectNearestEdges;
    case ID_EDIT_TERRAINDOODADS: return app.copyDoodadsWithTerrain;
    case ID_VIEW_WALK: return gPath.walk;
    case ID_VIEW_PATHS: return gPath.paths;
    case ID_VIEW_TOWNS: return gPath.towns;
    case ID_DATA_TABLE: return gWorkspace == Workspace::ClassicSettings ? gClassicTableOn : dataTableViewOn();  // (View > Data: the one that shows; Map data's)
    case ID_DATA_ENTRY: return gWorkspace == Workspace::ClassicSettings ? !gClassicTableOn : !dataTableViewOn();
    case ID_VIEW_TRIGCODE: return trigCodePaneShown();
    case ID_PATHSIZE_SMALL: return gPath.size == PathUnitSize::Small;
    case ID_PATHSIZE_MEDIUM: return gPath.size == PathUnitSize::Medium;
    case ID_PATHSIZE_LARGE: return gPath.size == PathUnitSize::Large;
    default: return -1;
    }
}

// The items that the state grays now (their keys do nothing then): Undo and Redo with no step, Paste with nothing copied
// (Triggers, Briefing, Data and Map data paste their own copies), and the drag back of units when units go anywhere.
bool trigCanUndo(bool redo);  // core/views_triggers_pane.inc
bool elementsCanUndo(bool redo);  // (core/elements_tool.inc)
bool effectsShown();  // (the Elements workspace: core/triggers_model.inc)
bool dataCanUndo(bool redo);  // core/data_model.inc
bool mediaCanUndo(bool redo);  // core/media_model.inc
bool aiScriptsCanUndo(bool redo);  // (sdl_ai_scripts.inc)
bool modPageShows();  // (core/views_mod_page.inc)
bool modPageCanUndo(bool redo);
bool modScreensCanUndo(bool redo);  // (core/views_mod_screens.inc)
bool modRowsCanUndo(bool redo);  // (core/views_mod_rows.inc)
bool mapMenuGrayed(int id) {
    const AppState& app = shellState();
    if (id == ID_EDIT_UNDO || id == ID_EDIT_REDO) {  // a step to undo (or redo) in the workspace that shows
        const bool redo = id == ID_EDIT_REDO;
        if (gWorkspace == Workspace::Triggers || effectsShown()) return !trigCanUndo(redo);
        if (elementsSteps()) return !elementsCanUndo(redo);
        if (gWorkspace == Workspace::Data) return !dataCanUndo(redo);
        if (gWorkspace == Workspace::AiScripts) return !aiScriptsCanUndo(redo);
        if (modPageShows()) return !modPageCanUndo(redo);
        if (gWorkspace == Workspace::Screens) return !modScreensCanUndo(redo);
        if (gWorkspace == Workspace::Briefing && activeGameMod()) return !modRowsCanUndo(redo);
        if (gWorkspace == Workspace::Elements) return !mediaCanUndo(redo);  // (a picture)
        if (gWorkspace == Workspace::Files && mediaCanUndo(redo)) return false;  // (the music tracks' and dot images' steps)
        if (!redo && gWorkspace == Workspace::Map && areaMeasureCanUndo()) return false;  // (Measure area's selection steps)
        return !(app.ed && app.ed->isOpen() && (redo ? app.ed->canRedo() : app.ed->canUndo()));
    }
    if (id == ID_EDIT_HISTORY) return mapMenuGrayed(ID_EDIT_UNDO) && mapMenuGrayed(ID_EDIT_REDO);  // (no step either way)
    if (id == ID_EDIT_PASTE) {
        if (gWorkspace == Workspace::Elements) return !editInWorkspace(id);
        if (gWorkspace == Workspace::Triggers || gWorkspace == Workspace::Briefing || gWorkspace == Workspace::Data || gWorkspace == Workspace::ClassicSettings ||
            gWorkspace == Workspace::AiScripts || gWorkspace == Workspace::Screens)
            return false;
        const bool open = app.ed && app.ed->isOpen();
        if (gWorkspace == Workspace::Map && app.mode == Mode::Elements) return !open || elementsPasteGray();
        if (gWorkspace == Workspace::Map && app.mode == Mode::Notes) return !open || gNotesClip.empty();
        // Every kind of copy (a gray item also stops Ctrl+V): units, terrain, tiles, locations, doodads, sprites (#83).
        // (Terrain: custom terrain as text on the clipboard too, stampsPasteText: not read for each menu; else a message)
        return !(open && (app.mode == Mode::Terrain || app.ed->canPaste() || app.ed->hasTerrainClipboard() || app.ed->hasTileClipboard() || !app.locationClip.empty() ||
                          !app.doodadClip.empty() || !app.spriteClip.empty()));
    }
    if (id == ID_OPT_DRAGBACK) return app.allowIllegalUnits;  // (not used when units go anywhere)
    return false;
}

// L.4: a project made from a classic map keeps its classic data in the map. Does the project's map have classic
// triggers (any trigger in TRIG), or classic settings (a unit, upgrade or tech that does not use the game's values, or
// players with their own values)? Read again only when the map changed.
bool classicSettingsUsed(const Editor& ed) {
    const SettingDefaults* def = ed.settingDefaults();
    if (!def) return false;
    auto own = [](const std::array<bool, kSettingPlayers>& usesDefault) {
        return std::any_of(usesDefault.begin(), usesDefault.end(), [](bool b) { return !b; });
    };
    const UnitSettings u = ed.unitSettings();
    for (int i = 0; i < kSettingUnits; ++i)
        if (!u.units[size_t(i)].useDefault || !u.availability[size_t(i)].global || own(u.availability[size_t(i)].usesDefault)) return true;
    const UpgradeSettings g = ed.upgradeSettings();
    for (int i = 0; i < kSettingUpgrades; ++i)
        if (!g.upgrades[size_t(i)].useDefault || own(g.levels[size_t(i)].usesDefault)) return true;
    const TechSettings t = ed.techSettings();
    for (int i = 0; i < kSettingTechs; ++i)
        if (!t.techs[size_t(i)].useDefault || own(t.players[size_t(i)].usesDefault)) return true;
    return false;
}

bool classicCommandInProject(int id) {
    static const Editor* ed = nullptr;
    static uint64_t revision = 0;
    static bool triggers = false, settings = false;
    const AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return false;
    if (ed != app.ed.get() || revision != app.ed->revision()) {
        ed = app.ed.get(), revision = app.ed->revision();
        triggers = !app.ed->classicTriggers().triggers.empty();
        settings = classicSettingsUsed(*app.ed);
    }
    return id == ID_SCEN_CLASSICTRIG ? triggers : id == ID_SCEN_CLASSIC ? settings : false;
}

// --check mirrored-copy-race: ready synthetic jobs make publication races deterministic, without running the matcher.
bool mirroredCopyCheck(const std::string& name, std::string& out) {
    if (name != "mirrored-copy-race") return false;
    auto& app = appState();
    if (!app.ed || !app.ed->isOpen() || gMirroredCopyJob.valid()) {
        out = "mirrored-copy-race: requires an open map and no active search (WRONG)\n";
        return true;
    }
    const auto savedCopy = app.ed->terrainCopies();
    const auto savedShared = gTerrainCopy;
    const auto savedSelection = app.ed->selection();
    const auto savedMode = app.mode;
    const auto savedHasSelection = app.hasTerrainSel;
    const auto savedPalette = app.palette;
    const auto savedTool = app.toolByMode[int(Mode::Terrain)];
    const auto savedCamX = app.camX, savedCamY = app.camY;
    app.mode = Mode::Terrain;
    app.hasTerrainSel = false;
    app.ed->clearSelection();
    app.ed->setTerrainCopies({});
    gTerrainCopy = {};
    int failed = 0, checked = 0;
    auto expect = [&](bool ok) {
        ++checked;
        failed += !ok;
    };
    auto arm = [&] {
        gMirroredCopyFor = app.ed.get();
        gMirroredCopyRevision = app.ed->revision();
        gMirroredCopyContext = mirroredCopyContext();
        gMirroredCopyCancelled = false;
        gMirroredCopyStop = std::make_shared<std::atomic<bool>>(false);
        std::promise<MirroredCopyResult> ready;
        gMirroredCopyJob = ready.get_future();
        ready.set_value({});
    };
    // New clipboard commands win even when they cannot copy/paste anything: they express newer user intent.
    for (const int id : {ID_EDIT_COPY, ID_EDIT_CUT, ID_EDIT_PASTE, ID_EDIT_DUPLICATE}) {
        arm();
        commandMapEdit(app, id);
        expect(gMirroredCopyCancelled && *gMirroredCopyStop);
        mirroredCopyPoll();
        expect(!gMirroredCopyJob.valid() && app.mode == Mode::Terrain && !app.ed->hasTileClipboard());
    }
    arm();
    shareTerrainCopy(*app.ed);
    expect(gMirroredCopyCancelled);
    mirroredCopyPoll();
    // Direct panel/tool changes are also guarded, even if they bypass a normal mode-change entry point.
    arm();
    ++app.palette;
    mirroredCopyPoll();
    expect(gMirroredCopyCancelled && !gMirroredCopyJob.valid());
    app.palette = savedPalette;
    arm();
    ++app.toolByMode[int(Mode::Terrain)];
    mirroredCopyPoll();
    expect(gMirroredCopyCancelled && !gMirroredCopyJob.valid());
    app.toolByMode[int(Mode::Terrain)] = savedTool;
    arm();
    ++app.terrainSel.left;
    mirroredCopyPoll();
    expect(gMirroredCopyCancelled && !gMirroredCopyJob.valid());
    --app.terrainSel.left;
    // Panning keeps the search current; cancel it before a synthetic result can enter paste mode.
    arm();
    app.camX += 32, app.camY += 32;
    expect(mirroredCopyCurrent());
    cancelMirroredCopy();
    mirroredCopyPoll();
    app.camX = savedCamX, app.camY = savedCamY;
    app.mode = savedMode;
    app.hasTerrainSel = savedHasSelection;
    app.palette = savedPalette;
    app.ed->setTerrainCopies(savedCopy);
    gTerrainCopy = savedShared;
    for (int i : savedSelection) app.ed->select(i, true);
    out = "mirrored-copy-race: " + std::to_string(checked) + " checks, " + std::to_string(failed) +
          (failed ? " failed (WRONG)\n" : " failed\n");
    return true;
}
