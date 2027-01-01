// Feedback's files and sending (portable, core.inc; moved from feedback.inc): the dialog's Send writes the feedback to
// a file in the feedback folder (shellFeedbackFolder), then files it on GitHub as an issue (label "feedback") with the
// token that may open issues (the same as the crash reports'). Feedback that could not go waits there and goes at the
// next start. The request is apps/common's (WinHTTP on Windows, curl elsewhere). Both programs' dialogs call
// feedbackSend; the Windows program's menu item and window are feedback.inc and feedback_window.inc.

// (The includer includes <mutex> and apps/common's http.h before the core: main.cpp, main_sdl.cpp, core_check.cpp.)

// (The repository, the token, jsonText and reportWorkspaceName are in releases.inc: the crash reports and the
// update check use them too.)
// Help > Report an issue: the repository's page for a new issue.
std::wstring issueNewUrl() { return L"https://github.com/" + std::wstring(kIssueRepo) + L"/issues/new"; }

// The first line of a text, without access keys and the end's punctuation, at most 48 characters (a title).
std::wstring feedbackShort(std::wstring t) {
    if (const size_t n = t.find_first_of(L"\r\n\t"); n != std::wstring::npos) t.resize(n);
    std::erase(t, L'&');
    while (!t.empty() && (t.back() == L' ' || t.back() == L':' || t.back() == L'.')) t.pop_back();
    if (t.size() > 48) t = t.substr(0, 47) + L"\x2026";
    return t;
}

// The Help workspace's page for Report feedback (sdl_help.inc sets it: "Help page: <title>").
std::function<std::wstring()> gHelpFeedbackName;

// What "Report feedback on ..." names when nothing at the mouse has a name: the workspace or the map's page.
std::wstring feedbackWorkspaceName(Workspace w) {
    if (w == Workspace::Help && gHelpFeedbackName)
        if (std::wstring n = gHelpFeedbackName(); !n.empty()) return n;
    static const wchar_t* ws[] = {L"the Map workspace", L"the Data workspace", L"the Triggers workspace", L"the Assets workspace",
                                  L"the Project page", L"the Briefing workspace", L"the Assets workspace", L"the Help pages", L"the AI scripts workspace", L"the Screens page", L"the Elements workspace", L"the Properties page",
                                  L"the Players page", L"the Classic triggers page", L"the Map data page"};
    static_assert(std::size(ws) == size_t(Workspace::ClassicSettings) + 1);
    if (activeGameMod() && w == Workspace::Briefing) return L"the Campaign page";
    if (activeGameMod() && w == Workspace::Files) return L"the Files page";
    if (activeGameMod() && w == Workspace::Project) return L"the Mod page";
    return size_t(w) < std::size(ws) ? ws[size_t(w)] : L"StarDraft 2";
}

// The report's "Workspace:" line: the workspace and what it shows, in English (Map: the mode, the tileset and the size;
// Data: the table and the entry's number). No name that the user gave.
std::wstring feedbackWhereText() {
    std::wstring t = reportWorkspaceName(gWorkspace), what;
    const auto size = [](const auto& ed) {
        return std::wstring(kTilesetNames[ed.era() & 7]) + L" " + std::to_wstring(ed.width()) + L" x " + std::to_wstring(ed.height());
    };
    if (gWorkspace == Workspace::Map) {
        if (appState().ed && appState().ed->isOpen()) what = std::wstring(kModeNames[int(appState().mode)]) + L" mode, " + size(*appState().ed);
        else what = L"start page";
    } else if (gWorkspace == Workspace::Data && dataState().datTab >= 0 && dataState().datTab < dataTabCount()) {
        const size_t tab = size_t(dataState().datTab);
        what = widen(dataTabName(int(tab)));
        if (tab < dataState().tabEntry.size()) what += L", entry " + std::to_wstring(dataState().tabEntry[tab]);
    }
    if (activeGameMod()) what += (what.empty() ? L"" : L", ") + std::wstring(L"in a mod");
    else if (activeProject()) what += (what.empty() ? L"" : L", ") + std::wstring(L"in a project");
    return what.empty() ? t : t + L" (" + what + L")";
}

std::mutex gSentMutex;  // sent.tsv: written by the thread that sends, read by the window
std::filesystem::path feedbackFolder() { return shellFeedbackFolder(); }

