// View > Display > Terrain flags (roadmap R34; portable, core.inc): what the tileset says about each place of the
// terrain, in one of four views:
//   - Walkable: the minitiles (8 px) that ground units cannot walk on, dark (VF4 flag 0x1); the walkable ground as it is.
//   - Height: low (blue), middle (yellow) and high ground (red), VF4 flags 0x2 and 0x4. Units on lower ground do not
//     see up, and their attacks up can miss.
//   - Blocks view: the minitiles that block the line of sight (VF4 flag 0x8).
//   - Sight height: the tiles (32 px) as the game's vision sees them (sightHeightKind): low, middle or high ground,
//     or blocks sight. The game finds a unit's own height from the minitile under it (Height); the ground that
//     stops its sight, from whole tiles.
//   - Buildable: the tiles (32 px) where buildings can go (green) and the others (red), from the CV5 group.
//   - Creep: the tiles (32 px) that can carry Zerg creep (purple): stardraft/creep.h's creepCarriers.
//   - Provides cover: the tiles (32 px) whose CV5 group gives cover (cyan): units on them are harder to hit.
//   - Doodad tiles: the tiles (32 px) of a doodad's CV5 groups (type 1; yellow): placed with a doodad or alone.
//   - Isometric terrain: the tiles that the ISOM does not give (orange): placed as they are (Rectangle, Tile, Custom,
//     ramps of tiles), which a brush stroke near them can change.
// The shapes are made again when the terrain changes (its revision), the tileset or the view changes.

enum class TerrainFlagsView { Off, Walkable, Height, BlocksView, Buildable, Isom, Creep, Cover, Doodads, SightHeight };

struct TerrainFlagsLayer {
    TerrainFlagsView view = TerrainFlagsView::Off;
    std::vector<render::RectDraw> fills;
    const Editor* shapesFor = nullptr;
    uint64_t shapesRev = 0;
    const Tileset* tilesetOf = nullptr;
    int era = -1, key = -1;
};
TerrainFlagsLayer gTerrainFlags;

// The overlays' colors (Program options > Overlays): each has its default value, and the user's own color
// in the setting OverlayColor<key> (0xRRGGBB). The overlays add their own opacity.
enum OverlayColorId { kOcUnwalkable, kOcLow, kOcMiddle, kOcHigh, kOcBlocksView, kOcCover, kOcBuildable, kOcUnbuildable, kOcCreep, kOcDoodads,
                      kOcIsom, kOcHitbox, kOcCount };
