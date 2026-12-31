#pragma once
// Bytes and texts that the parts of collaborative editing share: src/collab.cpp and src/collab_links.cpp.
#include "stardraft/collab.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace stardraft::collab {

struct Writer {
    Bytes b;
    void u8(uint8_t v) { b.push_back(v); }
    void u16(uint16_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
    void u32(uint32_t v) { u16(uint16_t(v)), u16(uint16_t(v >> 16)); }
    void str(const std::string& s) {
        const size_t n = std::min<size_t>(s.size(), 255);
        u8(uint8_t(n));
        b.insert(b.end(), s.begin(), s.begin() + long(n));
    }
};
struct Reader {
    const uint8_t* p;
    size_t n, i = 0;
    bool ok = true;
    bool need(size_t k) {
        if (!ok || n - i < k) return ok = false;
        return true;
    }
    uint8_t u8() { return need(1) ? p[i++] : 0; }
    uint16_t u16() {
        if (!need(2)) return 0;
        const uint16_t v = uint16_t(p[i] | p[i + 1] << 8);
        i += 2;
        return v;
    }
    uint32_t u32() {
        const uint32_t lo = u16();
        return lo | uint32_t(u16()) << 16;
    }
    std::string str() {
        const size_t k = u8();
        if (!need(k)) return {};
        std::string s(reinterpret_cast<const char*>(p + i), k);
        i += k;
        return s;
    }
    bool done() const { return ok && i == n; }
};

inline constexpr char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
inline std::string base64url(const uint8_t* p, size_t n) {
    std::string out;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; ++i) {
        acc = acc << 8 | p[i], bits += 8;
        while (bits >= 6) out += kB64[(acc >> (bits - 6)) & 63], bits -= 6;
    }
    if (bits) out += kB64[(acc << (6 - bits)) & 63];
    return out;
}
inline bool unbase64url(const std::string& s, uint8_t* out, size_t n) {
    if (s.size() != (n * 8 + 5) / 6) return false;
    uint32_t acc = 0;
    int bits = 0;
    size_t o = 0;
    for (char ch : s) {
        const char* at = std::strchr(kB64, ch);
        if (!ch || !at) return false;
        acc = acc << 6 | uint32_t(at - kB64), bits += 6;
        if (bits >= 8) {
            if (o >= n) return false;
            out[o++] = uint8_t(acc >> (bits - 8)), bits -= 8;
        }
    }
    return o == n && (acc & ((1u << bits) - 1)) == 0;  // (the last character's spare bits are 0)
}
inline std::string hex(const uint8_t* p, size_t n) {
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) s += d[p[i] >> 4], s += d[p[i] & 15];
    return s;
}
inline bool roomId(const std::string& s) {
    return s.size() == 12 && std::all_of(s.begin(), s.end(), [](char c) { return c && std::strchr(kB64, c); });
}

}  // namespace stardraft::collab
