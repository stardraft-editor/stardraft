// render --graphics hd: the map's area from StarCraft: Remastered's HD art, drawn on the CPU (main.cpp's renderBase does the
// SD graphics). Up to zoom 2 the HD2 files (2 pixels a map pixel), closer the HD files (4). The rules are the editor's:
// the alpha test, the team color, shadows and glows as its renderer has them (src/render/renderer.cpp).

struct HdRender {
    Editor& ed;
    GraphicsQuality quality;
    int art;    // the art's pixels in a map pixel
    int scale;  // the base is the art at 1/scale (a power of 2)
    int left, top;  // the base's origin, map pixels: on the base's pixels
    Image base;

    enum class Kind { Normal, Glow, Shadow };
    // One frame of an image, decoded: its color and team color mask, and where it sits from the image's origin (art pixels).
    struct Frame {
        int w = 0, h = 0, x = 0, y = 0, boxW = 0;
        std::vector<uint8_t> color, mask;
        bool sd = false;  // no HD art: the SD frame, enlarged (its team color is in it)
    };
    std::map<std::tuple<int, int, int>, Frame> frames;  // (image, frame, owner of an SD frame)

    const Frame& frame(int image, int index, uint8_t owner, Kind kind) {
        if (const auto it = frames.find({image, index, -1}); it != frames.end() && !it->second.sd) return it->second;
        if (const auto it = frames.find({image, index, owner}); it != frames.end()) return it->second;
        Frame f;
        AnimImage a;
        std::string err;
        if (index >= 0 && loadAnimImage(ed.gameData(), image, quality, a, err) && !a.frames.empty()) {
            const auto& af = a.frames[size_t(index) < a.frames.size() ? size_t(index) : 0];
            const float ts = a.texScale;
            f.w = int(af.width * ts), f.h = int(af.height * ts), f.boxW = int(a.boxWidth * ts);
            f.x = int(af.xOff * ts) - f.boxW / 2, f.y = int(af.yOff * ts) - int(a.boxHeight * ts) / 2;
            decodeDds(a.diffuse, int(af.x * ts), int(af.y * ts), f.w, f.h, f.color);
            if (!a.teamColor.data.empty()) decodeDds(a.teamColor, int(af.x * ts), int(af.y * ts), f.w, f.h, f.mask);
            return frames[{image, index, -1}] = std::move(f);
        }
        f.sd = true;
        UnitSprites& sp = ed.unitSprites();
        if (const Grp* g = sp.grp(image)) {
            Sprite s;
            s.width = g->width, s.height = g->height, s.originX = s.width / 2, s.originY = s.height / 2;
            s.rgba.assign(size_t(s.width) * s.height * 4, 0);
            sp.drawImage(s, image, index, false, owner, ed.tileset(), 0, 0, kind == Kind::Glow ? UnitSprites::Blend::Glow : kind == Kind::Shadow ? UnitSprites::Blend::Shadow : UnitSprites::Blend::Normal);
            f.w = s.width * art, f.h = s.height * art, f.boxW = f.w, f.x = -s.originX * art, f.y = -s.originY * art;
            f.color.resize(size_t(f.w) * f.h * 4);
            for (int y = 0; y < f.h; ++y)
                for (int x = 0; x < f.w; ++x) std::memcpy(&f.color[(size_t(y) * f.w + x) * 4], &s.rgba[(size_t(y / art) * s.width + x / art) * 4], 4);
        }
        return frames[{image, index, owner}] = std::move(f);
    }

