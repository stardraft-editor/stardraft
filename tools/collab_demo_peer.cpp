// A scripted second person in a shared map, for demo videos: it joins a session from an invite link and follows a
// script (its cursor glides, it paints terrain, places units, chats and pings), as a person in another program would.
// No window. The link comes from the command line or, with --clipboard, from the clipboard (Windows: the first
// invite link that is copied after the start, as when the host clicks Copy link).
//
//   collab_demo_peer <StarCraft folder> <script> (--link <link> | --clipboard | --link-file <file>) [--name Sam]
//
// --link-file: the file that the demo's program writes a Copy to (its --clipboard <file>), read when it has a link.
//
// The script has one command on each line (positions in map pixels; # starts a comment):
//   wait <ms>                                     do nothing
//   move <x> <y> <ms>                             the cursor glides to the place
//   paint <terrain> <size> <x> <y> <x> <y> ... <ms>  a brush stroke along the points (the cursor with it)
//   unit <type> <player 1-12> <x> <y> [ms]        place a unit (the cursor glides there in ms, 450 by default)
//   say <text>                                    a chat message
//   chat <text>                                   text at the cursor ("chat" with no text: none)
//   ping <x> <y>                                  point at a place
//   view <x> <y> <w> <h> [zoom]                   the part of the map this person sees, and its zoom in percent
//   brush <iso|tiles|circle|none> [w] [h] [erase] this person's brush
//   hold <unit|doodad|sprite|none> [type] [player 1-12]  what a click of this person would place
//   look <switches> <grid w> <grid h> [terrain overlay] [ranges] [fog player]  this person's view settings, as numbers
//                                                 (cb::Look; the switches: bits of cb::LookBit, 0x for hexadecimal)
//   off                                           the cursor leaves the map
//   end                                           leave the session (else the program stays until the session ends)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "stardraft/collab.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "websocket.h"

using namespace stardraft;
namespace cb = stardraft::collab;

static double seconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

struct Peer final : cb::Outbox {
    std::unique_ptr<platform::WebSocket> ws;
    std::unique_ptr<cb::Session> s;
    std::unique_ptr<Editor> ed;
    const GameData* data = nullptr;
    std::mutex m;
    std::deque<std::function<void()>> q;
    std::string ended;

    void text(const std::string& json) override {
        if (ws) ws->sendText(json);
    }
    void binary(Bytes b) override {
        if (ws) ws->sendBinary(std::move(b));
    }
    void close() override {
        if (ws) ws->close();
    }
    void push(std::function<void()> f) {
        std::lock_guard<std::mutex> lock(m);
        q.push_back(std::move(f));
    }
    void connect(const std::string& url) {
        platform::WebSocket::Handlers h;
        h.opened = [this] { push([this] { if (s) s->opened(); }); };
        h.text = [this](std::string t) { push([this, t] { if (s) s->received(t); }); };
        h.binary = [this](std::vector<uint8_t> b) { push([this, b] { if (s) s->received(Bytes(b.begin(), b.end())); }); };
        h.closed = [this](std::string why) { push([this, why] { if (s) s->closed(why); }); };
        ws = platform::WebSocket::connect(url, h);
    }
    cb::Session::Events events() {
        cb::Session::Events ev;
        ev.status = [](const std::string& t) { std::printf("status: %s\n", t.c_str()), std::fflush(stdout); };
        ev.ended = [this](const std::string& why) { ended = why.empty() ? "(ended)" : why; };
        ev.welcome = [this](const cb::Terrain& t, const std::string& host, cb::Role) {
            ed = std::make_unique<Editor>(*data);
            std::string err;
            if (!ed->newMap(t.width, t.height, uint16_t(t.era & 7), 1, err)) return false;
            if (!t.hasTile) ed->editTerrainSections([](Chk& c) { c.remove("TILE"); });
            s->setEditor(ed.get());
            std::printf("joined the session of %s (%d x %d)\n", host.c_str(), t.width, t.height), std::fflush(stdout);
            return s->editor() != nullptr;
        };
        return ev;
    }
    void pump() {
        std::deque<std::function<void()>> now;
        {
            std::lock_guard<std::mutex> lock(m);
            now.swap(q);
        }
        for (auto& f : now) f();
        if (s) s->tick();
    }
    // Runs the session for that time (about 60 times a second).
    void run(double secs) {
        const double until = seconds() + secs;
        do {
            pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        } while (seconds() < until && ended.empty());
    }
};

#ifdef _WIN32
static std::string clipboardText() {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(h))) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) {
                out.resize(size_t(n - 1));
                WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}
