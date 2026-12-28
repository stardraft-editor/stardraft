// The WebSocket client on Linux and the BSDs: a socket of the system, the protocol of websocket_proto.h, and TLS from
// the system's OpenSSL (libssl 3 or 1.1, loaded when the first wss:// connection starts, as libdbus is: the program
// starts also with no libssl, and then only shared maps are not available). One thread connects, reads and writes, so
// the UI thread never waits for the network. No proxy: the connection goes directly to the server.

#include "websocket.h"
#include "websocket_proto.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <type_traits>

namespace stardraft::platform {

namespace {

// --- OpenSSL, loaded at run time (the functions of 1.1 and 3 that a client needs) -------------------------------------
struct Ssl {
    bool ok = false;
    int (*initSsl)(uint64_t, const void*) = nullptr;
    const void* (*clientMethod)() = nullptr;
    void* (*ctxNew)(const void*) = nullptr;
    void (*ctxFree)(void*) = nullptr;
    int (*ctxDefaultPaths)(void*) = nullptr;
    void (*ctxSetVerify)(void*, int, void*) = nullptr;
    long (*ctxCtrl)(void*, int, long, void*) = nullptr;
    void* (*sslNew)(void*) = nullptr;
    void (*sslFree)(void*) = nullptr;
    int (*setFd)(void*, int) = nullptr;
    long (*sslCtrl)(void*, int, long, void*) = nullptr;
    int (*set1Host)(void*, const char*) = nullptr;
    int (*connect)(void*) = nullptr;
    int (*read)(void*, void*, int) = nullptr;
    int (*write)(void*, const void*, int) = nullptr;
    int (*getError)(const void*, int) = nullptr;
    int (*shutdown)(void*) = nullptr;
    long (*verifyResult)(const void*) = nullptr;
};
constexpr int kSslVerifyPeer = 1, kWantRead = 2, kWantWrite = 3;
constexpr int kCtrlMode = 33, kCtrlHostName = 55, kCtrlMinProto = 123;
constexpr long kModePartialWrite = 1, kModeMovingBuffer = 2, kTls12 = 0x0303;

const Ssl& ssl() {
    static Ssl s;
    static std::once_flag once;
    std::call_once(once, [] {
        void* lib = nullptr;
        for (const char* name : {"libssl.so.3", "libssl.so.1.1", "libssl.so"})
            if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        if (!lib) return;
        auto get = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(lib, name));
            return f != nullptr;
        };
        s.ok = get(s.initSsl, "OPENSSL_init_ssl") && get(s.clientMethod, "TLS_client_method") && get(s.ctxNew, "SSL_CTX_new") &&
               get(s.ctxFree, "SSL_CTX_free") && get(s.ctxDefaultPaths, "SSL_CTX_set_default_verify_paths") && get(s.ctxSetVerify, "SSL_CTX_set_verify") &&
               get(s.ctxCtrl, "SSL_CTX_ctrl") && get(s.sslNew, "SSL_new") && get(s.sslFree, "SSL_free") && get(s.setFd, "SSL_set_fd") &&
               get(s.sslCtrl, "SSL_ctrl") && get(s.set1Host, "SSL_set1_host") && get(s.connect, "SSL_connect") && get(s.read, "SSL_read") &&
               get(s.write, "SSL_write") && get(s.getError, "SSL_get_error") && get(s.shutdown, "SSL_shutdown") &&
               get(s.verifyResult, "SSL_get_verify_result");
        if (s.ok) s.ok = s.initSsl(0, nullptr) == 1;
    });
    return s;
}

