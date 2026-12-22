#pragma once

// CRC-32 (zlib's polynomial), as PNG files and the triggers' fingerprints use it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace stardraft {

namespace detail {
constexpr std::array<uint32_t, 256> crcTable() {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        t[i] = c;
    }
    return t;
}
inline constexpr std::array<uint32_t, 256> kCrcTable = crcTable();
}  // namespace detail

// The CRC of `n` bytes; `crc`: the CRC of the bytes before them (0: none), so parts give the CRC of the whole.
inline uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc = 0) {
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = detail::kCrcTable[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
inline uint32_t crc32(std::string_view s) { return crc32(reinterpret_cast<const uint8_t*>(s.data()), s.size()); }

}  // namespace stardraft