struct OverlayColorDef {
    const wchar_t* key;   // the setting's name after OverlayColor
    const wchar_t* name;  // the options' label
    uint32_t rgb;         // the default value, 0xRRGGBB
};
inline const OverlayColorDef kOverlayColors[kOcCount] = {
    {L"Unwalkable", L"Not walkable", 0x000000}, {L"Low", L"Low ground", 0x4080FF},         {L"Middle", L"Middle ground", 0xE8C830},
    {L"High", L"High ground", 0xF05028},       {L"BlocksView", L"Blocks vision", 0xE040F0}, {L"Cover", L"Provides cover", 0x30D8F0},
    {L"Buildable", L"Buildable", 0x30D050},    {L"Unbuildable", L"Not buildable", 0xE03030}, {L"Creep", L"Creep", 0xA040D0},
    {L"Doodads", L"Doodad tiles", 0xF0D030},   {L"Isom", L"Not isometric terrain", 0xF09010}, {L"Hitbox", L"Unit collision boxes", 0xF0F0F0},
};
struct OverlayColorCache {
    bool loaded = false;
    uint32_t rgb[kOcCount] = {};
};
OverlayColorCache gOverlayColors;
int gOverlayColorRev = 0;  // (a change of a color: the palettes' pictures with the overlay are made again)
// The color of overlay color k now (0xRRGGBB): the user's, else the default value.
uint32_t overlayRgb(int k) {
    if (!gOverlayColors.loaded) {
        gOverlayColors.loaded = true;
        for (int i = 0; i < kOcCount; ++i) {
            int v = int(kOverlayColors[i].rgb);
            prefs::number(std::wstring(L"OverlayColor") + kOverlayColors[i].key, v, 0, 0xFFFFFF);
            gOverlayColors.rgb[i] = uint32_t(v);
        }
    }
    return gOverlayColors.rgb[std::clamp(k, 0, kOcCount - 1)];
}
// How see-through the overlays are, in % (Program options > Overlays; VIEW-82): 0 is solid, 100 is invisible. At the
// default value each overlay has its own opacity (most are 56 to 62 % see-through); from there it changes evenly to
// solid and to invisible.
constexpr int kOverlayTransparencyStep = 5, kOverlayTransparencyDefault = 60;
int gOverlayTransparency = -1;  // (-1: not read yet)
int overlayTransparency() {
    if (gOverlayTransparency >= 0) return gOverlayTransparency;
    gOverlayTransparency = kOverlayTransparencyDefault;
    // (0.9.7's setting: 0 to 90 % more see-through than each overlay's own opacity. The same look on this scale.)
    if (int more = 0; !prefs::number(L"OverlayTransparencyPercent", gOverlayTransparency, 0, 100) && prefs::number(L"OverlayTransparency", more, 0, 90)) {
        const int t = kOverlayTransparencyDefault + more * (100 - kOverlayTransparencyDefault) / 100;
        gOverlayTransparency = (t + kOverlayTransparencyStep / 2) / kOverlayTransparencyStep * kOverlayTransparencyStep;
    }
    return gOverlayTransparency;
}
// The opacity of an overlay whose own opacity is `alpha`.
uint8_t overlayAlpha(uint8_t alpha) {
    const int t = overlayTransparency();
    if (t <= kOverlayTransparencyDefault) return uint8_t(255 - (255 - alpha) * t / kOverlayTransparencyDefault);
    return uint8_t(alpha * (100 - t) / (100 - kOverlayTransparencyDefault));
}
// The overlay's RGBA (0xRRGGBBAA) of color k with that opacity.
uint32_t overlayRgba(int k, uint8_t alpha) { return (overlayRgb(k) << 8) | overlayAlpha(alpha); }
void shellPaletteRebuilt();
void setOverlayTransparency(int percent) {
    percent = std::clamp(percent, 0, 100);
    if (percent == overlayTransparency()) return;
    if (!gSettingsOff) {
        prefs::remove(L"OverlayTransparency");  // (0.9.7's)
        if (percent != kOverlayTransparencyDefault) prefs::setNumber(L"OverlayTransparencyPercent", percent);
        else prefs::remove(L"OverlayTransparencyPercent");
    }
    gOverlayTransparency = percent;
    ++gOverlayColorRev;
    gTerrainFlags.key = -1;
    appState().dirty = true;
    shellPaletteRebuilt();
}
// A new color for k (the default value: the setting goes); the map and the Tiles list show it at once.
void setOverlayRgb(int k, uint32_t rgb) {
    if (k < 0 || k >= kOcCount) return;
    const std::wstring key = std::wstring(L"OverlayColor") + kOverlayColors[k].key;
    if (!gSettingsOff) {
        if (rgb == kOverlayColors[k].rgb) prefs::remove(key);
        else prefs::setNumber(key, int64_t(rgb));
    }
    overlayRgb(0);
    gOverlayColors.rgb[k] = rgb & 0xFFFFFF;
    ++gOverlayColorRev;
    gTerrainFlags.key = -1;
    appState().dirty = true;
    shellPaletteRebuilt();
}

TerrainFlagsView terrainFlagsView() { return gTerrainFlags.view; }

// The fills of a grid of kinds (w by h cells of `cell` px; kind 0: no fill): runs of one kind on each row, joined
// with the same run of the row above.
void terrainFlagsFills(const std::vector<uint8_t>& kind, int w, int h, float cell, const uint32_t* colors) {
    struct Run {
        int x0, x1, kind, y0;
    };
    std::vector<Run> open, row, next;
    auto emit = [&](const Run& run, int y1) {
        if (!run.kind) return;
        render::RectDraw d;
        d.x0 = run.x0 * cell, d.y0 = run.y0 * cell, d.x1 = run.x1 * cell, d.y1 = y1 * cell, d.rgba = colors[run.kind], d.fill = true;
        gTerrainFlags.fills.push_back(d);
    };
    for (int y = 0; y <= h; ++y) {
        row.clear();
        if (y < h)
            for (int x = 0; x < w;) {
                const int k = kind[size_t(y) * w + x];
                int e = x + 1;
                while (e < w && kind[size_t(y) * w + e] == k) ++e;
                row.push_back({x, e, k, y});
                x = e;
            }
        next.clear();
        size_t i = 0;
        for (Run run : row) {
            while (i < open.size() && open[i].x0 < run.x0) emit(open[i], y), ++i;
            if (i < open.size() && open[i].x0 == run.x0 && open[i].x1 == run.x1 && open[i].kind == run.kind) run.y0 = open[i].y0, ++i;
            next.push_back(run);
        }
        for (; i < open.size(); ++i) emit(open[i], y);
        std::swap(open, next);
    }
}