    // An image's frame with its origin at map pixel (x, y): the art averaged to the base's pixels, then put on them.
    void draw(int image, int index, bool flip, uint8_t owner, int x, int y, Kind kind) {
        const Frame& f = frame(image, index, owner, kind);
        if (f.w <= 0 || f.h <= 0) return;
        const uint32_t rgb = ed.playerRgb(owner);
        const int team[3] = {int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)};
        const int l = (x - left) * art + (flip ? -f.x - f.w : f.x), t = (y - top) * art + f.y;  // (its place on the art, from the base's origin)
        const auto down = [&](int v) { return v >= 0 ? v / scale : -((-v + scale - 1) / scale); };
        const int bx0 = std::max(0, down(l)), by0 = std::max(0, down(t));
        const int bx1 = std::min(base.width - 1, down(l + f.w - 1)), by1 = std::min(base.height - 1, down(t + f.h - 1));
        const uint32_t area = uint32_t(scale * scale);
        for (int by = by0; by <= by1; ++by)
            for (int bx = bx0; bx <= bx1; ++bx) {
                uint32_t sum[3] = {0, 0, 0}, cover = 0;  // (the colors times their alpha)
                for (int py = std::max(by * scale, t); py < std::min((by + 1) * scale, t + f.h); ++py)
                    for (int px = std::max(bx * scale, l); px < std::min((bx + 1) * scale, l + f.w); ++px) {
                        const size_t at = (size_t(py - t) * f.w + (flip ? f.w - 1 - (px - l) : px - l)) * 4;
                        const uint8_t* c = &f.color[at];
                        if (kind == Kind::Shadow) {  // half black (an SD shadow has that alpha already)
                            cover += f.sd ? c[3] : c[3] / 2;
                            continue;
                        }
                        const uint32_t alpha = kind == Kind::Glow ? c[3] : c[3] < 102 ? 0 : 255;  // (the renderer's alpha test)
                        if (!alpha) continue;
                        const int m = f.mask.empty() ? 0 : f.mask[at];
                        for (int k = 0; k < 3; ++k) sum[k] += uint32_t(c[k] * (255 - m) + c[k] * team[k] / 255 * m) / 255 * alpha;
                        cover += alpha;
                    }
                if (!cover) continue;
                uint8_t* d = &base.rgba[(size_t(by) * base.width + bx) * 4];
                const uint32_t under = kind == Kind::Glow ? 255 * area : 255 * area - cover;  // (a glow adds its light)
                for (int k = 0; k < 3; ++k) d[k] = uint8_t(std::min<uint32_t>(255, (sum[k] + d[k] * under) / (255 * area)));
            }
    }

    // One image of a unit or a sprite: its place from the unit's (map pixels).
    struct Piece {
        int image, frame;
        bool flip;
        int x, y;
        Kind kind;
    };
    Kind kindOf(int image) {
        const int fn = ed.unitSprites().drawFunction(image);
        return fn == 10 ? Kind::Shadow : fn == 9 ? Kind::Glow : Kind::Normal;
    }
    // A unit's pieces, as UnitSprites::makeUnitSprite has them.
    std::vector<Piece> unitPieces(uint16_t type) {
        UnitSprites& sp = ed.unitSprites();
        const int image = sp.imageFor(type);
        if (!sp.grp(image)) return {};
        bool flip = false;
        const int frame = sp.defaultFrame(type, image, flip);
        std::vector<Piece> out{{image, frame, flip, 0, 0, Kind::Normal}};
        if (const int sub = sp.subunitImage(type); sp.grp(sub)) {
            bool f = false;
            const int at = sp.defaultFrame(type, sub, f);
            const auto [x, y] = sp.specialOffset(image, frame);
            out.push_back({sub, at, f, flip ? -x : x, y, Kind::Normal});
        }
        addOverlays(out, image, frame, flip, [&](int img, bool& f) { return sp.defaultFrame(type, img, f); });
        return out;
    }
    std::vector<Piece> spritePieces(uint16_t id) {
        UnitSprites& sp = ed.unitSprites();
        const int image = sp.imageForSprite(id);
        if (!sp.grp(image)) return {};
        const ImageScript& script = sp.script(image);
        const int frame = script.startFrameOn(ed.era());
        std::vector<Piece> out{{image, frame, script.startFlipped, 0, 0, kindOf(image)}};
        addOverlays(out, image, frame, script.startFlipped, [&](int img, bool& f) { return f = sp.script(img).startFlipped, sp.script(img).initFrame; });
        return out;
    }
    template <class FrameOf>
    void addOverlays(std::vector<Piece>& out, int image, int frame, bool flip, FrameOf frameOf) {
        const ImageScript& script = ed.unitSprites().script(image);
        for (const ImageScript::Overlay& o : script.over) {
            bool f = false;
            const int at = frameOf(o.image, f);
            out.push_back({o.image, at, f, flip ? -o.x : o.x, o.y, kindOf(o.image)});
        }
        for (const ImageScript::Overlay& o : script.under)  // (the shadows go under the rest)
            if (ed.unitSprites().isShadow(o.image)) out.insert(out.begin(), Piece{o.image, frame, flip, flip ? -o.x : o.x, o.y, Kind::Shadow});
    }
    void drawPieces(const std::vector<Piece>& pieces, uint8_t owner, int x, int y) {
        for (const Piece& p : pieces) draw(p.image, p.frame, p.flip, owner, x + p.x, y + p.y, p.kind);
    }

    void terrain() {
        std::string err;
        const std::shared_ptr<const HdTiles> hd = sharedHdTiles(ed.gameData(), ed.era(), quality, false, &err);
        if (!hd || hd->tiles.empty()) fail("--graphics hd needs StarCraft: Remastered's files, and this install does not have them (" + err + ")");
        const Tileset& ts = ed.tileset();
        const TerrainLayer& map = ed.terrain();
        const int size = 32 * art / scale;  // (a tile on the base: a whole number, as the scale is at most 32)
        const int step = hd->tileSize / size;
        std::map<int, std::vector<uint8_t>> cache;  // megatile -> the tile on the base, RGB
        const auto tile = [&](int mega) -> const std::vector<uint8_t>& {
            auto [it, fresh] = cache.try_emplace(mega);
            std::vector<uint8_t>& out = it->second;
            if (!fresh) return out;
            out.assign(size_t(size) * size * 3, 0);
            if (mega < 0 || size_t(mega) >= hd->tiles.size()) {
                for (size_t i = 0; i < out.size(); i += 3) out[i] = 255, out[i + 2] = 255;  // (magenta, as the SD picture)
                return out;
            }
            DdsTexture t;
            t.format = hd->format, t.width = t.height = hd->tileSize, t.data = hd->tiles[size_t(mega)];
            std::vector<uint8_t> px;
            decodeDds(t, 0, 0, t.width, t.height, px);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    for (int k = 0; k < 3; ++k) {
                        uint32_t sum = 0;
                        for (int v = 0; v < step; ++v)
                            for (int u = 0; u < step; ++u) sum += px[(size_t(y * step + v) * t.width + x * step + u) * 4 + k];
                        out[(size_t(y) * size + x) * 3 + k] = uint8_t(sum / uint32_t(step * step));
                    }
            return out;
        };
        const int ox = left * art / scale, oy = top * art / scale;  // (the origin on the base's pixels: whole)
        for (int ty = std::max(0, top / 32); ty < map.height && ty * size - oy < base.height; ++ty)
            for (int tx = std::max(0, left / 32); tx < map.width && tx * size - ox < base.width; ++tx) {
                const std::vector<uint8_t>& px = tile(ts.megatileFor(map.tiles[size_t(ty) * map.width + tx]));
                const int x0 = std::max(0, ox - tx * size), x1 = std::min(size, base.width + ox - tx * size);
                for (int y = std::max(0, oy - ty * size); y < std::min(size, base.height + oy - ty * size); ++y)
                    for (int x = x0; x < x1; ++x) {
                        uint8_t* d = &base.rgba[(size_t(ty * size + y - oy) * base.width + (tx * size + x - ox)) * 4];
                        for (int k = 0; k < 3; ++k) d[k] = px[(size_t(y) * size + x) * 3 + k];
                    }
            }
    }
};

