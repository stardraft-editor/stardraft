// The WebSocket client (apps/common/websocket.h) with no game data: the protocol's parts (websocket_proto.h: the
// handshake's answer, frames, fragments, sizes) on every system, and, with a relay's address, the client of this system
// through a running relay (tools/collab-relay/relay.mjs): a keep-alive ping and its pong, a room, a member, and messages
// both ways that need each frame length (small, 16-bit and 64-bit).
//
//   websocket_test                                  (the protocol's parts only)
//   node tools/collab-relay/relay.mjs --port 18788
//   websocket_test http://127.0.0.1:18788
//   websocket_test --open wss://collab.stardraft.app/relay    (a secure connection opens: TLS and the upgrade)

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "websocket.h"
#include "websocket_proto.h"

using namespace stardraft::platform;

static int gFails = 0;
#define CHECK(c, what)                                                     \
    do {                                                                   \
        if (c) std::printf("ok   %s\n", what);                             \
        else std::printf("FAIL %s (line %d)\n", what, __LINE__), ++gFails; \
    } while (0)

// A server's frame (not masked), for the reader's checks.
static std::string serverFrame(uint8_t op, const std::string& data, bool fin = true) {
    const uint8_t none[4] = {0, 0, 0, 0};
    std::string f = wsproto::frame(op, reinterpret_cast<const uint8_t*>(data.data()), data.size(), none);
    if (!fin) f[0] = char(uint8_t(f[0]) & 0x7F);
    // (the mask bit off and the 4 mask bytes out: a server's frame)
    f[1] = char(uint8_t(f[1]) & 0x7F);
    const size_t head = data.size() < 126 ? 2 : data.size() < 65536 ? 4 : 10;
    f.erase(head, 4);
    return f;
}

static void protocol() {
    CHECK(wsproto::acceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", "proto: the handshake's answer (RFC 6455's example)");
    CHECK(wsproto::base64(reinterpret_cast<const uint8_t*>("ab"), 2) == "YWI=" && wsproto::base64(reinterpret_cast<const uint8_t*>("abc"), 3) == "YWJj",
          "proto: base64");
    const uint8_t mask[4] = {1, 2, 3, 4};
    const std::string hi = "hi";
    const std::string f = wsproto::frame(wsproto::kText, reinterpret_cast<const uint8_t*>(hi.data()), 2, mask);
    CHECK(f.size() == 8 && uint8_t(f[0]) == 0x81 && uint8_t(f[1]) == 0x82 && f[6] == char('h' ^ 1) && f[7] == char('i' ^ 2), "proto: a client's frame is masked");
    const std::string mid(300, 'x'), big(70000, 'y');
    CHECK(uint8_t(wsproto::frame(2, reinterpret_cast<const uint8_t*>(mid.data()), mid.size(), mask)[1]) == (0x80 | 126) &&
              uint8_t(wsproto::frame(2, reinterpret_cast<const uint8_t*>(big.data()), big.size(), mask)[1]) == (0x80 | 127),
          "proto: 16-bit and 64-bit lengths");

    wsproto::Reader r(100000);
    uint8_t op = 0;
    std::string data, why;
    const std::string all = serverFrame(1, "hello") + serverFrame(2, mid) + serverFrame(9, "p") + serverFrame(2, big);
    for (size_t i = 0; i < all.size(); i += 7) r.add(all.data() + i, std::min<size_t>(7, all.size() - i));  // (in small pieces)
    bool ok = r.next(op, data, why) == wsproto::Reader::kMessage && op == 1 && data == "hello";
    ok = ok && r.next(op, data, why) == wsproto::Reader::kMessage && op == 2 && data == mid;
    ok = ok && r.next(op, data, why) == wsproto::Reader::kMessage && op == 9 && data == "p";
    ok = ok && r.next(op, data, why) == wsproto::Reader::kMessage && op == 2 && data == big;
    CHECK(ok && r.next(op, data, why) == wsproto::Reader::kNone, "proto: frames that come in pieces");

    wsproto::Reader frag(100);
    const std::string parts = serverFrame(1, "ab", false) + serverFrame(9, "") + serverFrame(0, "cd", false) + serverFrame(0, "e");
    frag.add(parts.data(), parts.size());
    ok = frag.next(op, data, why) == wsproto::Reader::kMessage && op == 9;  // (a control frame between the fragments)
    CHECK(ok && frag.next(op, data, why) == wsproto::Reader::kMessage && op == 1 && data == "abcde", "proto: a message in fragments");

    wsproto::Reader small(10);
    const std::string large = serverFrame(2, std::string(11, 'z'));
    small.add(large.data(), large.size());
    CHECK(small.next(op, data, why) == wsproto::Reader::kError && why == "a message was too large", "proto: a message larger than the limit");
    wsproto::Reader bad(100);
    const std::string cont = serverFrame(0, "x");
    bad.add(cont.data(), cont.size());
    CHECK(bad.next(op, data, why) == wsproto::Reader::kError, "proto: a continuation with no message is refused");
    wsproto::Reader ctl(100);
    std::string longPing = serverFrame(9, std::string(126, 'p'));
    ctl.add(longPing.data(), longPing.size());
    CHECK(ctl.next(op, data, why) == wsproto::Reader::kError, "proto: a control frame over 125 bytes is refused");
}