// The kind of a whole tile (megatile `mega`) for the game's vision: 0 unknown, 1 low, 2 middle, 3 high ground,
// 4 blocks sight. The game gives each megatile these flags when the map loads (patch 1.17): high when 12 or more of
// its 16 minitiles have VF4 flag 0x4; else middle when the count of minitiles with 0x4 plus the count with 0x2 is
// 12 or more; else low. One minitile with flag 0x8 is enough to make the tile block sight. A unit on the ground sees
// from the height of the minitile under it: from low ground its sight stops at middle, high and blocking tiles;
// from middle ground at high and blocking tiles; from high ground at blocking tiles only. A tile that stops the
// sight is itself seen. Air units see past all of them.
uint8_t sightHeightKind(const Tileset& ts, int mega) {
    if (mega < 0 || size_t(mega) >= ts.minitileFlags.size()) return 0;
    int high = 0, middle = 0;
    bool blocks = false;
    for (int k = 0; k < 16; ++k) {
        const uint16_t f = ts.minitileFlags[size_t(mega)][size_t(k)];
        high += (f & 4) ? 1 : 0, middle += (f & 2) ? 1 : 0, blocks = blocks || (f & 8);
    }
    return blocks ? 4 : high >= 12 ? 3 : high + middle >= 12 ? 2 : 1;
}

