// The map's scene (portable, core.inc; moved from main.cpp's buildScene and tiles_view.inc): what the renderer draws on
// the terrain each frame. The grid (View > Show grid, Grid size), the pathing overlays, the doodads' overlays and the
// sprites (View > Map content), the units with their overlays, shadows, add-on connectors, turrets and idle animations (the
// game's ticks: advanceAnims), a moved selection in red where it does not fit, the locations with their names, the
// selection circles, the terrain selection, the ranges (View > Show ranges), the symmetry axes, the paste ghosts, the
// unit, sprite or doodad to place (the doodad's tiles: ghostTiles, the renderer's terrain preview), the Rectangle mode's
// tiles, the brush and the spray area. Both programs draw buildScene() (main.cpp: renderNow; sdl_main_view.inc:
// drawMapFrame). The map unit graphics of a project's edits (syncMapUnitGraphics) and the layers' terrain
// (terrainWithLayers) are here too.

void dataLoadForProject();
void applyProjectGraphics(UnitSprites& sp);  // the project's graphics edits on `sp` (core/project_build.inc)
int gUnitGraphics = 0;  // changes when syncMapUnitGraphics gives the map other unit graphics

// View > Map content: the terrain the renderer gets when a layer is off: no terrain (black), or the terrain without the
// doodads' tiles (StarEdit's copy, TILE); with the start creep's tiles (Creep: core/creep_layer.inc).
TerrainLayer terrainWithLayers(const Editor& ed) {
    TerrainLayer t = !gLayers.terrain || gLayers.doodads ? ed.terrain()
                                                         : readTerrain(ed.chk(), ed.chk().has("TILE") ? "TILE" : "MTXM");
    if (!gLayers.terrain) std::fill(t.tiles.begin(), t.tiles.end(), uint16_t(0));
    addCreepTiles(ed, t);
    return t;
}

// After a frame of the map: a change of the map gives the title its mark (and the Locations list its rows), and the
// status bar its texts (the zoom, the selection).
void updateTitle();
void rebuildList(AppState& app);
void updateStatus();
void mapFrameDone(AppState& app) {
    mirroredCopyPoll();
    remixPoll();
    if (!app.ed) return;
    if (app.ed->revision() != app.editorRev) {
        app.editorRev = app.ed->revision();
        updateTitle();
        if (app.mode == Mode::Locations) rebuildList(app);
        else shellOtherLocationRows();  // (a side's list of the locations)
    }
    shellLocationListSync();  // (the location list shows the map's selected locations)
    updateStatus();
}

// The map font's size on the screen: 1.5 px a unit at 96 dpi, more on a screen of more pixels (a Retina display: 2x)
// and at a larger UI scale, so the names on the map read as large as the program's other text.
float mapTextScale() { return 1.5f * float(shellDpi()) / 96.0f; }

// A location's name in lines that fit in w x h screen pixels (the map font, mapTextScale px a unit, lines 12 units
// apart): words go to the next line; a word too long is cut; lines that do not fit are left out.
std::string wrapLocationName(const std::string& name, float w, float h) {
    const float unit = mapTextScale();
    const int maxW = std::max(1, int(w / unit)), maxLines = std::max(1, int(h / (12 * unit)));
    std::vector<std::string> lines(1);
    std::istringstream in(name);
    for (std::string word; in >> word;) {
        while (render::textWidth(word) > maxW && word.size() > 1) word.pop_back();  // a word that does not fit: cut
        const std::string tryLine = lines.back().empty() ? word : lines.back() + " " + word;
        if (render::textWidth(tryLine) <= maxW || lines.back().empty()) lines.back() = tryLine;
        else lines.push_back(word);
    }
    if (int(lines.size()) > maxLines) lines.resize(size_t(maxLines));
    std::string out;
    for (size_t k = 0; k < lines.size(); ++k) out += (k ? "\n" : "") + lines[k];
    return out;
}

// A location's name on the map: its place (map pixels), and with Options > Locations > Wrap names the box (screen
// pixels) its lines fit in. Made with the scene (buildScene), painted by mapTextPaint in the UI font, the same size at
// each zoom.
struct MapText {
    float x = 0, y = 0;
    int w = 0, h = 0;  // (0: one line, as long as the name)
    std::wstring text;
    bool dim = false;  // (not the Locations layer: less bright)
};
std::vector<MapText> gMapTexts;

draw::Rect gameViewClip(draw::Rect view);  // (below)
// The names on the map view `view`: white with a shadow. A wrapped name: words go to the next line, and the lines and
// words that do not fit in the location are cut.
void mapTextPaint(draw::Canvas& c, draw::Rect view) {
    if (gMapTexts.empty()) return;
    const AppState& app = shellState();
    const draw::Rect clip = gameViewClip(view);  // (View > In-game view: no names on the black bars)
    const auto old = c.setFont(c.font({draw::Face::Ui, scale(13)}));
    const int lineH = c.metrics().height, in = scale(3);
    c.pushClip(clip);
    for (const MapText& t : gMapTexts) {
        draw::Rect r;
        r.left = view.left + int(std::lround((t.x - app.camX) * app.zoom)) + in;
        r.top = view.top + int(std::lround((t.y - app.camY) * app.zoom)) + in;
        const bool wrap = t.w > 0;
        r.right = r.left + (wrap ? t.w : c.measure(t.text) + 1);
        r.bottom = r.top + (wrap ? std::max(1, t.h / lineH) * lineH : lineH);
        if (r.right + 1 <= clip.left || r.left >= clip.right || r.bottom + 1 <= clip.top || r.top >= clip.bottom) continue;
        const unsigned flags = wrap ? unsigned(draw::kWrap) : 0u;
        if (wrap) c.pushClip({r.left, r.top, r.right + 1, r.bottom + 1});
        c.text({r.left + 1, r.top + 1, r.right + 1, r.bottom + 1}, t.text, draw::rgb(0, 0, 0), flags);  // the shadow
        c.text(r, t.text, t.dim ? draw::rgb(205, 208, 212) : draw::rgb(255, 255, 255), flags);
        if (wrap) c.popClip();
    }
    c.popClip();
    c.setFont(old);
}

uint32_t playerRgba(int owner, uint8_t alpha) {
    AppState& app = shellState();
    // Players 1-8 in the map's own colors (Map properties > Players and forces).
    if (app.ed && app.ed->isOpen() && owner >= 0 && owner < 8) {
        static const void* cachedFor = nullptr;
        static uint64_t cachedRev = ~0ull;
        static uint32_t cached[8] = {};
        if (cachedFor != app.ed.get() || cachedRev != uint64_t(app.ed->revision())) {
            for (int p = 0; p < 8; ++p) cached[p] = app.ed->playerRgb(p);
            cachedFor = app.ed.get(), cachedRev = uint64_t(app.ed->revision());
        }
        return cached[owner] << 8 | alpha;
    }
    static const uint32_t rgb[12] = {0xF40404, 0x0C48CC, 0x2CB494, 0x88409C, 0xF88C14, 0x703014,
                                     0xCCE0D0, 0xFCFC38, 0x088008, 0xFCFC7C, 0xECC4B0, 0x4068D4};
    return (rgb[std::clamp(owner, 0, 11)] << 8) | alpha;
}

// The owner a picture is drawn for (its team color, playerRgba): past the 12 players (a Cosmonarchy map's owners to
// 249), the neutral player's.
uint8_t drawOwner(int owner) {
    return uint8_t(std::min(owner, 11));
}

// One image plus the overlays its iscript puts underneath it (shadows). `from`: the graphics that give its draw
// function and script (spritesFor: a unit that keeps the game's graphics); nullptr: the editor's.
void addImage(render::Scene& s, const render::SpriteDraw& in, UnitSprites* from = nullptr) {
    AppState& app = shellState();
    UnitSprites& sp = from ? *from : app.ed->unitSprites();
    // The image's own draw function (images.dat, also as the project's .dat edits set it): the renderer draws it as the
    // game does (a shadow, a glow, a cloak that bends what is under it, a hallucination...).
    render::SpriteDraw d = in;
    const int df = sp.drawFunction(d.image);
    d.drawFunction = df;
    // (the game's graphics, drawn by a renderer whose source has the edits: the game's glow, VIEW-73 and VIEW-74)
    auto glowOf = [&sp, &app](int image) { return &sp != &app.ed->unitSprites() ? sp.glowLook(image) : -1; };
    d.glowLook = glowOf(d.image);
    if (df == 10) d.shadow = true, d.air = false;
    else if (df == 9) d.glow = true;
    s.sprites.push_back(d);
    // Overlays its script puts on top (glows, lights): their own resting frame, or the parent's facing.
    for (const ImageScript::Overlay& o : sp.script(d.image).over) {
        render::SpriteDraw ov = d;
        ov.image = o.image;
        // Overlays that turn face as the parent does, or as their Init turns them (setfldirect); others show their own
        // resting frame.
        const bool turns = sp.turns(o.image);
        // (the parent's direction from its frame in its facing set: 17 frames, the left side mirrored, or 32)
        const int pset = sp.facingSet(d.image), idx = d.frame % pset;
        int dir = pset == 32 || !d.flip ? idx : 32 - idx;
        if (sp.script(o.image).direction >= 0) dir = sp.script(o.image).direction;
        const int oset = sp.facingSet(o.image), frame = sp.script(o.image).initFrame;
        bool oflip = false;
        ov.frame = turns ? frame / oset * oset + sp.facingIndex(o.image, dir, oflip) : frame;
        ov.flip = turns && oflip;
        ov.x = d.x + (d.flip ? -o.x : o.x), ov.y = d.y + o.y;
        ov.hasSortY = true, ov.sortY = d.hasSortY ? d.sortY : d.y;  // ordered with its sprite
        ov.depthBias = d.depthBias + 0.0002f;
        ov.shadow = false;
        ov.drawFunction = sp.drawFunction(o.image);
        ov.glow = ov.drawFunction == 9;
        ov.glowLook = glowOf(o.image);
        s.sprites.push_back(ov);
    }
    for (const ImageScript::Overlay& o : sp.script(d.image).under) {
        render::SpriteDraw sh = d;
        sh.image = o.image;
        sh.x = d.x + (d.flip ? -o.x : o.x), sh.y = d.y + o.y;
        sh.hasSortY = true, sh.sortY = d.hasSortY ? d.sortY : d.y;
        sh.shadow = sp.isShadow(o.image);
        sh.drawFunction = sp.drawFunction(o.image);
        sh.glow = sh.drawFunction == 9;
        sh.glowLook = glowOf(o.image);
        sh.air = false;
        sh.tintRed = false;
        s.sprites.push_back(sh);
    }
}

// View > Graphics > Edited graphics (VIEW-72 to VIEW-76): while it shows, the editor's UnitSprites has the project's graphics
// edits, and gGameSprites is a copy with the game's graphics (syncMapUnitGraphics; nullptr while the view shows the
// game's graphics). The game makes the preplaced units and the map sprites before the .dat edits run: a unit that
// the remake code does not make (New graphics for preplaced units off, or a case of PRJ-51) and every map sprite keep
// the game's graphics in the game, so the map draws them with gGameSprites: image, draw function, script, facing and
// selection circle. gChangedLook: the unit types that the edits give another look (such a kept unit gets the "old
// graphics" marker, VIEW-73).
UnitSprites* gGameSprites = nullptr;
std::vector<bool> gChangedLook;
bool remakeMakesUnit(const Unit& u);  // core/project_build.inc
bool keepsGameGraphics(const Unit& u) {
    if (!gGameSprites) return false;
    const EudProject* pr = activeProject();
    return !(pr && pr->remakeUnits() && remakeMakesUnit(u));
}
UnitSprites& spritesFor(const Unit& u) { return keepsGameGraphics(u) ? *gGameSprites : shellState().ed->unitSprites(); }
UnitSprites& mapSpriteSprites() { return gGameSprites ? *gGameSprites : shellState().ed->unitSprites(); }
bool showsOldGraphics(const Unit& u) { return u.type < gChangedLook.size() && gChangedLook[u.type] && keepsGameGraphics(u); }
// A unit's "old graphics" marker of the last scene (buildScene): the top right corner of its box, map pixels, and the
// unit's index in the map.
struct OldGraphicsMark {
    float x = 0, y = 0;
    int unit = -1;
};
std::vector<OldGraphicsMark> gOldGraphicsMarks;
// Below this zoom the units are smaller than the marker: no markers (a map of many kept units stays readable).
constexpr float kOldGraphicsMarkZoom = 0.5f;
// The marker's box on the screen, in the map view `view`: centered on the corner, the same size at each zoom.
draw::Rect oldGraphicsMarkRect(const OldGraphicsMark& m, draw::Rect view) {
    const AppState& app = shellState();
    const int size = scale(16);
    const int x = view.left + int(std::lround((m.x - app.camX) * app.zoom)), y = view.top + int(std::lround((m.y - app.camY) * app.zoom));
    return {x - size / 2, y - size / 2, x - size / 2 + size, y - size / 2 + size};
}

// --- Unit animation ----------------------------------------------------------------------------------

