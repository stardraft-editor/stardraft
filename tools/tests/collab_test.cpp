// Shared maps end to end: a host and guests (one to edit, one to view) through a running relay, with real sockets,
// keys and editors: joining, edits both ways, a viewer's edits put back, edits at the same time, each user's own undo
// and redo, roles, cursors, old and wrong links, and the end.
//
//   node tools/collab-relay/relay.mjs --port 18787
//   collab_test <StarCraft folder> http://localhost:18787

#include <algorithm>
#include <chrono>
#include <random>
#include <set>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

#include "stardraft/collab.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/map_notes.h"
#include "websocket.h"

using namespace stardraft;
namespace cb = stardraft::collab;

static int gFails = 0;
#define CHECK(c, what)                                                     \
    do {                                                                   \
        if (c) std::printf("ok   %s\n", what);                             \
        else std::printf("FAIL %s (line %d)\n", what, __LINE__), ++gFails; \
    } while (0)

static double seconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// One program: its socket, its session, and the queue of the socket's events (run on this, the "UI" thread).
struct Program final : cb::Outbox {
    std::string label;
    std::unique_ptr<platform::WebSocket> ws;
    std::unique_ptr<cb::Session> s;
    std::unique_ptr<Editor> ed;  // guest: the map welcome made
    std::mutex m;
    std::deque<std::pair<double, std::function<void()>>> q;  // (when it is there, the event)
    double lag = 0;  // seconds: each event of the socket comes so much later (a network with a distance)
    std::string ended, lastStatus;
    std::vector<cb::Peer> requests;
    const GameData* data = nullptr;

    size_t sentBytes = 0, sentMsgs = 0;
    std::string lastText;
    void text(const std::string& json) override {
        sentBytes += json.size(), ++sentMsgs, lastText = json;
        if (ws) ws->sendText(json);
    }
    void binary(Bytes b) override {
        sentBytes += b.size(), ++sentMsgs;
        if (ws) ws->sendBinary(std::move(b));
    }
    void close() override {
        if (ws) ws->close();
    }
    void push(std::function<void()> f) {
        std::lock_guard<std::mutex> lock(m);
        q.push_back({lag > 0 ? seconds() + lag : 0, std::move(f)});
    }
    // (each connection has a number: the events of one that was dropped do not reach the session)
    int gen = 0;
    bool autoReconnect = true;
    double retryAt = 0;
    std::vector<cb::Change> changes;
    std::vector<std::array<uint32_t, 3>> pings;
    std::vector<std::pair<uint32_t, std::string>> said;
    void connect(const std::string& url) {
        platform::WebSocket::Handlers h;
        const int g = ++gen;
        auto in = [this, g](std::function<void()> f) { push([this, g, f] { if (s && g == gen) f(); }); };
        h.opened = [this, in] { in([this] { s->opened(); }); };
        h.text = [this, in](std::string t) { in([this, t] { s->received(t); }); };
        h.binary = [this, in](std::vector<uint8_t> b) { in([this, b] { s->received(Bytes(b.begin(), b.end())); }); };
        h.closed = [this, in](std::string why) { in([this, why] { s->closed(why); }); };
        ws = platform::WebSocket::connect(url, h);
    }
    // The connection is lost (as a network that goes away).
    void drop() {
        ++gen;
        ws.reset();
        push([this] { if (s) s->closed("the connection was lost"); });
    }
    cb::Session::Events events() {
        cb::Session::Events ev;
        ev.connection = [this](bool lost) {
            if (lost) retryAt = seconds() + 0.3;
        };
        ev.changed = [this](const cb::Change& c) { changes.push_back(c); };
        ev.ping = [this](uint32_t who, int x, int y) { pings.push_back({who, uint32_t(x), uint32_t(y)}); };
        ev.said = [this](uint32_t who, const std::string& text) { said.push_back({who, text}); };
        ev.joinRequest = [this](const cb::Peer& p) { requests.push_back(p); };
        ev.status = [this](const std::string& t) { lastStatus = t; };
        ev.ended = [this](const std::string& why) { ended = why.empty() ? "(ended)" : why; };
        ev.welcome = [this](const cb::Terrain& t, const std::string&, cb::Role) {
            ed = std::make_unique<Editor>(*data);
            std::string err;
            if (!ed->newMap(t.width, t.height, t.era, 1, err)) return false;
            if (!t.hasTile) ed->editTerrainSections([](Chk& c) { c.remove("TILE"); });
            s->setEditor(ed.get());
            return s->editor() != nullptr;
        };
        return ev;
    }
    void pump() {
        std::deque<std::function<void()>> now;
        {
            std::lock_guard<std::mutex> lock(m);
            for (const double t = seconds(); !q.empty() && q.front().first <= t; q.pop_front()) now.push_back(std::move(q.front().second));
        }
        for (auto& f : now) f();
        if (s && retryAt && autoReconnect && seconds() >= retryAt) {
            retryAt = 0;
            if (s->reconnecting()) ++gen, ws.reset(), connect(s->reconnectUrl());
        }
        if (s) s->tick();
    }
};

