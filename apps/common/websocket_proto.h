#pragma once

// The WebSocket protocol's parts (RFC 6455) that need no socket: the opening handshake's key and its answer (SHA-1,
// base64), a client's frames (masked) and the reader of the server's frames. websocket_posix.cpp uses them; the
// tests check them on every system (websocket_test).

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace stardraft::platform::wsproto {

inline std::string base64(const uint8_t* p, size_t n) {
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = uint32_t(p[i]) << 16 | (i + 1 < n ? uint32_t(p[i + 1]) << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        out += k[v >> 18 & 63], out += k[v >> 12 & 63];
        out += i + 1 < n ? k[v >> 6 & 63] : '=';
        out += i + 2 < n ? k[v & 63] : '=';
    }
    return out;
}

inline void sha1(const uint8_t* data, size_t n, uint8_t out[20]) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::vector<uint8_t> m(data, data + n);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    const uint64_t bits = uint64_t(n) * 8;
    for (int i = 7; i >= 0; --i) m.push_back(uint8_t(bits >> (i * 8)));
    auto rol = [](uint32_t x, int s) { return x << s | x >> (32 - s); };
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(m[at + 4 * i]) << 24 | uint32_t(m[at + 4 * i + 1]) << 16 | uint32_t(m[at + 4 * i + 2]) << 8 | m[at + 4 * i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
            else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
            else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
            else f = b ^ c ^ d, k = 0xCA62C1D6;
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d, d = c, c = rol(b, 30), b = a, a = t;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
    }
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j) out[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
}

// The server's Sec-WebSocket-Accept for a client's Sec-WebSocket-Key.
inline std::string acceptKey(const std::string& key) {
    const std::string s = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    uint8_t d[20];
    sha1(reinterpret_cast<const uint8_t*>(s.data()), s.size(), d);
    return base64(d, 20);
}

enum Op : uint8_t { kContinue = 0, kText = 1, kBinary = 2, kClose = 8, kPing = 9, kPong = 10 };

// A client's frame: final, masked with `mask` (4 bytes; RFC 6455 5.3: a client masks each frame).
inline std::string frame(uint8_t op, const uint8_t* p, size_t n, const uint8_t mask[4]) {
    std::string f;
    f += char(0x80 | op);
    if (n < 126) {
        f += char(0x80 | n);
    } else if (n < 65536) {
        f += char(0x80 | 126), f += char(n >> 8), f += char(n & 255);
    } else {
        f += char(0x80 | 127);
        for (int i = 7; i >= 0; --i) f += char(uint64_t(n) >> (i * 8) & 255);
    }
    f.append(reinterpret_cast<const char*>(mask), 4);
    const size_t at = f.size();
    f.append(reinterpret_cast<const char*>(p), n);
    for (size_t i = 0; i < n; ++i) f[at + i] = char(uint8_t(f[at + i]) ^ mask[i & 3]);
    return f;
}

// The server's frames, from the bytes as they come: next() gives each whole message (the fragments joined) and each
// control frame. A server never masks; a frame that is not valid, or a message larger than `max`, is an error.
class Reader {
public:
    explicit Reader(size_t max) : max_(max) {}
    void add(const char* p, size_t n) { buf_.append(p, n); }
    enum Result { kNone, kMessage, kError };
    // kMessage: `op` (kText, kBinary, kClose, kPing or kPong) and `data`. kError: `why`.
    Result next(uint8_t& op, std::string& data, std::string& why) {
        for (;;) {
            if (buf_.size() - at_ < 2) return compact(), kNone;
            const uint8_t* b = reinterpret_cast<const uint8_t*>(buf_.data()) + at_;
            const bool fin = b[0] & 0x80, masked = b[1] & 0x80;
            const uint8_t code = b[0] & 0x0F;
            if (b[0] & 0x70) return why = "the server sent a frame that is not valid", kError;  // (no extensions)
            uint64_t len = b[1] & 0x7F;
            size_t head = 2;
            if (len == 126) {
                if (buf_.size() - at_ < 4) return compact(), kNone;
                len = uint64_t(b[2]) << 8 | b[3], head = 4;
            } else if (len == 127) {
                if (buf_.size() - at_ < 10) return compact(), kNone;
                len = 0;
                for (int i = 0; i < 8; ++i) len = len << 8 | b[2 + i];
                head = 10;
            }
            if (masked) head += 4;
            const bool control = code >= 8;
            if ((control && (len > 125 || !fin)) || (code > 2 && code < 8) || code > 10) return why = "the server sent a frame that is not valid", kError;
            if (!control && len > max_) return why = "a message was too large", kError;
            if (buf_.size() - at_ < head + len) return compact(), kNone;
            std::string payload(buf_.data() + at_ + head, size_t(len));
            if (masked)
                for (size_t i = 0; i < payload.size(); ++i) payload[i] = char(uint8_t(payload[i]) ^ b[head - 4 + (i & 3)]);
            at_ += head + size_t(len);
            if (control) {
                op = code, data = std::move(payload);
                return kMessage;
            }
            if (code == kContinue ? !inMessage_ : inMessage_) return why = "the server sent a frame that is not valid", kError;
            if (code != kContinue) msgOp_ = code, msg_.clear(), inMessage_ = true;
            if (msg_.size() + payload.size() > max_) return why = "a message was too large", kError;
            msg_ += payload;
            if (!fin) continue;
            inMessage_ = false;
            op = msgOp_, data = std::move(msg_);
            msg_.clear();
            return kMessage;
        }
    }

private:
    void compact() {
        if (at_) buf_.erase(0, at_), at_ = 0;
    }
    std::string buf_, msg_;
    size_t at_ = 0, max_;
    uint8_t msgOp_ = 0;
    bool inMessage_ = false;
};

}  // namespace stardraft::platform::wsproto