// Each map unit plays its idle animation (iscript: Init, or Built for buildings, as a preplaced unit
// does), at the game's speed: one tick per 42 ms.
// A burrowed unit (Unit properties) plays Burrow (iscript animation 25) when it gets the state and Unburrow (26) when it
// loses it; one that has it when it first shows is in the ground.
// A unit's sprite as the game runs it (SpriteSim, as the Data workspace's image player): its images, overlays, shadow,
// turret and the sprites its scripts make, each with its own script, place, direction and draw function.
struct UnitAnim {
    SpriteSim main, sub;
    uint64_t seen = 0;  // scene that last drew it
    bool off = false;  // the state its sprite shows, or is on its way to: burrowed or lifted (a unit), disabled (a door or a trap)
    bool cloaked = false, lifted = false;
    int lift = 0;   // how far a lifted building is over its shadow, 0 to kLiftHeight pixels
    int cloak = 0;  // how far its cloak is now, 0 to kCloakLevel: a step each tick
};
std::unordered_map<uint64_t, UnitAnim> gAnims;  // by serial and type
const Editor* gAnimsFor = nullptr;
uint64_t gSceneNo = 0;
// The game's ticks in milliseconds (a steady clock; the Windows message loop waits for the next one).
// `gAnimClock`: a video being made has a clock of its own (0: none), and the program's goes on from its end.
uint64_t gAnimClock = 0, gAnimAhead = 0;
uint64_t animNowMs() {
    if (gAnimClock) return gAnimClock;
    return gAnimAhead + uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
void animClockEnd() {
    const uint64_t end = std::exchange(gAnimClock, 0), now = animNowMs();
    if (end > now) gAnimAhead += end - now;
}
uint64_t gAnimLast = 0;
constexpr uint64_t kTickMs = 42;

// View > Graphics > Animate water and lava: the time of the map view's terrain (render::Scene::terrainTime; below 0: it
// stands still). A snapshot shows still water until its --wait, then the water after that time; a timeline video, too.
double gTerrainShotTime = -1;
uint64_t gTerrainPainted = 0;  // (animNowMs of the map view's last frame: main_sdl.cpp sdlFrameClockOwn)
double terrainTimeNow() {
    if (!shellState().animateWater || gAnimClock) return -1;
    extern bool gTimelineByWait;  // (views_timeline.inc: a snapshot)
    return gSelfTest || gTimelineByWait ? gTerrainShotTime : double(animNowMs()) / 1000;
}

// (the key has the graphics too: a unit that the remake plan makes or keeps after another unit's change gets the
// animation of its new image)
uint64_t unitAnimKey(const Unit& u) { return uint64_t(keepsGameGraphics(u)) << 63 | uint64_t(u.serial) << 16 | u.type; }

// A building that can lift does the same with Lift off (18) and Landing (17).
constexpr int kAnimBurrow = 25, kAnimUnburrow = 26, kAnimLiftOff = 18, kAnimLanding = 17;
struct UnitStateAnim {
    int on = 0, off = 0;  // (0: the unit has no such state)
    bool now = false;     // it is burrowed, or lifted
};
UnitStateAnim unitStateAnim(const Unit& u) {
    UnitStateAnim a;
    if (u.validState & UnitState::Burrowed) a.on = kAnimBurrow, a.off = kAnimUnburrow, a.now = (u.state & UnitState::Burrowed) != 0;
    else if (u.validState & UnitState::InTransit) a.on = kAnimLiftOff, a.off = kAnimLanding, a.now = (u.state & UnitState::InTransit) != 0;
    else return a;
    UnitSprites& sp = spritesFor(u);
    return sp.animOffset(sp.imageFor(u.type), a.on) ? a : UnitStateAnim{};
}
bool unitIsCloaked(const Unit& u) { return (u.state & u.validState & UnitState::Cloaked) != 0; }
// How far a cloaked unit's cloak goes (of the game's 0 to 8): half, so that it can still be seen and picked.
constexpr int kCloakLevel = 4;
constexpr int kLiftHeight = 42;  // (a lifted building's height over its shadow, pixels)
// Doors and traps (map sprites that are units, and their doodads): the Disabled flag opens a door (iscript animation 24);
// without it a door is closed (23). A trap is dormant (24) with the flag and without it, as in the game until a unit is near.
constexpr int kAnimEnabled = 23, kAnimDisable = 24;
bool spriteHasState(const UnitSprites& sp, const MapSprite& m, int image) {
    return !(m.flags & SpriteFlag::DrawAsSprite) && image >= 0 && sp.animOffset(image, kAnimDisable) && sp.animOffset(image, kAnimEnabled);
}
bool spriteIsTrap(uint16_t unit) { return unit == 203 || (unit >= 209 && unit <= 213); }  // (missile, gun and flame traps of the floor and the walls)
bool spriteShowsOff(const MapSprite& m) { return (m.flags & SpriteFlag::Disabled) || (!(m.flags & SpriteFlag::DrawAsSprite) && spriteIsTrap(m.id)); }
// The animation played to its rest at once.
void playToRest(SpriteSim& sim, int anim) {
    sim.takeHandoff();
    sim.playAnim(anim);
    for (int t = 0; t < 200 && sim.running(); ++t) {
        sim.tick();
        if (sim.takeHandoff() >= 2) break;
    }
    sim.takeSounds(), sim.takeAttack();
}
// The still picture of a burrowed unit or a lifted building (Animate units off, a picture of the map, a copy at the mouse), by type and direction.
std::unordered_map<uint32_t, SpriteSim> gBurrowed;
const SpriteSim& stateStill(const Unit& u) {
    AppState& app = shellState();
    UnitSprites& sp = spritesFor(u);
    const int dir = sp.facingDirection(u.type, app.randomFacing ? int((u.serial * 2654435761u) >> 27) : -1);
    if (gAnimsFor != app.ed.get()) gAnims.clear(), gBurrowed.clear(), gAnimsFor = app.ed.get();
    auto [it, fresh] = gBurrowed.try_emplace(uint32_t(keepsGameGraphics(u)) << 31 | uint32_t(dir & 31) << 16 | u.type);
    if (fresh) it->second = SpriteSim(sp, sp.imageFor(u.type), 0, dir, 1, app.ed->tileset().era), playToRest(it->second, unitStateAnim(u).on);
    return it->second;
}

UnitAnim& unitAnim(const Unit& u) {
    AppState& app = shellState();
    UnitSprites& sp = spritesFor(u);
    auto [it, fresh] = gAnims.try_emplace(unitAnimKey(u));
    if (fresh) {
        const bool building = u.type < app.ed->unitTypes().size() && app.ed->unitTypes()[u.type].is(UnitFlag::Building);
        const int image = sp.imageFor(u.type), sub = sp.subunitImage(u.type), era = app.ed->tileset().era;
        const int dir = sp.facingDirection(u.type, app.randomFacing ? int((u.serial * 2654435761u) >> 27) : -1);
        // A unit as the map shows it: already there, its Init played ahead until it rests (a long wait or its order's
        // turn, at most 64 ticks: the Archon's merge makes its energy), then, but for a building, WalkingToIdle (12):
        // its idle as the game shows it after it stops, whose loop a mod's air units hover in (the Solarion)
        auto settle = [&](SpriteSim& sim, int img) {
            for (int t = 0; t < 64 && sim.running(); ++t) {
                sim.tick();
                if (sim.takeHandoff() >= 2) break;
            }
            sim.takeSounds(), sim.takeAttack();
            if (!building && sp.animOffset(img, 12)) sim.playAnim(12);
        };
        it->second.main = SpriteSim(sp, image, building && sp.animOffset(image, 16) ? 16 : 0, dir, u.serial, era);
        settle(it->second.main, image);
        if (sub >= 0) it->second.sub = SpriteSim(sp, sub, 0, dir, u.serial + 1, era), settle(it->second.sub, sub);
        if (const UnitStateAnim st = unitStateAnim(u); st.now) it->second.off = true, playToRest(it->second.main, st.on);
        it->second.cloak = unitIsCloaked(u) ? kCloakLevel : 0;
        if (const UnitStateAnim st = unitStateAnim(u); st.on == kAnimLiftOff && st.now) it->second.lift = kLiftHeight;
    }
    it->second.cloaked = unitIsCloaked(u);
    if (const UnitStateAnim st = unitStateAnim(u); st.on) {
        it->second.lifted = st.on == kAnimLiftOff && st.now;
        if (st.now != it->second.off) it->second.off = st.now, it->second.main.playAnim(st.now ? st.on : st.off);
    }
    it->second.seen = gSceneNo;
    return it->second;
}

// View > Graphics > Animate sprites: a map sprite (THG2) plays its iscript as the game does from its start (Init, then its loop),
// in the same ticks as the units' animations. Its key: bit 62, then its place and id (a moved sprite starts again).
UnitAnim& mapSpriteAnim(const MapSprite& m) {
    AppState& app = shellState();
    UnitSprites& sp = mapSpriteSprites();  // (the game's: VIEW-74)
    const uint64_t key = uint64_t(1) << 62 | uint64_t(m.x) << 40 | uint64_t(m.y) << 24 | uint64_t(m.flags & SpriteFlag::DrawAsSprite ? 1 : 0) << 20 | m.id;
    auto [it, fresh] = gAnims.try_emplace(key);
    if (fresh) {
        int frame = 0;
        bool flip = false;
        const int image = sp.mapSpriteImage(m.id, !(m.flags & SpriteFlag::DrawAsSprite), app.ed->era(), frame, flip);
        it->second.main = SpriteSim(sp, image, 0, 0, uint32_t(m.x) * 31u + m.y, app.ed->tileset().era);
        if (spriteHasState(sp, m, image)) it->second.off = spriteShowsOff(m), playToRest(it->second.main, it->second.off ? kAnimDisable : kAnimEnabled);
    } else if (const bool off = spriteShowsOff(m); off != it->second.off) {
        it->second.off = off;
        it->second.main.playAnim(off ? kAnimDisable : kAnimEnabled);
        if (!app.animate && !app.animateSprites) playToRest(it->second.main, off ? kAnimDisable : kAnimEnabled);
    }
    it->second.seen = gSceneNo;
    return it->second;
}

void stepCloak(UnitAnim& a) {
    a.cloak = std::clamp(a.cloak + (a.cloaked ? 1 : -1), 0, kCloakLevel);
    a.lift = std::clamp(a.lift + (a.lifted ? 2 : -2), 0, kLiftHeight);
}
// Runs the game ticks due since the last call; true if any frame changed.
bool advanceAnims() {
    AppState& app = shellState();
    // The animations hold the sprites of the editor they were made for: after another tab, a closed tab or a new map,
    // that editor may be gone. Start again (buildScene makes them again for this editor).
    if (gAnimsFor != app.ed.get()) {
        gAnims.clear(), gBurrowed.clear(), gAnimsFor = app.ed.get();
        return false;
    }
    const uint64_t now = animNowMs();
    if (now - gAnimLast > 500) gAnimLast = now - kTickMs;  // after a pause: no catching up
    bool changed = false;
    gModLightFrame += uint32_t((now - gAnimLast) / kTickMs);  // (core/mod_maps.inc)
    for (; now - gAnimLast >= kTickMs; gAnimLast += kTickMs)
        for (auto& [k, a] : gAnims) {
            a.main.tick(), a.sub.tick(), stepCloak(a);
            a.main.takeSounds(), a.sub.takeSounds(), a.main.takeAttack(), a.sub.takeAttack();  // (the map plays none)
            changed = true;
        }
    return changed;
}

// A running sprite's images (SpriteSim::draws, back to front) at `base`'s place, ordered with it. `from`: the graphics
// the sprite runs with, when they are not the editor's (the game's: their glow, VIEW-73).
void addSimSprites(render::Scene& s, const SpriteSim& sim, const render::SpriteDraw& base, UnitSprites* from = nullptr) {
    const bool game = from && from != &shellState().ed->unitSprites();
    const std::vector<SpriteSim::Draw> draws = sim.draws();
    for (size_t i = 0; i < draws.size(); ++i) {
        const SpriteSim::Draw& dd = draws[i];
        render::SpriteDraw d = base;
        d.image = dd.image, d.frame = dd.frame, d.flip = dd.flip;
        d.x = base.x + float(dd.x), d.y = base.y + float(dd.y);
        d.hasSortY = true, d.sortY = base.hasSortY ? base.sortY : base.y;
        d.depthBias = base.depthBias + 0.00002f * float(i);  // (later ones on top)
        d.drawFunction = dd.drawFunction, d.level = dd.level;
        d.shadow = dd.drawFunction == 10, d.glow = dd.drawFunction == 9;
        d.glowLook = game ? from->glowLook(dd.image) : -1;
        if (d.shadow) d.air = false, d.tintRed = false;
        s.sprites.push_back(d);
    }
}

// A snapshot's --wait (sdl_menus.inc): the game ticks of that time, at once.
void advanceAnimsFor(int ms) {
    if (ms > 0) gTerrainShotTime = std::max(gTerrainShotTime, 0.0) + double(ms) / 1000;
    for (int t = 0; t < ms / int(kTickMs); ++t)
        for (auto& [k, a] : gAnims) {
            a.main.tick(), a.sub.tick(), stepCloak(a);
            a.main.takeSounds(), a.sub.takeSounds(), a.main.takeAttack(), a.sub.takeAttack();
        }
}

void addUnitSprites(render::Scene& s, const Unit& u, float dx, float dy, float alpha, bool red = false, bool animate = false) {
    AppState& app = shellState();
    Editor& ed = *app.ed;
    UnitSprites& sp = spritesFor(u);  // (the game's graphics for a unit that keeps them: VIEW-73)
    if (u.type >= ed.unitTypes().size()) return;
    const UnitType& t = ed.unitTypes()[u.type];
    render::SpriteDraw d;
    d.image = sp.imageFor(u.type);
    // Options > Units > Random facing: a unit whose units.dat facing is random faces its own way (from its serial, so it
    // keeps it), as preplaced units do in the game.
    const int facing = app.randomFacing ? int((u.serial * 2654435761u) >> 27) : -1;
    d.frame = sp.defaultFrame(u.type, d.image, d.flip, facing);
    const bool mineral = u.type >= 176 && u.type <= 178 && (u.validProps & UnitProp::Resources);
    UnitAnim* anim = animate && app.animate && !mineral ? &unitAnim(u) : nullptr;
    const bool running = anim && anim->main.running();
    // A mineral field (176 to 178) shows how much is left, as in the game: full from 750, fewer crystals below that
    // (at 500 and at 250 when the picture has 4 frames; at 250 when it has 3).
    if (mineral) {
        const Grp* g = sp.grp(d.image);
        const int n = g ? std::max(1, int(g->frames.size())) : 1;
        const uint32_t r = u.resources;
        const int f = r >= 750 ? 0 : n >= 4 ? (r >= 500 ? 1 : r >= 250 ? 2 : 3) : (r >= 250 ? 1 : 2);
        d.frame = std::min(f, n - 1), d.flip = false;
    }
    d.x = u.x + dx, d.y = u.y + dy;
    d.owner = drawOwner(u.owner);
    d.alpha = alpha;
    d.air = t.is(UnitFlag::Flyer) && !t.is(UnitFlag::Building);
    d.low = render::SpriteDraw::lowLevel(t.elevation);
    d.tintRed = red;
    const size_t firstSprite = s.sprites.size();
    const UnitStateAnim st = unitStateAnim(u);
    if (st.on == kAnimLiftOff && st.now) d.air = true;  // (a lifted building: over the ground units)
    if (!anim && st.now) {
        const SpriteSim& still = stateStill(u);
        d.frame = still.mainFrame();
        addSimSprites(s, still, d, &sp);
    } else if (running) {  // (the frame and direction its script shows, for the add-on's connector and the turret)
        d.frame = anim->main.mainFrame();
        sp.facingIndex(d.image, anim->main.direction(), d.flip);
        if (!sp.turns(d.image)) d.flip = false;
        addSimSprites(s, anim->main, d, &sp);
    } else {
        addImage(s, d, &sp);
    }
    // A Terran add-on linked to its building: its connector (the image after the add-on's, as the game's data has
    // them: Comsat Station 271, Comsat Station Connector 272), drawn with it (GitHub #129).
    if ((u.links & UnitLink::Addon) && addonParent(u.type) >= 0 && d.image + 1 < sp.imageCount()) {
        render::SpriteDraw c = d;
        c.image = d.image + 1;
        c.frame = sp.script(c.image).initFrame;
        c.flip = false;
        c.hasSortY = true, c.sortY = d.y;
        c.depthBias = d.depthBias - 0.0001f;  // under the add-on
        addImage(s, c, &sp);
    }
    int sub = sp.subunitImage(u.type);
    if (sub >= 0) {
        render::SpriteDraw st = d;
        st.image = sub;
        st.frame = sp.defaultFrame(u.type, sub, st.flip, facing);
        st.depthBias = 0.0005f;
        // The turret sits at the base's special-overlay offset for the base's current frame, and is ordered at the
        // unit's place (as the game orders the turret's sprite), so it shows on top of its base.
        auto [tx, ty] = sp.specialOffset(d.image, d.frame);
        st.x = d.x + (d.flip ? -tx : tx), st.y = d.y + ty;
        st.hasSortY = true, st.sortY = d.y;
        if (anim && anim->sub.running()) addSimSprites(s, anim->sub, st, &sp);
        else addImage(s, st, &sp);
    }
    if (const int lift = anim ? anim->lift : st.on == kAnimLiftOff && st.now ? kLiftHeight : 0; lift)  // (its shadow, on the ground)
        for (size_t i = firstSprite; i < s.sprites.size(); ++i)
            if (s.sprites[i].shadow) s.sprites[i].y += float(lift);
    // A cloaked unit (Unit properties): what is under it shows through, bent, as the game draws the owner's cloak. A
    // hallucination: the game's blue. Not their shadows and glows.
    const int cloak = anim ? anim->cloak : unitIsCloaked(u) ? kCloakLevel : 0;
    const bool blue = (u.state & u.validState & UnitState::Hallucinated) != 0;
    if (cloak || blue)
        for (size_t i = firstSprite; i < s.sprites.size(); ++i) {
            render::SpriteDraw& h = s.sprites[i];
            if (h.shadow || h.glow || h.drawFunction > 1) continue;
            h.drawFunction = cloak ? 5 : 16;
            if (cloak) h.level = cloak;
        }
}

// The outlines' colors: one scheme for every brush, selection and tool (feedback). A brush (also Spray, Jumble, a shape, a
// paste) white, its symmetry copies grey; Erase red, its copies a duller red. A selection yellow; while a drag changes it,
// the part that it adds green, the part that it takes out red. (Placing a unit, doodad or sprite keeps its own colors:
// green where it fits, red where it does not.)
constexpr uint32_t kOutlineMain = 0xFFFFFFF0u, kOutlineCopy = 0xA8A8A8C8u;
constexpr uint32_t kOutlineErase = 0xFF6060F0u, kOutlineEraseCopy = 0xA85050C0u;
constexpr uint32_t kOutlineSelect = 0xFFD040FFu, kOutlineSelectFaint = 0xFFD04070u;
constexpr uint32_t kOutlineAdd = 0x40FF40FFu, kOutlineAddFaint = 0x40FF4090u, kOutlineRemove = 0xFF5050FFu, kOutlineRemoveFaint = 0xFF505090u;
constexpr uint32_t outlineColor(bool copy, bool erase) {
    return erase ? (copy ? kOutlineEraseCopy : kOutlineErase) : copy ? kOutlineCopy : kOutlineMain;
}
// The box that a drag selects units, doodads, sprites or locations with: yellow; with Shift or Ctrl (it adds to the
// selection) green. Its line and its faint fill.
uint32_t boxSelectLine() { return shellCtrlOrShiftDown() ? kOutlineAdd : kOutlineSelect; }
uint32_t boxSelectFill() { return (boxSelectLine() & 0xFFFFFF00u) | 0x20u; }

// Outline of the diamonds whose four corners are all in `corners`; single corners as small diamonds. (A grid over the
// corners' box, not sets: Ctrl+A on a 256 x 256 map has 17,000 corners, and the outline is drawn each frame.)
void diamondOutline(render::Scene& s, const std::vector<std::pair<int, int>>& corners, uint32_t rgba) {
    if (corners.empty()) return;
    auto line = [&](float x0, float y0, float x1, float y1) {
        render::RectDraw r;
        r.x0 = x0, r.y0 = y0, r.x1 = x1, r.y1 = y1, r.rgba = rgba, r.thickness = 2, r.line = true;
        s.rects.push_back(r);
    };
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (auto [x, y] : corners) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    --x0, --y0, ++x1, ++y1;  // (a clear edge around it: a diamond's center has its corners in the box)
    const int w = x1 - x0 + 1, h = y1 - y0 + 1;
    enum : uint8_t { Corner = 1, Diamond = 2 };
    std::vector<uint8_t> grid(size_t(w) * size_t(h), 0);
    auto at = [&](int x, int y) -> uint8_t { return x < x0 || y < y0 || x > x1 || y > y1 ? 0 : grid[size_t(y - y0) * size_t(w) + size_t(x - x0)]; };
    for (auto [x, y] : corners) grid[size_t(y - y0) * size_t(w) + size_t(x - x0)] = Corner;
    // Diamond centers have x + y even; corners L, T, R, B at (x-1,y), (x,y-1), (x+1,y), (x,y+1).
    bool any = false;
    for (int y = y0 + 1; y < y1; ++y)
        for (int x = x0 + 1; x < x1; ++x)
            if ((at(x - 1, y) & Corner) && (at(x, y - 1) & Corner) && (at(x + 1, y) & Corner) && (at(x, y + 1) & Corner))
                grid[size_t(y - y0) * size_t(w) + size_t(x - x0)] |= Diamond, any = true;
    for (int x = x0; x <= x1; ++x)
        for (int y = y0; y <= y1; ++y) {
            const uint8_t v = at(x, y);
            const float cxp = x * 64.0f, cyp = y * 32.0f;
            if (!any && (v & Corner)) {
                line(cxp - 32, cyp, cxp, cyp - 16), line(cxp, cyp - 16, cxp + 32, cyp), line(cxp + 32, cyp, cxp, cyp + 16), line(cxp, cyp + 16, cxp - 32, cyp);
                continue;
            }
            if (!(v & Diamond)) continue;
            const float l = (x - 1) * 64.0f, r = (x + 1) * 64.0f, t = (y - 1) * 32.0f, bt = (y + 1) * 32.0f;
            // Each edge only where the diamond across it is not part of the footprint.
            if (!(at(x - 1, y - 1) & Diamond)) line(l, cyp, cxp, t);
            if (!(at(x + 1, y - 1) & Diamond)) line(cxp, t, r, cyp);
            if (!(at(x + 1, y + 1) & Diamond)) line(r, cyp, cxp, bt);
            if (!(at(x - 1, y + 1) & Diamond)) line(cxp, bt, l, cyp);
        }
}
void diamondOutline(render::Scene& s, const std::set<std::pair<int, int>>& corners, uint32_t rgba) {
    diamondOutline(s, std::vector<std::pair<int, int>>(corners.begin(), corners.end()), rgba);
}

// A brush's diamonds at its place and at each copy (sets: the brush's first): each copy's outline (grey), then the
// brush's over them (white; Erase: red and a duller red).
void diamondOutlines(render::Scene& s, const std::vector<std::vector<std::pair<int, int>>>& sets, bool erase) {
    for (size_t k = sets.size(); k-- > 0;) diamondOutline(s, sets[k], outlineColor(k != 0, erase));
}

// The outline of a set of tiles (x, y in tiles): lines on the tile edges between a tile of the set and one that is not
// in it (GitHub #135, #136: the Circle's and the Diamond's brush and selection are drawn as their outline). The edges
// in a line are one line each.
void tileOutline(render::Scene& s, const std::vector<std::pair<int, int>>& tiles, uint32_t rgba, float thickness = 1.5f) {
    if (tiles.empty()) return;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (auto [x, y] : tiles) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    const int w = x1 - x0 + 1, h = y1 - y0 + 1;
    std::vector<uint8_t> in(size_t(w) * size_t(h), 0);
    for (auto [x, y] : tiles) in[size_t(y - y0) * size_t(w) + size_t(x - x0)] = 1;
    auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && in[size_t(y) * size_t(w) + size_t(x)]; };
    auto line = [&](float ax, float ay, float bx, float by) {
        render::RectDraw r;
        r.x0 = ax, r.y0 = ay, r.x1 = bx, r.y1 = by, r.rgba = rgba, r.thickness = thickness, r.line = true;
        s.rects.push_back(r);
    };
    for (int y = 0; y <= h; ++y)  // the edges across: between the rows y - 1 and y
        for (int x = 0; x < w;) {
            if (at(x, y - 1) == at(x, y)) { ++x; continue; }
            const int from = x;
            while (x < w && at(x, y - 1) != at(x, y) && at(x, y) == at(from, y)) ++x;
            line(float((x0 + from) * 32), float((y0 + y) * 32), float((x0 + x) * 32), float((y0 + y) * 32));
        }
    for (int x = 0; x <= w; ++x)  // the edges down: between the columns x - 1 and x
        for (int y = 0; y < h;) {
            if (at(x - 1, y) == at(x, y)) { ++y; continue; }
            const int from = y;
            while (y < h && at(x - 1, y) != at(x, y) && at(x, y) == at(x, from)) ++y;
            line(float((x0 + x) * 32), float((y0 + from) * 32), float((x0 + x) * 32), float((y0 + y) * 32));
        }
}

// A brush's tiles and their copies (all: the brush's `own` tiles first, then the copies', as tilesMirrored gives them):
// the copies' outline (grey), then the brush's over it (white; Erase: red and a duller red). Off the map: none.
void tileOutlines(render::Scene& s, const std::vector<Editor::TileAt>& all, size_t own, bool erase, int w, int h) {
    std::vector<std::pair<int, int>> mine, copies;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].x >= 0 && all[i].y >= 0 && all[i].x < w && all[i].y < h) (i < own ? mine : copies).push_back({all[i].x, all[i].y});
    tileOutline(s, copies, outlineColor(true, erase));
    tileOutline(s, mine, outlineColor(false, erase));
}

std::vector<std::pair<int, uint16_t>> ghostTiles;  // doodad preview tiles, set by buildScene

void syncMapUnitGraphics();
void rangesScene(render::Scene& s, float dx = 0, float dy = 0, const std::vector<int>* of = nullptr);  // (of: these units; else the selected ones)
void addOthersTools(render::Scene& s);  // (a shared map: core/others_tools.inc)
std::vector<int> othersSelection(const Editor& ed);

void addFogLayer(render::Scene& s);
void fogScene(render::Scene& s, float wx, float wy);  // (the Fog of war tool: its brush or box; core/fog_layer.inc)
void remixScene(render::Scene& s, float wx, float wy);  // (the Remix tools: the brush or the stroke; core/remix_tool.inc)
void remixRefScene(render::Scene& s);  // (the Remix tools: the reference and the area while it is made, also with no cursor on the map)
void addResourceZones(render::Scene& s);
void addPsiPower(render::Scene& s);  // (core/psi_power.inc)
void addUnitWarnings(render::Scene& s, float moveDX, float moveDY);  // (core/unit_warnings.inc)
void addUnitHitboxes(render::Scene& s);  // (core/unit_hitboxes.inc)
void tilesScene(render::Scene& s, float wx, float wy);
void tilesBrushTile(float wx, float wy, int& tx, int& ty);  // (tiles_edit.inc)

// The units' paste ghost with the mouse at (wx, wy) in the map: each copied unit (and its symmetric copies) where a click
// puts it, and red when it does not fit there (the units before it in the copy count as placed).
struct PasteGhostUnit {
    Unit unit;
    bool red = false;
};
std::vector<PasteGhostUnit> unitPasteGhost(float wx, float wy) {
    const AppState& app = appState();
    Editor& ed = *app.ed;
    std::vector<PasteGhostUnit> out;
    std::vector<Unit> placed = ed.units();
    float pwx = wx, pwy = wy;
    snapPastePoint(pwx, pwy);
    const PlaceKeys keys(app, ed);
    for (const Unit& u : ed.pasteUnits(int(pwx), int(pwy))) {  // (the symmetric copies too)
        out.push_back({u, !ed.placeOk(u, &placed)});
        placed.push_back(u);
    }
    return out;
}