// The area in HD, as a base for render(): `perMap` base pixels a map pixel, its origin at map pixel (left, top).
Image renderBaseHd(Editor& ed, const RenderOptions& o, double& perMap, int& left, int& top) {
    const int art = o.zoom <= 2 ? 2 : 4;
    int scale = 1;
    while (scale < 32 && o.zoom * scale * 2 <= art) scale *= 2;
    const int step = std::max(1, scale / art);  // (map pixels in a base pixel)
    const auto down = [&](double v) { return int(std::floor(v / step)) * step; };
    perMap = double(art) / scale, left = down(o.left), top = down(o.top);
    HdRender r{ed, art == 2 ? GraphicsQuality::HD2 : GraphicsQuality::HD, art, scale, left, top, {}, {}};
    const double w = std::max(1.0, std::ceil((o.right - left) * perMap)), h = std::max(1.0, std::ceil((o.bottom - top) * perMap));
    if (w * h > 128.0 * 1024 * 1024) fail("the picture would be too large in HD: use a smaller --zoom, --size or --area");
    r.base.width = int(w), r.base.height = int(h);
    r.base.rgba.resize(size_t(r.base.width) * r.base.height * 4);
    for (size_t i = 0; i < r.base.rgba.size(); i += 4) r.base.rgba[i + 3] = 255;  // (outside the map: black)
    r.terrain();
    for (const RenderItem& it : renderItems(ed, o)) {
        if (it.unit) {
            const Unit& u = ed.units()[it.index];
            r.drawPieces(r.unitPieces(u.type), u.owner, u.x, u.y);
        } else {
            const MapSprite& m = ed.sprites()[it.index];
            r.drawPieces(m.flags & SpriteFlag::DrawAsSprite ? r.spritePieces(m.id) : r.unitPieces(m.id), uint8_t(std::min<int>(m.owner, 11)), m.x, m.y);
        }
    }
    return std::move(r.base);
}
