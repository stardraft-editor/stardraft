#pragma once

// The dots of effect pictures as pixels (effect_picture.h), for the search and for drawing.

#include <array>
#include <vector>

#include "stardraft/effect_picture.h"

namespace stardraft {

struct DotPixel {
    float r = 0, g = 0, b = 0, a = 0;  // the color times its cover
};
// A dot's art in one size, from the dot's place.
struct DotArt {
    int x = 0, y = 0, width = 0, height = 0;
    std::vector<DotPixel> px;
    bool empty() const { return width <= 0 || height <= 0; }
};
// The art of a frame before its look: straight colors, the cover, and how much is player color.
struct DotSource {
    struct Pixel {
        float r = 0, g = 0, b = 0, a = 0, team = 0;
    };
    int x = 0, y = 0, width = 0, height = 0;
    std::vector<Pixel> px;
};
enum DotSize { kDotSd, kDotHdSmall, kDotHd };  // a map pixel: 1 pixel of SD, 1 pixel of HD made smaller, 2 pixels of HD2

struct PictureKit::Impl {
    struct Frame {
        uint16_t image = 0;
        uint8_t frame = 0;
        DotSource sd, hd;
    };
    std::vector<Frame> frames;  // by image and frame
    const Frame* find(int image, int frame) const;
    // The dot's art (`rgb`: its player color; -1: none).
    DotArt art(const EffectPictureDot& dot, int64_t rgb, DotSize size) const;
};

// The dots that a picture for `look` can have, without the ones in a player's color; and the frames of those.
std::vector<EffectPictureDot> pictureDotList(PictureFor look);
inline constexpr int kColorDotImage = 927, kColorDotFrames = 15;  // lines and curves, almost only player color in HD and SD

}  // namespace stardraft