// The terrain selection (the copy area; while it is made: to the mouse at wx, wy): its outline. Returns the number of
// lines (the tests read it). Isometric: the outline of the diamonds that Ctrl+C copies, whatever made the selection
// (Select in each shape, Shift and Ctrl, the Lasso, the Magic wand); Rectangle, and a selection by the kind of each tile
// (Edges, Select terrain, Change selection): the outline of the selected tiles.
size_t terrainSelScene(render::Scene& s, float wx, float wy) {
    AppState& app = shellState();
    Editor& ed = *app.ed;
    const bool dragging = app.mode == Mode::Terrain && app.drag == Drag::TerrainSelect;
    const size_t from = s.rects.size();
    if (app.drag == Drag::TerrainMove) return 0;  // (Move: its own outline, where the selection goes)
    if (!gVarPreview.empty() || gVarStripHover) return 0;  // (the mouse over the side bar's Variations: the tiles show with no outline over them)
    const bool iso = !app.terrainRect;
    constexpr uint32_t kSelLine = kOutlineSelect, kSelLineFaint = kOutlineSelectFaint;
    // Isometric while dragging: the shape exactly from the press to the mouse (bright), over what it selects (faint, as
    // it is once the button is up)
    auto exactShape = [&](uint32_t rgba) {
        const float x0 = std::min(app.dragWX, wx), x1 = std::max(app.dragWX, wx), y0 = std::min(app.dragWY, wy), y1 = std::max(app.dragWY, wy);
        const float mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
        auto line = [&](float ax, float ay, float bx, float by) {
            render::RectDraw l;
            l.x0 = ax, l.y0 = ay, l.x1 = bx, l.y1 = by, l.rgba = rgba, l.thickness = 2, l.line = true;
            s.rects.push_back(l);
        };
        if (selectShape() == Editor::SelectShape::Rect) {
            line(x0, y0, x1, y0), line(x1, y0, x1, y1), line(x1, y1, x0, y1), line(x0, y1, x0, y0);
        } else if (selectShape() == Editor::SelectShape::Ellipse) {
            const float rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
            const int n = std::clamp(int(6.2831853f * std::max(rx, ry) * app.zoom / 4), 24, 360);
            for (int k = 0; k < n; ++k) {
                const float a0 = k * 6.2831853f / n, a1 = (k + 1) * 6.2831853f / n;
                line(mx + rx * std::cos(a0), my + ry * std::sin(a0), mx + rx * std::cos(a1), my + ry * std::sin(a1));
            }
        } else {  // the diamond in the box (its points at the middle of its sides)
            line(mx, y0, x1, my), line(x1, my, mx, y1), line(mx, y1, x0, my), line(x0, my, mx, y0);
        }
    };
    const bool combining = dragging && app.terrainSelOp;  // Shift or Ctrl: the selection and the drag's box
    if (combining) {  // the drag's part: green adds, red takes out
        const Rect r = terrainSelectRect(wx, wy);
        const bool add = app.terrainSelOp == 1;
        const uint32_t op = add ? kOutlineAdd : kOutlineRemove, opFaint = add ? kOutlineAddFaint : kOutlineRemoveFaint;
        if (iso) {  // the result as the release makes it, the diamonds of the part, and the part's shape as dragged
            if (app.terrainSelByTiles) tileOutline(s, terrainSelCombined(r, add), kSelLine);
            else diamondOutline(s, isomTileCorners(ed, terrainSelCombined(r, add)), kSelLine);
            diamondOutline(s, isomTileCorners(ed, terrainShapeTiles(r)), opFaint);
            exactShape(op);
        } else {
            if (app.hasTerrainSel) tileOutline(s, terrainSelTiles(), kSelLine);  // the outline of the selected tiles (any shape, in parts)
            if (selectShape() == Editor::SelectShape::Rect) outline(s, r, op, 1.5f);
            else tileOutline(s, terrainShapeTiles(r), op);
        }
        return s.rects.size() - from;
    }
    if (app.mode != Mode::Terrain || !(dragging || app.hasTerrainSel)) return 0;
    if (!dragging && !app.terrainSelMask.empty()) {  // a selection of any form (Shift, Ctrl, the Lasso, the Magic wand)
        if (iso && !app.terrainSelByTiles) {
            const auto corners = ed.copyCorners(app.terrainSel, Editor::SelectShape::Rect, [](int x, int y) { return terrainSelHas(x, y); });
            diamondOutline(s, corners, kSelLine);
        } else {
            tileOutline(s, terrainSelTiles(), kSelLine);
        }
        return s.rects.size() - from;
    }
    const Rect r = dragging ? terrainSelectRect(wx, wy) : app.terrainSel;
    if (iso) {  // the outline of the diamonds whose corners are in it (on the diamonds' edges)
        if (dragging) exactShape(kSelLine);
        const auto corners = ed.cornersInShape(r, selectShape());
        diamondOutline(s, corners, dragging ? kSelLineFaint : kSelLine);
    } else if (selectShape() == Editor::SelectShape::Rect) {
        outline(s, r, kSelLine, 1.5f);
    } else {  // a diamond or an ellipse: the outline of the tiles in it (on the tile edges)
        tileOutline(s, terrainShapeTiles(r), kSelLine);
    }
    return s.rects.size() - from;
}

// The Ramp brush's and the Bridge's outline at a point (map pixels): the brush as the paint brush shows it (its shape and size: Alt + wheel),
// with no trail along the stroke.
std::set<std::pair<int, int>> rampBrushCorners(std::pair<int, int> at) {
    const std::vector<std::pair<int, int>> c = appState().ed->brushCorners(at.first, at.second, currentBrush());
    return std::set<std::pair<int, int>>(c.begin(), c.end());
}

// Terrain's Move, under way: the map as the release would leave it (the move on a copy of the map, its changed tiles over
// the terrain), and the outline of the selection there. Made again only when the place changes; a large map's at most
// every 2 times its last time (as the paste's), the last one when the mouse rests.
void terrainMoveScene(render::Scene& s) {
    AppState& app = shellState();
    Editor& ed = *app.ed;
    const bool iso = !app.terrainRect;
    int rx = 0, ry = 0, tileDx, tileDy;
    if (iso) {
        snapLayerMove(gTerrainMoveDX, gTerrainMoveDY, rx, ry);
        tileDx = rx * 2, tileDy = ry;
    } else {
        tileDx = int(std::lround(gTerrainMoveDX / 32.0)), tileDy = int(std::lround(gTerrainMoveDY / 32.0));
    }
    const std::vector<std::pair<int, int>> cells = terrainSelTiles();
    struct MoveGhost {
        std::vector<int64_t> key;
        std::vector<std::pair<int, uint16_t>> cells;
        double cost = 0;
        std::chrono::steady_clock::time_point last{};
    };
    static MoveGhost g;
    const Rect& r = app.terrainSel;
    std::vector<int64_t> key = {int64_t(reinterpret_cast<uintptr_t>(&ed)), int64_t(ed.revision()), int64_t(iso), int64_t(app.correction), int64_t(app.moveLeavesNull), tileDx, tileDy, r.left, r.top, r.right, r.bottom, int64_t(cells.size())};
    const auto now = std::chrono::steady_clock::now();
    const bool soon = g.cost > 12 && std::chrono::duration<double, std::milli>(now - g.last).count() < 2 * g.cost;
    if (g.key != key && soon) app.dirty = true;  // (again on a later frame)
    else if (g.key != key) {
        g.key = std::move(key), g.cells.clear();
        Editor& copy = shapeCopy(ed.gameData());
        std::string error;
        if ((tileDx || tileDy) && (!iso || ed.canPaintTerrain()) && copy.openChk(ed.chk(), error)) {
            shapeCopySettings(copy, ed);
            copy.copySeed(ed);  // (the release gives the same tiles)
            copy.setMirrors(0), copy.setTurns(1);
            if (mapLayersHaveStack(ed)) mapLayersMovePreview(copy, ed, cells, iso, rx, ry, tileDx, tileDy);
            else if (iso ? copySelectedTerrainOf(copy, app, r) : copySelectedTiles(copy)) terrainMoveApply(copy, cells, iso, rx, ry, r.left / 32 + tileDx, r.top / 32 + tileDy);
            const std::vector<uint16_t>&a = ed.terrain().tiles, &c = copy.terrain().tiles;
            if (a.size() == c.size())
                for (size_t i = 0; i < a.size(); ++i)
                    if (a[i] != c[i]) g.cells.push_back({int(i), c[i]});
        }
        g.last = std::chrono::steady_clock::now();
        g.cost = std::chrono::duration<double, std::milli>(g.last - now).count();
    }
    ghostTiles = g.cells;
    std::vector<std::pair<int, int>> moved;
    for (const auto& [x, y] : cells) moved.push_back({x + tileDx, y + tileDy});
    tileOutline(s, moved, 0xFFFFFFE0u);
}

// The shape under way (core/terrain_shapes.inc): its tiles over the terrain (ghostTiles), its lines between its points,
// and Polygon's points. Ramp: its brush where the mouse is, in place of the lines.
void shapeScene(render::Scene& s) {
    shapeUpdate();
    ghostTiles = gShape.ghost;
    for (const auto& [x, y] : gShape.red)  // (Bridge: no bridge fits there yet; Ramp: on protected tiles)
        s.rects.push_back({x * 32.f, y * 32.f, x * 32.f + 32, y * 32.f + 32, 0xE0303058u, true});
    if (gShape.tool == TRamp) {  // (the brush where the mouse is, as the paint brush shows it)
        if (!gShape.points.empty()) diamondOutline(s, rampBrushCorners(gShape.points.back()), gShape.unramp ? 0xFF6060F0u : 0xFFFFFFF0u);
        return;
    }
    if (gShape.tool == TBridge) {  // (the drag as an isometric line of the brush (its size: the bridge's width), over the bridge's tiles)
        if (gShape.points.empty()) return;
        const auto [x0, y0] = gShape.points.front();
        const auto [x1, y1] = gShape.points.back();
        const int n = std::max(1, int(std::hypot(x1 - x0, y1 - y0) / 16));
        std::set<std::pair<int, int>> line;
        for (int k = 0; k <= n; ++k)
            for (const auto& c : rampBrushCorners({x0 + (x1 - x0) * k / n, y0 + (y1 - y0) * k / n})) line.insert(c);
        diamondOutline(s, line, gShape.red.empty() ? 0xFFFFFFF0u : 0xFF6060F0u);
        return;
    }
    const std::vector<std::pair<int, int>> pts = shapeGeometry(shapePath());  // (Rectangle, Ellipse: their outline)
    const size_t lines = pts.size() < 2 ? 0 : gShape.tool == TLine || pts.size() < 3 ? pts.size() - 1 : pts.size();
    // The shape's lines and each copy's (its points turned and mirrored, as the copies are drawn: they had no lines:
    // feedback): the copies grey, the shape white over them.
    const auto shapes = appState().ed->symmetricShapes(pts);
    for (size_t k = shapes.size(); k-- > 0;)
        for (size_t i = 0; i < lines; ++i) {
            const auto& p = shapes[k].pts;
            const auto& a = p[i];
            const auto& b = p[(i + 1) % p.size()];
            render::RectDraw l;
            l.x0 = float(a.first), l.y0 = float(a.second), l.x1 = float(b.first), l.y1 = float(b.second);
            l.rgba = outlineColor(k != 0, false), l.thickness = 1.5f, l.line = true;
            s.rects.push_back(l);
        }
    if (gShape.tool != TPolygon) return;
    const float r = 3 / std::max(0.01f, shellState().zoom);  // (3 screen pixels)
    for (const auto& [x, y] : gShape.points) s.rects.push_back({float(x) - r, float(y) - r, float(x) + r, float(y) + r, kOutlineMain, true});
}

// A live game shows in place of the map's units and sprites while it runs (experimental: Tools > Simulate,
// sdl_simulation.inc): it adds its images to the scene. nullptr: the map's own.
void (*gLiveScene)(render::Scene& s) = nullptr;

// The unit to place at the mouse (Units mode, a unit picked): whether it fits where it is (ok), where correction moves it
// (fix: only when it does not fit), and its copies at the mirror images and turns, each where a click puts it. The checks
// look through the map's units (and correction tries up to 81 x 81 spots): the answer is kept until the unit, its place
// (gx, gy: the mouse's point before the snap to the unit's grid), the map or the placement options change.
struct PlaceGhost {
    bool ok = false;
    std::optional<std::pair<uint16_t, uint16_t>> fix;
    std::vector<Unit> copies;
};
const PlaceGhost& placeGhost(const Unit& u, float gx, float gy) {
    const AppState& app = appState();
    Editor& ed = *app.ed;
    const PlaceKeys keys(app, ed);  // (as a click places it: the keys held)
    struct Key {
        const Editor* ed = nullptr;
        uint64_t revision = 0;
        uint16_t type = 0, x = 0, y = 0;
        uint8_t owner = 0;
        int gx = 0, gy = 0, mirrors = 0, turns = 0, limit = 0;
        bool illegal = false, correction = false, stacking = false, resourceDistance = false, snapBuildings = false;
        bool operator==(const Key&) const = default;
    };
    static Key cachedKey;
    static PlaceGhost cached;
    const PlacementContext ctx = ed.placeContext();
    const bool anywhere = placeUnitsAnywhere(app);
    const Key key{&ed, ed.revision(), u.type, u.x, u.y, u.owner, int(gx), int(gy), ed.mirrors(), ed.turns(), ed.unitLimit(),
                  anywhere, app.correction, ctx.stacking, ctx.resourceDistance, app.snapBuildings};
    if (key == cachedKey) return cached;
    cachedKey = key;
    PlaceGhost& g = cached;
    g = {};
    g.ok = placementOk(ctx, u);
    // The main unit's place as a click puts it (where it fits, or where correction moves it). Without one, a click
    // places no copies either, so none are drawn.
    Unit main = u;
    bool placed = g.ok;
    if (!g.ok && app.correction)
        if ((g.fix = ed.findValidPosition(u, 320, nullptr, true))) main.x = g.fix->first, main.y = g.fix->second, placed = true;
    if (ed.unitLimit() > 0 && int(ed.units().size()) >= ed.unitLimit()) placed = false;
    // The copies at the mirror images and turns, each checked against the units placed before it (as placeUnit does).
    const auto points = placed ? ed.symmetricPoints(int(gx), int(gy)) : std::vector<std::pair<int, int>>{};
    if (points.size() > 1) {
        const UnitType& t = ed.unitTypes()[u.type];
        std::vector<Unit> placedSoFar = ed.units();
        placedSoFar.push_back(main);
        for (size_t k = 1; k < points.size(); ++k) {
            if (ed.unitLimit() > 0 && int(placedSoFar.size()) >= ed.unitLimit()) break;
            uint16_t mx = uint16_t(std::clamp(points[k].first, 0, ed.width() * 32 - 1)), my = uint16_t(std::clamp(points[k].second, 0, ed.height() * 32 - 1));
            snapToGrid(t, mx, my);
            Unit m = makeUnit(t, u.owner, mx, my);
            if (!ed.placeOk(m, &placedSoFar)) {
                if (!app.correction) continue;
                auto p = ed.findValidPosition(m, 320, nullptr, true);
                if (!p) continue;
                m.x = p->first, m.y = p->second;
            }
            g.copies.push_back(m);
            placedSoFar.push_back(m);
        }
    }
    return g;
}

// A doodad to place at (tx, ty): each of its tiles green where it fits and red with a cross where it does not (off the
// map, on other terrain than it needs, or on another doodad), and its box. An empty cell shows only when it is red.
void doodadFitTint(render::Scene& s, const Editor& ed, const DoodadType& t, int tx, int ty, const std::vector<uint8_t>& fits) {
    const bool tiles = ed.doodadPutsTiles(t);
    for (int r = 0; r < t.height; ++r)
        for (int c = 0; c < t.width; ++c) {
            const bool ok = fits[size_t(r) * t.width + c] != 0;
            if (ok && tiles && !ed.doodadPutsTile(t, c, r)) continue;
            const float x = float(tx + c) * 32, y = float(ty + r) * 32;
            s.rects.push_back({x, y, x + 32, y + 32, ok ? 0x40FF4040u : 0xFF303068u, true});
            if (!ok)
                for (const bool down : {true, false}) {
                    render::RectDraw l;
                    l.x0 = x + 10, l.x1 = x + 22, l.y0 = y + (down ? 10 : 22), l.y1 = y + (down ? 22 : 10);
                    l.rgba = 0xFFFFFFB0u, l.thickness = 1.5f, l.line = true;
                    s.rects.push_back(l);
                }
        }
    const bool all = std::all_of(fits.begin(), fits.end(), [](uint8_t f) { return f != 0; });
    outline(s, {tx * 32, ty * 32, (tx + t.width) * 32, (ty + t.height) * 32}, all ? 0x40FF40FFu : 0xFF4040FFu, 1.5f);
}