// The feedback sent from this computer (sent.tsv), the newest first: the issue number, its page, the title.
struct SentFeedback {
    long number;
    std::wstring page, title;
};
std::vector<SentFeedback> sentFeedback() {
    std::lock_guard<std::mutex> lock(gSentMutex);
    std::vector<SentFeedback> out;
    std::ifstream in(feedbackFolder() / "sent.tsv", std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos) continue;
        out.push_back({std::strtol(line.c_str(), nullptr, 10), widen(line.substr(a + 1, b - a - 1)), widen(line.substr(b + 1))});
    }
    std::reverse(out.begin(), out.end());
    return out;
}

// The screenshots' host (tools/feedback-shots/worker): a POST of a PNG with the issues token gives its address.
constexpr const char* kFeedbackShotsUrl = "https://shots.stardraft.app/";
// The largest PNG the host takes.
constexpr size_t kFeedbackShotMaxBytes = 3u * 1024 * 1024;

// The screenshot of a feedback file: the PNG next to it, with the same name.
std::filesystem::path feedbackShotFile(const std::filesystem::path& file) {
    std::filesystem::path p = file;
    return p.replace_extension(".png");
}

// Writes `p` as the PNG `file`, made smaller until the host takes it (kFeedbackShotMaxBytes). False: no file.
bool feedbackWriteShot(const std::filesystem::path& file, FeedbackPicture p) {
    std::error_code ec;
    for (int tries = 0; tries < 8 && !p.empty(); ++tries) {
        if (!stardraft::writePngFile(file, p.w, p.h, p.rgba)) break;
        const uintmax_t size = std::filesystem::file_size(file, ec);
        if (!ec && size <= kFeedbackShotMaxBytes) return true;
        feedbackPictureShrink(p, std::max(64, int(std::max(p.w, p.h) * 0.75)));
    }
    std::filesystem::remove(file, ec);
    return false;
}

// An upload's result: the address (Uploaded), a failure to try again at the next start (Later: no answer, a server
// error, too many uploads), or a refusal that the next try gets too (Refused: the feedback then goes without it).
enum class ShotUpload { Uploaded, Later, Refused };

// Uploads the PNG `png`; `url` is its address when it was uploaded.
ShotUpload feedbackUploadShot(const std::filesystem::path& png, std::string& url) {
    std::ifstream in(png, std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>(in), {});
    if (bytes.size() < 8 || bytes.size() > kFeedbackShotMaxBytes || bytes.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0) return ShotUpload::Refused;
    std::string reply;
    stardraft::platform::HttpRequest q;
    q.url = kFeedbackShotsUrl, q.method = "POST", q.accept = "application/json", q.contentType = "image/png";
    q.token = issueToken();
    q.body = std::move(bytes);
    const stardraft::platform::HttpReply r = stardraft::platform::httpRequest(q, &reply);
    if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) return ShotUpload::Refused;  // (a token the host does not know, a PNG it does not take)
    if (r.status != 201 || !r.complete) return ShotUpload::Later;
    const size_t a = reply.find("\"url\":\"");
    if (a == std::string::npos) return ShotUpload::Later;
    url = reply.substr(a + 7, reply.find('"', a + 7) - a - 7);
    // (only an address of the host, of letters, digits and the path's parts: it goes in the issue's text as it is)
    if (url.rfind(kFeedbackShotsUrl, 0) != 0 || url.size() > 200) return ShotUpload::Refused;
    for (char ch : url)
        if (!std::isalnum(static_cast<unsigned char>(ch)) && !std::strchr(":/._-", ch)) return ShotUpload::Refused;
    return ShotUpload::Uploaded;
}

// The feedback files that a thread sends now (or that the dialog's Send still writes): no other thread sends them.
std::mutex gSendingMutex;
std::set<std::filesystem::path>& feedbackSending() {
    static std::set<std::filesystem::path> s;
    return s;
}
// Takes `file` for this thread: false when another has it.
bool feedbackClaim(const std::filesystem::path& file) {
    std::lock_guard<std::mutex> lock(gSendingMutex);
    return feedbackSending().insert(file).second;
}
void feedbackRelease(const std::filesystem::path& file) {
    std::lock_guard<std::mutex> lock(gSendingMutex);
    feedbackSending().erase(file);
}

bool sendFeedbackClaimed(const std::filesystem::path& file);

