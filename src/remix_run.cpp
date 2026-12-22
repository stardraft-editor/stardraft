// One Remix fill of an area of a map (remix_run.h).

#include "stardraft/remix_run.h"

#include <algorithm>

namespace stardraft {

RemixJob remixJob(const Editor& ed, std::vector<uint8_t> mask, uint32_t seed, const RemixFillParams& params, bool isom) {
    RemixJob job;
    job.width = int(ed.width()), job.height = int(ed.height());
    job.tileset = ed.tileset();
    job.seed = seed;
    job.params = params;
    isom = isom && ed.canPaintTerrain() && ed.isomTable();
    if (isom) {  // (tiles placed over an ISOM that does not show them: an isometric fill would make them again from that ISOM)
        int x0 = job.width, y0 = job.height, x1 = -1, y1 = -1;
        for (int y = 0; y < job.height; ++y)
            for (int x = 0; x < job.width; ++x)
                if (mask[size_t(y) * size_t(job.width) + size_t(x)]) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        if (x1 >= 0 && !remixIsomShowsTiles(ed.chk(), ed.tileset(), x0 - 2, y0 - 2, x1 - x0 + 5, y1 - y0 + 5)) isom = false;
    }
    job.isom = isom;
    if (isom) {
        const IsomGrid& g = ed.isomGrid();
        job.cols = g.rectCols(), job.rows = g.rectRows();
        job.corners = remixKnownCorners(g, *ed.isomTable());
        // (a map of the game's terrains whose tiles were placed over an ISOM that does not show them: the reference
        // learns from the corners made from its tiles, remixTileCorners)
        if (ed.isomTable() == IsomTerrainTable::forEra(ed.era())) job.chk = ed.chk();
    } else {
        job.tiles = ed.terrain().tiles;
        job.tiles.resize(size_t(job.width) * size_t(job.height), 0);
    }
    job.mask = std::move(mask);
    return job;
}

RemixJobResult remixRun(const RemixJob& job, const std::atomic<bool>* stop, RemixProgress* progress) {
    RemixJobResult r;
    r.isom = job.isom;
    const RemixFillParams& fp = job.params;
    if (job.isom) {
        RemixFillIsomResult o;
        const size_t W = size_t(job.cols) + 3;
        auto at = [&](int x, int y) { return job.corners[size_t(y + 1) * W + size_t(x + 1)]; };
        const std::vector<uint16_t> refCorners =
            job.chk ? remixTileCorners(*job.chk, job.tileset, fp.refX, fp.refY, fp.refW, fp.refH) : std::vector<uint16_t>{};
        r.ok = remixFillIsom(at, job.cols, job.rows, nullptr, job.width, job.height, job.mask, job.seed, fp, o, r.error, stop, refCorners, progress);
        r.corners = std::move(o.corners), r.changed = o.changed, r.joined = o.joined;
        return r;
    }
    std::vector<uint16_t> made = job.tiles;
    RemixFillResult o;
    r.ok = remixFill(made, job.width, job.height, job.mask, job.tileset, job.seed, fp, o, r.error, stop, progress);
    for (int y = 0; y < job.height && r.ok; ++y)
        for (int x = 0; x < job.width; ++x)
            if (const size_t i = size_t(y) * size_t(job.width) + size_t(x); job.mask[i] && made[i] != job.tiles[i])
                r.cells.push_back({x, y, made[i]});
    r.changed = int(r.cells.size());
    return r;
}

}  // namespace stardraft
