// The view settings that a followed person's map has (a collaborative session: sdl_collab.inc, SVC-128): what the map shows, as
// a list of numbers. While the user follows somebody, the map has that person's settings, and the user's own are kept
// here: they come back at the end. A setting that the user changes in that time is the user's own from then on. The
// settings file gets only the user's own (OwnLook: core/app_settings.inc, core/dock_prefs.inc).
//
// Not in the list, as they are of this computer or of the user's eyes: the graphics (HD, SD), the animations, the
// overlays' colors and opacity.

struct LookSetting {
    int (*get)();
    void (*set)(int);
};
// In the order of stardraft/collab.h's LookBit, then the numbers of its Look: the grid, the terrain overlay, the ranges, the
// fog's player, the unit of Pathing problems.
constexpr size_t kLookSwitches = 25, kLookNumbers = 8;
const std::vector<LookSetting>& lookSettings() {
#define SD_LOOK(expr, type) {[] { return int(expr); }, [](int v) { expr = type(v); }}
    static const std::vector<LookSetting> all = {
        SD_LOOK(shellState().showGrid, bool), SD_LOOK(gLayers.terrain, bool), SD_LOOK(gLayers.doodads, bool), SD_LOOK(gLayers.sprites, bool),
        SD_LOOK(gLayers.units, bool), SD_LOOK(gLayers.starts, bool), SD_LOOK(gLayers.revealers, bool), SD_LOOK(gLayers.unitWarnings, bool),
        SD_LOOK(shellState().showLocations, bool), SD_LOOK(gShowHiddenLocations, bool), SD_LOOK(gLayers.notes, bool), SD_LOOK(gLayers.creep, bool),
        SD_LOOK(gLayers.protectedTerrain, bool), SD_LOOK(gShowStars, bool), SD_LOOK(gLayers.modLight, bool), SD_LOOK(gPath.towns, bool),
        SD_LOOK(gShowFog, bool), SD_LOOK(gResourceZones[0], bool), SD_LOOK(gResourceZones[1], bool), SD_LOOK(gPsiPower, bool),
        SD_LOOK(gUnitHitboxes, bool), SD_LOOK(gPathing.on, bool), SD_LOOK(gPathing.areas, bool), SD_LOOK(gPathing.problems, bool),
        SD_LOOK(gPathing.lowToo, bool),
        SD_LOOK(gDock.gridW, int), SD_LOOK(gDock.gridH, int), SD_LOOK(gDock.gridX, int), SD_LOOK(gDock.gridY, int),
        SD_LOOK(gTerrainFlags.view, TerrainFlagsView), SD_LOOK(gRangeKinds, int), SD_LOOK(gFogView, int), SD_LOOK(gPathing.unit, int),
    };
#undef SD_LOOK
    return all;
}
std::vector<int> lookNow() {
    std::vector<int> v;
    for (const LookSetting& s : lookSettings()) v.push_back(s.get());
    return v;
}

struct BorrowedLook {
    std::vector<int> own, given;  // the user's settings, and the other person's as they were set here (empty: none)
    std::vector<int> aside;       // (OwnLook: the map's settings while the user's own are in their place)
} gBorrowedLook;

// The settings changed: what is made from them is made again.
void lookChanged() {
    gFog.key = -1, gTerrainFlags.key = -1;
    pathOverlayPoll(), pathingLayerPoll();
    if (!gLayers.notes) notesCancel();
    notesPanelChanged();
    shellPaletteRebuilt();  // (the Tiles list has the terrain overlay on its tiles)
    shellMenusChanged();
    appState().dirty = true;
}
// The map has the settings `look` (as lookNow gives them) until lookGiveBack.
void lookBorrow(const std::vector<int>& look) {
    BorrowedLook& b = gBorrowedLook;
    if (look.size() != lookSettings().size() || look == b.given) return;
    const std::vector<int> now = lookNow();
    if (b.given.empty()) b.own = b.given = now;
    for (size_t i = 0; i < look.size(); ++i) {
        if (now[i] != b.given[i]) b.own[i] = now[i];  // (the user changed it)
        if (look[i] != b.given[i]) lookSettings()[i].set(look[i]);
    }
    b.given = look;
    if (lookNow() != now) lookChanged();
}
void lookGiveBack() {
    BorrowedLook& b = gBorrowedLook;
    if (b.given.empty()) return;
    const std::vector<int> now = lookNow();
    for (size_t i = 0; i < now.size(); ++i)
        if (now[i] == b.given[i]) lookSettings()[i].set(b.own[i]);
    b = {};
    if (lookNow() != now) lookChanged();
}
// (values only, with nothing made again: the settings are written in between)
OwnLook::OwnLook() {
    BorrowedLook& b = gBorrowedLook;
    if (b.given.empty() || !b.aside.empty()) return;
    mine = true, b.aside = lookNow();
    for (size_t i = 0; i < b.aside.size(); ++i)
        if (b.aside[i] == b.given[i]) lookSettings()[i].set(b.own[i]);
}
OwnLook::~OwnLook() {
    if (!mine) return;
    for (size_t i = 0; i < gBorrowedLook.aside.size(); ++i) lookSettings()[i].set(gBorrowedLook.aside[i]);
    gBorrowedLook.aside.clear();
}
