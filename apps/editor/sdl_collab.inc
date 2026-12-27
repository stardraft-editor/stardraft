// File > Collaborative editing (a preview): the open map's terrain, units, doodads, sprites and locations edited live by
// several people. The
// host invites with a link (edit or view), accepts each request, and can change roles or remove people in the session
// window; the others join with the link. include/stardraft/collab.h has the model; tools/collab-relay the server. One
// session at a time. The socket's events go to the UI thread (shellPost); a timer reads this program's edits and
// cursor every 50 ms. A participant (not the host) has the Map workspace only, and no Map layers.

void collabFollowToggle(uint32_t id);  // (below: the top bar's circles, the pop-out)

bool collabFlashesShown();  // (below: View > Collaborators > Collaborators' changes)
namespace collabui {

namespace cb = stardraft::collab;

constexpr const wchar_t* kDefaultServer = L"https://collab.stardraft.app";  // (tools/collab-relay/worker)

struct Conn final : cb::Outbox {
    std::mutex m;
    std::deque<std::function<void()>> q;
    std::unique_ptr<stardraft::platform::WebSocket> ws;  // (last: it goes first, before the queue its threads write to)
    ~Conn() override {
        if (ws) ws->close();  // (its threads end here, while the queue is still there)
    }
    void text(const std::string& json) override {
        if (ws) ws->sendText(json);
    }
    void binary(Bytes b) override {
        if (ws) ws->sendBinary(std::move(b));
    }
    void close() override {
        if (ws) ws->close();
    }
};

std::unique_ptr<Conn> gConn;
std::unique_ptr<cb::Session> gSession;
bool gPumping = false, gEnded = false, gShowWindow = false;
std::wstring gEndWhy;
int gTimer = 0;
int gSharedKey = 0;  // the tab (Doc::key) of the session's map
draw::View* gWindowView = nullptr;

bool gPropsHold = false;  // (collabHold)
double clockNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::wstring savedName() {
    std::wstring name;
    prefs::text(L"CollabName", name);
    return name;
}
std::wstring savedServer() {
    std::wstring s;
    if (!prefs::text(L"CollabServer", s) || s.empty()) s = kDefaultServer;
    return s;
}

// The user's name in sessions (Program options > Collaboration): asked only when there is none. False: Cancel or no name.
bool askName() {
    std::wstring name = savedName();
    if (!name.empty()) return true;
    if (!shellPromptText(shellTr(L"Display name in the session"), name)) return false;
    while (!name.empty() && name.back() == L' ') name.pop_back();
    while (!name.empty() && name.front() == L' ') name.erase(name.begin());
    if (name.empty()) return false;
    prefs::setText(L"CollabName", name.substr(0, 32));
    return true;
}

// The session's map is still open in its tab (the same editor: an editor at the same address in another tab is not it).
bool editorAlive(const Editor* e) {
    if (!e || !gSharedKey) return false;
    for (size_t i = 0; i < gDocs.size(); ++i)
        if (gDocs[i].key == gSharedKey) return (int(i) == gActive ? gState.ed.get() : gDocs[i].ed.get()) == e;
    return false;
}
// The tab of the session's map is gone: the session ends (before anything uses its editor).
void checkEditor() {
    if (gSession && !gEnded && gSession->editor() && !editorAlive(gSession->editor())) gSession->editorClosed();
}
bool guestHere() {
    return gSession && !gEnded && !gSession->isHost() && gSession->editor() && gSession->editor() == gState.ed.get();
}

void finish();
void pump();
void tickTimer();
void awarenessReset();
void closePopover();
void joinProgressChanged();
void showJoinProgress();
void awarenessTick();
void chatShownCheck();
bool otherTab();

// Cursor chat (as Figma's): / on the map opens a bubble at the mouse, the text goes to the others as it is typed, Enter
// keeps it for kChatKeep seconds, Esc removes it at once.
bool gChatOpen = false;
std::string gChatText;
bool gChatSkipSlash = false;  // (the next text is the / that opened the chat)
double gChatUntil = 0;  // (Enter: the text goes at this time)
constexpr double kChatKeep = 5;
constexpr size_t kChatMax = 100;  // bytes (collab.cpp kMaxChat)
void chatSend() {
    if (gSession && !gEnded) gSession->chat(gChatText);
}
void chatClose(bool clear) {
    if (gChatOpen && gRoot)
        if (draw::Host* h = gRoot->map.host()) h->textInput(gRoot->map, false, {});
    gChatOpen = false;
    if (clear) gChatText.clear(), chatSend();
    invalidateMapView();
}

void armTimer() {
    if (gTimer || !gHost || !gSession) return;
    gTimer = gHost->timer(50, [] {
        gTimer = 0;
        tickTimer();
        armTimer();
    });
}

// The session ended (it said why): the socket and the session go after the event that ended it.
void finish() {
    if (!gEnded) return;
    gEnded = false;
    // (a guest that had the map keeps it: the end says so)
    if (gSession && !gSession->isHost() && gSession->editor() && editorAlive(gSession->editor())) {
        gEndWhy += shellTr(L" You keep your copy of the map. Save it to keep the changes.");
        gSession->editor()->setProtectedTiles({});  // (they were the host's, and the drawing areas of others)
    }
    gSession.reset();
    gConn.reset();  // (its socket's threads end first)
    gSharedKey = 0;
    awarenessReset();
    closePopover();
    chatShownCheck();
    joinProgressChanged();
    invalidateMapView();
    shellMenusChanged();
    shellStatusChanged();
    if (gRoot) gRoot->tabs.invalidate();
    sdlTriggersLockChanged();
    setMessage(gEndWhy);
    // (an end that this user did not start: a message box too, so it is not missed)
    if (gEndWhy.rfind(L"You ", 0) != 0 && gRoot) msgbox::ask(*gRoot, shellTr(L"Collaborative editing"), gEndWhy, {L"OK"}, msgbox::Icon::Info);
}

void changed() {
    invalidateMapView();
    shellMenusChanged();
    shellStatusChanged();
    if (gWindowView) gWindowView->invalidate();
    if (gRoot) gRoot->tabs.invalidate();  // (the tab's session dot)
    joinProgressChanged();
    sdlTriggersLockChanged();  // (sdl_triggers.inc: the read-only line)
}

void pump() {
    if (gPumping || !gConn) return;  // (a message box of the session's: its events wait for it)
    gPumping = true;
    checkEditor();
    Editor* shared = gSession ? gSession->editor() : nullptr;
    const uint64_t rev = shared ? shared->revision() : 0;
    std::deque<std::function<void()>> now;
    {
        std::lock_guard<std::mutex> lock(gConn->m);
        now.swap(gConn->q);
    }
    for (auto& f : now)
        if (gSession && !gEnded) f();
    if (gSession && !gEnded) gSession->setHold(gPropsHold || notesHeld()), gSession->tick();
    gPumping = false;
    if (shared && gSession && gSession->editor() == shared && editorAlive(shared) && shared->revision() != rev) {
        gState.dirty = true;  // (others' edits: the map is drawn again)
        invalidateMapView();
    }
    if (gEnded) finish();
}

void tickTimer() {
    chatShownCheck();
    if (!gSession || gEnded) return chatClose(true);
    if (otherTab()) {  // (another map's tab: the session's window and the chat line close; the session goes on)
        closePopover();
        if (gChatOpen) chatClose(false);
    }
    checkEditor();
    if (!gChatOpen && !gChatText.empty() && clockNow() > gChatUntil) chatClose(true);
    if (gChatOpen && (!gState.mouseIn || gWorkspace != Workspace::Map || gSession->editor() != gState.ed.get())) chatClose(true);
    Editor* ed = gSession && !gEnded ? gSession->editor() : nullptr;
    if (ed && gState.ed.get() == ed && gWorkspace == Workspace::Map && gState.mouseIn && gState.zoom > 0) {
        const float wx = gState.camX + float(gState.mouseX) / gState.zoom, wy = gState.camY + float(gState.mouseY) / gState.zoom;
        const bool in = wx >= 0 && wy >= 0 && wx < ed->width() * 32.0f && wy < ed->height() * 32.0f;
        gSession->cursor(int(wx), int(wy), in);
    } else if (gSession && !gEnded) {
        gSession->cursor(0, 0, false);
    }
    awarenessTick();
    sdlTriggersLockChanged();  // (another tab: the Triggers workspace's read-only line follows the open map)
    // A participant edits the map only (the preview): the Map workspace, not Map layers.
    if (guestHere() && !gState.ed->inStroke()) {
        if (gWorkspace != Workspace::Map) setWorkspace(Workspace::Map), setMessage(shellTr(L"Collaborative editing (experimental): invited users edit the map only"));
        if (gState.mode == Mode::Layers) setMode(Mode::Terrain);
    }
    pump();
}

// Each socket has a number: the events of one that a reconnect replaced do not reach the session.
std::atomic<int> gConnGen{0};
void post(int gen, std::function<void()> f) {
    if (!gConn || gen != gConnGen.load()) return;
    {
        std::lock_guard<std::mutex> lock(gConn->m);
        gConn->q.push_back([gen, f = std::move(f)] {
            if (gen == gConnGen.load()) f();
        });
    }
    shellPost(pump);
}

void connect(const std::string& url) {
    stardraft::platform::WebSocket::Handlers h;
    const int g = ++gConnGen;
    h.opened = [g] { post(g, [] { gSession->opened(); }); };
    h.text = [g](std::string t) { post(g, [t] { gSession->received(t); }); };
    h.binary = [g](std::vector<uint8_t> b) { post(g, [b] { gSession->received(Bytes(b.begin(), b.end())); }); };
    h.closed = [g](std::string why) { post(g, [why] { gSession->closed(why); }); };
    gConn->ws = stardraft::platform::WebSocket::connect(url, h);
    armTimer();
}

// The connection was lost: tries again after 1, 2, 4, 8, 8, ... seconds, for Session::kReconnectFor; then the session ends.
double gReconnectSince = 0;
int gReconnectTries = 0;
bool gReconnectTimer = false;  // (one try at a time)
void reconnectLater() {
    if (!gSession || gEnded || !gHost || gReconnectTimer) return;
    if (!gReconnectSince) gReconnectSince = clockNow(), gReconnectTries = 0;
    if (clockNow() - gReconnectSince > cb::Session::kReconnectFor) {
        gSession->reconnectFailed();
        return shellPost(pump);
    }
    const int ms = 1000 * std::min(8, 1 << std::min(gReconnectTries, 3));
    ++gReconnectTries;
    gReconnectTimer = true;
    gHost->timer(ms, [] {
        gReconnectTimer = false;
        if (!gSession || gEnded || !gSession->reconnecting() || !gConn) return;
        ++gConnGen;  // (the old socket's last events are not this connection's)
        gConn->ws.reset();
        {
            std::lock_guard<std::mutex> lock(gConn->m);
            gConn->q.clear();
        }
        connect(gSession->reconnectUrl());
    });
}

std::wstring roleText(cb::Role r) { return r == cb::Role::Edit ? shellTr(L"edit") : shellTr(L"view"); }

void showWindow();
void closePopover();
void addChange(const cb::Change& c);
void addPing(uint32_t who, int x, int y);
void addChatLine(uint32_t who, const std::string& text);
void chatShownCheck();
bool gAutoAccept = false;  // host: people with a link come in without the question (the session window; this session only)

cb::Session::Events events() {
    cb::Session::Events ev;
    ev.status = [](const std::string& t) {
        setMessage(widen(t));
        changed();
    };
    ev.ended = [](const std::string& why) {
        gEnded = true;
        gEndWhy = trMessage(why);
    };
    ev.peersChanged = [] { changed(); };
    ev.connection = [](bool lost) {
        if (lost) reconnectLater();
        else gReconnectSince = 0, gReconnectTries = 0;
        changed();
    };
    ev.changed = [](const cb::Change& c) { addChange(c); };
    ev.ping = [](uint32_t who, int x, int y) { addPing(who, x, y); };
    ev.said = [](uint32_t who, const std::string& text) { addChatLine(who, text); };
    ev.becameHost = [] {
        ++gConnGen;  // (the member's socket: its close is not the new host's)
        gAutoAccept = false;
        changed();
    };
    ev.linksChanged = [] {
        changed();
        if (gShowWindow) gShowWindow = false, shellPost(showWindow);
    };
    ev.joinRequest = [](const cb::Peer& p) {
        const uint32_t id = p.id;
        if (gAutoAccept) {  // (the host lets people with a link in without asking: the session window's option)
            shellPost([id] {
                if (gSession && !gEnded) gSession->approve(id, true);
                shellPost(pump);
            });
            return;
        }
        const std::wstring text = widen(p.name) + (p.role == cb::Role::Edit ? shellTr(L" requests edit access.") : shellTr(L" requests view access."));
        shellPost([id, text] {
            if (!gSession || !gRoot) return;
            const int k = msgbox::ask(*gRoot, shellTr(L"Join request"), text, {shellTr(L"Accept"), shellTr(L"Decline")}, msgbox::Icon::Question);
            if (gSession && !gEnded) gSession->approve(id, k == 0);
            shellPost(pump);
        });
    };
    ev.welcome = [](const cb::Terrain& t, const std::string& hostName, cb::Role) {
        // The game data of the host's map, by its mod (set when the host shares its tab): the game's, or Cosmonarchy BW's
        // (core/cmbw.inc). A mod this program does not have: it says so.
        const std::string mod = gSession ? gSession->mod() : std::string();
        auto refuse = [](const std::wstring& why) {
            shellPost([why] { shellErrorBox(why, shellTr(L"Could not join the session")); });
            return false;
        };
        const GameData* data = &gState.data;
        if (mod == "cmbw") {
            std::string err;
            if (!cmbwInstalled() || !(data = cmbwGameData(err)))
                return refuse(shellTr(L"The shared map is a Cosmonarchy BW map. Install Cosmonarchy BW, or select its folder in Options > Program options > Plugins."));
        } else if (!mod.empty()) {
            return refuse(shellTr(L"The shared map is of a mod that this version of StarDraft does not have. Update StarDraft."));
        } else if (!gDataOk) {
            return refuse(shellTr(L"No StarCraft game files found. Select the StarCraft folder on the start page (Browse)."));
        }
        auto ed = std::make_unique<Editor>(*data);
        std::string err;
        if (!ed->newMap(t.width, t.height, uint16_t(t.era & 7), 1, err)) return false;
        if (!t.hasTile) ed->editTerrainSections([](Chk& c) { c.remove("TILE"); });
        Editor* raw = ed.get();
        addDocument(std::move(ed), false);
        gSharedKey = activeDocKey();
        gSession->setEditor(raw);
        if (!gSession || !gSession->editor()) return false;
        fitMap();
        updateTitle();
        setWorkspace(Workspace::Map);
        setMode(Mode::Terrain);
        setMessage(shellTr(L"Joined the session of ") + widen(hostName));
        return true;
    };
    return ev;
}

// --- Commands ------------------------------------------------------------------------------------------------------------

void copyLink(cb::Role r) {
    if (!gSession) return;
    const std::string link = gSession->link(r);
    if (link.empty()) return setMessage(shellTr(L"The invite links are not ready yet"));
    shellSetClipboardText(link);
    setMessage(r == cb::Role::Edit ? shellTr(L"Copied the edit invite link") : shellTr(L"Copied the view invite link"));
}

void newLinks() {
    if (!gSession || !gRoot) return;
    if (msgbox::ask(*gRoot, shellTr(L"Reset invite links"), shellTr(L"Reset the invite links? The old links stop working. The people in the session stay."),
                    {shellTr(L"Make new links"), shellTr(L"Cancel")}, msgbox::Icon::Question) == 0 &&
        gSession && !gEnded && gSession->newLinks())
        setMessage(shellTr(L"Reset invite links"));
}

void endSession() {
    if (!gSession || gEnded) return;
    if (gSession->isHost() && gRoot) {
        size_t in = 0;
        for (const cb::Peer& p : gSession->peers()) in += p.approved;
        if (in && msgbox::ask(*gRoot, shellTr(L"End session"), shellTr(L"End the session for all participants?"), {shellTr(L"End session"), shellTr(L"Cancel")},
                              msgbox::Icon::Question) != 0)
            return;
    }
    if (gSession && !gEnded) gSession->stop();
    if (gEnded) finish();
}

// Invite: the open map's session starts (with the server), then the session window shows the links.
void invite() {
    if (gSession) return showWindow();
    if (!docOpen() || !gState.ed) return;
    if (gState.ed->isProtectedMap()) return setMessage(L"The map is protected: it cannot be shared");  // (the guests would get its data)
    if (!tabMod().empty()) return setMessage(shellTr(L"A map with a mod cannot be shared"));  // (the guests do not have the mod)
    if (!stardraft::platform::webSocketsAvailable())
        return shellErrorBox(shellTr(L"Collaborative editing is not available on this system yet."), shellTr(L"Could not start the session"));
    if (!askName()) return;
    const std::wstring server = savedServer();
    std::string err, normalized;
    if (!cb::normalizeServer(narrow(server), normalized, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not start the session"));
    auto conn = std::make_unique<Conn>();
    auto s = cb::Session::host(*gState.ed, normalized, narrow(savedName()), *conn, events(), err);
    if (s) s->setMod(cmbwMode() ? "cmbw" : "");  // (the members open the map with its mod's data)
    if (!s) return shellErrorBox(trMessage(err), shellTr(L"Could not start the session"));
    s->setClock(clockNow);
    s->setVersion(narrow(shellVersion()));  // (a member of another protocol is told which version to use)
    gConn = std::move(conn);
    gSession = std::move(s);
    gSharedKey = activeDocKey();
    gShowWindow = true;
    setMessage(shellTr(L"Connecting to ") + widen(normalized) + L"\x2026");
    connect(cb::relayUrl(normalized));
    changed();
}

// An invite link (pasted, or from the stardraft:// handler): the join starts at once (the host accepts it or not).
void join(const std::string& text) {
    cb::InviteLink link;
    std::string err;
    if (!cb::parseInviteLink(text, link, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not join the session"));
    if (gSession)
        return shellErrorBox(gSession->isHost() ? shellTr(L"This program hosts a session, so it cannot join one. An invite link opens the StarDraft that runs "
                                                          L"first. To try a session on one computer, paste the link in the other program: File > "
                                                          L"Collaborative editing > Join session.")
                                                : shellTr(L"A session is open. Leave it first."),
                             shellTr(L"Could not join the session"));
    if (!stardraft::platform::webSocketsAvailable())
        return shellErrorBox(shellTr(L"Collaborative editing is not available on this system yet."), shellTr(L"Could not join the session"));
    if (!shellMapsReady())
        return shellErrorBox(shellTr(L"No StarCraft game files found. Select the StarCraft folder on the start page (Browse)."), shellTr(L"Could not join the session"));
    if (!gRoot) return;
    if (!askName()) return;
    auto conn = std::make_unique<Conn>();
    auto s = cb::Session::join(link, narrow(savedName()), narrow(shellVersion()), *conn, events());
    s->setClock(clockNow);
    gConn = std::move(conn);
    gSession = std::move(s);
    setMessage(shellTr(L"Connecting to ") + widen(link.server) + L"\x2026");
    connect(cb::relayUrl(link.server, link.room));
    changed();
    shellPost(showJoinProgress);
}

// --- Joining: the steps, until the map opens ------------------------------------------------------------------------------
// A box with the steps of a join (connect, the host's answer, the map) and Cancel. It closes when
// the map opens or the join ends.
struct JoinView final : draw::View {
    void paint(draw::Canvas& c) override {
        const int w = width(), rowH = scale(26);
        c.fill({0, 0, w, height()}, kBg);
        if (!gSession) return;
        const std::string code = gSession->safetyCode();
        const bool map = gSession->editor() != nullptr, keyed = !code.empty();
        const int step = map ? 3 : keyed ? 1 : 0;
        const std::wstring names[3] = {shellTr(L"Connect to server"), shellTr(L"Wait for the host to let you in"), shellTr(L"Get the map")};
        int y = 0;
        for (int i = 0; i < 3; ++i) {
            const bool done = i < step, now = i == step;
            const draw::Rect mark{0, y + scale(6), scale(14), y + scale(20)};
            if (done) c.ellipse(mark, kGood, kGood);
            else if (now) c.ring(mark, kAccentBright, std::max(1, scale(2)));
            else c.ring(mark, kBorder);
            c.text({scale(24), y, w, y + rowH}, names[i], done ? kDim : now ? kText : kFaint, draw::kMiddle);
            y += rowH;
        }
    }
};
JoinView gJoinView;
stardraft::kit::Dialog* gJoinDlg = nullptr;

void showJoinProgress() {
    if (!gSession || gEnded || gSession->editor() || !gRoot || gJoinDlg) return;
    stardraft::kit::Dialog dlg;
    dlg.setContent(gJoinView);
    dlg.setButtons({{shellTr(L"Cancel"), 1, false, true}});
    gJoinDlg = &dlg;
    const int r = dlg.run(*gRoot, shellTr(L"Joining the session"), draw::Point{scale(420), scale(170)});
    gJoinDlg = nullptr;
    // (Cancel before the map came; a host that does not wait, a snapshot's, returns at once: no answer then)
    if (r == 1 && dlg.closed() && gSession && !gEnded && !gSession->editor()) {
        gSession->stop();
        shellPost(pump);
    }
}
// (changed(): the steps again; the map came or the join ended: the box closes)
void joinProgressChanged() {
    if (!gJoinDlg) return;
    gJoinView.invalidate();
    if (!gSession || gEnded || gSession->editor()) gJoinDlg->close(0);
}

void joinPrompt() {
    std::wstring text = widen(shellClipboardText());
    if (text.find(L"/j/") == std::wstring::npos || text.size() > 400) text.clear();  // (a link on the clipboard: there at first)
    if (!shellPromptText(shellTr(L"Invite link"), text) || text.empty()) return;
    join(narrow(text));
}

void serverAddress() { showOptionsTab(L"Collaboration"), showOptionsSdl(); }

// --- The session window ------------------------------------------------------------------------------------------------
// The session's state, the invite links (host), the participants (host: their role and Remove), End or Leave. It is
// drawn again as the session changes.
constexpr uint32_t kColors[8] = {0x3FD45A, 0x3D8BE8, 0xE8A33D, 0xC24BD6, 0xE85A3D, 0x1FB5C2, 0xD6C21F, 0x8C6CF0};
draw::Color personColor(const cb::Peer& p) {
    const uint32_t rgb = kColors[(p.id == 0 ? 0 : p.color) & 7];
    return draw::rgb(uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb));
}

// --- Awareness: pings, the others' edits (a flash and the activity list), following, the others' selections ----------------
const cb::Peer* findPeer(uint32_t id) {
    if (!gSession) return nullptr;
    for (const cb::Peer& p : gSession->peers())
        if (p.id == id) return &p;
    return nullptr;
}
draw::Color darker(draw::Color c) { return draw::rgb(uint8_t(GetRValue(c) / 3), uint8_t(GetGValue(c) / 3), uint8_t(GetBValue(c) / 3)); }
std::wstring initialOf(const std::string& name) {
    const std::wstring w = widen(name);
    return w.empty() ? L"?" : std::wstring(1, wchar_t(std::towupper(w[0])));
}

struct PingMark {
    uint32_t who = 0;
    int x = 0, y = 0;
    double at = 0;
};
std::vector<PingMark> gPings;
constexpr double kPingFor = 4;
// The ping's picture is the game's minimap ping (measured in its frames): four sets of bars close in on the place, then a
// square blinks there. The game's square goes after the blink; here it stays for kPingFor, so that nobody misses it.
constexpr double kPingFrame = 0.042;                                           // seconds (a game frame at the Fastest speed)
constexpr int kPingBars[] = {41, 37, 33, 29, 25, 21, 17, 13, 9, 3, 0, -2};     // from the square to the bars, for each frame
constexpr int kPingBlinks = 7;                                                 // frames: bright, dim, bright, ...
constexpr int kPingSide = 18, kPingLine = 2;                                   // the square, in the game's pixels
constexpr bool pingMoves(double t) { return t < kPingFrame * (std::size(kPingBars) + kPingBlinks); }
// Draws the ping with its place at x, y, `t` seconds after it was made; `u`: the pixels of one of the game's pixels.
void paintPing(draw::Canvas& c, int x, int y, int u, double t, draw::Color col) {
    auto dimmed = [](int v) { return uint8_t((v * 3 + 55 * 2) / 5); };  // (the game's second green: darker and grayer)
    const draw::Color dim = draw::rgb(dimmed(GetRValue(col)), dimmed(GetGValue(col)), dimmed(GetBValue(col)));
    const int frame = std::max(0, int(t / kPingFrame)), closing = int(std::size(kPingBars));
    const int side = kPingSide * u, l = x - side / 2, top = y - side / 2, r = l + side, b = top + side;
    if (frame >= closing) {
        const int blink = frame - closing;
        c.frame({l, top, r, b}, blink < kPingBlinks && blink % 2 ? dim : col, kPingLine * u);
        return;
    }
    // Each side has a bright bar next to the square, a dim line on it, and a dim line after a gap.
    auto bars = [&](int from, int to, draw::Color k) {
        from = (from + kPingBars[frame]) * u, to = (to + kPingBars[frame]) * u;
        c.fill({l - to, top, l - from, b}, k);
        c.fill({r + from, top, r + to, b}, k);
        c.fill({l, top - to, r, top - from}, k);
        c.fill({l, b + from, r, b + to}, k);
    };
    bars(8, 10, dim), bars(4, 6, dim), bars(0, 4, col);
}
struct Flash {
    std::vector<std::array<int, 4>> rects;
    draw::Color color = 0;
    double at = 0;
};
std::vector<Flash> gFlashes;
constexpr double kFlashFor = 1.2;
bool gFlashesOn = true;  // View > Collaborators > Collaborators' changes (prefs CollabFlashes)
struct Activity {
    uint32_t who = 0;
    std::wstring name;
    draw::Color color = 0;
    uint8_t what = 0;
    uint32_t count = 0;
    int x = 0, y = 0;  // where (map pixels)
    double at = 0;
};
std::deque<Activity> gActivity;  // the newest first
int64_t gFollow = -1;            // the person whose view this user follows (-1: none)
float gFollowCamX = -1e9f, gFollowCamY = -1e9f, gFollowZoom = -1, gFollowCx = -1, gFollowCy = -1;
struct Chip {  // an arrow at the map's edge to a person or a ping out of the view (a click goes there)
    draw::Rect r;
    int x = 0, y = 0;
};
std::vector<Chip> gChips;
std::string gSoftLockSaid;
void followedLook();
bool gMinimapOthers = true;  // View > Collaborators on the minimap (prefs CollabMinimap)

void minimapChanged() {
    if (gRoot) gRoot->minimap.invalidate();
}
// The session ended: all of it goes.
void awarenessReset() {
    gPings.clear(), gFlashes.clear(), gActivity.clear(), gChips.clear(), gSoftLockSaid.clear();
    gFollow = -1, gAutoAccept = false, gReconnectSince = 0, gReconnectTries = 0;
    gOthersTools = {};
    lookGiveBack();
    minimapChanged();
}

// The text of an activity: "changed 24 tiles", "changed a unit".
std::wstring activityText(const Activity& a) {
    static const wchar_t* const kOne[] = {L"a tile", L"a unit", L"a doodad", L"a sprite", L"a location", L"a note"};
    static const wchar_t* const kMany[] = {L" tiles", L" units", L" doodads", L" sprites", L" locations", L" notes"};
    const int k = a.what == 1 + cb::oNotes ? 5 : std::min<int>(a.what, 4);
    return a.count == 1 ? shellTr(L"changed ") + shellTr(kOne[k]) : shellTr(L"changed ") + std::to_wstring(a.count) + shellTr(kMany[k]);
}

void addChange(const cb::Change& c) {
    const cb::Peer* p = findPeer(c.who);
    if (!p) return;
    const double now = clockNow();
    const draw::Color col = personColor(*p);
    if (!c.rects.empty() && ::collabFlashesShown()) {
        gFlashes.push_back({c.rects, col, now});
        if (gFlashes.size() > 64) gFlashes.erase(gFlashes.begin());
        invalidateMapView();
    }
    int x = 0, y = 0;
    if (!c.rects.empty()) x = (c.rects[0][0] + c.rects[0][2]) / 2, y = (c.rects[0][1] + c.rects[0][3]) / 2;
    // (one person's edits of one kind in a row are one line: a stroke sends many)
    if (!gActivity.empty() && gActivity.front().who == c.who && gActivity.front().what == c.what && now - gActivity.front().at < 5) {
        Activity& a = gActivity.front();
        a.count += c.count, a.at = now, a.name = widen(p->name), a.color = col;
        if (!c.rects.empty()) a.x = x, a.y = y;
    } else {
        gActivity.push_front({c.who, widen(p->name), col, c.what, c.count, x, y, now});
        if (gActivity.size() > 30) gActivity.pop_back();
    }
    if (gWindowView) gWindowView->invalidate();
}

void addPing(uint32_t who, int x, int y) {
    // (the same person at the same place again: the new ping takes the place of the old one, whose square would stay)
    std::erase_if(gPings, [&](const PingMark& m) { return m.who == who && std::abs(m.x - x) < 64 && std::abs(m.y - y) < 64; });
    gPings.push_back({who, x, y, clockNow()});
    if (gPings.size() > 16) gPings.erase(gPings.begin());
    invalidateMapView();
    minimapChanged();
}

// The camera to a map point (its middle there), as a jump; the zoom stays.
void centerOn(float x, float y) {
    int vw = 0, vh = 0;
    shellViewSize(vw, vh);
    if (!gState.ed || gState.zoom <= 0 || vw <= 0) return;
    mapViewGlideTo(gState, gState.zoom, x, y);
    gState.dirty = true;
    invalidateMapView();
    minimapChanged();
}

void follow(int64_t id) {
    gFollow = id;
    gFollowCamX = gFollowCamY = -1e9f, gFollowZoom = -1, gFollowCx = gFollowCy = -1;
    const cb::Peer* p = id >= 0 ? findPeer(uint32_t(id)) : nullptr;
    setMessage(p ? shellTr(L"Following ") + widen(p->name) + shellTr(L". Move the map to stop.") : shellTr(L"Stopped following"));
    followedLook();
    changed();
}
// The person `id` follows this user, also through others (then nobody of them leads: each would go after the next).
bool followsMe(uint32_t id) {
    for (size_t n = 0; n <= gSession->peers().size(); ++n) {
        const cb::Peer* p = findPeer(id);
        if (!p || p->presence.follows == cb::kNobody) return false;
        if ((id = p->presence.follows) == gSession->selfId()) return true;
    }
    return false;  // (they go round without this user)
}

// The view settings of core/view_look.inc in a message and back.
static_assert(cb::kLookBits == kLookSwitches && cb::kTerrainViews == int(TerrainFlagsView::SightHeight) + 1 && cb::kRangeBits == kRangeKindCount);
cb::Look lookOut(const std::vector<int>& v) {
    cb::Look l;
    for (size_t i = 0; i < kLookSwitches; ++i) l.shows |= uint32_t(v[i] != 0) << i;
    const int* n = v.data() + kLookSwitches;
    l.gridW = uint16_t(n[0]), l.gridH = uint16_t(n[1]), l.gridX = uint16_t(n[2]), l.gridY = uint16_t(n[3]);
    l.terrainView = uint8_t(n[4]), l.ranges = uint8_t(n[5]), l.fogPlayer = uint8_t(n[6] + 1), l.pathingUnit = n[7] < 0 ? uint16_t(0xFFFF) : uint16_t(n[7]);
    return l;
}
std::vector<int> lookIn(const cb::Look& l) {
    std::vector<int> v;
    for (size_t i = 0; i < kLookSwitches; ++i) v.push_back(int(l.shows >> i & 1));
    for (int n : {int(l.gridW), int(l.gridH), int(l.gridX), int(l.gridY), int(l.terrainView), int(l.ranges), int(l.fogPlayer) - 1,
                  l.pathingUnit == 0xFFFF ? -1 : int(l.pathingUnit)})
        v.push_back(n);
    return v;
}
// The map has the view settings of the person whom this user follows, or this user's own again: at the end, in another
// workspace or tab, and while the two follow each other.
void followedLook() {
    const bool here = gFollow >= 0 && gSession && !gEnded && gSession->editor() && gState.ed.get() == gSession->editor() && gWorkspace == Workspace::Map;
    const cb::Peer* p = here ? findPeer(uint32_t(gFollow)) : nullptr;
    if (p && p->presence.look.gridW && !followsMe(p->id)) lookBorrow(lookIn(p->presence.look));
    else lookGiveBack();
}

// This user's brush, and what a click would place, for the others.
void toolOut(cb::Presence& pr) {
    const AppState& app = gState;
    const int tool = currentTool();
    auto brush = [&](cb::BrushKind kind, float w, float h, Brush::Shape shape, bool erases) {
        pr.brush = kind, pr.brushShape = uint8_t(shape), pr.brushErases = erases;
        pr.brushW = uint16_t(std::clamp<long>(std::lround(w), 1, cb::kMaxBrush)), pr.brushH = uint16_t(std::clamp<long>(std::lround(h), 1, cb::kMaxBrush));
    };
    if (app.pasting || app.pastingItems || app.terrainPasting) return;
    if (objectSprayOn() || objectEraseOn()) return brush(cb::BrushKind::Circle, app.brushSize, app.brushSize, Brush::Circle, objectEraseOn());
    if (app.mode == Mode::Terrain) {
        const bool painted = tool == TBrush || tool == TSpray || tool == TJumble || tool == TErase || isStrokeShape(tool) || tool == TRamp || tool == TBridge ||
                             isRemixTool(tool) || tool == TMeasure || (isFogTool(tool) && gFogTool.shape == 0);
        if (!painted) return;
        if (app.terrainRect && tilesStampAtMouse()) return brush(cb::BrushKind::Tiles, float(gTiles->stampW), float(gTiles->stampH), Brush::Square, false);
        const bool tiles = app.terrainRect || isFogTool(tool) || tool == TMeasure;
        return brush(tiles ? cb::BrushKind::Tiles : cb::BrushKind::Isometric, app.brushSize, brushHeightOf(app), app.brushShape, tool == TErase);
    }
    if (app.palette < 0 || objectFillOn()) return;
    pr.heldOwner = uint8_t(std::clamp(app.playerOwner, 0, 11));
    if (app.mode == Mode::Units && size_t(app.palette) < app.ed->unitTypes().size()) {
        pr.held = cb::Held::Unit, pr.heldType = uint16_t(app.palette), pr.heldSnaps = placeUnitsSnap(app), pr.heldSnapsToTiles = app.snapBuildings;
        if (!(app.ed->unitTypes()[pr.heldType].availability & UnitAvail::NonNeutral)) pr.heldOwner = 11;  // (as a click places it)
    } else if (app.mode == Mode::Doodads) {
        pr.held = cb::Held::Doodad, pr.heldType = uint16_t(app.palette);
    } else if (app.mode == Mode::Sprites) {
        pr.held = isUnitSpriteValue(app.palette) ? cb::Held::UnitSprite : cb::Held::Sprite;
        pr.heldType = spriteValueId(app.palette), pr.heldSnaps = placeSpritesSnap(app);
    }
}
// A person's brush for the map (core/others_tools.inc); of the followed one also what they hold.
OthersTool toolIn(const cb::Peer& p, float x, float y) {
    const cb::Presence& pr = p.presence;
    OthersTool t;
    t.x = x, t.y = y, t.rgba = rgbaOf(personColor(p), 0xF0);
    t.brush = OthersTool::Brush(pr.brush), t.size = {Brush::Shape(pr.brushShape), float(pr.brushW), float(pr.brushH)};
    if (gFollow != int64_t(p.id)) return t;
    if (pr.brushErases) t.rgba = kOutlineErase;  // (red, as that person sees it)
    t.held = OthersTool::Held(pr.held), t.type = pr.heldType, t.owner = pr.heldOwner, t.snaps = pr.heldSnaps, t.snapsToTiles = pr.heldSnapsToTiles;
    return t;
}

// Each timer tick: this user's presence (view, tool, selection); following; a note when another person has the same
// unit or location selected.
void awarenessTick() {
    followedLook();
    Editor* ed = gSession && !gEnded ? gSession->editor() : nullptr;
    if (!ed) return;
    const double now = clockNow();
    if (std::erase_if(gPings, [&](const PingMark& m) { return now - m.at > kPingFor; })) invalidateMapView(), minimapChanged();
    std::erase_if(gFlashes, [&](const Flash& f) { return now - f.at > kFlashFor; });
    if (gState.ed.get() != ed || gWorkspace != Workspace::Map) return;
    int vw = 0, vh = 0;
    shellViewSize(vw, vh);
    cb::Presence pr;
    if (gState.zoom > 0 && vw > 0 && vh > 0)
        pr.viewX = int(gState.camX), pr.viewY = int(gState.camY), pr.viewW = int(float(vw) / gState.zoom), pr.viewH = int(float(vh) / gState.zoom),
        pr.zoom = uint16_t(std::clamp<long>(std::lround(gState.zoom * 256), 1, 65535));
    pr.follows = gFollow >= 0 ? uint32_t(gFollow) : cb::kNobody;
    if (gState.mode == Mode::Terrain && gState.hasTerrainSel && gState.terrainSel.right > gState.terrainSel.left && gState.terrainSel.bottom > gState.terrainSel.top)
        pr.selLeft = gState.terrainSel.left, pr.selTop = gState.terrainSel.top, pr.selRight = gState.terrainSel.right, pr.selBottom = gState.terrainSel.bottom;
    switch (gState.mode) {
    case Mode::Terrain: pr.tool = cb::Tool::Terrain; break;
    case Mode::Units: pr.tool = cb::Tool::Units; break;
    case Mode::Doodads: pr.tool = cb::Tool::Doodads; break;
    case Mode::Sprites: pr.tool = cb::Tool::Sprites; break;
    case Mode::Locations: pr.tool = cb::Tool::Locations; break;
    case Mode::Notes: pr.tool = cb::Tool::Notes; break;
    default: break;
    }
    toolOut(pr);
    pr.look = lookOut(lookNow());
    for (int i : ed->selection())
        if (i >= 0 && size_t(i) < ed->units().size() && pr.units.size() < cb::kMaxSelected) pr.units.push_back(ed->units()[size_t(i)].serial);
    for (int i : ed->selectedLocations())
        if (i >= 0 && pr.locations.size() < cb::kMaxSelected) pr.locations.push_back(uint16_t(i));
    gSession->presence(pr);
    // Following: the camera goes with the other's view (its middle) and zoom; a move or zoom of this user's own stops it.
    // People who follow each other stay where they are (each would go after the other).
    if (gFollow >= 0) {
        const cb::Peer* p = findPeer(uint32_t(gFollow));
        if (!p) {
            follow(-1);
        } else if (gFollowCamX > -1e8f &&
                   (std::abs(gState.camX - gFollowCamX) > 2 || std::abs(gState.camY - gFollowCamY) > 2 || gState.zoom != gFollowZoom)) {
            follow(-1);
        } else if (followsMe(p->id)) {
            gFollowCamX = gState.camX, gFollowCamY = gState.camY, gFollowZoom = gState.zoom;
        } else if (p->presence.viewW > 0 && gState.zoom > 0) {
            const float cx = float(p->presence.viewX + p->presence.viewW / 2), cy = float(p->presence.viewY + p->presence.viewH / 2);
            const float z = p->presence.zoom ? std::clamp(float(p->presence.zoom) / 256.0f, 1.0f / 16, 16.0f) : gState.zoom;
            if (cx != gFollowCx || cy != gFollowCy || z != gState.zoom) {
                gFollowCx = cx, gFollowCy = cy;
                mapZoomGlideStop();
                gState.gameView = false;  // (as a zoom of this user's own)
                gState.zoom = z;
                gState.camX = cx - float(vw) / 2.0f / z, gState.camY = cy - float(vh) / 2.0f / z;
                clampCamera();
                gState.dirty = true;
                invalidateMapView(), minimapChanged();
            }
            gFollowCamX = gState.camX, gFollowCamY = gState.camY, gFollowZoom = gState.zoom;
        }
    }
    // Soft locks: the same unit or location selected by another person: a note (once for each new overlap).
    std::string said;
    std::wstring note;
    for (const cb::Peer& p : gSession->peers()) {
        for (uint32_t s : p.presence.units)
            if (std::find(pr.units.begin(), pr.units.end(), s) != pr.units.end()) {
                said += p.name + "/u" + std::to_string(s) + ";";
                if (note.empty()) note = widen(p.name) + shellTr(L" has this unit selected too");
            }
        for (uint16_t l : p.presence.locations)
            if (std::find(pr.locations.begin(), pr.locations.end(), l) != pr.locations.end()) {
                said += p.name + "/l" + std::to_string(l) + ";";
                if (note.empty()) note = widen(p.name) + shellTr(L" has this location selected too");
            }
    }
    if (said != gSoftLockSaid) {
        if (!said.empty()) setMessage(note);
        gSoftLockSaid = said;
    }
}

// The overlays on the map, under the cursors: the change flashes, the others' selections, the pings, and
// the arrows at the edge to people and pings out of the view. `view`: the map view (its pixels).
void awarenessPaint(draw::Canvas& c, draw::Rect view) {
    const Editor& ed = *gSession->editor();
    const double now = clockNow();
    const float z = gState.zoom;
    auto sx = [&](float x) { return view.left + int(std::lround((x - gState.camX) * z)); };
    auto sy = [&](float y) { return view.top + int(std::lround((y - gState.camY) * z)); };
    bool animate = false;
    // A changed place: a faint tint and a thin edge in the person's color that fade out (no bright flash over the
    // view: a large paste or fill changes much of the map at once).
    for (const Flash& f : gFlashes) {
        const double t = (now - f.at) / kFlashFor;
        if (t >= 1) continue;
        animate = true;
        const double fade = (1 - t) * (1 - t);
        const uint8_t tint = uint8_t(28 * fade), edge = uint8_t(150 * fade);
        const int w = std::max(1, scale(1));
        for (const auto& rr : f.rects) {
            const draw::Rect r{sx(float(rr[0])), sy(float(rr[1])), sx(float(rr[2])), sy(float(rr[3]))};
            c.fill(r, f.color, tint);
            c.fill({r.left, r.top, r.right, r.top + w}, f.color, edge);
            c.fill({r.left, r.bottom - w, r.right, r.bottom}, f.color, edge);
            c.fill({r.left, r.top + w, r.left + w, r.bottom - w}, f.color, edge);
            c.fill({r.right - w, r.top + w, r.right, r.bottom - w}, f.color, edge);
        }
    }
    const auto old = c.setFont(c.font({draw::Face::Ui, scale(11)}));
    auto tag = [&](int x, int y, const std::wstring& text, draw::Color col) {
        const int w = c.measure(text) + scale(8), h = c.metrics().height + scale(2);
        const draw::Rect r{x, y - h, x + w, y};
        c.roundBox(r, col, darker(col), float(scale(3)));
        c.text(r, text, draw::rgb(16, 16, 16), draw::kCenter | draw::kMiddle);
    };
    // The drawing areas: a frame in the color of the first of their people, with their names (the tiles that this user
    // cannot change are its protected tiles: View > Map content > Protected terrain shows them as it does in a map of one person).
    for (const cb::DrawArea& a : gSession->areas()) {
        const cb::Peer* first = a.members.empty() ? nullptr : findPeer(a.members[0]);
        const bool mine = std::find(a.members.begin(), a.members.end(), gSession->me()) != a.members.end();
        const draw::Color col = mine && !first ? draw::rgb(240, 240, 240) : first ? personColor(*first) : draw::rgb(200, 200, 200);
        const draw::Rect r{sx(float(a.left * 32)), sy(float(a.top * 32)), sx(float(a.right * 32)), sy(float(a.bottom * 32))};
        c.frame(r, col, std::max(1, scale(2)), draw::LineStyle::Solid);
        std::wstring names;
        for (uint32_t id : a.members) {
            const cb::Peer* p = findPeer(id);
            const std::wstring n = id == gSession->me() ? std::wstring(shellTr(L"You")) : p ? widen(p->name) : std::wstring();
            if (n.empty()) continue;
            names += (names.empty() ? L"" : L", ") + n;
        }
        if (!names.empty()) tag(r.left, r.top - scale(1), names, col);
    }
    for (const cb::Peer& p : gSession->peers()) {
        const draw::Color col = personColor(p);
        // Their selected units: the unit's outline (its box), dashed in their color.
        bool named = false;
        for (uint32_t s : p.presence.units)
            for (const Unit& u : ed.units())
                if (u.serial == s) {
                    const Rect b = ed.unitBox(u);
                    const draw::Rect r{sx(float(b.left)), sy(float(b.top)), sx(float(b.right)), sy(float(b.bottom))};
                    c.frame(r, col, std::max(1, scale(2)), draw::LineStyle::Dash);
                    if (!named) tag(r.left, r.top - scale(1), widen(p.name), col), named = true;
                    break;
                }
        for (uint16_t l : p.presence.locations)
            if (l < ed.locations().size()) {
                const Location& L = ed.locations()[l];
                const float x0 = float(std::min(L.left, L.right)), x1 = float(std::max(L.left, L.right));
                const float y0 = float(std::min(L.top, L.bottom)), y1 = float(std::max(L.top, L.bottom));
                const draw::Rect r{sx(x0), sy(y0), sx(x1), sy(y1)};
                c.frame(r, col, std::max(1, scale(2)), draw::LineStyle::Dash);
                if (!named) tag(r.left, r.top - scale(1), widen(p.name), col), named = true;
            }
        // Their terrain selection: its box, dashed in their color.
        if (p.presence.selRight > p.presence.selLeft && p.presence.selBottom > p.presence.selTop) {
            const draw::Rect r{sx(float(p.presence.selLeft)), sy(float(p.presence.selTop)), sx(float(p.presence.selRight)), sy(float(p.presence.selBottom))};
            c.frame(r, col, std::max(1, scale(2)), draw::LineStyle::Dash);
            if (!named) tag(r.left, r.top - scale(1), widen(p.name), col), named = true;
        }
    }
    // Pings: as the game's on its minimap, in the color of the person who pinged, with the name.
    for (const PingMark& m : gPings) {
        const double t = now - m.at;
        if (t > kPingFor) continue;
        animate |= pingMoves(t);
        const cb::Peer* p = findPeer(m.who);
        const draw::Color col = p ? personColor(*p) : draw::rgb(240, 240, 240);
        const int x = sx(float(m.x)), y = sy(float(m.y)), u = std::max(1, scale(3)), half = kPingSide * u / 2;
        paintPing(c, x, y, u, t, col);
        if (t >= kPingFrame * std::size(kPingBars)) tag(x + half + scale(4), y - half, p ? widen(p->name) : shellTr(L"You"), col);
    }
    // Arrows at the edge: people (their cursor, else the middle of their view) and pings out of the view.
    gChips.clear();
    const int m = scale(14), cr = scale(11);
    auto chip = [&](float mx, float my, const std::wstring& text, draw::Color col) {
        const int x = sx(mx), y = sy(my);
        if (x >= view.left && x < view.right && y >= view.top && y < view.bottom) return;
        const int cx = std::clamp(x, view.left + m, view.right - m), cy = std::clamp(y, view.top + m, view.bottom - m);
        const draw::Rect r{cx - cr, cy - cr, cx + cr, cy + cr};
        // (a small triangle from the circle toward the place)
        const float dx = float(x - cx), dy = float(y - cy), len = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
        const float ux = dx / len, uy = dy / len;
        const draw::Point tri[3] = {{cx + int(ux * (cr + scale(7))), cy + int(uy * (cr + scale(7)))},
                                    {cx + int(-uy * cr * 0.7f + ux * cr * 0.6f), cy + int(ux * cr * 0.7f + uy * cr * 0.6f)},
                                    {cx + int(uy * cr * 0.7f + ux * cr * 0.6f), cy + int(-ux * cr * 0.7f + uy * cr * 0.6f)}};
        c.polygon(tri, 3, col, darker(col));
        c.ellipse(r, col, darker(col));
        c.text(r, text, draw::rgb(16, 16, 16), draw::kCenter | draw::kMiddle);
        gChips.push_back({r, int(mx), int(my)});
    };
    for (const cb::Peer& p : gSession->peers()) {
        if (p.cursorOn && now - p.cursorTime < 30) chip(float(p.x), float(p.y), initialOf(p.name), personColor(p));
        else if (p.presence.viewW > 0)
            chip(float(p.presence.viewX + p.presence.viewW / 2), float(p.presence.viewY + p.presence.viewH / 2), initialOf(p.name), personColor(p));
    }
    for (const PingMark& pm : gPings) {
        const cb::Peer* p = findPeer(pm.who);
        chip(float(pm.x), float(pm.y), L"!", p ? personColor(*p) : draw::rgb(240, 240, 240));
    }
    c.setFont(old);
    if (animate) shellPost([] { invalidateMapView(); });
}

}  // namespace collabui

// A click on the map: an arrow at the edge (to a person or a ping out of the view) moves the view there. True: taken.
bool collabMapClick(int x, int y) {
    using namespace collabui;
    if (!gSession || gEnded || gSession->editor() != gState.ed.get()) return false;  // (the arrows are the shared map's)
    for (const Chip& ch : gChips)
        if (x >= ch.r.left && x < ch.r.right && y >= ch.r.top && y < ch.r.bottom) {
            if (gFollow >= 0) follow(-1);
            centerOn(float(ch.x), float(ch.y));
            return true;
        }
    return false;
}

// --- Drawing areas (the host gives a box of the map to some people: only they and the host draw there) ---------------
bool collabGuest() {
    using namespace collabui;
    return collabPingable() && !gSession->isHost();
}
std::vector<CollabPerson> collabAreaPeople(int l, int t, int r, int b) {
    using namespace collabui;
    std::vector<CollabPerson> out;
    if (!collabPingable() || !gSession->isHost() || r <= l || b <= t) return out;
    const std::vector<cb::DrawArea> areas = gSession->areas();
    for (const cb::Peer& p : gSession->peers()) {
        if (!p.approved || p.role != cb::Role::Edit) continue;
        CollabPerson c{p.id, widen(p.name), false};
        for (const cb::DrawArea& a : areas)
            if (a.left == l && a.top == t && a.right == r && a.bottom == b)
                c.inArea = std::find(a.members.begin(), a.members.end(), p.id) != a.members.end();
        out.push_back(std::move(c));
    }
    return out;
}
void collabAreaToggle(uint32_t who, int l, int t, int r, int b) {
    using namespace collabui;
    if (!collabPingable() || !gSession->isHost()) return;
    std::vector<cb::DrawArea> areas = gSession->areas();
    auto it = std::find_if(areas.begin(), areas.end(), [&](const cb::DrawArea& a) { return a.left == l && a.top == t && a.right == r && a.bottom == b; });
    if (it == areas.end()) {
        if (areas.size() >= cb::kMaxAreas) return setMessage(tr(L"A session has at most 32 drawing areas"));
        areas.push_back({l, t, r, b, {who}});
    } else if (auto m = std::find(it->members.begin(), it->members.end(), who); m != it->members.end()) {
        it->members.erase(m);  // (no people left, also none away: setAreas drops it)
    } else it->members.push_back(who);
    gSession->setAreas(std::move(areas));
    shellPost(pump);
}
int collabAreasIn(int l, int t, int r, int b) {
    using namespace collabui;
    if (!collabPingable() || !gSession->isHost()) return 0;
    int n = 0;
    for (const cb::DrawArea& a : gSession->areas()) n += a.left < r && l < a.right && a.top < b && t < a.bottom;
    return n;
}
void collabAreasRemove(int l, int t, int r, int b) {
    using namespace collabui;
    if (!collabPingable() || !gSession->isHost()) return;
    std::vector<cb::DrawArea> areas = gSession->areas();
    std::erase_if(areas, [&](const cb::DrawArea& a) { return a.left < r && l < a.right && a.top < b && t < a.bottom; });
    gSession->setAreas(std::move(areas));
    shellPost(pump);
}

// A session shows the active map (the map's menu has Ping here).
bool collabPingable() {
    using namespace collabui;
    return gSession && !gEnded && gSession->editor() && gSession->editor() == gState.ed.get() && !gSession->reconnecting();
}
// A ping at a map point (the map's menu, Alt+click on the minimap): the others see it; this user too.
bool collabPing(int x, int y) {
    using namespace collabui;
    if (!collabPingable()) return false;
    gSession->ping(x, y);
    addPing(gSession->isHost() ? 0 : 0xFFFFFFFFu, x, y);
    shellPost(pump);
    return true;
}

// The minimap: the others' views (boxes in their colors; View > Collaborators on the minimap) and the pings.
void collabMinimapPaint(draw::Canvas& c, RECT rr, float sc) {
    using namespace collabui;
    if (!collabPingable() || sc <= 0) return;
    const draw::Rect r = rr;
    auto mx = [&](float x) { return r.left + int(x * sc); };
    auto my = [&](float y) { return r.top + int(y * sc); };
    bool collabMinimapShown();
    if (collabMinimapShown())
        for (const cb::Peer& p : gSession->peers())
            if (p.presence.viewW > 0) {
                const draw::Rect v{mx(float(p.presence.viewX)), my(float(p.presence.viewY)), mx(float(p.presence.viewX + p.presence.viewW)),
                                   my(float(p.presence.viewY + p.presence.viewH))};
                c.fill(v, personColor(p), 30);
                c.frame(v, personColor(p));
            }
    const double now = clockNow();
    bool any = false;
    const int u = std::max(1, int(std::lround(double(std::max(r.right - r.left, r.bottom - r.top)) / 128)));  // (the game's minimap: 128 pixels)
    c.pushClip(r);  // (the bars start far out: only on the map, as the game's)
    for (const PingMark& m : gPings) {
        const double t = now - m.at;
        if (t > kPingFor) continue;
        any |= pingMoves(t);
        const cb::Peer* p = findPeer(m.who);
        paintPing(c, mx(float(m.x)), my(float(m.y)), u, t, p ? personColor(*p) : draw::rgb(240, 240, 240));
    }
    c.popClip();
    if (any) shellPost([] { if (gRoot) gRoot->minimap.invalidate(); });
}

namespace collabui {

// The session's pop-out (the top bar's Invite button, File > Collaborative editing > Invite): the state, the invite links
// (host), the people (host: role, Make host, Remove; this user: Rename), what the others changed last (a click goes there),
// and End or Leave. It closes on a click outside it or Esc; the map stays usable. It is drawn again as the session
// changes; a new height opens it again at that height.
bool gPopOpen = false;
int gPopH = 0;  // the height it opened at (the paint measures what it needs)
void closePopover();
void reopenPopover();

std::wstring agoText(double seconds) {
    if (seconds < 5) return shellTr(L"now");
    if (seconds < 60) return std::to_wstring(int(seconds)) + shellTr(L" s ago");
    return std::to_wstring(int(seconds / 60)) + shellTr(L" min ago");
}

void renameMe() {
    std::wstring name = savedName();
    if (!shellPromptText(shellTr(L"Display name in the session"), name)) return;
    while (!name.empty() && name.back() == L' ') name.pop_back();
    while (!name.empty() && name.front() == L' ') name.erase(name.begin());
    if (name.empty()) return;
    prefs::setText(L"CollabName", name.substr(0, 32));
    if (gSession && !gEnded) gSession->rename(narrow(name.substr(0, 32)));
    shellSettingsChanged();
    changed();
}

void makeHost(uint32_t id) {
    const cb::Peer* p = findPeer(id);
    if (!gSession || !gRoot || !p) return;
    const std::wstring name = widen(p->name);
    if (msgbox::ask(*gRoot, shellTr(L"Make host"),
                    shellTr(L"Make ") + name + shellTr(L" the host of the session? You leave the session. You keep your map, and the others stay in the session."),
                    {shellTr(L"Make host"), shellTr(L"Cancel")}, msgbox::Icon::Question) != 0)
        return;
    if (gSession && !gEnded && !gSession->handOver(id)) setMessage(shellTr(L"Could not make ") + name + shellTr(L" the host"));
    shellPost(pump);
}

struct SessionView final : draw::View {
    kitui::Surface surface;
    bool mouse(const draw::MouseEvent& e) override { return surface.mouse(*this, e); }
    // (a button that opens a box closes the pop-out first: `closes`)
    void button(draw::Canvas& c, draw::Rect r, const std::wstring& label, kitpaint::Tone tone, std::function<void()> fn, bool on = true, bool closes = false) {
        kitpaint::drawButtonFace(c, r, label, tone, !on ? kitpaint::ButtonState::Disabled : surface.hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        if (on)
            surface.add({r, nullptr,
                         [fn, closes] {
                             if (closes) closePopover();
                             shellPost(fn);
                         },
                         label, draw::Cursor::Hand});
    }
    void paint(draw::Canvas& c) override {
        const int w = width(), pad = scale(16), bh = scale(28), sbh = scale(24);
        c.fill({0, 0, w, height()}, kBg);
        c.frame({0, 0, w, height()}, kBorder);
        surface.begin();
        int y = pad;
        if (!gSession || gEnded) {
            c.text({pad, y, w - pad, y + bh}, shellTr(L"No session"), kDim, draw::kMiddle);
            return;
        }
        const bool host = gSession->isHost();
        size_t in = 0;
        for (const cb::Peer& p : gSession->peers()) in += p.approved;
        auto header = [&](const std::wstring& t) {
            c.text({pad, y, w - pad, y + scale(20)}, t, kDim, draw::kMiddle);
            y += scale(22);
        };
        // The state: green while others are in the session, yellow while the connection comes back.
        const bool lost = gSession->reconnecting(), live = in || (!host && gSession->editor());
        const std::wstring state = lost ? shellTr(L"Reconnecting\x2026")
                                   : host ? (in ? shellTr(L"Live \x00B7 ") + std::to_wstring(in + 1) + shellTr(L" people")
                                                : gSession->link(cb::Role::Edit).empty() ? shellTr(L"Connecting\x2026") : shellTr(L"Waiting for people"))
                                          : (gSession->editor() ? (gSession->role() == cb::Role::Edit ? shellTr(L"Editing ") : shellTr(L"Viewing ")) + widen(gSession->hostName()) + shellTr(L"'s map")
                                                                : shellTr(L"Waiting for the host\x2026"));
        // Collaborative editing is experimental (as in the File menu): a tag at the right of the state.
        const std::wstring exp = shellTr(L"Experimental");
        const int ew = c.measureBox(exp, w, 0).x + scale(12);
        const int sh = std::max(bh, c.measureBox(state, w - 2 * pad - scale(28) - ew, draw::kWrap).y + scale(10));
        const draw::Rect stateR{pad, y, w - pad, y + sh};
        kitpaint::drawBox(c, stateR, lost ? kCtl : live ? kGoodFill : kCtl, lost ? kWarn : live ? kGoodLine : kBorder);
        c.text({stateR.left + scale(10), stateR.top + scale(5), stateR.right - scale(18) - ew, stateR.bottom - scale(5)}, state,
               lost ? kWarn : live ? kGood : kText, draw::kWrap | draw::kMiddle);
        const int tagTop = stateR.top + (sh - scale(20)) / 2;
        const draw::Rect tagR{stateR.right - scale(8) - ew, tagTop, stateR.right - scale(8), tagTop + scale(20)};
        kitpaint::drawBox(c, tagR, kBg, kWarn);
        c.text(tagR, exp, kWarn, draw::kCenter | draw::kMiddle);
        y += sh + scale(14);
        if (host) {
            header(shellTr(L"Invite"));
            // What each link lets people do (the guest locks: sdlCollabLocks, collabModeLocked).
            const std::wstring note =
                shellTr(L"Editors can change terrain, units, doodads, sprites and locations. Each person keeps a local copy of the map, also "
                        L"after you remove them.");
            const int nh = c.measureBox(note, w - 2 * pad, draw::kWrap).y;
            c.text({pad, y, w - pad, y + nh}, note, kDim, draw::kWrap);
            y += nh + scale(10);
            const bool ready = !gSession->link(cb::Role::Edit).empty();
            const int bw = (w - 2 * pad - 2 * scale(8)) / 3;
            button(c, {pad, y, pad + bw, y + bh}, shellTr(L"Copy edit link"), kitpaint::Tone::Primary, [] { copyLink(cb::Role::Edit); }, ready);
            button(c, {pad + bw + scale(8), y, pad + 2 * bw + scale(8), y + bh}, shellTr(L"Copy view link"), kitpaint::Tone::Normal, [] { copyLink(cb::Role::View); }, ready);
            button(c, {pad + 2 * (bw + scale(8)), y, w - pad, y + bh}, shellTr(L"Reset links\x2026"), kitpaint::Tone::Normal, [] { newLinks(); }, ready, true);
            y += bh + scale(10);
            // Let people in without the question (this session only).
            const draw::Rect box{pad, y + scale(4), pad + scale(16), y + scale(20)};
            const draw::Rect hit{pad, y, w - pad, y + sbh};
            const bool over = surface.hot(hit);
            kitpaint::drawCheckMark(c, box, gAutoAccept, over, true);
            c.text({box.right + scale(8), y, w - pad, y + sbh}, shellTr(L"Let people in without asking"), kText, draw::kMiddle);
            surface.add({hit, nullptr,
                         [] {
                             gAutoAccept = !gAutoAccept;
                             changed();
                         },
                         shellTr(L"Let people in without asking"), draw::Cursor::Hand});
            y += sbh + scale(14);
        }
        header(shellTr(L"People"));
        auto row = [&](const cb::Peer& p, bool self) {
            const draw::Rect r{pad, y, w - pad, y + bh};
            const draw::Color col = personColor(p);
            const draw::Rect dot{r.left, r.top + scale(4), r.left + scale(20), r.top + scale(24)};
            c.ellipse(dot, col, darker(col));
            c.text(dot, initialOf(p.name), draw::rgb(16, 16, 16), draw::kCenter | draw::kMiddle);
            int right = r.right;
            auto rowButton = [&](const std::wstring& label, kitpaint::Tone tone, std::function<void()> fn, bool closes = false) {
                const int bw = c.measure(label) + scale(16);
                button(c, {right - bw, r.top + scale(2), right, r.bottom - scale(2)}, label, tone, std::move(fn), true, closes);
                right -= bw + scale(4);
            };
            if (self) {
                rowButton(shellTr(L"Rename\x2026"), kitpaint::Tone::Normal, [] { renameMe(); }, true);
            } else if (host) {
                const uint32_t id = p.id;
                rowButton(shellTr(L"Remove"), kitpaint::Tone::Danger, [id] {
                    if (gSession && !gEnded) gSession->remove(id);
                    changed();
                });
                if (p.role == cb::Role::Edit) rowButton(shellTr(L"Make host\x2026"), kitpaint::Tone::Normal, [id] { makeHost(id); }, true);
                const cb::Role to = p.role == cb::Role::Edit ? cb::Role::View : cb::Role::Edit;
                rowButton(to == cb::Role::Edit ? shellTr(L"Set edit") : shellTr(L"Set view"), kitpaint::Tone::Normal, [id, to] {
                    if (gSession && !gEnded) gSession->setRole(id, to);
                    changed();
                });
            } else if (gFollow == int64_t(p.id) || p.presence.viewW > 0) {
                const uint32_t id = p.id;
                rowButton(gFollow == int64_t(id) ? shellTr(L"Stop following") : shellTr(L"Follow"), kitpaint::Tone::Normal, [id] { collabFollowToggle(id); });
            }
            const std::wstring label = widen(p.name) + (self ? shellTr(L" (you)") : L"");
            const std::wstring role = p.id == 0 ? shellTr(L"host") : roleText(p.role);
            const int roleW = c.measure(role) + scale(10);
            c.text({dot.right + scale(8), r.top, right - roleW, r.bottom}, label, kText, draw::kMiddle | draw::kEllipsis);
            c.text({right - roleW, r.top, right, r.bottom}, role, kDim, draw::kMiddle);
            y += bh + scale(4);
        };
        cb::Peer me;
        me.id = host ? 0 : 0xFFFFFFFFu, me.name = narrow(savedName()), me.role = gSession->role(), me.color = 0;
        if (host) row(me, true);
        for (const cb::Peer& p : gSession->peers())
            if (p.approved) row(p, false);
        if (!host) row(me, true);
        y += scale(10);
        // What the others changed last (a click: the view goes there).
        header(shellTr(L"Recent changes"));
        const double now = clockNow();
        if (gActivity.empty()) {
            c.text({pad, y, w - pad, y + sbh}, shellTr(L"None"), kDim, draw::kMiddle);
            y += sbh;
        }
        for (size_t i = 0; i < gActivity.size() && i < 5; ++i) {
            const Activity& a = gActivity[i];
            const draw::Rect r{pad, y, w - pad, y + sbh};
            const bool over = surface.hot(r);
            if (over) kitpaint::drawBox(c, r, kCtlHot, draw::kNone);
            c.ellipse({r.left + scale(4), r.top + scale(8), r.left + scale(12), r.top + scale(16)}, a.color, a.color);
            const std::wstring ago = agoText(now - a.at);
            const int agoW = c.measure(ago) + scale(8);
            c.text({r.left + scale(18), r.top, r.right - agoW, r.bottom}, a.name + L" " + activityText(a), kText, draw::kMiddle | draw::kEllipsis);
            c.text({r.right - agoW, r.top, r.right - scale(4), r.bottom}, ago, kDim, draw::kMiddle | draw::kRight);
            const int ax = a.x, ay = a.y;
            surface.add({r, nullptr,
                         [ax, ay] {
                             closePopover();
                             shellPost([ax, ay] { centerOn(float(ax), float(ay)); });
                         },
                         shellTr(L"Show place on map"), draw::Cursor::Hand});
            y += sbh;
        }
        y += pad;
        const draw::Rect endR{pad, y, pad + scale(130), y + bh};
        button(c, endR, host ? shellTr(L"End session") : shellTr(L"Leave session"), kitpaint::Tone::Danger, [] { endSession(); }, true, true);
        // (the display name and the server: Program options > Collaboration)
        button(c, {w - pad - scale(100), y, w - pad, y + bh}, shellTr(L"Options\x2026"), kitpaint::Tone::Normal, [] { serverAddress(); }, true, true);
        y += bh + pad;
        surface.paintFocus(c, *this);
        if (std::abs(y - gPopH) > scale(2)) gPopH = y, shellPost(reopenPopover);  // (another height: open it again at that one)
    }
};
SessionView gSessionView;

// --- Chat: a column right of the Log while a session is open --------------------------------------------------------
// The lines of the session (the newest last), the name and color as they were when the line came.
struct ChatLine {
    std::wstring name, text;
    draw::Color color;
    bool mine = false;
};
std::deque<ChatLine> gChatLines;
constexpr size_t kChatLines = 200;

class ChatPaneView final : public draw::View {
public:
    ChatPaneView() {
        input_.setPlaceholder(shellTr(L"Message"));
        input_.setMaxLength(stardraft::collab::kMaxSay);  // (Send cuts a longer UTF-8 text at kMaxSay bytes)
        input_.onEnter = [this] { send(); };
        input_.onEscape = [this] { input_.setText(L""); };
        input_.onChange = [this] {  // the / that opened the box from the map: out of the text again (where it went)
            if (!slashPending()) return;
            const std::wstring now = input_.text();
            for (size_t i = 0; i < now.size(); ++i)
                if (now[i] == L'/' && now.size() == slashBefore_.size() + 1 && now.substr(0, i) + now.substr(i + 1) == slashBefore_) {
                    slashUntil_ = 0;
                    shellPost([this, before = slashBefore_] { input_.setText(before); });
                    return;
                }
        };
        add(input_, draw::Rect(0, 0, 0, 0));
    }
    ~ChatPaneView() override { remove(input_); }
    void changed() { shown_.clear(), invalidate(); }  // (the lines moved: no line under the mouse until the next paint)
    // The keyboard goes to the message box (the Log opens first: the box is in the open column). slash: the / key on
    // the map opened it (its text, which comes after the key, does not go in the box).
    void focusInput(bool slash = false) {
        if (slash) slashBefore_ = input_.text(), slashUntil_ = clockNow() + 0.5;
        if (!gLogPane.expanded()) gLogPane.setExpanded(true);
        input_.setVisible(true);
        input_.focus();
    }
    bool slashPending() const { return clockNow() < slashUntil_; }
    void slashTaken() { slashUntil_ = 0; }
    // A box that hides gives the keyboard back to the map (else keys would go to a box that cannot be seen).
    void giveBackFocus() {
        if (input_.hasFocus() && gRoot) gRoot->map.focus();
    }
    void resized() override {
        const int bar = scale(24), pad = scale(6), ih = scale(26);
        const bool open = height() > bar + ih + scale(8);
        if (!open) giveBackFocus();
        input_.setVisible(open);
        input_.setFrame(draw::Rect(pad, std::max(bar, height() - ih - scale(4)), std::max(pad, width() - pad), std::max(bar, height() - scale(4))));
    }
    void paint(draw::Canvas& c) override {
        const int w = width(), h = height(), bar = scale(24), pad = scale(8);
        c.fill({0, 0, w, h}, kBg);
        c.fill({0, 0, w, bar}, kPanel);
        c.fill({0, 0, w, 1}, kBorder);
        c.fill({0, 0, 1, h}, kBorder);  // (the line to the Log)
        c.text({pad, 0, pad + scale(50), bar}, shellTr(L"Chat"), kDim, draw::kMiddle);
        const bool open = input_.visible();
        if (!open) {  // closed: the latest line in the bar
            if (!gChatLines.empty()) {
                const ChatLine& l = gChatLines.back();
                const int nw = c.measure(l.name + L": ");
                c.text({pad + scale(50), 0, pad + scale(50) + nw, bar}, l.name + L":", l.color, draw::kMiddle);
                c.text({pad + scale(50) + nw, 0, w - pad, bar}, l.text, kText, draw::kMiddle | draw::kEllipsis);
            }
            return;
        }
        // Open: the lines from the newest (at the bottom, over the message box) up, as many as fit.
        const int top = bar + scale(4), bottom = input_.frame().top - scale(4);
        if (gChatLines.empty()) {
            c.text({pad, top, w - pad, top + scale(20)}, shellTr(L"No messages yet. Write to the others in the session here."), kFaint, draw::kWrap);
            return;
        }
        c.pushClip({0, top, w, bottom});
        int y = bottom;
        shown_.clear();
        for (size_t i = gChatLines.size(); i-- > 0 && y > top;) {
            const ChatLine& l = gChatLines[i];
            const std::wstring who = l.name + L": ";
            const int nw = c.measure(who);
            const int tw = std::max(scale(40), w - 2 * pad - nw);
            const int th = std::max(c.metrics().height, c.measureBox(l.text, tw, draw::kWrap).y);
            y -= th + scale(3);
            shown_.push_back({std::max(y, top), std::min(y + th + scale(3), bottom), i});
            c.text({pad, y, pad + nw, y + c.metrics().height}, who, l.color, 0);
            c.text({pad + nw, y, pad + nw + tw, y + th}, l.text, kText, draw::kWrap);
        }
        c.popClip();
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Down && e.button == 0 && e.pt.y < scale(24)) {  // the bar: open or close (with the Log)
            if (gLogPane.expanded()) giveBackFocus(), gLogPane.setExpanded(false);
            else focusInput();
            return true;
        }
        // A right click on the lines: Copy message (the line under the mouse) and Copy all (every line, "name: text").
        if (e.kind == draw::MouseKind::Down && e.button == 1 && input_.visible() && !gChatLines.empty()) {
            size_t at = SIZE_MAX;
            for (const Shown& s : shown_)
                if (e.pt.y >= s.top && e.pt.y < s.bottom && s.line < gChatLines.size()) at = s.line;
            MenuModel m;
            m.push_back(menuItem(1, L"Copy message", {}, at == SIZE_MAX));
            m.push_back(menuItem(2, L"Copy all", {}));
            // (the texts as they are now: a line that comes while the menu is open does not change what it copies)
            std::wstring one = at < gChatLines.size() ? gChatLines[at].text : std::wstring(), all;
            for (const ChatLine& l : gChatLines) all += l.name + L": " + l.text + L"\r\n";
            shellMenuAt(*this, e.pt, m, L"the Chat", [one, all](int id) {
                const std::wstring& t = id == 1 ? one : all;
                if (!t.empty() && gHost) gHost->setClipboardText(narrow(t));
            });
            return true;
        }
        return e.kind == draw::MouseKind::Down;
    }
    draw::Cursor cursor(draw::Point p) override { return p.y < scale(24) ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    void send() {
        std::wstring t = input_.text();
        while (!t.empty() && iswspace(t.back())) t.pop_back();
        while (!t.empty() && iswspace(t.front())) t.erase(t.begin());
        if (t.empty() || !gSession || gEnded) return;
        std::string said = narrow(t);  // (at most kMaxSay bytes, a whole character at the end: as the others get it)
        if (said.size() > stardraft::collab::kMaxSay) {
            size_t n = stardraft::collab::kMaxSay;
            while (n > 0 && (uint8_t(said[n]) & 0xC0) == 0x80) --n;
            said.resize(n);
        }
        if (said.empty()) return;
        gSession->say(said);
        gChatLines.push_back({shellTr(L"You"), widen(said), kText, true});
        if (gChatLines.size() > kChatLines) gChatLines.pop_front();
        input_.setText(L"");
        shown_.clear();
        invalidate();
    }
    stardraft::kit::TextField input_;
    struct Shown {
        int top, bottom;
        size_t line;
    };
    std::vector<Shown> shown_;  // the lines that the last paint showed, with their place (a right click copies one)
    std::wstring slashBefore_;
    double slashUntil_ = 0;
};
ChatPaneView& chatPane() {
    static ChatPaneView v;
    return v;
}

void addChatLine(uint32_t who, const std::string& text) {
    const cb::Peer* p = findPeer(who);
    gChatLines.push_back({p ? widen(p->name) : shellTr(L"Someone"), widen(text), p ? personColor(*p) : kDim, false});
    if (gChatLines.size() > kChatLines) gChatLines.pop_front();
    chatPane().changed();
}

// The session's map is in another tab than the one shown: the session's parts (the chat column, the top bar's session
// button and the others' circles) do not show there.
int sessionDoc();
bool otherTab() { return gSession && !gEnded && gSession->editor() && sessionDoc() != gActive; }
// The column shows while a session is open (this program hosts, or it has the host's map) and its map's tab is the one
// shown: the window places it again when that changes (the session's timer looks each 50 ms, also after a tab change).
bool gChatShown = false;
const void* gChatFor = nullptr;  // the session that the lines are of (back on its tab: the lines stay)
bool chatShown() { return gSession && !gEnded && (gSession->isHost() || gSession->editor()) && !otherTab(); }
void chatShownCheck() {
    const bool on = chatShown();
    if (on == gChatShown) return;
    gChatShown = on;
    if (!gSession) gChatFor = nullptr;  // (the session ended: a new one, even at the same address, starts with no lines)
    if (on && gChatFor != gSession.get()) gChatLines.clear(), gChatFor = gSession.get(), chatPane().changed();  // (a new session: its own lines)
    else chatPane().giveBackFocus();
    shellRelayout();
}

void closePopover() {
    if (!gPopOpen) return;
    gPopOpen = false;
    gWindowView = nullptr;
    if (gHost) gHost->closeWindow(gSessionView);
}

void toSessionTab();
void openPopover() {
    if (!gSession || !gRoot || !gHost || gPopOpen) return;
    toSessionTab();  // (from the status bar, the menu or a key in another map's tab)
    const int w = scale(440), h = std::max(gPopH, scale(200));
    if (!gPopH) gPopH = h;
    draw::Rect a = gCollabAnchor;
    if (a.right <= a.left) a = {gRoot->width() - scale(12), scale(40), gRoot->width() - scale(12), scale(40)};
    const int x = std::clamp(a.right - w, scale(8), std::max(scale(8), gRoot->width() - w - scale(8)));
    const int y = a.bottom + scale(4);
    gPopOpen = true;
    gWindowView = &gSessionView;
    gHost->openWindow(*gRoot, gSessionView, draw::WindowSpec{draw::WindowKind::Popup, draw::Rect(x, y, x + w, y + gPopH), L""}, [] {
        gPopOpen = false;  // (a click outside, or Esc)
        gWindowView = nullptr;
    });
}

void reopenPopover() {
    if (!gPopOpen) return;
    closePopover();
    openPopover();
}

void showWindow() {
    if (gPopOpen) return closePopover();
    openPopover();
}
// The session's map to the front (the session's window shows only in its tab).
void toSessionTab() {
    if (const int d = otherTab() ? sessionDoc() : -1; d >= 0) activateDoc(d);
}

}  // namespace collabui

// --- What the rest of the program asks ----------------------------------------------------------------------------------

bool sdlCollabRuns(int id) { return (id >= ID_COLLAB_SHARE && id <= ID_COLLAB_MINIMAP) || id == ID_COLLAB_FLASHES; }

// View > Collaborators on the minimap (the default: on).
bool collabMinimapShown() {
    static bool read = false;
    if (!read) read = true, prefs::flag(L"CollabMinimap", collabui::gMinimapOthers);
    return collabui::gMinimapOthers;
}
// View > Collaborators > Collaborators' changes: the others' changes show for a moment in their colors (the default: on).
bool collabFlashesShown() {
    static bool read = false;
    if (!read) read = true, prefs::flag(L"CollabFlashes", collabui::gFlashesOn);
    return collabui::gFlashesOn;
}

bool sdlCollabEnabled(int id) {
    using namespace collabui;
    if (!kCollab) return false;  // (a build without collaborative editing: ids.inc)
    const bool on = gSession && !gEnded, host = on && gSession->isHost();
    switch (id) {
    case ID_COLLAB_SHARE: return on || (collabUi() && docOpen());  // (no entry points: no hosting, collabUi)
    case ID_COLLAB_COPYEDIT:
    case ID_COLLAB_COPYVIEW:
    case ID_COLLAB_NEWLINKS: return host && !gSession->link(stardraft::collab::Role::Edit).empty();
    case ID_COLLAB_PEOPLE: return on;
    case ID_COLLAB_STOP: return host;
    case ID_COLLAB_LEAVE: return on && !host;
    case ID_COLLAB_JOIN: return !on && collabUi();  // (an invite link joins without it: collabOpenLink)
    case ID_COLLAB_SERVER:
    case ID_COLLAB_MINIMAP:
    case ID_COLLAB_FLASHES: return true;
    default: return false;
    }
}

// A participant's tab (the preview): Map layers is off (gray in the mode bar).
bool collabModeLocked(int mode) { return mode == int(Mode::Layers) && collabui::guestHere(); }
// The open map is in a session (hosted or joined): its size cannot change (Edit > Resize map).
bool collabMapShared() { return collabui::gSession && !collabui::gEnded && collabui::gSession->editor() == gState.ed.get(); }
// Triggers are not shared (SVC-50): while the open map is shared, Classic triggers, Dynamic triggers and the Triggers
// workspace are read-only, for the host and the guests. The reason shows in one line on each (collabTriggersNotice); an
// edit that gets through is put back (sdl_map_pages.inc, sdl_dynamic_triggers.inc, core/triggers_model.inc).
bool gCollabShotLocked = false;  // --collablock (a snapshot): the open map's triggers are locked as in a session
bool collabTriggersLocked() { return kCollab && (collabMapShared() || (gCollabShotLocked && gState.ed && gState.ed->isOpen())); }
std::wstring collabTriggersNotice() { return collabTriggersLocked() ? shellTr(L"Triggers are read-only while this map is shared") : std::wstring(); }
// --check triggerslocked (after the inputs): whether the lock is on, and whether an edit got into the map or the project.
void sdlCollabLockCheck() {
    const bool locked = collabTriggersLocked();
    std::printf("triggers locked: %s; map undo steps %zu; triggers workspace undo steps %zu\n", locked ? "yes" : "no",
                gState.ed ? gState.ed->undoSteps() : size_t(0), gTrigHist.steps.empty() ? size_t(0) : gTrigHist.at);
}

// A participant's tab (the preview): Map layers, the other workspaces and the map pages are off.
bool sdlCollabLocks(int id) {
    if (!collabui::guestHere()) return false;
    switch (id) {
    case ID_MODE_LAYERS:
    case ID_SCEN_PROPS:
    case ID_SCEN_PLAYERS:
    case ID_SCEN_CLASSIC:
    case ID_SCEN_CLASSICTRIG:
    case ID_FILE_SAVE:  // (the map is the host's: Save as keeps a copy)
    case ID_MAP_HISTORY:
    case ID_VIEW_TIMELINE:
        return true;
    default: return (id > ID_WS_MAP && id <= ID_WS_FILES) || id == ID_WS_AISCRIPTS || id == ID_WS_SCREENS || (id >= ID_GO_TRIGGERS && id <= ID_GO_DATA) || (id >= ID_RAIL_KEY + 1 && id < ID_RAIL_KEY + 9);
    }
}

bool sdlCollabCommand(int id) {
    using namespace collabui;
    if (!sdlCollabRuns(id)) return false;
    checkEditor();
    if (gEnded) finish();
    if (!sdlCollabEnabled(id)) return true;
    switch (id) {
    case ID_COLLAB_SHARE: invite(); break;
    case ID_COLLAB_COPYEDIT: copyLink(stardraft::collab::Role::Edit); break;
    case ID_COLLAB_COPYVIEW: copyLink(stardraft::collab::Role::View); break;
    case ID_COLLAB_PEOPLE: showWindow(); break;
    case ID_COLLAB_NEWLINKS: newLinks(); break;
    case ID_COLLAB_STOP:
    case ID_COLLAB_LEAVE: endSession(); break;
    case ID_COLLAB_JOIN: joinPrompt(); break;
    case ID_COLLAB_SERVER: serverAddress(); break;
    case ID_COLLAB_MINIMAP:
        gMinimapOthers = !collabMinimapShown();
        prefs::setNumber(L"CollabMinimap", gMinimapOthers ? 1 : 0);
        minimapChanged();
        break;
    case ID_COLLAB_FLASHES:
        gFlashesOn = !collabFlashesShown();
        prefs::setNumber(L"CollabFlashes", gFlashesOn ? 1 : 0);
        if (!gFlashesOn) gFlashes.clear();
        invalidateMapView();
        break;
    }
    shellMenusChanged();
    return true;
}

// Unit properties is open: others' edits wait (the window holds the units by their places in the list).
void collabHold(bool on) {
    collabui::gPropsHold = on;
    if (collabui::gSession) collabui::gSession->setHold(on || notesHeld());
}

// openAny's first step: a stardraft:// link (the system gives it to the program) joins, after the question.
bool collabOpenLink(const std::filesystem::path& path) {
    const std::string s = narrow(path.wstring());
    if (s.rfind("stardraft:", 0) != 0) return false;
    if (!kCollab) {  // (a build without collaborative editing: the link opens nothing)
        setMessage(L"This version of StarDraft cannot join collaborative editing sessions");
        return true;
    }
    shellPost([s] {
        // The question first, with the server that the link names: a web page can open such a link, and the program
        // connects to that server. (A link that is not valid, or a session that is open: join() says so.)
        stardraft::collab::InviteLink link;
        std::string err;
        if (stardraft::collab::parseInviteLink(s, link, err) && !collabui::gSession && gRoot) {
            const std::wstring text = shellTr(L"Join this session?") + L"\n\n" + shellTr(L"Server: ") + widen(link.server) + L"\n" +
                                      shellTr(L"Join only if you know who sent the link.");
            if (msgbox::ask(*gRoot, shellTr(L"Collaborative editing"), text, {shellTr(L"Join"), shellTr(L"Cancel")}, msgbox::Icon::Question) != 0) return;
        }
        collabui::join(s);
    });
    return true;
}

// After the editor's undo or redo (sdl_history.inc): in a session, the cells that others wrote last stay (each user's
// undo takes back only their own edits).
void collabAfterUndo() {
    using namespace collabui;
    checkEditor();
    if (!gSession || gEnded || !gSession->editor() || gSession->editor() != gState.ed.get()) return;
    gSession->afterUndo();
    gState.dirty = true;
    invalidateMapView();
    shellPost(pump);
}

// The status bar's part while a session is open: the text, and whether others are in it (a green box then).
std::wstring collabStatusText(bool& live) {
    using namespace collabui;
    live = false;
    if (!gSession || gEnded) return {};
    if (gSession->reconnecting()) return shellTr(L"Reconnecting\x2026");
    size_t in = 0;
    for (const stardraft::collab::Peer& p : gSession->peers()) in += p.approved;
    if (gSession->isHost()) {
        live = in > 0;
        return live ? shellTr(L"Live \x00B7 ") + std::to_wstring(in + 1) + shellTr(L" people") : shellTr(L"Session: waiting for participants");
    }
    live = gSession->editor() != nullptr;
    return live ? shellTr(L"Live \x00B7 ") + std::to_wstring(in + 1) + shellTr(L" people") : shellTr(L"Session: connecting\x2026");
}
bool collabReconnecting() { return collabui::gSession && !collabui::gEnded && collabui::gSession->reconnecting(); }

// The top bar's circles: the others in the session (a guest: the host first).
std::vector<CollabAvatar> collabAvatars() {
    using namespace collabui;
    std::vector<CollabAvatar> out;
    if (!gSession || gEnded || !gSession->editor()) return out;
    for (const cb::Peer& p : gSession->peers())
        if (p.approved) out.push_back({p.id, widen(p.name), initialOf(p.name), personColor(p), gFollow == int64_t(p.id)});
    std::stable_sort(out.begin(), out.end(), [](const CollabAvatar& a, const CollabAvatar& b) { return a.id < b.id; });
    return out;
}
void collabFollowToggle(uint32_t id) {
    using namespace collabui;
    if (!gSession || gEnded) return;
    if (gSession->editor() && gSession->editor() != gState.ed.get()) {  // (the session's map to the front first)
        for (size_t i = 0; i < gDocs.size(); ++i)
            if (gDocs[i].key == gSharedKey) activateDoc(int(i));
    }
    follow(gFollow == int64_t(id) ? -1 : int64_t(id));
}

// A snapshot's --wait while a session is open: that time passes in real time too, with the network's events and the
// session's timer run (a test of the program in a session).
void runPosted();
bool sdlCollabWait(int ms) {
    runPosted();  // (a join waits there: it makes the session)
    if (!collabui::gSession) return false;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < until && collabui::gSession) {
        runPosted();
        collabui::tickTimer();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

// The others' cursors on the map: an arrow in the person's color, with a dark outline, and their name.
// Cursor chat's keys: / (or Shift+7, the / of Nordic and German keyboards) on the map opens it; while it is open it takes
// the keys (Enter keeps the text a few seconds, Esc removes it, Backspace removes a character), not the Ctrl ones.
bool collabChatKey(const draw::KeyEvent& e, bool typing) {
    using namespace collabui;
    if (!gChatOpen) {
        if (!e.down || e.repeat || typing || !gRoot || !gSession || gEnded || !gSession->editor() || gSession->editor() != gState.ed.get()) return false;
        if (gWorkspace != Workspace::Map || !gRoot->map.shown() || !gState.mouseIn) return false;
        const bool slash = (e.key == draw::Key::Slash && !e.mods) || (e.numberRow == 7 && e.mods == draw::kShift);
        if (!slash) return false;
        chatPane().focusInput(true);
        return true;
    }
    if (e.mods & (draw::kCtrl | draw::kAlt | draw::kSuper)) return false;
    if (!e.down) return true;
    if (e.key == draw::Key::Escape) return chatClose(true), true;
    if (e.key == draw::Key::Enter) {
        gChatUntil = clockNow() + kChatKeep;
        chatClose(gChatText.empty());
        return true;
    }
    if (e.key == draw::Key::Backspace && !gChatText.empty()) {
        size_t n = gChatText.size() - 1;
        while (n > 0 && (uint8_t(gChatText[n]) & 0xC0) == 0x80) --n;  // (a whole UTF-8 character)
        gChatText.resize(n), chatSend(), invalidateMapView();
    }
    return true;  // (the map's own keys wait while the chat is open)
}
bool collabChatText(const std::string& utf8) {
    using namespace collabui;
    if (utf8 == "/" && chatPane().slashPending()) return chatPane().slashTaken(), true;  // (the / that opened the chat box)
    if (!gChatOpen) return false;
    if (gChatText.size() + utf8.size() <= kChatMax) gChatText += utf8, chatSend(), invalidateMapView();
    return true;
}

// A chat bubble: the text in a rounded box in the person's color (wrapped, at most 260 px wide), its top left at x, y.
void chatBubble(draw::Canvas& c, int x, int y, const std::wstring& text, draw::Color fill, draw::Color line, draw::Color ink) {
    const int pad = scale(8), maxW = scale(260);
    const draw::Point sz = c.measureBox(text, maxW, draw::kWrap);
    const draw::Rect r{x, y, x + std::min(maxW, sz.x) + 2 * pad, y + sz.y + scale(10)};
    c.roundBox(r, fill, line, float(scale(10)));
    c.text({r.left + pad, r.top + scale(5), r.right - pad + scale(2), r.bottom - scale(5)}, text, ink, draw::kWrap);
}

void collabCursorsPaint(draw::Canvas& c, draw::Rect view) {
    using namespace collabui;
    if (!gSession || gEnded || !gSession->editor() || gSession->editor() != gState.ed.get()) return;
    const double now = clockNow();
    // The cursors glide to the place that came last (they come about 10 times a second): each frame a part of the way,
    // and the map is drawn again until they are there. A far jump (more than 40 tiles) or a new cursor does not glide.
    struct Shown {
        float x = 0, y = 0;
    };
    static std::map<uint32_t, Shown> shown;
    static double lastPaint = 0;
    const double dt = std::clamp(now - lastPaint, 0.0, 0.1);
    lastPaint = now;
    const float k = float(1.0 - std::exp(-dt / 0.06));
    std::map<uint32_t, Shown> next;
    OthersTools tools;  // (their brushes: the scene of the next frame draws them, core/others_tools.inc)
    tools.ed = gState.ed.get();
    bool moving = false;
    c.pushClip(view);
    awarenessPaint(c, view);
    const auto old = c.setFont(c.font({draw::Face::Ui, scale(12)}));
    for (const stardraft::collab::Peer& p : gSession->peers()) {
        if (!p.cursorOn || now - p.cursorTime > 30) continue;  // (a cursor that did not move for 30 seconds goes)
        Shown at{float(p.x), float(p.y)};
        if (auto it = shown.find(p.id); it != shown.end() && std::abs(it->second.x - at.x) + std::abs(it->second.y - at.y) < 32 * 40) {
            at = {it->second.x + (float(p.x) - it->second.x) * k, it->second.y + (float(p.y) - it->second.y) * k};
            if (std::abs(at.x - float(p.x)) + std::abs(at.y - float(p.y)) < 0.5f / std::max(gState.zoom, 0.01f)) at = {float(p.x), float(p.y)};
            else moving = true;
        }
        next[p.id] = at;
        tools.list.push_back(toolIn(p, at.x, at.y));
        const draw::Color col = personColor(p);
        const draw::Color dark = draw::rgb(uint8_t(GetRValue(col) / 3), uint8_t(GetGValue(col) / 3), uint8_t(GetBValue(col) / 3));
        const int x = view.left + int(std::lround((at.x - gState.camX) * gState.zoom));
        const int y = view.top + int(std::lround((at.y - gState.camY) * gState.zoom));
        if (x < view.left - 200 || y < view.top - 40 || x > view.right || y > view.bottom) continue;
        // The arrow: a pixel drawing, 20 x 21 at 100 % (each pixel scale(1) square), its tip at the place. A: the dark
        // outline, B: the person's color, C: lighter, D: darker; '.': nothing (the map shows through).
        static const char* const kArrow[21] = {
            "A...................", "AA..................", "ABA.................", "ABBA................", "ABBBA...............",
            "ABBBBA..............", "ABBABBA.............", "ABB.ABBA............", "ABB..ABBA...........", "ABB...ABBA..........",
            "ABB....ABBA.........", "ABB.....ABBA........", "ABB...AA.ABBA.......", "ACB..ADDAAABBA......", "ACB.ADAADDAABBA.....",
            "ACBABA..AADDABBA....", "ACCDD.....AACCBBA...", "ACDA........AACCCA..", "ADA...........AACBA.", "AA..............AACA",
            "A.................AA"};
        auto mix = [](draw::Color a, uint8_t r, uint8_t g, uint8_t b, int t) {  // (t/8 of the way from a to r, g, b)
            return draw::rgb(uint8_t((GetRValue(a) * (8 - t) + r * t) / 8), uint8_t((GetGValue(a) * (8 - t) + g * t) / 8), uint8_t((GetBValue(a) * (8 - t) + b * t) / 8));
        };
        const draw::Color ink[4] = {draw::rgb(40, 16, 23), col, mix(col, 255, 255, 255, 2), mix(col, 0, 0, 40, 4)};
        const int px = std::max(1, scale(1));
        for (int r = 0; r < 21; ++r)
            for (int k = 0; k < 20; ++k) {
                const char ch = kArrow[r][k];
                if (ch < 'A' || ch > 'D') continue;
                int run = 1;  // (a run of the same color in the row: one rectangle)
                while (k + run < 20 && kArrow[r][k + run] == ch) ++run;
                c.fill({x + k * px, y + r * px, x + (k + run) * px, y + (r + 1) * px}, ink[ch - 'A']);
                k += run - 1;
            }
        const std::wstring name = widen(p.name);
        const int w = c.measure(name) + scale(10), h = c.metrics().height + scale(4);
        const draw::Rect label{x + scale(10), y + scale(22), x + scale(10) + w, y + scale(22) + h};
        c.roundBox(label, col, dark, float(scale(4)));
        c.text(label, name, draw::rgb(16, 16, 16), draw::kCenter | draw::kMiddle);
        if (!p.chat.empty()) chatBubble(c, label.left, label.bottom + scale(3), widen(p.chat), col, dark, draw::rgb(16, 16, 16));
    }
    if (gChatOpen || !gChatText.empty()) {  // (this user's bubble, at the mouse; open: a caret, or a cue when empty)
        const int x = view.left + gState.mouseX + scale(14), y = view.top + gState.mouseY + scale(18);
        const bool cue = gChatOpen && gChatText.empty();
        std::wstring t = cue ? shellTr(L"Say something") : widen(gChatText);
        if (gChatOpen && !cue) t += L"|";
        chatBubble(c, x, y, t, draw::rgb(250, 250, 250), draw::rgb(60, 60, 60), cue ? draw::rgb(120, 120, 120) : draw::rgb(16, 16, 16));
    }
    c.popClip();
    c.setFont(old);
    shown.swap(next);
    if (const stardraft::collab::Peer* p = gFollow >= 0 ? findPeer(uint32_t(gFollow)) : nullptr; p && p->presence.tool == stardraft::collab::Tool::Units)
        tools.selected = p->presence.units;
    if (!(tools == gOthersTools)) gOthersTools = std::move(tools), moving = true;
    if (moving) shellPost([] { invalidateMapView(); });  // (the next frame)
}

// Program options > Collaboration: the display name (spaces at the ends removed; empty: asked at the next host or join)
// and the server (checked: a wrong address is not kept; empty: the default server).
void OptionsProgramSdl::setCollabName(const std::wstring& name) {
    std::wstring n = name;
    while (!n.empty() && n.back() == L' ') n.pop_back();
    while (!n.empty() && n.front() == L' ') n.erase(n.begin());
    prefs::setText(L"CollabName", n.substr(0, 32));
    if (!n.empty() && collabui::gSession && !collabui::gEnded) collabui::gSession->rename(narrow(n.substr(0, 32))), collabui::changed();
    shellSettingsChanged();
    gOptionsView.invalidate();
}
std::wstring OptionsProgramSdl::setCollabServer(const std::wstring& server) {
    std::wstring out;
    if (!server.empty()) {
        std::string norm, err;
        if (!stardraft::collab::normalizeServer(narrow(server), norm, err)) {
            const std::wstring why = trMessage(err);
            shellPost([why] { shellErrorBox(why, shellTr(L"Could not change the server")); });  // (after the field's change ends)
            std::wstring old;
            prefs::text(L"CollabServer", old);
            return old;
        }
        out = widen(norm);
    }
    prefs::setText(L"CollabServer", out);
    shellSettingsChanged();
    gOptionsView.invalidate();
    return out;
}

// The tab of the session's map (-1: none).
int collabui::sessionDoc() {
    if (!gSession || gEnded || !gSession->editor()) return -1;
    for (int i = 0; i < int(gDocs.size()); ++i)
        if ((i == gActive ? gState.ed.get() : gDocs[size_t(i)].ed.get()) == gSession->editor()) return i;
    return -1;
}
// The top bar shows the session's button and circles (not in a tab of another map than the session's).
bool collabShownHere() { return !collabui::otherTab(); }

// The document tab's session state (core/views_tabs.inc): 0 none, 1 in a session alone, 2 live with others.
int collabTabState(int doc) {
    using namespace collabui;
    if (!gSession || gEnded || doc < 0 || doc >= int(gDocs.size())) return 0;
    const Editor* e = doc == gActive ? gState.ed.get() : gDocs[size_t(doc)].ed.get();
    if (!e || gSession->editor() != e) return 0;
    if (!gSession->isHost()) return 2;  // (a guest with the map: the host is there)
    for (const stardraft::collab::Peer& p : gSession->peers())
        if (p.approved) return 2;
    return 1;
}

// A snapshot: the session's pop-out closes with the input's windows; it opens again as a picture at its place.
bool sdlCollabPopoverOpen() { return collabui::gPopOpen; }
void sdlCollabPopoverInputEnd(kit_sdl::SdlHost& host, draw::View& root, bool was) {
    if (!was || collabui::gPopOpen || !gRoot || !gHost) return;
    root.attach(&host);
    collabui::openPopover();
    root.attach(nullptr);
}

// The chat column for the main window's layout (sdl_main_view.inc).
draw::View& collabChatView() { return collabui::chatPane(); }
bool collabChatShown() { return collabui::chatShown(); }
