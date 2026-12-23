#pragma once
// Requests that may only go to a public server (http.h: HttpRequest::publicOnly): the address is a plain https one, and every
// address that its host name has is a public one, not this computer, a private network or a reserved range.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32")
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace stardraft::platform {

inline bool publicIpv4(const uint8_t* a) {
    if (a[0] == 0 || a[0] == 10 || a[0] == 127 || a[0] >= 224) return false;  // (this network, private, loopback, multicast, reserved)
    if (a[0] == 100 && (a[1] & 0xC0) == 64) return false;                      // 100.64/10: a provider's own
    if (a[0] == 169 && a[1] == 254) return false;                              // link-local (a cloud machine's data)
    if (a[0] == 172 && (a[1] & 0xF0) == 16) return false;
    if (a[0] == 192 && (a[1] == 168 || (a[1] == 0 && (a[2] == 0 || a[2] == 2)) || (a[1] == 88 && a[2] == 99))) return false;
    if (a[0] == 198 && ((a[1] & 0xFE) == 18 || (a[1] == 51 && a[2] == 100))) return false;
    return !(a[0] == 203 && a[1] == 0 && a[2] == 113);
}
inline bool publicIpv6(const uint8_t* a) {
    static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF}, nat64[12] = {0, 0x64, 0xFF, 0x9B};
    if (!std::memcmp(a, mapped, 12) || !std::memcmp(a, nat64, 12)) return publicIpv4(a + 12);
    if ((a[0] & 0xE0) != 0x20) return false;                                   // only 2000::/3 is given out
    if (a[0] == 0x20 && a[1] == 0x01 && a[2] < 2) return false;                // 2001::/23: Teredo and other special uses
    if (a[0] == 0x20 && a[1] == 0x01 && a[2] == 0x0D && a[3] == 0xB8) return false;
    if (a[0] == 0x20 && a[1] == 0x02) return false;                            // 6to4: an IPv4 address in it
    return !(a[0] == 0x3F && a[1] == 0xFF && (a[2] & 0xF0) == 0);
}
inline bool publicSockaddr(const sockaddr* s) {
    if (s->sa_family == AF_INET) return publicIpv4(reinterpret_cast<const uint8_t*>(&reinterpret_cast<const sockaddr_in*>(s)->sin_addr));
    if (s->sa_family == AF_INET6) return publicIpv6(reinterpret_cast<const uint8_t*>(&reinterpret_cast<const sockaddr_in6*>(s)->sin6_addr));
    return false;
}

// `url` as https://host[:port][/...]: the host has only letters, digits, dots and hyphens (or is an IPv6 address in
// brackets), so that no two programs read another host in it, and there is no user name in it.
inline bool plainHttpsUrl(const std::string& url, std::string& host, std::string& port) {
    if (url.rfind("https://", 0) != 0) return false;
    for (const char ch : url)
        if (static_cast<unsigned char>(ch) <= 0x20 || static_cast<unsigned char>(ch) >= 0x7F || ch == '\\' || ch == '"') return false;
    const size_t end = std::min(url.find_first_of("/?#", 8), url.size());
    std::string place = url.substr(8, end - 8);
    port = "443";
    const size_t bracket = place.empty() || place[0] != '[' ? std::string::npos : place.find(']');
    const size_t colon = place.find(':', bracket == std::string::npos ? 0 : bracket);
    if (colon != std::string::npos) {
        port = place.substr(colon + 1), place.resize(colon);
        if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) return false;
    }
    if (bracket != std::string::npos) {
        if (place.size() < 4 || place.back() != ']') return false;
        host = place.substr(1, place.size() - 2);
        return host.find_first_not_of("0123456789abcdefABCDEF:.") == std::string::npos;
    }
    host = place;
    return !host.empty() && host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") == std::string::npos;
}

// The addresses of `host` now. False when it has none, or one that is not public.
inline bool publicAddresses(const std::string& host, const std::string& port, std::vector<std::string>& out) {
#ifdef _WIN32
    WSADATA data;
    static const bool started = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    if (!started) return false;
#endif
    addrinfo hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &list) != 0) return false;
    bool all = list != nullptr;
    for (const addrinfo* a = list; a; a = a->ai_next) {
        char text[128] = "";
        if (!publicSockaddr(a->ai_addr) || getnameinfo(a->ai_addr, socklen_t(a->ai_addrlen), text, sizeof text, nullptr, 0, NI_NUMERICHOST) != 0) all = false;
        else out.push_back(text);
    }
    freeaddrinfo(list);
    return all;
}

}  // namespace stardraft::platform