void makeTerrainFlagsShapes(const Editor& ed) {
    const int key = int(gTerrainFlags.view) | (gLightTheme ? 16 : 0);
    // (an earlier state whose tiles come one after the other: its isometric terrain is there from the start)
    const uint64_t rev = ed.looking() && gTerrainFlags.view == TerrainFlagsView::Isom ? ed.stateId() : ed.terrainRevision();
    if (gTerrainFlags.shapesFor == &ed && gTerrainFlags.shapesRev == rev && gTerrainFlags.tilesetOf == &ed.tileset() &&
        gTerrainFlags.era == ed.era() && gTerrainFlags.key == key)
        return;
    gTerrainFlags.shapesFor = &ed, gTerrainFlags.shapesRev = rev, gTerrainFlags.tilesetOf = &ed.tileset();
    gTerrainFlags.era = ed.era(), gTerrainFlags.key = key;
    gTerrainFlags.fills.clear();
    const TerrainLayer& ter = ed.terrain();
    const Tileset& ts = ed.tileset();
    const int tw = ter.width, th = ter.height;
    const uint8_t a = gLightTheme ? 0x70 : 0x60;
    const uint32_t good = overlayRgba(kOcBuildable, a), bad = overlayRgba(kOcUnbuildable, a);
    if (gTerrainFlags.view == TerrainFlagsView::Isom) {
        const std::vector<uint8_t> not_ = ed.tilesNotFromIsom();
        std::vector<uint8_t> kind(size_t(tw) * th, 0);
        for (size_t i = 0; i < kind.size() && i < not_.size(); ++i) kind[i] = not_[i] ? 1 : 0;
        const uint32_t colors[2] = {0, overlayRgba(kOcIsom, uint8_t(a + 0x20))};
        terrainFlagsFills(kind, tw, th, 32, colors);
        return;
    }
    if (gTerrainFlags.view == TerrainFlagsView::Creep) {
        const std::vector<uint8_t> carriers = creepCarriers(ts, ter);
        std::vector<uint8_t> kind(size_t(tw) * th, 0);
        for (size_t i = 0; i < kind.size() && i < carriers.size(); ++i) kind[i] = carriers[i] ? 1 : 0;
        const uint32_t colors[2] = {0, overlayRgba(kOcCreep, uint8_t(a + 0x10))};
        terrainFlagsFills(kind, tw, th, 32, colors);
        return;
    }
    if (gTerrainFlags.view == TerrainFlagsView::Cover || gTerrainFlags.view == TerrainFlagsView::Doodads) {
        const bool cover = gTerrainFlags.view == TerrainFlagsView::Cover;
        std::vector<uint8_t> kind(size_t(tw) * th, 0);
        for (int i = 0; i < tw * th; ++i) {
            const uint16_t v = ter.tiles[size_t(i)];
            const TileGroup* g = ts.groupFor(v);
            if (g && ts.megatileFor(v) >= 0) kind[size_t(i)] = (cover ? (g->buildability & Tileset::kProvidesCover) != 0 : g->type == 1) ? 1 : 0;
        }
        const uint32_t colors[2] = {0, overlayRgba(cover ? kOcCover : kOcDoodads, uint8_t(a + 0x10))};
        terrainFlagsFills(kind, tw, th, 32, colors);
        return;
    }
    if (gTerrainFlags.view == TerrainFlagsView::SightHeight) {
        std::vector<uint8_t> kind(size_t(tw) * th, 0);
        for (int i = 0; i < tw * th; ++i) kind[size_t(i)] = sightHeightKind(ts, ts.megatileFor(ter.tiles[size_t(i)]));
        const uint32_t colors[5] = {0, overlayRgba(kOcLow, a), overlayRgba(kOcMiddle, a), overlayRgba(kOcHigh, a),
                                    overlayRgba(kOcBlocksView, uint8_t(a + 0x30))};
        terrainFlagsFills(kind, tw, th, 32, colors);
        return;
    }
    if (gTerrainFlags.view == TerrainFlagsView::Buildable) {
        std::vector<uint8_t> kind(size_t(tw) * th, 0);
        for (int i = 0; i < tw * th; ++i) {
            const uint16_t v = ter.tiles[size_t(i)];
            const TileGroup* g = ts.groupFor(v);
            kind[size_t(i)] = g && ts.megatileFor(v) >= 0 && !(g->buildability & Tileset::kUnbuildable) ? 1 : 2;
        }
        const uint32_t colors[3] = {0, good, bad};
        terrainFlagsFills(kind, tw, th, 32, colors);
        return;
    }
    // The minitiles: their kinds from the VF4 flags.
    const int w = tw * 4, h = th * 4;
    std::vector<uint8_t> kind(size_t(w) * h, 0);
    for (int ty = 0; ty < th; ++ty)
        for (int tx = 0; tx < tw; ++tx) {
            const int mega = ts.megatileFor(ter.tiles[size_t(ty) * tw + tx]);
            const bool known = mega >= 0 && size_t(mega) < ts.minitileFlags.size();
            for (int k = 0; k < 16; ++k) {
                const uint16_t f = known ? ts.minitileFlags[size_t(mega)][size_t(k)] : 0;
                uint8_t& out = kind[size_t(ty * 4 + k / 4) * w + size_t(tx * 4 + k % 4)];
                switch (gTerrainFlags.view) {
                case TerrainFlagsView::Walkable: out = (f & Tileset::kWalkable) ? 0 : 2; break;
                case TerrainFlagsView::Height: out = !known ? 0 : (f & 4) ? 3 : (f & 2) ? 2 : 1; break;
                case TerrainFlagsView::BlocksView: out = (f & 8) ? 1 : 0; break;
                default: break;
                }
            }
        }
    if (gTerrainFlags.view == TerrainFlagsView::Height) {
        const uint32_t colors[4] = {0, overlayRgba(kOcLow, a), overlayRgba(kOcMiddle, a), overlayRgba(kOcHigh, a)};
        terrainFlagsFills(kind, w, h, 8, colors);
    } else if (gTerrainFlags.view == TerrainFlagsView::BlocksView) {
        const uint32_t colors[2] = {0, overlayRgba(kOcBlocksView, uint8_t(a + 0x30))};
        terrainFlagsFills(kind, w, h, 8, colors);
    } else {  // (Walkable: the ground units cannot walk on, dark)
        const uint32_t colors[3] = {0, 0, overlayRgba(kOcUnwalkable, 0xA8)};
        terrainFlagsFills(kind, w, h, 8, colors);
    }
}

