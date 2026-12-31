// The Mod terrain mapper (views_isom_rules.inc): the example. A worker paints the terrain on a small map of its own, so
// that each of the terrain's rects shows, and makes the example's places and pictures from it.

void IsomRulesView::build(const BuildIn& in, BuildOut& out) {
    const auto* t = &in.t;
    std::string err;
    if (!puzzleEd_) puzzleEd_ = std::make_unique<Editor>(*in.data), puzzleEd_->setUndoLimit(1), puzzleEd_->setTerrainOnly(true);  // (painted again and again: no undo history)
    Editor* ed = puzzleEd_.get();
    const uint16_t root = in.root;
    constexpr int W = 40, H = 54;  // (the shape at the middle (cy); under it, the row of the thin shapes (kThinRow), then the cliff tops (kTopRow))
    // (a new map each build: a paint depends a little on what its map painted before, so a canvas is the same
    // whatever terrain showed before it)
    if (!ed->newMap(W, H, in.era, root, err)) return;
    const int cx = W * 16, cy = 15 * 32;  // (the middle: room for the shape above it, the rows under it)
    // (a game terrain on its ground in a shape; the map's tiles of a part)
    auto paintGame = [&](Editor* on, uint16_t ground, uint16_t terrain, const std::vector<std::pair<int, int>>& shape) {
        on->paintBrush(cx, cy, ground, Brush{Brush::Diamond, 64.0f});
        for (const auto& sp : shape) {  // (as the example: each spot with its brush)
            const auto [x, y] = spotAt(sp);
            on->paintBrush(cx + x, cy + y, terrain, spotBrush(sp.first));
        }
    };
    auto pictureOf = [&](Editor* on, const draw::Rect& crop) {
        const stardraft::TerrainLayer l = stardraft::readTerrain(on->chk(), "TILE");
        std::vector<uint16_t> part;
        for (int y = crop.top; y < crop.bottom; ++y)
            for (int x = crop.left; x < crop.right; ++x) part.push_back(l.tiles[size_t(y) * W + x]);
        return isomrules::tilesBitmap(on->tileset(), part, crop.width(), crop.height());
    };
    // (a game tileset's map: the game's own tile groups only (the mod's groups past them have the same edge codes:
    // the brush would put them in); its own map of the same size: the shape falls on the same tiles)
    auto gameMap = [&](uint8_t e, uint16_t ground, size_t groups) -> Editor* {
        if (!gameEd_) gameEd_ = std::make_unique<Editor>(*in.data);
        Editor* g = gameEd_.get();
        if (!g->isOpen() || g->era() != e || gameEdGroups_ != groups) {
            g->limitGroups(groups);
            if (!g->newMap(W, H, e, ground, err)) return nullptr;
            g->useModTerrains({});
            gameEdGroups_ = groups;
        }
        return g;
    };
    // (`from`: the canvas; the reference is then its corners as the game's: the terrain's corners the reference's
    // terrain, all others its ground, painted by the game's tile rules. The same rects as the canvas, and the
    // variants of the walls as the game puts them together. Else: the shape painted on the reference's ground)
    auto addReference = [&](const std::vector<std::pair<int, int>>& shape, const Editor* from = nullptr) {
        if (!in.refTerrain || !out.picture) return;
        progress(kStepReference);
        Editor* on = gameMap(in.refEra, in.refGround, in.refGroups);
        if (!on) return;
        bool painted = false;
        if (from && t && on->newMap(W, H, in.refEra, in.refGround, err)) {
            seedTileRandom(1);
            const IsomGrid& src = from->isomGrid();
            int ox = 0, oy = 0;
            on->isomGrid().cornerAtPixel(0, 0, ox, oy);  // (pasteTerrain's origin at pixel (0, 0))
            Editor::TerrainClip clip;
            for (int y = -1; y <= src.rectRows() + 1; ++y)
                for (int x = -1; x <= src.rectCols() + 1; ++x)
                    if (src.isCorner(x, y)) clip.corners.push_back({x - ox, y - oy, src.terrainAt(x, y) == t->t.id ? in.refTerrain : in.refGround});
            clip.width = W * 32, clip.height = H * 32;
            on->setTerrainCopies({clip, {}});
            painted = on->pasteTerrain(0, 0, false);
        }
        if (!painted) paintGame(on, in.refGround, in.refTerrain, shape);
        out.refPainted = painted;
        out.reference = pictureOf(on, out.crop);
        {
            const stardraft::TerrainLayer l = stardraft::readTerrain(on->chk(), "TILE");
            for (int y = out.crop.top; y < out.crop.bottom; ++y)
                for (int x = out.crop.left; x < out.crop.right; ++x) out.refIds.push_back(l.tiles[size_t(y) * W + x]);
        }
        if (out.reference && (out.reference->width() != out.picture->width() || out.reference->height() != out.picture->height())) out.reference.reset();
    };
    if (in.standard) {  // (the game's border: the rects whose ISOM differs from its ground alone)
        Editor* const ed = gameMap(in.era, root, in.gameGroups);
        if (!ed) return;
        ed->paintBrush(cx, cy, root, Brush{Brush::Diamond, 64.0f});
        const std::vector<uint8_t> before = ed->chk().find("ISOM") ? ed->chk().find("ISOM")->data : std::vector<uint8_t>();
        paintGame(ed, root, in.stdTerrain, shapeOf(isomrules::Family::Other));
        const std::vector<uint8_t> after = ed->chk().find("ISOM") ? ed->chk().find("ISOM")->data : std::vector<uint8_t>();
        int x0 = W, y0 = H, x1 = -1, y1 = -1;
        const int cols = W / 2 + 1;  // (ISOM: a rect each 2 tiles across and 1 down, 4 values of 2 bytes each)
        for (size_t r = 0; r * 8 + 8 <= std::min(before.size(), after.size()); ++r)
            if (!std::equal(before.begin() + long(r * 8), before.begin() + long(r * 8 + 8), after.begin() + long(r * 8))) {
                const int x = int(r % size_t(cols)) * 2, y = int(r / size_t(cols));
                if (y < H) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, std::min(W - 1, x + 1)), y1 = std::max(y1, y);
            }
        if (x1 < 0) x0 = 0, y0 = 0, x1 = W - 1, y1 = H - 1;
        x0 = std::max(0, x0 - 2), y0 = std::max(0, y0 - 1), x1 = std::min(W - 1, x1 + 2), y1 = std::min(H - 1, y1 + 1);
        out.crop = {x0, y0, x1 + 1, y1 + 1};
        const stardraft::TerrainLayer l = stardraft::readTerrain(ed->chk(), "TILE");
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) out.ids.push_back(l.tiles[size_t(y) * W + x]);
        out.picture = pictureOf(ed, out.crop);
        addReference(shapeOf(isomrules::Family::Other));
        return;
    }
    std::unordered_map<uint16_t, uint32_t> index;  // (a stand-in value -> piece * 2 + half)
    for (uint32_t i = 0; i < in.free.size(); ++i) index[in.free[i]] = i;
    ed->useModTerrains(in.all);
    // (one shape for each kind: diamonds of 1, in steps of 64 to the side and 32 up or down from the middle; the
    // places that show the most rects of the mod's walls and paths: a search over all their terrains found the same
    // few each time)
    std::vector<std::pair<int, int>> shape = shapeOf(in.family);
    shape.insert(shape.end(), in.extra.begin(), in.extra.end());
    std::erase_if(shape, [&](const std::pair<int, int>& sp) { return spotKind(sp.first) == 1 && in.hidden.count(sp) > 0; });  // (the strips taken off)
    // (the bordering terrain all around: no other terrain in the picture; the shape, and one spot more when `more`)
    auto paintOn = [&](Editor* e, const std::pair<int, int>* more, size_t without = SIZE_MAX) {  // (`without`: a spot of the shape left out)
        seedTileRandom(1);  // (the terrain core picks rare tiles with rand, each thread its own: the same shape paints the same, on any thread, after any build)
        e->paintBrush(cx, cy, root, Brush{Brush::Diamond, 64.0f});
        e->paintBrush(cx, cy, t->t.ground ? t->t.ground : 1, Brush{Brush::Diamond, 56.0f});
        auto spot = [&](std::pair<int, int> sp) {
            const auto [x, y] = spotAt(sp);
            e->paintBrush(cx + x, cy + y, t->t.id, spotBrush(sp.first));
        };
        for (size_t k = 0; k < shape.size(); ++k)
            if (k != without) spot(shape[k]);
        if (more) spot(*more);
    };
    auto paint = [&]() { paintOn(ed, nullptr); };
    // (the rects of the terrain (its set's and its gaps', by game group) that the painted map shows)
    auto shownGroups = [&]() {
        const stardraft::TerrainLayer l = stardraft::readTerrain(ed->chk(), "TILE");
        std::set<uint16_t> g;
        for (uint16_t v : l.tiles)
            if (const auto it = index.find(v); it != index.end() && !(it->second & 1)) g.insert(t->t.pieces[it->second / 2][0]);
        return g;
    };
    paint();
    // (how many places of each rect the painted map shows)
    auto countsOn = [&](const Editor* e) {
        const stardraft::TerrainLayer l = stardraft::readTerrain(e->chk(), "TILE");
        std::map<uint16_t, int> n;
        for (uint16_t v : l.tiles)
            if (const auto it = index.find(v); it != index.end() && !(it->second & 1)) ++n[t->t.pieces[it->second / 2][0]];
        return n;
    };
    auto shownCounts = [&]() { return countsOn(ed); };
    // (the counts of the shape with each spot more, at once: each a map of its own (helpers_ and this one), on the
    // processor's cores. Each map is painted whole, as paint() does)
    // (n trials at once, f(map, k) each: on the maps of helpers_, a thread each, on the processor's cores)
    auto onEach = [&](size_t n, const std::function<void(Editor*, size_t)>& f) {
        if (!pool_) {  // (once: a thread and a map for each core but this one; the threads stay, so their caches do)
            const size_t n = std::clamp<size_t>(std::thread::hardware_concurrency(), 2, 8) - 1;
            for (size_t k = 0; k < n; ++k) helpers_.push_back(std::make_unique<Editor>(*in.data)), helpers_.back()->setUndoLimit(1), helpers_.back()->setTerrainOnly(true);
            pool_ = std::make_unique<TrialPool>(n);
        }
        if (helpersFor_ != in.gen) {  // (each build: its tileset and the working rules)
            helpersFor_ = in.gen;
            pool_->run([&](size_t w) {  // (each map on its own thread, all at once: a new map loads its tileset, which takes long)
                Editor& h = *helpers_[w];
                seedTileRandom(1);  // (the new map's fill picks rare tiles with rand, each thread its own: the same, after any build)
                std::string ignored;
                if (!h.isOpen() || h.era() != in.era || in.extend) h.newMap(W, H, in.era, root, ignored);  // (a search: new maps, as this one's)
                h.useModTerrains(in.all);
            });
        }
        // (each map its trials in a fixed order: trial k on the (k mod m)-th map that can take this tileset. A paint
        // depends a little on what its map painted before: so each run gives the same canvas)
        std::vector<size_t> usable;
        for (size_t w = 0; w < helpers_.size(); ++w)
            if (helpers_[w]->isOpen() && helpers_[w]->era() == in.era) usable.push_back(w);
        if (usable.empty()) {
            for (size_t k = 0; k < n && in.gen == buildGen_; ++k) f(ed, k);
            return;
        }
        pool_->run([&](size_t w) {
            const auto at = std::find(usable.begin(), usable.end(), w);
            if (at == usable.end()) return;  // (a map that could not take this tileset: the others do its share)
            for (size_t k = size_t(at - usable.begin()); k < n && in.gen == buildGen_; k += usable.size()) f(helpers_[w].get(), k);
        });
    };
    // (the strays: a few tiles of the terrain alone on the ground, as where two diamonds meet and the pieces around
    // draw as ground. As the eye sees it: a wall pixel is one of a color that the ground's tiles use little or not (a mod's
    // own dirt is drawn with the ground's colors); a tile with 32 wall pixels or more is part of the terrain, a NULL
    // half too (a piece to make). Two such tiles side by side are one shape only where their wall pixels meet at the
    // side between them, within 2 pixels, or at a corner (a box's bottom tile is dirt under its wall: a piece under it
    // stands apart; an isometric edge goes from tile to tile on a slant). A shape of
    // kStrayTiles tiles or fewer, with no tile of another shape within a tile of it: a stray. Each build, the spots go (the shape's too) whose removal leaves fewer
    // strays and every rect its places out of strays, up to its variants)
    const Tileset& ts = ed->tileset();
    auto pixelsOf = [&](uint16_t value, auto&& f) {  // (f(palette index) for each pixel of the tile)
        const int mg = ts.megatileFor(value);
        if (mg < 0 || size_t(mg) >= ts.megatiles.size()) return;
        for (uint32_t e : ts.megatiles[size_t(mg)])
            if ((e >> 1) < ts.minitiles.size())
                for (uint8_t p : ts.minitiles[e >> 1]) f(p);
    };
    const std::tuple<uint8_t, uint16_t, uint16_t> groundKey{in.era, root, t->t.ground};
    if (!groundColors_.count(groundKey)) {  // (the ground's colors: its tiles' on the map with no shape)
        const auto keep = std::move(shape);
        shape.clear();
        paint();
        std::array<bool, 256>& used = groundColors_[groundKey];
        std::array<int, 256> count{};  // (a color is the ground's when it is 1 pixel in 500 of the ground or more: a
        int all = 0;                   // few dark pixels of dirt are not asphalt's gray)
        const stardraft::TerrainLayer l = stardraft::readTerrain(ed->chk(), "TILE");
        for (int ty = std::max(0, cy / 32 - 8); ty < std::min(H, cy / 32 + 8); ++ty)  // (the middle: far from the ground's border with the root)
            for (int tx = W / 2 - 8; tx < W / 2 + 8; ++tx) pixelsOf(l.tiles[size_t(ty) * W + tx], [&](uint8_t p) { ++count[p], ++all; });
        for (int p = 0; p < 256; ++p) used[size_t(p)] = count[size_t(p)] * 500 >= all && count[size_t(p)] > 0;
        shape = keep;
        paint();
    }
    const std::array<bool, 256> groundUsed = groundColors_[groundKey];
    const auto& Q = t->t.pieces;
    struct Edges {  // (a tile's wall pixels on its four sides, a bit for each pixel; none: no part of the terrain)
        uint32_t top = 0, bottom = 0, left = 0, right = 0;
        bool part = false;
        uint8_t corners = 0;  // (a wall pixel in the 3 x 3 of a corner: 1 top left, 2 top right, 4 bottom left, 8 bottom right)
    };
    auto edgesOf = [&](uint16_t value) {
        Edges sides;
        if (isomrules::nullHalf(value)) return Edges{~0u, ~0u, ~0u, ~0u, true, 15};
        const int mg = ts.megatileFor(value);
        if (mg < 0 || size_t(mg) >= ts.megatiles.size()) return sides;
        int walls = 0;
        for (int my = 0; my < 4; ++my)
            for (int mx = 0; mx < 4; ++mx) {
                const uint32_t e = ts.megatiles[size_t(mg)][size_t(my * 4 + mx)];
                if ((e >> 1) >= ts.minitiles.size()) continue;
                const auto& mini = ts.minitiles[e >> 1];
                for (int py = 0; py < 8; ++py)
                    for (int px = 0; px < 8; ++px) {
                        if (groundUsed[mini[size_t(py * 8 + ((e & 1) ? 7 - px : px))]]) continue;
                        const int x = mx * 8 + px, y = my * 8 + py;
                        ++walls;
                        if (y == 0) sides.top |= 1u << x;
                        if (y == 31) sides.bottom |= 1u << x;
                        if (x == 0) sides.left |= 1u << y;
                        if (x == 31) sides.right |= 1u << y;
                        if ((x < 3 || x > 28) && (y < 3 || y > 28)) sides.corners |= uint8_t(1u << ((y > 28 ? 2 : 0) + (x > 28 ? 1 : 0)));
                    }
            }
        sides.part = walls >= 32;
        return sides;
    };
    std::vector<std::array<Edges, 2>> edges(Q.size());  // (each piece's halves)
    for (size_t k = 0; k < Q.size(); ++k)
        for (int h : {0, 1}) edges[k][size_t(h)] = edgesOf(Q[k][size_t(1 + h)]);
    auto meet = [](uint32_t a, uint32_t b) { return (a & (b | b << 1 | b >> 1 | b << 2 | b >> 2)) != 0; };  // (2 pixels apart at most: an isometric edge crosses a side on a slant)
    struct Look {
        std::map<uint16_t, int> counts;  // (each rect's places out of strays)
        std::vector<std::pair<int, int>> strayTiles;  // (the strays' tiles)
        int strays = 0;
    };
    constexpr size_t kStrayTiles = 6;  // (as the eye sees them: tiles, not rects; a rect can be ground on one half and wall on the other)
    auto lookOn = [&](const Editor* e) {
        const stardraft::TerrainLayer l = stardraft::readTerrain(e->chk(), "TILE");
        std::map<std::pair<int, int>, size_t> at;           // (a place's left tile -> its piece)
        std::map<std::pair<int, int>, const Edges*> wall;  // (the tiles that are part of the terrain, their sides)
        // (by tile, y * W + x: the NULL halves (a set's hole, no art yet); every tile of a piece with its sides (also one
        // with few wall pixels); the tiles of the terrain's fill pieces (its top))
        std::vector<uint8_t> hole(size_t(W) * H, 0), fillTile(size_t(W) * H, 0);
        std::vector<const Edges*> side(size_t(W) * H, nullptr);
        auto tileAt = [&](std::pair<int, int> p) { return p.first >= 0 && p.second >= 0 && p.first < W && p.second < H ? size_t(p.second) * W + size_t(p.first) : SIZE_MAX; };
        auto flag = [&](const std::vector<uint8_t>& v, std::pair<int, int> p) { const size_t i = tileAt(p); return i != SIZE_MAX && v[i] != 0; };
        for (int ty = 0; ty < H; ++ty)
            for (int tx = 0; tx < W; ++tx)
                if (const auto it = index.find(l.tiles[size_t(ty) * W + tx]); it != index.end() && !(it->second & 1)) {
                    const size_t k = it->second / 2;
                    at[{tx, ty}] = k;
                    for (int h : {0, 1}) {
                        if (const size_t i = tileAt({tx + h, ty}); i != SIZE_MAX) {
                            side[i] = &edges[k][size_t(h)];
                            fillTile[i] = k >= t->t.setPieces && k + t->t.gapPieces < Q.size();
                            hole[i] = isomrules::nullHalf(Q[k][size_t(1 + h)]);
                        }
                        if (edges[k][size_t(h)].part) wall[{tx + h, ty}] = &edges[k][size_t(h)];
                    }
                }
        Look o;
        std::set<std::pair<int, int>> stray;  // (the tiles of the strays)
        std::set<std::pair<int, int>> done;
        for (const auto& [p, pe] : wall) {
            if (done.count(p)) continue;
            std::vector<std::pair<int, int>> group{p}, todo{p};
            done.insert(p);
            while (!todo.empty()) {
                const auto [x, y] = todo.back();
                todo.pop_back();
                const Edges& me = *wall.at({x, y});
                auto link = [&](std::pair<int, int> nb, bool touch) {
                    if (touch && !done.count(nb)) done.insert(nb), group.push_back(nb), todo.push_back(nb);
                };
                if (const auto r = wall.find({x + 1, y}); r != wall.end()) link(r->first, meet(me.right, r->second->left));
                if (const auto lt = wall.find({x - 1, y}); lt != wall.end()) link(lt->first, meet(me.left, lt->second->right));
                if (const auto d = wall.find({x, y + 1}); d != wall.end()) link(d->first, meet(me.bottom, d->second->top));
                if (const auto u = wall.find({x, y - 1}); u != wall.end()) link(u->first, meet(me.top, u->second->bottom));
                for (const auto [dx, dy] : {std::pair{1, 1}, std::pair{-1, 1}, std::pair{1, -1}, std::pair{-1, -1}})  // (at a corner: an isometric edge goes from tile to tile on a slant)
                    if (const auto c = wall.find({x + dx, y + dy}); c != wall.end()) {
                        const int mine = (dy > 0 ? 2 : 0) + (dx > 0 ? 1 : 0), theirs = 3 - mine;
                        link(c->first, (me.corners >> mine & 1) && (c->second->corners >> theirs & 1));
                    }
            }
            // (alone: no tile of another shape within a tile of it (a corner's pebble, an edge's bit of the
            // tile's art next to the shape is the shape's look, not a stray))
            // (with a NULL hole: the shape's art there is not made yet, the piece next to it is part of that shape)
            bool alone = group.size() <= kStrayTiles && std::none_of(group.begin(), group.end(), [&](const auto& p) { return flag(hole, p); });
            for (size_t g = 0; alone && g < group.size(); ++g)
                for (int dy = -1; alone && dy <= 1; ++dy)
                    for (int dx = -1; alone && dx <= 1; ++dx)
                        if (const std::pair<int, int> nb{group[g].first + dx, group[g].second + dy};
                            wall.count(nb) && std::find(group.begin(), group.end(), nb) == group.end())
                            alone = false;
            // (and its wall pixels go on into a piece next to it with few wall pixels, within 3 pixels: a box's corner
            // where the ground has the box's own colors)
            auto nearMeet = [](uint32_t a, uint32_t b) {
                uint32_t m = b;
                for (int s = 1; s <= 3; ++s) m |= b << s | b >> s;
                return (a & m) != 0;
            };
            for (size_t g = 0; alone && g < group.size(); ++g) {
                const auto [x, y] = group[g];
                const Edges& me = *wall.at({x, y});
                auto other = [&](int nx, int ny) -> const Edges* {
                    const std::pair<int, int> nb{nx, ny};
                    if (wall.count(nb)) return nullptr;
                    const size_t i = tileAt(nb);
                    return i == SIZE_MAX ? nullptr : side[i];
                };
                if (const Edges* r = other(x + 1, y); r && nearMeet(me.right, r->left)) alone = false;
                if (const Edges* lt = other(x - 1, y); lt && nearMeet(me.left, lt->right)) alone = false;
                if (const Edges* d = other(x, y + 1); d && nearMeet(me.bottom, d->top)) alone = false;
                if (const Edges* u = other(x, y - 1); u && nearMeet(me.top, u->bottom)) alone = false;
                // (at the side of the terrain's own fill, or a fill piece at the side of the terrain's pieces: on the
                // terrain's top, not alone on the ground (a top whose edges or fill have the ground's colors). A fill
                // piece is only where the 4 corners of its rect are the terrain: the rects around it are the terrain's too)
                for (const auto [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                    if (const std::pair<int, int> nb{x + dx, y + dy};
                        (flag(fillTile, nb) || (flag(fillTile, {x, y}) && tileAt(nb) != SIZE_MAX && side[tileAt(nb)])) && std::find(group.begin(), group.end(), nb) == group.end())
                        alone = false;
            }
            if (alone) ++o.strays, stray.insert(group.begin(), group.end()), o.strayTiles.insert(o.strayTiles.end(), group.begin(), group.end());
        }
        for (const auto& [p, k] : at) {  // (a place counts unless its wall tiles are all a stray's)
            const bool a = edges[k][0].part, b = edges[k][1].part;
            const bool kept = (!a && !b) || (a && !stray.count(p)) || (b && !stray.count({p.first + 1, p.second}));
            if (kept) ++o.counts[Q[k][0]];
        }
        return o;
    };
    std::vector<int> straysOfTrials;  // (countsWithEach: each trial's strays)
    auto countsWithEach = [&](const std::vector<std::pair<int, int>>& spots) {
        std::vector<std::map<uint16_t, int>> out(spots.size());
        straysOfTrials.assign(spots.size(), 0);
        onEach(spots.size(), [&](Editor* e, size_t k) { paintOn(e, &spots[k]), out[k] = countsOn(e), straysOfTrials[k] = lookOn(e).strays; });
        return out;
    };
    if (in.extend) {  // (more spots, one at a time: each must show a rect that none showed, or one more place of a rect
        // with fewer places than variants (each variant then shows at a place of its own); and lose no rect)
        std::set<uint16_t> want;
        std::map<uint16_t, int> need;  // (a rect's variants: its set's and its gaps' pieces)
        for (size_t k = 0; k < t->t.pieces.size(); ++k)
            if (k < t->t.setPieces || k + t->t.gapPieces >= t->t.pieces.size()) want.insert(t->t.pieces[k][0]), ++need[t->t.pieces[k][0]];
        auto score = [&](const std::map<uint16_t, int>& n) {  // (a rect shown first, then the variants' places)
            size_t sc = 0;
            for (const auto& [g, c] : n)
                if (want.count(g)) sc += 1000 + size_t(std::min(c, need[g]));
            return sc;
        };
        std::map<uint16_t, int> counts = shownCounts();
        std::set<uint16_t> have;
        for (const auto& [g, c] : counts) have.insert(g);
        auto done = [&] {
            for (uint16_t g : want)
                if (!counts.count(g) || counts[g] < need[g]) return false;
            return true;
        };
        const size_t before = have.size();
        // (each spot's gain of the round before is the most it can gain now (a spot shows no more rects next to more
        // spots): a round tries the spots by that gain and stops at the first that cannot beat the best; the first round
        // tries them all)
        struct Spot {
            std::pair<int, int> at;
            size_t bound;
        };
        std::vector<Spot> spots;
        for (int j = -9; j <= 9; ++j)
            for (int i = -6; i <= 6; ++i)
                if (std::find(shape.begin(), shape.end(), std::make_pair(i, j)) == shape.end()) spots.push_back({{i, j}, SIZE_MAX});
        for (int round = 0; round < 40 && in.gen == buildGen_ && !done(); ++round) {  // (every rect and variant shown: no search)
            std::stable_sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.bound > b.bound; });
            int best = -1;
            std::map<uint16_t, int> bestCounts;
            size_t bestGain = 0;
            const size_t base = score(counts);
            paint();
            const int curStrays = lookOn(ed).strays;  // (the map as the shape is now)
            const size_t batch = 4 * std::max<size_t>(helpers_.size(), 1);  // (the spots tried at once: a few for each core)
            for (size_t s = 0; s < spots.size() && spots[s].bound > bestGain && in.gen == buildGen_;) {
                std::vector<std::pair<int, int>> some;
                for (size_t e = s; e < spots.size() && some.size() < std::max<size_t>(batch, 2) && spots[e].bound > bestGain; ++e) some.push_back(spots[e].at);
                progress(kStepSearch, int(s + some.size()), int(spots.size()), round + 1);
                std::vector<std::map<uint16_t, int>> seen = countsWithEach(some);
                for (size_t b = 0; b < some.size() && spots[s].bound > bestGain; ++b, ++s) {  // (in turn, as one at a time: the first best wins; the rest of the batch, as one at a time would not try it, does not count)
                    std::map<uint16_t, int>& now = seen[b];
                    size_t gain = 0;
                    const bool newRect = std::any_of(want.begin(), want.end(), [&](uint16_t g) { return now.count(g) && !have.count(g); });
                    if (std::all_of(have.begin(), have.end(), [&](uint16_t g) { return now.count(g) > 0; }) &&  // (a spot that loses a rect: none)
                        (straysOfTrials[b] <= curStrays || newRect))  // (one that makes a stray: none, unless it shows a rect that none showed)
                        gain = score(now) > base ? score(now) - base : 0;
                    spots[s].bound = gain;
                    if (gain > bestGain) bestGain = gain, best = int(s), bestCounts = std::move(now);
                }
            }
            if (best < 0) break;
            const auto [bi, bj] = spots[size_t(best)].at;
            bool lost = false;  // (a rect with fewer places than before, in reach of its variants: every spot may gain again)
            for (const auto& [g, c] : counts)
                if (const auto it = bestCounts.find(g); it != bestCounts.end() && std::min(it->second, need[g]) < std::min(c, need[g])) lost = true;
            shape.push_back(spots[size_t(best)].at), counts = std::move(bestCounts);
            for (const auto& [g, c] : counts) have.insert(g);
            if (lost)
                for (Spot& sp : spots) sp.bound = SIZE_MAX;
            spots.erase(spots.begin() + best);
            auto px = [](std::pair<int, int> a) {  // (a spot's middle in pixels: a half spot on the grid of 32 x 16)
                return spotAt(a);
            };
            const auto [bx, by] = px({bi, bj});
            for (Spot& sp : spots)  // (the spots next to it, full or half: a joint with it can show rects they did not alone; tried again)
                if (const auto [sx, sy] = px(sp.at); std::abs(sx - bx) <= 96 && std::abs(sy - by) <= 64) sp.bound = SIZE_MAX;
        }
        // (the led variants: a variant that the brush puts only under another one (its tiles that one's one row down)
        // needs that one's rect right above a place of its rect. The stacks each rect pair needs (a led variant each)
        // against the stacks the map has; spots one at a time, each giving more of the stacks needed and taking no
        // place from any rect, until none does)
        {
            const auto& Q = t->t.pieces;
            std::map<std::pair<uint16_t, uint16_t>, int> stacksNeed;  // (the rect above, the rect under it) -> led variants
            for (size_t k = 0; k < Q.size(); ++k) {
                if (!(k < t->t.setPieces || k + t->t.gapPieces >= Q.size()) || isomrules::anyNull(Q[k])) continue;
                for (size_t i = 0; i < Q.size(); ++i)
                    if (i != k && continues(Q[i], Q[k])) { ++stacksNeed[{Q[i][0], Q[k][0]}]; break; }
            }
            auto stacksOn = [&](const Editor* e) {
                const stardraft::TerrainLayer l = stardraft::readTerrain(e->chk(), "TILE");
                std::map<std::pair<uint16_t, uint16_t>, int> have;
                for (int ty = 0; ty + 1 < H; ++ty)
                    for (int tx = 0; tx < W; ++tx) {
                        const auto a = index.find(l.tiles[size_t(ty) * W + tx]), b = index.find(l.tiles[size_t(ty + 1) * W + tx]);
                        if (a != index.end() && b != index.end() && !(a->second & 1) && !(b->second & 1)) ++have[{Q[a->second / 2][0], Q[b->second / 2][0]}];
                    }
                return have;
            };
            auto stacksScore = [&](const std::map<std::pair<uint16_t, uint16_t>, int>& have) {
                int sc = 0;
                for (const auto& [p, n] : stacksNeed)
                    if (const auto it = have.find(p); it != have.end()) sc += std::min(it->second, n);
                return sc;
            };
            // (whether a pair has more stacks, up to its need, in `b` than in `a`)
            auto gains = [&](const std::map<std::pair<uint16_t, uint16_t>, int>& a, const std::map<std::pair<uint16_t, uint16_t>, int>& b) {
                for (const auto& [p, n] : stacksNeed) {
                    const auto x = a.find(p), y = b.find(p);
                    if (std::min(y == b.end() ? 0 : y->second, n) > std::min(x == a.end() ? 0 : x->second, n)) return true;
                }
                return false;
            };
            paint();
            std::map<std::pair<uint16_t, uint16_t>, int> curHave = stacksOn(ed);
            int curStacks = stacksScore(curHave), curStrays = lookOn(ed).strays;
            int needAll = 0;
            for (const auto& [p, n] : stacksNeed) needAll += n;
            // (a spot that gave no pair a stack more in a round gives none in the next unless the spot added was next to
            // it: it is tried again only then. A spot added that takes a pair's stack away makes every spot new again)
            std::set<std::pair<int, int>> dull;
            std::pair<int, int> added{INT_MIN, INT_MIN};
            for (int round = 0; round < 24 && curStacks < needAll && in.gen == buildGen_; ++round) {
                std::vector<std::pair<int, int>> tries;
                for (int j = -9; j <= 9; ++j)
                    for (int i = -6; i <= 6; ++i) {
                        const std::pair<int, int> sp{i, j};
                        if (std::find(shape.begin(), shape.end(), sp) != shape.end()) continue;
                        if (dull.count(sp) && !(added.first != INT_MIN && std::abs(i - added.first) <= 2 && std::abs(j - added.second) <= 3)) continue;
                        tries.push_back(sp);
                    }
                progress(kStepSearch, round + 1, 24, round + 1);
                std::vector<std::pair<std::map<uint16_t, int>, std::map<std::pair<uint16_t, uint16_t>, int>>> seen(tries.size());
                std::vector<int> strays(tries.size());
                onEach(tries.size(), [&](Editor* e, size_t k) { paintOn(e, &tries[k]), seen[k] = {countsOn(e), stacksOn(e)}, strays[k] = lookOn(e).strays; });
                int best = -1, bestStacks = curStacks;
                for (size_t k = 0; k < tries.size(); ++k) {
                    const int sc = stacksScore(seen[k].second);
                    if (!gains(curHave, seen[k].second)) dull.insert(tries[k]);
                    else dull.erase(tries[k]);
                    if (sc <= bestStacks || strays[k] > curStrays) continue;  // (no stray more)
                    bool keeps = true;  // (no rect loses a place, up to its variants)
                    for (const auto& [g, nv] : need) {
                        const auto a = counts.find(g), b = seen[k].first.find(g);
                        keeps = keeps && std::min(b == seen[k].first.end() ? 0 : b->second, nv) >= std::min(a == counts.end() ? 0 : a->second, nv);
                    }
                    if (keeps) best = int(k), bestStacks = sc;
                }
                if (best < 0) break;
                shape.push_back(tries[size_t(best)]), counts = seen[size_t(best)].first, curStacks = bestStacks, curStrays = strays[size_t(best)];
                added = tries[size_t(best)];
                if (gains(seen[size_t(best)].second, curHave)) dull.clear();
                curHave = seen[size_t(best)].second;
                for (const auto& [g, c] : counts) have.insert(g);
            }
        }
        // (the thin shapes: the rects that only the 0.5 brush's strips show (a thin strip has no room for a terrain's
        // walls), alone or where they join a wall. In a row of their own under the shape (kThinRow): three small
        // diamonds to join, then half spots one at a time: each shows a rect that none showed, and loses none. No rect
        // gained: the row goes)
        const size_t mainSpots = shape.size();
        const auto mainCounts = counts;
        const auto mainHave = have;
        for (int i : {-4, 0, 4}) shape.push_back({i, kThinRow / 2});
        paint();
        counts = shownCounts();
        have.insert(mainHave.begin(), mainHave.end());
        for (const auto& [g, c] : counts) have.insert(g);
        bool thinGained = std::any_of(want.begin(), want.end(), [&](uint16_t g) { return have.count(g) && !mainHave.count(g); });
        auto allShown = [&] { return std::all_of(want.begin(), want.end(), [&](uint16_t g) { return have.count(g) > 0; }); };
        // (half spots in rows jLo to jHi, one at a time, each for a rect that none showed. A spot that showed no new rect in a
        // round shows none in the next (the rects to find only get fewer) unless the spot added was next to it: it is
        // tried again only then)
        auto thinSearch = [&](int jLo, int jHi) {
            bool gained = false;
            auto px = [](std::pair<int, int> a) {  // (a spot's middle in pixels: a half spot on the grid of 32 x 16)
                return spotAt(a);
            };
            auto nextTo = [&](std::pair<int, int> a, std::pair<int, int> b, int dx, int dy) {
                const auto [ax, ay] = px(a);
                const auto [bx, by] = px(b);
                return std::abs(ax - bx) <= dx && std::abs(ay - by) <= dy;
            };
            std::set<std::pair<int, int>> dull;  // (the spots that showed no new rect the round before)
            std::pair<int, int> added{INT_MIN, INT_MIN};
            for (int round = 0; round < 24 && in.gen == buildGen_ && !allShown(); ++round) {
            int bestI = 0, bestJ = 0;
            size_t bestNew = 0;
            std::map<uint16_t, int> bestCounts;
            std::vector<std::pair<int, int>> tries;
            for (int j = jLo; j <= jHi; ++j)
                for (int i = -12; i <= 12; ++i) {
                    const std::pair<int, int> sp{kHalfSpot + i, j};
                    if ((i + j) % 2 != 0 || std::find(shape.begin(), shape.end(), sp) != shape.end()) continue;
                    if (dull.count(sp) && !(added.first != INT_MIN && nextTo(sp, added, 96, 64))) continue;
                    tries.push_back(sp);
                }
            progress(kStepSearch, 0, int(tries.size()), round + 1);
            std::vector<std::map<uint16_t, int>> seen = countsWithEach(tries);
            for (size_t k = 0; k < tries.size() && in.gen == buildGen_; ++k) {
                const std::pair<int, int> sp = tries[k];
                std::map<uint16_t, int>& now = seen[k];
                dull.erase(sp);
                if (!std::all_of(have.begin(), have.end(), [&](uint16_t g) { return now.count(g) > 0; })) continue;
                size_t fresh = 0;
                for (uint16_t g : want) fresh += now.count(g) && !have.count(g);
                if (!fresh) dull.insert(sp);
                if (fresh > bestNew) bestNew = fresh, bestI = sp.first - kHalfSpot, bestJ = sp.second, bestCounts = std::move(now);
            }
            if (!bestNew || in.gen != buildGen_) break;
            shape.push_back({kHalfSpot + bestI, bestJ}), counts = std::move(bestCounts), gained = true, added = shape.back();
            for (const auto& [g, c] : counts) have.insert(g);
            }
            return gained;
        };
        if (thinSearch(kThinRow - 3, kThinRow + 3)) thinGained = true;
        if (!thinGained) shape.resize(mainSpots), counts = mainCounts, have = mainHave;
        // (a rect that shows only where a thin strip joins the shape's walls is not added to the shape: such a strip
        // stands alone on the ground, a shape the terrain does not use. It stays in the rects not on the canvas)
        // (the cliff tops: the fill's pieces (the inside's tiles, each rect with its variants) need a wide inside to
        // each have a place: a diamond of kTopSize in a row of its own, when a fill rect has more variants than the
        // shape's small insides hold)
        std::map<uint16_t, int> fillVariants;
        for (size_t k = t->t.setPieces; k + t->t.gapPieces < t->t.pieces.size(); ++k) ++fillVariants[t->t.pieces[k][0]];
        if (std::any_of(fillVariants.begin(), fillVariants.end(), [](const auto& f) { return f.second > 2; })) {
            shape.push_back({kTopSpot, kTopRow});
            paint();
            const std::map<uint16_t, int> now = shownCounts();
            if (!std::all_of(have.begin(), have.end(), [&](uint16_t g) { return now.count(g) > 0; })) shape.pop_back();  // (a rect lost: no tops)
            else counts = now;
        }
        out.gained = int(have.size() - before);
        out.extra.assign(shape.begin() + long(shapeOf(in.family).size()), shape.end());
        paint();
    }
    {  // (the strays of every terrain: counted and taken away; the standard border returned before this)
        std::map<uint16_t, int> variants;  // (every rect (the set's, the gaps', the fill's: the cliff tops stay), its variants)
        for (size_t k = 0; k < Q.size(); ++k) ++variants[Q[k][0]];
        auto placesOf = [&](const Look& x, uint16_t g, int n) {
            const auto it = x.counts.find(g);
            return std::min(it == x.counts.end() ? 0 : it->second, n);
        };
        uint64_t cleanKey = 1469598103934665603ull;  // (the shape and each piece's sides: a tile changed, the cleanup runs again)
        auto mix = [&](uint64_t v) { cleanKey = (cleanKey ^ v) * 1099511628211ull; };
        mix(uint64_t(in.era) << 32 | uint64_t(root) << 16 | t->t.ground);
        for (const auto& [i, j] : shape) mix(uint64_t(uint32_t(i)) << 32 | uint32_t(j));
        for (const auto& e2 : edges)
            for (const Edges& e1 : e2) mix(uint64_t(e1.top) << 32 | e1.bottom), mix(uint64_t(e1.left) << 32 | e1.right), mix(e1.part);
        if (const auto it = cleaned_.find(cleanKey); it != cleaned_.end()) {
            if (it->second != shape) shape = it->second, paint();
        } else {
        Look cur = lookOn(ed);
        bool tried = false;
        // (first no rect loses a place (up to its variants); then, for the strays left, a rect keeps a place at least:
        // a stray is worse than a variant that shares a place)
        for (int round = 0, strict = 1; round < 24 && cur.strays > 0 && in.gen == buildGen_; ++round) {
            tried = true;
            progress(kStepSearch, round + 1, 16, 1);
            std::vector<Look> without(shape.size());
            onEach(shape.size(), [&](Editor* e, size_t k) { paintOn(e, nullptr, k), without[k] = lookOn(e); });
            int best = -1;
            for (size_t k = 0; k < shape.size(); ++k) {
                if (without[k].strays >= (best < 0 ? cur.strays : without[size_t(best)].strays)) continue;
                bool keeps = true;  // (every rect its places out of strays; or one at least)
                for (const auto& [g, n] : variants) keeps = keeps && placesOf(without[k], g, strict ? n : 1) >= placesOf(cur, g, strict ? n : 1);
                if (keeps) best = int(k);
            }
            if (best < 0 && strict) {
                strict = 0;
                continue;
            }
            if (best < 0) {  // (a swap: a spot whose removal leaves fewer strays but takes a rect away, for one spot of the
                // shape's grid that shows the rects again with no stray more)
                auto shown = [](const Look& x) {
                    std::set<uint16_t> g;
                    for (const auto& [r, n] : x.counts)
                        if (n > 0) g.insert(r);
                    return g;
                };
                const std::set<uint16_t> had = shown(cur);
                bool swapped = false;
                for (size_t k = 0; k < shape.size() && !swapped && in.gen == buildGen_; ++k) {
                    if (without[k].strays >= cur.strays || spotKind(shape[k].first) != 0) continue;
                    const auto keep = shape;
                    shape.erase(shape.begin() + long(k));
                    std::vector<std::pair<int, int>> tries;
                    for (int j = -9; j <= 9; ++j)
                        for (int i = -6; i <= 6; ++i)
                            if (std::find(keep.begin(), keep.end(), std::make_pair(i, j)) == keep.end()) tries.push_back({i, j});
                    std::vector<Look> with(tries.size());
                    onEach(tries.size(), [&](Editor* e, size_t c) { paintOn(e, &tries[c]), with[c] = lookOn(e); });
                    for (size_t c = 0; c < tries.size() && !swapped; ++c) {
                        const std::set<uint16_t> now = shown(with[c]);
                        if (with[c].strays >= cur.strays || !std::includes(now.begin(), now.end(), had.begin(), had.end())) continue;
                        shape.push_back(tries[c]), cur = std::move(with[c]), swapped = true;
                    }
                    if (!swapped) shape = keep;
                }
                if (swapped) continue;
            }
            if (best < 0) break;
            cur = std::move(without[size_t(best)]);
            shape.erase(shape.begin() + best);
        }
        if (tried) paint();  // (the trials painted the maps: this one again, whole)
        if (in.gen == buildGen_) cleaned_[cleanKey] = shape;
        }
        const Look last = lookOn(ed);
        out.strays = last.strays, out.strayTiles = last.strayTiles;
    }
    // (the picture's paint on a new map: a paint depends a little on the paints before it, and a first build paints
    // more than a later one; so a terrain's canvas is the same each time it shows)
    std::vector<uint16_t> groundTiles;  // (the map with no shape: the ground under the pieces taken off the picture)
    seedTileRandom(1);  // (a new map's fill picks rare tiles with rand: the same ground each build)
    if (!in.cut.empty() && ed->newMap(W, H, in.era, root, err)) {
        const auto keep = std::move(shape);
        shape.clear();
        ed->useModTerrains(in.all), paint();
        groundTiles = stardraft::readTerrain(ed->chk(), "TILE").tiles;
        shape = keep;
    }
    seedTileRandom(1);
    if (ed->newMap(W, H, in.era, root, err)) {
        ed->useModTerrains(in.all), paint();
        const Look last = lookOn(ed);
        out.strays = last.strays, out.strayTiles = last.strayTiles;
    }
    stardraft::TerrainLayer tl = stardraft::readTerrain(ed->chk(), "TILE");
    int x0 = W, y0 = H, x1 = -1, y1 = -1;
    std::set<uint16_t> seen;
    std::vector<bool> nullAt(tl.tiles.size());
    // (each place's piece: a pinned place (Show variant, Make Unique) its variant; else the rect's variants in turn over
    // its places, so that each variant shows at a place of its own; under a piece of the terrain the piece one row down
    // at the same subtiles where the rect has it, as the brush puts it)
    const auto& P = t->t.pieces;
    std::map<std::pair<int, int>, size_t> chosen;  // (a place's left tile -> its piece)
    std::set<std::pair<int, int>> pinnedAt;
    {
        auto isFill = [&](size_t k) { return k >= t->t.setPieces && k + t->t.gapPieces < P.size(); };
        auto variantsOf = [&](uint16_t g) {  // (the rect's variants: its set's and its gaps' pieces; a fill rect: its fill pieces)
            std::vector<size_t> vs;
            for (size_t i = 0; i < P.size(); ++i)
                if (P[i][0] == g && !isFill(i)) vs.push_back(i);
            if (vs.empty())
                for (size_t i = 0; i < P.size(); ++i)
                    if (P[i][0] == g && isFill(i)) vs.push_back(i);
            return vs;
        };
        // (how piece i leads piece k, the next row of i's block, as the map's brush (isom.cpp putPieces) takes it: 2, the
        // same variant of the rules file where the game's rects stack; else 1, its tiles one group down at the same
        // subtiles; 0: not)
        const stardraft::Tileset* pieceTs = t->t.foreign() ? ed->templateTileset(t->t.templateEra) : &ed->tileset();  // (the pieces' groups' tileset)
        const stardraft::IsomTiles* stackOf = pieceTs ? stardraft::IsomTiles::forTileset(*pieceTs) : nullptr;
        auto leads = [&](size_t i, size_t k) -> int {
            if (stackOf && !isomrules::anyNull(P[i]) && !isomrules::anyNull(P[k]))
                if (P[i].sameVariant(P[k]))
                    if (const uint16_t link = stackOf->stackBottom(P[i][0]); link && link == stackOf->stackTop(P[k][0])) return 2;
            return continues(P[i], P[k]) ? 1 : 0;
        };
        auto leaderOf = [&](size_t k) {  // (the piece that leads k, the brush's way first)
            size_t best = SIZE_MAX;
            for (size_t i = 0; i < P.size(); ++i)
                if (i != k && leads(i, k) && (best == SIZE_MAX || leads(i, k) > leads(best, k))) best = i;
            return best;
        };
        // (the places in turn, top down; a pinned place (Show variant, Make Unique) keeps its variant)
        std::vector<std::pair<int, int>> order;
        std::map<std::pair<int, int>, uint16_t> rectAt;
        for (int ty = 0; ty < H; ++ty)
            for (int tx = 0; tx < W; ++tx) {
                const auto it = index.find(tl.tiles[size_t(ty) * W + tx]);
                if (it == index.end() || (it->second & 1)) continue;
                size_t k = it->second / 2;
                const uint16_t g = P[k][0];
                rectAt[{tx, ty}] = g;
                if (const auto pin = in.pins.find({tx, ty}); pin != in.pins.end() && pin->second.first == g) {
                    int n = pin->second.second;
                    for (size_t i = 0; i < P.size(); ++i)
                        if (P[i][0] == g && n-- == 0) { k = i; break; }
                    pinnedAt.insert({tx, ty}), chosen[{tx, ty}] = k;
                } else {
                    order.push_back({tx, ty}), chosen[{tx, ty}] = k;
                }
            }
        // (first the led variants: a variant that the brush puts only under another one gets that one on a place of
        // its rect right above a place of its rect, the led one under it; both stay)
        std::map<size_t, int> uses;
        for (size_t k = 0; k < P.size(); ++k) {
            if (isFill(k) || isomrules::anyNull(P[k])) continue;
            const size_t leader = leaderOf(k);
            if (leader == SIZE_MAX) continue;
            for (const auto& p : order) {
                const std::pair<int, int> below{p.first, p.second + 1};
                const auto r = rectAt.find(below);
                if (rectAt[p] != P[leader][0] || r == rectAt.end() || r->second != P[k][0] || (pinnedAt.count(p) && chosen[p] != leader) || pinnedAt.count(below)) continue;  // (a place pinned with the leader already: the rows of a block chain, as a wall's)
                chosen[p] = leader, chosen[below] = k, pinnedAt.insert(p), pinnedAt.insert(below), ++uses[leader], ++uses[k];
                break;
            }
        }
        // (then each other place: the variant of its rect with the fewest places so far, in turn among those)
        std::map<uint16_t, size_t> turn;
        for (const auto& p : order) {
            if (pinnedAt.count(p)) continue;
            const std::vector<size_t> vs = variantsOf(rectAt[p]);
            if (vs.empty()) continue;
            size_t& at = turn[rectAt[p]];
            size_t best = vs[at % vs.size()];
            for (size_t n = 0; n < vs.size(); ++n)
                if (const size_t c = vs[(at + n) % vs.size()]; uses[c] < uses[best]) best = c;
            ++at, chosen[p] = best, ++uses[best];
        }
        auto follow = [&] {
            for (int ty = 1; ty < H; ++ty)  // (the rows of a block, top down)
                for (int tx = 0; tx < W; ++tx) {
                    const auto me = chosen.find({tx, ty}), up = chosen.find({tx, ty - 1});
                    if (me == chosen.end() || up == chosen.end() || pinnedAt.count({tx, ty})) continue;
                    if (isFill(me->second)) continue;  // (a fill piece: no block, as the brush)
                    size_t link = SIZE_MAX;  // (the same variant first; else one group down)
                    for (size_t i = 0; i < P.size(); ++i)
                        if (P[i][0] == P[me->second][0] && leads(up->second, i) && (link == SIZE_MAX || leads(up->second, i) > leads(up->second, link)))
                            link = i;
                    if (link != SIZE_MAX) me->second = link;
                }
        };
        follow();
        // (a variant with no place yet: a place of its rect takes it, or, when the brush puts it only under another
        // variant (its tiles that one's one row down), a place of that one's rect over a place of its rect takes that
        // one; only a place whose variant has another place, so no variant loses its last; then the rows follow again)
        for (int pass = 0; pass < 8; ++pass) {
            std::map<size_t, int> uses;
            for (const auto& [p, k] : chosen) ++uses[k];
            bool changed = false;
            for (size_t k = 0; k < P.size(); ++k) {
                if (isFill(k) || uses.count(k) || isomrules::anyNull(P[k])) continue;
                auto spare = [&](const std::pair<int, int>& p, uint16_t rect) {  // (a place of `rect` whose variant has another place)
                    const auto c = chosen.find(p);
                    return c != chosen.end() && P[c->second][0] == rect && !pinnedAt.count(p) && uses[c->second] > 1;
                };
                const size_t leader = leaderOf(k);
                for (const auto& [p, c] : chosen) {
                    const std::pair<int, int> below{p.first, p.second + 1};
                    if (leader != SIZE_MAX ? spare(p, P[leader][0]) && chosen.count(below) && P[chosen[below]][0] == P[k][0] : spare(p, P[k][0])) {
                        --uses[c], chosen[p] = leader != SIZE_MAX ? leader : k, ++uses[chosen[p]], changed = true;
                        break;
                    }
                }
            }
            if (!changed) break;
            follow();
        }
    }
    for (int ty = 0; ty < H; ++ty)
        for (int tx = 0; tx < W; ++tx) {
            uint16_t& v = tl.tiles[size_t(ty) * W + tx];
            const auto it = index.find(v);
            if (it == index.end()) continue;
            size_t k = it->second / 2;
            const bool right = it->second & 1;
            // (Remove From Canvas: the tile taken off, as ground, while its rect is there; after the variants are given
            // out, so the other tiles keep theirs)
            if (groundTiles.size() == tl.tiles.size() && in.cut.count({tx, ty, int(P[k][0])})) {
                v = groundTiles[size_t(ty) * W + tx];
                out.cutTiles.insert({tx, ty});
                continue;
            }
            if (const auto c = chosen.find({right ? tx - 1 : tx, ty}); c != chosen.end() && P[c->second][0] == P[k][0]) k = c->second;
            const auto& q = t->t.pieces[k];
            // (a place: a left tile; or a right tile alone, its left tile ground (taken off the canvas): a place there too,
            // so a click reaches it)
            const bool alone = right && (out.places.empty() || out.places.back().tx != tx - 1 || out.places.back().ty != ty);
            if (!right || alone) {
                seen.insert(q[0]);
                if (isomrules::anyNull(q)) out.holes.push_back(int(out.places.size()));
                out.places.push_back({right ? tx - 1 : tx, ty, int(k)});
                x0 = std::min(x0, right ? tx - 1 : tx), y0 = std::min(y0, ty), x1 = std::max(x1, right ? tx : tx + 1), y1 = std::max(y1, ty);
            }
            nullAt[size_t(ty) * W + tx] = isomrules::nullHalf(q[right ? 2 : 1]);
            v = isomrules::nullHalf(q[right ? 2 : 1]) ? 0 : q[right ? 2 : 1];
        }
    for (size_t k = 0; k < t->t.pieces.size(); ++k)  // (its set's pieces and its gaps, not its fill: kindOf's rects)
        if (const uint16_t g = t->t.pieces[k][0]; (k < t->t.setPieces || k + t->t.gapPieces >= t->t.pieces.size()) && !seen.count(g) &&
            std::none_of(out.absent.begin(), out.absent.end(), [&](int a) { return t->t.pieces[size_t(a)][0] == g; }))
            out.absent.push_back(int(k));
    if (x1 < 0) x0 = 0, y0 = 0, x1 = W - 1, y1 = H - 1;
    x0 = std::max(0, x0 - 2), y0 = std::max(0, y0 - 1), x1 = std::min(W - 1, x1 + 2), y1 = std::min(H - 1, y1 + 1);
    out.crop = {x0, y0, x1 + 1, y1 + 1};
    std::vector<uint16_t> part;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            part.push_back(tl.tiles[size_t(y) * W + x]);
            out.ids.push_back(nullAt[size_t(y) * W + x] ? kNullId : part.back());
        }
    progress(kStepPicture);
    out.picture = isomrules::tilesBitmap(ed->tileset(), part, x1 - x0 + 1, y1 - y0 + 1);
    addReference(shape, ed);
}