struct Url {
    bool secure = false;
    std::string host, port, path;
};
bool parseUrl(const std::string& u, Url& out) {
    std::string rest;
    if (u.rfind("wss://", 0) == 0) out.secure = true, rest = u.substr(6);
    else if (u.rfind("ws://", 0) == 0) rest = u.substr(5);
    else return false;
    const size_t slash = rest.find('/');
    std::string hostPort = rest.substr(0, slash);
    out.path = slash == std::string::npos ? "/" : rest.substr(slash);
    out.port = out.secure ? "443" : "80";
    if (!hostPort.empty() && hostPort[0] == '[') {  // ([::1]:8787)
        const size_t end = hostPort.find(']');
        if (end == std::string::npos) return false;
        out.host = hostPort.substr(1, end - 1);
        if (end + 1 < hostPort.size()) {
            if (hostPort[end + 1] != ':') return false;
            out.port = hostPort.substr(end + 2);
        }
    } else if (const size_t colon = hostPort.rfind(':'); colon != std::string::npos) {
        out.host = hostPort.substr(0, colon), out.port = hostPort.substr(colon + 1);
    } else {
        out.host = hostPort;
    }
    if (out.host.empty() || out.port.empty() || out.port.find_first_not_of("0123456789") != std::string::npos) return false;
    for (char ch : out.host + out.path)
        if (uint8_t(ch) <= ' ') return false;  // (no spaces or line ends in the request)
    return true;
}

class PosixWebSocket final : public WebSocket {
public:
    PosixWebSocket(std::string url, Handlers h, size_t maxMessage) : url_(std::move(url)), h_(std::move(h)), reader_(maxMessage) {
        if (pipe(wake_) != 0) wake_[0] = wake_[1] = -1;
        for (int fd : wake_)
            if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK), fcntl(fd, F_SETFD, FD_CLOEXEC);
        thread_ = std::thread([this] { run(); });
    }
    ~PosixWebSocket() override {
        close();
        if (thread_.joinable()) thread_.detach();  // (closed from its own handler: the thread ends by itself)
        for (int fd : wake_)
            if (fd >= 0) ::close(fd);
    }

    void sendText(std::string text) override { queue(kText, text.data(), text.size()); }
    void sendBinary(std::vector<uint8_t> data) override { queue(kBinary, data.data(), data.size()); }

    void close() override {
        const bool self = thread_.get_id() == std::this_thread::get_id();
        {
            // What the queue holds goes first (a goodbye), for at most 2 seconds.
            std::unique_lock<std::mutex> lock(m_);
            if (open_ && !closing_ && !self) cv_.wait_for(lock, std::chrono::seconds(2), [&] { return (out_.empty() && !writing_) || done_; });
            if (closing_ && !thread_.joinable()) return;
            closing_ = true;
            if (fd_ >= 0 && !open_) ::shutdown(fd_, SHUT_RDWR);  // (a connect or a handshake that waits ends; open: the wake pipe)
        }
        wake();
        if (thread_.joinable() && !self) thread_.join();
    }