// One connection: its events in a queue that the test waits on.
struct Conn {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::string> texts;
    std::deque<std::vector<uint8_t>> binaries;
    bool opened = false, closed = false;
    std::string why;
    std::unique_ptr<WebSocket> ws;

    void connect(const std::string& url) {
        WebSocket::Handlers h;
        h.opened = [this] { set([&] { opened = true; }); };
        h.text = [this](std::string t) { set([&] { texts.push_back(std::move(t)); }); };
        h.binary = [this](std::vector<uint8_t> b) { set([&] { binaries.push_back(std::move(b)); }); };
        h.closed = [this](std::string w) { set([&] { closed = true, why = std::move(w); }); };
        ws = WebSocket::connect(url, h);
    }
    template <class F>
    void set(F f) {
        {
            std::lock_guard<std::mutex> lock(m);
            f();
        }
        cv.notify_all();
    }
    template <class F>
    bool wait(F cond, double secs = 5) {
        std::unique_lock<std::mutex> lock(m);
        return cv.wait_for(lock, std::chrono::milliseconds(int(secs * 1000)), cond);
    }
    std::string text(double secs = 5) {
        std::unique_lock<std::mutex> lock(m);
        if (!cv.wait_for(lock, std::chrono::milliseconds(int(secs * 1000)), [&] { return !texts.empty() || closed; }) || texts.empty()) return {};
        std::string t = std::move(texts.front());
        texts.pop_front();
        return t;
    }
};

#if !defined(_WIN32) && !defined(__APPLE__)
// A server on this computer that answers one connection with the handshake, `frames` and the end, all at once: what the
// client (websocket_posix.cpp) reads together must still come to the handlers, in order.
static void endsAtOnce(const std::string& frames, Conn& c) {
    const int ls = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof a;
    if (ls < 0 || ::bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::listen(ls, 1) != 0 ||
        ::getsockname(ls, reinterpret_cast<sockaddr*>(&a), &len) != 0) {
        CHECK(false, "end: a server on this computer");
        if (ls >= 0) ::close(ls);
        return;
    }
    c.connect("ws://127.0.0.1:" + std::to_string(ntohs(a.sin_port)) + "/relay");
    const int s = ::accept(ls, nullptr, nullptr);
    std::string req;
    char buf[1024];
    while (req.find("\r\n\r\n") == std::string::npos) {
        const ssize_t r = ::recv(s, buf, sizeof buf, 0);
        if (r <= 0) break;
        req.append(buf, size_t(r));
    }
    const std::string name = "Sec-WebSocket-Key: ";
    const size_t at = req.find(name);
    const std::string key = at == std::string::npos ? "" : req.substr(at + name.size(), req.find("\r\n", at) - at - name.size());
    const std::string all = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + wsproto::acceptKey(key) + "\r\n\r\n" + frames;
    (void)!::send(s, all.data(), all.size(), 0);
    ::shutdown(s, SHUT_WR);
    c.wait([&] { return c.closed; });
    ::close(s), ::close(ls);
}

static void ends() {
    const std::string normal("\x03\xe8", 2), away("\x03\xf4", 2);  // (1000, 1012)
    Conn a, b, c;
    endsAtOnce(serverFrame(1, "last") + serverFrame(8, normal), a);
    CHECK(a.closed && a.why.empty() && a.text() == "last", "end: a message, the close frame and the end together: a normal end");
    endsAtOnce(serverFrame(8, away), b);
    CHECK(b.closed && b.why == "the server closed the connection (1012)", "end: the server's code is kept");
    endsAtOnce(serverFrame(1, "last"), c);
    CHECK(c.closed && c.why == "the connection was lost" && c.text() == "last", "end: with no close frame the connection was lost, after its last message");
}
#endif

static std::string field(const std::string& json, const std::string& key) {  // (a string or number value, enough for the relay's answers)
    const size_t at = json.find("\"" + key + "\":");
    if (at == std::string::npos) return {};
    size_t v = at + key.size() + 3;
    if (v < json.size() && json[v] == '"') return json.substr(v + 1, json.find('"', v + 1) - v - 1);
    return json.substr(v, json.find_first_of(",}", v) - v);
}