int cursorTurnable(const AppState& app);  // (map_input.inc)
void funScaleUnit(render::Scene& s, const Unit& u, size_t from);  // (core/fun_mode.inc)
render::Scene buildScene() {
    // (the top bar's turn and mirror buttons: as soon as something comes onto the cursor or goes)
    static int turnable = -1;
    if (const int now = cursorTurnable(appState()) != 0; now != turnable) turnable = now, shellToolsChanged();
    AppState& app = shellState();
    syncMapUnitGraphics();  // before the animations: they hold the images of the unit types
    render::Scene s;
    ghostTiles.clear();
    gOldGraphicsMarks.clear();

    if (gAnimsFor != app.ed.get()) gAnims.clear(), gBurrowed.clear(), gAnimsFor = app.ed.get();
    ++gSceneNo;
    s.camera = {app.camX, app.camY, app.zoom};
    Editor& ed = *app.ed;
    UnitSprites& sp = mapSpriteSprites();  // (the map sprites and the doodads' overlays: the game's, VIEW-74)
    float wx, wy;
    toWorld(app.mouseX, app.mouseY, wx, wy);
    float moveDX = 0, moveDY = 0;
    if (app.drag == Drag::MoveUnits && app.dragMoved) dragMoveDelta(wx, wy, moveDX, moveDY);

    // The grid (View > Show grid; its size and offset: View > Grid size), only while its cells are at least 6 screen pixels.
    if (app.showGrid && std::min(gDock.gridW, gDock.gridH) * app.zoom >= 6) {
        int vw, vh;
        viewSize(vw, vh);
        const float x0 = std::max(0.0f, app.camX), y0 = std::max(0.0f, app.camY);
        const float x1 = std::min(ed.width() * 32.0f, app.camX + vw / app.zoom), y1 = std::min(ed.height() * 32.0f, app.camY + vh / app.zoom);
        const float t = 1 / app.zoom;  // one screen pixel
        const uint32_t rgba = 0xFFFFFF30u;
        const float gw = float(gDock.gridW), gh = float(gDock.gridH), ox = float(gDock.gridX % gDock.gridW), oy = float(gDock.gridY % gDock.gridH);
        for (float x = std::ceil((x0 - ox) / gw) * gw + ox; x <= x1; x += gw) s.rects.push_back({x, y0, x + t, y1, rgba, true});
        for (float y = std::ceil((y0 - oy) / gh) * gh + oy; y <= y1; y += gh) s.rects.push_back({x0, y, x1, y + t, rgba, true});
    }
    // View > Display: Terrain flags, Pathing (core/pathing_layer.inc), then Show town areas.
    addTerrainFlagsLayer(s);  // (View > Display > Terrain flags: core/terrain_flags_layer.inc)
    if (!ed.looking()) addPathingLayer(s), addPathOverlays(s);  // (they are worked out for the map: not for each earlier state)
    addStarsLayer(ed, s);  // (the stars behind space: core/stars_layer.inc)
    addCreepEdges(ed, s);  // (View > Map content > Creep: core/creep_layer.inc)
    addMapLayersOverlay(ed, s);  // (core/map_layers.inc)
    addProtectedLayer(ed, s);  // (View > Map content > Protected terrain: core/protected_layer.inc)
    void addMapResizeOverlay(render::Scene & s);  // (Edit > Resize map: core/map_resize_mode.inc)
    addMapResizeOverlay(s);

    // Only what can show in the view is drawn: the map's sprites and units whose point is in the view or less than
    // kSpriteReach map pixels out of it. (A picture reaches at most 256 pixels from its point: a GRP frame's place and
    // size in its box are bytes, in the game's data at most 128; its overlays and turret are at most 128 more each:
    // iscript's offsets are signed bytes.)
    constexpr float kSpriteReach = 512;
    int viewW, viewH;
    viewSize(viewW, viewH);
    const float viewZoom = std::max(app.zoom, 0.001f);
    const float viewX0 = app.camX - kSpriteReach, viewY0 = app.camY - kSpriteReach;
    const float viewX1 = app.camX + float(viewW) / viewZoom + kSpriteReach, viewY1 = app.camY + float(viewH) / viewZoom + kSpriteReach;
    const float viewLeft = app.camX, viewTop = app.camY, viewRight = app.camX + float(viewW) / viewZoom, viewBottom = app.camY + float(viewH) / viewZoom;
    auto inView = [&](float x, float y) { return x >= viewX0 && x <= viewX1 && y >= viewY0 && y <= viewY1; };

    // Doodad overlays and other map sprites (THG2). View > Map content: a doodad's overlay goes with the doodads, the rest with
    // the sprites.
    // (x, y, sprite) of the doodads' overlays: made again when the map changes
    static std::set<std::tuple<uint16_t, uint16_t, uint32_t>> overlays;
    static std::tuple<const Editor*, uint64_t, const DoodadTypes*, size_t> overlaysFor{};
    if (gLayers.doodads != gLayers.sprites) {
        const std::tuple<const Editor*, uint64_t, const DoodadTypes*, size_t> key{&ed, ed.revision(), &ed.doodadTypes(), ed.doodadTypes().all().size()};
        if (key != overlaysFor) {
            overlaysFor = key;
            overlays.clear();
            for (const Doodad& dd : ed.doodads())
                if (const DoodadType* t = ed.doodadTypes().find(dd.id); t && t->overlaySprite) overlays.insert({dd.x, dd.y, t->overlayKey()});
        }
    }
    for (const MapSprite& m : ed.sprites()) {
        if (gLiveScene) break;
        if (!inView(m.x, m.y)) continue;
        if (!gLayers.doodads || !gLayers.sprites) {
            const bool overlay = overlays.count({m.x, m.y, mapSpriteKey(m)}) != 0;
            if (overlay ? !gLayers.doodads : !gLayers.sprites) continue;
        }
        render::SpriteDraw d;
        d.image = sp.mapSpriteImage(m.id, !(m.flags & SpriteFlag::DrawAsSprite), ed.era(), d.frame, d.flip);  // as the game starts it
        d.x = m.x, d.y = m.y;
        d.owner = drawOwner(m.owner);
        // A unit's sprite (not DrawAsSprite) of a flying unit: above the ground sprites, as that unit (a hero on a
        // beacon: the beacon is under it).
        if (!(m.flags & SpriteFlag::DrawAsSprite) && m.id < ed.unitTypes().size()) {
            const UnitType& ut = ed.unitTypes()[m.id];
            d.air = ut.is(UnitFlag::Flyer) && !ut.is(UnitFlag::Building);
            d.low = render::SpriteDraw::lowLevel(ut.elevation);
        }
        const bool state = spriteHasState(sp, m, d.image);  // (a door or a trap: as its Disabled flag has it)
        if ((app.animateSprites || state) && d.image >= 0) {  // (View > Graphics > Animate sprites: its script's frames)
            UnitAnim& a = mapSpriteAnim(m);
            if (a.main.running() || (state && !a.main.draws().empty())) {
                addSimSprites(s, a.main, d, &sp);
                continue;
            }
        }
        addImage(s, d, &sp);
    }
    // Units (selected ones follow the cursor while being dragged).
    const auto& units = ed.units();
    std::vector<Unit> others;  // the units that stay near the dragged ones, to check those against
    std::vector<bool> moving;  // the selection and its buildings' add-ons
    if (moveDX || moveDY) moving = movingUnits(), others = unitsNearMoved(moving, moveDX, moveDY);
    ed.setMapRevealersHidden(!gLayers.revealers);  // (the layer's state: the revealers are not picked while hidden)
    ed.setStartLocationsHidden(!gLayers.starts);
    // (a unit out of the view keeps its idle animation: it goes on where it was when the unit comes into the view)
    auto keepAnim = [&](const Unit& u) {
        if (gAnims.empty()) return;
        if (const auto it = gAnims.find(unitAnimKey(u)); it != gAnims.end()) it->second.seen = gSceneNo;
    };
    bool immersiveNow();  // (core/views_timeline.inc)
    const bool immersive = immersiveNow();
    for (size_t i = 0; i < units.size() && gLayers.units && !gLiveScene; ++i) {
        if (!gLayers.revealers && units[i].type == kMapRevealerUnit) continue;
        if (!gLayers.starts && units[i].type == 214) continue;  // (Display > Start locations off)
        bool sel = (moveDX || moveDY) && moving[i];
        bool red = false;
        if (sel) {
            Unit moved = units[i];
            moved.x = uint16_t(std::clamp(int(std::lround(moved.x + moveDX)), 0, ed.width() * 32 - 1));
            moved.y = uint16_t(std::clamp(int(std::lround(moved.y + moveDY)), 0, ed.height() * 32 - 1));
            if (moved.type < ed.unitTypes().size()) snapToGrid(ed.unitTypes()[moved.type], moved.x, moved.y);
            if (!inView(moved.x, moved.y)) {
                keepAnim(moved);
                continue;
            }
            const PlaceKeys keys(app, ed);  // (as the drop places it: the keys held)
            red = !ed.placeOk(moved, &others);
            addUnitSprites(s, moved, 0, 0, 1, red, true);
            continue;
        }
        if (!inView(units[i].x, units[i].y)) {
            keepAnim(units[i]);
            continue;
        }
        const size_t first = s.sprites.size();
        addUnitSprites(s, units[i], 0, 0, mapLayersUnitAlpha(ed, i), false, true);  // (a see-through layer's: core/map_layers.inc)
        if (showsOldGraphics(units[i])) {  // (VIEW-73: the marker at the top right of its box)
            const Rect b = ed.unitBox(units[i]);
            gOldGraphicsMarks.push_back({float(b.right), float(b.top), int(i)});
        }
        if (immersive) funScaleUnit(s, units[i], first);  // (Immersive mode: a placed unit's pop)
    }
    std::erase_if(gAnims, [](const auto& kv) { return kv.second.seen != gSceneNo; });
    if (gLiveScene) gLiveScene(s);  // (the live game's units and sprites)

    // Locations.
    gMapTexts.clear();
    if (app.showLocations || app.mode == Mode::Locations) {
        bool active = app.mode == Mode::Locations;
        // A move: each selected location by the selected one's way; a resize: the selected one.
        int moveX = 0, moveY = 0;
        if (app.drag == Drag::LocMove && app.dragMoved && ed.locationUsed(ed.selectedLocation())) {
            const Rect to = previewLocationRect(wx, wy);
            moveX = to.left - app.locStart.left, moveY = to.top - app.locStart.top;
        }
        for (int i = 0; i < ed.locationCount(); ++i) {
            if (!ed.locationUsed(i) || !locationShows(ed, i)) continue;
            Rect r = ed.locationRect(i);
            const bool sel = active && ed.locationSelected(i), main = sel && ed.selectedLocation() == i;
            if (sel && app.drag == Drag::LocMove) r = {r.left + moveX, r.top + moveY, r.right + moveX, r.bottom + moveY};
            if (main && app.drag == Drag::LocResize) r = previewLocationRect(wx, wy);
            // (not in the view: no box and no edges; its name starts in it and goes right and down, and can come out of it)
            const float edge = 8 / viewZoom;  // (the resize handles and the outline: a few screen pixels out of the box)
            const bool boxShows = float(r.right) + edge >= viewLeft && float(r.left) - edge <= viewRight && float(r.bottom) + edge >= viewTop &&
                                  float(r.top) - edge <= viewBottom;
            if (!boxShows && (float(r.left) > viewRight || float(r.top) > viewBottom)) continue;
            // (a name that is not in the view: mapTextPaint leaves it out)
            const bool inv = ed.locationInverted(i);  // inverted (holds air units only): red, not blue
            if (boxShows) {
                s.rects.push_back({float(r.left), float(r.top), float(r.right), float(r.bottom), inv ? (active ? 0xFF404030u : 0xFF404018u) : active ? 0x2060FF30u : 0x2060FF18u, true});
                outline(s, r, sel ? 0xFFD040FFu : inv ? (active ? 0xFF5050E0u : 0xFF505080u) : (active ? 0x5080FFE0u : 0x5080FF80u), sel ? 2.0f : 1.0f);
                // A small + at its center (OBJ-113), when the box has room for it on the screen.
                const float arm = 5 / app.zoom, thin = 0.5f / app.zoom, cx = float(r.left + r.right) / 2, cy = float(r.top + r.bottom) / 2;
                if (float(r.right - r.left) > 4 * arm && float(r.bottom - r.top) > 4 * arm) {
                    const uint32_t col = sel ? 0xFFD040FFu : inv ? (active ? 0xFF5050E0u : 0xFF505080u) : active ? 0x5080FFE0u : 0x5080FF80u;
                    s.rects.push_back({cx - arm, cy - thin, cx + arm, cy + thin, col, true});
                    s.rects.push_back({cx - thin, cy - arm, cx + thin, cy + arm, col, true});
                }
            }
            {
                MapText t;
                t.x = float(r.left), t.y = float(r.top), t.text = widen(ed.locationName(i)), t.dim = !active;
                if (app.locationWrap)
                    t.w = std::max(1, int(float(r.right - r.left) * app.zoom) - 2 * scale(3)), t.h = std::max(1, int(float(r.bottom - r.top) * app.zoom) - 2 * scale(3));
                gMapTexts.push_back(std::move(t));
            }
            if (main)  // (the edges of the selected one resize)
                for (int c = 0; c < 4; ++c) {
                    float hx = (c & 1) ? float(r.right) : float(r.left), hy = (c & 2) ? float(r.bottom) : float(r.top);
                    float h = 4 / app.zoom;
                    s.rects.push_back({hx - h, hy - h, hx + h, hy + h, 0xFFD040FFu, true});
                }
        }
        if (app.drag == Drag::BoxSelect)
            s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectLine(), false, 1, true}),
                s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectFill(), true, 1, true});
        if (active && app.pastingItems) {  // the copy being pasted, where a click puts it
            int dx, dy;
            locationPasteShift(app, wx, wy, dx, dy);
            for (const auto& c : app.locationClip)
                outline(s, {c.rect.left + dx, c.rect.top + dy, c.rect.right + dx, c.rect.bottom + dy}, 0x40FF40FFu, 2);
        }
        if (app.drag == Drag::LocCreate)  // Shift: it is made inverted (red)
            outline(s, previewLocationRect(wx, wy), shellShiftDown() ? 0xFF5050FFu : 0xFFD040FFu, 2);
    }

    // Selection boxes.
    // Selected units: the game's selection circle under the unit (the box where a unit has none).
    for (int i : ed.selection()) {
        if (!inView(units[i].x + moveDX, units[i].y + moveDY)) continue;
        int img, off;
        if (spritesFor(units[i]).selectionCircle(units[i].type, img, off)) {  // (the edited circle, or the game's: VIEW-72)
            // Where the unit is drawn: while dragging, its moved position snapped like the unit itself
            // (buildings to tile edges).
            Unit at = units[i];
            if (moveDX || moveDY) {
                at.x = uint16_t(std::clamp(int(std::lround(at.x + moveDX)), 0, ed.width() * 32 - 1));
                at.y = uint16_t(std::clamp(int(std::lround(at.y + moveDY)), 0, ed.height() * 32 - 1));
                if (at.type < ed.unitTypes().size()) snapToGrid(ed.unitTypes()[at.type], at.x, at.y);
            }
            render::SpriteDraw c;
            c.image = img;
            c.x = at.x, c.y = at.y + float(off);
            c.ground = true;
            if (at.type < ed.unitTypes().size()) c.low = render::SpriteDraw::lowLevel(ed.unitTypes()[at.type].elevation);
            s.sprites.push_back(c);
        } else {
            outline(s, ed.unitBox(units[i]), kOutlineSelect, 1.5f, moveDX, moveDY);
        }
    }

    if (!ed.looking()) terrainSelScene(s, wx, wy);  // Terrain selection (copy area)
    mapPickScene(s);  // a trigger value's pick: what a click selects, and the value now (core/map_pick.inc)

    addPsiPower(s);  // View > Display > Psi power (core/psi_power.inc)
    addUnitHitboxes(s);  // View > Display > Unit collision boxes (core/unit_hitboxes.inc)
    addResourceZones(s);  // View > Display > Invalid resource depot, node (core/resource_zones.inc)
    addFogLayer(s);  // View > Display > Fog of war (core/fog_layer.inc)
    addUnitWarnings(s, moveDX, moveDY);  // View > Map content > Unit warnings (core/unit_warnings.inc)
    if (ed.looking()) return s;  // (an earlier state: no tool works on it)
    // (they follow a unit being moved; a followed person's selected units have them in place of the user's: core/others_tools.inc)
    if (const std::vector<int> theirs = gRangeKinds ? othersSelection(ed) : std::vector<int>(); !theirs.empty()) rangesScene(s, 0, 0, &theirs);
    else if (gRangeKinds && app.mode == Mode::Units) rangesScene(s, moveDX, moveDY);
    addOthersTools(s);

    // Symmetry axes.
    if (const int mm = ed.mirrors(); mm || ed.turns() > 1 || ed.copyOptions().opposite) {
        const float W = ed.width() * 32.0f, H = ed.height() * 32.0f, t = 1.5f / app.zoom;
        const size_t firstLine = s.rects.size();
        const auto anchors = ed.symmetryAnchors();
        const int hovered = app.drag == Drag::SymmetryCenter ? gSymmetryDragged
                            : app.mouseIn && app.drag == Drag::None ? symmetryHandleIndex(app, app.mouseX, app.mouseY) : -1;
        // A dragged anchor on another one: they merge when the mouse button is released (green: the handle shows it).
        const bool merging = app.drag == Drag::SymmetryCenter && hovered >= 0 && hovered < int(anchors.size()) &&
                             std::count(anchors.begin(), anchors.end(), anchors[size_t(hovered)]) > 1;
        static const auto unit = [] {  // (the ring's points: once)
            std::array<std::pair<float, float>, 25> p{};
            for (int k = 0; k <= 24; ++k) p[size_t(k)] = {std::cos(k * 6.2831853f / 24), std::sin(k * 6.2831853f / 24)};
            return p;
        }();
        for (int anchor = 0; anchor < int(anchors.size()); ++anchor) {
            const float cx = float(anchors[size_t(anchor)].first), cy = float(anchors[size_t(anchor)].second);  // (through the anchor)
            // The main anchor (0: the mouse is relative to it, the mirrors go round it): bright, with a filled center; the
            // others (they repeat its pattern): dim.
            const bool main = anchor == 0;
            const uint32_t c = main ? 0x80D0FFE0u : 0x80D0FF90u;
            auto vline = [&] { s.rects.push_back({cx - t, 0, cx + t, H, c, true}); };
            auto hline = [&] { s.rects.push_back({0, cy - t, W, cy + t, c, true}); };
            auto diag = [&](bool anti) {  // (one line, cut at the map's edges)
                const float f0 = std::max(-cx / W, anti ? (cy - H) / H : -cy / H), f1 = std::min((W - cx) / W, anti ? cy / H : (H - cy) / H);
                if (f0 >= f1) return;
                render::RectDraw l;
                l.x0 = cx + f0 * W, l.y0 = anti ? cy - f0 * H : cy + f0 * H, l.x1 = cx + f1 * W, l.y1 = anti ? cy - f1 * H : cy + f1 * H;
                l.rgba = c, l.thickness = 3, l.line = true;
                s.rects.push_back(l);
            };
            if (mm & Mirror::LeftRight) vline();
            if (mm & Mirror::TopBottom) hline();
            if (mm & Mirror::Diagonal) diag(false);
            if (mm & Mirror::AntiDiagonal) diag(true);
            auto slope = [&](float k) {  // (a 2:1 line through the anchor: y - cy = k (x - cx), cut at the map's edges)
                const float xt = cx - cy / k, xh = cx + (H - cy) / k;
                const float xa = std::max(0.0f, std::min(xt, xh)), xb = std::min(W, std::max(xt, xh));
                if (xa >= xb) return;
                render::RectDraw l;
                l.x0 = xa, l.y0 = cy + k * (xa - cx), l.x1 = xb, l.y1 = cy + k * (xb - cx);
                l.rgba = c, l.thickness = 3, l.line = true;
                s.rects.push_back(l);
            };
            if (mm & Mirror::IsoDiagonal) slope(0.5f);
            if (mm & Mirror::IsoAntiDiagonal) slope(-0.5f);
            auto line = [&](float x0, float y0, float x1, float y1, uint32_t rgba) {
                render::RectDraw l;
                l.x0 = x0, l.y0 = y0, l.x1 = x1, l.y1 = y1, l.rgba = rgba, l.thickness = 2, l.line = true;
                s.rects.push_back(l);
            };
            auto ring = [&](float r, uint32_t rgba) {
                for (size_t k = 0; k < 24; ++k)
                    line(cx + r * unit[k].first, cy + r * unit[k].second, cx + r * unit[k + 1].first, cy + r * unit[k + 1].second, rgba);
            };
            const bool handle = anchor == hovered;
            if (!handle) {  // each anchor: a cross with a small ring (with turns only, no axis shows where it is)
                const float r = float(scale(main ? 6 : 5)) / app.zoom, arm = float(scale(main ? 14 : 12)) / app.zoom;
                const uint32_t mark = main ? 0xD8EEFFFFu : 0x80D0FFB0u;
                ring(r, mark);
                line(cx - arm, cy, cx - r, cy, mark), line(cx + r, cy, cx + arm, cy, mark);
                line(cx, cy - arm, cx, cy - r, mark), line(cx, cy + r, cx, cy + arm, mark);
                if (main) {  // (its filled center)
                    const float d = float(scale(3)) / app.zoom;
                    s.rects.push_back({cx - d, cy - d, cx + d, cy + d, mark, true});
                }
            }
            // The center's handle: under the mouse (Terrain's Select tool) or while it is dragged: a ring and a cross.
            if (handle) {
                const float r = float(scale(10)) / app.zoom;
                const uint32_t hc = merging ? 0x60E060FFu : 0xFFD040FFu;
                ring(r, hc);
                line(cx - r * 0.6f, cy, cx + r * 0.6f, cy, hc), line(cx, cy - r * 0.6f, cx, cy + r * 0.6f, hc);
            }
        }
        // A dark edge along each of them, under them all: they stand out on light ground too (snow, ice, sand: feedback).
        const std::vector<render::RectDraw> lines(s.rects.begin() + std::ptrdiff_t(firstLine), s.rects.end());
        s.rects.resize(firstLine);
        for (render::RectDraw d : lines) {
            const float edge = 1.5f / app.zoom;
            if (d.line) d.thickness += 3;
            else d.x0 -= edge, d.y0 -= edge, d.x1 += edge, d.y1 += edge;
            d.rgba = 0x00183000u | std::min(0xB0u, d.rgba & 0xFFu);
            s.rects.push_back(d);
        }
        s.rects.insert(s.rects.end(), lines.begin(), lines.end());
    }

    areaMeasureScene(s);
    {  // Measure line's length: a name on the map, as the locations' names (core/area_measure.inc)
        MapText t;
        if (areaMeasureLineLabel(t.x, t.y, t.text)) gMapTexts.push_back(std::move(t));
    }
    remixRefScene(s);
    bool mapResizeOn();  // (Edit > Resize map: a mode of its own, no brush or ghost of a mode's tool)
    if (!app.mouseIn || mapResizeOn()) {  // (on a menu or a panel: the selected sprites and doodads keep their boxes, as the units do)
        if (app.mode == Mode::Sprites) {
            for (int i : app.selSprites)
                if (i >= 0 && i < int(ed.sprites().size())) outline(s, mapSpriteBox(ed, ed.sprites()[size_t(i)]), kOutlineSelect, 2);
        } else if (app.mode == Mode::Doodads && app.palette < 0) {
            for (int i : app.selDoodads)
                if (i >= 0 && i < int(ed.doodads().size())) {
                    const Doodad& sd = ed.doodads()[size_t(i)];
                    if (const DoodadType* t = ed.doodadTypes().find(sd.id)) {
                        const auto [tx, ty] = doodadTileOrigin(sd, t->width, t->height);  // (on the tile grid, as its tiles)
                        outline(s, {tx * 32, ty * 32, (tx + t->width) * 32, (ty + t->height) * 32}, kOutlineSelect, 2);
                    }
                }
        }
        return s;
    }
    if (app.pasting && ed.canPaste()) {
        // Ghost of the clipboard at the cursor; red where a unit could not be placed as is.
        for (const PasteGhostUnit& g : unitPasteGhost(wx, wy)) {
            addUnitSprites(s, g.unit, 0, 0, 0.7f, g.red);
            outline(s, ed.unitBox(g.unit), g.red ? 0xFF4040C0u : 0x40FF40C0u);
        }
        return s;
    }
    if (app.mode == Mode::Units) {
        // With a unit picked, the unit under the mouse does not matter: a click places there (it does not select).
        // (Not with Spray: it places random picks around the mouse, not this one in the middle; GitHub feedback #99.)
        if (app.palette >= 0 && !objectSprayOn() && !objectFillOn() && !objectEraseOn() && (app.drag == Drag::None || app.drag == Drag::PendingPlace || app.drag == Drag::PlaceStroke)) {
            // Ghost of the unit to place, with where correction would put it.
            const UnitType& t = ed.unitTypes()[uint16_t(app.palette)];
            float gx = wx, gy = wy;
            snapUnitPoint(gx, gy);
            uint16_t ux = uint16_t(std::clamp(gx, 0.0f, ed.width() * 32.0f - 1)), uy = uint16_t(std::clamp(gy, 0.0f, ed.height() * 32.0f - 1));
            snapToGrid(t, ux, uy);
            uint8_t who = (t.availability & UnitAvail::NonNeutral) ? uint8_t(app.playerOwner) : uint8_t(11);
            Unit u = makeUnit(t, who, ux, uy);
            const PlaceGhost& g = placeGhost(u, gx, gy);
            for (const Unit& m : g.copies) {
                addUnitSprites(s, m, 0, 0, 0.55f);
                outline(s, ed.unitBox(m), 0x40FF40C0u);
            }
            const bool ok = g.ok;
            if (g.fix) {
                Unit c = u;
                c.x = g.fix->first, c.y = g.fix->second;
                addUnitSprites(s, c, 0, 0, 0.55f);
                outline(s, ed.unitBox(c), 0x40FF40C0u);
                outline(s, ed.unitBox(u), 0xFF4040A0u);
                return s;
            }
            addUnitSprites(s, u, 0, 0, 0.55f);
            outline(s, ed.unitBox(u), ok ? 0x40FF40C0u : 0xFF4040C0u);
        }
        if (app.drag == Drag::BoxSelect)
            s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectLine(), false, 1, true}),
                s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectFill(), true, 1, true});
    } else if (app.mode == Mode::Sprites) {
        // The selected sprites (where a drag puts them); the copy being pasted; the box of a box selection.
        // Options > Sprites > Snap to the grid: a click (or a paste) goes on the grid lines, and so does a drag.
        int ddx = 0, ddy = 0;
        if (app.drag == Drag::MoveSprite && app.dragMoved) spriteDragDelta(wx, wy, ddx, ddy);
        const float cx = float(spriteSnapX(wx)), cy = float(spriteSnapY(wy));
        for (int i : app.selSprites)
            if (i >= 0 && i < int(ed.sprites().size())) {
                const MapSprite& sp = ed.sprites()[size_t(i)];
                Rect b = mapSpriteBox(ed, sp);  // the box of its picture
                outline(s, {b.left + ddx, b.top + ddy, b.right + ddx, b.bottom + ddy}, kOutlineSelect, 2);
            }
        // A sprite's picture where it would go: the picked one at the mouse, the copy being pasted, a dragged selection.
        auto ghost = [&](uint16_t id, uint16_t flags, float x, float y, uint8_t owner) {  // (flags: as in THG2)
            render::SpriteDraw d;
            d.image = sp.mapSpriteImage(id, !(flags & SpriteFlag::DrawAsSprite), ed.era(), d.frame, d.flip);
            if (d.image < 0) return;
            d.x = x, d.y = y, d.owner = drawOwner(owner), d.alpha = 0.6f, d.air = true;
            const MapSprite m{id, 0, 0, owner, 0, flags};
            if (spriteHasState(sp, m, d.image)) {  // (a door or a trap: open or closed, as it is on the map)
                SpriteSim sim(sp, d.image, 0, 0, 1, ed.tileset().era);
                playToRest(sim, spriteShowsOff(m) ? kAnimDisable : kAnimEnabled);
                if (!sim.draws().empty()) return addSimSprites(s, sim, d, &sp);
            }
            addImage(s, d, &sp);
        };
        if (app.palette >= 0 && !app.pastingItems && !objectSprayOn() && !objectFillOn() && !objectEraseOn()) {
            ghost(spriteValueId(app.palette), spriteValueFlags(app.palette), cx, cy, uint8_t(app.playerOwner));
            // The mirror images and turned copies, where a click would put them too.
            const auto copies = ed.symmetricPoints(int(cx), int(cy));
            for (size_t k = 1; k < copies.size(); ++k) {
                ghost(spriteValueId(app.palette), spriteValueFlags(app.palette), float(copies[k].first), float(copies[k].second), uint8_t(app.playerOwner));
                outline(s, {copies[k].first - 12, copies[k].second - 12, copies[k].first + 12, copies[k].second + 12}, 0x40FF40C0u, 1);
            }
        }
        if (app.drag == Drag::MoveSprite && app.dragMoved)
            for (int i : app.selSprites)
                if (i >= 0 && i < int(ed.sprites().size())) {
                    const MapSprite& sp = ed.sprites()[size_t(i)];
                    ghost(sp.id, sp.flags, float(sp.x + ddx), float(sp.y + ddy), sp.owner);
                }
        if (app.pastingItems) {  // the paste and its symmetry copies, where a click puts them
            std::vector<Editor::ItemAt> items = app.spriteClip;
            for (auto& it : items) it.x += int(cx), it.y += int(cy);
            for (const auto& it : ed.symmetricItems(items)) {
                ghost(it.id, it.flags, float(it.x), float(it.y), it.owner);
                outline(s, {it.x - 12, it.y - 12, it.x + 12, it.y + 12}, 0x40FF40C0u, 1);
            }
        }
        if (app.drag == Drag::BoxSelect)
            s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectLine(), false, 1, true}),
                s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectFill(), true, 1, true});
        if (app.palette >= 0 && !objectEraseOn()) {  // where a click puts the picked sprite
            outline(s, {int(cx) - 12, int(cy) - 12, int(cx) + 12, int(cy) + 12}, 0x40FF40C0u, 1);
        }
    } else if (app.mode == Mode::Doodads && app.palette < 0) {
        // The selected doodads, where a drag puts them (green fits, red does not); the copy being pasted; the box.
        auto ghost = [&](uint16_t id, int x, int y, const std::vector<int>& without) {
            if (const DoodadType* t = ed.doodadTypes().find(id)) {
                int tx, ty;
                ed.doodadOrigin(*t, x, y, tx, ty);
                // (the doodad's own tiles where it goes, as the doodad palette's preview shows them)
                for (int r0 = 0; r0 < t->height; ++r0) {
                    const size_t g = size_t(t->firstGroup) + r0;
                    if (g >= ed.tileset().groups.size()) break;
                    for (int c = 0; c < t->width; ++c)
                        if (ed.tileset().groups[g].megatiles[size_t(c)] && tx + c >= 0 && ty + r0 >= 0 && tx + c < ed.width() && ty + r0 < ed.height())
                            ghostTiles.push_back({(ty + r0) * ed.width() + tx + c, uint16_t(g << 4 | c)});
                }
                doodadFitTint(s, ed, *t, tx, ty, ed.doodadCellsFit(*t, tx, ty, placeDoodadsCheck(app), without));
            }
        };
        for (int i : app.selDoodads)
            if (i >= 0 && i < int(ed.doodads().size())) {
                const Doodad& sd = ed.doodads()[size_t(i)];
                if (const DoodadType* t = ed.doodadTypes().find(sd.id)) {
                    const auto [tx, ty] = doodadTileOrigin(sd, t->width, t->height);  // (on the tile grid, as its tiles)
                    outline(s, {tx * 32, ty * 32, (tx + t->width) * 32, (ty + t->height) * 32}, kOutlineSelect, 2);
                }
                if (app.drag == Drag::MoveDoodad && app.dragMoved) ghost(sd.id, int(sd.x) + int(wx - app.dragWX), int(sd.y) + int(wy - app.dragWY), app.selDoodads);
            }
        if (app.pastingItems)
            for (Editor::ItemAt it : ed.symmetricItems([&] {  // the paste and its symmetry copies, where a click puts them
                     std::vector<Editor::ItemAt> items = app.doodadClip;
                     for (auto& i : items) i.x += int(wx), i.y += int(wy);
                     return items;
                 }(), true))
                ghost(it.id, it.x, it.y, {});
        if (app.drag == Drag::BoxSelect)
            s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectLine(), false, 1, true}),
                s.rects.push_back({app.dragWX, app.dragWY, wx, wy, boxSelectFill(), true, 1, true});
    } else if (app.mode == Mode::Doodads && app.palette >= 0 && !objectSprayOn() && !objectFillOn() && !objectEraseOn()) {
        if (const DoodadType* d = ed.doodadTypes().find(uint16_t(app.palette))) {
            int tx, ty;
            ed.doodadOrigin(*d, int(wx), int(wy), tx, ty);
            Rect r{tx * 32, ty * 32, (tx + d->width) * 32, (ty + d->height) * 32};
            const std::vector<uint8_t> cells = ed.doodadCellsFit(*d, tx, ty, placeDoodadsCheck(app));  // as a click places
            const bool ok = std::all_of(cells.begin(), cells.end(), [](uint8_t f) { return f != 0; });
            // The doodad's own tiles where it would go (in the terrain pass), its overlay sprite, then the fit tint on top.
            auto ghost = [&](const DoodadType* d, int gx, int gy, const std::vector<uint8_t>& fits) {
                const Rect gr{gx * 32, gy * 32, (gx + d->width) * 32, (gy + d->height) * 32};
                for (int r0 = 0; r0 < d->height; ++r0) {
                    const size_t g = size_t(d->firstGroup) + r0;
                    if (g >= ed.tileset().groups.size()) break;
                    for (int c = 0; c < d->width; ++c)
                        if (ed.tileset().groups[g].megatiles[size_t(c)] && gx + c >= 0 && gy + r0 >= 0 && gx + c < ed.width() && gy + r0 < ed.height())
                            ghostTiles.push_back({(gy + r0) * ed.width() + gx + c, uint16_t(g << 4 | c)});
                }
                doodadFitTint(s, ed, *d, gx, gy, fits);
                if (d->overlaySprite) {
                    render::SpriteDraw g;
                    g.image = sp.mapSpriteImage(d->overlaySprite, d->overlayUnit, ed.era(), g.frame, g.flip);
                    g.x = gr.left + d->width * 16.0f, g.y = gr.top + d->height * 16.0f;
                    g.alpha = 0.6f;
                    s.sprites.push_back(g);
                }
            };
            ghost(d, tx, ty, cells);
            // The mirror images and turned copies, as a click places them: none when the doodad itself would not be placed;
            // each one is left out where it overlaps another doodad, or a doodad placed before it, or does not fit.
            if (ok) {
                std::vector<Rect> taken{r};
                const auto copies = ed.doodadCopies(uint16_t(app.palette), int(wx), int(wy));
                for (size_t k = 1; k < copies.size(); ++k) {
                    const DoodadType* d = ed.doodadTypes().find(copies[k].id);  // (a mirror image: the one that faces the other way)
                    int cx, cy;
                    ed.doodadOrigin(*d, copies[k].x, copies[k].y, cx, cy);
                    if (ed.doodadOverlaps(*d, cx, cy) || !doodadFits(ed.chk(), *d, cx, cy, placeDoodadsCheck(app))) continue;
                    const Rect cr{cx * 32, cy * 32, (cx + d->width) * 32, (cy + d->height) * 32};
                    bool clash = false;
                    for (const Rect& o : taken) clash = clash || (cr.left < o.right && o.left < cr.right && cr.top < o.bottom && o.top < cr.bottom);
                    if (clash) continue;
                    ghost(d, cx, cy, std::vector<uint8_t>(cells.size(), 1));  // (only copies that fit)
                    taken.push_back(cr);
                }
            }
        }
    } else if (terrainEditBlockedAt(app, wx, wy)) {  // (off the map: no brush; the cursor says No: map_input.inc)
    } else if (fogToolOn()) {  // (the Fog of war tool)
        fogScene(s, wx, wy);
    } else if (remixToolOn()) {  // (the Remix brush and fill)
        remixScene(s, wx, wy);
    } else if (app.mode == Mode::Terrain && app.drag == Drag::TerrainMove && app.hasTerrainSel) {
        terrainMoveScene(s);
    } else if (app.mode == Mode::Terrain && shapeOn()) {
        shapeScene(s);
    } else if (app.mode == Mode::Terrain && currentTool() == TRamp) {  // Ramp: the ramp that a click places, and the brush (red: none fits there)
        rampHoverUpdate(wx, wy);
        ghostTiles = gRampHover.ghost;
        for (const auto& [x, y] : gRampHover.red) s.rects.push_back({x * 32.f, y * 32.f, x * 32.f + 32, y * 32.f + 32, 0xE0303058u, true});
        diamondOutline(s, rampBrushCorners({int(wx), int(wy)}), gRampHover.fits ? 0xFFFFFFF0u : 0xFF6060F0u);
    } else if (app.mode == Mode::Terrain && currentTool() == TBridge) {  // Bridge: the brush, a diamond (any kind of terrain)
        diamondOutline(s, rampBrushCorners({int(wx), int(wy)}), 0xFFFFFFF0u);
    } else if (app.mode == Mode::Terrain && currentTool() == TErase && !app.terrainRect) {  // Erase: the isometric brush's diamonds (any kind), in red
        diamondOutlines(s, ed.symmetricBrushCornerSets(int(wx), int(wy), currentBrush()), true);
    } else if (app.mode == Mode::Terrain && app.terrainRect) {
        tilesScene(s, wx, wy);
    } else if (app.mode == Mode::Terrain && currentTool() == TSelect) {
        if (app.terrainPasting && ed.hasTerrainClipboard()) {
            const auto sets = ed.terrainPasteCornerSets(int(wx), int(wy), Editor::PasteAt::Middle);  // (centered on the mouse, as each copy on its point)
            // (the pasted terrain itself, as the map would have it: the paste on a copy of the map, its changed tiles
            // over the terrain; made again only when the paste's place, the map or the copy changes; GitHub #238)
            // The key: the map and its change, the copy (each copy and turn: gTerrainCopyRevision), the paste's places
            // (also the mirrors'), Correction. A large map's paste is made at most every 2 times its last time (as the
            // shapes' preview), the last one when the mouse rests.
            extern uint64_t gTerrainCopyRevision;  // (map_edit_commands.inc)
            struct PasteGhost {
                std::vector<int64_t> key;
                std::vector<std::pair<int, uint16_t>> cells;
                double cost = 0;
                std::chrono::steady_clock::time_point last{};
            };
            static PasteGhost g;
            std::vector<int64_t> key = {int64_t(reinterpret_cast<uintptr_t>(&ed)), int64_t(ed.revision()), int64_t(gTerrainCopyRevision), int64_t(app.correction)};
            for (const auto& set : sets) {
                key.push_back(int64_t(set.size()));
                if (!set.empty()) key.push_back(set.front().first), key.push_back(set.front().second);
            }
            const auto now = std::chrono::steady_clock::now();
            const bool soon = g.cost > 12 && std::chrono::duration<double, std::milli>(now - g.last).count() < 2 * g.cost;
            if (g.key != key && soon) appState().dirty = true;  // (again on a later frame)
            else if (g.key != key) {
                g.key = std::move(key), g.cells.clear();
                Editor& copy = shapeCopy(ed.gameData());
                std::string error;
                if (copy.openChk(ed.chk(), error)) {
                    shapeCopySettings(copy, ed);
                    copy.copySeed(ed);  // (the click gives the same tiles)
                    copy.setTerrainCopies(ed.terrainCopies());
                    copy.pasteTerrain(int(wx), int(wy), app.correction, Editor::PasteAt::Middle);
                    const std::vector<uint16_t>&a = ed.terrain().tiles, &c = copy.terrain().tiles;
                    if (a.size() == c.size())
                        for (size_t i = 0; i < a.size(); ++i)
                            if (a[i] != c[i]) g.cells.push_back({int(i), c[i]});
                }
                g.last = std::chrono::steady_clock::now();
                g.cost = std::chrono::duration<double, std::milli>(g.last - now).count();
            }
            ghostTiles = g.cells;
            diamondOutlines(s, sets, false);  // (the paste white, each copy grey: they had none)
        }
    } else if (app.mode == Mode::Terrain && (app.palette > 0 || (currentTool() == TJumble && !app.terrainRect))) {  // (Jumble: no pick)
        // Brush footprint as diamonds: the outline of the diamonds whose four corners the brush sets, at
        // every symmetric position. A half-size brush sets a single corner; it shows a half diamond.
        if (currentTool() == TBrush || currentTool() == TSpray || isStrokeShape(currentTool()) || currentTool() == TJumble) {
            diamondOutlines(s, ed.symmetricBrushCornerSets(int(wx), int(wy), currentBrush()), false);
            // The Square and the Circle: their own shape too (a thin line, as IsomGrid::brushCorners measures it: half
            // extents of size x 64 and height x 32 pixels), round the diamonds that they paint.
            const Brush b = currentBrush();
            if (b.shape != Brush::Diamond && !b.starEdit()) {
                const float hw = std::max(0.5f, float(b.size)) * 64, hh = std::max(0.5f, float(b.height())) * 32;
                uint32_t rgba = 0;
                auto line = [&](float x0, float y0, float x1, float y1) {
                    render::RectDraw l;
                    l.x0 = x0, l.y0 = y0, l.x1 = x1, l.y1 = y1, l.rgba = rgba, l.thickness = 1, l.line = true;
                    s.rects.push_back(l);
                };
                const auto places = ed.terrainSymmetricPoints(int(wx), int(wy), b);
                for (size_t k = places.size(); k-- > 0;) {  // (the copies first, the brush over them)
                    const auto [px, py] = places[k];
                    rgba = (outlineColor(k != 0, false) & 0xFFFFFF00u) | 0xA0u;  // (thinner and fainter than the diamonds)
                    if (b.shape == Brush::Square) {
                        line(px - hw, py - hh, px + hw, py - hh), line(px + hw, py - hh, px + hw, py + hh);
                        line(px + hw, py + hh, px - hw, py + hh), line(px - hw, py + hh, px - hw, py - hh);
                        continue;
                    }
                    const int n = std::clamp(int(6.2831853f * std::max(hw, hh) * app.zoom / 4), 24, 360);  // (about 4 screen pixels a part)
                    for (int j = 0; j < n; ++j) {
                        const float a0 = j * 6.2831853f / n, a1 = (j + 1) * 6.2831853f / n;
                        line(px + hw * std::cos(a0), py + hh * std::sin(a0), px + hw * std::cos(a1), py + hh * std::sin(a1));
                    }
                }
            }
        }
    }
    if (objectSprayOn() || objectEraseOn()) {
        // Spray (white) or Erase (red) area: a circle, a line 1 pixel wide (short straight parts, about 4 screen pixels
        // each); the copies' grey (Erase: a duller red), the brush's over them.
        const float r = float(sprayRadius());
        const int n = std::clamp(int(6.2831853f * r * app.zoom / 4), 24, 360);
        const auto places = ed.symmetricPoints(int(wx), int(wy));
        for (size_t c = places.size(); c-- > 0;)
            for (int k = 0; k < n; ++k) {
                const auto [px, py] = places[c];
                const float a0 = k * 6.2831853f / n, a1 = (k + 1) * 6.2831853f / n;
                render::RectDraw l;
                l.x0 = px + r * std::cos(a0), l.y0 = py + r * std::sin(a0), l.x1 = px + r * std::cos(a1), l.y1 = py + r * std::sin(a1);
                l.rgba = outlineColor(c != 0, objectEraseOn()), l.thickness = 1, l.line = true;
                s.rects.push_back(l);
            }
    }
    return s;
}

