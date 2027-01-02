// The SDL shell's root view (research/ports/MAC-BUILD-PLAN.md step 6): the main window's panes, placed by computeLayout
// (core/layout.inc). The panes that are views in the core are shown (the menu bar, the document tabs, the workspace rail,
// the status bar, the minimap, the map view); the others have no view on this system yet and show a dim "Not on this
// system yet". The map view paints the frame the renderer drew into its own GPU texture (SdlHost::setFrameHook, as
// apps/next/main.cpp does) and forwards its mouse to the core's map input. Included by main_sdl.cpp after the core.

#include "menu.h"

namespace kit = stardraft::kit;

// The editor's state: the core's (AppState), and the program's: the game data, the renderer, the host and the root.
AppState gState;
render::Renderer* gRenderer = nullptr;
SDL_GPUDevice* gDevice = nullptr;
kit_sdl::SdlHost* gHost = nullptr;
bool gDataOk = false;        // the game data is open (maps need it)
std::string gDataError;      // why it is not (shown in the map view)
unsigned gDpi = 96;          // the window's dpi (scale() gives device pixels for it)
struct MainView;
MainView* gRoot = nullptr;
void floatingCardsAdd(draw::View& root);  // the floating cards over the map (sdl_floating_card.inc)
void floatingCardsPlace(draw::Rect mapArea);
bool isFloatingCard(const draw::View* v);  // (sdl_floating_card.inc)
LoadingView gLoadingView;  // the map's loading view (core/views_loading.inc): over the workspace while a map opens
bool sdlPieClickAway();  // (the pie palette that shows: a click on the map closes it, below)
bool sdlPieShown();
extern InspectorView gInspectorSdl;  // (sdl_inspector.inc)
void sdlInspectorSync();
void sdlSelectionBarSync();  // (sdl_selection_bar.inc)
std::string sdlSelectionBarLine();
void sdlDockLine();  // (sdl_panel_windows.inc)
void sdlVariationsSync();  // (the Variations strip after the mouse changed the selection or a tile: below)
bool gTilesShown = false;  // the Tiles panel shows (Rectangle mode, in the Map workspace with a map: MainView::relayout)

// The map's texture: the renderer draws the open map into it each frame, and the map view shows it.
SDL_GPUTexture* gMapTex = nullptr;
int gMapW = 0, gMapH = 0;
const Editor* gMapEd = nullptr;  // the editor the renderer's sources are set for
uint64_t gTerrainRev = ~0ull;    // ... and the terrain revision they have

void releaseMapTexture() {
    if (gMapTex && gDevice) SDL_ReleaseGPUTexture(gDevice, gMapTex);
    gMapTex = nullptr, gMapW = gMapH = 0;
    gMapEd = nullptr;
}

// Work for the UI thread, from shellPost (any thread): run by the frame hook, in order. The queue is never freed: a
// download thread that ends while the program stops can still post to it (its work then does not run).
struct PostQueue {
    std::mutex mutex;
    std::vector<std::function<void()>> posted;
};
PostQueue& postQueue() {
    static PostQueue* const q = new PostQueue;
    return *q;
}

void runPosted() {
    std::vector<std::function<void()>> todo;
    {
        PostQueue& q = postQueue();
        std::lock_guard<std::mutex> lock(q.mutex);
        todo.swap(q.posted);
    }
    for (auto& fn : todo) fn();
}

// The map into its texture (w x h pixels), in the command buffer the host submits before the windows are painted.
void drawMapFrame(SDL_GPUCommandBuffer* cmd, int w, int h) {
    if (gRenderer && gMapEd && !gState.ed && gDocs.empty()) {  // (the last map closed: its GPU memory goes; the next map makes it again)
        gRenderer->releaseMapData();
        releaseMapTexture();
        releaseMapCaches();   // (the map copies, the scratch maps, the game's sprites: core/recent.inc)
        void releasePaletteArtData();
        releasePaletteArtData();  // (the palette's and the Tiles grid's HD icons and tiles: sdl_pictures.inc)
        // (the game data's handle for workers stays: opened and closed at each map it grew the memory by about 1.5 MB each time)
        shellForgetAnims();   // (the units' idle animations)
        gMapEd = nullptr;
    }
    if (!gRenderer || !gState.ed || !gState.ed->isOpen() || w <= 0 || h <= 0) return;
    if (!gMapTex || gMapW != w || gMapH != h) {
        releaseMapTexture();
        SDL_GPUTextureCreateInfo ti{};
        ti.type = SDL_GPU_TEXTURETYPE_2D;
        ti.format = gRenderer->colorFormat();
        ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ti.width = uint32_t(w), ti.height = uint32_t(h), ti.layer_count_or_depth = 1, ti.num_levels = 1;
        gMapTex = SDL_CreateGPUTexture(gDevice, &ti);
        if (!gMapTex) return;
        gMapW = w, gMapH = h;
    }
    Editor& ed = *gState.ed;
    std::optional<stardraft::HistoryLook::On> past;  // (the timeline: the map of then; core/views_timeline.inc)
    past.emplace(ed, timelineLook());
    clampCamera();
    // The terrain when it changed, or a layer (View > Map content: no terrain, or no doodads' tiles) went on or off.
    // (and the creep when it changed: View > Map content > Creep, core/creep_layer.inc)
    static MapLayers uploaded;
    static uint64_t uploadedCreep = 0, uploadedOutside = 0, uploadedClear = 0;
    const uint64_t creepRev = creepRevision(ed);
    const LayersOutside& outside = mapLayersOutside(ed);  // (map layers' terrain outside of the map: core/map_layers.inc)
    const LayersTranslucency& clear = mapLayersTranslucency(ed);  // (see-through map layers: the same)
    if (gMapEd != &ed || gTerrainRev != ed.terrainRevision() || uploaded.terrain != gLayers.terrain ||
        uploaded.doodads != gLayers.doodads || uploaded.creep != gLayers.creep || uploadedCreep != creepRev || uploadedOutside != outside.gen ||
        uploadedClear != clear.gen) {
        gRenderer->setSources(&ed.gameData(), &ed.unitSprites(), &ed.tileset(), ed.era());
        const bool plain = gLayers.terrain && gLayers.doodads && !gLayers.creep;
        const TerrainLayer map = plain ? ed.terrain() : terrainWithLayers(ed);  // (core/map_scene.inc)
        // (see-through layers, with the terrain and the doodads' tiles shown: the map without them, with its creep, and the
        // map over it on their tiles)
        const bool see = clear.any && gLayers.terrain && gLayers.doodads && clear.without.width == map.width && clear.without.height == map.height;
        TerrainLayer under;
        if (see) {
            under = clear.without;
            if (gLayers.creep) addCreepTiles(ed, under);
        }
        // A grid larger than the map when the layers have terrain outside of it: the map, and the layers' tiles there
        // (tile 0 elsewhere; the overlay's rects are of the map: the origin moves them).
        const int ex0 = outside.any ? std::min(0, outside.x0) : 0, ey0 = outside.any ? std::min(0, outside.y0) : 0;
        const int ex1 = outside.any ? std::max(int(map.width), outside.x0 + outside.w) : map.width;
        const int ey1 = outside.any ? std::max(int(map.height), outside.y0 + outside.h) : map.height;
        auto gridOf = [&](const TerrainLayer& m) {
            if (!outside.any) return m;
            TerrainLayer grid;
            grid.width = uint16_t(ex1 - ex0), grid.height = uint16_t(ey1 - ey0);
            grid.tiles.assign(size_t(grid.width) * grid.height, 0);
            for (int y = 0; y < m.height; ++y)
                std::copy_n(m.tiles.begin() + ptrdiff_t(y) * m.width, m.width, grid.tiles.begin() + ptrdiff_t(y - ey0) * grid.width - ex0);
            for (int y = 0; y < outside.h; ++y)
                for (int x = 0; x < outside.w; ++x)
                    if (const uint16_t v = outside.tiles[size_t(y) * outside.w + x]; v != 0xFFFF)
                        grid.tiles[size_t(outside.y0 + y - ey0) * grid.width + size_t(outside.x0 + x - ex0)] = v;
            return grid;
        };
        gRenderer->updateTerrainExtended(gridOf(see ? under : map), -ex0, -ey0, map.width, map.height);
        if (see) {
            std::vector<render::Renderer::TerrainOverlayRect> rects;
            for (const auto& r : clear.rects) rects.push_back({r.x0 - ex0, r.y0 - ey0, r.x1 - ex0, r.y1 - ey0, r.alpha});
            gRenderer->setTerrainOverlay(gridOf(map), std::move(rects));
        } else {
            gRenderer->clearTerrainOverlay();
        }
        gMapEd = &ed, gTerrainRev = ed.terrainRevision(), uploaded = gLayers, uploadedCreep = creepRev, uploadedOutside = outside.gen, uploadedClear = clear.gen;
    }
    // The players' colors: the map's own for players 1 to 8, the fixed ones for the rest (core/map_scene.inc:
    // playerRgba).
    uint32_t team[12];
    for (int i = 0; i < 12; ++i) team[i] = playerRgba(i, 0) >> 8;
    gRenderer->setPlayerColors(team, 12);
    {  // (the palette's player list: each player's color square)
        extern kit::Dropdown gOwnerBox;  // (sdl_panels.inc)
        void palettePanelsOwnerItems(const std::vector<kit::DropdownItem>& owners);  // (sdl_palette_panels.inc)
        // (a Cosmonarchy map: more players, core/palette_tools.inc ownerChoices; made again only when a color or the
        // number of players changed)
        static std::vector<kit::DropdownItem> owners;
        static uint32_t ownersTeam[12] = {};
        static int ownersCount = -1;
        if (const int count = ownerChoices(); count != ownersCount || !std::equal(team, team + 12, ownersTeam)) {
            ownersCount = count, std::copy(team, team + 12, ownersTeam);
            owners = playerDropdownItems(count);
        }
        if (gState.playerOwner >= int(owners.size())) {  // (a standard map's tab: back to 12; the active panel keeps it)
            gState.playerOwner = 11;
            if (gActivePanel) gActivePanel->owner = 11;
        }
        palettePanelsOwnerItems(owners);
        bool same = gOwnerBox.items().size() == owners.size();
        for (size_t i = 0; same && i < owners.size(); ++i) same = gOwnerBox.items()[i].swatch == owners[i].swatch;
        if (!same) {  // (setItems closes an open list: only when a color changed)
            gOwnerBox.setItems(owners);
            gOwnerBox.setValue(gState.playerOwner);
            void otherRowsOwnerItems(const std::vector<kit::DropdownItem>& owners);  // (sdl_panels.inc)
            otherRowsOwnerItems(owners);
        }
    }
    // (a mod's colors: their own shades, Rainbow as the game shows it; a custom RGB color has no row: tinted)
    uint16_t exact = 0;
    if (modTab()) {  // (the players' colors of the map's revision)
        static const Editor* exactFor = nullptr;
        static uint64_t exactRev = ~0ull;
        static uint16_t exactBits = 0;
        if (exactFor != &ed || exactRev != ed.revision()) {
            exactFor = &ed, exactRev = ed.revision(), exactBits = 0;
            for (int i = 0; i < 12; ++i) exactBits |= uint16_t((i >= 8 || ed.player(i).color.kind != Editor::PlayerColor::Custom) << i);
        }
        exact = exactBits;
    }
    gRenderer->setExactTeamColors(exact);
    // Tools > Cosmonarchy > Recolor preview (core/views_recolor.inc): the map in the recolor's colors, as the game's palette.
    if (const RecolorPreviewState& rp = recolorPreview(); cmbwMode() && rp.shown()) {
        stardraft::cmbw::RecolorValue colors;  // (the key: the stops only; the time and the command change no color)
        colors.stops = rp.value.stops;
        const std::string line = stardraft::cmbw::recolorLineText(colors);
        std::vector<stardraft::cmbw::Recolor> stops = rp.value.stops;
        std::vector<float> grade;  // (the GPU's pass: Direct3D 12; else the SD art's colors on the CPU)
        for (const stardraft::cmbw::Recolor& s : stops) grade.insert(grade.end(), {s.r, s.g, s.b, s.gamma, s.saturation});
        if (gRenderer->setColorGrade(grade.data(), int(stops.size()))) gRenderer->setColorMap(nullptr, 0);
        else
            gRenderer->setColorMap([stops](uint8_t& r, uint8_t& g, uint8_t& b) { stardraft::cmbw::recolorRgb(stops, r, g, b); },
                                   std::hash<std::string>{}(line) | 1);
    } else gRenderer->setColorGrade(nullptr, 0), gRenderer->setColorMap(nullptr, 0);
    if (gState.animate || gState.animateSprites) advanceAnims();
    // The light of the map's mod (core/mod_maps.inc); not in an exported picture, as the recolor's preview.
    const std::array<float, 3> light = recolorPreview().paused ? std::array<float, 3>{1, 1, 1} : modLightNow();
    gRenderer->setLight(light[0], light[1], light[2]);
    // The scene (core/map_scene.inc), with the units' idle animations at the game's speed (View > Graphics > Animate units; moved on above).
    render::Scene scene = buildScene();
    scene.terrainTime = terrainTimeNow();  // (View > Graphics > Animate water and lava; exported pictures have their own scene)
    gTerrainPainted = animNowMs();
    gameViewScene(scene, w, h);  // (View > In-game view: core/map_scene.inc)
    funModeScene(scene);  // (Options > Fun mode: core/fun_mode.inc)
    static const std::vector<std::pair<int, uint16_t>> kNoTiles;
    // (both lists by reference: no copy each frame; the mouse over a variation in the side bar: that preview)
    const std::vector<std::pair<int, uint16_t>>& ownTiles = !gVarPreview.empty() ? gVarPreview : pathingFixShown() ? pathingFixTiles() : gState.mouseIn ? ghostTiles : kNoTiles;
    static std::vector<std::pair<int, uint16_t>> withOthers;  // (a followed person's doodad under them: core/others_tools.inc)
    const bool others = !gOthersTiles.empty() && gOthersTools.ed == gState.ed.get();
    if (others) withOthers = gOthersTiles, withOthers.insert(withOthers.end(), ownTiles.begin(), ownTiles.end());
    gRenderer->setTerrainPreview(others ? withOthers : ownTiles);
    gRenderer->drawTo(cmd, gMapTex, uint32_t(w), uint32_t(h), scene);
    {  // (the map's frames of the last second: the debug build's status bar shows them as fps)
        const auto now = std::chrono::steady_clock::now();
        gState.frameTimes.push_back(now);
        while (now - gState.frameTimes.front() > std::chrono::seconds(1)) gState.frameTimes.pop_front();
    }
    past.reset();
    mapFrameDone(gState);  // the title, the Locations list and the status bar (core/map_scene.inc)
    sdlSelectionBarSync();
    sdlInspectorSync();    // the Inspector shows the selection as it is now
    sdlVariationsSync();   // the Variations strip after an undo or a new selection (it does nothing when they are as before)
}

// The start page and the Files page (sdl_start.inc, sdl_files.inc): defined after this file's root view is read.
extern StartView gStartView;
extern FilesPage gFilesPage;  // (core/views_files.inc)
extern NewPageView gNewView;  // the New page (sdl_new_page.inc)
extern bool gNewOpen;         // the New page is open in the Map workspace (it shows in place of the start page)
extern bool gStartOpen;       // File > New with a map open: the start page shows in place of the map
bool newPageEscape();         // (sdl_new_page.inc: Esc closes the New page or that start page)
bool newPageKey(const draw::KeyEvent& e);  // (sdl_new_page.inc: the New map page's keys, when no field has the keyboard)
bool newPageCovers();         // (sdl_new_page.inc: the New page, or the start page over the open map, holds the Map workspace)

// The panes that have no view on this system yet.
struct NotHereView final : draw::View {
    void paint(draw::Canvas& c) override {
        c.text(draw::Rect(0, 0, width(), height()), shellTr(L"Not on this system yet"), kDim, draw::kCenter | draw::kMiddle | draw::kWrap);
    }
};

// The workspaces' views on this system (the workspace area, the map's place, shows the one of the workspace that is shown).
// Map has the map's panes; a workspace with no view here shows the "Not on this system yet" view. Another lane adds its
// view with registerWorkspaceView (before or after the window exists; the window adds it then).
std::map<Workspace, draw::View*> gWorkspaceViews;
constexpr Workspace kModPage = Workspace(100), kModFiles = Workspace(101), kModCampaign = Workspace(102);  // (gWorkspaceViews only)
struct MainView;
bool sdlMapPageTyping();  // a field of the open map page has the keyboard (sdl_map_pages.inc)
bool sdlQuickPickTyping();  // the quick picker is open: its field types (sdl_map_dialogs.inc)
bool palettePanelsTyping();  // a palette window's text field has the keyboard (sdl_palette_panels.inc)
void registerWorkspaceView(Workspace w, draw::View& v);

// The context menus (sdl_menus.inc): the palette's View menu opens one too.
std::wstring sdlFeedbackOn(draw::View& from, draw::Point at, const std::wstring& pane);
bool sdlPopupMenu(draw::View& from, draw::Point at, std::vector<kit::MenuItem> items, const std::wstring& on, kit::MenuOptions opts = {});
std::vector<kit::MenuItem> sdlModelItems(const MenuModel& model, std::function<void(int)> pick);
std::optional<Mode> floatPaletteDockedAt(const draw::View* v);  // (sdl_palette_float.inc)
kit::MenuItem sdlPaletteFloatItem(Mode m);
#include "sdl_pictures.inc"  // the palette's pictures (the terrain, doodad, unit and sprite art from the game data)
#include "sdl_panels.inc"  // the side panels: the palette, the owner, the filter, the search, the section box, the second palette