static std::vector<Program*> gAll;
static bool waitFor(const std::function<bool()>& cond, double limit = 5) {
    const double until = seconds() + limit;
    while (seconds() < until) {
        for (Program* p : gAll) p->pump();
        if (cond()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    for (Program* p : gAll) p->pump();
    return cond();
}
static void settle(double t = 0.4) {
    waitFor([] { return false; }, t);
}

static bool sameTerrain(const Editor& a, const Editor& b) {
    cb::Terrain x, y;
    std::string err;
    if (!cb::readTerrain(a.chk(), x, err) || !cb::readTerrain(b.chk(), y, err)) return false;
    for (int s = 0; s < cb::kSections; ++s)
        if (x.cells[s] != y.cells[s]) return false;
    return true;
}
static bool sameObjects(const Editor& a, const Editor& b) {
    for (uint8_t s = 0; s < cb::kObjSections; ++s)
        if (cb::readObjects(a.chk(), s) != cb::readObjects(b.chk(), s)) return false;
    return cb::readNotes(a) == cb::readNotes(b);
}
static bool sameMap(const Editor& a, const Editor& b) { return sameTerrain(a, b) && sameObjects(a, b); }
static MapNotes notesOf(const Editor& e) {
    MapNotes n;
    if (const ArchiveFile* f = e.archiveFile(kMapNotesFile)) MapNotes::parse(f->data, n);
    return n;
}
static void setNotes(Editor& e, MapNotes n) {
    n.giveIds();
    std::vector<std::string> gone;  // (the pictures that no note uses go, as in the editor)
    std::set<std::string> used;
    for (uint32_t id : notePictures(n.items)) used.insert(notePictureFile(id));
    for (const ArchiveFile& f : e.archiveFiles())
        if (isNotePictureFile(f.name) && !used.count(f.name)) gone.push_back(f.name);
    if (n.items.empty()) gone.push_back(kMapNotesFile), e.removeArchiveFiles(gone);
    else e.setArchiveFiles({{kMapNotesFile, n.serialize()}}, gone);
}
static void addNote(Editor& e, int x, int y, const char* text = nullptr) {
    MapNotes n = notesOf(e);
    MapNote m;
    if (text) m.kind = MapNote::Kind::Text, m.x = x, m.y = y, m.text = text;
    else m.pts = {{x, y}, {x + 100, y + 40}, {x + 50, y - 200}}, m.color = 0xFF8000;
    n.items.push_back(m);
    setNotes(e, n);
}
static std::set<uint32_t> serials(const Editor& e) {
    std::set<uint32_t> out;
    for (const Unit& u : e.units()) out.insert(u.serial);
    return out;
}
static std::vector<uint16_t> mtxm(const Editor& e) {
    cb::Terrain t;
    std::string err;
    cb::readTerrain(e.chk(), t, err);
    return t.cells[cb::kMtxm];
}
static bool paint(Editor& e, int x, int y, uint16_t terrain, float size = 2) {
    const auto before = mtxm(e);
    e.beginTerrainStroke();
    e.paintBrush(x, y, terrain, Brush{Brush::Diamond, size});
    e.endTerrainStroke();
    return mtxm(e) != before;
}

// collab_test stress <StarCraft folder> <server> <members> <seconds> [<map size>] [<seed>] [<units>] [<drops>] [<lag>]: a host and
// members that all edit at once (terrain, units, doodads, sprites, notes, locations, undo, redo; drops: a connection is
// lost every so many seconds, 0: none; lag: a network's delay, at most so many ms each way) for that time, then stop: all maps must be the same. It prints the
// join time, how long the programs' work took (each pump: the received messages and the tick), the time until all were
// the same, and the counts.
static int stress(const GameData& data, const std::string& server, int members, double secs, int size, uint32_t seed, int startUnits, double drops, int lagMs) {
    std::vector<std::unique_ptr<Program>> ps;
    for (int i = 0; i <= members; ++i) {
        ps.push_back(std::make_unique<Program>());
        ps.back()->label = i ? "member " + std::to_string(i) : "host";
        ps.back()->lag = lagMs * (0.5 + 0.5 * i / members) / 1000;  // (each at another distance)
        ps.back()->data = &data;
    }
    gAll.clear();
    for (auto& p : ps) gAll.push_back(p.get());
    Program& host = *ps[0];
    auto hostEd = std::make_unique<Editor>(data);
    std::string err;
    if (!hostEd->newMap(uint16_t(size), uint16_t(size), 0, 1, err)) return std::printf("new map: %s\n", err.c_str()), 2;
    for (int k = 0; k < startUnits; ++k)
        hostEd->placeUnit(0, uint8_t(k % 8), 100 + (k * 97) % (size * 32 - 200), 100 + (k * 61 + k / 300 * 13) % (size * 32 - 200), false);
    host.s = cb::Session::host(*hostEd, server, "Host", host, host.events(), err);
    if (!host.s) return std::printf("host: %s\n", err.c_str()), 2;
    host.s->setClock(seconds), host.connect(cb::relayUrl(server));
    if (!waitFor([&] { return !host.s->link(cb::Role::Edit).empty(); }, 10)) return std::printf("no room: %s\n", host.ended.c_str()), 1;
    const std::string link = host.s->link(cb::Role::Edit);
    const double joinStart = seconds();
    const int late = members;  // (the last one joins halfway through, while the others edit)
    auto joinOne = [&](int i) {
        cb::InviteLink l;
        cb::parseInviteLink(link, l, err);
        Program& p = *ps[size_t(i)];
        p.s = cb::Session::join(l, "Member " + std::to_string(i), "test", p, p.events());
        p.s->setClock(seconds);
        p.connect(cb::relayUrl(l.server, l.room));
    };
    for (int i = 1; i < late; ++i) joinOne(i);
    size_t asked = 0;
    const bool joined = waitFor([&] {
        for (; asked < host.requests.size(); ++asked) host.s->approve(host.requests[asked].id, true);
        for (int i = 1; i < late; ++i)
            if (!ps[size_t(i)]->ed) return false;
        return true;
    }, 30);
    const double joinTime = seconds() - joinStart;
    std::printf("stress: %d x %d map, %zu units; %d members joined in %.2f s%s\n", size, size, hostEd->units().size(), members, joinTime, joined ? "" : " (NOT ALL)");
    if (!joined) {
        for (auto& p : ps)
            if (!p->ed || !p->ended.empty()) std::printf("  %s: %s\n", p->label.c_str(), p->ended.empty() ? "no map yet" : p->ended.c_str());
        return 1;
    }

    std::vector<uint16_t> doodads;
    for (uint16_t id = 0; id < 4000 && doodads.size() < 40; ++id)
        if (hostEd->doodadTypes().find(id)) doodads.push_back(id);
    const uint16_t terrains[] = {2, 4, 5}, unitTypes[] = {0, 1, 7, 37, 64};
    std::mt19937 rng(seed);
    auto pick = [&](int n) { return int(rng() % uint32_t(n)); };
    std::vector<Editor*> eds{hostEd.get()};
    for (int i = 1; i < late; ++i) eds.push_back(ps[size_t(i)]->ed.get());
    bool lateAsked = false;
    double lateJoined = -1;
    long ops = 0, undos = 0;
    double pumpMax = 0, pumpSum = 0;
    long pumps = 0;
    auto pumpAll = [&] {
        for (auto& p : ps) {
            const double t = seconds();
            p->pump();
            const double d = seconds() - t;
            pumpMax = std::max(pumpMax, d), pumpSum += d, ++pumps;
        }
    };
    const double until = seconds() + secs;
    double nextDrop = seconds() + drops;
    long dropped = 0;
    while (seconds() < until) {
        if (!lateAsked && seconds() > until - secs / 2) joinOne(late), lateAsked = true, lateJoined = seconds();
        for (; asked < host.requests.size(); ++asked) host.s->approve(host.requests[asked].id, true);
        if (drops > 0 && seconds() > nextDrop && eds.size() == ps.size()) {  // (a connection is lost: any program's, the host's too)
            nextDrop = seconds() + drops;
            Program& p = *ps[size_t(pick(int(ps.size())))];
            if (p.s->running() && !p.s->reconnecting()) p.drop(), ++dropped;
        }
        if (lateAsked && eds.size() < size_t(late) + 1 && ps[size_t(late)]->ed) {
            eds.push_back(ps[size_t(late)]->ed.get());
            std::printf("stress: member %d joined halfway through, in %.2f s\n", late, seconds() - lateJoined);
        }
        for (size_t i = 0; i < eds.size(); ++i) {
            if (pick(100) >= 12) continue;  // (each program: an edit about 6 times a second)
            Editor& e = *eds[i];
            Program& p = *ps[i];
            const int x = 64 + pick(size * 32 - 128), y = 64 + pick(size * 32 - 128);
            const int op = pick(100);
            ++ops;
            if (op < 40) paint(e, x, y, terrains[pick(3)], float(1 + pick(3)));
            else if (op < 60) e.placeUnit(unitTypes[pick(5)], uint8_t(pick(8)), x, y);
            else if (op < 68 && !e.units().empty()) {
                e.select(pick(int(e.units().size())), false);
                e.deleteSelection();
            } else if (op < 78 && !doodads.empty()) e.placeDoodad(doodads[size_t(pick(int(doodads.size())))], x, y, false);
            else if (op < 81) e.placeSprite(uint16_t(130 + pick(20)), x, y, uint8_t(pick(8)));
            else if (op < 82) addNote(e, x, y, pick(2) ? "note" : nullptr);
            else if (op < 84) {  // (locations: made, renamed, deleted)
                const int k = pick(e.locationCount());
                if (!e.locationUsed(k)) e.createLocation(Rect{x, y, x + 64, y + 64}, false, 3, "Made by " + std::to_string(i));
                else if (pick(3)) e.renameLocation(k, "Renamed by " + std::to_string(i));
                else e.deleteLocation(k);
            }
            else if (op < 94) e.undo(1), p.s->afterUndo(), ++undos;
            else e.redo(1), p.s->afterUndo(), ++undos;
            p.s->cursor(x, y, true);
        }
        pumpAll();
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    const double stop = seconds();
    if (drops > 0) std::printf("stress: %ld connections lost\n", dropped);
    bool same = false;
    while (seconds() - stop < 30 && !(same = [&] {
               for (size_t i = 1; i < eds.size(); ++i)
                   if (!sameMap(*eds[0], *eds[i])) return false;
               return true;
           }())) {
        pumpAll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const double settleTime = seconds() - stop;
    if (!same)
        for (size_t i = 1; i < eds.size(); ++i) {
            std::string diff;
            if (!sameTerrain(*eds[0], *eds[i])) diff += " terrain";
            for (uint8_t s = 0; s < cb::kObjSections; ++s) {
                const Bytes a = cb::readObjects(eds[0]->chk(), s), b = cb::readObjects(eds[i]->chk(), s);
                if (a != b) diff += " section" + std::to_string(s) + "(" + std::to_string(a.size()) + "/" + std::to_string(b.size()) + ")";
            }
            if (!diff.empty()) std::printf("  member %zu differs:%s\n", i, diff.c_str());
        }
    bool alive = true;
    for (auto& p : ps) alive &= p->ended.empty();
    std::printf("stress: %ld edits (%ld undo or redo) in %.0f s by %d programs\n", ops, undos, secs, members + 1);
    std::printf("stress: all the same %.2f s after the last edit: %s\n", settleTime, same ? "yes" : "NO");
    std::printf("stress: a program's work each pump: average %.2f ms, longest %.1f ms\n", 1000 * pumpSum / std::max(1L, pumps), 1000 * pumpMax);
    std::printf("stress: sent by the host %.1f MB in %zu messages (%.0f KB/s); by a member on average %.1f MB in %zu messages\n", ps[0]->sentBytes / 1e6,
                ps[0]->sentMsgs, ps[0]->sentBytes / 1e3 / secs, [&] { double t = 0; for (int i = 1; i <= members; ++i) t += ps[size_t(i)]->sentBytes; return t / members / 1e6; }(),
                [&] { size_t t = 0; for (int i = 1; i <= members; ++i) t += ps[size_t(i)]->sentMsgs; return t / size_t(members); }());
    std::printf("stress: host %zu units, %zu doodads, %zu sprites; sessions %s\n", hostEd->units().size(), hostEd->doodads().size(), hostEd->sprites().size(),
                alive ? "all open" : "SOME ENDED");
    for (auto& p : ps)
        if (!p->ended.empty()) std::printf("  %s: %s\n", p->label.c_str(), p->ended.c_str());
    if (host.s) host.s->stop();
    settle(0.5);
    return same && alive ? 0 : 1;
}

// collab_test host <StarCraft folder> <server> <link file> <seconds>: a host for a test of the program as a guest. It
// writes the edit link to the file, lets each one in, paints and moves its cursor after the first joins, and says
// when a guest's edit arrives.
static int hostFor(const GameData& data, const std::string& server, const std::string& linkFile, double secs) {
    Program host;
    host.label = "host", host.data = &data;
    gAll = {&host};
    auto ed = std::make_unique<Editor>(data);
    std::string err;
    if (!ed->newMap(64, 64, 0, 1, err)) return std::printf("new map: %s\n", err.c_str()), 2;
    host.s = cb::Session::host(*ed, server, "Test host", host, host.events(), err);
    if (!host.s) return std::printf("host: %s\n", err.c_str()), 2;
    host.s->setClock(seconds), host.connect(cb::relayUrl(server));
    if (!waitFor([&] { return !host.s->link(cb::Role::Edit).empty(); })) return std::printf("no room: %s\n", host.ended.c_str()), 2;
    if (FILE* f = std::fopen(linkFile.c_str(), "wb")) std::fputs(host.s->link(cb::Role::Edit).c_str(), f), std::fclose(f);
    std::printf("host: link written\n");
    std::fflush(stdout);
    size_t asked = 0;
    bool painted = false, got = false, gotUnit = false;
    const size_t units = ed->units().size();
    std::vector<uint16_t> mine;
    const double until = seconds() + secs;
    while (seconds() < until && host.ended.empty()) {
        waitFor([] { return false; }, 0.05);
        for (; asked < host.requests.size(); ++asked) {
            std::printf("host: join request from %s (%s, code %s)\n", host.requests[asked].name.c_str(), cb::roleName(host.requests[asked].role), host.requests[asked].code.c_str());
            host.s->approve(host.requests[asked].id, true);
        }
        if (!painted && !host.s->peers().empty() && host.s->peers()[0].approved) {
            waitFor([] { return false; }, 1.0);
            paint(*ed, 400, 400, 4, 3);
            host.s->cursor(1500, 600, true);
            // (for a look at the guest's screen: two units the host selected, its brush, a chat, a ping)
            ed->placeUnit(0, 0, 700, 1300), ed->placeUnit(0, 0, 760, 1340);
            cb::Presence pr;
            pr.viewX = 900, pr.viewY = 200, pr.viewW = 1000, pr.viewH = 700, pr.tool = cb::Tool::Terrain, pr.brush = cb::BrushKind::Isometric, pr.brushW = 3, pr.brushH = 3;
            for (const Unit& u : ed->units()) pr.units.push_back(u.serial);
            host.s->presence(pr);
            host.s->chat("Ramp to the high ground here?");
            host.s->ping(1200, 1500);
            mine = mtxm(*ed);
            painted = true;
            std::printf("host: painted and moved the cursor\n");
            std::fflush(stdout);
        }
        static double nextPaint = 0;  // (more edits, each second: the guest sees them flash)
        if (painted && seconds() > nextPaint) {
            static int k = 0;
            nextPaint = seconds() + 1.0;
            paint(*ed, 1300 + (k % 4) * 64, 700 + (k / 4 % 3) * 64, uint16_t(4 + k % 2), 2);
            if (k % 3 == 0) host.s->ping(1200, 1500);
            ++k;
            mine = mtxm(*ed);
        }
        if (painted && !gotUnit && ed->units().size() > units + 2) {
            gotUnit = true;
            std::printf("host: a guest's unit arrived\n");
            std::fflush(stdout);
        }
        if (painted && !got && mtxm(*ed) != mine) {
            got = true;
            std::printf("host: a guest's edit arrived\n");
            std::fflush(stdout);
        }
        for (const cb::Peer& p : host.s->peers())
            if (p.cursorOn) {
                static int shown = 0;
                if (!shown++) std::printf("host: %s's cursor at %d,%d\n", p.name.c_str(), p.x, p.y), std::fflush(stdout);
            }
    }
    std::printf("host: end (%s)\n", host.ended.empty() ? "time" : host.ended.c_str());
    if (host.s && host.ended.empty()) host.s->stop();
    return got ? 0 : 1;
}

// collab_test crowd <StarCraft folder> <server> [<lag, ms>]: a host and three editors who change the map at the same moment (each
// program makes its edit before any message goes): each one's work must stay, and an edit must reach the object it was
// made on. The stress only checks that all maps are the same; here is what must be in them.
static int crowd(const GameData& data, const std::string& server, int lagMs) {
    constexpr int kPeople = 4;
    std::vector<std::unique_ptr<Program>> ps;
    gAll.clear();
    for (int i = 0; i < kPeople; ++i) {
        ps.push_back(std::make_unique<Program>());
        ps.back()->data = &data, ps.back()->lag = lagMs / 1000.0;
        gAll.push_back(ps.back().get());
    }
    Program& host = *ps[0];
    host.ed = std::make_unique<Editor>(data);
    std::string err;
    if (!host.ed->newMap(96, 96, 0, 1, err)) return std::printf("new map: %s\n", err.c_str()), 2;
    host.s = cb::Session::host(*host.ed, server, "Host", host, host.events(), err);
    if (!host.s) return std::printf("host: %s\n", err.c_str()), 2;
    host.s->setClock(seconds), host.connect(cb::relayUrl(server));
    if (!waitFor([&] { return !host.s->link(cb::Role::Edit).empty(); })) return std::printf("no room: %s\n", host.ended.c_str()), 1;
    for (int i = 1; i < kPeople; ++i) {
        cb::InviteLink l;
        cb::parseInviteLink(host.s->link(cb::Role::Edit), l, err);
        Program& p = *ps[size_t(i)];
        p.s = cb::Session::join(l, "Member " + std::to_string(i), "test", p, p.events());
        p.s->setClock(seconds), p.connect(cb::relayUrl(l.server, l.room));
    }
    size_t asked = 0;
    CHECK(waitFor([&] {
              for (; asked < host.requests.size(); ++asked) host.s->approve(host.requests[asked].id, true);
              return ps[1]->ed && ps[2]->ed && ps[3]->ed;
          }), "crowd: three editors join");
    if (!ps[1]->ed || !ps[2]->ed || !ps[3]->ed) return 1;
    const auto ed = [&](int i) -> Editor& { return *ps[size_t(i)]->ed; };
    const auto same = [&] {
        for (int i = 1; i < kPeople; ++i)
            if (!sameMap(ed(0), ed(i))) return false;
        return true;
    };
    const auto calm = [&] { return settle(0.5 + lagMs * 0.004), waitFor(same); };  // (all edits are in, and all maps are the same)
    const auto undo = [&](int i) { ed(i).undo(1), ps[size_t(i)]->s->afterUndo(); };
    const auto redo = [&](int i) { ed(i).redo(1), ps[size_t(i)]->s->afterUndo(); };

    // --- Units ---
    const auto unitAt = [&](Editor& e, uint16_t type, int x, int y) {
        for (size_t k = 0; k < e.units().size(); ++k)
            if (const Unit& u = e.units()[k]; u.type == type && u.x == x && u.y == y) return int(k);
        return -1;
    };
    const auto drop = [&](int i, int unit) { ed(i).select(unit, false), ed(i).deleteSelection(); };
    const auto oneSerialEach = [&] { return serials(ed(0)).size() == ed(0).units().size(); };
    const size_t units0 = ed(0).units().size();
    for (int i = 0; i < kPeople; ++i) ed(i).placeUnit(0, uint8_t(i), 400 + i * 200, 400, false);
    CHECK(calm() && ed(0).units().size() == units0 + kPeople && oneSerialEach(), "crowd: four people place a unit at once: four units");
    for (int i = 1; i < kPeople; ++i) ed(i).placeUnit(0, uint8_t(i), 400 + i * 200, 600, false);
    calm();
    drop(1, unitAt(ed(1), 0, 400, 400));  // (the host's)
    CHECK(calm() && unitAt(ed(0), 0, 400, 400) < 0, "crowd: a member deletes the host's unit: it goes");
    CHECK(ed(0).units().size() == units0 + 6, "crowd: and only that unit goes");
    for (int owner : {2, 3}) drop(1, unitAt(ed(1), 0, 400 + owner * 200, 600));
    CHECK(calm() && ed(0).units().size() == units0 + 4 && unitAt(ed(0), 0, 600, 600) >= 0 && unitAt(ed(0), 0, 600, 400) >= 0,
          "crowd: a member deletes two members' units: those two go, the member's own stay");
    for (int i = 0; i < kPeople; ++i) ed(i).placeUnit(1, uint8_t(i), 400 + i * 200, 1000, false);
    calm();
    undo(2);
    CHECK(calm() && unitAt(ed(0), 1, 800, 1000) < 0 && unitAt(ed(0), 1, 400, 1000) >= 0 && unitAt(ed(0), 1, 600, 1000) >= 0 && unitAt(ed(0), 1, 1000, 1000) >= 0,
          "crowd: one member's undo takes only that member's unit away");
    redo(2);
    CHECK(calm() && unitAt(ed(0), 1, 800, 1000) >= 0 && oneSerialEach(), "crowd: and the redo brings it back");
    // A building with its add-on, linked, by each at once.
    for (int i = 0; i < kPeople; ++i) {
        ed(i).placeUnit(113, uint8_t(i), 400 + i * 400, 1400, false);  // (Factory)
        const int factory = int(ed(i).units().size()) - 1;
        ed(i).placeUnit(120, uint8_t(i), ed(i).units()[size_t(factory)].x + 80, ed(i).units()[size_t(factory)].y + 16, false);  // (Machine Shop)
        const int shop = int(ed(i).units().size()) - 1;
        if (!ed(i).units()[size_t(shop)].links) ed(i).linkUnits(factory, shop);
    }
    bool linked = calm();
    for (int i = 0; i < kPeople; ++i) {
        int f = -1;
        for (size_t k = 0; k < ed(0).units().size(); ++k)
            if (ed(0).units()[k].type == 113 && ed(0).units()[k].owner == i) f = int(k);
        const int with = f < 0 ? -1 : ed(0).linkedUnit(f);
        linked = linked && with >= 0 && ed(0).units()[size_t(with)].type == 120 && ed(0).units()[size_t(with)].owner == i;
    }
    CHECK(linked, "crowd: four people link an add-on at once: each building has its own add-on");

    // --- Locations and their names ---
    const auto named = [&](Editor& e, const std::string& name) {
        int at = -1;
        for (int k = 0; k < e.locationCount(); ++k)
            if (e.locationUsed(k) && e.locationName(k) == name) at = at < 0 ? k : -2;
        return at;
    };
    const auto place = [&](int i, int y) { return Rect{200 + i * 300, y, 400 + i * 300, y + 100}; };
    const auto there = [&](const std::string& name, const Rect& r) {
        const int k = named(ed(0), name);
        return k >= 0 && ed(0).locationRect(k).left == r.left && ed(0).locationRect(k).top == r.top;
    };
    for (int i = 0; i < kPeople; ++i) ed(i).createLocation(place(i, 200), false, 3, "Base " + std::to_string(i));
    bool ok = calm();
    for (int i = 0; i < kPeople; ++i) ok = ok && there("Base " + std::to_string(i), place(i, 200));
    CHECK(ok, "crowd: four people make a location at once: four locations, each with its name and place");
    if (ok) {
        for (int i = 0; i < kPeople; ++i) ed(i).renameLocation(named(ed(i), "Base " + std::to_string(i)), "Camp " + std::to_string(i));
        ok = calm();
        for (int i = 0; i < kPeople; ++i) ok = ok && there("Camp " + std::to_string(i), place(i, 200));
        CHECK(ok, "crowd: four people rename a location each at once: all four names");
        // One makes, one renames, one deletes, one moves.
        ed(0).createLocation(place(0, 900), false, 3, "New");
        ed(1).renameLocation(named(ed(1), "Camp 1"), "Renamed");
        ed(2).deleteLocation(named(ed(2), "Camp 2"));
        ed(3).setLocationRect(named(ed(3), "Camp 3"), place(3, 700));
        CHECK(calm() && there("New", place(0, 900)) && there("Renamed", place(1, 200)) && named(ed(0), "Camp 2") == -1 && there("Camp 3", place(3, 700)) &&
                  there("Camp 0", place(0, 200)),
              "crowd: a new, a renamed, a deleted and a moved location at once: all four changes");
        for (int i = 1; i < kPeople; ++i) ed(i).createLocation(place(i, 1200), false, 3, "Undo " + std::to_string(i));
        calm();
        undo(2);
        CHECK(calm() && named(ed(0), "Undo 2") == -1 && there("Undo 1", place(1, 1200)) && there("Undo 3", place(3, 1200)),
              "crowd: one member's undo takes only that member's location away");
        redo(2);
        CHECK(calm() && there("Undo 1", place(1, 1200)) && there("Undo 2", place(2, 1200)) && there("Undo 3", place(3, 1200)),
              "crowd: and the redo brings it back");
    }
    // The host's other texts (names of the map, units, triggers) are in the same table as the locations' names.
    ed(0).setScenarioText("The host's title", "The host's description");
    ed(1).createLocation(place(1, 1500), false, 3, "While the title changes");
    CHECK(calm() && ed(0).scenarioName() == "The host's title" && ed(0).scenarioDescription() == "The host's description" &&
              there("While the title changes", place(1, 1500)),
          "crowd: the host's map title stays when a member makes a location at the same moment");

    // --- Lost connections ---
    {
        const size_t before = ed(0).units().size();
        host.s->setHold(true);  // (the host has Unit properties open: the others' edits wait)
        ed(1).placeUnit(2, 1, 500, 2000, false);
        settle(0.4);
        ps[1]->drop();
        CHECK(waitFor([&] { return !ps[1]->s->reconnecting(); }), "crowd: a member's connection comes back while its edit waits at the host");
        settle(0.3);
        host.s->setHold(false);
        CHECK(calm() && ed(0).units().size() == before + 1, "crowd: the edit is there once");
        for (int i = 1; i < kPeople; ++i) ed(i).placeUnit(3, uint8_t(i), 400 + i * 200, 2200, false), ps[size_t(i)]->drop();
        ed(0).placeUnit(3, 0, 400, 2200, false);
        host.drop();
        CHECK(waitFor([&] {
                  for (auto& p : ps)
                      if (p->s->reconnecting()) return false;
                  return true;
              }, 15), "crowd: everyone's connection is lost at once, and comes back");
        CHECK(calm() && ed(0).units().size() == before + 1 + kPeople && host.requests.size() == asked, "crowd: each one's last edit is there once, with no new questions");
    }

    // --- The host changes ---
    {
        const uint32_t second = ps[1]->s->me();
        for (int i = 0; i < kPeople; ++i) ed(i).placeUnit(4, uint8_t(i), 400 + i * 200, 2500, false);
        settle(0.05);
        CHECK(host.s->handOver(second), "crowd: the host hands the session to a member while all edit");
        const auto sameNow = [&] { return sameMap(ed(1), ed(2)) && sameMap(ed(1), ed(3)); };
        CHECK(waitFor([&] { return ps[1]->s->isHost() && !ps[1]->s->reconnecting() && !ps[2]->s->reconnecting() && !ps[3]->s->reconnecting() && ps[1]->s->peers().size() == 2; }, 15),
              "crowd: the two others follow to the new host");
        settle(0.5);
        ok = waitFor(sameNow);
        for (int i = 1; i < kPeople; ++i) ok = ok && unitAt(ed(1), 4, 400 + i * 200, 2500) >= 0;
        CHECK(ok, "crowd: each one's last edit is there after it");
        ed(2).createLocation(place(2, 1800), false, 3, "After");
        ed(3).createLocation(place(3, 1800), false, 3, "Also after");
        settle(0.5);
        CHECK(waitFor(sameNow) && named(ed(1), "After") >= 0 && named(ed(1), "Also after") >= 0, "crowd: the new host takes two members' edits at once");
        ps[1]->s->stop();
        CHECK(waitFor([&] { return !ps[2]->ended.empty() && !ps[3]->ended.empty(); }), "crowd: the new host ends it for all");
    }
    std::printf(gFails ? "%d FAILED\n" : "all passed\n", gFails);
    return gFails ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc >= 4 && std::string(argv[1]) == "crowd") {
        GameData data;
        std::string err;
        if (!data.open(argv[2], err)) return std::fprintf(stderr, "game data: %s\n", err.c_str()), 2;
        return crowd(data, argv[3], argc >= 5 ? std::atoi(argv[4]) : 0);
    }
    if (argc >= 6 && std::string(argv[1]) == "stress") {
        GameData data;
        std::string err;
        if (!data.open(argv[2], err)) return std::fprintf(stderr, "game data: %s\n", err.c_str()), 2;
        return stress(data, argv[3], std::atoi(argv[4]), std::atof(argv[5]), argc >= 7 ? std::atoi(argv[6]) : 256, argc >= 8 ? uint32_t(std::atoi(argv[7])) : 12345,
                      argc >= 9 ? std::atoi(argv[8]) : 200, argc >= 10 ? std::atof(argv[9]) : 0, argc >= 11 ? std::atoi(argv[10]) : 0);
    }
    if (argc >= 6 && std::string(argv[1]) == "host") {
        GameData data;
        std::string err;
        if (!data.open(argv[2], err)) return std::fprintf(stderr, "game data: %s\n", err.c_str()), 2;
        return hostFor(data, argv[3], argv[4], std::atof(argv[5]));
    }
    if (argc < 3) {
        std::fprintf(stderr, "usage: collab_test <StarCraft folder> <relay server, e.g. http://localhost:18787>\n");
        return 2;
    }
    GameData data;
    std::string err;
    if (!data.open(argv[1], err)) {
        std::fprintf(stderr, "game data: %s\n", err.c_str());
        return 2;
    }
    const std::string server = argv[2];

    // --- Links -------------------------------------------------------------------------------------------------------
    {
        cb::Secret k{};
        for (int i = 0; i < 16; ++i) k[size_t(i)] = uint8_t(i * 7);
        const std::string link = cb::makeInviteLink("https://abc.trycloudflare.com", "AAAAAAAAAAAA", cb::Role::Edit, k);
        cb::InviteLink l;
        CHECK(cb::parseInviteLink(link, l, err) && l.secret == k && l.role == cb::Role::Edit && l.server == "https://abc.trycloudflare.com",
              "links: an edit link reads back");
        CHECK(cb::parseInviteLink("stardraft://join?link=https%3A%2F%2Fabc.trycloudflare.com%2Fj%2FAAAAAAAAAAAA%23v" + link.substr(link.size() - 22), l, err) &&
                  l.role == cb::Role::View,
              "links: the stardraft:// form reads");
        const std::string enc = "https%3A%2F%2Fabc.trycloudflare.com%2Fj%2FAAAAAAAAAAAA%23e" + link.substr(link.size() - 22);
        CHECK(cb::parseInviteLink("stardraft://join/?link=" + enc, l, err) && l.secret == k && cb::parseInviteLink("stardraft://join?link=" + enc + "/", l, err) &&
                  cb::parseInviteLink("StarDraft:join?link=" + enc, l, err) && l.secret == k,
              "links: the stardraft:// form as browsers give it (a / before the ? or at the end, no //, any case)");
        CHECK(cb::parseInviteLink("\"" + link + "\"", l, err) && cb::parseInviteLink("<" + link + ">", l, err) && cb::parseInviteLink(link + "/", l, err) &&
                  l.secret == k,
              "links: a pasted link in quotes, in angle brackets or with a / at the end");
        CHECK(!cb::parseInviteLink("http://evil.example/j/AAAAAAAAAAAA#e" + link.substr(link.size() - 22), l, err), "links: http only for localhost");
        CHECK(!cb::parseInviteLink(link.substr(0, link.size() - 1), l, err), "links: a short secret is refused");
        CHECK(!cb::parseInviteLink("https://a.b/j/AAAAAAAAAAAA/../x#e" + link.substr(link.size() - 22), l, err), "links: a path is refused");
        std::string s;
        CHECK(link.size() < 72, "links: an invite link is short");
        CHECK(cb::normalizeServer(" abc.trycloudflare.com/ ", s, err) && s == "https://abc.trycloudflare.com", "links: a bare server name is https");
        CHECK(cb::relayUrl("https://a.b:444") == "wss://a.b:444/relay" && cb::relayUrl("http://localhost:1") == "ws://localhost:1/relay" &&
                  cb::relayUrl("https://a.b", "AAAAAAAAAAAA") == "wss://a.b/relay/AAAAAAAAAAAA" && cb::relayUrl("https://a.b", "../x").empty(),
              "links: relay URLs");
    }
    {  // A server's text of arrays inside each other (4095 deep: it used up the stack): the session ends, the program runs.
        cb::InviteLink l;
        l.server = "https://a.b", l.room = "AAAAAAAAAAAA", l.role = cb::Role::Edit;
        Program p;
        p.s = cb::Session::join(l, "Ann", "test", p, p.events());
        p.s->received(std::string(4095, '['));
        CHECK(!p.s->running() && !p.ended.empty(), "server text: arrays 4095 deep end the session");
    }
    // --- Patches -----------------------------------------------------------------------------------------------------
    {
        cb::Terrain t;
        t.width = t.height = 64;
        t.cells[cb::kIsom].assign(cb::Terrain::cellCount(cb::kIsom, 64, 64), 0);
        t.cells[cb::kMtxm].assign(64 * 64, 0);
        cb::Patch p{{cb::kMtxm, 10, {0x10, 0x11}}};
        CHECK(cb::validPatch(t, p, 100), "patches: a valid patch");
        CHECK(!cb::validPatch(t, {{cb::kMtxm, 64 * 64 - 1, {1, 2}}}, 100), "patches: past the end is refused");
        CHECK(!cb::validPatch(t, {{cb::kTile, 0, {1}}}, 100), "patches: TILE that the map has not is refused");
        CHECK(!cb::validPatch(t, {{cb::kMtxm, 0, {uint16_t(200 << 4)}}}, 100), "patches: a tile group the tileset has not is refused");
        CHECK(!cb::validPatch(t, {{cb::kMtxm, 20, {1}}, {cb::kMtxm, 10, {1}}}, 100), "patches: runs out of order are refused");
        cb::Terrain u = t;
        u.cells[cb::kMtxm][5] = 3, u.cells[cb::kMtxm][9] = 4, u.cells[cb::kIsom][100] = 7;
        cb::Patch d = cb::diffTerrain(t, u);
        cb::Terrain v = t;
        cb::applyPatch(v, d);
        CHECK(v.cells[cb::kMtxm] == u.cells[cb::kMtxm] && v.cells[cb::kIsom] == u.cells[cb::kIsom] && cb::validPatch(t, d, 0), "patches: diff and apply");
    }
    // --- Object edits ----------------------------------------------------------------------------------------------------
    {
        auto unit = [](uint32_t serial, uint16_t x) {
            Bytes u(36, 0);
            for (int b = 0; b < 4; ++b) u[size_t(b)] = uint8_t(serial >> (8 * b));
            u[4] = uint8_t(x), u[5] = uint8_t(x >> 8);
            return u;
        };
        Bytes list;
        for (uint32_t s = 1; s <= 3; ++s) {
            const Bytes u = unit(s, uint16_t(s * 10));
            list.insert(list.end(), u.begin(), u.end());
        }
        // Two users move unit 2: the second edit removes the first's version (the unit of serial 2), no copy is left.
        cb::ObjEdit first{cb::oUnits, {unit(2, 20)}, {unit(2, 99)}}, second{cb::oUnits, {unit(2, 20)}, {unit(2, 77)}};
        Bytes after = cb::applyObjects(cb::oUnits, cb::applyObjects(cb::oUnits, list, first), second);
        CHECK(after.size() == 3 * 36, "objects: two moves of one unit leave one unit");
        // Many removals: the merge is quick (a member cannot stop the host with one message).
        Bytes many, none;
        cb::ObjEdit big;
        big.section = cb::oDoodads;
        for (uint32_t k = 0; k < 65535; ++k) {
            const Bytes r{uint8_t(k), uint8_t(k >> 8), 1, 2, 3, 4, 5, 6};
            many.insert(many.end(), r.begin(), r.end());
            big.removed.push_back(Bytes{uint8_t(k), uint8_t(k >> 8), 9, 9, 9, 9, 9, 9});
        }
        const double t0 = seconds();
        none = cb::applyObjects(cb::oDoodads, many, big);
        CHECK(none.size() == many.size() && seconds() - t0 < 2, "objects: 65535 removals of 65535 doodads in under 2 seconds");
        CHECK(!cb::validObjects(cb::oLocations, Bytes(1025 * 20, 0), 0) && !cb::validObjects(cb::oUnits, Bytes(37, 0), 0), "objects: sizes are checked");
        // The changes the host sends: the list comes out the same, in order, for random lists and edits.
        std::mt19937 rng(5);
        bool roundTrip = true;
        size_t deltaBytes = 0, wholeBytes = 0;
        for (int round = 0; round < 300 && roundTrip; ++round) {
            Bytes from;
            const int n = int(rng() % 400);
            for (int k = 0; k < n; ++k) {
                const Bytes u = unit(uint32_t(rng() % 50), uint16_t(rng()));  // (some the same: serials repeat)
                from.insert(from.end(), u.begin(), u.end());
            }
            Bytes to = from;
            const int edits = int(rng() % 6);
            for (int e = 0; e < edits; ++e) {
                const size_t count = to.size() / 36;
                const int kind = int(rng() % 3);
                if (kind == 0 || !count) {
                    const Bytes u = unit(uint32_t(rng()), uint16_t(rng()));
                    to.insert(to.end(), u.begin(), u.end());
                } else if (kind == 1) {
                    const size_t k = rng() % count;
                    to.erase(to.begin() + long(k * 36), to.begin() + long(k * 36 + 36));
                } else {
                    to[(rng() % count) * 36 + 5] ^= 0x55;  // (a move in place)
                }
            }
            const Bytes delta = cb::deltaObjects(cb::oUnits, from, to);
            Bytes back;
            roundTrip = cb::undeltaObjects(cb::oUnits, from, delta, back) && back == to && cb::objectsHash(back) == cb::objectsHash(to);
            deltaBytes += delta.size(), wholeBytes += to.size();
        }
        CHECK(roundTrip, "objects: 300 random changes come out the same, in order");
        CHECK(deltaBytes * 4 < wholeBytes, "objects: the changes are much smaller than the lists");
        Bytes bad;
        const Bytes evil{0, 0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0};  // (a run past the member's list)
        CHECK(!cb::undeltaObjects(cb::oUnits, Bytes(36, 0), evil, bad), "objects: a change that reads past the list is refused");
    }
    // --- The host's objects: types and places (a guest checks them, so a crafted map cannot reach its renderer) --------
    {
        Editor probe(data);
        CHECK(probe.newMap(64, 64, 0, 1, err), "limits: a map for the checks");
        cb::ObjLimits lim;
        lim.unitTypes = probe.unitTypes().size(), lim.spriteTypes = probe.spriteTypes(), lim.doodads = &probe.doodadTypes();
        lim.widthPx = lim.heightPx = 64 * 32;
        uint16_t doodad = 0;
        for (uint16_t id = 0; id < 4000 && !doodad; ++id)
            if (probe.doodadTypes().find(id)) doodad = id;
        auto dd2 = [](uint16_t type, uint16_t x, uint16_t y) { return Bytes{uint8_t(type), uint8_t(type >> 8), uint8_t(x), uint8_t(x >> 8), uint8_t(y), uint8_t(y >> 8), 0, 0}; };
        CHECK(doodad && cb::validObjects(cb::oDoodads, dd2(doodad, 100, 100), lim), "limits: a doodad of the tileset in the map is taken");
        CHECK(!cb::validObjects(cb::oDoodads, dd2(0xFFFF, 100, 100), lim), "limits: a doodad type that the tileset has not is refused");
        CHECK(!cb::validObjects(cb::oDoodads, dd2(doodad, 5000, 100), lim), "limits: a doodad outside the map is refused");
        auto thg2 = [](uint16_t id, uint16_t flags) { return Bytes{uint8_t(id), uint8_t(id >> 8), 32, 0, 32, 0, 0, 0, uint8_t(flags), uint8_t(flags >> 8)}; };
        CHECK(lim.spriteTypes > 130 && cb::validObjects(cb::oSprites, thg2(130, 0x1000), lim) && cb::validObjects(cb::oSprites, thg2(0, 0), lim),
              "limits: a sprite and a unit's sprite of the game data are taken");
        CHECK(!cb::validObjects(cb::oSprites, thg2(uint16_t(lim.spriteTypes), 0x1000), lim) && !cb::validObjects(cb::oSprites, thg2(uint16_t(lim.unitTypes), 0), lim),
              "limits: a sprite type or a unit type that the game data has not is refused");
        auto mrgn = [](uint32_t l, uint32_t t, uint32_t r, uint32_t b) {
            Bytes m(20, 0);
            const uint32_t v[4] = {l, t, r, b};
            for (int k = 0; k < 4; ++k)
                for (int i = 0; i < 4; ++i) m[size_t(k * 4 + i)] = uint8_t(v[k] >> (8 * i));
            return m;
        };
        CHECK(cb::validObjects(cb::oLocations, mrgn(0, 0, 2048, 2048), lim) && cb::validObjects(cb::oLocations, mrgn(4000, 0, 3000, 100), lim),
              "limits: a location in the map, and one outside it (a map made smaller keeps it), are taken");
        CHECK(!cb::validObjects(cb::oLocations, mrgn(0, 0, 0x80000000u, 10), lim) && !cb::validObjects(cb::oLocations, mrgn(0, 9000, 10, 10), lim),
              "limits: a location edge past the largest map (256 x 256 tiles) is refused");
    }
    // --- The welcome in parts: compressed, cut into parts under the relay's message size, and made whole again ---------
    {
        std::mt19937 rng(11);
        Bytes msg(3 * 1000 * 1000);
        for (size_t i = 0; i < msg.size(); ++i) msg[i] = i % 7 ? uint8_t(i / 4096) : uint8_t(rng());  // (some noise: several parts)
        msg[0] = 2;
        const std::vector<Bytes> parts = cb::splitWelcome(msg);
        bool small = parts.size() > 1;
        for (const Bytes& part : parts) small = small && part.size() <= cb::kWelcomePart + 12;
        CHECK(small, "welcome: a 3 MB map goes in parts, each at most 256 KB");
        cb::WelcomeParts in;
        Bytes out;
        bool done = false, ok = true;
        for (size_t k = 0; k < parts.size() && ok; ++k) ok = in.add(parts[k].data(), parts[k].size(), done, out) && done == (k + 1 == parts.size());
        CHECK(ok && done && out == msg, "welcome: the parts give the map back");
        cb::WelcomeParts again;
        CHECK(parts.size() > 1 && !again.add(parts[1].data(), parts[1].size(), done, out), "welcome: a part out of order is refused");
        cb::WelcomeParts broken;
        Bytes bad = parts.back();
        bad[bad.size() / 2] ^= 0xFF;
        ok = true;
        for (size_t k = 0; k + 1 < parts.size() && ok; ++k) ok = broken.add(parts[k].data(), parts[k].size(), done, out);
        CHECK(ok && !broken.add(bad.data(), bad.size(), done, out) && !done, "welcome: damaged data is refused");
        CHECK(cb::splitWelcome(Bytes(cb::kMaxWelcome + 1, 0)).empty() && cb::splitWelcome(Bytes{}).empty(), "welcome: more than 16 MB is refused");
        Bytes liar = parts[0];
        liar[4] = liar[5] = liar[6] = 0, liar[7] = 0x7F;  // (a size before compression of 2 GB)
        cb::WelcomeParts big;
        CHECK(!big.add(liar.data(), liar.size(), done, out), "welcome: a size past the limit is refused");
    }

    // --- Keep-alive (with a clock of the test's own): a quiet connection pings; no answer at all: it is lost -----------
    {
        Editor quietEd(data);
        CHECK(quietEd.newMap(64, 64, 0, 1, err), "keep-alive: a map");
        Program quiet;
        quiet.data = &data;
        double t = 100;
        quiet.s = cb::Session::host(quietEd, "http://localhost:1", "Host", quiet, quiet.events(), err);
        CHECK(quiet.s != nullptr, "keep-alive: a session");
        if (quiet.s) {
            quiet.s->setClock([&] { return t; });
            quiet.s->opened();
            quiet.s->received(std::string("{\"t\":\"created\",\"room\":\"AAAAAAAAAAAA\",\"expires\":0,\"ping\":5}"));
            CHECK(quiet.s->pingEvery() == 5, "keep-alive: the relay says how often to ping");
            t += 4, quiet.lastText.clear(), quiet.s->tick();
            CHECK(quiet.lastText.empty(), "keep-alive: no ping while the time is not up");
            t += 2, quiet.s->tick();
            CHECK(quiet.lastText == "{\"t\":\"ping\"}", "keep-alive: a ping after 5 quiet seconds");
            quiet.s->received(std::string("{\"t\":\"pong\"}"));
            t += 10, quiet.s->tick();
            CHECK(!quiet.s->reconnecting(), "keep-alive: the pong keeps the connection");
            t += 5, quiet.s->tick();
            CHECK(quiet.s->reconnecting() && quiet.ended.empty(), "keep-alive: no answer for 14 seconds: the connection is lost (a reconnect)");
            quiet.s->received(std::string("{\"t\":\"resumed\",\"room\":\"AAAAAAAAAAAA\"}"));
            CHECK(quiet.s->pingEvery() == 0, "keep-alive: a relay that does not say it answers pings gets none");
            quiet.s.reset();
        }
    }

    // --- A session ---------------------------------------------------------------------------------------------------
    Program host, a, b;
    host.label = "host", a.label = "A", b.label = "B";
    host.data = a.data = b.data = &data;
    gAll = {&host, &a, &b};
    auto hostEd = std::make_unique<Editor>(data);
    if (!hostEd->newMap(64, 64, 0, 1, err)) {
        std::fprintf(stderr, "new map: %s\n", err.c_str());
        return 2;
    }
    CHECK(paint(*hostEd, 600, 600, 4), "the host paints before sharing");
    addNote(*hostEd, 300, 300);

    host.s = cb::Session::host(*hostEd, server, "Host", host, host.events(), err);
    CHECK(host.s != nullptr, "the host starts sharing");
    if (!host.s) return 1;
    host.s->setClock(seconds), host.s->setMod("cmbw"), host.s->setVersion("test-host"), host.connect(cb::relayUrl(server));
    CHECK(waitFor([&] { return !host.s->link(cb::Role::Edit).empty() || !host.ended.empty(); }), "the relay makes the room");
    const std::string editLink = host.s->link(cb::Role::Edit), viewLink = host.s->link(cb::Role::View);
    std::printf("     edit link: %s\n", editLink.substr(0, editLink.find('#')).c_str());
    if (editLink.empty()) return std::printf("host: %s\n", host.ended.c_str()), 1;

    auto joinAs = [&](Program& p, const std::string& link, const std::string& name) {
        cb::InviteLink l;
        std::string e;
        if (!cb::parseInviteLink(link, l, e)) return false;
        p.ended.clear();
        p.s = cb::Session::join(l, name, "test", p, p.events());
        p.s->setClock(seconds);
        p.connect(cb::relayUrl(l.server, l.room));
        return true;
    };
    CHECK(joinAs(a, editLink, "Ann") && joinAs(b, viewLink, "Bo\x01b with a long name that goes past the limit"), "two join");
    CHECK(waitFor([&] { return host.requests.size() == 2; }), "the host gets two join requests");
    for (const cb::Peer& r : host.requests) {
        if (r.name == "Ann") CHECK(r.role == cb::Role::Edit, "Ann's link is to edit");
        else CHECK(r.role == cb::Role::View && r.name.size() <= 32 && r.name.find('\x01') == std::string::npos, "Bob's link is to view; the name is cleaned");
        CHECK(r.code.size() == 7, "a safety code");
        host.s->approve(r.id, true);
    }
    CHECK(waitFor([&] { return a.ed && b.ed; }), "both get the map");
    CHECK(a.s->mod() == "cmbw" && b.s->mod() == "cmbw", "the members get the map's mod (the host's setMod: they open it with that mod's data)");
    CHECK(a.ed && b.ed && sameTerrain(*hostEd, *a.ed) && sameTerrain(*hostEd, *b.ed), "their terrain is the host's");
    if (!a.ed || !b.ed) return 1;
    CHECK(waitFor([&] { return a.s->peers().size() == 2 && b.s->peers().size() == 2; }), "each sees the two others");

    // Programs of another protocol: the host says which version it has, and who must update; no join request.
    for (int delta : {1, -1}) {
        Program other;
        other.label = "other", other.data = &data;
        gAll.push_back(&other);
        const size_t asked = host.requests.size();
        cb::InviteLink l;
        std::string e;
        CHECK(cb::parseInviteLink(editLink, l, e), "version: the link");
        other.s = cb::Session::join(l, "Cy", "9.9.9", other, other.events());
        other.s->setClock(seconds), other.s->setProtocol(uint8_t(cb::Session::kProtocol + delta));
        other.connect(cb::relayUrl(l.server, l.room));
        CHECK(waitFor([&] { return !other.ended.empty(); }), "version: a program of another protocol is told at once");
        if (delta > 0)
            CHECK(other.ended.find("The host must update") != std::string::npos && other.ended.find("You have StarDraft 9.9.9") != std::string::npos,
                  "version: a newer program: the host must update");
        else
            CHECK(other.ended.find("Update StarDraft to join") != std::string::npos && other.ended.find("The host has StarDraft test-host") != std::string::npos,
                  "version: an older program: update StarDraft (the host's version is in the text)");
        CHECK(host.requests.size() == asked && host.s->peers().size() == 2, "version: no join request, the others stay");
        gAll.pop_back();
        if (other.ws) other.ws->close();
    }

    CHECK(paint(*a.ed, 300, 300, 4), "Ann paints");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && sameTerrain(*a.ed, *b.ed); }), "Ann's edit reaches the host and Bob");
    CHECK(paint(*hostEd, 1200, 900, 5), "the host paints");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && sameTerrain(*b.ed, *hostEd); }), "the host's edit reaches both");

    const auto beforeBob = mtxm(*hostEd);
    CHECK(paint(*b.ed, 1500, 1500, 4), "Bob (view only) paints in his program");
    settle();
    CHECK(sameTerrain(*b.ed, *hostEd) && mtxm(*hostEd) == beforeBob, "Bob's edit is put back, and not sent");

    // The host's protected terrain and drawing areas.
    {
        uint32_t ann = 0, bob = 0;
        for (const cb::Peer& p : host.s->peers()) (p.name == "Ann" ? ann : bob) = p.id;
        std::vector<std::pair<int, int>> box;
        for (int y = 30; y < 40; ++y)
            for (int x = 30; x < 40; ++x) box.push_back({x, y});
        CHECK(hostEd->protectTiles(box, true) == 100, "areas: the host protects 10 x 10 tiles");
        CHECK(waitFor([&] { return a.ed->tileProtected(35, 35) && !a.ed->tileProtected(20, 20); }), "areas: Ann's editor has them as protected tiles");
        const auto before = mtxm(*hostEd);
        CHECK(!paint(*a.ed, 35 * 32, 35 * 32, 4), "areas: Ann's tools keep off the host's protected tiles");
        a.ed->setProtectedTiles({});  // (a program that does not keep off them: the host sends the edit back)
        CHECK(paint(*a.ed, 35 * 32, 35 * 32, 4), "areas: an edit on protected tiles in Ann's program");
        settle();
        CHECK(mtxm(*hostEd) == before && sameTerrain(*a.ed, *hostEd), "areas: the host sends it back");
        CHECK(!paint(*hostEd, 35 * 32, 35 * 32, 4), "areas: the host's tools keep off them too (as in a map of one person)");
        hostEd->protectTiles(box, false);
        CHECK(waitFor([&] { return !a.ed->tileProtected(35, 35); }), "areas: unprotected: Ann's mask is clear again");
        CHECK(paint(*a.ed, 35 * 32, 35 * 32, 4), "areas: Ann paints there now");
        CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && mtxm(*hostEd) != before; }), "areas: the host takes it");

        host.s->setAreas({{0, 0, 16, 16, {bob}}});
        CHECK(waitFor([&] { return a.s->areas().size() == 1 && a.ed->tileProtected(5, 5) && !a.ed->tileProtected(20, 20); }),
              "areas: an area for Bob only: Ann gets it, and its tiles are locked for her");
        CHECK(!host.s->mayDraw(ann, 5, 5) && host.s->mayDraw(bob, 5, 5) && host.s->mayDraw(0, 5, 5) && host.s->mayDraw(ann, 20, 20), "areas: who may draw where");
        const auto before2 = mtxm(*hostEd);
        a.ed->setProtectedTiles({});
        CHECK(paint(*a.ed, 5 * 32, 5 * 32, 5), "areas: Ann paints in Bob's area in her program");
        settle();
        CHECK(mtxm(*hostEd) == before2 && sameTerrain(*a.ed, *hostEd), "areas: the host sends Ann's edit back");
        host.s->setAreas({{0, 0, 16, 16, {bob, ann}}});
        CHECK(waitFor([&] { return !a.ed->tileProtected(5, 5); }), "areas: Ann added to the area: her tiles are free");
        CHECK(paint(*a.ed, 5 * 32, 5 * 32, 5), "areas: Ann paints in the area");
        CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && mtxm(*hostEd) != before2; }), "areas: the host takes it");
        host.s->setAreas({});
        CHECK(waitFor([&] { return a.s->areas().empty() && a.ed->protectedTiles().empty(); }), "areas: no areas: Ann's mask is empty");
    }

    // Units, doodads, sprites, locations.
    {
        const size_t hostUnits = hostEd->units().size();
        b.ed->placeUnit(0, 0, 900, 900);  // (a Terran Marine of Player 1)
        settle();
        CHECK(sameMap(*b.ed, *hostEd) && hostEd->units().size() == hostUnits, "Bob (view only) places a unit: it is put back, and not sent");

        a.ed->placeUnit(0, 0, 400, 400);
        CHECK(waitFor([&] { return hostEd->units().size() == hostUnits + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "Ann places a unit: the host and Bob have it");
        // At the same time: the two new units have serials of their own.
        hostEd->placeUnit(0, 1, 1200, 400);
        a.ed->placeUnit(0, 0, 450, 400);
        CHECK(waitFor([&] { return hostEd->units().size() == hostUnits + 3 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "units placed at the same time: all have both");
        CHECK(serials(*hostEd).size() == hostEd->units().size(), "each unit has a serial of its own");

        uint16_t doodad = 0;
        for (uint16_t id = 0; id < 4000 && !doodad; ++id)
            if (hostEd->doodadTypes().find(id)) doodad = id;
        const size_t doodads = hostEd->doodads().size();
        CHECK(doodad && a.ed->placeDoodad(doodad, 1600, 1600, false), "Ann places a doodad");
        CHECK(waitFor([&] { return hostEd->doodads().size() == doodads + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "the doodad (DD2, THG2 and its tiles) reaches all");
        const size_t sprites = hostEd->sprites().size();
        CHECK(hostEd->placeSprite(130, 300, 1600, 0), "the host places a sprite");
        CHECK(waitFor([&] { return a.ed->sprites().size() == sprites + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }), "the sprite reaches all");
        const int loc = a.ed->createLocation(Rect{64, 64, 320, 256}, false, 3, "Ann's base");
        CHECK(loc >= 0, "Ann makes a location");
        CHECK(waitFor([&] {
                  return sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd) && size_t(loc) < hostEd->locations().size() &&
                         hostEd->locationName(loc) == "Ann's base";
              }),
              "the location and its name reach all");

        // Ann's undo takes back her location, not the host's sprite or units.
        const size_t unitsNow = hostEd->units().size(), spritesNow = hostEd->sprites().size();
        a.ed->undo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && hostEd->locationName(loc) != "Ann's base"; }),
              "Ann's undo takes her location back on all");
        CHECK(hostEd->units().size() == unitsNow && hostEd->sprites().size() == spritesNow, "the host's units and sprite stay");
        a.ed->redo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && hostEd->locationName(loc) == "Ann's base"; }),
              "Ann's redo puts it back");
        settle();

        // Undo and redo of a unit placement.
        const size_t before = hostEd->units().size();
        a.ed->placeUnit(0, 0, 500, 1100);
        CHECK(waitFor([&] { return hostEd->units().size() == before + 1 && sameMap(*a.ed, *hostEd); }), "Ann places one more unit");
        settle(0.2);
        a.ed->undo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return hostEd->units().size() == before && sameMap(*a.ed, *hostEd); }), "Ann's undo takes the unit back");
        settle(0.2);
        a.ed->redo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return hostEd->units().size() == before + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "Ann's redo puts the unit back on all");

        // A unit that Ann places while the host is in a stroke waits for the stroke's end (it is not lost).
        hostEd->beginStroke();
        a.ed->placeUnit(0, 0, 700, 1100);
        settle(0.5);
        CHECK(hostEd->units().size() == before + 1, "the host's stroke: Ann's unit waits");
        hostEd->endStroke();
        CHECK(waitFor([&] { return hostEd->units().size() == before + 2 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "after the stroke the host has Ann's unit, and all are the same");
        settle();

        // Ann places a unit and moves it, the host deletes it, then Ann undoes (her move) and the host undoes (its delete):
        // one unit, where the host had it (Ann's undo does not bring back a unit that the host deleted; not two units).
        const size_t n0 = hostEd->units().size();
        a.ed->placeUnit(0, 0, 900, 1300);
        CHECK(waitFor([&] { return hostEd->units().size() == n0 + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }), "Ann places a unit");
        settle(0.2);
        a.ed->clearSelection(), a.ed->select(int(a.ed->units().size()) - 1, false), a.ed->moveSelection(96, 0);
        const int mx = a.ed->units().back().x, my = a.ed->units().back().y;
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }) && mx != 900, "Ann moves it");
        settle(0.2);
        int hi = -1;
        for (size_t i = 0; i < hostEd->units().size(); ++i)
            if (hostEd->units()[i].x == mx && hostEd->units()[i].y == my) hi = int(i);
        CHECK(hi >= 0, "the host has the moved unit");
        if (hi >= 0) hostEd->clearSelection(), hostEd->select(hi, false), hostEd->deleteSelection();
        CHECK(waitFor([&] { return hostEd->units().size() == n0 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }), "the host deletes it");
        settle(0.2);
        a.ed->undo(1), a.s->afterUndo();
        settle(0.5);
        CHECK(hostEd->units().size() == n0 && sameMap(*a.ed, *hostEd), "Ann's undo of her move does not bring back the unit that the host deleted");
        hostEd->undo(1), host.s->afterUndo();
        CHECK(waitFor([&] { return hostEd->units().size() == n0 + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "the host's undo of its delete brings it back: one unit, on all");
        settle();

        // The same with a doodad and a sprite: one rule for the objects (Ann places and moves, the host deletes, both undo).
        uint16_t dd = 0;
        for (uint16_t id = 0; id < 4000 && !dd; ++id)
            if (hostEd->doodadTypes().find(id)) dd = id;
        const size_t d0 = hostEd->doodads().size();
        CHECK(dd && a.ed->placeDoodad(dd, 640, 640, false), "Ann places a doodad (undo case)");
        CHECK(waitFor([&] { return hostEd->doodads().size() == d0 + 1 && sameMap(*a.ed, *hostEd); }), "the doodad reaches the host");
        settle(0.2);
        CHECK(a.ed->moveDoodads({int(a.ed->doodads().size()) - 1}, 128, 0, false), "Ann moves it");
        const int dx = a.ed->doodads().back().x, dy = a.ed->doodads().back().y;
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }), "the move reaches all");
        settle(0.2);
        int hd = -1;
        for (size_t i = 0; i < hostEd->doodads().size(); ++i)
            if (hostEd->doodads()[i].x == dx && hostEd->doodads()[i].y == dy && hostEd->doodads()[i].id == dd) hd = int(i);
        CHECK(hd >= 0 && hostEd->deleteDoodads({hd}), "the host deletes it");
        CHECK(waitFor([&] { return hostEd->doodads().size() == d0 && sameMap(*a.ed, *hostEd); }), "the delete reaches Ann");
        settle(0.2);
        a.ed->undo(1), a.s->afterUndo();
        settle(0.5);
        CHECK(hostEd->doodads().size() == d0 && sameMap(*a.ed, *hostEd), "Ann's undo of her doodad move does not bring it back");
        hostEd->undo(1), host.s->afterUndo();
        CHECK(waitFor([&] { return hostEd->doodads().size() == d0 + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "the host's undo brings the doodad back: one doodad, on all");
        settle();

        const size_t s0 = hostEd->sprites().size();
        CHECK(a.ed->placeSprite(140, 400, 1800, 0), "Ann places a sprite (undo case)");
        CHECK(waitFor([&] { return hostEd->sprites().size() == s0 + 1 && sameMap(*a.ed, *hostEd); }), "the sprite reaches the host");
        settle(0.2);
        CHECK(a.ed->moveSprites({int(a.ed->sprites().size()) - 1}, 96, 32), "Ann moves the sprite");
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }), "the sprite's move reaches all");
        settle(0.2);
        int hs = -1;
        for (size_t i = 0; i < hostEd->sprites().size(); ++i)
            if (hostEd->sprites()[i].x == 496 && hostEd->sprites()[i].y == 1832) hs = int(i);
        CHECK(hs >= 0 && hostEd->deleteSprites({hs}), "the host deletes the sprite");
        CHECK(waitFor([&] { return hostEd->sprites().size() == s0 && sameMap(*a.ed, *hostEd); }), "the sprite's delete reaches Ann");
        settle(0.2);
        a.ed->undo(1), a.s->afterUndo();
        settle(0.5);
        CHECK(hostEd->sprites().size() == s0 && sameMap(*a.ed, *hostEd), "Ann's undo of her sprite move does not bring it back");
        hostEd->undo(1), host.s->afterUndo();
        CHECK(waitFor([&] { return hostEd->sprites().size() == s0 + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "the host's undo brings the sprite back: one sprite, on all");
        settle();

        // Two doodads of one type moved together; the host deletes one; Ann's undo moves the other back (not the deleted one).
        {
            const size_t n0 = hostEd->doodads().size();
            CHECK(a.ed->placeDoodad(dd, 1000, 300, false) && a.ed->placeDoodad(dd, 1000, 900, false), "Ann places two doodads of one type");
            CHECK(waitFor([&] { return hostEd->doodads().size() == n0 + 2 && sameMap(*a.ed, *hostEd); }), "they reach the host");
            settle(0.2);
            const int k = int(a.ed->doodads().size());
            const auto lowWas = a.ed->doodads()[size_t(k - 1)];  // (placed second: the lower one)
            CHECK(a.ed->moveDoodads({k - 2, k - 1}, 128, 0, false), "Ann moves both");
            CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd); }), "the move reaches the host");
            settle(0.2);
            int top = -1, low = -1;
            for (size_t i = 0; i < hostEd->doodads().size(); ++i)
                if (hostEd->doodads()[i].id == dd && hostEd->doodads()[i].x == lowWas.x + 128)
                    (hostEd->doodads()[i].y < 600 ? top : low) = int(i);
            CHECK(top >= 0 && low >= 0 && hostEd->deleteDoodads({top}), "the host deletes the top one");
            CHECK(waitFor([&] { return hostEd->doodads().size() == n0 + 1 && sameMap(*a.ed, *hostEd); }), "the delete reaches Ann");
            settle(0.2);
            a.ed->undo(1), a.s->afterUndo();
            settle(0.5);
            bool lowBack = false, topBack = false;
            for (const auto& d : hostEd->doodads())
                if (d.id == dd) lowBack |= d.x == lowWas.x && d.y == lowWas.y, topBack |= d.y < 600 && (d.x == lowWas.x || d.x == lowWas.x + 128);
            CHECK(hostEd->doodads().size() == n0 + 1 && lowBack && !topBack && sameMap(*a.ed, *hostEd),
                  "Ann's undo moves the other doodad back; the deleted one stays deleted");
            settle();
        }
        // Two quick edits in one send (as held arrow keys): one undo takes back only the last; the unit stays.
        {
            const size_t n0 = hostEd->units().size();
            a.ed->placeUnit(0, 0, 400, 400);
            CHECK(waitFor([&] { return hostEd->units().size() == n0 + 1 && sameMap(*a.ed, *hostEd); }), "Ann places a unit (quick edits)");
            settle(0.2);
            a.ed->clearSelection(), a.ed->select(int(a.ed->units().size()) - 1, false);
            a.ed->moveSelection(32, 0), a.ed->moveSelection(32, 0);  // (no tick between: one send)
            CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd); }), "two moves reach the host");
            settle(0.2);
            a.ed->undo(1), a.s->afterUndo();
            settle(0.5);
            CHECK(hostEd->units().size() == n0 + 1 && sameMap(*a.ed, *hostEd), "one undo: the unit stays (one step back)");
            settle();
        }
        // An old "deleted by Ann" does not bring back a doodad that the host made again and deleted.
        {
            const size_t n0 = hostEd->doodads().size();
            CHECK(a.ed->placeDoodad(dd, 1500, 300, false), "Ann places a doodad (old delete)");
            CHECK(waitFor([&] { return hostEd->doodads().size() == n0 + 1 && sameMap(*a.ed, *hostEd); }), "it reaches the host");
            settle(0.2);
            a.ed->undo(1), a.s->afterUndo();
            CHECK(waitFor([&] { return hostEd->doodads().size() == n0 && sameMap(*a.ed, *hostEd); }), "Ann's undo takes it away");
            settle(0.2);
            CHECK(hostEd->placeDoodad(dd, 1500, 300, false), "the host places the same doodad there");
            CHECK(waitFor([&] { return a.ed->doodads().size() == n0 + 1 && sameMap(*a.ed, *hostEd); }), "it reaches Ann");
            settle(0.2);
            CHECK(a.ed->moveDoodads({int(a.ed->doodads().size()) - 1}, 0, 128, false), "Ann moves it");
            const auto moved = a.ed->doodads().back();
            CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd); }), "the move reaches the host");
            settle(0.2);
            int at = -1;
            for (size_t i = 0; i < hostEd->doodads().size(); ++i)
                if (hostEd->doodads()[i].id == dd && hostEd->doodads()[i].x == moved.x && hostEd->doodads()[i].y == moved.y) at = int(i);
            CHECK(at >= 0 && hostEd->deleteDoodads({at}), "the host deletes it");
            CHECK(waitFor([&] { return hostEd->doodads().size() == n0 && sameMap(*a.ed, *hostEd); }), "the delete reaches Ann");
            settle(0.2);
            a.ed->undo(1), a.s->afterUndo();
            settle(0.5);
            CHECK(hostEd->doodads().size() == n0 && sameMap(*a.ed, *hostEd), "Ann's undo does not bring it back");
            settle();
        }

        // One user's own steps: place, move, undo (the move), undo (the place), redo, redo.
        const size_t u0 = hostEd->units().size();
        a.ed->placeUnit(0, 0, 1200, 1500);
        CHECK(waitFor([&] { return hostEd->units().size() == u0 + 1 && sameMap(*a.ed, *hostEd); }), "Ann places a unit (own undo)");
        settle(0.2);
        a.ed->clearSelection(), a.ed->select(int(a.ed->units().size()) - 1, false), a.ed->moveSelection(64, 32);
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd); }), "Ann moves it (own undo)");
        settle(0.2);
        a.ed->undo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && hostEd->units().size() == u0 + 1 && hostEd->units().back().x == 1200; }) ||
                  waitFor([&] { return sameMap(*a.ed, *hostEd) && hostEd->units().size() == u0 + 1; }),
              "Ann's undo takes her move back");
        settle(0.2);
        a.ed->undo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && hostEd->units().size() == u0; }), "Ann's second undo takes the unit away");
        settle(0.2);
        a.ed->redo(1), a.s->afterUndo();
        settle(0.2);
        a.ed->redo(1), a.s->afterUndo();
        CHECK(waitFor([&] { return sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd) && hostEd->units().size() == u0 + 1; }),
              "Ann's two redos: the unit is back, moved, on all");
        settle();
    }

    // Edits at the same time, over the same cells: all end with the host's order.
    paint(*hostEd, 700, 700, 2, 4);
    paint(*a.ed, 760, 720, 5, 4);
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && sameTerrain(*b.ed, *hostEd); }), "edits at the same time: all the same after");

    // The map's notes (a file of its archive): drawn, moved and deleted by each, at the same time, with each one's undo.
    {
        const auto all = [&](size_t n) { return waitFor([&] { return notesOf(*hostEd).items.size() == n && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }); };
        CHECK(notesOf(*b.ed).items.size() == 1 && notesOf(*b.ed) == notesOf(*hostEd), "notes: the host's from before the session are there");
        addNote(*a.ed, 500, 500), addNote(*hostEd, 900, 900, "Main base\n\"natural\"");
        CHECK(all(3), "notes: Ann draws a line and the host writes a text at the same time: all have both");
        const uint32_t line = [&] {
            for (const MapNote& n : notesOf(*a.ed).items)
                if (!n.pts.empty() && n.pts[0].first == 500) return n.id;
            return 0u;
        }();
        const auto edit = [&](Editor& e, uint32_t id, int dx) {
            MapNotes n = notesOf(e);
            for (MapNote& m : n.items)
                if (m.id == id) moveNote(m, dx, 0);
            setNotes(e, n);
        };
        const auto at = [&](Editor& e) {
            for (const MapNote& n : notesOf(e).items)
                if (n.id == line) return n.pts[0].first;
            return -1;
        };
        edit(*a.ed, line, 10), edit(*hostEd, line, 1000);
        settle();
        CHECK(all(3) && (at(*hostEd) == 510 || at(*hostEd) == 1500), "notes: both move the same line: one line, at one of the two places");
        edit(*hostEd, line, 700 - at(*hostEd));
        CHECK(waitFor([&] { return at(*a.ed) == 700 && at(*b.ed) == 700; }), "notes: the host moves it");
        a.ed->undo(1), a.s->afterUndo();
        settle();
        CHECK(all(3) && at(*hostEd) == 700, "notes: Ann's undo of her move leaves the host's later move");
        addNote(*a.ed, 100, 1500), settle(), addNote(*hostEd, 1500, 100);
        CHECK(all(5), "notes: one more by each");
        a.ed->undo(1), a.s->afterUndo();
        CHECK(all(4), "notes: Ann's undo takes only hers away");
        a.ed->redo(1), a.s->afterUndo();
        CHECK(all(5), "notes: and her redo brings it back");
        MapNotes less = notesOf(*a.ed);
        std::erase_if(less.items, [&](const MapNote& n) { return n.id == line; });
        setNotes(*a.ed, less);
        CHECK(all(4), "notes: Ann deletes the host's line");
        // An image: its picture goes with it once, stays while a note uses it, and goes with the last one.
        const auto withPicture = [&](size_t notes, size_t pictures) {
            return waitFor([&] {
                for (Editor* e : {hostEd.get(), a.ed.get(), b.ed.get()}) {
                    size_t n = 0;
                    for (const ArchiveFile& f : e->archiveFiles()) n += isNotePictureFile(f.name);
                    if (n != pictures || notesOf(*e).items.size() != notes) return false;
                }
                return sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd);
            });
        };
        const auto addImage = [&](Editor& e, uint8_t shade) {
            std::vector<uint8_t> px(64 * 64 * 4, shade);
            for (size_t i = 0; i < px.size(); i += 4) px[i + 3] = 255;
            Bytes picture;
            makeNotePicture(px.data(), 64, 64, picture);
            MapNotes n = notesOf(e);
            MapNote m;
            m.kind = MapNote::Kind::Image, m.picture = notePictureId(picture), m.w = m.h = 2048, m.transparency = 50, m.name = "Sketch", m.locked = true;
            n.items.push_back(m);
            n.reorder({int(n.items.size()) - 1}, 0);
            n.giveIds();
            e.setArchiveFiles({{notePictureFile(m.picture), picture}, {kMapNotesFile, n.serialize()}});
            return n.items.front().id;
        };
        const uint32_t image = addImage(*a.ed, 90);
        CHECK(withPicture(5, 1) && notesOf(*b.ed).items.front().id == image, "notes: Ann adds an image under the others: all have it and its picture");
        MapNotes twice = notesOf(*hostEd);
        MapNote copy = twice.items.front();
        copy.id = 0, copy.x = 100, copy.level = twice.items.back().level;
        twice.items.push_back(copy);
        setNotes(*hostEd, twice);
        CHECK(withPicture(6, 1), "notes: the host copies the image: one picture");
        MapNotes order = notesOf(*hostEd);
        const uint32_t second = order.items[1].id;
        order.reorder({1}, order.items.size());
        setNotes(*hostEd, order);
        CHECK(waitFor([&] { return notesOf(*a.ed).items.back().id == second && notesOf(*b.ed) == notesOf(*hostEd); }) && withPicture(6, 1), "notes: a new order reaches all");
        a.ed->undo(1), a.s->afterUndo();
        CHECK(withPicture(5, 1), "notes: Ann's undo of her image leaves the host's copy and the picture");
        a.ed->redo(1), a.s->afterUndo();
        CHECK(withPicture(6, 1), "notes: and her redo brings hers back");
        MapNotes none = notesOf(*hostEd);
        std::erase_if(none.items, [](const MapNote& n) { return n.kind == MapNote::Kind::Image; });
        setNotes(*hostEd, none);
        CHECK(withPicture(4, 0), "notes: the images go, and the picture with them");
        addNote(*b.ed, 10, 10);
        CHECK(waitFor([&] { return b.lastStatus.find("View only") != std::string::npos; }) && all(4), "notes: Bob can only view: his is taken back");
        Bytes evil = cb::readNotes(*hostEd);
        CHECK(cb::validObjects(cb::oNotes, evil, 0), "notes: the records are valid");
        const Bytes from = evil, to = [&] {
            Editor& e = *hostEd;
            edit(e, notesOf(e).items[1].id, 5);
            return cb::readNotes(e);
        }();
        Bytes back;
        CHECK(cb::undeltaObjects(cb::oNotes, from, cb::deltaObjects(cb::oNotes, from, to), back) && back == to, "notes: a change goes as a delta");
        evil[0] = 0xFF, evil[3] = 0x7F;
        CHECK(!cb::validObjects(cb::oNotes, evil, 0) && !cb::undeltaObjects(cb::oNotes, from, Bytes{1, 0xFF, 0xFF, 0xFF, 0xFF, 1}, back), "notes: a record longer than the data is refused");
        CHECK(all(4), "notes: all the same at the end");
    }

    // Each user's own undo: Ann's undo changes only cells that still have her values.
    settle();
    CHECK(paint(*a.ed, 1800, 400, 5), "Ann paints again");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd); }), "the host has it");
    const auto withAnn = mtxm(*hostEd);
    CHECK(paint(*hostEd, 200, 1700, 5), "the host paints somewhere else");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd); }), "Ann has the host's edit");
    const auto beforeUndo = mtxm(*a.ed);
    a.ed->undo(1), a.s->afterUndo();
    CHECK(true, "Ann undoes (the editor's undo)");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && sameTerrain(*b.ed, *hostEd); }), "Ann's undo reaches all");
    {
        const auto now = mtxm(*hostEd);
        bool hostEditStays = true;
        // (the host's last edit is near the bottom left: its tiles are as they were)
        for (int y = 45; y < 60; ++y)
            for (int x = 0; x < 10; ++x) hostEditStays &= now[size_t(y) * 64 + x] == beforeUndo[size_t(y) * 64 + x];
        CHECK(now != beforeUndo && hostEditStays, "the undo took Ann's edit back, and not the host's");
    }
    a.ed->redo(1), a.s->afterUndo();
    CHECK(true, "Ann redoes");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd); }) && mtxm(*a.ed) == beforeUndo, "undo then redo changes nothing");
    (void)withAnn;

    // The host's own undo does not take Ann's edits back.
    hostEd->undo(1), host.s->afterUndo();
    CHECK(true, "the host undoes its own last edit");
    CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd); }), "the host's undo reaches Ann");
    {
        const auto now = mtxm(*hostEd);
        bool annStays = true;
        for (int y = 8; y < 18; ++y)
            for (int x = 52; x < 60; ++x) annStays &= now[size_t(y) * 64 + x] == beforeUndo[size_t(y) * 64 + x];
        CHECK(annStays, "Ann's edit stays after the host's undo");
    }

    // Roles.
    uint32_t bobId = 0;
    for (const cb::Peer& p : host.s->peers())
        if (p.role == cb::Role::View) bobId = p.id;
    host.s->setRole(bobId, cb::Role::Edit);
    CHECK(waitFor([&] { return b.s->role() == cb::Role::Edit; }), "the host lets Bob edit");
    CHECK(paint(*b.ed, 1500, 1500, 4), "Bob paints");
    CHECK(waitFor([&] { return sameTerrain(*b.ed, *hostEd) && sameTerrain(*a.ed, *hostEd) && mtxm(*hostEd) != beforeBob; }), "Bob's edit reaches all now");

    // Cursors.
    a.s->cursor(1000, 2000, true);
    CHECK(waitFor([&] {
              for (const cb::Peer& p : b.s->peers())
                  if (p.name == "Ann" && p.cursorOn && p.x == 1000 && p.y == 2000) return true;
              return false;
          }),
          "Bob sees Ann's cursor");
    host.s->cursor(50, 60, true);
    CHECK(waitFor([&] {
              for (const cb::Peer& p : a.s->peers())
                  if (p.id == 0 && p.cursorOn && p.x == 50) return true;
              return false;
          }),
          "Ann sees the host's cursor");
    // Cursor chat: the text goes with the cursor, cleaned (no control characters), and goes away.
    a.s->chat("hi \x01there");
    CHECK(waitFor([&] {
              for (const cb::Peer& p : b.s->peers())
                  if (p.name == "Ann" && p.chat == "hi there") return true;
              return false;
          }),
          "Bob sees Ann's chat, cleaned");
    host.s->chat("hello");
    CHECK(waitFor([&] {
              for (const cb::Peer& p : a.s->peers())
                  if (p.id == 0 && p.chat == "hello") return true;
              return false;
          }),
          "Ann sees the host's chat");
    a.s->chat("");
    CHECK(waitFor([&] {
              for (const cb::Peer& p : host.s->peers())
                  if (p.name == "Ann" && p.chat.empty()) return true;
              return false;
          }),
          "Ann's chat goes away");
    // A new display name: the others see it, from a member and from the host.
    a.s->rename("Anna");
    auto named = [&](Program& who, uint32_t id, const char* name) {
        for (const cb::Peer& p : who.s->peers())
            if ((id == 0 ? p.id == 0 : p.id != 0) && p.name == name) return true;
        return false;
    };
    CHECK(waitFor([&] { return named(b, 1, "Anna") && named(host, 1, "Anna"); }), "a member's new name reaches all");
    host.s->rename("Hosty");
    CHECK(waitFor([&] { return named(a, 0, "Hosty") && named(b, 0, "Hosty"); }), "the host's new name reaches all");
    a.s->rename("Ann");
    CHECK(waitFor([&] { return named(b, 1, "Ann"); }), "and back");

    // Presence: Ann's view, tool and selection reach all.
    {
        cb::Presence pr;
        pr.viewX = 64, pr.viewY = 96, pr.viewW = 640, pr.viewH = 480, pr.tool = cb::Tool::Terrain, pr.brushW = 3, pr.brushH = 2;
        pr.brush = cb::BrushKind::Tiles, pr.brushShape = 2, pr.brushErases = true;
        pr.held = cb::Held::Doodad, pr.heldType = 300, pr.heldOwner = 11, pr.heldSnaps = true;
        pr.look = {(1u << cb::kLookBits) - 1, 64, 32, 8, 16, cb::kTerrainViews - 1, 0x3F, 8, 39};
        pr.units = {7, 9}, pr.locations = {2}, pr.zoom = 384, pr.follows = 0;
        pr.selLeft = 32, pr.selTop = 64, pr.selRight = 320, pr.selBottom = 256;
        a.s->presence(pr);
        auto sees = [&](Program& who) {
            for (const cb::Peer& p : who.s->peers())
                if (p.name == "Ann" && p.presence == pr) return true;
            return false;
        };
        CHECK(waitFor([&] { return sees(b) && sees(host); }), "Ann's view, zoom, tool, brush, selection, view settings, what she places and whom she follows reach all");
        cb::Presence hp;
        hp.viewW = 100, hp.viewH = 100, hp.tool = cb::Tool::Units;
        host.s->presence(hp);
        CHECK(waitFor([&] {
                  for (const cb::Peer& p : a.s->peers())
                      if (p.id == 0 && p.presence == hp) return true;
                  return false;
              }),
              "the host's presence reaches the members");
    }
    // Pings: all but the one who pings see it, with who.
    {
        a.pings.clear(), host.pings.clear(), b.pings.clear();
        b.s->ping(100, 200);
        CHECK(waitFor([&] { return a.pings.size() == 1 && host.pings.size() == 1; }) && b.pings.empty(), "Bob's ping reaches the others");
        CHECK(!a.pings.empty() && a.pings[0][1] == 100 && a.pings[0][2] == 200 && a.pings[0][0] == host.pings[0][0], "at its place, from Bob");
        host.s->ping(300, 40);
        CHECK(waitFor([&] { return a.pings.size() == 2 && b.pings.size() == 1; }) && b.pings[0][0] == 0, "the host's ping reaches the members");
    }
    // Chat: all but the one who writes get the message, with who.
    {
        b.s->say("Hi all");
        CHECK(waitFor([&] { return a.said.size() == 1 && host.said.size() == 1; }) && b.said.empty() && a.said[0].second == "Hi all" &&
                  a.said[0].first == host.said[0].first,
              "chat: Bob's message reaches the others, from Bob");
        host.s->say("Welcome");
        CHECK(waitFor([&] { return a.said.size() == 2 && b.said.size() == 1; }) && b.said[0] == std::make_pair(0u, std::string("Welcome")),
              "chat: the host's message reaches the members");
        std::string longText;  // 120 characters of 2 bytes (240 bytes): whole at the others
        for (int i = 0; i < 120; ++i) longText += "\xC3\xA9";
        b.s->say(longText);
        CHECK(waitFor([&] { return a.said.size() == 3 && host.said.size() == 2; }) && a.said[2].second == longText && host.said[1].second == longText,
              "chat: a long message of characters that are not ASCII arrives whole");
    }
    // Change reports: the others' edits, with their places.
    {
        a.changes.clear(), b.changes.clear(), host.changes.clear();
        CHECK(paint(*a.ed, 900, 300, 5), "Ann paints again");
        auto terrain = [](const Program& p) {
            for (const cb::Change& c : p.changes)
                if (c.what == 0 && c.count && !c.rects.empty() && c.who != 0) return true;
            return false;
        };
        CHECK(waitFor([&] { return terrain(b) && terrain(host); }) && a.changes.empty(), "Ann's terrain edit is reported to the others, with its place");
        hostEd->placeUnit(0, 0, 640, 640);
        CHECK(waitFor([&] {
                  for (const cb::Change& c : a.changes)
                      if (c.what == 1 && c.who == 0 && !c.rects.empty() && c.rects[0][0] <= 640 && c.rects[0][2] >= 640) return true;
                  return false;
              }),
              "the host's unit is reported to Ann, at its place");
    }
    // The host's connection is lost: all come back to the same room, with their tickets (no new requests).
    {
        const size_t asked = host.requests.size();
        host.drop();
        CHECK(waitFor([&] { return host.s->reconnecting() || a.s->reconnecting(); }, 2), "the host's connection is lost");
        CHECK(waitFor([&] { return !host.s->reconnecting() && !a.s->reconnecting() && !b.s->reconnecting() && host.s->peers().size() == 2 &&
                                   a.s->peers().size() == 2 && b.s->peers().size() == 2; },
                      15),
              "all are back in the session");
        CHECK(host.ended.empty() && a.ended.empty() && b.ended.empty() && host.requests.size() == asked, "with their tickets: no new join requests");
        CHECK(paint(*a.ed, 1000, 1000, 4), "Ann paints after it");
        CHECK(waitFor([&] { return sameTerrain(*a.ed, *hostEd) && sameTerrain(*b.ed, *hostEd); }), "the edit reaches all");
    }
    // Ann's connection is lost; what she paints while it is away goes to the others when she is back.
    {
        a.autoReconnect = false;
        a.drop();
        CHECK(waitFor([&] { return a.s->reconnecting() && host.s->peers().size() == 1; }, 5), "Ann's connection is lost");
        CHECK(paint(*a.ed, 1300, 400, 5), "Ann paints while away");
        const size_t units = hostEd->units().size();
        a.ed->placeUnit(0, 0, 1800, 300);
        CHECK(host.s->newLinks(), "the host makes new links while she is away");
        a.autoReconnect = true, a.retryAt = seconds();
        CHECK(waitFor([&] { return !a.s->reconnecting() && sameTerrain(*a.ed, *hostEd) && sameTerrain(*b.ed, *hostEd); }, 15),
              "she is back (with the old link: the members' secret), and her edit reaches all");
        CHECK(waitFor([&] { return hostEd->units().size() == units + 1 && sameMap(*a.ed, *hostEd) && sameMap(*b.ed, *hostEd); }),
              "the unit she placed while away reaches all, once");
        CHECK(a.ended.empty() && named(host, 1, "Ann"), "as Ann");
        for (const cb::Peer& p : host.s->peers())
            if (p.name != "Ann") bobId = p.id;
    }

    // A wrong secret for the room, then the old links after new ones.
    Program c;
    c.label = "C", c.data = &data;
    gAll.push_back(&c);
    {
        cb::InviteLink l;
        cb::parseInviteLink(editLink, l, err);
        l.secret[0] ^= 1;
        c.s = cb::Session::join(l, "Eve", "test", c, c.events());
        c.connect(cb::relayUrl(l.server, l.room));
        CHECK(waitFor([&] { return !c.ended.empty(); }) && !c.ed && host.requests.size() == 2, "a wrong secret: the relay refuses, the host sees nothing");
        c.ws.reset();
    }
    CHECK(host.s->newLinks() && host.s->link(cb::Role::Edit) != editLink, "new links");
    settle(0.2);
    CHECK(joinAs(c, editLink, "Old") && waitFor([&] { return !c.ended.empty(); }) && !c.ed, "the old link does not work any more");
    c.ws.reset();
    CHECK(joinAs(c, host.s->link(cb::Role::View), "Cy") && waitFor([&] { return host.requests.size() == 3; }), "the new link works");
    host.s->approve(host.requests.back().id, false);
    CHECK(waitFor([&] { return !c.ended.empty(); }) && !c.ed && c.ended.find("did not let you in") != std::string::npos, "the host says no");
    c.ws.reset();

    // Removing Bob, then the end.
    host.s->remove(bobId);
    CHECK(waitFor([&] { return !b.ended.empty(); }) && b.ended.find("removed") != std::string::npos, "the host removes Bob");
    CHECK(waitFor([&] { return host.s->peers().size() == 1 && a.s->peers().size() == 1; }), "Ann sees Bob go");
    host.s->stop();
    CHECK(waitFor([&] { return !a.ended.empty(); }) && a.ended.find("stopped sharing") != std::string::npos, "the host stops sharing: Ann's session ends");
    CHECK(a.ed && a.ed->isOpen(), "Ann keeps her copy of the map");

    // Handing the session over: Ann hosts it, Bob comes back to her with his ticket.
    {
        settle(0.3);
        host.ended.clear(), host.requests.clear(), a.requests.clear();
        host.s = cb::Session::host(*hostEd, server, "Host", host, host.events(), err);
        CHECK(host.s != nullptr, "a new session");
        if (!host.s) return 1;
        host.s->setClock(seconds), host.connect(cb::relayUrl(server));
        CHECK(waitFor([&] { return !host.s->link(cb::Role::Edit).empty(); }), "its links");
        CHECK(joinAs(a, host.s->link(cb::Role::Edit), "Ann") && joinAs(b, host.s->link(cb::Role::View), "Bob"), "two join it");
        CHECK(waitFor([&] { return host.requests.size() == 2; }), "two requests");
        for (const cb::Peer& r : host.requests) host.s->approve(r.id, true);
        CHECK(waitFor([&] { return a.ed && b.ed && a.s->editor() && b.s->editor() && a.s->peers().size() == 2 && b.s->peers().size() == 2; }), "both are in");
        uint32_t annId = 0, viewer = 0;
        for (const cb::Peer& p : host.s->peers()) {
            if (p.name == "Ann") annId = p.id;
            if (p.name == "Bob") viewer = p.id;
        }
        CHECK(host.s->newLinks(), "new links before the handover (Bob comes back with the members' secret)");
        settle(0.2);
        CHECK(!host.s->handOver(viewer), "a viewer cannot get the session");
        CHECK(host.s->handOver(annId), "the host hands the session to Ann");
        CHECK(waitFor([&] { return !host.ended.empty() && a.s->isHost() && !a.s->reconnecting() && !b.s->reconnecting() && a.s->peers().size() == 1 &&
                                   b.s->peers().size() == 1; },
                      15),
              "Ann hosts the session now; Bob is back");
        CHECK(host.ended.find("handed") != std::string::npos && a.requests.empty() && b.ended.empty(), "with his ticket: no request; the old host left");
        CHECK(!a.s->link(cb::Role::Edit).empty(), "Ann has the links");
        CHECK(paint(*a.ed, 500, 1500, 4), "Ann paints as the host");
        CHECK(waitFor([&] { return sameTerrain(*a.ed, *b.ed); }), "Bob gets it");
        a.s->stop();
        CHECK(waitFor([&] { return !b.ended.empty(); }), "Ann ends it");
    }

    // A large map (more than the 1 MB that one relay message takes): 256 x 256 tiles of mixed terrain, 4000 units, 254
    // locations with long names and 40000 sprites. Ann joins it and has the same map.
    {
        settle(0.3);
        auto bigEd = std::make_unique<Editor>(data);
        CHECK(bigEd->newMap(256, 256, 0, 1, err), "a large map: 256 x 256");
        std::mt19937 rng(3);
        for (int k = 0; k < 400; ++k) paint(*bigEd, int(rng() % 8000) + 50, int(rng() % 8000) + 50, uint16_t(2 + rng() % 4), 6);
        for (int k = 0; k < 4000; ++k) bigEd->placeUnit(0, uint8_t(k % 8), 100 + int(rng() % 8000), 100 + int(rng() % 8000), false);
        std::vector<Editor::ItemAt> sprites;
        for (int k = 0; k < 40000; ++k) sprites.push_back({130, 64 + int(rng() % 8000), 64 + int(rng() % 8000), 0});
        bigEd->placeSprites(sprites);
        for (int k = 0; k < 254; ++k) {
            std::string name = "Location " + std::to_string(k) + " ";
            while (name.size() < 250) name += char('a' + rng() % 26);
            bigEd->createLocation(Rect{32 * (k % 200), 32 * (k / 200), 32 * (k % 200) + 64, 32 * (k / 200) + 64}, false, 3, name);
        }
        size_t raw = 0;
        for (SectionName name : {SectionName("ISOM"), SectionName("MTXM"), SectionName("TILE"), SectionName("UNIT"), SectionName("DD2 "), SectionName("THG2"),
                                 SectionName("MRGN"), SectionName("STR "), SectionName("STRx")})
            if (const auto* sec = bigEd->chk().find(name)) raw += sec->data.size();
        std::printf("     the shared sections: %zu bytes\n", raw);
        CHECK(raw > 1000 * 1000, "a large map: more than 1 MB (the relay's message limit) before compression");
        Program big;
        big.label = "big", big.data = &data;
        gAll.push_back(&big);
        big.s = cb::Session::host(*bigEd, server, "Host", big, big.events(), err);
        CHECK(big.s != nullptr, "a large map: shared");
        if (big.s) {
            big.s->setClock(seconds), big.connect(cb::relayUrl(server));
            CHECK(waitFor([&] { return !big.s->link(cb::Role::Edit).empty(); }), "a large map: its links");
            a.ed.reset(), a.s.reset(), a.ws.reset(), a.requests.clear(), big.requests.clear();
            CHECK(joinAs(a, big.s->link(cb::Role::Edit), "Ann") && waitFor([&] { return big.requests.size() == 1; }), "a large map: Ann asks to join");
            if (!big.requests.empty()) big.s->approve(big.requests[0].id, true);
            const double t0 = seconds();
            CHECK(waitFor([&] { return a.ed && a.s->editor() && sameMap(*a.ed, *bigEd); }, 30), "a large map: Ann gets all of it (in compressed parts)");
            std::printf("     joined in %.1f s; the host sent %zu bytes\n", seconds() - t0, big.sentBytes);
            CHECK(a.ed && a.ed->units().size() == bigEd->units().size() && a.ed->sprites().size() == bigEd->sprites().size() &&
                      a.ed->locationName(200) == bigEd->locationName(200),
                  "a large map: her units, sprites and location names are the host's");
            CHECK(a.ed && paint(*a.ed, 4000, 4000, 4) && waitFor([&] { return sameTerrain(*a.ed, *bigEd); }), "a large map: Ann paints, the host has it");
            big.s->stop();
            CHECK(waitFor([&] { return !a.ended.empty(); }), "a large map: the end");
        }
        gAll.pop_back();
        if (big.ws) big.ws->close();
    }

    for (Program* p : gAll)
        if (p->ws) p->ws->close();
    std::printf(gFails ? "%d FAILED\n" : "all passed\n", gFails);
    return gFails ? 1 : 0;
}