// The game's console for View > In-game view, of the race of the player that new units go to (Terran when the map leaves the
// race open), read from the user's own StarCraft:
//   HD graphics: HD2\game\consoles\<race>\console_left.DDS, console_right.DDS and console_center.DDS, 2 picture pixels for each
//                game pixel: at the left side, at the right side, and between them over both.
//   SD graphics: SD\game\tconsole.DDS (pconsole, zconsole), 640 wide.
//   An install from before Remastered: game\tconsole.pcx, 640 x 480, color 0 is see-through.
//   A Cosmonarchy map: the mod's game\tconsole_ws.pcx (also aconsole_ws of Askosi and bconsole_ws of Bloodsummon), 1920 wide,
//                2 picture pixels for each game pixel, color 0 is see-through.
// All stand on the bottom of the game's screen.
struct GameConsole {
    static constexpr int kW = 640, kH = 480, kTop = 280;  // the .pcx picture; its rows from kTop on (no console is higher)
    static constexpr int kModW = 1920;                    // the mod's picture
    static constexpr float kCenterX = 253;                // console_center's left side on the wide screen (game pixels)
    const GameData* data = nullptr;
    char race = 0;
    bool wide = false, mod = false;   // what it was read for: HD graphics, a Cosmonarchy map
    std::vector<draw::Bitmap> parts;  // none: the install has no console; 1: the 640-wide picture or the mod's; 3: left, right, center (HD)
};
inline GameConsole gGameConsole;
void releaseGameConsole() { gGameConsole = GameConsole(); }
// RGBA with straight alpha as a Bitmap (premultiplied).
draw::Bitmap gameConsoleBitmap(const std::vector<uint8_t>& rgba, int w, int h) {
    draw::Bitmap b;
    b.resize(w, h);
    uint32_t* out = b.pixels();
    for (size_t i = 0, n = size_t(w) * size_t(h); i < n; ++i) {
        const uint8_t* c = &rgba[i * 4];
        const uint32_t a = c[3];
        out[i] = uint32_t(c[0]) * a / 255 | uint32_t(c[1]) * a / 255 << 8 | uint32_t(c[2]) * a / 255 << 16 | a << 24;
    }
    b.changed();
    return b;
}
// The mod's picture `name` (indexes and palette) from its first row with a color on. A hole that the map cannot be seen
// through in the game (the portrait's, which the game draws in) is black: only color 0 that reaches the top is see-through.
draw::Bitmap gameConsoleModPicture(const std::vector<uint8_t>& px, const std::array<uint8_t, 768>& pal, int w, int h) {
    const size_t first = size_t(std::find_if(px.begin(), px.end(), [](uint8_t v) { return v != 0; }) - px.begin()) / size_t(w);
    const int rows = h - int(first);
    if (rows <= 0) return {};
    const uint8_t* at = px.data() + first * size_t(w);
    std::vector<uint8_t> open(size_t(w) * size_t(rows), 0);
    std::vector<int> todo;
    auto visit = [&](int i) {
        if (!at[i] && !open[size_t(i)]) open[size_t(i)] = 1, todo.push_back(i);
    };
    for (int x = 0; x < w; ++x) visit(x);
    while (!todo.empty()) {
        const int i = todo.back(), x = i % w;
        todo.pop_back();
        if (x > 0) visit(i - 1);
        if (x + 1 < w) visit(i + 1);
        if (i >= w) visit(i - w);
        if (i + w < w * rows) visit(i + w);
    }
    std::vector<uint8_t> rgba(open.size() * 4);
    for (size_t i = 0; i < open.size(); ++i) {
        if (at[i]) std::copy_n(&pal[size_t(at[i]) * 3], 3, &rgba[i * 4]);
        rgba[i * 4 + 3] = open[i] ? 0 : 255;
    }
    return gameConsoleBitmap(rgba, w, rows);
}
// The parts of the console of now, read once for each race and SD or HD graphics.
std::vector<draw::Bitmap>& gameConsoleParts() {
    const AppState& app = shellState();
    GameConsole& g = gGameConsole;
    static const bool releases = (mapCacheReleases().push_back(releaseGameConsole), true);
    (void)releases;
    if (!app.ed || !app.ed->isOpen()) {
        g = GameConsole();
        return g.parts;
    }
    const Editor::Race side = app.ed->player(std::clamp(app.playerOwner, 0, 11)).race;
    const bool mod = cmbwMode(), wide = app.quality != GraphicsQuality::SD;
    const char race = side == Editor::Race::Zerg ? 'z' : side == Editor::Race::Protoss ? 'p' : mod && int(side) == 69 ? 'a' : mod && int(side) == 70 ? 'b' : 't';
    if (g.data == &app.ed->gameData() && g.race == race && g.wide == wide && g.mod == mod) return g.parts;
    g.data = &app.ed->gameData(), g.race = race, g.wide = wide, g.mod = mod;
    g.parts.clear();
    std::vector<uint8_t> file, px;
    std::string err;
    auto dds = [&](const std::string& name) {
        if (!g.data->readFile(name, file, err)) return false;
        stardraft::DdsTexture t;
        if (t.parse(file) && t.width > 0 && t.height > 0) {
            stardraft::decodeDds(t, 0, 0, t.width, t.height, px);
            g.parts.push_back(gameConsoleBitmap(px, t.width, t.height));
            return true;
        }
        // (the SD pictures are not compressed: 32 bits for each pixel, red in the lowest byte)
        auto u32 = [&](size_t at) { return uint32_t(file[at]) | uint32_t(file[at + 1]) << 8 | uint32_t(file[at + 2]) << 16 | uint32_t(file[at + 3]) << 24; };
        if (file.size() < 128 || std::memcmp(file.data(), "DDS ", 4) != 0 || u32(84) != 0 || u32(88) != 32 || u32(92) != 0xFF) return false;
        const uint32_t h = u32(12), w = u32(16);
        if (!w || !h || w > 4096 || h > 4096 || file.size() < 128 + size_t(w) * h * 4) return false;
        px.assign(file.begin() + 128, file.begin() + 128 + ptrdiff_t(size_t(w) * h * 4));
        g.parts.push_back(gameConsoleBitmap(px, int(w), int(h)));
        return true;
    };
    std::array<uint8_t, 768> pal{};
    int w = 0, h = 0;
    if (mod) {  // (no other picture fits the mod's screen)
        if (g.data->readFile(std::string("game\\") + race + "console_ws.pcx", file, err) && stardraft::cmbw::decodePcx8(file, w, h, px, pal) && w == GameConsole::kModW)
            if (draw::Bitmap b = gameConsoleModPicture(px, pal, w, h); b.width() > 0) g.parts.push_back(std::move(b));
        return g.parts;
    }
    if (wide) {
        const std::string dir = std::string("HD2\\game\\consoles\\") + (race == 'z' ? "zerg" : race == 'p' ? "protoss" : "terran") + "\\console_";
        if (dds(dir + "left.DDS") && dds(dir + "right.DDS") && dds(dir + "center.DDS")) return g.parts;
        g.parts.clear();
    }
    if (dds(std::string("SD\\game\\") + race + "console.DDS")) {
        if (g.parts[0].width() == GameConsole::kW) return g.parts;
        g.parts.clear();
    }
    if (g.data->readFile(std::string("game\\") + race + "console.pcx", file, err) && stardraft::cmbw::decodePcx8(file, w, h, px, pal) &&
        w == GameConsole::kW && h == GameConsole::kH) {
        std::vector<uint8_t> rgba;
        rgba.reserve((px.size() - size_t(GameConsole::kTop) * size_t(w)) * 4);
        for (size_t i = size_t(GameConsole::kTop) * size_t(w); i < px.size(); ++i) {
            const uint8_t* c = &pal[size_t(px[i]) * 3];
            rgba.insert(rgba.end(), {c[0], c[1], c[2], uint8_t(px[i] ? 255 : 0)});
        }
        g.parts.push_back(gameConsoleBitmap(rgba, w, h - GameConsole::kTop));
    }
    return g.parts;
}
// The console on the map view `view`, over the map and its names. The 640-wide picture on a wide screen (HD graphics, an
// install with no HD console): the minimap's part at the left side, the portrait and the command card at the right, and the
// part between them wider.
void gameConsolePaint(draw::Canvas& c, draw::Rect view) {
    const AppState& app = shellState();
    const int vw = view.right - view.left, vh = view.bottom - view.top;
    if (!app.gameView || vw <= 0 || vh <= 0 || app.zoom <= 0) return;
    std::vector<draw::Bitmap>& parts = gameConsoleParts();
    if (parts.empty()) return;  // (gameViewScene draws the plain blocks)
    const float z = app.zoom, gw = gameViewW(app), gh = gameViewH();
    const float fx0 = std::floor((vw - gw * z) / 2), fy0 = std::floor((vh - gh * z) / 2);
    c.pushClip({view.left + int(fx0), view.top + int(fy0), view.left + int(std::floor(fx0 + gw * z)), view.top + int(std::floor(fy0 + gh * z))});
    // Columns sx0..sx1 of `b` at the game's x0..x1; `h` game pixels high.
    auto put = [&](draw::Bitmap& b, int sx0, int sx1, float x0, float x1, float h) {
        const draw::Rect to{view.left + int(std::floor(fx0 + x0 * z)), view.top + int(std::floor(fy0 + (gh - h) * z)),
                            view.left + int(std::floor(fx0 + x1 * z)), view.top + int(std::floor(fy0 + gh * z))};
        if (to.right > to.left && to.bottom > to.top) c.bitmap(b, {sx0, 0, sx1, b.height()}, to, true);
    };
    if (parts.size() == 3) {
        const float w[3] = {parts[0].width() / 2.0f, parts[1].width() / 2.0f, parts[2].width() / 2.0f};
        const float x[3] = {0, gw - w[1], GameConsole::kCenterX};
        for (int i = 0; i < 3; ++i) put(parts[size_t(i)], 0, parts[size_t(i)].width(), x[i], x[i] + w[i], parts[size_t(i)].height() / 2.0f);
    } else if (parts[0].width() == GameConsole::kModW) {
        put(parts[0], 0, GameConsole::kModW, 0, gw, parts[0].height() / 2.0f);
    } else {
        const int cut[4] = {0, 160, 400, GameConsole::kW};
        const float at[4] = {0, 160, gw - float(GameConsole::kW - 400), gw};
        for (int i = 0; i < 3; ++i) put(parts[0], cut[i], cut[i + 1], at[i], at[i + 1], float(parts[0].height()));
    }
    c.popClip();
}