// The map's dialogs and its menu (sdl_map_dialogs.inc): a double click, Enter and the right button.
bool mapDoubleClickSdl(int x, int y);
bool mapEnterSdl();
bool mapResizeKey(bool enter, bool escape);  // (core/map_resize_mode.inc: Edit > Resize map)
bool mapResizeOn();
void mapResizePaint(draw::Canvas& c, draw::Rect view);
void mapRightClickSdl(draw::View& map, draw::Point at);

// A live game over the map (experimental: Tools > Simulate, sdl_simulation.inc): its bar at the top of the map
// (what runs, the speed, Cancel), its keys (Esc), and a step of the game each frame.
bool simBarShown();
bool simRushPointCursor(int x, int y, draw::Rect r);  // (sdl_simulation.inc)
bool simRushDragging();
void simRushDragLost();
void simPaintBar(draw::Canvas& c, draw::Rect r);
bool simBarMouse(const draw::MouseEvent& e, draw::Rect r);
std::wstring simBarTip(draw::Point pt, draw::Rect r);
bool simKey(const draw::KeyEvent& e);
void simFrame();

// The map view: the texture of the map (drawn by the frame hook) and the core's map input.
void collabCursorsPaint(draw::Canvas& c, draw::Rect view);  // (sdl_collab.inc)
void remixBarPaint(draw::Canvas& c, draw::Rect view);       // (core/remix_tool.inc: the bar of a remix being made)
bool remixBarMouse(const draw::MouseEvent& e, draw::Rect view);
bool collabMapClick(int x, int y);                          // (sdl_collab.inc)
bool collabChatKey(const draw::KeyEvent& e, bool typing);    // (sdl_collab.inc: cursor chat)
bool collabChatText(const std::string& utf8);
void sdlSidesClose();  // (below)
void notesFieldPlace(draw::Canvas& c);  // (sdl_notes.inc)
struct MapView final : draw::View {
    std::wstring feedbackName(draw::Point p) override {
        std::wstring t = tip(p);
        return !t.empty() ? t : simBarShown() ? L"the simulation" : L"";
    }
    bool rightDown = false;  // the right button went down on the map: its release opens the map's menu
    // The middle button held: Options > Middle mouse click and hold. Drag map: the map follows the mouse; Pan map (the
    // default): the map moves toward the mouse while the button is held (panStep, each frame), as the Win32 program.
    bool panning = false;
    bool rushCaptured = false;  // the mouse is the map's while the rush's A or B moves (simRushDragging)
    bool panDrags = false;  // (this press: Drag map)
    bool leftUpInPan = false;  // the left button went up during the pan: its drag ends with the pan
    bool panMoved = false;     // (Pan map: the last step moved the map)
    int panFrames = 0;         // (Pan map: the frames that the mouse's moves asked for; --midpan reads it)
    draw::Point anchor;  // where the middle button went down
    std::chrono::steady_clock::time_point panLast;  // (Pan map: the time of the last step)
    EdgeDrag edgeDrag;         // a drag at the view's edge scrolls the map (core/map_input.inc)
    bool edgeMoved = false;    // (the last step scrolled)
    unsigned dragMods = 0;     // (the keys of the drag's last move)
    static inline int middleDragTest = -1;  // (--midpan: 0 Pan map, 1 Drag map, in place of the setting)
    draw::Point last;
    bool open() const { return gState.ed && gState.ed->isOpen(); }
    void paint(draw::Canvas& c) override {
        const draw::Rect all(0, 0, width(), height());
        c.fill(all, kBg);
        if (open() && gMapTex && gMapW == width() && gMapH == height()) {
            c.externalImage(gMapTex, all);
            if (gTimelineVideo) return;  // (a video is being made: the last picture stays, with no names over it)
            notesPaint(c, all);          // (the map's notes: core/notes_tool.inc)
            notesFieldPlace(c);
            elementsPaint(c, all);       // (Elements mode: core/elements_tool.inc)
            {
                const stardraft::HistoryLook::On past(*gState.ed, timelineLook());  // (the timeline: the units of then)
                mapTextPaint(c, all);      // (the locations' names: core/map_scene.inc)
                mapOldGraphicsPaint(c, all);  // (View > Graphics > Edited graphics: the units that keep the old graphics, core/map_scene.inc)
                gameConsolePaint(c, all);  // (View > In-game view: the game's console, core/map_scene.inc)
            }
            mapResizePaint(c, all);    // (Edit > Resize map: the new size, core/map_resize_mode.inc)
            collabCursorsPaint(c, all);  // (a shared map: the others' cursors, sdl_collab.inc)
            if (!timelinePast()) pathOverlayPaint(c, all);  // (the pathing overlays' labels: core/path_overlay.inc)
            if (simBarShown()) simPaintBar(c, all);
            return;
        }
        const std::wstring text = open() ? std::wstring(L"") : gDataOk ? shellTr(L"No map is open. Start with a map file: stardraft_editor <map>") : trMessage(gDataError);
        if (!text.empty()) c.text(all, text, kDim, draw::kCenter | draw::kMiddle | draw::kWrap);
    }
    // The keyboard: the map is a Tab stop between the side bars (its own keys: the letters, the arrows, Esc). When Tab
    // gave it the focus, an outline in the accent shows it, until the next click.
    bool tabbed = false;
    bool focusable() const override { return open(); }
    void tabbedTo(bool) override { tabbed = true, invalidate(); }
    void focusChanged(bool has) override {
        if (!has) tabbed = false;
        invalidate();
    }
    // The modifier key's mark at the mouse (core/map_mod_mark.inc). None while a text field has the keyboard (Shift only
    // types capital letters there), and where a press does not reach the map: a modal window, the pie palette.
    int modRepaints = 0;  // (the modifier keys' changes that asked for a new paint; the script's hold reads it)
    UiIcon modMark() const {
        if (!open() || !gState.mouseIn || panning || rightDown || mapHeld() || sdlPieShown() || !host() || (gHost && (gHost->textInputOn() || gHost->modalOpen())))
            return kNoModMark;
        return mapModMark(gState, gState.mouseX, gState.mouseY, host()->modifiers());
    }
    // In the view's pixels at the UI's scale, so the map's zoom does not change its size: next to the system's cursor, on
    // the other side at the view's edges.
    void paintModMark(draw::Canvas& c) {
        const UiIcon mark = modMark();
        if (mark == kNoModMark) return;
        const int size = scale(20), off = scale(14);
        int x = gState.mouseX + off, y = gState.mouseY + off;
        if (x + size > width()) x = gState.mouseX - off - size;
        if (y + size > height()) y = gState.mouseY - off - size;
        x = std::clamp(x, 0, std::max(0, width() - size)), y = std::clamp(y, 0, std::max(0, height() - size));
        const draw::Rect r(x, y, x + size, y + size);
        c.roundBox(r, kCtl, kBorderStrong, float(scale(4)));
        c.icon(r, int(mark), kText, scale(16));
    }
    // The mask's chip (Terrain, a mask on: core/views_toolstrip.inc stripMaskShown) at the map's top left: what is in the
    // mask, and a close button that clears it (masksClear). Drawn over the map, so that no list moves when a mask starts.
    draw::Rect maskChip{}, maskClose{};
    draw::Rect maskClosedAt{};  // (the chip's place after its close: the second press of a double-click stays off the map)
    bool maskCloseHot = false, maskPressed = false;
    void paintMaskChip(draw::Canvas& c) {
        maskChip = maskClose = {};
        if (!open() || !stripMaskShown()) return void(maskCloseHot = false);
        const std::wstring text = stripMaskText();
        const int h = scale(26), pad = scale(8), closeW = h;
        const int w = std::min(width() - 2 * pad, c.measure(text) + scale(16) + closeW);
        maskChip = {pad, pad, pad + w, pad + h}, maskClose = {maskChip.right - closeW, maskChip.top, maskChip.right, maskChip.bottom};
        c.roundBox(maskChip, kSel, kAccentLine, float(scale(kModeBoxRadius)));
        c.text({maskChip.left + scale(10), maskChip.top, maskClose.left, maskChip.bottom}, text, kAccent, draw::kMiddle | draw::kEllipsis);
        if (maskCloseHot) c.roundBox({maskClose.left + scale(3), maskClose.top + scale(3), maskClose.right - scale(3), maskClose.bottom - scale(3)}, kCtlHot, draw::kNone, float(scale(3)));
        c.icon(maskClose, int(UiIcon::Close), maskCloseHot ? kText : kAccent, scale(16));
    }
    void paintOver(draw::Canvas& c) override {
        if (tabbed && hasFocus()) paintFocusOutline(c, {0, 0, width(), height()});
        paintMaskChip(c);
        remixBarPaint(c, {0, 0, width(), height()});  // (a remix being made: its progress and Stop, at the bottom)
        paintMapPeek(c, gState, width(), height());  // (the overview's outline: core/tool_hints.inc)
        paintModMark(c);
    }
    std::wstring focusedItem() const override { return L"Map"; }
    bool mouse(const draw::MouseEvent& e) override {
        // (a note's text is being typed: a press on the map ends that, and does nothing more)
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0 && gNotes.editing) return shellNotesCommit(), focus(), true;
        if (e.kind == draw::MouseKind::Down && sdlPieClickAway()) return true;  // (a click away from the pie palette closes it)
        if (e.kind == draw::MouseKind::Down && e.button != 2) sdlSidesClose();  // (a folded side bar that is open over the map)
        if (remixBarMouse(e, {0, 0, width(), height()})) return true;  // (the remix's bar: Stop; a press on it stays off the map)
        {  // the mask's chip: a press on it stays off the map (its close button clears the mask), with its release
            const bool shown = maskChip.right > maskChip.left, onChip = shown && maskChip.contains(e.pt), onClose = shown && maskClose.contains(e.pt);
            if ((e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) && (onClose && e.kind == draw::MouseKind::Move) != maskCloseHot)
                maskCloseHot = !maskCloseHot, invalidate();
            if (e.kind == draw::MouseKind::Move && !maskClosedAt.contains(e.pt)) maskClosedAt = {};
            const bool press = e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick;
            if (press && gState.drag == Drag::None && (onChip || (e.kind == draw::MouseKind::DoubleClick && maskClosedAt.contains(e.pt)))) {
                maskPressed = true;
                if (e.kind == draw::MouseKind::Down && e.button == 0 && onClose)
                    maskClosedAt = maskChip, masksClear(), maskCloseHot = false, invalidateMapView();
                return true;
            }
            if (press) maskClosedAt = {};
            if (e.kind == draw::MouseKind::Up && maskPressed) return maskPressed = false, true;
        }
        // A press on the map during the overview: the view goes to that place at once (letting go of Space does nothing more).
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && mapPeekOn(gState))
            return gState.mouseX = e.pt.x, gState.mouseY = e.pt.y, gState.mouseIn = true, mapPeekEnd(gState, true), invalidate(), true;
        // While a live game shows: its bar's buttons; on the map only the view moves (middle button, wheel, pinch). The same
        // with an earlier state on the timeline; the right button has that state's menu.
        if (timelinePast() && !gTimeline.playing && e.kind == draw::MouseKind::Down && gTimeline.at >= int(gTimeline.size)) timelineNow();  // (its last effects end)
        if (mapHeld()) {
            if (simBarShown() && simBarMouse(e, draw::Rect(0, 0, width(), height()))) {
                // (a drag of the rush's A or B: the mouse stays with the map until the release)
                if (simRushDragging() != rushCaptured)
                    if (draw::Host* h = host()) {
                        rushCaptured = !rushCaptured;
                        if (rushCaptured || !panning) h->capture(*this, rushCaptured);
                    }
                return true;
            }
            const bool press = e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick || e.kind == draw::MouseKind::Up;
            if (press && e.button != 2 && !(panning && e.kind == draw::MouseKind::Up)) {
                if (simBarShown()) return true;
                if (e.kind != draw::MouseKind::Up) focus();
                if (e.button == 0 && e.kind == draw::MouseKind::Down) setMessage(tr(L"Restore this snapshot to edit it"));
                if (const MapHistory* h = timelineHistory(); h && e.button == 1 && e.kind == draw::MouseKind::Up) timelineMenu(*this, e.pt, timelineAt(*h));
                return true;
            }
            if (e.kind == draw::MouseKind::Move && !panning) {
                gState.mouseX = e.pt.x, gState.mouseY = e.pt.y, gState.mouseIn = true;
                return true;
            }
        }
        switch (e.kind) {
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick: {
            focus();  // the map takes the keyboard back from a text field or a list
            if (tabbed) tabbed = false, invalidate();  // (the outline of Tab goes)
            if (e.button == 2) {  // middle: drag or pan the map (Options > Middle mouse click and hold)
                if (panning) return true;  // (a press goes on)
                bool drags = false;
                if (middleDragTest >= 0) drags = middleDragTest == 1;
                else prefs::flag(L"MiddleDrag", drags);
                panning = true, panDrags = drags, panMoved = false, last = anchor = e.pt;
                panLast = std::chrono::steady_clock::now();
                if (gState.drag == Drag::None) gState.drag = drags ? Drag::Pan : Drag::AutoPan;  // (the right button's menu waits, as on Windows)
                if (draw::Host* h = host()) h->capture(*this, true);
                return true;
            }
            // Another button while the middle button pans: nothing (its release is not sent on, so it must not start a drag)
            if (panning) return true;
            // A double click: a location's or a unit's properties (as the Windows map's).
            // (during a trigger value's pick the second press is a click of the pick: VIEW-77)
            if (e.kind == draw::MouseKind::DoubleClick && e.button == 0 && !mapResizeOn() && !mapPickActive() && mapDoubleClickSdl(e.pt.x, e.pt.y)) return true;
            // The right button: its release opens the map's menu (or stops placing), as on Windows.
            if (e.button == 1 && open()) {
                rightDown = gState.drag == Drag::None;
                return true;
            }
            if (e.button == 1 || !open()) return false;
            if (collabMapClick(e.pt.x, e.pt.y)) return true;  // (an arrow at the edge to another person: the view goes there)
            if (draw::Host* h = host()) h->capture(*this, true);
            gState.mouseX = e.pt.x, gState.mouseY = e.pt.y, gState.mouseIn = true;
            edgeDrag = {}, edgeMoved = false, dragMods = e.mods;
            mapMouseDown(gState, e.pt.x, e.pt.y, e.mods);
            invalidate();
            return true;
        }
        case draw::MouseKind::Move:
            gState.mouseX = e.pt.x, gState.mouseY = e.pt.y, gState.mouseIn = true;
            if (panning) {
                if (panDrags) {
                    gState.camX -= float(e.pt.x - last.x) / gState.zoom, gState.camY -= float(e.pt.y - last.y) / gState.zoom;
                    clampCamera();
                    invalidate();
                }
                last = e.pt;  // (Pan map: panStep moves toward it)
                if (!panDrags) ++panFrames, invalidate();  // (Pan map: the frames step the pan; with no frame the map stands still)
                return true;
            }
            if (!open()) return false;
            dragMods = e.mods;
            mapMouseMove(gState, e.pt.x, e.pt.y, e.mods);
            sdlVariationsSync();
            invalidate();
            return true;
        case draw::MouseKind::Up:
            if (panning) {
                // Another button during it: nothing (the press goes on). A left drag from before the pan ends with it.
                if (e.button == 0 && ((gState.drag != Drag::None && gState.drag != Drag::Pan && gState.drag != Drag::AutoPan) || gAreaMeasure.held))
                    leftUpInPan = true;
                if (e.button != 2) return true;
                panEnd();
                return true;
            }
            if (e.button == 1 && std::exchange(rightDown, false) && open()) {
                mapRightClickSdl(*this, e.pt);
                invalidate();
                return true;
            }
            if (e.button == 1 || !open()) return false;
            mapMouseUp(gState, e.pt.x, e.pt.y, e.mods);
            if (draw::Host* h = host()) h->capture(*this, false);
            sdlVariationsSync();
            invalidate();
            return true;
        case draw::MouseKind::Wheel:  // a wheel zooms at the mouse, a trackpad's scroll moves the map (core/map_input.inc: mapWheel)
            if (!open()) return false;
            if (!mapWheel(gState, float(e.pt.x), float(e.pt.y), e.wheel, e.panX, e.panY, e.precise, e.horizontal, (e.mods & draw::kCtrl) != 0,
                          (e.mods & draw::kAlt) != 0))
                return false;
            updateStatus();
            sdlVariationsSync();
            invalidate();
            return true;
        case draw::MouseKind::Pinch:  // the zoom around the point between the fingers (core/map_input.inc: mapPinch)
            if (!open()) return false;  // Alt: the active brush's size (mapBrushPinch); no brush: the zoom
            if (!((e.mods & draw::kAlt) && mapBrushPinch(gState, e.pinch)) && !mapPinch(gState, float(e.pt.x), float(e.pt.y), e.pinch))
                return false;
            updateStatus();
            invalidate();
            return true;
        case draw::MouseKind::SmartZoom:  // macOS's smart zoom: in at the point, then out again (core/map_input.inc: mapSmartZoom)
            if (!open()) return false;
            mapSmartZoom(gState, float(e.pt.x), float(e.pt.y));
            updateStatus();
            invalidate();
            return true;
        case draw::MouseKind::Leave:
            gState.mouseIn = false;
            invalidate();
            return true;
        default: return false;
        }
    }
    // While a live game shows: the tooltip of its bar's "Approximation" chip (how close the simulation is to the game).
    std::wstring tip(draw::Point pt) override { return simBarTip(pt, draw::Rect(0, 0, width(), height())); }
    bool hoverTip() const override { return simBarShown(); }
    // The core's cursor (core/map_input.inc: the move cursor over a selected unit, doodad or sprite and while it moves,
    // the resize cursors on the selected location's edges and corners), as the Windows map view's mapCursorAt.
    draw::Cursor cursor(draw::Point pt) override {
        if (panning) return draw::Cursor::SizeAll;
        if (!open()) return draw::Cursor::Arrow;
        if (simRushPointCursor(pt.x, pt.y, draw::Rect(0, 0, width(), height()))) return draw::Cursor::SizeAll;  // (the rush's A and B: a drag moves them)
        if (timelinePast()) return draw::Cursor::Arrow;
        const draw::Cursor c = mapCursorAt(gState, pt.x, pt.y);
        return c == draw::Cursor::Fill && simBarShown() ? draw::Cursor::Arrow : c;  // (a live game: left clicks do not fill)
    }
    // Each frame (drawMapOfRoot): Pan map moves the camera toward the mouse (core/map_input.inc). `dt`: the seconds
    // since the last step (a test gives them; else the clock's).
    void panStep(float dt = -1) {
        const auto now = std::chrono::steady_clock::now();
        if (dt < 0) dt = std::chrono::duration<float>(now - panLast).count();
        panLast = now;
        if (open() && (mapZoomGlideStep(gState, dt) | int(mapViewGlideStep(gState, dt)))) updateStatus(), invalidate();  // (the smooth zoom, a glide to a place: a frame's step, then the next frame)
        if (!panning && open()) edgeStep(dt);
        if (!panning || panDrags || !open()) return;
        // The first step after the map stood still: one frame's time at most (not the time since the last frame: the
        // map jumped when the pan began; GitHub #154).
        panMoved = middlePanStep(gState, float(last.x - anchor.x), float(last.y - anchor.y), panMoved ? dt : std::min(dt, 1.0f / 60));
        if (panMoved) clampCamera(), updateStatus(), invalidate();
    }
    // A drag of an object or an area at the view's edge: the map scrolls, and the drag goes on at the mouse's new place.
    void edgeStep(float dt) {
        const int zone = scale(28);
        if (edgeDragStep(gState, edgeDrag, width(), height(), zone, edgeMoved ? dt : std::min(dt, 1.0f / 60))) {
            edgeMoved = true;
            mapMouseMove(gState, gState.mouseX, gState.mouseY, dragMods);
            updateStatus();
            return invalidate();
        }
        edgeMoved = false;
    }
    // The mouse capture went away during a press (the window lost the focus: Alt+Tab, another program; the host's
    // SDL_EVENT_WINDOW_FOCUS_LOST): the stroke, the drag or the pan ends at once where the mouse was last, as one undo
    // step, as a release there (the Windows map's WM_CAPTURECHANGED). The first terrain is the palette's pick again after
    // a Shift stroke. After a release (the view lets the capture go itself) there is nothing left to end.
    void captureLost() override {
        rightDown = false, leftUpInPan = false;
        rushCaptured = false, simRushDragLost();
        if (panning) {
            panning = false;
            if (gState.drag == Drag::Pan || gState.drag == Drag::AutoPan) gState.drag = Drag::None;
            gState.dirty = true;
        }
        if (gState.drag != Drag::None || gAreaMeasure.held) mapMouseUp(gState, gState.mouseX, gState.mouseY, 0);  // (a Measure stroke too)
        invalidate();
    }
    // The release of the middle button: the press ends. A left drag from before the pan (move units, paint, a Shift
    // stroke) goes on while its button is held: the view keeps the capture. If its button went up during the pan, the
    // drag ends here (captureLost: a release where the mouse was last).
    void panEnd() {
        if (!panning) return;
        panning = false;
        if (gState.drag == Drag::Pan || gState.drag == Drag::AutoPan) gState.drag = Drag::None;
        gState.dirty = true;
        const bool pressed = gState.drag != Drag::None || gAreaMeasure.held;  // (a Measure stroke has no drag of its own)
        if (pressed && !leftUpInPan) return;
        if (pressed) captureLost();  // (the left release of the pan: the drag ends where the mouse was last)
        leftUpInPan = false;
        if (rushCaptured) return;  // (the rush's A or B still moves: its left release lets the mouse go)
        if (draw::Host* h = host()) h->capture(*this, false);
    }
};

