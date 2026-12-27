// Whether a text is UTF-8.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace stardraft {

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF. (A path made from other bytes throws on
// Windows only: macOS and Linux take each byte. So check a path's text with this first.)
inline bool validUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        if (b < 0x80) {
            ++i;
            continue;
        }
        const int n = b >= 0xF0 && b <= 0xF4 ? 3 : b >= 0xE0 && b <= 0xEF ? 2 : b >= 0xC2 && b <= 0xDF ? 1 : -1;
        if (n < 0 || i + size_t(n) >= s.size()) return false;
        uint32_t c = b & (n == 1 ? 0x1Fu : n == 2 ? 0x0Fu : 0x07u);
        for (int k = 1; k <= n; ++k) {
            const unsigned char t = static_cast<unsigned char>(s[i + size_t(k)]);
            if ((t & 0xC0) != 0x80) return false;
            c = c << 6 | (t & 0x3Fu);
        }
        if ((n == 2 && c < 0x800) || (n == 3 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF)) return false;
        i += size_t(n) + 1;
    }
    return true;
}

}  // namespace stardraft