// View > In-game view: the game's screen at the middle of the view (vw x vh pixels), black bars on the rest (a
// letterbox), and the game's console on its bottom part (its picture: gameConsolePaint, over the map's names). The map's labels do not show on the bars.
void gameViewScene(render::Scene& s, int vw, int vh) {
    const AppState& app = shellState();
    if (!app.gameView || vw <= 0 || vh <= 0 || app.zoom <= 0) return;
    {
        const float fw = gameViewW(app) * app.zoom, fh = gameViewH() * app.zoom;
        const float fx0 = std::floor((vw - fw) / 2), fy0 = std::floor((vh - fh) / 2), fx1 = fx0 + fw, fy1 = fy0 + fh;
        const float W = float(vw), H = float(vh);
        if (fy0 > 0) s.rects.push_back({0, 0, W, fy0, 0x000000FFu, true, 1, false});
        if (fy1 < H) s.rects.push_back({0, fy1, W, H, 0x000000FFu, true, 1, false});
        if (fx0 > 0) s.rects.push_back({0, std::max(fy0, 0.0f), fx0, std::min(fy1, H), 0x000000FFu, true, 1, false});
        if (fx1 < W) s.rects.push_back({fx1, std::max(fy0, 0.0f), W, std::min(fy1, H), 0x000000FFu, true, 1, false});
        // With no picture of the console in the install: three blocks on the bottom of the screen (game pixels of 640 x 480; with HD graphics
        // the left and right blocks stay at the sides): the minimap, the unit's data, the command card. The same for
        // the three races.
        if (gameConsoleParts().empty()) {
            const float z = app.zoom, gw = gameViewW(app), down = gameViewH() - 480;
            const float blocks[3][3] = {{0, 150, 316 + down}, {150, gw - 170, 375 + down}, {gw - 170, gw, 335 + down}};  // x0, x1, top
            for (const auto& b : blocks) {
                const float x0 = std::floor(fx0 + b[0] * z), x1 = std::floor(fx0 + b[1] * z), y0 = std::floor(fy0 + b[2] * z);
                s.rects.push_back({x0, y0, x1, fy1, 0x14161AF0u, true, 1, false});
            }
            const float xs[4] = {fx0, std::floor(fx0 + 150 * z), std::floor(fx0 + (gw - 170) * z), fx1};
            const float ys[3] = {std::floor(fy0 + blocks[0][2] * z), std::floor(fy0 + blocks[1][2] * z), std::floor(fy0 + blocks[2][2] * z)};
            for (int i = 0; i < 3; ++i) s.rects.push_back({xs[i], ys[i], xs[i + 1], ys[i] + 1, 0xFFFFFF60u, true, 1, false});
            for (int i = 1; i < 3; ++i) s.rects.push_back({xs[i], std::min(ys[i - 1], ys[i]), xs[i] + 1, std::max(ys[i - 1], ys[i]), 0xFFFFFF60u, true, 1, false});
        }
        s.rects.push_back({fx0, fy0, fx1, fy1, 0xFFFFFF60u, false, 1, false});
        s.texts.erase(std::remove_if(s.texts.begin(), s.texts.end(),
                                     [&](const render::TextDraw& t) {
                                         const float tx = t.world ? (t.x - app.camX) * app.zoom : t.x, ty = t.world ? (t.y - app.camY) * app.zoom : t.y;
                                         return tx < fx0 || tx > fx1 || ty < fy0 || ty > fy1;
                                     }),
                      s.texts.end());
    }
}

// The part of the map view `view` that View > In-game view shows (the game's screen); all of it when the option is off.
draw::Rect gameViewClip(draw::Rect view) {
    const AppState& app = shellState();
    const int vw = view.right - view.left, vh = view.bottom - view.top;
    if (!app.gameView || vw <= 0 || vh <= 0 || app.zoom <= 0) return view;
    const float fw = gameViewW(app) * app.zoom, fh = gameViewH() * app.zoom;
    const int fx0 = int(std::floor((vw - fw) / 2)), fy0 = int(std::floor((vh - fh) / 2));
    draw::Rect r = view;
    r.left = std::max(view.left, view.left + fx0), r.top = std::max(view.top, view.top + fy0);
    r.right = std::min(view.right, view.left + fx0 + int(fw)), r.bottom = std::min(view.bottom, view.top + fy0 + int(fh));
    return r;
}