// The shortcuts and the menus (sdl_menus.inc).
bool shortcutRun(const draw::KeyEvent& e);
bool sdlEnabled(int id);  // (sdl_menus.inc)
bool sequenceKey(const draw::KeyEvent& e);
void menusIfDirty();
bool sdlNativeMenuBar();  // (sdl_native_menus.inc: the menus are in the system's menu bar, macOS)
void command(int id);

// The Log at the bottom of the window (core/views_log.inc; shell_sdl.inc adds the lines).
LogPaneView gLogPane;
draw::View& collabChatView();  // (sdl_collab.inc: the chat column right of the Log, in a session)
bool collabChatShown();

// The floating palettes (sdl_palette_float.inc): the active mode's palette window opens or closes for the state, and
// the palette's views move into it or back (true: they are in its window; `slot` is their place in the side bar, in
// the main window).
bool floatPaletteSync(Mode m, bool shown, bool alt, draw::Rect slot);
// The ground of a side bar: a shade darker than the panels, with a rounded card behind each group. It is over the map (a
// folded side bar opens over it) and under the panels; it gives the edges and the menus to the main window.
struct SideGround final : draw::View {
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the side bar"; }
    int side = 0;
    bool over = false;  // (open over the map: a press between the panels stays off the map)
    static draw::Color ground() {
        const auto part = [](int v) { return gLightTheme ? v * 94 / 100 : v * 62 / 100; };
        return draw::rgb(part(GetRValue(kBg)), part(GetGValue(kBg)), part(GetBValue(kBg)));
    }
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    draw::Cursor cursor(draw::Point p) override;
    int wheelScrolls(draw::Point) override { return 0; }
};
// A folded side bar: an icon for each of its panels. A click opens the side bar over the map, with that panel; a click on the
// one that shows, or on the map, closes it.
struct SideStrip final : draw::View {
    std::wstring feedbackName(stardraft::draw::Point p) override { std::wstring t = tip(p); return t.empty() ? L"the side bar" : t; }
    int side = 0;
    std::vector<int> panels;
    int hot = -1;
    int cell() const { return width(); }
    int at(draw::Point p) const { return p.y >= 0 && p.x >= 0 && p.x < width() && p.y / std::max(1, cell()) < int(panels.size()) ? p.y / cell() : -1; }
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    draw::Cursor cursor(draw::Point p) override { return at(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point p) override { return at(p) >= 0 ? panelName(panels[size_t(at(p))]) : std::wstring(); }
    bool hoverTip() const override { return true; }
};
void palettePanelsLoad(int doc);  // (sdl_palette_panels.inc)
void palettePanelsPlace();
void panelWindowsSync(bool shown);  // (sdl_panel_windows.inc: the minimap's and the Inspector's windows)
void palettePanelsSync();  // (sdl_palette_panels.inc: the active tab's panels show in the Map workspace)

void paintTabDrag(draw::Canvas& c);  // (sdl_palette_panels.inc: a side bar tab's drag, over the main window)

// The main window: the menu bar, the document tabs under it, the top tool bar (core/views_topbar.inc), the workspace rail, the status bar, the map view with its minimap and
// the panes that are not on this system yet, placed by computeLayout.
struct MainView final : draw::View {
    kit::MenuBar menus;
    TopBarView topBar;  // the top tool bar under the menus: the icons, the modes, Build, Report feedback
    TabsView tabs;
    RailView rail;
    StatusView status{gState};
    MapView map;
    MinimapView minimap;
    ModeBarView modes;  // the modes' segmented control, at the top bar's right
    NotHereView notHere;  // the workspace area of a workspace with no view on this system
    PieView pie;  // the pie palette (core/views_palette.inc): over the map while Space is held in Terrain mode
    PickPieView pickPie;  // the pie palette of the Units, Doodads and Sprites modes, and of Custom in Terrain mode (core/views_pick_pie.inc)
    bool pickPieStamps = false;  // pickPie's items are the tileset's custom terrain (their indexes in stampsList())
    // Terrain mode with Custom on: Space has the rings of the custom terrain, not the ring of terrains.
    static bool pieOfStamps() { return gState.mode == Mode::Terrain && tilesOn() && gTiles->stamps; }
    bool pieShown() const { return pie.shown() || pickPie.shown(); }
    Mode pickPieMode = Mode::Units;  // the mode and the map of pickPie's items (another mode or map at the pick: no change)
    const void* pickPieMap = nullptr;
    std::map<int, int> pickPieGround;  // a doodad's terrain (pickPieGroundOf), for the pie that is open
    // The terrain a doodad is on: the one most of the tile groups it needs are of (a group between two terrains: half
    // for each); a doodad that needs none: the terrain with the name of its group. 0: none.
    int pickPieGroundOf(int value) {
        if (gState.mode != Mode::Doodads || gState.mode != pickPieMode || gState.ed.get() != pickPieMap) return 0;
        if (const auto it = pickPieGround.find(value); it != pickPieGround.end()) return it->second;
        int& out = pickPieGround[value];
        const Editor& ed = *gState.ed;
        const DoodadType* d = ed.doodadTypes().find(uint16_t(value));
        if (!d) return 0;
        const auto& groups = solidGroupTerrains();
        std::map<uint16_t, int> votes;
        for (const uint16_t g : d->required)
            if (g && g < groups.size()) {
                const auto [a, b] = groups[g];
                if (a) votes[a] += b && b != a ? 1 : 2;
                if (b && b != a) votes[b] += 1;
            }
        int best = 0;
        for (const auto& [t, n] : votes)
            if (n > best) best = n, out = t;
        if (out || !d->groupString) return out;
        const std::string name = ed.unitTypes().statText(d->groupString - 1u);
        if (const IsomTerrainTable* table = IsomTerrainTable::forEra(ed.era()))
            for (uint16_t t = 1; t <= table->terrainCount() && !out; ++t)
                if (table->isTerrain(t) && !name.empty() && ed.terrainName(t) == name) out = t;
        return out;
    }

    MainView() {
        initPanels();
        add(menus, draw::Rect(0, 0, 0, 0));
        add(topBar, draw::Rect(0, 0, 0, 0));
        add(tabs, draw::Rect(0, 0, 0, 0));
        add(rail, draw::Rect(0, 0, 0, 0));
        add(status, draw::Rect(0, 0, 0, 0));
        add(gLogPane, draw::Rect(0, 0, 0, 0));
        add(gTimelineView, draw::Rect(0, 0, 0, 0));  // (core/views_timeline.inc)
        add(collabChatView(), draw::Rect(0, 0, 0, 0));
        add(map, draw::Rect(0, 0, 0, 0));
        for (int s = 0; s < 2; ++s) sideGround[s].side = sideStrip[s].side = s, add(sideGround[s], draw::Rect(0, 0, 0, 0)), add(sideStrip[s], draw::Rect(0, 0, 0, 0));
        add(minimap, draw::Rect(0, 0, 0, 0));
        add(gInspectorSdl, draw::Rect(0, 0, 0, 0));  // (core/views_inspector.inc)
        add(gToolStripView, draw::Rect(0, 0, 0, 0));  // the tool strip (core/views_toolstrip.inc)
        add(gLayersPanel, draw::Rect(0, 0, 0, 0));  // (core/views_layers.inc)
        add(gElementsPanel, draw::Rect(0, 0, 0, 0));  // (core/elements_tool.inc)
        add(gNotesPanel, draw::Rect(0, 0, 0, 0));  // (core/views_notes.inc)
        add(modes, draw::Rect(0, 0, 0, 0));
        for (PanelTabsView& t : gPanelTabsSdl) add(t, draw::Rect(0, 0, 0, 0));
        add(gOwnerBox, draw::Rect(0, 0, 0, 0));
        add(gFilterSdl, draw::Rect(0, 0, 0, 0));
        add(gSearchSdl, draw::Rect(0, 0, 0, 0));
        add(gSectionDropSdl, draw::Rect(0, 0, 0, 0));
        add(gSortBtnSdl, draw::Rect(0, 0, 0, 0));  // (Tab goes in the order of the screen: Sort, then View)
        add(gPieBtnSdl, draw::Rect(0, 0, 0, 0));
        add(gViewBtnSdl, draw::Rect(0, 0, 0, 0));
        add(gLocSortBtnSdl, draw::Rect(0, 0, 0, 0));
        add(gPalList, draw::Rect(0, 0, 0, 0));
        add(gVariationsView, draw::Rect(0, 0, 0, 0));  // (core/views_variations.inc: under the terrain list)
        gTilesDockPanel.holdGrid(gTilesDockGrid);  // the Tiles panel (core/views_tiles.inc): the grid is in the panel on this system
        add(gTilesDockPanel, draw::Rect(0, 0, 0, 0));
        add(gLocList, draw::Rect(0, 0, 0, 0));
        for (OtherPanel& o : gOther) {
            OtherSearchRow* r = &o.row;
            add(o.strip, draw::Rect(0, 0, 0, 0));
            add(o.list, draw::Rect(0, 0, 0, 0));
            add(r->owner, draw::Rect(0, 0, 0, 0));
            add(r->ownerCatch, draw::Rect(0, 0, 0, 0));
            add(r->section, draw::Rect(0, 0, 0, 0));
            add(r->sectionCatch, draw::Rect(0, 0, 0, 0));
            add(r->box, draw::Rect(0, 0, 0, 0));
            add(r->catcher, draw::Rect(0, 0, 0, 0));  // (over the box)
            add(r->sort, draw::Rect(0, 0, 0, 0));
            add(r->view, draw::Rect(0, 0, 0, 0));
        }
        add(notHere, draw::Rect(0, 0, 0, 0));
        add(gStartView, draw::Rect(0, 0, 0, 0));  // the start page (sdl_start.inc): no map open
        add(gNewView, draw::Rect(0, 0, 0, 0));    // the New page (sdl_new_page.inc): File > New project, a card
        for (auto& [w, v] : gWorkspaceViews) add(*v, draw::Rect(0, 0, 0, 0));
        add(gLoadingView, draw::Rect(0, 0, 0, 0));  // (over the workspace's views)
        add(pie, draw::Rect(0, 0, 0, 0));  // (the last child: over the map)
        pie.setVisible(false);
        pie.picture = [](uint16_t t, int tiles) { return pieBitmap(t, tiles); };
        pie.ground = [](uint16_t t) { return gState.ed ? terrainGround(*gState.ed, t) : uint16_t(0); };
        add(pickPie, draw::Rect(0, 0, 0, 0));
        pickPie.setVisible(false);
        floatingCardsAdd(*this);  // (the floating cards: over the map, the pies)
        pickPie.art = [this](draw::Canvas& c, int value, draw::Rect box) {
            if (gState.mode != pickPieMode || gState.ed.get() != pickPieMap) return;
            if (pickPieStamps) {
                if (const auto& list = stampsList(); pieOfStamps() && size_t(value) < list.size()) stampsDrawPicture(c, list[size_t(value)], box);
                return;
            }
            // A unit: its sprite (as on the map), not its command icon. New pictures have the palette's time in a
            // paint (kPaletteArtBudgetMs from the paint's first one); the others come in the next frames.
            static std::chrono::steady_clock::time_point until{};
            const auto now = std::chrono::steady_clock::now();
            const auto budget = std::chrono::microseconds(int64_t(kPaletteArtBudgetMs * 1000));
            if (now > until + budget) until = now + budget;  // (the paint before is over: this one's time starts)
            const int left = gPaletteArtLeft;
            gPaletteArtDeadline = until;
            draw::Bitmap* b = paletteBitmap(gState.mode, value, gState.playerOwner, false, true);
            gPaletteArtDeadline = {};
            if (b) drawPaletteArt(c, *b, box);
            else if (gPaletteArtLeft != left) pickPie.invalidate();
        };
        pickPie.groundOf = [this](int value) { return pickPieGroundOf(value); };
        pickPie.groundPicture = [this](int terrain, int tiles) -> draw::Bitmap* {
            if (gState.mode != pickPieMode || gState.ed.get() != pickPieMap) return nullptr;
            return pieBitmap(uint16_t(terrain), tiles);
        };
        relayout();
    }
    ~MainView() override {
        panelWindowsSync(false);  // (the minimap and the Inspector come back from their windows)
        // (the children go before the members do: their views unlink here)
        const auto kids = children();
        for (View* c : kids) remove(*c);
    }

    void resized() override { relayout(); }

    // Tab's order follows the screen: the menu bar, the document tabs, the top bar (with the modes in it: TopBarView),
    // the workspace rail, the left side bar from the top down, the map (or the workspace's view), the right side bar from
    // the top down, then the Log's bar. (The status bar has nothing to click.)
    std::vector<View*> tabChildren() const override {
        std::vector<View*> first{const_cast<kit::MenuBar*>(&menus), const_cast<TabsView*>(&tabs), const_cast<TopBarView*>(&topBar),
                                 const_cast<RailView*>(&rail)};
        std::vector<View*> rest;
        for (View* c : children())
            if (std::find(first.begin(), first.end(), c) == first.end() && c != &modes && c != &gLogPane && c != &status && c != &pie && c != &pickPie) rest.push_back(c);
        // The middle: the views left of the map (the left side bar), the map's column, the views right of it.
        const draw::Rect m = map.shown() ? map.frame() : draw::Rect(0, 0, width(), height());
        auto column = [&](const View* v) {
            const draw::Rect f = v->frame();
            return f.right <= m.left + 1 ? 0 : f.left >= m.right - 1 ? 2 : 1;
        };
        std::stable_sort(rest.begin(), rest.end(), [&](const View* a, const View* b) {
            const int ca = column(a), cb = column(b);
            if (ca != cb) return ca < cb;
            return a->frame().top < b->frame().top;
        });
        first.insert(first.end(), rest.begin(), rest.end());
        first.push_back(&gLogPane);
        first.push_back(const_cast<StatusView*>(&status));
        return first;
    }
    // Tab from `v` to the next view of the order (back: the view before it), as the router's Tab: the modes give the
    // focus on when the top bar has no part after them.
    void tabFrom(View& v, bool back) {
        std::vector<View*> chain;
        focusChain(chain);
        if (chain.empty()) return;
        size_t i = 0;
        while (i < chain.size() && chain[i] != &v) ++i;
        if (i == chain.size()) i = 0;
        View* next = chain[back ? (i + chain.size() - 1) % chain.size() : (i + 1) % chain.size()];
        next->focus();
        if (next->hasFocus()) next->tabbedTo(back);
    }

