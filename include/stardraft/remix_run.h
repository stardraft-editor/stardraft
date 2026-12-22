#pragma once

// One Remix fill of an area of a map (docs/spec/terrain.md TER-115): what the Remix brush makes (the editor, on a
// thread: apps/editor/core/remix_tool.inc) and what stardraft-cli's remix_terrain op makes (apps/cli/terrain.inc). The
// job is a copy of what the fill reads, so that another thread can run it while the map changes.

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/editor.h"
#include "stardraft/terrain_learn.h"

namespace stardraft {

struct RemixJob {
    bool isom = false;                // Isometric: new ISOM corners; else new tiles
    std::vector<uint16_t> corners;    // Isometric: the map's known corners (remixKnownCorners), cols x rows rects
    int cols = 0, rows = 0;
    std::optional<Chk> chk;           // Isometric with the game's terrain table: the reference's corners from its tiles
    Tileset tileset;
    std::vector<uint16_t> tiles;      // the other kinds: the map's tiles (width * height)
    int width = 0, height = 0;
    std::vector<uint8_t> mask;        // the tiles to make (width * height)
    uint32_t seed = 1;
    RemixFillParams params;
};

struct RemixJobResult {
    bool ok = false, isom = false, joined = false;
    std::string error;
    std::vector<CornerValue> corners;    // Isometric: the corners of the area and their terrains (Editor::setTerrainCorners)
    std::vector<Editor::TileAt> cells;   // the other kinds: the tiles that change (Editor::placeTileValues)
    int changed = 0;
};

// The job for the tiles of `mask` of the map in `ed`. `isom`: Isometric when the map can paint terrain; it becomes Tiles
// when the tiles round the area are not the ones its ISOM shows (tiles placed over it: an isometric fill would make them
// again from that ISOM).
RemixJob remixJob(const Editor& ed, std::vector<uint8_t> mask, uint32_t seed, const RemixFillParams& params, bool isom);

// Runs the job (any thread). `stop`: a request to stop; `progress`: for another thread to show.
RemixJobResult remixRun(const RemixJob& job, const std::atomic<bool>* stop = nullptr, RemixProgress* progress = nullptr);

}  // namespace stardraft
