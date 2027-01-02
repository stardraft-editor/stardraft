#pragma once
// WebP pictures (lossless and lossy, not animated), read with libwebp: scmscx.com's minimaps.

#include <cstdint>
#include <vector>

namespace stardraft {

// True when the file's first bytes are those of a WebP file (its content, not its name or its HTTP type).
bool isWebp(const std::vector<uint8_t>& file);
// The picture as RGBA (rows from the top). False: damaged, cut, animated, or more than 4096 pixels wide or high.
bool decodeWebp(const std::vector<uint8_t>& file, int& width, int& height, std::vector<uint8_t>& rgba);

}  // namespace stardraft