// Sends one waiting feedback file (line 1: the title; then the body); deleted when it arrived. `claimed`: this thread
// has it already (feedbackClaim); else it takes it, and a file that another thread sends is left to that thread.
bool sendFeedbackFile(const std::filesystem::path& file, bool claimed = false) {
    if (!claimed && !feedbackClaim(file)) return false;
    const bool sent = sendFeedbackClaimed(file);
    feedbackRelease(file);
    return sent;
}

// A screenshot next to the file is uploaded first: its address goes in the file's text (above the "---" line) and the
// PNG is deleted, so that a second try does not upload it again. A PNG that the host refuses is deleted, and the
// feedback goes without it.
bool sendFeedbackClaimed(const std::filesystem::path& file) {
    if (issueToken().empty()) return false;
    std::ifstream in(file, std::ios::binary);
    std::string title, body;
    std::getline(in, title);
    body.assign(std::istreambuf_iterator<char>(in), {});
    const bool read = in.good() || in.eof();
    in.close();
    if (!read || title.empty()) return false;
    std::error_code ec;
    if (const std::filesystem::path png = feedbackShotFile(file); std::filesystem::exists(png, ec)) {
        std::string url;
        const ShotUpload up = feedbackUploadShot(png, url);
        if (up == ShotUpload::Later) return false;
        if (up == ShotUpload::Uploaded) {
            // (only the picture's name: the team opens it with the read key, SVC-112; nobody else can see it)
            std::string name = url.substr(url.rfind('/') + 1);
            if (name.size() > 4 && name.compare(name.size() - 4, 4, ".png") == 0) name.resize(name.size() - 4);
            const std::string line = "Screenshot: " + name + "\n\n";
            const size_t info = body.rfind("\n---\nOn: ");
            if (info == std::string::npos) body += "\n" + line;
            else body.insert(info + 1, line);
            // (a new file, then put in the old one's place: a program that ends in the middle keeps the old one)
            std::filesystem::path tmp = file;
            tmp.replace_extension(".tmp");
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << title << "\n" << body;
            out.close();
            if (!out) return false;
            std::filesystem::rename(tmp, file, ec);
            if (ec) return std::filesystem::remove(tmp, ec), false;
        }
        std::filesystem::remove(png, ec);
    }
    std::string reply;
    stardraft::platform::HttpRequest q;
    q.url = "https://api.github.com/repos/" + narrow(kIssueRepo) + "/issues", q.method = "POST", q.accept = "application/vnd.github+json";
    q.token = issueToken();
    q.body = "{\"title\":" + jsonText(title) + ",\"body\":" + jsonText(body) + ",\"labels\":[\"feedback\"]}";
    const stardraft::platform::HttpReply r = stardraft::platform::httpRequest(q, &reply);
    // A reply that was not read completely, or has no link, keeps the file: the next start sends it again (a possible
    // second issue is better than a lost note).
    if (r.status != 201 || !r.complete) return false;
    // The issue's number and page (the first "html_url" of the reply is the issue's), kept in sent.tsv: one line each,
    // "number<TAB>page<TAB>title", so the feedback window can list them.
    long number = 0;
    std::string page;
    if (const size_t a = reply.find("\"number\":"); a != std::string::npos) number = std::strtol(reply.c_str() + a + 9, nullptr, 10);
    if (const size_t a = reply.find("\"html_url\":\""); a != std::string::npos) page = reply.substr(a + 12, reply.find('"', a + 12) - a - 12);
    if (number <= 0 || page.empty()) return false;
    {
        std::lock_guard<std::mutex> lock(gSentMutex);
        std::ofstream(feedbackFolder() / "sent.tsv", std::ios::binary | std::ios::app) << number << '\t' << page << '\t' << title << '\n';
    }
    std::filesystem::remove(file, ec);
    return true;
}

// A note that waits to go: a .txt file. The list of the sent ones is not one (sent.tsv; sent.txt in the builds of
// 2026-10-11, which sent that list as an issue).
bool waitingFeedbackFile(const std::filesystem::path& p) { return p.extension() == ".txt" && p.filename() != "sent.txt"; }

// At start, on a thread: feedback that could not go before.
void sendPendingFeedback() {
    if (issueToken().empty()) return;
    std::thread([] {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(feedbackFolder(), ec))
            if (waitingFeedbackFile(e.path())) sendFeedbackFile(e.path());
    }).detach();
}

