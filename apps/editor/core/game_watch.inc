// StarDraft looks at the map in a running StarCraft and finds the block behind an EUD error (PRJ-132): the library reads
// the game (stardraft/game_watch.h), this file says when and shows the result. After a build with Trace build on (Debug
// mode), a thread waits for StarCraft, finds the map in its memory, and reads the line that runs. When the game stops in the
// middle of a line, the Log says which one and with which error, and the Triggers workspace shows the block. Included by
// core.inc after project_page.inc.

inline std::atomic<unsigned> gGameWatch{0};  // the watch that is on: a new one, or a stop, ends the one before

// Where the game stopped: the Log's line, and the block (a script of the user's own opens at the page's link only).
void gameWatchShow(const stardraft::gamewatch::Watch::Stop& stop, const fs::path& folder) {
    std::wstring text = tr(stop.code ? L"StarCraft stopped with an EUD error" : L"StarCraft stopped in the middle of the triggers");
    if (stop.code) {
        wchar_t at[64];
        std::swprintf(at, 64, L" (0x%08X)", unsigned(*stop.code));
        text += at;
    }
    // The line that stopped it can be in StarDraft's library (sdlib.eps): the block is the nearest line that called it.
    const fs::path code = folder / "generated" / "triggers.eps";
    for (const auto& l : stop.lines) {
        if (!eptrace::sameFile(l.file, code) || trigCodeLineName(l.line).empty()) continue;
        const std::wstring where = trigCodeLineName(l.line);
        shellLogError(text + L": " + where + L"  (" + widen("Module \"triggers\" Line " + std::to_string(l.line)) + L")");  // (the Log makes a link of it: logLinks)
        trigShowCodeLine(l.line);
        return;
    }
    for (const auto& l : stop.lines) {
        if (l.file.parent_path().filename() == "generated") continue;
        text += L": " + l.file.filename().wstring() + L":" + std::to_wstring(l.line) + (l.function.empty() ? L"" : L"  " + widen(l.function));
        break;
    }
    shellLogError(text);
}

void gameWatchStop() { ++gGameWatch; }

// Starts after a build with the trace (buildFinished).
void gameWatchStart(const EudProject& pr) {
    const unsigned mine = ++gGameWatch;
    stardraft::gamewatch::TraceMap map;
    if (!pr.traceBuild() || !stardraft::gamewatch::readTraceMap(pr.traceMap(), map)) return;
    std::thread([mine, map = std::move(map), folder = fs::path(pr.folder())] {
        namespace gw = stardraft::gamewatch;
        const auto stopped = [mine] { return gGameWatch != mine; };
        const auto wait = [&](int ms) {
            for (; ms > 0 && !stopped(); ms -= 100) std::this_thread::sleep_for(std::chrono::milliseconds(std::min(ms, 100)));
        };
        const auto post = [&](std::function<void()> fn) {
            shellPost([mine, fn = std::move(fn)] {
                if (gGameWatch == mine) fn();
            });
        };
        gw::Watch watch(map);
        std::unique_ptr<gw::Memory> game;
        bool refused = false;
        while (!stopped()) {
            if (!game || !game->running()) {
                game.reset();
                std::string error;
                for (const uint32_t id : gw::processes("StarCraft.exe"))
                    if ((game = gw::open(id, error))) break;
                if (!game) {
                    if (!error.empty() && !refused && gw::processes("StarCraft.exe").size()) refused = true, post([error] { shellLogError(trMessage(error)); });
                    wait(2000);
                    continue;
                }
            }
            if (!watch.find(*game, stopped)) {  // (in the menus or in another map: all of the memory is read, so not often)
                wait(4000);
                continue;
            }
            post([] { shellLogLine(tr(L"StarDraft found the map in StarCraft. If an EUD error stops the game, StarDraft shows the block.")); });
            for (gw::Watch::State s = gw::Watch::State::Plays; s != gw::Watch::State::Gone && !stopped();) {
                gw::Watch::Stop stop;
                s = watch.poll(*game, gw::Watch::Clock::now(), stop);
                if (!stop.lines.empty()) post([stop, folder] { gameWatchShow(stop, folder); });
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            wait(2000);
        }
    }).detach();
}

// The code of the EUD error that a running StarCraft shows now, for Find EUD error ("" when there is none, or more than one).
std::wstring gameErrorCode() {
    namespace gw = stardraft::gamewatch;
    const auto end = gw::Watch::Clock::now() + std::chrono::milliseconds(1500);
    std::set<uint32_t> codes;
    for (const uint32_t id : gw::processes("StarCraft.exe")) {
        std::string error;
        if (const auto game = gw::open(id, error)) codes.merge(gw::errorCodes(*game, [end] { return gw::Watch::Clock::now() > end; }));
    }
    if (codes.size() != 1) return L"";
    wchar_t text[16];
    std::swprintf(text, 16, L"0x%08X", unsigned(*codes.begin()));
    return text;
}