// The overlay's tint of minitile k (0-15) of tile v, as the map shows it (the Tiles list draws it over its tiles,
// GitHub #176): false where it draws nothing. `color` is a COLORREF (0x00BBGGRR), `alpha` its opacity.
bool terrainFlagsMinitile(const Tileset& ts, uint16_t v, int k, draw::Color& color, uint8_t& alpha) {
    if (gTerrainFlags.view == TerrainFlagsView::Off) return false;
    const uint8_t a = gLightTheme ? 0x70 : 0x60;
    auto rgb = [&](uint32_t rgba, uint8_t al) { color = draw::Color(((rgba >> 24) & 0xFF) | ((rgba >> 8) & 0xFF00) | ((rgba << 8) & 0xFF0000)), alpha = overlayAlpha(al); return true; };
    const int mega = ts.megatileFor(v);
    if (gTerrainFlags.view == TerrainFlagsView::Buildable) {
        const TileGroup* g = ts.groupFor(v);
        return rgb(overlayRgba(g && mega >= 0 && !(g->buildability & Tileset::kUnbuildable) ? kOcBuildable : kOcUnbuildable, 0), a);
    }
    if (gTerrainFlags.view == TerrainFlagsView::Cover || gTerrainFlags.view == TerrainFlagsView::Doodads) {
        const TileGroup* g = ts.groupFor(v);
        if (!g || mega < 0) return false;
        if (gTerrainFlags.view == TerrainFlagsView::Cover) return (g->buildability & Tileset::kProvidesCover) && rgb(overlayRgba(kOcCover, 0), uint8_t(a + 0x10));
        return g->type == 1 && rgb(overlayRgba(kOcDoodads, 0), uint8_t(a + 0x10));
    }
    if (gTerrainFlags.view == TerrainFlagsView::SightHeight) {  // (the whole tile's kind on each of its minitiles)
        switch (sightHeightKind(ts, mega)) {
        case 1: return rgb(overlayRgba(kOcLow, 0), a);
        case 2: return rgb(overlayRgba(kOcMiddle, 0), a);
        case 3: return rgb(overlayRgba(kOcHigh, 0), a);
        case 4: return rgb(overlayRgba(kOcBlocksView, 0), uint8_t(a + 0x30));
        default: return false;
        }
    }
    const bool known = mega >= 0 && size_t(mega) < ts.minitileFlags.size();
    const uint16_t f = known ? ts.minitileFlags[size_t(mega)][size_t(k)] : 0;
    switch (gTerrainFlags.view) {
    case TerrainFlagsView::Walkable: return !(f & Tileset::kWalkable) && rgb(overlayRgba(kOcUnwalkable, 0), 0xA8);
    case TerrainFlagsView::Height: return known && rgb(overlayRgba((f & 4) ? kOcHigh : (f & 2) ? kOcMiddle : kOcLow, 0), a);
    case TerrainFlagsView::BlocksView: return (f & 8) && rgb(overlayRgba(kOcBlocksView, 0), uint8_t(a + 0x30));
    default: return false;
    }
}

void addTerrainFlagsLayer(render::Scene& s) {
    const AppState& app = appState();
    if (gTerrainFlags.view == TerrainFlagsView::Off || !app.ed || !app.ed->isOpen()) return;
    makeTerrainFlagsShapes(*app.ed);
    int vw, vh;
    viewSize(vw, vh);
    const float vx0 = app.camX, vy0 = app.camY, vx1 = app.camX + vw / app.zoom, vy1 = app.camY + vh / app.zoom;
    for (const render::RectDraw& d : gTerrainFlags.fills)
        if (d.x1 >= vx0 && d.x0 <= vx1 && d.y1 >= vy0 && d.y0 <= vy1) s.rects.push_back(d);
}

// A view of the menu: it shows (the same view again hides the layer).
void terrainFlagsSet(TerrainFlagsView v) {
    gTerrainFlags.view = gTerrainFlags.view == v ? TerrainFlagsView::Off : v;
    gTerrainFlags.key = -1;
    shellMenusChanged();
    appState().dirty = true;
    shellPaletteRebuilt();  // (the Tiles list shows the overlay on its tiles too)
    switch (gTerrainFlags.view) {
    case TerrainFlagsView::Off: setMessage(tr(L"Terrain flags are hidden (View > Display)")); break;
    case TerrainFlagsView::Walkable: setMessage(tr(L"Terrain flags: the ground that units cannot walk on is dark")); break;
    case TerrainFlagsView::Height: setMessage(tr(L"Terrain flags: low ground (blue), middle ground (yellow), high ground (red)")); break;
    case TerrainFlagsView::BlocksView: setMessage(tr(L"Terrain flags: the ground that blocks the line of sight (purple)")); break;
    case TerrainFlagsView::Buildable: setMessage(tr(L"Terrain flags: buildable (green), not buildable (red)")); break;
    case TerrainFlagsView::Isom: setMessage(tr(L"Terrain flags: the tiles that the isometric terrain does not give (orange)")); break;
    case TerrainFlagsView::Creep: setMessage(tr(L"Terrain flags: the ground that can carry creep (purple)")); break;
    case TerrainFlagsView::Cover: setMessage(tr(L"Terrain flags: the ground that provides cover (cyan): units on it are harder to hit")); break;
    case TerrainFlagsView::Doodads: setMessage(tr(L"Terrain flags: the tiles of doodads (yellow)")); break;
    case TerrainFlagsView::SightHeight:
        setMessage(tr(L"Terrain flags: sight height of each tile: low (blue), middle (yellow), high (red), blocks sight (magenta)"));
        break;
    }
}