// Writes the feedback to a file (it waits there if it cannot go now); returns the file. `place`: the window and the parts
// that `on` is in ("Program options > Overlays"; empty: no line); `where`: the workspace;
// `build`: "built <date>"; `system`: the system and its version. The file is taken (feedbackClaim) for the dialog's
// Send: feedbackSend writes its screenshot and gives it back.
std::filesystem::path feedbackWriteFile(const std::wstring& on, const std::wstring& place, const std::wstring& typed, const std::wstring& where, const std::string& build,
                                        const std::string& system) {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    const int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    std::tm t{};
    if (const std::tm* lt = std::localtime(&tt)) t = *lt;
    char stamp[40];
    std::snprintf(stamp, sizeof stamp, "%04d%02d%02d-%02d%02d%02d-%03d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, ms);
    std::error_code ec;
    std::filesystem::create_directories(feedbackFolder(), ec);
    const std::filesystem::path file = feedbackFolder() / (std::string(stamp) + ".txt");
    feedbackClaim(file);  // (before it is on disk: a thread that sends the waiting feedback leaves it)
    std::string body = narrow(typed);
    std::erase(body, '\r');
    const std::string summary = narrow(feedbackShort(typed));
    std::ofstream(file, std::ios::binary) << "Feedback on " << narrow(on) << ": " << summary << "\n"
                                          << body << "\n\n---\nOn: " << narrow(on) << (place.empty() ? "" : "\nIn: " + narrow(place)) << "\nWorkspace: " << narrow(where) << "\nStarDraft " << stardraft::buildVersion() << ", "
                                          << build << ", commit " << stardraft::buildCommit() << "\n" << system << "\n" << reportPluginsLine(true) << "\n";
    return file;
}

// After a feedback send (on the UI thread): sent, or kept for the next start.
void feedbackSentResult(bool sent) {
    // A build made here has no token: it cannot send, so say that and where the feedback is.
    if (sent) {  // its issue: the number in the status bar, the page in the log (Help > Report feedback > Your feedback lists them)
        const auto list = sentFeedback();
        if (!list.empty()) {
            setMessage(L"Sent the feedback as #" + std::to_wstring(list[0].number) + L". Thank you.");
            shellLogLine(L"Feedback #" + std::to_wstring(list[0].number) + L": " + list[0].page);
        } else {
            setMessage(L"Sent the feedback. Thank you.");
        }
    } else {
        setMessage(issueToken().empty() ? L"This build cannot send feedback. The feedback is in " + feedbackFolder().wstring()
                                        : L"Could not send the feedback now. It is sent at the next start.");
    }
    if (sent) sendPendingFeedback();  // GitHub can be reached now: feedback that waits goes too
}

// The dialog's Send: `file` (feedbackWriteFile's) goes on a thread; the dialog shows the spinner, then the result.
// `stillOpen` (on the UI thread, after the send) gives the dialog that sent it while it is open, else null: the result
// then goes only to the status bar.
// `shot`: the screenshot (or null), written as the PNG next to the file (feedbackShotFile) on the thread that sends.
void feedbackSend(FeedbackView& v, const std::filesystem::path& file, std::function<FeedbackView*()> stillOpen, const FeedbackPicture* shot = nullptr) {
    auto picture = shot && !shot->empty() ? std::make_shared<const FeedbackPicture>(*shot) : nullptr;
    // A build made here has no token: it cannot send, so the note says where the feedback is.
    if (issueToken().empty()) {
        if (picture) feedbackWriteShot(feedbackShotFile(file), *picture);
        feedbackRelease(file);
        v.sending(L"");
        v.done(false, 0, L"");
        v.showStatus(L"This build cannot send feedback. The feedback is in " + file.wstring() + L".");
        return;
    }
    v.sending(L"Sending your feedback\x2026");
    setMessage(L"Sending the feedback\x2026");
    std::thread([file, stillOpen, picture] {
        if (picture) feedbackWriteShot(feedbackShotFile(file), *picture);  // (here: a large picture takes a while)
        const bool sent = sendFeedbackFile(file, true);
        long number = 0;
        std::wstring page;
        if (sent)
            if (const auto list = sentFeedback(); !list.empty()) {
                number = list[0].number;
                page = L"https://github.com/" + std::wstring(kIssueRepo) + L"/issues/" + std::to_wstring(number);
            }
        shellPost([sent, number, page, stillOpen] {  // on the UI thread: the dialog (when it is still open), then the result
            if (FeedbackView* open = stillOpen()) open->done(sent, number, page);
            feedbackSentResult(sent);
        });
    }).detach();
}
