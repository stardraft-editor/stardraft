// The others' tools on a shared map (a collaborative session; SVC-61, SVC-128): each person's brush at their cursor, and, of the person
// whose view the user follows, the unit, doodad or sprite that they are about to place and the ranges of their selected
// units. sdl_collab.inc fills the list; buildScene draws it.

struct OthersTool {
    enum Brush : uint8_t { NoBrush, Isometric, Tiles, Circle } brush = NoBrush;
    enum Held : uint8_t { Nothing, HeldUnit, HeldDoodad, HeldSprite, HeldUnitSprite } held = Nothing;
    stardraft::Brush size;  // (Circle: its radius in 64 map pixels)
    bool snaps = false, snapsToTiles = false;
    uint16_t type = 0;
    uint8_t owner = 0;
    float x = 0, y = 0;     // the person's cursor (map pixels)
    uint32_t rgba = 0;      // the outline's color: the person's
    bool operator==(const OthersTool& o) const {
        return brush == o.brush && held == o.held && size.shape == o.size.shape && size.size == o.size.size && size.sizeY == o.size.sizeY &&
               snaps == o.snaps && snapsToTiles == o.snapsToTiles && type == o.type && owner == o.owner && x == o.x &&
               y == o.y && rgba == o.rgba;
    }
};
struct OthersTools {
    const Editor* ed = nullptr;  // the shared map (nullptr: none)
    std::vector<OthersTool> list;
    std::vector<uint32_t> selected;  // the followed person's selected units, by serial (while they are in the Units mode)
    bool operator==(const OthersTools&) const = default;
} gOthersTools;
std::vector<std::pair<int, uint16_t>> gOthersTiles;  // the tiles of the doodad that the followed person holds (as ghostTiles)

// The followed person's selected units, by their places in the map's list (for the ranges).
std::vector<int> othersSelection(const Editor& ed) {
    std::vector<int> out;
    if (gOthersTools.ed != &ed || gOthersTools.selected.empty()) return out;
    const auto& units = ed.units();
    for (size_t i = 0; i < units.size(); ++i)
        if (std::find(gOthersTools.selected.begin(), gOthersTools.selected.end(), units[i].serial) != gOthersTools.selected.end()) out.push_back(int(i));
    return out;
}

void addOthersTools(render::Scene& s) {
    gOthersTiles.clear();
    AppState& app = shellState();
    Editor& ed = *app.ed;
    if (gOthersTools.ed != &ed) return;
    const int w = ed.width(), h = ed.height();
    for (const OthersTool& t : gOthersTools.list) {
        const int x = std::clamp(int(t.x), 0, w * 32 - 1), y = std::clamp(int(t.y), 0, h * 32 - 1);
        if (t.brush == OthersTool::Isometric && ed.canPaintTerrain()) {
            diamondOutline(s, ed.brushCorners(x, y, t.size), t.rgba);
        } else if (t.brush == OthersTool::Tiles) {
            const int n = std::max(1, int(std::lround(t.size.size))), m = std::max(1, int(std::lround(t.size.height())));
            int tx, ty;
            brushTileAt(t.x, t.y, n, m, w, h, tx, ty);
            std::vector<std::pair<int, int>> tiles = brushTiles(tx, ty, n, m, t.size.shape, w, h);
            tileOutline(s, tiles, t.rgba);
        } else if (t.brush == OthersTool::Circle) {
            const float r = t.size.size * 64;
            const int n = std::clamp(int(6.2831853f * r * app.zoom / 4), 24, 360);  // (as the user's own: buildScene)
            for (int k = 0; k < n; ++k) {
                const float a0 = k * 6.2831853f / n, a1 = (k + 1) * 6.2831853f / n;
                render::RectDraw l;
                l.x0 = t.x + r * std::cos(a0), l.y0 = t.y + r * std::sin(a0), l.x1 = t.x + r * std::cos(a1), l.y1 = t.y + r * std::sin(a1);
                l.rgba = t.rgba, l.thickness = 1, l.line = true;
                s.rects.push_back(l);
            }
        }
        // What they are about to place, where a click of theirs puts it, in a box of their color.
        if (t.held == OthersTool::HeldUnit && t.type < ed.unitTypes().size()) {
            const UnitType& type = ed.unitTypes()[t.type];
            float gx = float(x), gy = float(y);
            snapUnitPoint(gx, gy, t.snaps);
            uint16_t ux = uint16_t(std::clamp(gx, 0.0f, w * 32.0f - 1)), uy = uint16_t(std::clamp(gy, 0.0f, h * 32.0f - 1));
            stardraft::setBuildingSnap(t.snapsToTiles);  // (the person's option, for this one point)
            snapToGrid(type, ux, uy);
            stardraft::setBuildingSnap(app.snapBuildings);
            const Unit u = makeUnit(type, t.owner, ux, uy);
            addUnitSprites(s, u, 0, 0, 0.55f);
            outline(s, ed.unitBox(u), t.rgba, 1.5f);
        } else if (t.held == OthersTool::HeldDoodad) {
            const DoodadType* d = ed.doodadTypes().find(t.type);
            if (!d) continue;
            int tx, ty;
            ed.doodadOrigin(*d, x, y, tx, ty);
            for (int r = 0; r < d->height; ++r) {
                const size_t g = size_t(d->firstGroup) + r;
                if (g >= ed.tileset().groups.size()) break;
                for (int c = 0; c < d->width && c < 16; ++c)
                    if (ed.tileset().groups[g].megatiles[size_t(c)] && tx + c >= 0 && ty + r >= 0 && tx + c < w && ty + r < h)
                        gOthersTiles.push_back({(ty + r) * w + tx + c, uint16_t(g << 4 | c)});
            }
            if (d->overlaySprite) {
                render::SpriteDraw o;
                o.image = mapSpriteSprites().mapSpriteImage(d->overlaySprite, d->overlayUnit, ed.era(), o.frame, o.flip);
                o.x = tx * 32.0f + d->width * 16.0f, o.y = ty * 32.0f + d->height * 16.0f, o.alpha = 0.6f;
                if (o.image >= 0) s.sprites.push_back(o);
            }
            outline(s, {tx * 32, ty * 32, (tx + d->width) * 32, (ty + d->height) * 32}, t.rgba, 1.5f);
        } else if (t.held == OthersTool::HeldSprite || t.held == OthersTool::HeldUnitSprite) {
            const bool unit = t.held == OthersTool::HeldUnitSprite;
            if (unit && t.type >= ed.unitTypes().size()) continue;
            render::SpriteDraw d;
            d.image = mapSpriteSprites().mapSpriteImage(t.type, unit, ed.era(), d.frame, d.flip);
            const int sx = spriteSnapX(float(x), t.snaps), sy = spriteSnapY(float(y), t.snaps);
            d.x = float(sx), d.y = float(sy), d.owner = drawOwner(t.owner), d.alpha = 0.6f, d.air = true;
            if (d.image >= 0) addImage(s, d, &mapSpriteSprites());
            outline(s, {sx - 12, sy - 12, sx + 12, sy + 12}, t.rgba, 1.5f);
        }
    }
}
