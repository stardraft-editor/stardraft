#include "stardraft/webp_image.h"

#include <cstring>
#include <utility>

#include <webp/decode.h>

namespace stardraft {

bool isWebp(const std::vector<uint8_t>& file) {
    return file.size() >= 12 && std::memcmp(file.data(), "RIFF", 4) == 0 && std::memcmp(file.data() + 8, "WEBP", 4) == 0;
}

bool decodeWebp(const std::vector<uint8_t>& file, int& width, int& height, std::vector<uint8_t>& rgba) {
    constexpr int kMaxSide = 4096;  // (the files come from the network: a few bytes can say 16383 x 16383, 1 GB)
    WebPBitstreamFeatures f;
    if (!isWebp(file) || WebPGetFeatures(file.data(), file.size(), &f) != VP8_STATUS_OK) return false;
    if (f.has_animation || f.width <= 0 || f.height <= 0 || f.width > kMaxSide || f.height > kMaxSide) return false;
    std::vector<uint8_t> px(size_t(f.width) * size_t(f.height) * 4);
    if (!WebPDecodeRGBAInto(file.data(), file.size(), px.data(), px.size(), f.width * 4)) return false;
    width = f.width, height = f.height, rgba = std::move(px);
    return true;
}

}  // namespace stardraft
