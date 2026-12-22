#pragma once

// An isometric edit as it comes on the map in steps (the timeline's playback): after each step the terrain that is there
// has the borders that a brush makes, not the cut edge of the finished tiles. Only a picture: the map does not change, and
// after the last step the tiles are the edit's own.

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/history_walk.h"
#include "stardraft/isom.h"

namespace stardraft {

class IsomLay {
public:
    // The edit from `from` to `to` (DIM, ERA, ISOM, TILE and MTXM of the two maps), whose tiles come in `order`. Null: no
    // edit of the isometric terrain, or one of more terrains.
    static std::unique_ptr<IsomLay> make(const Chk& from, const Chk& to, const LayOrder& order, const Tileset& tileset, const IsomTerrainTable* table,
                                         std::function<const Tileset*(uint8_t era)> templates);
    // The tiles after so many steps (0: none), a number not less than the last one.
    std::vector<uint16_t> at(size_t steps);

private:
    struct Corner {
        uint32_t step;
        CornerValue value;
    };
    Chk work_;
    IsomGrid grid_;
    std::vector<Corner> corners_;  // by step
    size_t next_ = 0;
    std::vector<uint16_t> from_, to_;
    std::vector<uint32_t> whole_;  // for each tile: the steps after which it is its own one
};

}  // namespace stardraft