private:
    static constexpr uint8_t kText = wsproto::kText, kBinary = wsproto::kBinary;

    void queue(uint8_t op, const void* p, size_t n) {
        uint8_t mask[4];
        {
            std::lock_guard<std::mutex> lock(m_);
            if (closing_ || done_) return;
            for (uint8_t& b : mask) b = uint8_t(rng_());
            out_.push_back(wsproto::frame(op, static_cast<const uint8_t*>(p), n, mask));
        }
        wake();
    }
    void wake() {
        if (wake_[1] >= 0) {
            const char b = 1;
            [[maybe_unused]] const ssize_t r = ::write(wake_[1], &b, 1);
        }
    }
    bool stopping() {
        std::lock_guard<std::mutex> lock(m_);
        return closing_;
    }
    void finish(const std::string& why) {
        bool call = false;
        {
            std::lock_guard<std::mutex> lock(m_);
            call = !closing_ && !reported_;
            reported_ = true, done_ = true;
        }
        cv_.notify_all();
        if (call && h_.closed) h_.closed(why);
    }

    // Waits until the socket can be read (or written: `write`), for at most `ms` (-1: no limit); `woken`: also until a
    // send wakes it. false: the time went, or close() was called.
    bool waitIo(bool read, bool write, int ms, bool woken = false) {
        pollfd p[2] = {{fd_, short((read ? POLLIN : 0) | (write ? POLLOUT : 0)), 0}, {wake_[0], POLLIN, 0}};
        for (;;) {
            if (stopping()) return false;
            const int r = ::poll(p, wake_[0] >= 0 ? 2 : 1, ms);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return false;
            if (p[1].revents & POLLIN) {
                char buf[64];
                while (::read(wake_[0], buf, sizeof buf) > 0) {}
                if (stopping()) return false;
                if (woken) return true;  // (there is something to send)
            }
            if (p[0].revents) return true;
            p[1].revents = 0;
        }
    }

    // One read or write: > 0 bytes, 0 nothing now (`wantRead` and `wantWrite` say what to wait for), -1 the end.
    ssize_t ioRead(char* p, size_t n, bool& wantRead, bool& wantWrite) {
        wantRead = wantWrite = false;
        if (tls_) {
            const int r = ssl().read(tls_, p, int(std::min<size_t>(n, 1 << 30)));
            if (r > 0) return r;
            const int e = ssl().getError(tls_, r);
            if (e == kWantRead) return wantRead = true, 0;
            if (e == kWantWrite) return wantWrite = true, 0;
            return -1;
        }
        const ssize_t r = ::recv(fd_, p, n, 0);
        if (r > 0) return r;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return wantRead = true, 0;
        return -1;
    }
    ssize_t ioWrite(const char* p, size_t n, bool& wantRead, bool& wantWrite) {
        wantRead = wantWrite = false;
        if (tls_) {
            const int r = ssl().write(tls_, p, int(std::min<size_t>(n, 1 << 30)));
            if (r > 0) return r;
            const int e = ssl().getError(tls_, r);
            if (e == kWantRead) return wantRead = true, 0;
            if (e == kWantWrite) return wantWrite = true, 0;
            return -1;
        }
#ifdef MSG_NOSIGNAL
        const ssize_t r = ::send(fd_, p, n, MSG_NOSIGNAL);
#else
        const ssize_t r = ::send(fd_, p, n, 0);
#endif
        if (r > 0) return r;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return wantWrite = true, 0;
        return -1;
    }
    // All of it, waiting as needed (the handshake), for at most 15 seconds a step.
    bool writeAll(const std::string& s) {
        size_t at = 0;
        while (at < s.size()) {
            bool wr, ww;
            const ssize_t r = ioWrite(s.data() + at, s.size() - at, wr, ww);
            if (r < 0) return false;
            if (r > 0) at += size_t(r);
            else if (!waitIo(wr, ww, 15000)) return false;
        }
        return true;
    }

    // The server's addresses. getaddrinfo cannot be stopped, so it runs on a thread of its own that this one waits for
    // (at most 15 seconds, or until close()): close() never waits for a name server.
    struct Lookup {
        std::mutex m;
        std::condition_variable cv;
        bool done = false, abandoned = false;
        addrinfo* list = nullptr;
    };
    addrinfo* lookUp(const Url& u) {
        auto lk = std::make_shared<Lookup>();
        std::thread([lk, host = u.host, port = u.port] {
            addrinfo hints{}, *list = nullptr;
            hints.ai_family = AF_UNSPEC, hints.ai_socktype = SOCK_STREAM;
            if (getaddrinfo(host.c_str(), port.c_str(), &hints, &list) != 0) list = nullptr;
            std::lock_guard<std::mutex> lock(lk->m);
            if (lk->abandoned) {
                if (list) freeaddrinfo(list);
            } else {
                lk->list = list;
            }
            lk->done = true;
            lk->cv.notify_all();
        }).detach();
        std::unique_lock<std::mutex> lock(lk->m);
        for (int step = 0; step < 150 && !lk->done; ++step) {
            lk->cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return lk->done; });
            if (!lk->done && stopping()) break;
        }
        if (!lk->done) {
            lk->abandoned = true;  // (the thread frees what it finds)
            return nullptr;
        }
        return lk->list;
    }

    bool connectSocket(const Url& u, std::string& why) {
        addrinfo* list = lookUp(u);
        if (!list) return why = stopping() ? "" : "could not find the server", false;
        bool ok = false;
        for (addrinfo* a = list; a && !ok && !stopping(); a = a->ai_next) {
            const int fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (fd < 0) continue;
            fcntl(fd, F_SETFD, FD_CLOEXEC);
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
            const int one = 1;
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
            {
                std::lock_guard<std::mutex> lock(m_);
                if (closing_) {
                    ::close(fd);
                    break;
                }
                fd_ = fd;
            }
            if (::connect(fd, a->ai_addr, a->ai_addrlen) == 0) {
                ok = true;
            } else if (errno == EINPROGRESS && waitIo(false, true, 15000)) {
                int err = 0;
                socklen_t len = sizeof err;
                ok = getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
            }
            if (!ok) {
                std::lock_guard<std::mutex> lock(m_);
                ::close(fd_), fd_ = -1;
            }
        }
        freeaddrinfo(list);
        if (!ok) return why = "could not connect to the server", false;
        const int one = 1;
        setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);  // (cursors and edits: small messages that must not wait)
        return true;
    }

    bool startTls(const Url& u, std::string& why) {
        const Ssl& s = ssl();
        if (!s.ok) return why = "this system has no OpenSSL library (libssl) for secure connections", false;
        ctx_ = s.ctxNew(s.clientMethod());
        if (!ctx_) return why = "could not start a secure connection", false;
        s.ctxCtrl(ctx_, kCtrlMinProto, kTls12, nullptr);
        s.ctxCtrl(ctx_, kCtrlMode, kModePartialWrite | kModeMovingBuffer, nullptr);
        s.ctxDefaultPaths(ctx_);  // (the system's certificate authorities)
        s.ctxSetVerify(ctx_, kSslVerifyPeer, nullptr);
        tls_ = s.sslNew(ctx_);
        if (!tls_ || s.setFd(tls_, fd_) != 1 || s.set1Host(tls_, u.host.c_str()) != 1) return why = "could not start a secure connection", false;
        s.sslCtrl(tls_, kCtrlHostName, 0, const_cast<char*>(u.host.c_str()));  // (SNI: the server's name)
        for (;;) {
            const int r = s.connect(tls_);
            if (r == 1) break;
            const int e = s.getError(tls_, r);
            if ((e != kWantRead && e != kWantWrite) || !waitIo(e == kWantRead, e == kWantWrite, 15000)) {
                if (stopping()) return false;
                return why = s.verifyResult(tls_) != 0 ? "the server's certificate is not valid" : "could not make a secure connection to the server", false;
            }
        }
        return true;
    }

    // The opening handshake: GET with the upgrade; the answer must be 101 with the key's answer.
    bool upgrade(const Url& u, std::string& why) {
        uint8_t raw[16];
        {
            std::lock_guard<std::mutex> lock(m_);
            for (uint8_t& b : raw) b = uint8_t(rng_());
        }
        const std::string key = wsproto::base64(raw, sizeof raw);
        const bool defaultPort = u.port == (u.secure ? "443" : "80");
        const std::string host = (u.host.find(':') != std::string::npos ? "[" + u.host + "]" : u.host) + (defaultPort ? "" : ":" + u.port);
        const std::string req = "GET " + u.path + " HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
                                "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: StarDraft\r\n\r\n";
        if (!writeAll(req)) return why = "could not connect to the server", false;
        std::string head;
        char buf[4096];
        size_t end;
        while ((end = head.find("\r\n\r\n")) == std::string::npos) {
            if (head.size() > 16384) return why = "the server did not answer as a StarDraft relay", false;
            bool wr, ww;
            const ssize_t r = ioRead(buf, sizeof buf, wr, ww);
            if (r < 0) return why = "could not connect to the server", false;
            if (r > 0) head.append(buf, size_t(r));
            else if (!waitIo(wr, ww, 15000)) return why = stopping() ? "" : "the server did not answer", false;
        }
        reader_.add(head.data() + end + 4, head.size() - end - 4);  // (frames that came with the answer)
        head.resize(end + 2);
        int status = 0;
        if (head.rfind("HTTP/1.1 ", 0) == 0) status = std::atoi(head.c_str() + 9);
        if (status != 101) return why = "the server did not answer as a StarDraft relay (HTTP " + std::to_string(status) + ")", false;
        // (the header names in any case)
        std::string lower = head;
        for (char& ch : lower) ch = char(std::tolower(uint8_t(ch)));
        const size_t at = lower.find("\r\nsec-websocket-accept:");
        if (at == std::string::npos) return why = "the server did not answer as a StarDraft relay", false;
        std::string value = head.substr(at + 23, head.find("\r\n", at + 2) - at - 23);
        value.erase(0, value.find_first_not_of(" \t"));
        value.erase(value.find_last_not_of(" \t") + 1);
        if (value != wsproto::acceptKey(key)) return why = "the server did not answer as a StarDraft relay", false;
        return true;
    }

    void run() {
        // (a write to a socket that the server closed gives EPIPE, not a signal that ends the program: OpenSSL writes
        // with write(), which has no MSG_NOSIGNAL)
        sigset_t pipeSig;
        sigemptyset(&pipeSig);
        sigaddset(&pipeSig, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipeSig, nullptr);
        std::string why;
        Url u;
        if (wake_[0] < 0) return finish("could not connect to the server");
        if (!parseUrl(url_, u)) return finish("the server address is not valid");
        if (!connectSocket(u, why) || (u.secure && !startTls(u, why)) || !upgrade(u, why)) {
            cleanup();
            return finish(stopping() ? "" : why);
        }
        {
            std::lock_guard<std::mutex> lock(m_);
            open_ = true;
        }
        if (h_.opened && !stopping()) h_.opened();
        why = loop();
        cleanup();
        finish(why);
    }

    // Reads and writes until the end; returns why it ended ("" normally).
    std::string loop() {
        std::string wbuf;   // the frame being written (OpenSSL: the same bytes again after a want)
        std::string pongs;  // control frames that go after it
        bool readWantsWrite = false;
        std::vector<char> buf(64 * 1024);
        for (;;) {
            // What to send: the frame in progress, then the answers to pings, then the queue.
            bool stop = false;
            if (wbuf.empty()) {
                std::lock_guard<std::mutex> lock(m_);
                stop = closing_;
                if (!stop && !pongs.empty()) wbuf.swap(pongs);
                else if (!stop && !out_.empty()) wbuf = std::move(out_.front()), out_.pop_front();
                writing_ = !wbuf.empty();
            }
            if (stop) return goodbye(wbuf);  // (after the lock: goodbye() takes it again)
            if (!wbuf.empty()) cv_.notify_all();
            bool writeWantsRead = false;
            std::string ended;  // why the connection ended (what came before the end still goes to the handlers)
            while (!wbuf.empty()) {
                bool wr, ww;
                const ssize_t r = ioWrite(wbuf.data(), wbuf.size(), wr, ww);
                if (r < 0) {
                    ended = "could not send to the server";
                    break;
                }
                if (r == 0) {
                    writeWantsRead = wr && !ww;
                    break;
                }
                wbuf.erase(0, size_t(r));
                if (wbuf.empty()) {
                    std::lock_guard<std::mutex> lock(m_);
                    if (!pongs.empty()) wbuf.swap(pongs);
                    else if (!out_.empty()) wbuf = std::move(out_.front()), out_.pop_front();
                    writing_ = !wbuf.empty();
                }
            }
            if (wbuf.empty()) cv_.notify_all();  // (close() waits for the queue)
            // What came: each whole message to the handlers, also when the connection's end came with them (the server's
            // close frame and the end often come together: that is a normal end, not a lost connection).
            readWantsWrite = false;
            for (;;) {
                bool wr, ww;
                const ssize_t r = ioRead(buf.data(), buf.size(), wr, ww);
                if (r < 0) {
                    if (ended.empty()) ended = "the connection was lost";
                    break;
                }
                if (r == 0) {
                    readWantsWrite = ww;
                    break;
                }
                reader_.add(buf.data(), size_t(r));
            }
            for (;;) {
                uint8_t op = 0;
                std::string data, bad;
                const auto res = reader_.next(op, data, bad);
                if (res == wsproto::Reader::kNone) break;
                if (res == wsproto::Reader::kError) return bad;
                if (stopping()) return ended.empty() ? goodbye(wbuf) : "";
                if (op == wsproto::kText) {
                    if (h_.text) h_.text(std::move(data));
                } else if (op == wsproto::kBinary) {
                    if (h_.binary) h_.binary(std::vector<uint8_t>(data.begin(), data.end()));
                } else if (op == wsproto::kPing) {
                    uint8_t mask[4];
                    {
                        std::lock_guard<std::mutex> lock(m_);
                        for (uint8_t& b : mask) b = uint8_t(rng_());
                    }
                    pongs += wsproto::frame(wsproto::kPong, reinterpret_cast<const uint8_t*>(data.data()), data.size(), mask);
                } else if (op == wsproto::kClose) {
                    const int code = data.size() >= 2 ? uint8_t(data[0]) << 8 | uint8_t(data[1]) : 0;
                    if (wbuf.empty()) {  // (the answer; not in the middle of a frame that is partly written)
                        const std::string f = closeFrame(code ? code : 1000);
                        bool wr, ww;
                        ioWrite(f.data(), f.size(), wr, ww);
                    }
                    return code == 1000 || code == 0 ? "" : "the server closed the connection (" + std::to_string(code) + ")";
                }
            }
            if (!ended.empty()) return stopping() ? "" : ended;
            if (!pongs.empty() && wbuf.empty()) continue;  // (the answer goes now)
            const bool more = [&] {
                std::lock_guard<std::mutex> lock(m_);
                return !out_.empty();
            }();
            if (more && wbuf.empty()) continue;
            // Wait: for data, for room to write, or for close() or a send (the wake pipe).
            waitIo(true, (!wbuf.empty() && !writeWantsRead) || readWantsWrite, -1, true);
            if (stopping()) return goodbye(wbuf);
        }
    }

    // close(): a close frame, then what the server still sends is read and dropped until its answer, for at most 1
    // second, so that the connection ends normally (a socket closed with unread data resets the connection, and the
    // server can lose the last messages, such as the host's goodbye).
    // A frame that is partly written (`wbuf`) is finished first (the close frame cannot go in the middle of it); when
    // that does not work in the time, no close frame goes.
    std::string goodbye(std::string& wbuf) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        const auto left = [&] { return std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count(); };
        wbuf += closeFrame(1000);
        while (!wbuf.empty()) {
            bool wr, ww;
            const ssize_t r = ioWrite(wbuf.data(), wbuf.size(), wr, ww);
            if (r < 0 || left() <= 0) return "";
            if (r > 0) {
                wbuf.erase(0, size_t(r));
                continue;
            }
            pollfd p{fd_, short(wr && !ww ? POLLIN : POLLOUT), 0};
            if (::poll(&p, 1, int(left())) <= 0) return "";
        }
        std::vector<char> buf(16 * 1024);
        for (;;) {
            if (left() <= 0) return "";
            pollfd p{fd_, POLLIN, 0};
            if (::poll(&p, 1, int(left())) <= 0) return "";
            bool wr, ww;
            const ssize_t r = ioRead(buf.data(), buf.size(), wr, ww);
            if (r < 0) return "";
            if (r == 0) continue;
            reader_.add(buf.data(), size_t(r));
            uint8_t op = 0;
            std::string data, bad;
            for (;;) {
                const auto res = reader_.next(op, data, bad);
                if (res == wsproto::Reader::kError) return "";
                if (res == wsproto::Reader::kNone) break;
                if (op == wsproto::kClose) return "";
            }
        }
    }

    // A close frame (the caller must not hold m_).
    std::string closeFrame(int code) {
        const uint8_t body[2] = {uint8_t(code >> 8), uint8_t(code & 255)};
        uint8_t mask[4];
        {
            std::lock_guard<std::mutex> lock(m_);
            for (uint8_t& b : mask) b = uint8_t(rng_());
        }
        return wsproto::frame(wsproto::kClose, body, 2, mask);
    }

    void cleanup() {
        std::lock_guard<std::mutex> lock(m_);
        if (tls_) ssl().sslFree(tls_), tls_ = nullptr;
        if (ctx_) ssl().ctxFree(ctx_), ctx_ = nullptr;
        if (fd_ >= 0) ::close(fd_), fd_ = -1;
        out_.clear();
        writing_ = false;
    }

    std::string url_;
    Handlers h_;
    wsproto::Reader reader_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::string> out_;  // whole frames, masked
    std::mt19937 rng_{std::random_device{}()};  // (the masks and the key: RFC 6455 asks for no secret, only for each one new)
    bool closing_ = false, reported_ = false, open_ = false, done_ = false, writing_ = false;
    int fd_ = -1, wake_[2] = {-1, -1};
    void* ctx_ = nullptr;
    void* tls_ = nullptr;
    std::thread thread_;
};

}  // namespace

bool webSocketsAvailable() { return true; }

std::unique_ptr<WebSocket> WebSocket::connect(const std::string& url, Handlers handlers, size_t maxMessage) {
    return std::make_unique<PosixWebSocket>(url, std::move(handlers), maxMessage);
}

}  // namespace stardraft::platform