static void live(std::string server) {
    if (server.rfind("http://", 0) == 0) server = "ws://" + server.substr(7);
    else if (server.rfind("https://", 0) == 0) server = "wss://" + server.substr(8);
    while (!server.empty() && server.back() == '/') server.pop_back();
    const std::string view(64, 'a'), edit(64, 'b');
    Conn host;
    host.connect(server + "/relay");
    CHECK(host.wait([&] { return host.opened || host.closed; }) && host.opened, "live: the host connects");
    if (!host.opened) {
        std::printf("     %s\n", host.why.c_str());
        return;
    }
    host.ws->sendText("{\"t\":\"ping\"}");
    CHECK(host.text() == "{\"t\":\"pong\"}", "live: a ping gets a pong (the keep-alive)");
    host.ws->sendText("{\"t\":\"create\",\"v\":1,\"view\":\"" + view + "\",\"edit\":\"" + edit + "\",\"host\":null,\"member\":null}");
    const std::string created = host.text();
    const std::string room = field(created, "room");
    CHECK(field(created, "t") == "created" && room.size() == 12 && field(created, "ping") == "25", "live: a room, 12 characters, with the ping time");

    Conn member;
    member.connect(server + "/relay/" + room);
    CHECK(member.wait([&] { return member.opened || member.closed; }) && member.opened, "live: a member connects");
    member.ws->sendText("{\"t\":\"join\",\"v\":1,\"room\":\"" + room + "\",\"token\":\"" + edit + "\"}");
    const std::string joined = member.text();
    CHECK(field(joined, "t") == "joined" && field(joined, "ping") == "25", "live: the member is in");
    const std::string peer = host.text();
    const uint32_t id = uint32_t(std::atoi(field(peer, "id").c_str()));
    CHECK(field(peer, "t") == "peer" && id > 0, "live: the host hears of it");

    // Each frame length both ways: 5 bytes, 300 (16-bit) and 600 KB (64-bit).
    bool same = true;
    for (size_t n : {size_t(5), size_t(300), size_t(600 * 1024)}) {
        std::vector<uint8_t> out(4 + n);
        out[0] = uint8_t(id >> 24), out[1] = uint8_t(id >> 16), out[2] = uint8_t(id >> 8), out[3] = uint8_t(id);
        for (size_t i = 0; i < n; ++i) out[4 + i] = uint8_t(i * 7 + n);
        host.ws->sendBinary(out);
        same = same && member.wait([&] { return !member.binaries.empty() || member.closed; }, 10) && !member.binaries.empty() &&
               std::vector<uint8_t>(out.begin() + 4, out.end()) == member.binaries.front();
        if (!member.binaries.empty()) member.binaries.pop_front();
        member.ws->sendBinary(std::vector<uint8_t>(out.begin() + 4, out.end()));
        same = same && host.wait([&] { return !host.binaries.empty() || host.closed; }, 10) && !host.binaries.empty() && host.binaries.front() == out;
        if (!host.binaries.empty()) host.binaries.pop_front();
    }
    CHECK(same, "live: messages of 5 bytes, 300 bytes and 600 KB both ways");

    host.ws->sendText("{\"t\":\"close\"}");
    CHECK(member.wait([&] { return member.closed; }) && member.why.empty(), "live: the room ends: the member's connection closes normally");
    if (!member.why.empty()) std::printf("     %s\n", member.why.c_str());
    member.ws->close();
    host.ws->close();
    CHECK(true, "live: close() returns");

    Conn nobody;
    nobody.connect("ws://127.0.0.1:1/relay");
    CHECK(nobody.wait([&] { return nobody.closed; }, 20) && !nobody.why.empty() && !nobody.opened, "live: no server: the connection ends with a reason");
}

int main(int argc, char** argv) {
    if (argc >= 3 && std::string(argv[1]) == "--open") {  // (a secure server: the TLS handshake and the upgrade only)
        Conn c;
        c.connect(argv[2]);
        CHECK(c.wait([&] { return c.opened || c.closed; }, 30) && c.opened, "open: the connection opens");
        if (!c.opened) std::printf("     %s\n", c.why.c_str());
        if (c.ws) c.ws->close();
        std::printf(gFails ? "%d FAILED\n" : "all passed\n", gFails);
        return gFails ? 1 : 0;
    }
    protocol();
#if !defined(_WIN32) && !defined(__APPLE__)
    ends();
#endif
    if (argc >= 2) {
        if (!webSocketsAvailable()) std::printf("FAIL this system has no WebSocket client\n"), ++gFails;
        else live(argv[1]);
    }
    std::printf(gFails ? "%d FAILED\n" : "all passed\n", gFails);
    return gFails ? 1 : 0;
}