    // The menus' keys run when no view takes the key (the focused view first, then up to here). A search box takes the
    // letters and digits it types: the map's one-letter shortcuts (T, U, G, Q...) wait while it has the keyboard.
    // Cursor chat (sdl_collab.inc) takes the typed text while it is open.
    bool text(const draw::TextEvent& e) override { return collabChatText(e.utf8); }
    bool key(const draw::KeyEvent& e) override {
        // With no focused control, Down enters the recent-map shelf directly.
        if (gStartView.visible() && !gStartView.hasFocus() && e.down && e.key == draw::Key::Down && !e.mods) {
            gStartView.focus();
            if (gStartView.key(e)) return true;
        }
        if (simKey(e)) return true;  // (Esc ends a live game)
        if (simBarShown()) return shortcutRun(e);  // (a live game: the menus' keys only, not the map's)
        // A trigger value's pick on the map (core/map_pick.inc, VIEW-77): Esc stops it; only the camera's keys work (the
        // arrows move the view, the zoom keys zoom), the others do nothing.
        if (mapPickActive()) {
            if (!e.down) return true;
            if (e.key == draw::Key::Escape) return mapPickCancel(true), true;
            const bool arrow = e.key == draw::Key::Left || e.key == draw::Key::Right || e.key == draw::Key::Up || e.key == draw::Key::Down;
            if (arrow && !(e.mods & (draw::kCtrl | draw::kAlt))) {
                const float step = 64 / std::max(gState.zoom, 0.01f);
                gState.camX += (e.key == draw::Key::Left ? -step : e.key == draw::Key::Right ? step : 0);
                gState.camY += (e.key == draw::Key::Up ? -step : e.key == draw::Key::Down ? step : 0);
                clampCamera();
                gState.dirty = true;
                map.invalidate();
                return true;
            }
            const bool cmd = (e.mods & (draw::kCtrl | draw::kSuper)) != 0;
            const bool zoom = (!e.numberRow && !cmd && (e.key == draw::Key::Minus || e.key == draw::Key::Plus)) ||
                              (cmd && (e.key == draw::Key::Minus || e.key == draw::Key::Plus || e.key == draw::Key::Equals));
            if (!zoom) return true;
            if (!e.repeat) command(e.key == draw::Key::Minus ? ID_VIEW_ZOOMOUT : ID_VIEW_ZOOMIN);
            return true;
        }
        const int k = int(e.key);
        const bool typed = (k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9') || (k >= int(draw::Key::Plus) && k <= int(draw::Key::Equals));  // (and the signs: a one-key shortcut on "/" waits too)
        const bool typing = gSearchSdl.field().hasFocus() || gFilterSdl.field().hasFocus() || gFilesPage.typing() || sdlMapPageTyping() || sdlQuickPickTyping() ||
                            typingFocusIn(*this) ||  // (a kit text field of a view: the New page, Program options)
                            palettePanelsTyping();   // (a palette window's search box, as the side bar's)
        // The focused Triggers pane types too: a letter or a digit opens its block picker (from the text event), so the
        // map's keys (the player 1 to 0, the tools V B A F, Q) do not run (Windows: editFocus for the pane).
        if (collabChatKey(e, typing || trigPaneFocused())) return true;  // (cursor chat: / opens it; while open it takes the keys)
        if ((typing || trigPaneFocused()) && typed && !(e.mods & (draw::kCtrl | draw::kAlt))) return false;
        // A text field with the keyboard gets the Ctrl+Alt keys first: on many layouts they type a character (AltGr is
        // Ctrl+Alt on Windows: Polish Ctrl+Alt+L is ł), so no shortcut runs (the layer keys, the terrain kinds).
        if (typing && (e.mods & draw::kCtrl) && (e.mods & draw::kAlt)) return false;
        // An earlier state on the timeline: its keys (Space plays, the arrows go through the entries, Esc ends it).
        if (!typing && timelinePast() && timelineKey(e)) return true;
        // During the overview only Space counts: no key opens a window or goes to another tab while it is held.
        if (gMapPeek.on && e.key != draw::Key::Space) return true;
        // Edit > Resize map: Enter makes the change, Esc leaves it (core/map_resize_mode.inc).
        if (e.down && !e.repeat && !e.mods && !typing && (e.key == draw::Key::Enter || e.key == draw::Key::Escape) && map.shown() &&
            gWorkspace == Workspace::Map && !pieShown() && !mapPickActive() &&
            mapResizeKey(e.key == draw::Key::Enter, e.key == draw::Key::Escape))
            return true;
        // Enter on the map: the selected location's or unit's properties (the Windows map's key).
        if (e.down && !e.repeat && e.key == draw::Key::Enter && !e.mods && !typing && map.shown() && mapEnterSdl()) return true;
        // Esc with the pie palette open (from the menu): it closes with no change.
        if (e.down && e.key == draw::Key::Escape && pieShown()) return pieClose(), true;
        // Esc with the New page (Cancel) or the start page over the open map (File > New): the page closes. (A field of the
        // New page that has the keyboard gives Esc to the page: core/views_new_page.inc.)
        if (e.down && !e.repeat && e.key == draw::Key::Escape && !e.mods && newPageEscape()) return true;
        if (!typing && newPageKey(e)) return true;
        // Esc on a control of the window that does not use it (a tool bar's button, a tab, a list): the keyboard goes
        // back to the map.
        if (e.down && !e.repeat && e.key == draw::Key::Escape && !e.mods && map.shown() && !map.hasFocus() && hasFocusIn(*this) && !hasFocus()) {
            map.focus();
            return true;
        }
        // The overview (core/map_input.inc: mapPeekStart) while Ctrl+Space is held on the map (Space alone is the pie
        // palette's). Letting go goes to the place at the mouse; when the program lost the keyboard, the view from
        // before comes back.
        if (e.key == draw::Key::Space && !e.down && gMapPeek.on) return mapPeekEnd(gState, SDL_GetKeyboardFocus() != nullptr), map.invalidate(), true;
        if (e.key == draw::Key::Space && e.down && !pieShown() && e.mods == draw::kCtrl && !typing && map.shown() &&
            gState.ed && gState.ed->isOpen() && (map.hasFocus() || !hasFocusIn(*this))) {
            if (!e.repeat) mapPeekStart(gState), map.invalidate();
            return true;
        }
        // Space on the map: the pie palette while it is held (the Windows map's VK_SPACE, also with Shift): the terrains
        // in Terrain mode, the palette's groups and items in Units, Doodads and Sprites mode. Its repeats do nothing
        // more, and letting go paints with the slice's terrain (or picks its item), with any keys held. When the program
        // lost the keyboard (Alt+Tab: SDL lets go of the held keys), the ring closes with no change (the Windows
        // WM_KILLFOCUS).
        if (e.key == draw::Key::Space && !e.down && pieShown()) {
            if (SDL_GetKeyboardFocus()) return pieRelease((e.mods & (draw::kShift | draw::kCtrl)) != 0), true;
            return pieClose(), true;
        }
        if (e.key == draw::Key::Space && e.down && !(e.mods & ~unsigned(draw::kShift)) && !typing && map.shown() &&
            (map.hasFocus() || !hasFocusIn(*this))) {
            if (!e.repeat) pieOpen();
            return pieShown();
        }
        // The number row in the Map workspace, by the key's place for any keyboard layout: 1 to 0 and the two keys
        // after 0 (- and = on a US keyboard) are the players 1 to 12 (also with Shift: AZERTY's digits), before the
        // zoom keys + and -; Ctrl (macOS: Cmd) with - zooms out, with + or = in (the layout's keys). The number pad's
        // + and - still zoom. While a field types, a number row key that it does not take runs no shortcut (German ß
        // or a dead key at those places).
        const bool ctrl = (e.mods & (draw::kCtrl | draw::kSuper)) != 0;
        const bool padZoom = !e.numberRow && !ctrl && (e.key == draw::Key::Minus || e.key == draw::Key::Plus);  // (the number pad's)
        const bool zoomKey = padZoom || (ctrl && (e.key == draw::Key::Minus || e.key == draw::Key::Plus || e.key == draw::Key::Equals));
        if (typing && e.numberRow && !ctrl && !(e.mods & draw::kAlt)) return false;
        if ((e.numberRow || zoomKey) && e.down && !typing && gWorkspace == Workspace::Map && !(e.mods & draw::kAlt)) {
            const int id = zoomKey ? (e.key == draw::Key::Minus ? ID_VIEW_ZOOMOUT : ID_VIEW_ZOOMIN) : !ctrl ? ID_PLAYER_1 + e.numberRow - 1 : 0;
            if (id && sdlEnabled(id)) {
                if (!e.repeat) command(id);  // (as the shortcuts: a held key runs once)
                return true;
            }
        }
        if (shortcutRun(e)) return true;  // (the menus' keys first, as the Windows accelerators run before the map's keys)
        // The map's keys (Esc, R, the arrows) run only when the map has the keyboard, or no view has it (as the Windows
        // map window's WM_KEYDOWN): Left or Right in a list does not move the selected units.
        // View > Map only: an Esc that the map has nothing to do for (a paste, a shape, a tool, the selection go first)
        // shows the rest again.
        bool mapEscIdle(const AppState& app);  // (core/map_input.inc)
        if (gMapOnly && e.down && e.key == draw::Key::Escape && !e.mods && mapEscIdle(gState)) {
            gMapOnly = false;
            shellRelayout(), shellMenusChanged();
            return true;
        }
        return e.down && !typing && !timelinePast() && map.shown() && (map.hasFocus() || !hasFocusIn(*this)) && mapKey(e);
    }

    // A right click on the minimap, the tool strip or the modes' bar (the Windows main window's WM_CONTEXTMENU): the
    // dock menu (core/menu_model.inc: dockMenuModel), Left or Right, and Hide for the minimap.
    bool mouse(const draw::MouseEvent& e) override {
        // A swipe of three fingers (macOS's Swipe between pages) that no view took: the next tab (to the left) or the
        // tab before, as Safari goes between its pages (the tabs' strip takes a two-finger swipe too: core/views_tabs.inc).
        if (e.kind == draw::MouseKind::Swipe) return swipeTabs(e.swipe), true;
        if (splitMouse(e)) return true;
        if (e.kind != draw::MouseKind::Up || e.button != 1) return false;
        auto over = [&](const draw::View& v) { return v.parent() == this && v.shown() && v.frame().contains(e.pt); };
        const bool mini = over(minimap), strips = std::any_of(gOther.begin(), gOther.end(), [&](const OtherPanel& o) { return over(o.strip); });
        const bool tools = !mini && (over(gToolStripView) || strips || over(modes));
        if (!mini && !tools) {
            // Nothing took the right click: a menu with only Report feedback (the Windows feedbackAfterRightClick), when
            // no menu opened for it (a view's menu may open after the event: the check waits for that); on a mode's
            // palette in the side bar (the location list, the boxes over a list, the Tiles panel), Make floating first.
            // The map and the text fields are left alone.
            draw::Point local;
            draw::View* under = viewAt(e.pt, local);
            for (draw::View* v = under; v && v != this; v = v->parent())
                if (v == &map || dynamic_cast<kit::TextField*>(v)) return false;
            const draw::Point at = e.pt;
            const std::wstring on = sdlFeedbackOn(*this, at, L"");
            const std::optional<Mode> palette = floatPaletteDockedAt(under);
            shellPost([this, at, on, palette] {
                if (kit::Menu::open()) return;
                std::vector<kit::MenuItem> items;
                if (palette) items.push_back(sdlPaletteFloatItem(*palette));
                sdlPopupMenu(*this, at, std::move(items), on);
            });
            return true;
        }
        int panel = mini ? kPanelMinimap : int(gState.mode);  // (the tool strip, the modes: as the panel's tab's menu)
        for (int k = 0; !mini && k < kModeCount; ++k)
            if (over(gOther[size_t(k)].strip)) panel = k;
        shellPanelMenu(panel, e.pt.x, e.pt.y, mini ? std::wstring(L"the minimap") : sdlFeedbackOn(*this, e.pt, L""));
        return true;
    }

    // The side bars' drag edges (the layout's splitters: the gap between a side bar and the map, in the Map workspace):
    // the width cursor over them; a drag with the left button changes the side's width (96-dpi pixels, kMinSideW to
    // kMaxSideW) while the map keeps its middle in place; the release saves the width in the dock settings (core/
    // dock_prefs.inc: saveDock), as the Windows main window's WM_LBUTTONDOWN, WM_MOUSEMOVE and WM_LBUTTONUP did.
    // The edge between two groups: the height cursor; a drag changes the height of the group that does not fill the side; a
    // double click gives it the panel's own height again (the minimap: the map's shape).
    std::vector<LayoutSplitter> splitters;
    std::vector<GroupLayout> groups;  // the side bars' groups as they show, top down
    bool mapOnlyBefore = false;  // (View > Map only at the last layout)
    const void* mapOnlyTab = nullptr;  // (the tab's editor at the last layout)
    bool mapOnlyTimeline = false;  // (Map only has the timeline under the map)
    SideGround sideGround[2];
    SideStrip sideStrip[2];
    bool sideOpen[2] = {};  // (a folded side bar is open over the map)
    draw::Rect stripAt;  // (a skin: the ornate strip along the window's lower edge)
    draw::Rect bezelAt, bezelGround;  // (a skin: the map with its frame; that and the room around the frame)
    draw::Rect docks[2], mapAt;  // the side bars' columns (empty: the side takes no room) and the map, in the Map workspace
    void paint(draw::Canvas& c) override {
        if (!stripAt.empty()) c.skin("ground", stripAt), c.skin("bottomStrip", stripAt);
        if (!bezelAt.empty()) c.skin("ground", bezelGround), c.skin("bezel", bezelAt);
    }
    void paintOver(draw::Canvas& c) override {
        const int m = scale(kFrameReach);
        if (gWorkspace == Workspace::Map)
            for (const GroupLayout& g : groups) stardraft::kit_sdl::drawSkinPatch(c, "panelFrame", {int(g.frame.left) - m, int(g.frame.top) - m, int(g.frame.right) + m, int(g.frame.bottom) + m});
        paintTabDrag(c);
    }  // (a tab's drag: its drop target and its ghost)
    int splitDrag = -1, splitGrab = 0;
    int splitAt(draw::Point pt) const {
        for (size_t i = 0; i < splitters.size(); ++i)
            if (draw::Rect(splitters[i].rc).contains(pt)) return int(i);
        return -1;
    }
    draw::Cursor cursor(draw::Point pt) override {
        const int i = splitDrag >= 0 ? splitDrag : splitAt(pt);
        if (i < 0 || i >= int(splitters.size())) return draw::Cursor::Arrow;
        return splitters[size_t(i)].kind == LayoutSplitter::Height ? draw::Cursor::SizeNS : draw::Cursor::SizeWE;
    }
    const GroupLayout* groupAt(int side, int group) const {
        for (const GroupLayout& g : groups)
            if (g.side == side && g.group == group) return &g;
        return nullptr;
    }
    const GroupLayout* groupShowing(int panel) const {
        for (const GroupLayout& g : groups)
            if (g.panel == panel) return &g;
        return nullptr;
    }
    int groupHeight(const LayoutSplitter& s) const {
        const GroupLayout* g = groupAt(s.side, s.group);
        return g ? int(g->frame.bottom - g->frame.top) : 0;
    }
    static DockGroup* dockGroup(const LayoutSplitter& s) {
        auto& gs = gDock.panels.sides[s.side];
        return s.group >= 0 && s.group < int(gs.size()) ? &gs[size_t(s.group)] : nullptr;
    }
    bool splitMouse(const draw::MouseEvent& e) {
        if (e.kind == draw::MouseKind::DoubleClick && e.button == 0)
            if (const int i = splitAt(e.pt); i >= 0 && splitters[size_t(i)].kind == LayoutSplitter::Height) {
                if (DockGroup* g = dockGroup(splitters[size_t(i)])) g->height = 0;  // (the panel's own height again)
                relayout();
                saveDock();
                return true;
            }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && splitDrag < 0) {
            const int i = splitAt(e.pt);
            if (i < 0) return false;
            const LayoutSplitter s = splitters[size_t(i)];
            const bool high = s.kind == LayoutSplitter::Height;
            splitDrag = i, splitGrab = high ? e.pt.y : e.pt.x;
            if (DockGroup* g = high ? dockGroup(s) : nullptr) g->height = MulDiv(groupHeight(s), 96, int(gDpi));  // (from its height now)
            if (draw::Host* h = host()) h->capture(*this, true);
            return true;
        }
        if (splitDrag < 0) return false;
        const LayoutSplitter s = splitDrag < int(splitters.size()) ? splitters[size_t(splitDrag)] : LayoutSplitter{};
        const bool high = s.kind == LayoutSplitter::Height;
        if (e.kind == draw::MouseKind::Move && high) {
            const int dy = MulDiv(e.pt.y - splitGrab, 96, int(gDpi)), way = s.below ? -1 : 1;
            DockGroup* g = dockGroup(s);
            if (!g) return true;
            const int nh = std::max(80, g->height + way * dy);
            if (nh != g->height) {
                const int before = groupHeight(s);
                g->height = nh;
                relayout();
                splitGrab += way * (groupHeight(s) - before);  // (the edge stays under the mouse, also at its limits)
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Move) {
            const int dpi = int(gDpi), dx = MulDiv(e.pt.x - splitGrab, 96, dpi);
            int& w = s.side == 0 ? gDock.leftW : gDock.rightW;
            const int nw = std::clamp(w + (s.side == 0 ? dx : -dx), kMinSideW, kMaxSideW);
            if (nw != w) {
                splitGrab += MulDiv(s.side == 0 ? nw - w : w - nw, dpi, 96);
                const float z = gState.zoom > 0 ? gState.zoom : 1.0f;
                const float cx = gState.camX + float(map.width()) / 2.0f / z, cy = gState.camY + float(map.height()) / 2.0f / z;
                w = nw;
                relayout();
                gState.camX = cx - float(map.width()) / 2.0f / z, gState.camY = cy - float(map.height()) / 2.0f / z;
                gState.dirty = true;
                map.invalidate();
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 0) {
            if (DockGroup* g = high ? dockGroup(s) : nullptr) g->height = MulDiv(groupHeight(s), 96, int(gDpi));  // (as it is: within its limits)
            splitDrag = -1;
            if (draw::Host* h = host()) h->capture(*this, false);
            saveDock();
            return true;
        }
        return true;  // (another button while the edge is held)
    }
    void captureLost() override {
        if (splitDrag < 0) return;
        splitDrag = -1;
        saveDock();
    }

    // The map's own keys (the Windows map's WM_KEYDOWN; the core's functions, core/map_input.inc): Esc stops the step
    // or clears the selection, R and Shift+R turn what is on the cursor (M and Shift+M mirror it), the arrows move the
    // selected units or the view.
    bool mapKey(const draw::KeyEvent& e) {
        const bool arrow = e.key == draw::Key::Left || e.key == draw::Key::Right || e.key == draw::Key::Up || e.key == draw::Key::Down;
        if (!map.open() || (e.mods & draw::kAlt) || ((e.mods & draw::kCtrl) && !arrow)) return false;
        const bool shift = (e.mods & draw::kShift) != 0, ctrl = (e.mods & draw::kCtrl) != 0;
        if (e.key == draw::Key::Escape && gMirroredCopyJob.valid()) {
            cancelMirroredCopy();
            return true;
        }
        if (e.key == draw::Key::Escape && remixBusy()) {  // (a remix being made: it stops, the terrain stays)
            cancelRemix();
            return true;
        }
        if (!e.mods && areaMeasureKey(e.key)) return true;  // (the Measure tools: Esc clears, Enter closes a polygon)

        switch (e.key) {
        case draw::Key::Escape:
            if (mapCancelStep(gState))
                if (draw::Host* h = host()) h->capture(map, false);
            break;
        case draw::Key('R'):  // (turn what is on the cursor; Terrain mode: or say what can be)
            if (gState.mode != Mode::Terrain && !cursorTurnable(gState)) return false;
            mapTurnPaste(gState, shift);
            break;
        case draw::Key('M'):  // (mirror what is on the cursor; else the key is not the map's)
            if (!cursorTurnable(gState)) return false;
            mapMirrorPaste(gState, shift);
            break;
        case draw::Key::Left:
        case draw::Key::Right:
        case draw::Key::Up:
        case draw::Key::Down:
            if (!mapArrowKey(gState, e.key == draw::Key::Left ? -1 : e.key == draw::Key::Right ? 1 : 0,
                             e.key == draw::Key::Up ? -1 : e.key == draw::Key::Down ? 1 : 0, shift, ctrl))
                return false;
            clampCamera();
            break;
        default: return false;
        }
        gState.dirty = true;
        map.invalidate();
        return true;
    }

    // The pie palette (core/palette_view.inc: pieTerrains): the ring in the middle of the map, its slice the one the
    // mouse points at. Nothing when the map has no terrain to paint (or the mode is not Terrain).
    void pieOpen() {
        if (gState.mode != Mode::Terrain || pieOfStamps()) return pickPieOpen();
        pie.onClick = [this] {  // (from the menu: a click picks; with Space held, a click picks too)
            pieRelease(shellCtrlOrShiftDown());
        };
        pie.onCancel = [this] { pieClose(); };
        pie.items = pieTerrains(gState);
        if (pie.items.empty() || !map.shown()) return;
        const draw::Rect m = map.frame();
        // The ring as wide as its terrains need, in the map's room (with the name's row under it), not smaller than at
        // first.
        const int fit = (std::min(m.width(), m.height() - 2 * PieView::labelHeight()) - scale(16)) / 2;
        pie.radius = std::max(pieRadius(), std::min(pieRadius(int(pie.items.size())), fit));
        const int s = pie.ringSize(), cx = (m.left + m.right) / 2, cy = (m.top + m.bottom) / 2;  // (the ring in the map's middle)
        pie.setFrame({cx - s / 2, cy - s / 2, cx - s / 2 + s, cy - s / 2 + s + PieView::labelHeight()});
        pie.setVisible(true);
        if (host()) host()->capture(pie, true);  // (the mouse's direction picks the slice also far outside the ring)
        const draw::Point at = host() ? host()->mouse(pie) : pie.middle();
        pie.hot = pie.sliceAt(at);
        pie.invalidate();
    }
    // The Variations strip after the terrain selection or its tiles changed: laid out again when it needs another
    // height (it shows or goes), else drawn again when its tiles changed (an edit, an undo).
    // (varCanShow, varW, varCap: the room that the last layout had for it; varShownH: the height it got)
    bool varCanShow = false;
    int varShownH = 0, varW = 0, varCap = 0;
    uint64_t varKey = 0;
    void variationsSync() {
        const int want = varCanShow ? std::min(gVariationsView.heightFor(varW), varCap) : 0;
        if (want != varShownH) {
            relayout();
            invalidate();
        }
        if (varShownH == 0 && (!gVarPreview.empty() || gVarStripHover)) setVariationPreview({}), setVariationStripHover(false);  // (the strip went: its preview too)
        const uint64_t key = gState.ed ? variationsKey() : 0;
        if (key != varKey) varKey = key, gVariationsView.invalidate(), gVariationsView.refresh();  // (the preview of the tiles as they are now)
    }
    // The rings of the palette's groups and items (core/views_pick_pie.inc), as large as the map, round its middle.
    // Nothing in a mode with no palette of items (Locations, Map layers).
    void pickPieOpen() {
        pickPie.onClick = [this] {  // (a click on an item picks it; on a group, the rings stay)
            if (const PickPieNode* n = pickPie.hotNode(); n && n->value < 0) return;
            pieRelease(shellCtrlOrShiftDown());
        };
        pickPie.onCancel = [this] { pieClose(); };
        if (!map.shown() || pieShown() || !gState.ed || !gState.ed->isOpen()) return;
        pickPieStamps = pieOfStamps();
        PickPieView::cellSize = pickPieStamps ? 72 : gState.mode == Mode::Doodads ? 62 : gState.mode == Mode::Sprites ? 56 : 50;
        pickPie.reset(pickPieStamps ? pickPieStampTree() : pickPieTree(gState));
        pickPieMode = gState.mode, pickPieMap = gState.ed.get(), pickPieGround.clear();
        // (custom terrain with no folders, one ring of items: the cells as wide as fills the turn, 56 to 110 px)
        if (const double n = double(pickPie.root.kids.size()); pickPieStamps && n > 4 && pickPie.root.kids[0].value >= 0)
            PickPieView::cellSize = std::clamp(int(PickPieView::kTurn * 72 / (n - PickPieView::kTurn / 2)), 56, 110);
        if (pickPie.root.kids.empty()) {
            if (pickPieStamps) setMessage(tr(L"This tileset has no custom terrain"));
            return;
        }
        pickPie.moreText = tr(pickPieStamps ? L"more in the Custom list" : L"more in the palette");
        pickPie.opened(gMapMotion);
        pickPie.setFrame(map.frame());
        pickPie.setVisible(true);
        if (host()) host()->capture(pickPie, true);  // (the mouse picks the slice also outside the map)
        pickPie.track(host() ? host()->mouse(pickPie) : pickPie.middle());
        pickPie.invalidate();
    }
    // The ring goes away with no change, and gives back the mouse.
    void pieClose() {
        if (pie.shown()) {
            pie.setVisible(false);
            if (host()) host()->capture(pie, false);
        }
        if (pickPie.shown()) {
            pickPie.setVisible(false);
            if (host()) host()->capture(pickPie, false);
        }
        invalidate();
    }
    // Space is let go: the brush paints with the slice's terrain (none in the middle). `add` (Shift or Ctrl held, as a
    // click in the palette): it goes into the picks that Spray and Fill use; the terrain in use stays a pick.
    void pieRelease(bool add = false) {
        if (pickPie.shown()) {  // (the rings of items: the hot item is the pick, as a click in the palette; a group: no change)
            pickPie.settle();  // (the slice under the mouse, with no hold)
            const PickPieNode* n = pickPie.hotNode();
            const int v = n && n->kids.empty() ? n->value : -1;
            const std::wstring name = v >= 0 ? n->label : std::wstring();
            pieClose();
            if (pickPieStamps) {  // (Custom: the custom terrain is the Brush's, as a click in the Custom list; not when the list changed)
                const auto& list = stampsList();
                if (v >= 0 && pieOfStamps() && gState.ed.get() == pickPieMap && size_t(v) < list.size() && widen(list[size_t(v)].name) == name)
                    stampsUse(list[size_t(v)]), invalidateMapView();
                return;
            }
            if (v >= 0 && gState.mode == pickPieMode && gState.ed.get() == pickPieMap) pickUnit(gState, v, add), invalidateMapView();
            return;
        }
        const int h = pie.hot;
        pieClose();
        if (h < 0 || h >= int(pie.items.size())) return;
        const bool picks = add && !gState.terrainRect;
        if (picks && pie.items[size_t(h)] == gState.palette) return;  // (the terrain in use: it stays a pick, and the others too)
        pickUnit(gState, pie.items[size_t(h)], picks);
        invalidateMapView();
    }

    // The menu bar's height; the top tool bar is under it (as the Windows menu and its top bar).
    // macOS: none, the menus are in the system's menu bar (sdl_native_menus.inc).
    static int menuBarHeight() { return sdlNativeMenuBar() ? 0 : scale(28); }
    // The modes' bar: in the top tool bar, after its icons (core/views_topbar.inc), in the window's coordinates (the tool
    // bar is under the menus and the tabs).
    RECT modeBarRect() const {
        RECT r = topBarModesRect();
        r.top += menuBarHeight() + tabStripHeight(), r.bottom += menuBarHeight() + tabStripHeight();
        return r;
    }

    // The side bars in a window that has no room for them (SHL-152): both get narrower, down to the least width; then the side
    // that does not have the active mode's panel folds to its strip, then the other. A side that the user folded stays so.
    bool sideFolded[2] = {};  // (as the last layout has them)
    void foldSides(LayoutInput& in) {
        const auto px = [&](int v) { return MulDiv(v, int(gDpi), 96); };
        const int room = in.clientW - in.railW, least = px(400), strip = px(36);
        bool used[2] = {}, fold[2] = {gDock.folded[0], gDock.folded[1]};
        int width[2] = {in.leftW, in.rightW};
        for (const LayoutInput::Group& g : in.groups) used[g.side] = true;
        const auto over = [&] {
            int need = least;
            for (int s = 0; s < 2; ++s) need += !used[s] ? 0 : fold[s] ? strip : px(width[s]);
            return MulDiv(need - room, 96, int(gDpi));
        };
        const auto narrow = [&] {
            for (int s : {0, 1}) width[s] = s ? in.rightW : in.leftW;
            for (int turn = 0; turn < 2; ++turn)
                for (int s = 0; s < 2; ++s) {
                    const int other = 1 - s, too = over();
                    if (too <= 0 || !used[s] || fold[s]) continue;
                    const bool share = turn == 0 && used[other] && !fold[other];
                    width[s] = std::max(kMinSideW, width[s] - (share ? (too + 1) / 2 : too));
                }
        };
        const int active = gDock.panels.sideOf(int(gState.mode));
        narrow();
        for (int s : {1 - active, active})
            if (over() > 0 && used[s] && !fold[s]) fold[s] = true, narrow();
        in.leftW = width[0], in.rightW = width[1];
        for (int s = 0; s < 2; ++s) {
            if (!fold[s] || !in.mapWs) sideOpen[s] = false;
            sideFolded[s] = fold[s];
            in.fold[s] = !fold[s] ? 0 : sideOpen[s] ? 2 : 1;
            if (fold[s]) (s ? in.rightW : in.leftW) = std::min(s ? gDock.rightW : gDock.leftW, std::max(kMinSideW, MulDiv(room - strip, 96, int(gDpi))));
        }
    }
    void closeSides() {
        if (!sideOpen[0] && !sideOpen[1]) return;
        sideOpen[0] = sideOpen[1] = false;
        relayout();
    }

    // Places the panes for the window's size and the state (computeLayout; the same rules as the Windows layout).
    void relayout() {
        const draw::Rect mapBefore = map.frame();  // (View > Map only on or off: the view keeps its middle, below)
        if (draw::Host* h = host()) gDpi = unsigned(std::lround(96.0 * double(h->scale()))), draw::setWheelMoveSlop(float(h->scale()));
        syncKitThemeTokens(int(gDpi));
        LayoutInput in;
        in.dpi = int(gDpi);
        in.clientW = width(), in.clientH = height();
        in.statusH = scale(24);
        in.barH = menuBarHeight() + topBarHeight();  // the menu bar and the top tool bar
        in.tabsH = tabStripHeight();     // the document tabs
        in.railW = shellHasRail() ? wsRailWidth() : 0;
        in.mode = gState.mode;
        // The map's panes show in the Map workspace with a map open; with no map, the Map workspace shows the start page.
        const bool mapOpen = gState.ed && gState.ed->isOpen();
        // The New page is open in the Map workspace: it shows in place of the start page or the map (as a tab does).
        const bool newShown = gNewOpen && gWorkspace == Workspace::Map;
        const bool startShown = gWorkspace == Workspace::Map && (!mapOpen || gStartOpen) && !newShown;  // (File > New over a map)
        const bool mapWs = gWorkspace == Workspace::Map && mapOpen && !newShown && !startShown;
        // A themed look has a strip along the window's lower edge, under the status bar (a low window, and Map only: none;
        // Map only ends below in another workspace, page or tab).
        const int stripH = (gMapOnly && mapWs && gState.ed.get() == mapOnlyTab) || height() < scale(560) ? 0 : stardraft::kit_sdl::skinHeight("bottomStrip");
        stripAt = stripH ? draw::Rect(0, height() - stripH, width(), height()) : draw::Rect{};
        in.clientH -= stripH;
        in.logH = logPaneHeight(in.clientH, in.barH, tabStripHeight(), in.statusH);  // (the Log's bar, or the open Log)
        in.mapWs = mapWs;
        in.timelineH = mapWs && timelineShown() ? scale(TimelineView::kH) : 0;
        // Each docked list's tools are its side bar panel's (panel_state.inc: its tools, sizes and options).
        in.toolStripOf = [](int width, Mode m) { return toolStripHeight(width, &dockedPanel(m)); };
        in.modeBarH = 0, in.modeBar = modeBarRect();  // (the modes are in the top bar)
        in.mapOpen = mapOpen;
        if (in.mapOpen) in.mapW = gState.ed->width(), in.mapH = gState.ed->height();
        in.leftW = gDock.leftW, in.rightW = gDock.rightW;
        if (mapWs) palettePanelsLoad(activeDocKey());  // (the tab's own palette panels: some are docked)
        for (int p = kPanelCopy; p < kPanelCount; ++p)  // (a duplicate that the layout does not have, after Reset panels in another map: by its mode)
            if (int s, g, at; panelCopyDocked(p) && !gDock.panels.find(p, s, g, at)) {
                gDock.panels.find(int(panelCopyMode(p)), s, g, at);
                gDock.panels.move(p, {DockTarget::Below, s, g, -1});
            }
        for (int s = 0; s < 2; ++s)
            for (int g = 0; g < int(gDock.panels.sides[s].size()); ++g) {
                const DockGroup& dg = gDock.panels.sides[s][size_t(g)];
                LayoutInput::Group group{s, g, {}, dg.selected, dg.height};
                for (int p : dg.panels)
                    if (panelDocked(p)) group.panels.push_back(p);  // (a floating or hidden panel has no tab)
                if (!group.panels.empty()) in.groups.push_back(std::move(group));
            }
        in.framed = stardraft::kit_sdl::skinHas("panelFrame");
        foldSides(in);
        MainLayout L = computeLayout(in);
        bezelAt = {};
        if (mapWs && L.view.placed && !gMapOnly) {  // (a skin's frame goes around the map, not over it)
            draw::Rect all(L.view.rc);
            all.top += scale(kFrameGap), all.bottom -= scale(kFrameGap);  // (in line with the panels' frames)
            // (a side bar that is open over the map is not beside it: the map keeps its place)
            if (in.fold[0] || draw::Rect(L.dockRects[0]).empty()) all.left += scale(kFrameGap);
            if (in.fold[1] || draw::Rect(L.dockRects[1]).empty()) all.right -= scale(kFrameGap);
            const draw::Rect in_ = stardraft::kit_sdl::skinInside("bezel", all);
            if (in_ != all) bezelAt = all, bezelGround = draw::Rect(L.view.rc), L.view.rc = RECT{in_.left, in_.top, in_.right, in_.bottom};
        }
        splitters = mapWs ? L.splitters : std::vector<LayoutSplitter>{};
        groups = mapWs ? L.groups : std::vector<GroupLayout>{};
        for (int i = 0; i < 2; ++i) docks[i] = mapWs ? draw::Rect(L.dockRects[i]) : draw::Rect{};
        mapAt = mapWs ? draw::Rect(L.view.rc) : draw::Rect{};
        // The active mode's panel has the lists and boxes of the program; the panels of the other modes that show have
        // their own (gOther). A panel that shows from now on gets its rows.
        const Mode m = gState.mode;
        const bool locs = m == Mode::Locations;
        const GroupLayout* const at = groupShowing(int(m));  // (none: its panel floats, or another tab of its group shows)
        const GroupLayout away{};
        const GroupLayout& A = at ? *at : away;
        for (int k = 0; k < kModeCount; ++k) {
            OtherPanel& o = gOther[size_t(k)];
            o.list.state = o.strip.state = &dockedPanel(Mode(k));
            const bool shown = k != int(m) && groupShowing(k);
            if (shown && !std::exchange(o.shown, shown)) rebuildOtherRows(Mode(k));
            o.shown = shown;
        }
        gPalList.state = &dockedPanel(m), gToolStripView.state = &dockedPanel(m);
        const bool owners = m == Mode::Units || m == Mode::Sprites;
        if (owners) gOwnerBox.setValue(panelFresh(dockedPanel(m)).owner);  // (its panel's player)
        // The top, down: the menus, the tabs, the tool bar (the layout gives the three one height: L.topBar and L.tabs).
        PaneSlot menuSlot = L.topBar, tabsSlot = L.tabs, barSlot = L.topBar;
        menuSlot.rc.bottom = menuSlot.rc.top + menuBarHeight();
        tabsSlot.rc.top = menuSlot.rc.bottom, tabsSlot.rc.bottom = tabsSlot.rc.top + (L.tabs.rc.bottom - L.tabs.rc.top);
        barSlot.rc.top = tabsSlot.rc.bottom, barSlot.rc.bottom = L.tabs.rc.bottom;
        apply(menus, menuSlot, !sdlNativeMenuBar());
        apply(tabs, tabsSlot, true);
        apply(topBar, barSlot, true);
        apply(rail, L.wsRail, shellHasRail());
        apply(status, L.status, true);
        {  // the Log, and in a session the chat column right of it (its height)
            PaneSlot logSlot = L.log, chatSlot = L.log;
            const bool chat = collabChatShown();
            if (chat) {
                const int cw = std::min(int(scale(380)), int(L.log.rc.right - L.log.rc.left) / 2);
                logSlot.rc.right -= cw, chatSlot.rc.left = logSlot.rc.right;
            }
            apply(gLogPane, logSlot, true);
            gLogPane.setTimeline(mapWs && commandEnabled(ID_VIEW_TIMELINE));
            apply(collabChatView(), chatSlot, chat);
        }
        apply(gTimelineView, L.timeline, in.timelineH > 0);
        apply(map, L.view, mapWs);
        apply(modes, L.modeBar, mapWs);
        const auto slotOf = [](const RECT& r) { return PaneSlot{r, true, true}; };
        for (size_t i = 0; i < gPanelTabsSdl.size(); ++i) {
            PanelTabsView& t = gPanelTabsSdl[i];
            const bool shown = i < groups.size();
            if (shown) t.panels = groups[i].panels, t.shows = groups[i].panel, t.invalidate();
            apply(t, shown ? slotOf(groups[i].tabs) : PaneSlot{}, shown);
        }
        const auto side = [this](draw::View& v, const PaneSlot& s, bool shown) {  // (not a view that a window has now)
            if (v.parent() == this) apply(v, s, shown);
        };
        // Rectangle mode's Tiles panel takes the list's place, from its search box down, where the side bar's Terrain panel
        // is in Rectangle (its own Isometric or Rectangle: panel_state.inc), its mode active or not.
        const GroupLayout* const terrain = groupShowing(int(Mode::Terrain));
        const bool tiles = terrain && panelShowsTiles(dockedPanel(Mode::Terrain));
        gTilesShown = tiles;
        PaneSlot tilesSlot;
        if (tiles) tilesSlot = slotOf(RECT{terrain->search.rc.left, terrain->search.rc.top, terrain->list.rc.right, terrain->list.rc.bottom}), tilesSlot.placed = terrain->list.placed;
        // The floating panels (sdl_palette_float.inc, sdl_palette_panels.inc, sdl_panel_windows.inc): a panel can be in a
        // window of its own; its tab is not in the side bar then (it is back when the window closes).
        {
            const int s = gDock.panels.sideOf(int(m)), pad = scale(6), w = scale(s ? gDock.rightW : gDock.leftW), x = int(L.dockRects[s].left);
            floatPaletteSync(m, mapWs, tiles && m == Mode::Terrain, at ? draw::Rect(A.body) : draw::Rect(x + pad, int(L.dockRects[s].top), x + w - pad, int(L.dockRects[s].bottom)));
        }
        palettePanelsSync();
        palettePanelsPlace();
        panelWindowsSync(mapWs);
        // (after the windows: a view that comes back from one is placed here)
        for (auto [v, p] : {std::pair<draw::View*, int>{&minimap, kPanelMinimap}, {&gInspectorSdl, kPanelInspector}, {&gLayersPanel, int(Mode::Layers)}, {&gNotesPanel, int(Mode::Notes)}, {&gElementsPanel, int(Mode::Elements)}}) {
            const GroupLayout* g = groupShowing(p);
            side(*v, !g ? PaneSlot{} : p < kModeCount ? g->list : slotOf(g->body), g != nullptr);
        }
        for (int s = 0; s < 2; ++s) {
            sideGround[s].over = in.fold[s] == 2;
            apply(sideGround[s], PaneSlot{L.dockRects[s], true, true}, mapWs && !docks[s].empty());
            sideStrip[s].panels.clear();
            for (const LayoutInput::Group& g : in.groups)
                if (g.side == s) sideStrip[s].panels.insert(sideStrip[s].panels.end(), g.panels.begin(), g.panels.end());
            apply(sideStrip[s], PaneSlot{L.strips[s], true, true}, mapWs && in.fold[s] != 0);
        }
        const bool list = at && !modePanelPlain(m) && !(tiles && m == Mode::Terrain);  // (the active mode's rows and list show)
        apply(gToolStripView, A.tool, at != nullptr);
        side(gOwnerBox, A.owner, A.owner.visible);
        side(gSectionDropSdl, A.section, A.section.visible);
        side(gTilesDockPanel, tilesSlot, tiles);
        side(gSearchSdl, A.search, list && !locs);
        gSearchSdl.setPlaceholder(paletteSearchCue(m));  // (the mode's: "Search units")
        side(gViewBtnSdl, A.view, list && !locs);
        sortTipsSdl();
        side(gSortBtnSdl, A.sort, list && !locs && m != Mode::Terrain);
        side(gPieBtnSdl, A.sort, list && m == Mode::Terrain);
        side(gLocSortBtnSdl, A.sort, list && locs);
        // Terrain with a terrain selection: the Variations strip under the list (the list keeps at least 96 px).
        PaneSlot palSlot = A.list, varSlot = A.list;
        varCanShow = list && m == Mode::Terrain;
        varW = int(A.list.rc.right - A.list.rc.left), varCap = std::max(VariationsView::titleH(), int(A.list.rc.bottom - A.list.rc.top) - scale(96));
        const int varH = varCanShow ? std::min(gVariationsView.heightFor(varW), varCap) : 0;
        if (varH > 0) palSlot.rc.bottom -= varH, varSlot.rc.top = palSlot.rc.bottom;
        varShownH = varH;
        if (varCanShow) gVariationsView.capH = varCap;
        side(gPalList, palSlot, list && !locs);
        side(gVariationsView, varSlot, varH > 0);
        side(gFilterSdl, A.search, list && locs);
        side(gLocList, A.list, list && locs);
        for (int k = 0; k < kModeCount; ++k) {
            OtherPanel& o = gOther[size_t(k)];
            const GroupLayout* g = o.shown ? groupShowing(k) : nullptr;
            const GroupLayout& G = g ? *g : away;
            const bool rows = g && !modePanelPlain(Mode(k)) && !(tiles && Mode(k) == Mode::Terrain);
            OtherSearchRow& r = o.row;
            if (G.owner.visible) r.owner.setValue(panelFresh(dockedPanel(Mode(k))).owner);  // (the panel's player, as now)
            apply(o.strip, G.tool, g != nullptr);
            apply(r.owner, G.owner, rows && G.owner.visible), apply(r.ownerCatch, G.owner, rows && G.owner.visible);
            apply(r.section, G.section, rows && G.section.visible), apply(r.sectionCatch, G.section, rows && G.section.visible);
            apply(r.box, G.search, rows), apply(r.catcher, G.search, rows);
            apply(r.view, G.view, rows && G.view.visible), apply(r.sort, G.sort, rows);
            apply(o.list, G.list, rows);
        }
        // The workspace area: the registered view of the workspace shown, else the "Not on this system yet" view.
        // (a mod's tab: the Mod page in place of the Project page, core/views_mod_page.inc)
        const auto found = gWorkspaceViews.find(!activeGameMod() ? gWorkspace : gWorkspace == Workspace::Project ? kModPage : gWorkspace == Workspace::Files ? kModFiles : gWorkspace == Workspace::Briefing ? kModCampaign : gWorkspace);
        draw::View* wsView = mapWs || found == gWorkspaceViews.end() ? nullptr : found->second;
        for (auto& [w, v] : gWorkspaceViews) apply(*v, L.workspace, v == wsView);  // (the whole workspace, as the Windows windows)
        // The start page and "Not on this system yet" take the whole workspace too: the map's side columns are not
        // shown with them (L.view keeps their room, so a narrow window cut the start page's cards off).
        apply(gStartView, L.workspace, startShown);
        apply(gNewView, L.workspace, newShown);  // (the whole workspace: a large preview, room for the settings)
        apply(notHere, L.workspace, !mapWs && !wsView && !startShown && !newShown);
        apply(gLoadingView, L.workspace, gLoading.on);
        floatingCardsPlace(mapWs && L.view.placed ? draw::Rect(L.view.rc) : draw::Rect{});  // (the floating cards stay over the map)
        // View > Map only: the map in the whole window, every other pane hidden (the menus too; Esc or F11 ends it). Not
        // in another workspace or page: it ends there.
        // Another tab (or another workspace or page) ends it: the other tab's camera is the normal view's.
        const bool sameTab = gState.ed.get() == mapOnlyTab;
        mapOnlyTab = gState.ed.get();
        if (gMapOnly && (!mapWs || !sameTab)) gMapOnly = false, shellMenusChanged();
        // (the timeline shows there from its first earlier state on: the map keeps its height at the end of a playback)
        mapOnlyTimeline = gMapOnly && in.timelineH > 0 && (mapOnlyTimeline || timelinePast());
        if (gMapOnly) {
            const int mapH = height() - (mapOnlyTimeline ? in.timelineH : 0);
            for (View* c : children())  // (the floating cards stay: over the whole map)
                if (c != &map && c->visible() && !isFloatingCard(c) && !(c == &gTimelineView && mapOnlyTimeline)) c->setVisible(false);
            map.setFrame({0, 0, width(), mapH});
            if (mapOnlyTimeline) gTimelineView.setFrame({0, mapH, width(), height()});
            mapAt = map.frame();
            splitters.clear(), groups.clear();
            sideOpen[0] = sideOpen[1] = false;
            for (draw::Rect& d : docks) d = {};
            floatingCardsPlace(map.frame());
        }
        if (gMapOnly != mapOnlyBefore && sameTab && gState.zoom > 0) {  // (the map's middle stays where it was in the view)
            const draw::Rect now = map.frame();
            gState.camX += (mapBefore.width() - now.width()) / 2.0f / gState.zoom;
            gState.camY += (mapBefore.height() - now.height()) / 2.0f / gState.zoom;
        }
        mapOnlyBefore = gMapOnly;
        // A hidden pane keeps no keyboard: when a switch hid the focused one (a search box, the palette's list), the
        // window's root takes the focus, so the keys reach the menus and shortcuts, not a box nobody sees.
        for (View* c : children())
            if (!c->shown() && hasFocusIn(*c)) {
                focus();
                break;
            }
        invalidate();
    }
    // The focused view of the tree types letters (a text field).
    static bool typingFocusIn(const View& v) {
        if (v.hasFocus()) return v.typesText();
        for (const View* c : v.children())
            if (typingFocusIn(*c)) return true;
        return false;
    }
    static bool hasFocusIn(const View& v) {
        if (v.hasFocus()) return true;
        for (const View* c : v.children())
            if (hasFocusIn(*c)) return true;
        return false;
    }

    // Shown only when the pane is placed (the layout placed it) and the mode wants it.
    static void apply(draw::View& v, const PaneSlot& s, bool shown) {
        if (s.placed) v.setFrame(draw::Rect(s.rc));
        v.setVisible(s.placed && shown);
    }
};

void sdlSidesClose() {
    if (gRoot && (gRoot->sideOpen[0] || gRoot->sideOpen[1])) shellPost([] { if (gRoot) gRoot->closeSides(); });
}
void SideGround::paint(draw::Canvas& c) {
    if (!c.skin("ground", {0, 0, width(), height()})) c.fill({0, 0, width(), height()}, ground());
    const draw::Point o = origin();
    const int m = scale(stardraft::kit_sdl::skinHas("panelFrame") ? kFrameReach : 4);
    for (const GroupLayout& g : gRoot->groups)
        if (g.side == side)
            c.roundBox({int(g.frame.left) - o.x - m, int(g.frame.top) - o.y - m, int(g.frame.right) - o.x + m, int(g.frame.bottom) - o.y + m}, kBg, kBorder, float(scale(stardraft::kit::kRadius)));
    if (over) c.fill({side ? 0 : width() - 1, 0, side ? 1 : width(), height()}, kBorder);
}
bool SideGround::mouse(const draw::MouseEvent& e) {
    if (!over) return false;  // (the main window: the edges, the menus)
    draw::MouseEvent r = e;
    const draw::Point o = origin();
    r.pt = {e.pt.x + o.x, e.pt.y + o.y};
    gRoot->mouse(r);
    return true;
}
draw::Cursor SideGround::cursor(draw::Point p) {
    const draw::Point o = origin();
    return gRoot->cursor({p.x + o.x, p.y + o.y});
}
void SideStrip::paint(draw::Canvas& c) {
    if (!c.skin("ground", {0, 0, width(), height()})) c.fill({0, 0, width(), height()}, SideGround::ground());
    for (size_t i = 0; i < panels.size(); ++i) {
        const int y = int(i) * cell(), in = scale(3);
        const draw::Rect r{in, y + in, width() - in, y + cell() - in};
        const bool on = gRoot->sideOpen[side] && gRoot->groupShowing(panels[i]);
        if (on || hot == int(i)) c.roundBox(r, on ? kSel : kRowHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
        c.icon(r, int(panelIcon(panels[i])), on ? kAccent : hot == int(i) ? kText : kDim, scale(16));
    }
    c.fill({side ? 0 : width() - 1, 0, side ? 1 : width(), height()}, kBorder);
}
bool SideStrip::mouse(const draw::MouseEvent& e) {
    const int i = e.kind == draw::MouseKind::Leave ? -1 : at(e.pt);
    if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
        if (i != hot) hot = i, invalidate();
        return true;
    }
    if (e.kind == draw::MouseKind::Up && e.button == 1) {
        const draw::Point o = origin();
        if (!panels.empty()) shellPanelMenu(panels[size_t(std::max(0, i))], o.x + e.pt.x, o.y + e.pt.y);
        return true;
    }
    if (e.kind != draw::MouseKind::Down || e.button != 0) return true;
    const int p = i < 0 ? -1 : panels[size_t(i)];
    const bool shows = p >= 0 && gRoot->sideOpen[side] && gRoot->groupShowing(p);
    gRoot->sideOpen[side] = p >= 0 && !shows;
    if (p >= 0 && !shows) panelSelect(p);
    else gRoot->relayout();
    return true;
}

// The Tiles panel shows in the palette's place while Rectangle mode is on (the core calls this when the tool or the mode
// changes): the panes are placed again when that changes.
// The side bar's panel at a point of the main window (its list, its strip, its boxes, its Tiles list), or none: a press
// there makes it the active panel (sdl_palette_panels.inc: palettePanelsPress).
PanelState* sidePanelAt(draw::Point pt) {
    if (!gRoot || !docOpen()) return nullptr;
    auto in = [&](const draw::View& v) { return v.parent() == gRoot && v.shown() && v.frame().contains(pt); };
    if (in(gToolStripView) || in(gPalList)) return gToolStripView.state;
    for (OtherPanel& o : gOther)
        if (in(o.strip) || in(o.list)) return o.strip.state;
    if (in(gTilesDockPanel)) return &dockedPanel(Mode::Terrain);
    for (draw::View* v : std::initializer_list<draw::View*>{&gSearchSdl, &gViewBtnSdl, &gSortBtnSdl, &gPieBtnSdl, &gSectionDropSdl, &gOwnerBox})
        if (in(*v)) return &dockedPanel(gState.mode);
    if (in(gLocList) || in(gFilterSdl) || in(gLocSortBtnSdl)) return &dockedPanel(Mode::Locations);
    return nullptr;
}
void floatPalettesTiles();  // (sdl_palette_panels.inc: the windows' Tiles lists)
void tilesSync() {
    if (gRoot) gRoot->relayout();  // (a panel's Isometric or Rectangle: its list or its Tiles list)
    if (gTilesShown) tilesFresh(), gTilesDockGrid.invalidate();
    floatPalettesTiles();
}

// The modes' control in its place again (the top bar found another room for it: core/views_topbar.inc).
void topBarModesPlace() {
    if (!topBarModesShown()) return;
    const RECT r = gRoot->modeBarRect();
    gRoot->modes.setFrame({int(r.left), int(r.top), int(r.right), int(r.bottom)});
}
// The modes' control shows in the top tool bar (Build goes after it then: core/views_topbar.inc).
bool topBarModesShown() { return gRoot && gRoot->modes.shown(); }
// Tab between the top bar's parts and the modes in it (core/views_topbar.inc, core/views_modebar.inc).
bool modeBarTabIn(bool back) {
    if (!topBarModesShown()) return false;
    gRoot->modes.enter(back);
    return true;
}
void topBarBesideModes(bool back) {
    if (!gRoot) return;
    if (!gRoot->topBar.focusBesideModes(back)) gRoot->tabFrom(gRoot->topBar, back);
}

void invalidateMapView() {
    if (gRoot) gRoot->map.invalidate();
}

// --pie in a snapshot: Terrain mode, the pie open with the mouse at two thirds of the radius to the right of its middle
// (as the Windows test's pie:); the output says how many slices and which one is hot. sdlPieShotRelease lets go of Space
// after the picture and says whether the brush paints with that terrain.
void sdlPieShot() {
    if (!gRoot) return;
    setWorkspace(Workspace::Map);
    setMode(Mode::Terrain);
    gRoot->relayout();
    gRoot->pieOpen();
    PieView& p = gRoot->pie;
    if (!p.shown()) return void(std::printf("pie: not open (no terrain to paint)\n"));
    p.track({p.middle().x + p.ringRadius() * 2 / 3, p.middle().y});
    std::printf("pie: slices %d, pointed at %d\n", int(p.items.size()), p.hot);
    std::string names;
    for (const uint16_t t : p.items) names += (names.empty() ? "" : "; ") + narrow(p.terrainName(t));
    std::printf("pie: terrains %s\n", names.c_str());
}
// View > Quick access > Pie palette: the ring that Space held opens (Terrain mode's, from a mode with no pie), open until a click (the slice in the
// mouse's direction, anywhere: its terrain; in the middle: no change), another button or Esc.
static void sdlPieOpenIn(bool terrain) {
    if (!gRoot || !gState.ed || !gState.ed->isOpen()) return;
    setWorkspace(Workspace::Map);
    if (gState.mode != Mode::Terrain && (terrain || (gState.mode != Mode::Units && gState.mode != Mode::Doodads && gState.mode != Mode::Sprites))) setMode(Mode::Terrain);
    gRoot->relayout();
    gRoot->pieOpen();
    if (!gRoot->pieShown() && gState.mode == Mode::Terrain && !MainView::pieOfStamps()) setMessage(tr(L"The pie palette has no terrains for this tileset"));
}
void sdlPieFromMenu() { sdlPieOpenIn(false); }
void sdlTerrainPie() { sdlPieOpenIn(true); }  // (the Terrain palette's pie button: Terrain mode's ring from each mode)
// The loading view's frame: the window laid out (the view shows while gLoading.on) and painted now, once the work has
// taken 150 ms (a quick open paints no frame: each waits for the screen).
void shellLoadingFrame() {
    if (!gRoot || !gHost || std::chrono::steady_clock::now() - gLoading.started < std::chrono::milliseconds(150)) return;
    gRoot->relayout();
    gLoadingView.invalidate();
    gHost->paintNow();
}
void shellLoadingDone() {
    if (!gRoot) return;
    gRoot->relayout();
    gRoot->invalidate();
}
bool sdlPieShown() { return gRoot && gRoot->pieShown(); }
void sdlVariationsSync() {
    if (gRoot) gRoot->variationsSync();
}
bool sdlPieClickAway() {
    if (!gRoot || !gRoot->pieShown()) return false;
    gRoot->pieClose();
    return true;
}
void sdlPieShotRelease() {
    if (!gRoot || !gRoot->pie.shown()) return;
    const int hot = gRoot->pie.hot;
    const int want = hot >= 0 && hot < int(gRoot->pie.items.size()) ? gRoot->pie.items[size_t(hot)] : 0;
    gRoot->pieRelease();
    std::printf("pie: painting it %s\n", hot >= 0 && gState.palette == want && currentTool(gState) == TBrush ? "yes" : "NO");
}

// --midpan (after the picture): Options > Middle mouse click and hold, both values, as the Win32 self-test's midpan:.
// The middle button goes down at (400, 300) of the map view and the mouse moves 100 px to the right.
void sdlMidPanCheck() {
    if (!gRoot || !gState.ed || !gState.ed->isOpen()) return void(std::printf("midpan: no map open\n"));
    MapView& map = gRoot->map;
    auto mouse = [&](draw::MouseKind kind, int x, int button = 2) {
        draw::MouseEvent e;
        e.kind = kind, e.pt = {x, 300}, e.button = button;
        map.mouse(e);
    };
    auto center = [&] {
        gState.zoom = 1;
        gState.camX = gState.ed->width() * 16.0f - map.width() / 2.0f, gState.camY = gState.ed->height() * 16.0f - map.height() / 2.0f;
    };
    // Pan map: the map moves to the right while the button is held, and goes on when the mouse stands still.
    MapView::middleDragTest = 0;
    center();
    const float x0 = gState.camX, y0 = gState.camY;
    mouse(draw::MouseKind::Down, 400), mouse(draw::MouseKind::Move, 500);
    const bool noJump = gState.camX == x0;
    map.panStep(0.05f);
    const float x1 = gState.camX;
    map.panStep(0.05f);
    const bool goesOn = gState.camX > x1 && x1 > x0 && std::abs(gState.camY - y0) < 0.01f;
    mouse(draw::MouseKind::Down, 500, 1), mouse(draw::MouseKind::Up, 500, 1);  // a right click during it: no menu, the press goes on
    const bool rightKeeps = map.panning && gState.drag == Drag::AutoPan;
    // The pan begins at once and smoothly (GitHub #154): a move out of the dead zone asks for a frame (the frames step
    // the pan), and the first step after the map stood still is one frame's time at most (552 px/s: 9.2 px).
    mouse(draw::MouseKind::Up, 500);
    center();
    const float s0 = gState.camX;
    mouse(draw::MouseKind::Down, 400), mouse(draw::MouseKind::Move, 404);
    map.panStep(0.05f);  // (in the dead zone: the map stands still)
    const bool deadStill = gState.camX == s0;
    const int asked = map.panFrames;
    mouse(draw::MouseKind::Move, 500);
    const bool frameAsked = map.panFrames > asked;
    map.panStep(0.1f);
    const float firstStep = gState.camX - s0;
    std::printf("midpan: Pan map: a move out of the dead zone asks for a frame %s, the map stands still in it %s, the first step is one frame's "
                "time %s (%.1f px)\n",
                frameAsked ? "yes" : "(WRONG)", deadStill ? "yes" : "(WRONG)", firstStep > 0 && firstStep < 9.5f ? "yes" : "(WRONG)",
                double(firstStep));
    mouse(draw::MouseKind::Down, 500, 0), mouse(draw::MouseKind::Up, 500, 0);  // a left click during it: no drag starts
    const bool leftKeeps = map.panning && gState.drag == Drag::AutoPan;
    mouse(draw::MouseKind::Up, 500);
    const float x2 = gState.camX;
    map.panStep(0.05f);
    std::printf("midpan: Pan map: the map moves toward the mouse while the button is held %s (%.1f -> %.1f -> %.1f), not when the mouse moves %s, "
                "a right click does not end it %s, a left click starts no drag %s, it stops on release %s\n",
                goesOn ? "yes" : "(WRONG)", double(x0), double(x1), double(x2), noJump ? "yes" : "(WRONG)", rightKeeps ? "yes" : "(WRONG)",
                leftKeeps ? "yes" : "(WRONG)",
                gState.camX == x2 && gState.drag == Drag::None ? "yes" : "(WRONG)");
    // Drag map: the map follows the mouse, and stays when the mouse stays.
    MapView::middleDragTest = 1;
    center();
    const float d0 = gState.camX;
    mouse(draw::MouseKind::Down, 400), mouse(draw::MouseKind::Move, 500);
    const float moved = d0 - gState.camX;
    map.panStep(0.05f);
    const bool still = std::abs(d0 - moved - gState.camX) < 0.01f;
    mouse(draw::MouseKind::Up, 500);
    std::printf("midpan: Drag map: the map follows the mouse %s (%.1f -> %.1f), and stays when the mouse stays %s, the drag ends on release %s\n",
                std::abs(moved - 100.0f) < 0.01f ? "yes" : "(WRONG)", double(d0), double(d0 - moved), still ? "yes" : "(WRONG)",
                gState.drag == Drag::None && !map.panning ? "yes" : "(WRONG)");
    // A pan during a left drag (the mode's tool: paint, move units): the left drag goes on after the middle release,
    // and ends on the left release. A left release during the pan ends the drag with the pan.
    MapView::middleDragTest = 0;
    center();
    mouse(draw::MouseKind::Down, 400, 0);
    const Drag left = gState.drag;
    mouse(draw::MouseKind::Down, 420), mouse(draw::MouseKind::Up, 420);
    const bool leftGoesOn = left != Drag::None && gState.drag == left && !map.panning;
    mouse(draw::MouseKind::Up, 420, 0);
    const bool leftEnds = gState.drag == Drag::None;
    mouse(draw::MouseKind::Down, 400, 0), mouse(draw::MouseKind::Down, 420), mouse(draw::MouseKind::Up, 420, 0);
    mouse(draw::MouseKind::Up, 420);
    const bool endsWithPan = gState.drag == Drag::None && !map.panning;
    std::printf("midpan: a pan during a left drag: the left drag goes on after the middle release %s, it ends on the left release %s, "
                "a left release during the pan ends it with the pan %s\n",
                leftGoesOn ? "yes" : "(WRONG)", leftEnds ? "yes" : "(WRONG)", endsWithPan ? "yes" : "(WRONG)");
    MapView::middleDragTest = -1;
}

// --edgedrag (after the picture): a drag of a location and of a box at the view's edge scrolls the map (VIEW-132).
void sdlEdgeDragCheck() {
    if (!gRoot || !gState.ed || !gState.ed->isOpen()) return void(std::printf("edgedrag: no map open\n"));
    MapView& map = gRoot->map;
    Editor& ed = *gState.ed;
    const int W = map.width(), H = map.height(), midY = H / 2;
    auto mouse = [&](draw::MouseKind kind, int x, int y) {
        draw::MouseEvent e;
        e.kind = kind, e.pt = {x, y}, e.button = 0;
        map.mouse(e);
    };
    auto ok = [](bool b) { return b ? "yes" : "(WRONG)"; };
    setMode(Mode::Locations);
    gState.snapLocations = false, gState.dragObjects = true;
    gState.zoom = std::max(1.0f, 2.5f * std::max(W / (ed.width() * 32.0f), H / (ed.height() * 32.0f)));  // (the map is larger than the view)
    const float mapW = ed.width() * 32.0f, most = mapW - W / gState.zoom;
    gState.camX = 0, gState.camY = 0;
    // A new location, by a drag that stays away from the edges: the map stands still.
    mouse(draw::MouseKind::Down, W / 2, midY), mouse(draw::MouseKind::Move, W / 2 + 90, midY + 70);
    map.panStep(0.05f);
    const bool still = gState.camX == 0 && gState.camY == 0;
    mouse(draw::MouseKind::Up, W / 2 + 90, midY + 70);
    const int loc = ed.selectedLocation();
    if (loc < 0) return void(std::printf("edgedrag: no location was made (WRONG)\n"));
    const int left0 = int(ed.locations()[size_t(loc)].left), wide = int(ed.locations()[size_t(loc)].right) - left0;
    // The location moves to the right edge: the map scrolls while the mouse stands still there, to the map's edge.
    mouse(draw::MouseKind::Down, W / 2 + 45, midY + 35), mouse(draw::MouseKind::Move, W / 2 + 80, midY + 35);
    map.panStep(0.05f);
    const float before = gState.camX;
    mouse(draw::MouseKind::Move, W - 5, midY + 35);
    map.panStep(0.05f);
    const float one = gState.camX;
    map.panStep(0.05f);
    const bool goesOn = before == 0 && one > 0 && gState.camX > one;
    for (int k = 0; k < 2000; ++k) map.panStep(0.05f);
    const bool stops = std::abs(gState.camX - most) < 0.5f && gState.camY == 0;
    mouse(draw::MouseKind::Move, W / 2 + 45, midY + 35), mouse(draw::MouseKind::Up, W / 2 + 45, midY + 35);  // (back to where the press was in the view)
    const float camEnd = gState.camX;
    map.panStep(0.05f);
    const auto& l = ed.locations()[size_t(loc)];
    const bool follows = int(l.right) - int(l.left) == wide && std::abs(float(l.left) - (left0 + most)) < 3;
    std::printf("edgedrag: away from the edges the map stands still %s, a location held at the edge scrolls the map %s, to the map's edge %s, the "
                "location is at the mouse %s, the release ends it %s\n",
                ok(still), ok(goesOn), ok(stops), ok(follows), ok(gState.camX == camEnd && gState.drag == Drag::None));
    ed.undo();
    const bool undone = int(ed.locations()[size_t(loc)].left) == left0;
    // A press at the edge: the map stands still until the mouse was away from the edge. Then a box drag past the view scrolls.
    setMode(Mode::Units);
    gState.camX = most / 2, gState.camY = 0;
    const float at = gState.camX;
    mouse(draw::MouseKind::Down, 6, midY), mouse(draw::MouseKind::Move, 12, midY + 30);
    map.panStep(0.05f);
    const bool pressStill = gState.camX == at && gState.drag != Drag::None;
    mouse(draw::MouseKind::Move, W / 2, midY);
    map.panStep(0.05f);
    mouse(draw::MouseKind::Move, -40, midY);
    map.panStep(0.05f);
    const bool back = gState.camX < at;
    mouse(draw::MouseKind::Up, -40, midY);
    std::printf("edgedrag: one undo step takes the move back %s, a press at the edge does not scroll %s, a selection box past the edge scrolls %s\n",
                ok(undone), ok(pressStill), ok(back));
}

// --check pasteobjects: Copy and Paste in the Sprites and Doodads modes keep what was copied (OBJ-58): every sprite, every
// unit's sprite and every door and trap of the tileset, enabled and disabled, is the same one after a paste with the mouse.
void sdlPasteObjectsCheck() {
    if (!gRoot || !gState.ed || !gState.ed->isOpen()) return void(std::printf("pasteobjects: no map open (WRONG)\n"));
    MapView& map = gRoot->map;
    Editor& ed = *gState.ed;
    const int cx = map.width() / 2, cy = map.height() / 2;
    const int mx = ed.width() * 16 + 16, my = ed.height() * 16 + 16;
    auto say = [](const std::string& what, bool b) { std::printf("pasteobjects: %s %s\n", what.c_str(), b ? "yes" : "(WRONG)"); };
    auto paste = [&](int x, int y) {  // (Ctrl+C, Ctrl+V and a click at the map point)
        command(ID_EDIT_COPY), command(ID_EDIT_PASTE);
        gState.zoom = 1, gState.camX = float(x - cx), gState.camY = float(y - cy);
        for (const draw::MouseKind kind : {draw::MouseKind::Move, draw::MouseKind::Down, draw::MouseKind::Up}) {
            draw::MouseEvent e;
            e.kind = kind, e.pt = {cx, cy}, e.button = 0;
            map.mouse(e);
        }
    };
    ed.setSymmetry(Symmetry::None);
    gState.snapSprites = false, gState.doodadCheck = false, gState.doodadNearest = false, gState.doodadsToTerrain = false;
    ed.setDoodadsToTerrain(false);

    setMode(Mode::Sprites), gState.palette = -1;
    std::vector<Editor::ItemAt> items;
    const int units = int(ed.unitTypes().size());
    for (const uint16_t state : {uint16_t(0), SpriteFlag::Disabled}) {
        for (int id = 0; id < units; ++id) items.push_back({uint16_t(id), mx, my, uint8_t(id % 12), state});
        for (int id = 0; id < 517; ++id) items.push_back({uint16_t(id), mx, my, uint8_t(id % 12), uint16_t(SpriteFlag::DrawAsSprite | state)});
    }
    for (size_t i = 0; i < items.size(); ++i) items[i].x += int(i % 40) * 4 - 78, items[i].y += int(i / 40) * 4;
    const size_t first = ed.sprites().size();
    ed.placeSprites(items);
    gState.selSprites.clear();
    for (size_t i = 0; i < items.size(); ++i) gState.selSprites.push_back(int(first + i));
    paste(mx + 64, my - 96);
    const auto& sprites = ed.sprites();
    say("every sprite was pasted", sprites.size() == first + 2 * items.size());
    int wrong = 0;
    for (size_t i = 0; i < items.size() && first + items.size() + i < sprites.size(); ++i) {
        const MapSprite &a = sprites[first + i], &b = sprites[first + items.size() + i], &a0 = sprites[first], &b0 = sprites[first + items.size()];
        if (a.id == b.id && a.flags == b.flags && a.owner == b.owner && a.x - a0.x == b.x - b0.x && a.y - a0.y == b.y - b0.y) continue;
        if (!wrong++) std::printf("pasteobjects: sprite %d with flags %X is sprite %d with flags %X\n", a.id, a.flags, b.id, b.flags);
    }
    say("each pasted sprite is the copied one (" + std::to_string(items.size()) + ")", !wrong);

    setMode(Mode::Doodads), gState.palette = -1;
    int doors = 0;
    for (const DoodadType& t : ed.doodadTypes().all()) {
        if (!t.overlayUnit) continue;
        for (const bool off : {false, true}) {
            const size_t steps = ed.undoSteps();
            if (!ed.placeDoodad(t.id, mx, my, false)) continue;
            const int at = int(ed.doodads().size()) - 1;
            if (off) ed.setDoodadsDisabled({at}, true);
            gState.selDoodads = {at};
            paste(mx + 320, my);
            const bool same = int(ed.doodads().size()) == at + 2 && ed.doodads().back().id == t.id && ed.doodadDisabled(at) == off &&
                              ed.doodadDisabled(at + 1) == off && bool(ed.doodads().back().disabled) == off;
            if (!same) say("doodad " + std::to_string(t.id) + (off ? " disabled" : "") + " is the copied one", false);
            // (a copy of the terrain with its doodads, and a resize of the map, place it again)
            if (ed.canPaintTerrain() && ed.copyTerrain({mx - 320, my - 320, mx + 320, my + 320}, false, true) && ed.pasteTerrain(mx - 320, my - 320)) {
                int found = 0, as = 0;
                for (size_t i = 0; i < ed.doodads().size(); ++i)
                    if (const Doodad& d = ed.doodads()[i]; d.id == t.id && std::abs(int(d.x) - mx) < 160) ++found, as += ed.doodadDisabled(int(i)) == off;
                if (!found || as != found) say("doodad " + std::to_string(t.id) + (off ? " disabled" : "") + " stays so in a terrain copy", false);
            }
            std::string err;
            const size_t had = ed.doodads().size();
            if (!ed.resizeMap(uint16_t(ed.width() + 32), ed.height(), ed.era(), 0, 0, uint16_t(ed.terrainAt(mx, my)), err)) say("the map is resized (" + err + ")", false);
            for (size_t i = 0; i < ed.doodads().size(); ++i)
                if (ed.doodads()[i].id == t.id && ed.doodadDisabled(int(i)) != off) say("doodad " + std::to_string(t.id) + " stays so when the map is resized", false);
            if (ed.doodads().size() != had) say("the resized map has its doodads", false);
            ++doors;
            while (ed.undoSteps() > steps) ed.undo();
        }
    }
    std::printf("pasteobjects: done, %d doors and traps\n", doors);
}

// --check dragkeys: Shift and Ctrl pressed while units, sprites, doodads and locations of the map are dragged (OBJ-123): the
// drag, the drop, the mark at the mouse and the key hints follow them; the press itself keeps its meaning.
void sdlDragKeysCheck() {
    if (!gRoot || !gState.ed || !gState.ed->isOpen()) return void(std::printf("dragkeys: no map open\n"));
    MapView& map = gRoot->map;
    Editor& ed = *gState.ed;
    const int cx = map.width() / 2, cy = map.height() / 2;
    const SDL_Keymod before = SDL_GetModState();
    auto say = [](const char* what, bool b) { std::printf("dragkeys: %s %s\n", what, b ? "yes" : "(WRONG)"); };
    auto keys = [](bool shift, bool ctrl) { SDL_SetModState(SDL_Keymod((shift ? SDL_KMOD_LSHIFT : 0) | (ctrl ? SDL_KMOD_LCTRL : 0))); };
    auto mouse = [&](draw::MouseKind kind, int x, int y) {
        draw::MouseEvent e;
        e.kind = kind, e.pt = {x, y}, e.button = 0;
        e.mods = (shellShiftDown() ? unsigned(draw::kShift) : 0u) | (shellCtrlDown() ? unsigned(draw::kCtrl) : 0u);
        map.mouse(e);
    };
    // The view at 100% with the map point (x, y) in its middle; a drag from there by (dx, dy), with the keys pressed on the way.
    auto start = [&](int x, int y, int dx, int dy) {
        keys(false, false);
        gState.zoom = 1, gState.camX = float(x - cx), gState.camY = float(y - cy);
        mouse(draw::MouseKind::Down, cx, cy), mouse(draw::MouseKind::Move, cx + dx, cy + dy);
    };
    auto drop = [&](int dx, int dy) { mouse(draw::MouseKind::Up, cx + dx, cy + dy), keys(false, false); };
    auto mark = [&](bool shift, bool ctrl) { return keys(shift, ctrl), mapModMark(gState, gState.mouseX, gState.mouseY, gHost->modifiers()); };
    auto hints = [&](const std::vector<std::pair<std::wstring, std::wstring>>& want) {  // (the hints are these: the key, what it does)
        const std::vector<KeyHint> now = mapKeyHints(gState);
        return std::equal(now.begin(), now.end(), want.begin(), want.end(), [](const KeyHint& h, const auto& w) { return h.keys == w.first && h.what == w.second; });
    };
    const int mx = ed.width() * 16 + 16, my = ed.height() * 16 + 16;  // (the map's middle, in a tile's middle)
    gState.dragObjects = true, gState.dragSnapBack = true, gState.correction = false, gState.allowIllegalUnits = false, gState.allowStacking = false;
    ed.setAllowIllegalUnits(false), ed.setAllowStacking(false);

    // Units: two Marines apart; one is dragged onto the other one.
    setMode(Mode::Units), gState.palette = -1;
    gState.snapUnits = false;
    const PlaceResult a = ed.placeUnit(0, 0, mx, my), b = ed.placeUnit(0, 0, mx + 64, my + 32);
    if (!a.placed || !b.placed) return void(std::printf("dragkeys: no place for two units (WRONG)\n"));
    const size_t ia = ed.units().size() - 2;
    const int ux = a.unit.x, uy = a.unit.y, tox = int(b.unit.x) - ux, toy = int(b.unit.y) - uy;
    auto at = [&](int x, int y) { return int(ed.units()[ia].x) == x && int(ed.units()[ia].y) == y; };
    ed.clearSelection();
    start(ux, uy, tox, toy), drop(tox, toy);
    say("units: with no key a unit does not go onto another one", !at(ux + tox, uy + toy));
    if (!at(ux, uy)) ed.undo();
    start(ux, uy, tox, toy);
    say("units: the hints of a drag are its keys", hints({{L"Shift", L"Place anywhere"}, {L"Ctrl", L"Snap to grid"}}));
    say("units: the marks of Shift, Ctrl and no key", mark(true, false) == UiIcon::Unlock && mark(false, true) == UiIcon::Grid && mark(false, false) == kNoModMark);
    keys(true, false), drop(tox, toy);
    say("units: Shift pressed in the drag puts it there", at(ux + tox, uy + toy));
    ed.undo();
    say("units: one undo step takes it back", at(ux, uy) && !ed.allowIllegalUnits());
    start(ux, uy, tox, toy), keys(true, false), mouse(draw::MouseKind::Move, cx + tox, cy + toy), drop(0, 0);  // (back to its place)
    start(ux, uy, tox, toy), keys(true, false), mouse(draw::MouseKind::Move, cx + tox, cy + toy), keys(false, false), drop(tox, toy);
    say("units: Shift let go before the drop does not count", !at(ux + tox, uy + toy));
    if (!at(ux, uy)) ed.undo();
    gState.snapUnits = true;
    const int gw = gDock.gridW, gh = gDock.gridH;
    auto offGrid = [&](int x, int y) { return snapGridX(float(x), true) != float(x) || snapGridY(float(y), true) != float(y); };
    const int fx = -37, fy = offGrid(ux - 37, uy - 21) ? -21 : -22;
    start(ux, uy, fx, fy), keys(true, true), drop(fx, fy);
    say("units: Ctrl and Shift do not snap, with the snap on", at(ux + fx, uy + fy));
    ed.undo();
    start(ux, uy, fx, fy), keys(true, false), drop(fx, fy);
    say("units: Shift alone snaps, with the snap on", !offGrid(ed.units()[ia].x, ed.units()[ia].y) && !at(ux, uy));
    ed.undo();
    gState.snapUnits = false;
    // A press with a key held changes the selection, as before.
    ed.clearSelection(), ed.select(int(ia), false);
    keys(false, true), mouse(draw::MouseKind::Down, cx, cy), mouse(draw::MouseKind::Move, cx + 40, cy), drop(40, 0);
    say("units: a press with Ctrl takes the unit out of the selection and does not move it", !ed.isSelected(int(ia)) && at(ux, uy));

    // A sprite, with the snap on.
    setMode(Mode::Sprites), gState.palette = -1;
    gState.snapSprites = true;
    const size_t is = ed.sprites().size();
    if (ed.placeSprite(0, mx, my, 0, 0)) {  // (a Marine's sprite)
        start(mx, my, 37, 21);
        say("sprites: the hint and the mark", hints({{L"Ctrl", L"Do not snap"}}) && mark(false, true) == UiIcon::Grid && mark(true, false) == kNoModMark);
        keys(false, true), drop(37, 21);
        say("sprites: Ctrl does not snap", int(ed.sprites()[is].x) == mx + 37 && int(ed.sprites()[is].y) == my + 21);
        ed.undo();
        start(mx, my, 37, 21), drop(37, 21);
        say("sprites: with no key it snaps", !offGrid(ed.sprites()[is].x, ed.sprites()[is].y));
    } else say("sprites: a sprite was placed", false);

    // A location, with the snap on.
    setMode(Mode::Locations);
    gState.snapLocations = true, gState.pastingItems = false;
    const int lx = int(snapGridX(float(mx), true)), ly = int(snapGridY(float(my), true));
    const int loc = ed.createLocation({lx, ly, lx + 2 * gw + 64, ly + 2 * gh + 64}, false);
    if (loc >= 0) {
        ed.selectLocation(loc);
        auto left = [&] { return ed.locationRect(loc).left - lx; };
        start(lx + 20, ly + 20, 37, 21);
        say("locations: the hint and the mark", hints({{L"Ctrl", L"Do not snap"}}) && mark(false, true) == UiIcon::Grid && mark(true, false) == kNoModMark);
        keys(false, true), drop(37, 21);
        say("locations: Ctrl does not snap", left() == 37 && ed.locationRect(loc).top - ly == 21);
        ed.undo();
        ed.selectLocation(loc);
        start(lx + 20, ly + 20, 37, 21), drop(37, 21);
        say("locations: with no key it snaps", !offGrid(ed.locationRect(loc).left, ed.locationRect(loc).top));
        ed.undo();
        gState.snapLocations = false, ed.selectLocation(loc);
        start(lx + 20, ly + 20, 37, 21), keys(false, true), drop(37, 21);
        say("locations: Ctrl snaps, with the snap off", left() != 37 && !offGrid(ed.locationRect(loc).left, ed.locationRect(loc).top));
    } else say("locations: a location was made", false);

    // A doodad on terrain that it does not fit.
    setMode(Mode::Doodads), gState.palette = -1;
    gState.doodadCheck = true, gState.doodadNearest = false, gState.doodadsToTerrain = false;
    ed.setDoodadsToTerrain(false);
    for (const DoodadType& t : ed.doodadTypes().all()) {
        if (t.width < 2 || t.height < 2 || !ed.doodadPutsTile(t, 0, 1)) continue;
        int tx, ty;
        ed.doodadOrigin(t, mx + 96, my, tx, ty);
        const std::vector<uint8_t> there = ed.doodadCellsFit(t, tx, ty, true);
        if (std::find(there.begin(), there.end(), uint8_t(0)) == there.end() || !ed.placeDoodad(t.id, mx, my, false)) continue;
        const size_t n = ed.doodads().size();
        const Doodad d = ed.doodads().back();
        const int px = (doodadTileOrigin(d, t.width, t.height).first) * 32 + 16, py = (doodadTileOrigin(d, t.width, t.height).second + 1) * 32 + 16;
        gState.selDoodads.clear();
        auto x = [&] { return ed.doodads().size() == n ? int(ed.doodads().back().x) - int(d.x) : -1; };
        start(px, py, 96, 0);
        if (gState.drag != Drag::MoveDoodad) {  // (another doodad was there)
            drop(0, 0), ed.undo();
            continue;
        }
        say("doodads: the hints", hints({{L"Shift", L"Place anywhere"}, {L"Ctrl", L"Convert to terrain"}}));
        say("doodads: the marks", mark(true, false) == UiIcon::Unlock && mark(false, true) == UiIcon::Terrain);
        keys(false, false), drop(96, 0);
        say("doodads: with no key it stays", x() == 0);
        start(px, py, 96, 0), keys(true, false), drop(96, 0);
        say("doodads: Shift puts it anywhere", x() == 96);
        ed.undo();
        gState.selDoodads.clear();
        const std::vector<uint16_t> tiles = ed.terrain().tiles;
        const size_t steps = ed.undoSteps();
        start(px, py, 96, 0), keys(true, true), drop(96, 0);
        say("doodads: Shift and Ctrl make it terrain there, in one undo step",
            ed.doodads().size() == n - 1 && ed.terrain().tiles != tiles && ed.undoSteps() == steps + 1 && gState.selDoodads.empty());
        ed.undo();
        say("doodads: Undo brings it back", x() == 0 && ed.terrain().tiles == tiles);
        gState.doodadsToTerrain = true, gState.selDoodads.clear();
        start(px, py, 96, 0);
        const bool none = hints({{L"Shift", L"Place anywhere"}}) && mark(false, true) == kNoModMark;
        keys(true, true), drop(96, 0);
        say("doodads: with Auto convert to terrain on, a moved one stays a doodad", none && x() == 96);
        gState.doodadsToTerrain = false;
        SDL_SetModState(before);
        return void(std::printf("dragkeys: done\n"));
    }
    SDL_SetModState(before);
    std::printf("dragkeys: no doodad for the check (WRONG)\n");
}

// --palview in a snapshot: the View menu's items (list, icons, sprites, normal, large, xlarge; the orders: category, name,
// name-down, number, number-down, tier) on the palette of the mode.
void sdlPaletteViewShot(const std::string& spec) {
    std::stringstream in(spec);
    for (std::string w; std::getline(in, w, ',');) {
        const int id = w == "list" ? ID_PAL_LIST : w == "listsprites" ? ID_PAL_LIST_SPRITES : w == "icons" ? ID_PAL_ICONS : w == "sprites" ? ID_PAL_SPRITES : w == "normal" ? ID_PAL_NORMAL
                                                                                                  : w == "large" ? ID_PAL_LARGE : w == "xlarge" ? ID_PAL_XLARGE
                       : w == "category" ? ID_PAL_SORT_CATEGORY : w == "name" ? ID_PAL_SORT_NAME : w == "number" ? ID_PAL_SORT_NUMBER
                       : w == "tier" ? ID_PAL_SORT_TIER : w == "name-down" ? ID_PAL_SORT_NAME_DOWN : w == "number-down" ? ID_PAL_SORT_NUMBER_DOWN : 0;
        if (!applyPaletteViewCommand(gState.mode, id))
            std::fprintf(stderr, "--palview %s: not list, icons, sprites, normal, large, xlarge, category, name, name-down, number, number-down or tier\n", w.c_str());
    }
    sortChangedSdl(gState.mode);
}

// A workspace's view is added to the window (now when the window exists, else when it is made).
void registerWorkspaceView(Workspace w, draw::View& v) {
    gWorkspaceViews[w] = &v;
    if (gRoot) {
        gRoot->add(v, draw::Rect(0, 0, 0, 0));
        gRoot->relayout();
    }
}

// The frame hook's map work (the window's map view size, in pixels).
void symmetryOptionsFrame();
void overlaysWindowFrame();
void lightCardFrame();  // (sdl_light_card.inc)
void decorateCardFrame();
void pathingFixFrame();  // (sdl_pathing_fix.inc)
void drawMapOfRoot(SDL_GPUCommandBuffer* cmd) {
    gState.dirty = false;  // (a change that sets it gets this frame; one in this frame, the next: sdlFrameClock)
    if (!gRoot) return;
    timelineFrame();  // (the map's history under it: the state that shows; core/views_timeline.inc)
    symmetryOptionsFrame();
    overlaysWindowFrame();
    lightCardFrame();
    decorateCardFrame();
    pathingFixFrame();
    menusIfDirty();
    const int w = gRoot->map.width(), h = gRoot->map.height();
    if (gFitPending && w > 0 && h > 0) fitMap(), updateStatus();  // (the map opened before the view had its size: the zoom it fit)
    if (gCenterUnitPending >= 0 && w > 0 && h > 0) unitsListCenter(gCenterUnitPending), gCenterUnitPending = -1;
    simFrame();  // (a live game: its frames for the time that went by)
    if (notesWaiting() && gState.ed && gState.ed->filesRead()) gRoot->map.invalidate();  // (the map's files are read: its notes show)
    gRoot->map.panStep();  // (Options > Middle mouse click and hold > Pan map: the map moves toward the mouse)
    if (gRoot->pickPie.shown() && gRoot->pickPie.openness() < 1) gRoot->pickPie.invalidate();  // (the rings come up: the next frame)
    // (the mouse rests on another group: it takes over at the hold's end, and frames come until then)
    if (gRoot->pickPie.shown() && gRoot->pickPie.holding()) gRoot->pickPie.rest(), gState.dirty = true;
    // (the other workspaces hide the map: no frame; nor when only other views paint, as a hover over the side bar or
    // a palette window: SdlHost::paintsNow)
    if (gWorkspace == Workspace::Map && !gTimelineVideo && (!gHost || gHost->paintsNow(gRoot->map))) drawMapFrame(cmd, w, h);
}
