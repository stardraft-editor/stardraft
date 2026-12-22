// Selection-based operations use the Editor's terrain and fog routines.

std::vector<std::pair<int, int>> selectionTiles(const Editor& ed, const Json& op) {
    const auto box = nums(need(op, "area"), "area");
    if (box.size() != 4 || !(box[0] < box[2] && box[1] < box[3]))
        fail("area must be [left, top, right, bottom] in map pixels with positive width and height");
    const int maxX = int(ed.width()) * 32, maxY = int(ed.height()) * 32;
    const auto pixel = [](double value, int limit) {
        return int(std::clamp(value, 0.0, double(limit)));
    };
    const Rect bounds{pixel(box[0], maxX), pixel(box[1], maxY), pixel(box[2], maxX), pixel(box[3], maxY)};
    if (bounds.left >= bounds.right || bounds.top >= bounds.bottom) fail("area does not contain any map tiles");
    const Editor::SelectShape shape = selectShape(op);
    std::vector<std::pair<int, int>> cells;
    for (int y = bounds.top / 32; y < (bounds.bottom + 31) / 32; ++y)
        for (int x = bounds.left / 32; x < (bounds.right + 31) / 32; ++x)
            if (Editor::inSelectShape(bounds, shape, x * 32 + 16, y * 32 + 16)) cells.emplace_back(x, y);
    if (cells.empty()) fail("area does not contain any map tile centers");
    return cells;
}

Json remixSelection(Editor& ed, const Json& op) {
    const int width = ed.width(), height = ed.height();
    const double seedValue = num(op, "seed", 1);
    if (seedValue < 0 || seedValue > std::numeric_limits<uint32_t>::max() || std::floor(seedValue) != seedValue)
        fail("seed must be an unsigned 32-bit integer");
    const auto seed = uint32_t(seedValue);
    const std::string mode = op.str("mode", "auto");
    if (mode != "auto" && mode != "tiles" && mode != "isometric") fail("mode must be auto, tiles or isometric");
    if (mode == "isometric" && (!ed.canPaintTerrain() || !ed.isomTable()))
        fail("the map has no isometric terrain data");
    auto cells = selectionTiles(ed, op);
    std::erase_if(cells, [&](const auto& cell) { return ed.tileProtected(cell.first, cell.second); });
    if (cells.empty()) fail("the selected terrain is protected");
    std::vector<uint8_t> mask(size_t(width) * height);
    for (const auto& [x, y] : cells) mask[size_t(y) * width + x] = 1;
    RemixFillParams params;
    params.refW = width;
    params.refH = height;
    if (op.get("reference")) {
        const auto ref = nums(need(op, "reference"), "reference");
        if (ref.size() != 4 || ref[0] < 0 || ref[1] < 0 || ref[2] > width * 32 || ref[3] > height * 32 ||
            ref[0] >= ref[2] || ref[1] >= ref[3]) fail("reference must be a rectangle within the map in pixels");
        params.refX = int(ref[0] / 32);
        params.refY = int(ref[1] / 32);
        params.refW = int(std::ceil(ref[2] / 32)) - params.refX;
        params.refH = int(std::ceil(ref[3] / 32)) - params.refY;
        if (params.refW < 8 || params.refH < 8) fail("reference needs at least 8 x 8 tiles");
    }
    const auto before = ed.terrain().tiles;
    // (the Remix brush's fill: remix_run.h)
    const RemixJobResult result = remixRun(remixJob(ed, std::move(mask), seed, params, mode != "tiles"));
    if (!result.ok) fail(result.error);
    const bool isom = result.isom, joined = result.joined;
    if (isom && result.changed) ed.setTerrainCorners(result.corners);
    if (!isom && !result.cells.empty()) ed.placeTileValues(result.cells);
    const auto& after = ed.terrain().tiles;
    int changed = 0;
    for (size_t i = 0; i < after.size(); ++i)
        if (i >= before.size() || before[i] != after[i]) ++changed;
    return Obj().add("changed_tiles", changed).add("mode", isom ? "isometric" : "tiles").add("joined", joined);
}
