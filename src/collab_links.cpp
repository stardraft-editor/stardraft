// Collaborative editing: the server's address, the relay's address of a room and the invite links.
#include "stardraft/collab.h"

#include <algorithm>
#include <cctype>
#include <string>

#include "collab_bytes.h"
#include "monocypher.h"
#include "text_util.h"

namespace stardraft::collab {

namespace {
// "host[:port]": letters, digits, dots and dashes, a port of 1-65535. Loopback: may use http.
bool validHost(const std::string& h, bool& loopback) {
    const size_t colon = h.find(':');
    const std::string name = h.substr(0, colon);
    if (name.empty() || name.size() > 253) return false;
    for (char c : name)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-')) return false;
    if (name.front() == '.' || name.front() == '-' || name.back() == '.' || name.back() == '-') return false;
    if (colon != std::string::npos) {
        const std::string port = h.substr(colon + 1);
        if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
        const int n = std::stoi(port);
        if (n < 1 || n > 65535) return false;
    }
    std::string lower = name;
    for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
    loopback = lower == "localhost" || lower == "127.0.0.1";
    return true;
}
std::string percentDecode(const std::string& s, bool& ok) {
    std::string out;
    ok = true;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        if (i + 2 >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i + 1])) || !std::isxdigit(static_cast<unsigned char>(s[i + 2]))) return ok = false, out;
        out += char(std::stoi(s.substr(i + 1, 2), nullptr, 16));
        i += 2;
    }
    return out;
}
}  // namespace

bool normalizeServer(const std::string& text, std::string& out, std::string& error) {
    std::string s = text::trim(text);
    while (!s.empty() && s.back() == '/') s.pop_back();
    std::string scheme = "https";
    if (const size_t at = s.find("://"); at != std::string::npos) {
        scheme = s.substr(0, at);
        for (char& c : scheme) c = char(std::tolower(static_cast<unsigned char>(c)));
        s = s.substr(at + 3);
    }
    bool loopback = false;
    if ((scheme != "https" && scheme != "http") || !validHost(s, loopback)) {
        error = "The server address is not valid. Type an address such as https://example.trycloudflare.com.";
        return false;
    }
    if (scheme == "http" && !loopback) {
        error = "Use https for a server on another computer (http only for localhost).";
        return false;
    }
    out = scheme + "://" + s;
    return true;
}

std::string relayUrl(const std::string& server, const std::string& room) {
    const std::string path = room.empty() ? "/relay" : roomId(room) ? "/relay/" + room : "";
    if (path.empty()) return {};
    if (server.rfind("https://", 0) == 0) return "wss://" + server.substr(8) + path;
    if (server.rfind("http://", 0) == 0) return "ws://" + server.substr(7) + path;
    return {};
}

std::string relayToken(const Secret& secret) {
    uint8_t out[32];
    static const char label[] = "stardraft-collab relay token";
    crypto_blake2b_keyed(out, sizeof out, secret.data(), secret.size(), reinterpret_cast<const uint8_t*>(label), sizeof label - 1);
    return hex(out, sizeof out);
}

std::string makeInviteLink(const std::string& server, const std::string& room, Role role, const Secret& secret) {
    return server + "/j/" + room + "#" + (role == Role::Edit ? "e" : "v") + base64url(secret.data(), secret.size());
}

bool parseInviteLink(const std::string& text, InviteLink& out, std::string& error) {
    error = "This is not a StarDraft invite link. It looks like https://<server>/j/<room>#e<code>.";
    std::string s = text::trim(text);
    // A link from a chat can have quotes or angle brackets around it.
    while (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'') || (s.front() == '<' && s.back() == '>')))
        s = text::trim(s.substr(1, s.size() - 2));
    auto custom = [](const std::string& t) {  // stardraft: (any case)
        static const char scheme[] = "stardraft:";
        if (t.size() < sizeof scheme - 1) return false;
        for (size_t i = 0; i + 1 < sizeof scheme; ++i)
            if (std::tolower(static_cast<unsigned char>(t[i])) != scheme[i]) return false;
        return true;
    };
    // The stardraft:// form (the invite page gives stardraft://join?link=<the link, encoded>). The system or the browser
    // can change it a little on the way: a / before the ? or at the end (stardraft://join/?link=...), or no //.
    if (custom(s)) {
        const size_t at = s.find("link=");
        if (at == std::string::npos) return false;
        std::string v = s.substr(at + 5);
        if (const size_t amp = v.find('&'); amp != std::string::npos) v.resize(amp);
        while (!v.empty() && v.back() == '/') v.pop_back();
        bool ok = false;
        s = text::trim(percentDecode(v, ok));
        if (!ok || custom(s)) return false;  // (one level only)
    }
    while (!s.empty() && s.back() == '/') s.pop_back();  // (the secret has no /)
    const size_t hash = s.find('#');
    if (hash == std::string::npos) return false;
    const std::string fragment = s.substr(hash + 1);
    s = s.substr(0, hash);
    const size_t j = s.find("/j/", s.find("://") == std::string::npos ? 0 : s.find("://") + 3);
    if (j == std::string::npos) return false;
    std::string server;
    if (!normalizeServer(s.substr(0, j), server, error)) return false;
    const std::string room = s.substr(j + 3);
    if (!roomId(room) || fragment.size() != 23 || (fragment[0] != 'e' && fragment[0] != 'v')) {
        error = "This invite link is not complete. Ask for the link again.";
        return false;
    }
    if (!unbase64url(fragment.substr(1), out.secret.data(), out.secret.size())) {
        error = "This invite link is not complete. Ask for the link again.";
        return false;
    }
    out.server = server, out.room = room, out.role = fragment[0] == 'e' ? Role::Edit : Role::View;
    error.clear();
    return true;
}

}  // namespace stardraft::collab
