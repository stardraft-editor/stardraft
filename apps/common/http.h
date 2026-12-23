#pragma once

// One HTTPS request, for the program's GitHub requests (crash reports, feedback, the update check) and the feedback's
// screenshots (shots.stardraft.app). The system's own
// HTTP code does it: WinHTTP on Windows (http_win32.cpp), curl elsewhere (http_curl.cpp). No program state: a crash's
// sender process calls it too.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace stardraft::platform {

struct HttpReply {
    int status = 0;          // HTTP status; 0 when no reply came
    bool complete = false;   // whole body read: no query, read or file-write failure
    std::string location;    // Location of a 3xx reply (only when followRedirects is false)
    bool refused = false;    // publicOnly: not a plain https address, or its server is not a public one
};

struct HttpRequest {
    std::string url;                       // https://...
    std::string method = "GET";
    std::string accept = "application/json";
    std::string token;                     // sent only to a host of httpTokenHost (as "Authorization: Bearer"), when not empty
    std::string body;                      // sent when not empty (any bytes), as contentType
    std::string contentType = "application/json";  // the body's Content-Type
    bool followRedirects = true;           // false: a 3xx reply gives its Location, with the body not read
    std::string userAgent = "StarDraft";   // the User-Agent header (no personal data)
    // The connection stays open for the next request with this user agent (WinHTTP: one session for the program, its
    // connections are used again: no new TLS handshake). curl ignores it.
    bool keepAlive = false;
    // After each part of the body that is read: the bytes read, and the reply's Content-Length (0: not given). False
    // stops the read: the reply is incomplete (Cancel). curl (http_curl.cpp) calls it once, when the body is read.
    std::function<bool(uint64_t done, uint64_t total)> progress;
    // Only a server with a public address, reached directly and not through a proxy (public_address.h): for an address that
    // the user did not give. Use it with followRedirects false, and check each address of a redirect the same way.
    bool publicOnly = false;
    uint64_t maxBytes = 0;  // a longer body is not read: the reply is incomplete (0: no limit)
};

// The hosts that get the request's token: api.github.com (the issues, the releases) and shots.stardraft.app (the
// feedback's screenshots, tools/feedback-shots). Any other host gets no Authorization header. Case is ignored.
inline bool httpTokenHost(std::string host) {
    for (char& ch : host) ch = char(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
    return host == "api.github.com" || host == "shots.stardraft.app";
}

// `file`: the body of a 200 reply is written there; else the body (of any status) goes into `text`, when it is not
// null. A failed query, read or file write makes the reply incomplete, never a silent success.
HttpReply httpRequest(const HttpRequest& request, std::string* text, const std::filesystem::path* file = nullptr);

}  // namespace stardraft::platform