// View > Show ranges of the selected units (GitHub feedback #109): around each selected unit (Units mode), its sight
// (the tiles it sees, yellow), and its target acquisition (orange) and weapons' ranges: ground (red) and air (blue), its
// turret's too; a detector's detection range (green dashes) and a Pylon's psi field (purple tiles). From units.dat and weapons.dat: the project's (with its edits) or the game's. A range counts from the
// unit's size box, as the game's.
void dataLoadForProject();
const DatTable* rangeTable(const std::string& name) {
    if (activeProject()) dataLoadForProject();  // the project's tables with their saved edits (once; then at once)
    const DataModel& data = dataState();
    if (data.project && data.project == activeProject())
        for (const auto& t : data.tables)
            if (t && t->schema().name == name) return t.get();
    if (const AppState& s = shellState(); s.ed && !activeProject())  // (a map with a mod: the mod's, with its new entries)
        if (const auto t = stardraft::mod_data::table(s.ed->gameData(), name)) return t.get();
    static std::map<std::string, std::unique_ptr<DatTable>> stock;
    auto& t = stock[name];
    if (!t) {
        const DatSchema* schema = DatSchema::find(name);
        auto loaded = std::make_unique<DatTable>();
        std::string err;
        if (!schema || !loaded->load(shellState().data, *schema, err)) return nullptr;
        t = std::move(loaded);
    }
    return t.get();
}
std::vector<bool> sightMask(int range, int& size);
// The entries that are there: not the ones that a mod's extended file keeps for "none" (DatTable::reserved).
bool rangeEntry(const DatTable& t, int e) {
    const auto [first, count] = t.reserved();
    return e >= 0 && e < t.schema().entries && (!count || e < first || e >= first + count);
}
// Whether the tables are others than the last time (a mod's: made again when its files changed, maybe at the same place).
bool rangeTablesNew(uint64_t& of) {
    const AppState& s = shellState();
    const uint64_t now = s.ed ? s.ed->gameData().generation() : 0;
    return std::exchange(of, now) != now;
}
// A unit's ranges in tiles, as the range overlay has them (rangesScene): sight, target acquisition, the ground and the
// air weapon's range (a turret's for a unit with one), and detection; "" when the tables are not there. For the status
// bar (selectionStatus).
std::wstring unitRangesText(const Unit& unit) {
    const int ut = unit.type;
    auto tiles = [](int px) {  // (a weapon's range in tiles: 32 pixels each, with one decimal where it is not whole)
        wchar_t b[16];
        if (px % 32 == 0) std::swprintf(b, 16, L"%d", px / 32);
        else std::swprintf(b, 16, L"%.1f", px / 32.0);
        return std::wstring(b);
    };
    if (modTab()) {  // (a Cosmonarchy tab: the mod's tables, and the height advantage of the tile the unit stands on)
        const Editor& ed = *shellState().ed;
        cmbw::UnitRanges mr;
        if (!cmbw::unitRanges(ed.gameData(), uint16_t(ut), mr)) return L"";
        const TerrainLayer& mtxm = ed.terrain();
        const int tx = unit.x / 32, ty = unit.y / 32;
        const size_t at = size_t(ty) * mtxm.width + tx;
        const int h = tx < mtxm.width && ty < mtxm.height && at < mtxm.tiles.size() ? cmbw::tileHeight(ed.tileset(), mtxm.tiles[at]) : 0;
        const int g = cmbw::cliffRange(mr.ground, h, mr.cliff), acq = mr.seek + (mr.cliff && h > 0 && mr.ground > 32 ? h : 0);
        std::wstring out;
        auto add = [&](const wchar_t* name, const std::wstring& v) { out += (out.empty() ? L"" : L", ") + std::wstring(tr(name)) + v; };
        if (mr.sight > 0) add(L"Sight ", std::to_wstring(mr.sight));
        if (g > 0) add(tr(L"Ground "), tiles(g) + (g != mr.ground ? L" (" + tiles(mr.ground) + L" + " + tiles(g - mr.ground) + L")" : L""));
        if (mr.air > 0) add(L"Air ", tiles(mr.air));
        if (acq > 0 && (g > 0 || mr.air > 0)) add(L"Acquisition ", std::to_wstring(acq));
        if (mr.flags & 0x8000u) add(L"Detection ", std::to_wstring((mr.flags & 1u) ? 7 : mr.sight));
        if (mr.cliff) add(L"Height ", std::to_wstring(h));
        return out;
    }
    const DatTable* units = rangeTable("units");
    const DatTable* weapons = rangeTable("weapons");
    if (!units || !weapons || !rangeEntry(*units, ut)) return L"";
    // (the fields by name once for the tables' schemas: the status bar asks each frame)
    static const DatSchema *unitsSchema = nullptr, *weaponsSchema = nullptr;
    static const DatField *sight = nullptr, *acqF = nullptr, *ground = nullptr, *air = nullptr, *sub = nullptr, *range = nullptr, *flags = nullptr;
    static uint64_t tablesOf = 0;
    if (rangeTablesNew(tablesOf) || unitsSchema != &units->schema() || weaponsSchema != &weapons->schema()) {
        unitsSchema = &units->schema(), weaponsSchema = &weapons->schema();
        sight = units->field("Sight Range"), acqF = units->field("Target Acquisition Range"), ground = units->field("Ground Weapon");
        air = units->field("Air Weapon"), sub = units->field("Subunit 1"), range = weapons->field("Maximum Range");
        flags = units->field("Special Ability Flags");
    }
    if (!sight || !acqF || !ground || !air || !sub || !range || !flags) return L"";
    auto weaponRange = [&](const DatField& f) {  // (pixels; as rangesScene's)
        int w = int(units->value(f, ut));
        const int turret = int(units->value(*sub, ut));
        if (!rangeEntry(*weapons, w) && rangeEntry(*units, turret)) w = int(units->value(f, turret));
        return rangeEntry(*weapons, w) ? int(weapons->value(*range, w)) : 0;
    };
    std::wstring out;
    auto add = [&](const wchar_t* name, const std::wstring& v) { out += (out.empty() ? L"" : L", ") + std::wstring(tr(name)) + v; };
    const int s = int(units->value(*sight, ut)), acq = int(units->value(*acqF, ut)), g = weaponRange(*ground), a = weaponRange(*air);
    if (s > 0) add(L"Sight ", std::to_wstring(s));
    if (g > 0) add(L"Ground ", tiles(g));
    if (a > 0) add(L"Air ", tiles(a));
    if (acq > 0 && (g > 0 || a > 0)) add(L"Acquisition ", std::to_wstring(acq));
    const uint32_t f = uint32_t(units->value(*flags, ut));
    if (f & 0x8000u) add(L"Detection ", std::to_wstring((f & 1u) ? 7 : s));
    return out;
}
// The ranges as the Data workspace draws them (widgetUnitRanges): the tiles the unit sees (its sight mask, on the map's
// tiles), and the target acquisition (orange), ground (red) and air (blue) ranges as the game measures them: from the
// unit's size box, grown by the game's distance shape (rangeShape). While the units move, the ranges move with them
// (dx, dy: the move so far).
void rangesScene(render::Scene& s, float dx, float dy, const std::vector<int>* of) {
    AppState& app = shellState();
    if (!app.ed) return;
    // (a Cosmonarchy tab reads the mod's tables, cmbw::unitRanges: the game's .dat tables need not load)
    const bool mod = modTab();
    const DatTable* units = mod ? nullptr : rangeTable("units");
    const DatTable* weapons = mod ? nullptr : rangeTable("weapons");
    if (!mod && (!units || !weapons)) return;
    // (the fields by name once for the tables' schemas: the map asks each frame)
    static const DatSchema *unitsSchema = nullptr, *weaponsSchema = nullptr;
    static const DatField *sight = nullptr, *acqF = nullptr, *ground = nullptr, *air = nullptr, *sub = nullptr, *range = nullptr, *sl = nullptr,
                          *su = nullptr, *sr = nullptr, *sd = nullptr, *flags = nullptr;
    static uint64_t tablesOf = 0;
    if (!mod && (rangeTablesNew(tablesOf) || unitsSchema != &units->schema() || weaponsSchema != &weapons->schema())) {
        unitsSchema = &units->schema(), weaponsSchema = &weapons->schema();
        sight = units->field("Sight Range"), acqF = units->field("Target Acquisition Range"), ground = units->field("Ground Weapon");
        air = units->field("Air Weapon"), sub = units->field("Subunit 1"), range = weapons->field("Maximum Range");
        sl = units->field("Unit Size Left"), su = units->field("Unit Size Up"), sr = units->field("Unit Size Right");
        sd = units->field("Unit Size Down"), flags = units->field("Special Ability Flags");
    }
    if (!mod && (!sight || !acqF || !ground || !air || !sub || !range || !sl || !su || !sr || !sd || !flags)) return;
    auto weaponRange = [&](int ut, const DatField& f) {
        int w = int(units->value(f, ut));
        const int turret = int(units->value(*sub, ut));
        if (!rangeEntry(*weapons, w) && rangeEntry(*units, turret)) w = int(units->value(f, turret));  // a turret's weapon
        return rangeEntry(*weapons, w) ? int(weapons->value(*range, w)) : 0;
    };
    Editor& ed = *app.ed;
    const auto& list = ed.units();
    const int mw = ed.width(), mh = ed.height();
    // A Cosmonarchy tab: the mod's tables (all its units), and its height advantage: a ground unit's ground weapon and
    // target acquisition reach further by the height of the tile it stands on (as against targets at height 0), so the
    // ranges grow and shrink as a unit is dragged over higher and lower ground.
    const TerrainLayer& mtxm = ed.terrain();
    auto heightAt = [&](int x, int y) {
        const int tx = x / 32, ty = y / 32;
        if (tx < 0 || ty < 0 || tx >= mtxm.width || ty >= mtxm.height || size_t(ty) * mtxm.width + tx >= mtxm.tiles.size()) return 0;
        return cmbw::tileHeight(ed.tileset(), mtxm.tiles[size_t(ty) * mtxm.width + tx]);
    };
    // The ranges of the selected units in the view (or near it: a range reaches into it), nearest its middle first; a
    // very big selection: the first 2000 of them.
    static std::vector<std::pair<float, int>> closest;  // (distance to the view's middle, the unit)
    closest.clear();
    {
        int vw, vh;
        viewSize(vw, vh);
        const float x0 = app.camX, y0 = app.camY, x1 = x0 + float(vw) / app.zoom, y1 = y0 + float(vh) / app.zoom, reach = 20 * 32.0f;
        const float mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
        for (int i : of ? *of : ed.selection()) {
            if (i < 0 || i >= int(list.size())) continue;
            const float x = list[size_t(i)].x + dx, y = list[size_t(i)].y + dy;
            if (x < x0 - reach || x > x1 + reach || y < y0 - reach || y > y1 + reach) continue;
            closest.push_back({(x - mx) * (x - mx) + (y - my) * (y - my), i});
        }
        std::sort(closest.begin(), closest.end());
        if (closest.size() > 2000) closest.resize(2000);
    }
    // Each unit's values for the overlay (each kind only when it shows: gRangeKinds). The same values as the last
    // frame's (and the same kinds, zoom and map size): the last frame's lines and tiles again.
    struct Item {
        int cx, cy, sight, acq, g, a, detect, l, t, r, b;
        bool pylon;
    };
    static std::vector<Item> items;
    items.clear();
    for (const auto& [distance, i] : closest) {
        Unit u = list[size_t(i)];
        const int ut = u.type;
        cmbw::UnitRanges mr;
        if (ut < 0 || (mod ? !cmbw::unitRanges(ed.gameData(), uint16_t(ut), mr) : !rangeEntry(*units, ut))) continue;
        if (dx || dy) {  // where the drag draws and drops it (buildScene, Editor::moveSelection)
            u.x = uint16_t(std::clamp(int(std::lround(u.x + dx)), 0, mw * 32 - 1));
            u.y = uint16_t(std::clamp(int(std::lround(u.y + dy)), 0, mh * 32 - 1));
            if (u.type < ed.unitTypes().size()) snapToGrid(ed.unitTypes()[u.type], u.x, u.y);
        }
        Item it{};
        it.cx = u.x, it.cy = u.y;
        const int tiles = mod ? mr.sight : int(units->value(*sight, ut));
        it.sight = rangeShown(0) ? tiles : 0;
        RECT box{LONG(it.cx), LONG(it.cy), LONG(it.cx + 1), LONG(it.cy + 1)};
        if (mod) {  // (the tab's unit types: the mod's sizes)
            if (size_t(ut) < ed.unitTypes().size()) {
                const UnitType& t = ed.unitTypes()[size_t(ut)];
                box = {LONG(it.cx - t.sizeLeft), LONG(it.cy - t.sizeUp), LONG(it.cx + t.sizeRight + 1), LONG(it.cy + t.sizeDown + 1)};
            }
        } else
            box = {LONG(it.cx - int(units->value(*sl, ut))), LONG(it.cy - int(units->value(*su, ut))), LONG(it.cx + int(units->value(*sr, ut)) + 1),
                   LONG(it.cy + int(units->value(*sd, ut)) + 1)};
        it.l = int(box.left), it.t = int(box.top), it.r = int(box.right), it.b = int(box.bottom);
        int acq = 0, g = 0, a = 0;
        if (mod) {
            const int h = heightAt(it.cx, it.cy);
            g = cmbw::cliffRange(mr.ground, h, mr.cliff), a = mr.air;
            acq = (mr.seek + (mr.cliff && h > 0 && mr.ground > 32 ? h : 0)) * 32;
        } else
            acq = int(units->value(*acqF, ut)) * 32, g = weaponRange(ut, *ground), a = weaponRange(ut, *air);
        it.acq = rangeShown(1) ? acq : 0, it.g = rangeShown(2) ? g : 0, it.a = rangeShown(3) ? a : 0;
        // Detection (green): a detector finds cloaked and burrowed units in its sight range; a detector building only
        // in 7 tiles (the game's rule). The game measures it from the unit's center.
        const uint32_t f = mod ? mr.flags : uint32_t(units->value(*flags, ut));
        it.detect = (f & 0x8000u) && rangeShown(4) ? ((f & 1u) ? 7 * 32 : tiles * 32) : 0;
        it.pylon = ut == 156 && rangeShown(5);
        items.push_back(it);
    }
    static std::vector<Item> lastItems;
    static std::vector<render::RectDraw> lastRects;
    static int lastKinds = -1, lastW = -1, lastH = -1;
    static float lastZoom = 0;
    static bool lastMod = false;
    auto same = [](const Item& p, const Item& q) {
        return p.cx == q.cx && p.cy == q.cy && p.sight == q.sight && p.acq == q.acq && p.g == q.g && p.a == q.a && p.detect == q.detect &&
               p.l == q.l && p.t == q.t && p.r == q.r && p.b == q.b && p.pylon == q.pylon;
    };
    if (lastKinds == int(gRangeKinds) && lastW == mw && lastH == mh && lastZoom == app.zoom && lastMod == mod &&
        std::equal(items.begin(), items.end(), lastItems.begin(), lastItems.end(), same)) {
        s.rects.insert(s.rects.end(), lastRects.begin(), lastRects.end());
        return;
    }
    lastKinds = int(gRangeKinds), lastW = mw, lastH = mh, lastZoom = app.zoom, lastMod = mod;
    lastItems = items;
    std::vector<render::RectDraw>& out = lastRects;
    out.clear();
    auto shape = [&](RECT box, int r, uint32_t color, float width, bool dashed) {
        if (r <= 0) return;
        // (a line about every 6 screen pixels: many units' shapes zoomed out are cheap)
        const double around = 6.2832 * (r + (box.right - box.left + box.bottom - box.top) / 4.0) * app.zoom;
        const int steps = std::clamp(int(around / 6) / 8 * 8, 16, 256);  // (a multiple of 8: the dashes)
        const auto pts = rangeShapeAround({int(box.left), int(box.top), int(box.right), int(box.bottom)}, double(r), steps);
        for (size_t k = 1; k < pts.size(); ++k) {
            if (dashed && (k / 4) % 2) continue;  // dashes of 4 segments
            render::RectDraw l;
            l.x0 = float(pts[k - 1].x), l.y0 = float(pts[k - 1].y), l.x1 = float(pts[k].x), l.y1 = float(pts[k].y);
            l.rgba = color, l.thickness = width, l.line = true;
            out.push_back(l);
        }
    };
    // The sight masks by range (0..11 tiles; sightMask clamps to these), made once.
    static std::vector<bool> masks[12];
    static int maskSize[12] = {};
    // The tiles that a selected unit sees (one area, so many units do not stack) and the tiles in the psi field of a
    // selected Pylon: only in the box of the tiles that the units' masks touch (not the whole map).
    int bx0 = mw, by0 = mh, bx1 = 0, by1 = 0;  // (the box: bx0 <= x < bx1)
    auto grow = [&](int x0, int y0, int x1, int y1) {
        bx0 = std::min(bx0, std::max(0, x0)), by0 = std::min(by0, std::max(0, y0));
        bx1 = std::max(bx1, std::min(mw, x1)), by1 = std::max(by1, std::min(mh, y1));
    };
    for (Item& it : items) {
        if (it.sight > 0) {
            const int r = std::clamp(it.sight, 0, 11);
            if (masks[r].empty()) masks[r] = sightMask(r, maskSize[r]);
            const int n = maskSize[r];
            grow(it.cx / 32 - n / 2, it.cy / 32 - n / 2, it.cx / 32 - n / 2 + n, it.cy / 32 - n / 2 + n);
        }
        if (it.pylon) grow(it.cx / 32 - 8, it.cy / 32 - 5, it.cx / 32 + 8, it.cy / 32 + 5);
    }
    const int bw = std::max(0, bx1 - bx0), bh = std::max(0, by1 - by0);
    static std::vector<uint8_t> seen, psi;
    seen.clear(), psi.clear();
    for (const Item& it : items) {
        const RECT box{LONG(it.l), LONG(it.t), LONG(it.r), LONG(it.b)};
        // Sight: the tiles of the sight mask around the unit's tile.
        if (it.sight > 0) {
            const int r = std::clamp(it.sight, 0, 11), n = maskSize[r];
            const std::vector<bool>& mask = masks[r];
            const int tx0 = it.cx / 32 - n / 2, ty0 = it.cy / 32 - n / 2;
            if (seen.empty()) seen.assign(size_t(bw) * size_t(bh), 0);
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    if (mask[size_t(y * n + x)] && tx0 + x >= 0 && ty0 + y >= 0 && tx0 + x < mw && ty0 + y < mh)
                        seen[size_t(ty0 + y - by0) * size_t(bw) + size_t(tx0 + x - bx0)] = 1;
        }
        shape(box, it.acq, 0xF0B446D0u, 1, false);
        shape(box, it.g, 0xEB5A50F0u, 2, false);
        shape(box, it.a, 0x5AAAF0F0u, 2, it.a == it.g);  // the same range as the ground weapon: blue dashes over the red line
        shape({LONG(it.cx), LONG(it.cy), LONG(it.cx + 1), LONG(it.cy + 1)}, it.detect, 0x50E070F0u, 2, true);
        // Psi field (purple): the tiles where a Pylon gives power, 16 by 10 tiles around its center (the game's mask).
        if (it.pylon) {
            static const char* const kPsi[10] = {"0000011111100000", "0011111111111100", "0111111111111110", "1111111111111111", "1111111111111111",
                                                 "1111111111111111", "1111111111111111", "0111111111111110", "0011111111111100", "0000011111100000"};
            if (psi.empty()) psi.assign(size_t(bw) * size_t(bh), 0);
            const int tx0 = it.cx / 32 - 8, ty0 = it.cy / 32 - 5;  // (the Pylon's center is on a tile corner)
            for (int y = 0; y < 10; ++y)
                for (int x = 0; x < 16; ++x)
                    if (kPsi[y][x] == '1' && tx0 + x >= 0 && ty0 + y >= 0 && tx0 + x < mw && ty0 + y < mh)
                        psi[size_t(ty0 + y - by0) * size_t(bw) + size_t(tx0 + x - bx0)] = 1;
        }
    }
    // An area of tiles (the sight, the psi field): its tiles faintly filled (rows of tiles as one rectangle each) and
    // its outline.
    auto area = [&](const std::vector<uint8_t>& tiles, uint32_t fill, uint32_t line) {
        if (tiles.empty()) return;
        auto at = [&](int x, int y) { return x >= bx0 && y >= by0 && x < bx1 && y < by1 && tiles[size_t(y - by0) * size_t(bw) + size_t(x - bx0)]; };
        auto edge = [&](float x0, float y0, float x1, float y1) {
            render::RectDraw l;
            l.x0 = x0, l.y0 = y0, l.x1 = x1, l.y1 = y1, l.rgba = line, l.thickness = 1, l.line = true;
            out.push_back(l);
        };
        for (int y = by0; y < by1; ++y)
            for (int x = bx0; x < bx1; ++x) {
                if (!at(x, y)) continue;
                int run = x;
                while (at(run + 1, y)) ++run;
                out.push_back({float(x * 32), float(y * 32), float((run + 1) * 32), float(y * 32 + 32), fill, true});
                for (int k = x; k <= run; ++k) {
                    const float X = float(k * 32), Y = float(y * 32);
                    if (!at(k, y - 1)) edge(X, Y, X + 32, Y);
                    if (!at(k, y + 1)) edge(X, Y + 32, X + 32, Y + 32);
                }
                edge(float(x * 32), float(y * 32), float(x * 32), float(y * 32 + 32));
                edge(float((run + 1) * 32), float(y * 32), float((run + 1) * 32), float(y * 32 + 32));
                x = run;
            }
    };
    area(psi, 0xA070FF1Cu, 0xB080FFC0u);
    area(seen, 0xE0E0F014u, 0xFFE040C0u);
    s.rects.insert(s.rects.end(), out.begin(), out.end());
}


// New graphics for preplaced units (Project page, R8): the game makes the preplaced units before the .dat edits run,
// so they keep the game's graphics. With the option on, Build adds code that makes them again (PRJ-47).
void applyProjectGraphics(UnitSprites& sp);  // the project's graphics edits on `sp` (core/project_build.inc)

// --- View > Graphics > Edited graphics (VIEW-72 to VIEW-76) ---------------------------------------------------------------------
// In an EUD project, the map shows the units with the project's units.dat, flingy.dat, sprites.dat and images.dat
// edits. The user's choice is kept for each project in the settings (EditedGraphics/<the project folder's key>, not in
// the project file); with no choice, it is on when the edits change graphics (datGraphicsEdited).

std::map<std::wstring, int> gEditedGraphicsChoice;  // project key -> 0 off, 1 on (tests and snapshots: only here)
std::wstring editedGraphicsKey(const EudProject& pr) {
    std::wstring path = pr.folder().lexically_normal().generic_wstring();
    std::transform(path.begin(), path.end(), path.begin(), ::towlower);
    uint64_t h = 1469598103934665603ull;
    for (wchar_t ch : path) h = (h ^ uint64_t(ch)) * 1099511628211ull;
    wchar_t buf[24];
    std::swprintf(buf, 24, L"%016llx", static_cast<unsigned long long>(h));
    return buf;
}
// The user's choice for the project: 0, 1, or -1 (none).
int editedGraphicsChoice(const EudProject& pr) {
    const std::wstring k = editedGraphicsKey(pr);
    if (auto it = gEditedGraphicsChoice.find(k); it != gEditedGraphicsChoice.end()) return it->second;
    int64_t n = -1;
    if (gSelfTest || gSettingsOff || !prefs::number(L"EditedGraphics/" + k, n)) n = -1;
    return gEditedGraphicsChoice[k] = n < 0 ? -1 : n ? 1 : 0;
}
// The four graphics tables of the open project (dataLoadForProject first).
struct GraphicsTables {
    const DatTable *units, *flingy, *sprites, *images;
};
GraphicsTables graphicsTables() {
    return {datTable(datTabOf("units")), datTable(datTabOf("flingy")), datTable(datTabOf("sprites")), datTable(datTabOf("images"))};
}
// The project's graphics key (datGraphicsKey) and whether its edits change graphics, made again only after a change.
struct ProjectGraphics {
    uint64_t key = 0;
    bool edited = false;
};
const ProjectGraphics& projectGraphics() {
    static ProjectGraphics g;
    static const EudProject* forProject = nullptr;
    static int forEdits = -1;
    const EudProject* pr = activeProject();
    if (pr) dataLoadForProject();
    if (forProject != pr || forEdits != dataState().edits) {
        forProject = pr, forEdits = dataState().edits;
        const GraphicsTables t = graphicsTables();
        g.key = pr ? datGraphicsKey(t.units, t.flingy, t.sprites, t.images) : 0;
        g.edited = pr && datGraphicsEdited(t.units, t.flingy, t.sprites, t.images);
    }
    return g;
}
// Whether the map shows the edited graphics now: in a project, the user's choice, else the default.
bool editedGraphicsOn() {
    const EudProject* pr = activeProject();
    if (!pr) return false;
    const int c = editedGraphicsChoice(*pr);
    return c >= 0 ? c != 0 : projectGraphics().edited;
}
// View > Graphics > Edited graphics: the other state, kept as the user's choice for this project.
void editedGraphicsToggle() {
    const EudProject* pr = activeProject();
    if (!pr) return;
    const bool on = !editedGraphicsOn();
    const std::wstring k = editedGraphicsKey(*pr);
    gEditedGraphicsChoice[k] = on ? 1 : 0;
    if (!gSelfTest && !gSettingsOff) prefs::setNumber(L"EditedGraphics/" + k, on ? 1 : 0);
    setMessage(on ? L"Turned on Edited graphics" : L"Turned off Edited graphics");
    shellMenusChanged();
    shellState().dirty = true;
}

// The map view's unit graphics: the edited ones while Edited graphics shows, else the game's. A change that is not a
// graphics value (hit points) keeps the key, so nothing is loaded again (VIEW-76).
int gGraphicsReloads = 0;  // how many times the map's graphics were made again (--check editedgraphics)
std::unique_ptr<UnitSprites> gGameSpritesOwn;  // (the game's graphics: gGameSprites while Edited graphics shows)
const GameData* gGameSpritesData = nullptr;
// A Cosmonarchy map's units with another sprite in its data changes (MOD-128): the map, the palette and the pictures show it.
// Another name (MOD-129): the palette's list again.
void syncMapUnitSprites() {
    static const Editor* edFor = nullptr;
    static uint64_t revision = 0;
    Editor& ed = *shellState().ed;
    if (!modTab() || (edFor == &ed && revision == ed.revision())) return;
    static std::map<int, std::string> names;
    const bool same = edFor == &ed;
    edFor = &ed, revision = ed.revision();
    const std::string text = stardraft::cmbw::mapTableEdits(ed);
    if (std::map<int, std::string> now = stardraft::cmbw::unitNameEdits(text); now != names) {
        names = std::move(now);
        if (same) shellPost([] { shellPaletteRebuilt(); });  // (after this frame)
    }
    stardraft::cmbw::UnitSpriteEdits edits = stardraft::cmbw::unitSpriteEdits(text);
    if (!ed.unitSprites().setUnitSprites(std::move(edits.units), edits.flingy)) return;
    gAnims.clear(), gBurrowed.clear();  // the animations of the old images
    ++gUnitGraphics;
}
bool gGameSpritesSynced = false;  // (false: the next syncMapUnitGraphics makes all again)
void syncMapUnitGraphics() {
    AppState& app = shellState();
    static const Editor* edFor = nullptr;
    static uint64_t key = 0;
    static std::set<const Editor*> edited;  // editors that show edited graphics (or did)
    static const bool released = (mapCacheReleases().push_back(+[] {
        gGameSprites = nullptr, gGameSpritesOwn.reset(), gGameSpritesData = nullptr, gGameSpritesSynced = false;
        gChangedLook.clear(), gAnims.clear(), gBurrowed.clear();
    }), true);
    (void)released;
    if (!app.ed) return;
    syncMapUnitSprites();
    const EudProject* pr = activeProject();
    const bool on = editedGraphicsOn();
    // (the key: the project and its graphics values; 0 while off)
    const uint64_t now = on ? (projectGraphics().key ^ uint64_t(uintptr_t(pr)) * 0x9E3779B97F4A7C15ull) | 1 : 0;
    if (gGameSpritesSynced && edFor == app.ed.get() && key == now) return;
    gGameSpritesSynced = true, edFor = app.ed.get(), key = now;
    UnitSprites& sp = app.ed->unitSprites();
    const GameData& data = app.ed->gameData();
    if (on) {
        std::string err;
        if (!gGameSpritesOwn || gGameSpritesData != &data) {
            gGameSpritesOwn = std::make_unique<UnitSprites>(), gGameSpritesData = &data;
            if (!gGameSpritesOwn->load(data, err)) gGameSpritesOwn.reset();
        }
        gGameSprites = gGameSpritesOwn.get();
        applyProjectGraphics(sp);
        gChangedLook.assign(app.ed->unitTypes().size(), false);
        if (gGameSprites)
            for (uint16_t t : UnitSprites::changedUnitGraphics(*gGameSprites, sp))
                if (t < gChangedLook.size()) gChangedLook[t] = true;
        edited.insert(edFor);
    } else {
        gGameSprites = nullptr, gChangedLook.clear();
        if (edited.erase(edFor)) {
            std::string err;
            sp.load(data, err);
        } else {
            gAnims.clear(), gBurrowed.clear();  // (the kept units' animations held the game's graphics)
            return;
        }
    }
    gAnims.clear(), gBurrowed.clear();  // the animations of the old images
    shellRendererReloadImages();  // their glows (draw function, remapping)
    ++gUnitGraphics;  // the Units palette's pictures
    ++gGraphicsReloads;
}