#else
static std::string clipboardText() { return {}; }
#endif

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: collab_demo_peer <StarCraft folder> <script> (--link <link> | --clipboard | --link-file <file>) [--name Sam]\n");
        return 2;
    }
    std::string link, linkFile, name = "Sam", scriptPath = argv[2];
    bool fromClipboard = false;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--link" && i + 1 < argc) link = argv[++i];
        else if (a == "--clipboard") fromClipboard = true;
        else if (a == "--link-file" && i + 1 < argc) linkFile = argv[++i];
        else if (a == "--name" && i + 1 < argc) name = argv[++i];
    }
    GameData data;
    std::string err;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "game data: %s\n", err.c_str()), 2;
    std::vector<std::string> script;
    {
        std::ifstream f(scriptPath);
        if (!f) return std::fprintf(stderr, "no script: %s\n", scriptPath.c_str()), 2;
        for (std::string line; std::getline(f, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t k = line.find_first_not_of(" \t");
            if (k == std::string::npos || line[k] == '#') continue;
            script.push_back(line.substr(k));
        }
    }
    // (a link waits at most 5 minutes: a demo that fails leaves no peer running)
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    if (fromClipboard) {
        const std::string before = clipboardText();
        std::printf("waiting for an invite link on the clipboard\n"), std::fflush(stdout);
        for (;;) {
            const std::string t = clipboardText();
            if (t != before && t.find("/j/") != std::string::npos && t.size() < 400) {
                link = t;
                break;
            }
            if (std::chrono::steady_clock::now() > giveUp) return std::fprintf(stderr, "no invite link\n"), 1;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    if (!linkFile.empty()) {
        std::printf("waiting for an invite link in %s\n", linkFile.c_str()), std::fflush(stdout);
        auto readFile = [&] {
            std::ifstream f(linkFile, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        };
        const std::string before = readFile();  // (a link from an earlier recording is not this one)
        for (;;) {
            const std::string t = readFile();
            if (t != before && t.find("/j/") != std::string::npos && t.size() < 400) {
                link = t;
                break;
            }
            if (std::chrono::steady_clock::now() > giveUp) return std::fprintf(stderr, "no invite link\n"), 1;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    cb::InviteLink l;
    if (!cb::parseInviteLink(link, l, err)) return std::fprintf(stderr, "link: %s\n", err.c_str()), 2;
    Peer p;
    p.data = &data;
    p.s = cb::Session::join(l, name, "demo", p, p.events());
    p.s->setClock(seconds);
    p.connect(cb::relayUrl(l.server, l.room));
    while (!p.ed && p.ended.empty()) p.run(0.05);
    if (!p.ed) return std::fprintf(stderr, "not joined: %s\n", p.ended.c_str()), 1;
    p.run(0.5);

    Editor& ed = *p.ed;
    double cx = -1, cy = -1;
    cb::Presence pr;  // (what this person shows of themselves)
    auto glide = [&](double x, double y, double ms, const std::function<void(double, double)>& at = {}) {
        if (cx < 0) cx = x, cy = y;
        const double x0 = cx, y0 = cy, t0 = seconds(), dur = std::max(ms, 1.0) / 1000;
        for (;;) {
            const double f = std::min(1.0, (seconds() - t0) / dur);
            const double e = f * f * (3 - 2 * f);  // (ease in and out)
            cx = x0 + (x - x0) * e, cy = y0 + (y - y0) * e;
            p.s->cursor(int(cx), int(cy), true);
            if (at) at(cx, cy);
            p.run(0.016);
            if (f >= 1 || !p.ended.empty()) break;
        }
    };
    for (const std::string& line : script) {
        if (!p.ended.empty()) break;
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        std::string rest;
        std::getline(in >> std::ws, rest);
        std::istringstream args(rest);
        std::printf("%s\n", line.c_str()), std::fflush(stdout);
        if (cmd == "wait") {
            double ms = 0;
            args >> ms;
            p.run(ms / 1000);
        } else if (cmd == "move") {
            double x = 0, y = 0, ms = 600;
            args >> x >> y >> ms;
            glide(x, y, ms);
        } else if (cmd == "paint") {
            std::vector<double> v;
            for (double d; args >> d;) v.push_back(d);
            if (v.size() < 5) continue;
            const uint16_t terrain = uint16_t(v[0]);
            const float size = float(v[1]);
            const double ms = v.back();
            std::vector<std::pair<double, double>> pts;
            for (size_t i = 2; i + 2 < v.size(); i += 2) pts.push_back({v[i], v[i + 1]});  // (the last number is the time)
            if (pts.empty()) continue;
            glide(pts[0].first, pts[0].second, 350);
            double total = 0;
            for (size_t i = 1; i < pts.size(); ++i) total += std::hypot(pts[i].first - pts[i - 1].first, pts[i].second - pts[i - 1].second);
            ed.beginTerrainStroke();
            ed.paintBrush(int(cx), int(cy), terrain, Brush{Brush::Diamond, size});
            int lastX = int(cx), lastY = int(cy);
            for (size_t i = 1; i < pts.size(); ++i) {
                const double seg = std::hypot(pts[i].first - pts[i - 1].first, pts[i].second - pts[i - 1].second);
                glide(pts[i].first, pts[i].second, total > 0 ? ms * seg / total : ms, [&](double x, double y) {
                    if (std::hypot(x - lastX, y - lastY) >= 16) {
                        ed.paintBrush(int(x), int(y), terrain, Brush{Brush::Diamond, size});
                        lastX = int(x), lastY = int(y);
                    }
                });
            }
            ed.endTerrainStroke();
        } else if (cmd == "unit") {
            int type = 0, player = 1, x = 0, y = 0, ms = 450;
            args >> type >> player >> x >> y;
            if (!(args >> ms)) ms = 450;
            glide(x, y, ms);
            ed.placeUnit(uint16_t(type), uint8_t(std::max(1, player) - 1), x, y);
            p.run(0.1);
        } else if (cmd == "say") {
            p.s->say(rest);
        } else if (cmd == "chat") {
            p.s->chat(rest);
        } else if (cmd == "ping") {
            int x = 0, y = 0;
            args >> x >> y;
            glide(x, y, 400);
            p.s->ping(x, y);
        } else if (cmd == "view") {
            args >> pr.viewX >> pr.viewY >> pr.viewW >> pr.viewH;
            if (double zoom = 0; args >> zoom) pr.zoom = uint16_t(std::clamp(zoom, 1.0, 1600.0) * 2.56);
            p.s->presence(pr);
        } else if (cmd == "brush") {
            std::string kind, erase;
            int w = 1, h = 1;
            args >> kind >> w >> h >> erase;
            pr.tool = cb::Tool::Terrain, pr.held = cb::Held::None;
            pr.brush = kind == "iso" ? cb::BrushKind::Isometric : kind == "tiles" ? cb::BrushKind::Tiles : kind == "circle" ? cb::BrushKind::Circle : cb::BrushKind::None;
            pr.brushW = uint16_t(std::clamp(w, 1, int(cb::kMaxBrush))), pr.brushH = uint16_t(std::clamp(h, 1, int(cb::kMaxBrush))), pr.brushErases = erase == "erase";
            p.s->presence(pr);
        } else if (cmd == "hold") {
            std::string kind;
            int type = 0, player = 1;
            args >> kind >> type >> player;
            pr.brush = cb::BrushKind::None;
            pr.held = kind == "unit" ? cb::Held::Unit : kind == "doodad" ? cb::Held::Doodad : kind == "sprite" ? cb::Held::Sprite : cb::Held::None;
            pr.tool = kind == "doodad" ? cb::Tool::Doodads : kind == "sprite" ? cb::Tool::Sprites : cb::Tool::Units;
            pr.heldType = uint16_t(type), pr.heldOwner = uint8_t(std::clamp(player, 1, 12) - 1);
            p.s->presence(pr);
        } else if (cmd == "look") {
            std::string shows;
            int w = 32, h = 32, terrain = 0, ranges = 0, fog = 0;
            args >> shows >> w >> h >> terrain >> ranges >> fog;
            pr.look = {};
            pr.look.shows = uint32_t(std::strtoul(shows.c_str(), nullptr, 0));
            pr.look.gridW = uint16_t(w), pr.look.gridH = uint16_t(h), pr.look.terrainView = uint8_t(terrain), pr.look.ranges = uint8_t(ranges), pr.look.fogPlayer = uint8_t(fog);
            pr.look.pathingUnit = 0xFFFF;
            p.s->presence(pr);
        } else if (cmd == "off") {
            p.s->cursor(0, 0, false), cx = cy = -1;
        } else if (cmd == "end") {
            p.s->stop();
            p.run(0.5);
            return 0;
        } else {
            std::fprintf(stderr, "unknown command: %s\n", line.c_str());
        }
    }
    while (p.ended.empty()) p.run(0.1);
    std::printf("ended: %s\n", p.ended.c_str());
    return 0;
}