// The "old graphics" markers of the last scene (VIEW-73): the top right corner of each kept unit's box, map pixels.
// mapOldGraphicsPaint draws them in the same screen size at each zoom; the status bar says why on the hover.
void mapOldGraphicsPaint(draw::Canvas& c, draw::Rect view) {
    if (gOldGraphicsMarks.empty() || shellState().zoom < kOldGraphicsMarkZoom) return;
    const draw::Rect clip = gameViewClip(view);
    c.pushClip(clip);
    for (const OldGraphicsMark& m : gOldGraphicsMarks) {
        const draw::Rect r = oldGraphicsMarkRect(m, view);
        if (r.right <= clip.left || r.left >= clip.right || r.bottom <= clip.top || r.top >= clip.bottom) continue;
        c.roundBox(r, draw::rgb(32, 28, 20), draw::rgb(232, 176, 64), float(scale(3)));
        const int in = scale(2);
        c.icon({r.left + in, r.top + in, r.right - in, r.bottom - in}, int(UiIcon::Undo), draw::rgb(240, 190, 80), r.right - r.left - 2 * in);
    }
    c.popClip();
}
// The status bar's text for the marker under the mouse (the map view's mouse place); empty: no marker there.
std::wstring mapHoverNote(const AppState& app) {
    if (!app.mouseIn || app.zoom < kOldGraphicsMarkZoom) return L"";
    for (const OldGraphicsMark& m : gOldGraphicsMarks)
        if (oldGraphicsMarkRect(m, {0, 0, 0, 0}).contains({app.mouseX, app.mouseY})) {
            const EudProject* pr = activeProject();
            return pr && pr->remakeUnits() ? L"In the game, this unit keeps the old graphics. The Build log gives the reason."
                                           : L"In the game, this unit keeps the old graphics. Turn on New graphics for preplaced units on the Project page.";
        }
    return L"";
}



// The preview: the picked tile in the brush's footprint at the mouse, with its outline; a paste: the copied tiles.
// The Circle's and the Diamond's brush: only the outline. gTilesPreview: the last preview's tiles and outline lines.
struct TilesPreviewCount {
    size_t tiles = 0, lines = 0;
} gTilesPreview;
void tilesScene(render::Scene& s, float wx, float wy) {
    AppState& app = shellState();
    gTilesPreview = {};
    if (!app.ed || !app.ed->isOpen()) return;
    tilesFresh();
    Editor& ed = *app.ed;
    ed.setSymmetryPointer(wx, wy);  // (Precise rotation: the copies as a click here makes them)
    struct ClearPointer {
        Editor& ed;
        ~ClearPointer() { ed.clearSymmetryPointer(); }
    } clearPointer{ed};
    int cx, cy;
    tilesBrushTile(wx, wy, cx, cy);  // (the brush centered on the pointer)
    std::vector<std::pair<int, uint16_t>> cells;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    auto add = [&](int x, int y, uint16_t v) {
        if (x < 0 || y < 0 || x >= ed.width() || y >= ed.height()) return;
        if (app.terrainPasting || tilesMaskLets(x, y, v)) cells.push_back({y * ed.width() + x, v});  // (the mask, not for a paste: what a click would place; the frame stays the brush's)
        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    };
    // The mirrors' images of the brush's tiles (tilesMirrored): ghosts too, outside the brush's frame, with an outline of
    // their own (grey; they had none: feedback).
    std::vector<std::pair<int, int>> copyTiles;
    auto addMirrors = [&](const std::vector<Editor::TileAt>& brush) {
        const std::vector<Editor::TileAt> all = tilesMirrored(brush);
        for (size_t i = brush.size(); i < all.size(); ++i) {
            if (all[i].x < 0 || all[i].y < 0 || all[i].x >= ed.width() || all[i].y >= ed.height()) continue;
            copyTiles.push_back({all[i].x, all[i].y});
            if (app.terrainPasting || tilesMaskLets(all[i].x, all[i].y, all[i].value)) cells.push_back({all[i].y * ed.width() + all[i].x, all[i].value});
        }
    };
    const int tool = currentTool();
    if (tool == TWand || tool == TEdges || tool == TLasso) return;  // (its selection only)
    if (tool == TErase || tool == TJumble) {  // Erase (in red) and Jumble: the outline of the brush's tiles and their copies
        std::vector<Editor::TileAt> foot;
        for (auto [x, y] : tilesFootprint(cx, cy))
            if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height()) foot.push_back({x, y, 0});
        ghostTiles.clear();
        const size_t before = s.rects.size();
        tileOutlines(s, tilesMirrored(foot), foot.size(), tool == TErase, ed.width(), ed.height());  // (the copies: where Erase and Jumble put them)
        gTilesPreview.lines = s.rects.size() - before;
        return;
    }
    if (tool == TSelect) {
        if (!app.terrainPasting || !ed.hasTileClipboard()) return;
        tilesPasteAt(wx, wy, cx, cy);  // (centered on the mouse; it may hang over the map's edge: the tiles on the map show)
        const int cw = ed.tileClipboardWidth();
        std::vector<Editor::TileAt> pasted;
        for (int y = 0; y < ed.tileClipboardHeight(); ++y)
            for (int x = 0; x < cw; ++x) {
                const uint16_t v = ed.tileClipboard()[size_t(y) * cw + x];
                add(cx + x, cy + y, v);
                if (v != 0xFFFF) pasted.push_back({cx + x, cy + y, v});
                const int tx = cx + x, ty = cy + y;  // (a null tile has no picture: black, as the paste makes it; GitHub #254)
                if (v != 0xFFFF && tileIsNull(v) && tx >= 0 && ty >= 0 && tx < ed.width() && ty < ed.height())
                    s.rects.push_back({float(tx * 32), float(ty * 32), float(tx * 32 + 32), float(ty * 32 + 32), 0x000000FFu, true});
            }
        bool mapLayersOnLayer();  // (map_layers.inc: a paste on a layer makes no copies)
        if (!mapLayersOnLayer()) addMirrors(pasted);  // (the copies, where a click puts them too)
    } else if (tool == TBrush && tilesStampOn() && !tilesScatterOn()) {  // the stamp at the mouse
        int sx, sy;
        tilesStampOrigin(cx, cy, sx, sy);
        const std::vector<Editor::TileAt> stamp = tilesStampCells(sx, sy);
        for (const auto& t : stamp) {
            add(t.x, t.y, t.value);
            if (tileIsNull(t.value))  // (a null tile has no picture: black, as the stamp makes it; GitHub #304)
                s.rects.push_back({float(t.x * 32), float(t.y * 32), float(t.x * 32 + 32), float(t.y * 32 + 32), 0x000000FFu, true});
        }
        addMirrors(stamp);
        if (gTiles->stampCopied)  // a copy's null tiles: holes (the map keeps its tiles there), each with a line across (GitHub #254)
            for (int y = 0; y < gTiles->stampH; ++y)
                for (int x = 0; x < gTiles->stampW; ++x)
                    if (const int tx = sx + x, ty = sy + y; gTiles->stamp[size_t(y) * size_t(gTiles->stampW) + size_t(x)] == 0xFFFF && tx >= 0 &&
                                                            ty >= 0 && tx < ed.width() && ty < ed.height()) {
                        render::RectDraw l;
                        l.x0 = float(tx * 32), l.y0 = float(ty * 32 + 32), l.x1 = float(tx * 32 + 32), l.y1 = float(ty * 32);
                        l.rgba = 0xFFFFFF60u, l.thickness = 1, l.line = true;
                        s.rects.push_back(l);
                    }
    } else if (gTiles->solid && (tool == TBrush || tool == TSpray)) {  // Solid: the outline of the brush's rects (each rect at random)
        if (app.palette <= 0) return;
        std::vector<Editor::TileAt> foot;
        for (auto [x, y] : solidBrushTiles(cx, cy))  // (the brush's own tiles, for the Brush and the Spray)
            if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height()) foot.push_back({x, y, 0});
        const std::vector<Editor::TileAt> all = solidMirrored(foot);  // (and the mirrors' images)
        ghostTiles.clear();
        const size_t before = s.rects.size();
        tileOutlines(s, all, foot.size(), false, ed.width(), ed.height());
        gTilesPreview.tiles = all.size(), gTilesPreview.lines = s.rects.size() - before;
        return;
    } else if (tool == TBrush || tool == TSpray) {
        if (gTiles->picked < 0 || !ed.tileset().groupFor(uint16_t(gTiles->picked))) return;
        // The Circle and the Diamond: their outline on the tile edges (#135, #136). Shift with several tiles: the brush's
        // outline in each shape, as each tile is one of them at random.
        if (app.brushShape != Brush::Square || tilesScatterOn()) {
            std::vector<Editor::TileAt> foot;
            for (auto [x, y] : tilesFootprint(cx, cy))
                if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height()) foot.push_back({x, y, 0});
            ghostTiles.clear();
            const size_t before = s.rects.size();
            tileOutlines(s, tilesMirrored(foot), foot.size(), false, ed.width(), ed.height());  // (and the mirrors' images)
            gTilesPreview.lines = s.rects.size() - before;
            return;
        }
        std::vector<Editor::TileAt> foot;
        for (auto [x, y] : tilesFootprint(cx, cy))
            if (tool == TBrush) add(x, y, uint16_t(gTiles->picked)), foot.push_back({x, y, uint16_t(gTiles->picked)});
            else x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);  // the spray: its area only
        addMirrors(foot);
    } else {
        return;
    }
    gTilesPreview.tiles = cells.size(), gTilesPreview.lines = x0 <= x1 ? 1 : 0;
    ghostTiles = std::move(cells);
    tileOutline(s, copyTiles, kOutlineCopy);  // (the copies first, the brush's frame over them)
    x0 = std::max(x0, 0), y0 = std::max(y0, 0), x1 = std::min(x1, ed.width() - 1), y1 = std::min(y1, ed.height() - 1);
    if (x0 <= x1) outline(s, Rect{x0 * 32, y0 * 32, (x1 + 1) * 32, (y1 + 1) * 32}, kOutlineMain, 1.5f);
}

// --check editedgraphics[:off|:remake] (a snapshot of a new project, --newproject): View > Graphics > Edited graphics end to end
// (VIEW-72 to VIEW-76). The Marine gets the Firebat's graphics (units.dat Graphics) and a selection circle of its own,
// saved in the project; two Marines go in the middle of the view. Edited graphics: on by default (the edits change
// graphics); each Marine keeps the game's image (the Build option is off: VIEW-73) and has the marker, whose hover text
// the status bar gets; a hit point edit loads no graphics again (VIEW-76). ":off": View > Graphics > Edited graphics turns it off
// (no marker, the game's graphics). ":remake": the Build option on, so the remake code makes the Marines: the edited
// image, no marker. The snapshot shows the map after it. Each line ends in (yes) or (WRONG).
// --check outlines (a snapshot with a map): the outlines' colors with a mirror (left and right) and 2 turns: the brush, the
// Erase brush and a terrain paste in Isometric (each copy its own outline), and a tile brush's copies in the tile modes.
// The brush white and its copies grey; Erase red and a duller red. Each line ends in (yes) or (WRONG).
bool outlinesCheck(const std::string& what, std::string& out) {
    if (what != "outlines") return false;
    AppState& app = shellState();
    auto line = [&out](const std::string& text, bool ok) { out += "outlines: " + text + (ok ? " (yes)\n" : " (WRONG)\n"); };
    if (!app.ed || !app.ed->isOpen() || !app.ed->canPaintTerrain()) return line("no map with isometric terrain open", false), true;
    Editor& ed = *app.ed;
    const int mirrors = ed.mirrors(), turns = ed.turns();
    ed.setMirrors(Mirror::LeftRight), ed.setTurns(2);
    const int px = ed.width() * 8, py = ed.height() * 8;  // (a quarter of the way in: the copies away from it)
    auto count = [](const render::Scene& s, uint32_t rgba) {
        return int(std::count_if(s.rects.begin(), s.rects.end(), [&](const render::RectDraw& r) { return r.rgba == rgba; }));
    };
    auto colors = [&](const char* name, const render::Scene& s, bool erase, size_t copies) {
        const int own = count(s, outlineColor(false, erase)), other = count(s, outlineColor(true, erase));
        line(std::string(name) + ": " + std::to_string(own) + " lines of the brush's color, " + std::to_string(other) + " of its copies' (" + std::to_string(copies) + " copies)",
             own > 0 && other > 0 && copies >= 2 && int(s.rects.size()) == own + other);
    };
    const Brush brush{Brush::Diamond, 2};
    {
        render::Scene s;
        const auto sets = ed.symmetricBrushCornerSets(px, py, brush);
        diamondOutlines(s, sets, false);
        colors("Isometric brush", s, false, sets.size() - 1);
    }
    {
        render::Scene s;
        const auto sets = ed.symmetricBrushCornerSets(px, py, brush);
        diamondOutlines(s, sets, true);
        colors("Isometric Erase", s, true, sets.size() - 1);
    }
    if (ed.copyTerrain({px - 128, py - 64, px + 128, py + 64}, false, false)) {
        render::Scene s;
        const auto sets = ed.terrainPasteCornerSets(px, py);
        diamondOutlines(s, sets, false);
        colors("Isometric paste", s, false, sets.size() - 1);
    } else line("Isometric paste: no terrain copied", false);
    {
        render::Scene s;
        std::vector<Editor::TileAt> brushTiles;
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 3; ++x) brushTiles.push_back({px / 32 - 1 + x, py / 32 - 1 + y, 0});
        std::vector<Editor::TileAt> all = brushTiles;
        const auto more = ed.symmetryCells(brushTiles, 32, 32, ed.width(), ed.height(), true, Editor::SymmetryCell::Tile);
        all.insert(all.end(), more.begin(), more.end());
        tileOutlines(s, all, brushTiles.size(), false, ed.width(), ed.height());
        colors("tile brush", s, false, more.size() / brushTiles.size());
    }
    // Ctrl+V in the tile modes: the paste and its mirror image (it had no copies). Tiles copied far from the paste's place
    // (the map's own); the tiles that change: on both sides of the anchor. Then undone.
    if (ed.copyTiles(2, 2, 5, 5)) {
        const std::vector<uint16_t> before = ed.terrain().tiles;
        const int at = ed.width() / 4, n = tilesPasteWithCopies(ed, at, at, false);
        int left = 0, right = 0;
        for (size_t i = 0; i < before.size() && i < ed.terrain().tiles.size(); ++i)
            if (before[i] != ed.terrain().tiles[i]) (int(i % size_t(ed.width())) < ed.width() / 2 ? left : right)++;
        line("tile paste: " + std::to_string(n) + " tiles changed, " + std::to_string(left) + " at the left of the anchor, " + std::to_string(right) + " at the right",
             left > 0 && right > 0);
        if (n) ed.undo();
    } else line("tile paste: no tiles copied", false);
    ed.setMirrors(mirrors), ed.setTurns(turns);
    return true;
}

bool editedGraphicsCheck(const std::string& what, std::string& out) {
    if (what != "editedgraphics" && what != "editedgraphics:off" && what != "editedgraphics:remake") return false;
    AppState& app = shellState();
    auto line = [&out](const std::string& text, bool ok) { out += "editedgraphics: " + text + (ok ? " (yes)\n" : " (WRONG)\n"); };
    EudProject* pr = activeProject();
    if (!pr || !app.ed || !app.ed->isOpen()) return line("no project with a map open", false), true;
    dataLoadForProject();
    DatTable* units = datTable(datTabOf("units"));
    DatTable* flingy = datTable(datTabOf("flingy"));
    if (!units || !flingy) return line("the project's tables do not load", false), true;
    line("the default value with no edits: off", !editedGraphicsOn());
    std::string err;
    const DatField* graphics = units->field("Graphics");
    units->set(*graphics, 0, units->value(*graphics, 32));  // (the Firebat's)
    const bool saved = units->saveEdits(pr->datFile("units"), err);
    ++dataState().edits;
    line("the edits are saved in the project " + err, saved);
    if (what == "editedgraphics:remake") pr->setRemakeUnits(true);
    Editor& ed = *app.ed;
    int vw = 0, vh = 0;
    viewSize(vw, vh);
    // (the middle of the map, far from its edges, where the remake code makes them; the view at 200% on them)
    const int cx = ed.width() * 16, cy = ed.height() * 16;
    app.zoom = 2, app.camX = cx - std::max(vw, 640) / 2.0f / app.zoom, app.camY = cy - std::max(vh, 480) / 2.0f / app.zoom;
    const size_t before = ed.units().size();
    ed.placeUnit(0, 0, cx - 24, cy, true), ed.placeUnit(0, 0, cx + 24, cy, true);
    line("two Marines are placed", ed.units().size() == before + 2);
    render::Scene s = buildScene();
    line("Edited graphics: on by default (the edits change graphics)", editedGraphicsOn());
    const int reloads = gGraphicsReloads;
    if (what == "editedgraphics:off") {
        editedGraphicsToggle();
        s = buildScene();
        line("View > Graphics > Edited graphics: off", !editedGraphicsOn() && !gGameSprites);
    }
    const UnitSprites& sp = ed.unitSprites();
    const bool on = editedGraphicsOn(), remake = what == "editedgraphics:remake";
    if (on) line("the editor's graphics have the edit (the Marine's image is the Firebat's)", sp.imageFor(0) == sp.imageFor(32));
    else line("the editor's graphics are the game's", sp.imageFor(0) != sp.imageFor(32));
    int marked = 0, keptGame = 0;
    for (size_t i = before; i < ed.units().size(); ++i) {
        const Unit& u = ed.units()[i];
        marked += showsOldGraphics(u);
        keptGame += spritesFor(u).imageFor(0) != sp.imageFor(32);  // (not the Firebat's image: the game's Marine)
    }
    const int want = on && !remake ? 2 : 0;
    line("the markers: " + std::to_string(gOldGraphicsMarks.size()) + ", want " + std::to_string(want), marked == want && int(gOldGraphicsMarks.size()) == want);
    line("the Marines with the game's image: " + std::to_string(keptGame), keptGame == (on && remake ? 0 : 2));
    if (on && !remake && !gOldGraphicsMarks.empty()) {  // the hover text in the status bar
        const draw::Rect r = oldGraphicsMarkRect(gOldGraphicsMarks.front(), {0, 0, 0, 0});
        const int mx = app.mouseX, my = app.mouseY;
        const bool in = app.mouseIn;
        app.mouseX = (r.left + r.right) / 2, app.mouseY = (r.top + r.bottom) / 2, app.mouseIn = true;
        const std::wstring note = mapHoverNote(app);
        app.mouseX = mx, app.mouseY = my, app.mouseIn = in;
        line("the marker's hover text: " + narrow(note), note.find(L"old graphics") != std::wstring::npos);
    }
    // VIEW-76: a hit point edit does not load the graphics again.
    const DatField* hp = units->field("Hit Points");
    units->set(*hp, 0, units->value(*hp, 0) + 256);
    ++dataState().edits;
    s = buildScene();
    line("a hit point edit loads no graphics again (" + std::to_string(gGraphicsReloads - reloads) + " loads)",
         gGraphicsReloads == reloads + (what == "editedgraphics:off" ? 1 : 0));
    units->reset(*hp, 0);
    ++dataState().edits;
    app.dirty = true;
    return true;
}
