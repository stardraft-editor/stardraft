#pragma once

// StarDraft-dev-launcher.exe's part before the start: is the checkout on master, has it the newest commits (it takes them, with a merge
// when the checkout has commits of its own), do the sources need a build (it makes the quick one: CMakeLists.txt, stardraft_quick). A window says
// what goes on, with a log of what Git and the build write: it is there at once, and stays until the window of StarDraft is.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>

// (the controls of today's Windows; the moving progress bar needs them)
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace update {

namespace fs = std::filesystem;

struct Window {
    HWND hwnd = nullptr, text = nullptr, bar = nullptr, log = nullptr;
    std::mutex lock;
    std::wstring line, fresh;  // what goes on now, and the log's lines that the window does not show yet (worker thread to window)
    int percent = -1;          // (of the step in `line`; -1: not known, the bar moves)
    std::atomic<bool> done{false}, start{false}, skip{false}, closed{false};
    void say(const std::wstring& s, int p = -1) {
        std::lock_guard g(lock);
        if (s == line && p == percent) return;
        line = s, percent = p;
        PostMessageW(hwnd, WM_APP, 0, 0);
    }
    void note(const std::wstring& s) {  // (whole lines: those of commands that run at once do not mix)
        std::lock_guard g(lock);
        fresh += s + L"\r\n";
        PostMessageW(hwnd, WM_APP, 0, 0);
    }
};

// (Git writes UTF-8; the compiler can write the console's code page)
inline std::wstring wide(const std::string& s) {
    UINT page = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int n = MultiByteToWideChar(page, flags, s.data(), int(s.size()), nullptr, 0);
    if (!n) page = CP_OEMCP, flags = 0, n = MultiByteToWideChar(page, flags, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(page, flags, s.data(), int(s.size()), w.data(), n);
    return w;
}
inline std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

// The lines of a command's output while it runs: `line` gets each whole one, `part` one that the next one replaces (Git's
// "Receiving objects:  45%", which ends with \r).
struct Lines {
    std::function<void(const std::string&)> line, part;
    std::string rest;
    void add(const std::string& s) {
        rest += s;
        size_t from = 0;
        for (size_t at; (at = rest.find_first_of("\r\n", from)) != std::string::npos;) {
            if (rest[at] == '\r' && at + 1 == rest.size()) break;  // (\r\n or \r: the next piece tells)
            const bool whole = rest[at] == '\n' || rest[at + 1] == '\n';
            (whole ? line : part)(rest.substr(from, at - from));
            from = at + (rest[at] == '\r' && whole ? 2 : 1);
        }
        rest.erase(0, from);
    }
    void end() {
        if (const std::string last = trimmed(rest); !last.empty()) line(last);
        rest.clear();
    }
};

// Runs a command with no window. Its output goes into the file `log`, then into `out`, and into `live` while it runs. (A file, not a
// pipe: the build goes on when this launcher ends, and a pipe with no reader would stop it.) `tick` is called while it runs.
// The exit code; -1: it did not start, or it took longer than `ms` (then it is ended).
inline int run(std::wstring cmd, const fs::path& dir, std::string* out, const fs::path& log = {}, DWORD ms = INFINITE, Lines* live = nullptr, const std::function<void()>& tick = {}) {
    static std::atomic<int> runs{0};  // (several run at once)
    const fs::path file = log.empty() ? fs::temp_directory_path() / (L"stardraft-dev-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++runs) + L".txt") : log;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES, si.hStdOutput = si.hStdError = f;
    PROCESS_INFORMATION pi{};
    DWORD code = DWORD(-1);
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
        HANDLE now = live ? CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr) : INVALID_HANDLE_VALUE;
        const auto read = [&] {
            char piece[4096];
            for (DWORD n = 0; now != INVALID_HANDLE_VALUE && ReadFile(now, piece, sizeof piece, &n, nullptr) && n;) live->add(std::string(piece, n));
        };
        const ULONGLONG began = GetTickCount64();
        DWORD state = WAIT_TIMEOUT;
        while (state == WAIT_TIMEOUT && (ms == INFINITE || GetTickCount64() - began < ms)) {
            state = WaitForSingleObject(pi.hProcess, live || tick ? 50 : ms);
            read();
            if (tick) tick();
        }
        if (state == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
        else TerminateProcess(pi.hProcess, 1);
        if (live) live->end();
        if (now != INVALID_HANDLE_VALUE) CloseHandle(now);
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    }
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (out) {
        std::ifstream in(file, std::ios::binary);
        out->assign(std::istreambuf_iterator<char>(in), {});
    }
    std::error_code ec;
    if (log.empty()) fs::remove(file, ec);
    return int(code);
}

// The newest change of what the editor is built from (not this launcher and the command-line program).
inline fs::file_time_type newestSource(const fs::path& root) {
    std::error_code ec;
    fs::file_time_type newest = fs::last_write_time(root / L"CMakeLists.txt", ec);
    for (const wchar_t* dir : {L"src", L"include", L"apps", L"shaders", L"third_party", L"tools\\sim", L"tools\\map_lab"})
        for (auto it = fs::recursive_directory_iterator(root / dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const std::wstring x = it->path().extension().wstring(), n = it->path().filename().wstring();
            if ((n == L"latest" || n == L"cli") && it.depth() == 0) {
                it.disable_recursion_pending();
                continue;
            }
            if (x != L".md" && x != L".tsv" && x != L".py" && it->is_regular_file(ec)) newest = (std::max)(newest, it->last_write_time(ec));
        }
    return newest;
}

inline bool compilerRuns() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{sizeof e};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) found = !_wcsicmp(e.szExeFile, L"cl.exe") || !_wcsicmp(e.szExeFile, L"link.exe");
    CloseHandle(snap);
    return found;
}

// The builds of the editor in the build folder: the whole one (stardraft-testing.exe) and the quick one that this launcher makes.
struct Builds {
    fs::path full, quick, stamp;
    static fs::file_time_type at(const fs::path& p) {
        std::error_code ec;
        const auto t = fs::last_write_time(p, ec);
        return ec ? (fs::file_time_type::min)() : t;
    }
    // One that has every source up to `newest`; else empty. (The quick one's stamp says it. The whole one: a source that is some
    // minutes older than it was there when its build began.)
    fs::path with(fs::file_time_type newest) const {
        std::error_code ec;
        const bool q = fs::exists(quick, ec) && at(stamp) >= newest, f = fs::exists(full, ec) && at(full) > newest + std::chrono::minutes(4);
        return f ? full : q ? quick : fs::path();
    }
    fs::path newest() const {
        std::error_code ec;
        if (!fs::exists(quick, ec)) return fs::exists(full, ec) ? full : fs::path();
        return at(full) > at(quick) ? full : quick;
    }
};

enum class Answer { stop, here, discard };
// A problem with the checkout: go on with what is here, or put master as GitHub has it in its place (only with a click on that button).
inline Answer askCheckout(HWND owner, const std::wstring& title, const std::wstring& text, const wchar_t* here, bool discard) {
    const TASKDIALOG_BUTTON buttons[] = {{100, here}, {101, L"Discard local changes"}};
    TASKDIALOGCONFIG c{};
    c.cbSize = sizeof c, c.hwndParent = owner, c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    c.pszWindowTitle = L"StarDraft Dev Launcher", c.pszMainIcon = TD_WARNING_ICON, c.pszMainInstruction = title.c_str(), c.pszContent = text.c_str();
    c.pButtons = buttons, c.cButtons = discard ? 2 : 1, c.nDefaultButton = 100, c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    if (discard) c.pszFooter = L"Discard local changes: the checkout becomes master as it is on GitHub. Git keeps your changes in a stash and your commits in a branch.";
    int pressed = 0;
    if (FAILED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr))) return Answer::stop;
    return pressed == 100 ? Answer::here : pressed == 101 ? Answer::discard : Answer::stop;
}

// The worker: the editor to start (empty: none).
inline fs::path work(Window& w, const fs::path& root, const fs::path& bin, const std::wstring& cmake, const Builds& builds) {
    const auto left = [&] { return w.skip || w.closed; };  // (the user did not wait: no question comes any more)
    const auto ask = [&](const std::wstring& title, const std::wstring& text, const wchar_t* here = L"Build what is here", bool discard = true) {
        return left() ? Answer::stop : askCheckout(w.hwnd, title, text, here, discard);
    };
    const auto count = [](const std::string& n, const wchar_t* what) { return wide(n) + L" " + what + (n == "1" ? L"" : L"s"); };
    const std::wstring gitCommand = L"git -c gc.auto=0 -c maintenance.auto=false ";
    const auto git = [&](const std::wstring& args, std::string* o, DWORD ms = INFINITE) { return run(gitCommand + args, root, o, {}, ms); };
    // The same for what changes the checkout: the log has the command and what Git writes, the bar has Git's own percentages.
    const auto gitShown = [&](const std::wstring& args, std::string* o, DWORD ms = INFINITE) {
        w.note(L"> git " + args);
        std::wstring step;
        {
            std::lock_guard g(w.lock);
            step = w.line;
        }
        Lines lines{[&](const std::string& l) { w.note(wide(l)); },
                    [&](const std::string& l) {
                        const size_t sign = l.find('%'), digits = sign == std::string::npos ? sign : l.find_last_not_of("0123456789", sign - 1);
                        if (sign == std::string::npos || digits == std::string::npos) return;
                        const int p = std::atoi(l.c_str() + digits + 1);
                        if (l.rfind("Receiving objects", 0) == 0) w.say(step + L" " + std::to_wstring(p) + L"%", p);
                        else if (l.rfind("Resolving deltas", 0) == 0) w.say(step + L" Resolving deltas: " + std::to_wstring(p) + L"%", p);
                    },
                    {}};
        return run(gitCommand + args, root, o, {}, ms, &lines);
    };
    // The checkout becomes GitHub's master. Nothing is lost: changed and new files go into a stash, commits that no other branch has into a
    // branch. (Ignored files, such as the build folder, stay.) No: Git could not do it, and the log says why.
    const auto discardAll = [&] {
        w.say(L"Discarding local changes\x2026");
        gitShown(L"fetch --progress origin master", nullptr, 60000);  // (no connection: the master of the last time)
        std::string on, changed;
        if (git(L"rev-parse --abbrev-ref HEAD", &on) != 0 || git(L"status --porcelain", &changed) != 0) return false;
        const std::wstring from = trimmed(on) == "master" || trimmed(on) == "HEAD" ? L"HEAD" : L"refs/heads/master";
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t kept[64];
        swprintf(kept, 64, L"before-discard-%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        const bool commits = git(L"rev-parse -q --verify " + from, nullptr) == 0 && git(L"merge-base --is-ancestor " + from + L" origin/master", nullptr) != 0;
        if (commits && gitShown(std::wstring(L"branch ") + kept + L" " + from, nullptr) != 0) return false;
        const bool files = !trimmed(changed).empty();
        if (files && gitShown(L"stash push --include-untracked -m \"Before discard\"", nullptr) != 0) return false;
        if (gitShown(L"checkout --no-track -B master origin/master", nullptr) != 0) return false;
        w.note(L"Discarded local changes");
        if (files) w.note(L"  To get the files back: git stash pop");
        if (commits) w.note(std::wstring(L"  The commits are in the branch ") + kept);
        return true;
    };
    const auto couldNotDiscard = [&] {
        w.note(L"Could not discard local changes");
        if (!left()) MessageBoxW(w.hwnd, L"Could not discard local changes. The log shows why.", L"StarDraft Dev Launcher", MB_ICONERROR);
        return fs::path();
    };
    SetEnvironmentVariableW(L"GIT_TERMINAL_PROMPT", L"0"), SetEnvironmentVariableW(L"GCM_INTERACTIVE", L"never");  // (no question for a password)
    w.say(L"Checking master\x2026");
    w.note(L"> git ls-remote origin refs/heads/master");
    // At the same time: the newest commit on GitHub (a question of half a second, no download), what is here, and the sources' times.
    std::string out, remote, branch, head;
    auto asked = std::async(std::launch::async, [&] { return git(L"ls-remote origin refs/heads/master", &remote, 5000); });
    auto here = std::async(std::launch::async, [&] { return git(L"rev-parse --abbrev-ref HEAD", &branch); });
    auto commit = std::async(std::launch::async, [&] { return git(L"rev-parse HEAD", &head); });
    auto scanned = std::async(std::launch::async, [&] { return newestSource(root); });
    const bool gitHere = here.get() == 0, answered = asked.get() == 0;
    const size_t name = remote.find("\trefs/heads/master");  // (a warning of Git or ssh can come before the answer)
    const bool reached = answered && name != std::string::npos && name >= 40;
    commit.get();
    fs::file_time_type newest = scanned.get();
    branch = trimmed(branch), head = trimmed(head), remote = reached ? remote.substr(name - 40, 40) : std::string();
    if (reached) w.note(L"GitHub: " + wide(remote.substr(0, 9)) + (head.size() >= 40 ? L", this checkout: " + wide(head.substr(0, 9)) : L""));
    if (!gitHere) {
        w.note(L"Git did not answer: the version is not checked");
    } else if (branch != "master") {
        const Answer a = ask(L"The checkout is on " + (branch == "HEAD" ? std::wstring(L"no branch") : wide(branch)) + L", not on master", L"Build and start it anyway?");
        if (a == Answer::stop) return {};
        if (a == Answer::discard) {
            if (!discardAll()) return couldNotDiscard();
            newest = newestSource(root);
        } else {
            w.note(L"On " + wide(branch) + L", not on master");
        }
    } else if (!reached) {
        w.note(L"Could not reach GitHub: the newest commits are not checked");
    } else if (remote == head || git(L"merge-base --is-ancestor " + wide(remote) + L" HEAD", &out) == 0) {
        w.note(L"On master, up to date");
    } else if (w.say(L"Pulling\x2026"), gitShown(L"fetch --progress origin master", &out, 60000) != 0) {
        w.note(L"Could not get the newest commits from GitHub");
    } else {
        std::string behind, ahead;
        git(L"rev-list --count HEAD..origin/master", &behind), git(L"rev-list --count origin/master..HEAD", &ahead);
        behind = trimmed(behind), ahead = trimmed(ahead);
        std::string titles;
        git(L"log --no-merges --max-count=20 --format=\"  %h %s\" HEAD..origin/master", &titles);
        w.note(count(behind, L"newer commit") + (std::atoi(behind.c_str()) > 20 ? L", the newest 20:" : L":"));
        Lines{[&](const std::string& l) { w.note(wide(l)); }, [](const std::string&) {}, {}}.add(titles);
        // Commits that only this checkout has: a merge, not a rebase (which would change them, and needs a checkout with no
        // changed files). merge-tree tries it with no file touched, so a conflict (1) leaves the checkout as it was. (A git
        // before 2.38 has no such merge-tree: the merge itself is the try.)
        const bool own = ahead != "0";
        const auto merging = [&] { return git(L"rev-parse -q --verify MERGE_HEAD", nullptr) == 0; };
        const bool before = own && merging();  // (the user's own merge that is not done: it stays)
        const auto merge = [&] {
            if (!own) return gitShown(L"merge --ff-only --no-stat origin/master", &out) == 0;
            if (gitShown(L"merge --no-edit --no-stat -m \"Merge the newest master\" origin/master", &out) == 0) return true;
            if (!before && merging()) gitShown(L"merge --abort", nullptr);  // (a conflict, a hook or a signature stopped it)
            return false;
        };
        if (own && git(L"merge-tree --write-tree --name-only --no-messages HEAD origin/master", &out) == 1) {
            const size_t files = out.find('\n');  // (the first line is the tree)
            const Answer a = ask(L"Your commits and the newer ones on GitHub change the same lines",
                                 L"Newer on GitHub: " + count(behind, L"commit") + L". Only here: " + count(ahead, L"commit") + L".\n\n" +
                                     wide(trimmed(files == std::string::npos ? out : out.substr(files + 1)).substr(0, 700)) + L"\n\nNothing was merged. Build and start what is here?");
            if (a == Answer::stop) return {};
            if (a == Answer::discard) {
                if (!discardAll()) return couldNotDiscard();
                newest = newestSource(root);
            } else {
                w.note(L"On master, " + count(behind, L"commit") + L" behind");
            }
        } else if (merge()) {
            w.note((own ? L"Merged " : L"Pulled ") + count(behind, L"commit")), newest = newestSource(root);
        } else {
            const Answer a = ask(L"Could not pull " + count(behind, L"commit"), wide(trimmed(out).substr(0, 700)) + L"\n\nBuild and start what is here?");
            if (a == Answer::stop) return {};
            if (a == Answer::discard && !discardAll()) return couldNotDiscard();
            if (a == Answer::discard) newest = newestSource(root);
        }
    }
    if (left()) return {};
    if (const fs::path ready = builds.with(newest); !ready.empty()) return w.note(L"No changes to build"), ready;
    if (compilerRuns()) {
        while (compilerRuns() && !left()) w.say(L"Waiting for another build\x2026"), Sleep(300);
        newest = newestSource(root);
        if (const fs::path ready = builds.with(newest); !ready.empty()) return ready;
    }
    if (left()) return {};
    // The bar: Ninja's own count ("[12/340]"), else the time of the last build (MSBuild does not say how much there is to do).
    int last = 0, percent = -1;
    {
        std::ifstream in(builds.stamp);
        std::string first;
        if (std::getline(in, first)) in >> last;
    }
    const ULONGLONG began = GetTickCount64();
    const auto seconds = [&] { return int((GetTickCount64() - began) / 1000); };
    std::wstring file;  // (the source that the compiler began last)
    const auto building = [&] {
        const int now = seconds(), p = percent >= 0 ? percent : last > 0 ? (std::min)(95, now * 100 / last) : -1;
        w.say(L"Building\x2026 " + file + (file.empty() ? L"" : L", ") + std::to_wstring(now) + L" s" + (last > 0 ? L" (last build: " + std::to_wstring(last) + L" s)" : L""), p);
    };
    building();
    const fs::path log = bin / L"dev-build.log";
    std::string prefix = root.string() + "\\";  // (the log's paths are from the checkout's folder)
    Lines lines{[&](const std::string& l) {
                    std::string s = l;
                    for (size_t at = 0; (at = s.find(prefix, at)) != std::string::npos;) s.erase(at, prefix.size());
                    w.note(wide(s));
                    int n = 0, all = 0;
                    if (std::sscanf(s.c_str(), "[%d/%d]", &n, &all) == 2 && all > 0) percent = n * 100 / all;
                    // (MSBuild: a line with only the file's name)
                    const size_t from = s.find_first_not_of(' '), dot = s.rfind('.');
                    if (from == std::string::npos || dot == std::string::npos || s.find_first_of(" :\\/", from) != std::string::npos) return;
                    if (const std::string x = s.substr(dot); x == ".cpp" || x == ".cxx" || x == ".cc" || x == ".c") file = wide(s.substr(from));
                },
                [](const std::string&) {},
                {}};
    w.note(L"> cmake --build build --config Release --target stardraft_quick --parallel");
    const int code = run(L"\"" + cmake + L"\" --build \"" + bin.wstring() + L"\" --config Release --target stardraft_quick --parallel", bin, &out, log, INFINITE, &lines, building);
    std::error_code ec;
    if (code == 0) {
        std::ofstream(builds.stamp) << "The quick build has the sources up to this file's time (StarDraft-dev-launcher.exe). The last build's seconds:\n" << (std::max)(1, seconds()) << "\n";
        fs::last_write_time(builds.stamp, newest, ec);
        return w.note(L"Built in " + std::to_wstring(seconds()) + L" s"), builds.quick;
    }
    w.note(L"The build failed");
    std::wstring first;  // (the first error of the log)
    for (size_t at = 0; at < out.size() && first.empty();) {
        const size_t end = (std::min)(out.find('\n', at), out.size());
        const std::string l = out.substr(at, end - at);
        if (l.find(": error ") != std::string::npos || l.find(": fatal error ") != std::string::npos || l.find("CMake Error") != std::string::npos) first = wide(trimmed(l.substr(0, 400)));
        at = end + 1;
    }
    const std::wstring what = first + (first.empty() ? L"" : L"\n\n") + L"The log: " + log.wstring();
    // Local changes can be the reason: with them, there is a button that discards them and builds again.
    std::string changed, on;
    git(L"status --porcelain", &changed), git(L"rev-parse --abbrev-ref HEAD", &on);
    const bool local = gitHere && (!trimmed(changed).empty() || trimmed(on) != "master" || git(L"merge-base --is-ancestor HEAD origin/master", nullptr) != 0);
    const fs::path old = builds.newest();
    if (old.empty() && !local) {
        if (!left()) MessageBoxW(w.hwnd, (L"The build failed\n\n" + what).c_str(), L"StarDraft Dev Launcher", MB_ICONERROR);
        return {};
    }
    const Answer a = ask(L"The build failed", what, old.empty() ? L"Build again" : L"Start last build", local);
    if (a == Answer::stop) return {};
    if (a == Answer::here && !old.empty()) return old;
    if (a == Answer::discard && !discardAll()) return couldNotDiscard();
    return work(w, root, bin, cmake, builds);
}

constexpr COLORREF kGround = RGB(30, 41, 59), kLogGround = RGB(15, 23, 42), kInk = RGB(226, 232, 240);  // (blue: not the program's own look)
inline HBRUSH ground() {
    static const HBRUSH b = CreateSolidBrush(kGround);
    return b;
}
inline HBRUSH logGround() {
    static const HBRUSH b = CreateSolidBrush(kLogGround);
    return b;
}
// New lines at the log's end. It follows them, but not while the user reads further up; a selection (to copy) stays.
inline void append(HWND log, const std::wstring& s) {
    SCROLLINFO at{sizeof at, SIF_ALL};
    GetScrollInfo(log, SB_VERT, &at);
    const bool follow = at.nPos + int(at.nPage) >= at.nMax;
    const LRESULT top = SendMessageW(log, EM_GETFIRSTVISIBLELINE, 0, 0);
    DWORD a = 0, b = 0;
    SendMessageW(log, EM_GETSEL, WPARAM(&a), LPARAM(&b));
    SendMessageW(log, WM_SETREDRAW, FALSE, 0);
    const int end = GetWindowTextLengthW(log);
    SendMessageW(log, EM_SETSEL, WPARAM(end), end);
    SendMessageW(log, EM_REPLACESEL, FALSE, LPARAM(s.c_str()));
    if (a != b) SendMessageW(log, EM_SETSEL, a, b);
    if (follow) SendMessageW(log, WM_VSCROLL, SB_BOTTOM, 0);
    else SendMessageW(log, EM_LINESCROLL, 0, top - SendMessageW(log, EM_GETFIRSTVISIBLELINE, 0, 0));
    SendMessageW(log, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(log, nullptr, TRUE);
}
inline void showPercent(HWND bar, int percent) {
    const LONG_PTR style = GetWindowLongPtrW(bar, GWL_STYLE);
    const bool moving = style & PBS_MARQUEE;
    if (moving != (percent < 0)) {
        SetWindowLongPtrW(bar, GWL_STYLE, style ^ PBS_MARQUEE);
        SendMessageW(bar, PBM_SETMARQUEE, percent < 0, 30);
    }
    if (percent >= 0) SendMessageW(bar, PBM_SETPOS, percent, 0);
}
inline LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    Window* w = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (w && m == WM_APP) {
        std::wstring line, fresh;
        int percent;
        {
            std::lock_guard g(w->lock);
            line = w->line, percent = w->percent, fresh.swap(w->fresh);
        }
        SetWindowTextW(w->text, line.c_str());
        showPercent(w->bar, percent);
        if (!fresh.empty()) append(w->log, fresh);
        return 0;
    }
    if (w && m == WM_COMMAND && LOWORD(wp) == IDOK) return w->skip = true, 0;
    if (w && (m == WM_CLOSE || (m == WM_COMMAND && LOWORD(wp) == IDCANCEL))) return w->closed = true, 0;
    if (w && m == WM_CTLCOLORSTATIC && HWND(lp) == w->log) return SetBkColor(HDC(wp), kLogGround), SetTextColor(HDC(wp), kInk), LRESULT(logGround());
    if (m == WM_CTLCOLORSTATIC || m == WM_CTLCOLORBTN) return SetBkMode(HDC(wp), TRANSPARENT), SetTextColor(HDC(wp), kInk), LRESULT(ground());
    return DefWindowProcW(h, m, wp, lp);
}

inline Window& window() {
    static Window w;  // (the worker can outlive the call)
    return w;
}

// The editor to start; empty: none (the user said no, or closed the window). A build that runs goes on in its own process.
inline fs::path checkAndBuild(HINSTANCE inst, const fs::path& root, const fs::path& bin, const std::wstring& cmake, const Builds& builds) {
    static HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\StarDraftDevLauncher");  // (a second click: the first one's window comes to the front)
    if (one && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND h = FindWindowW(L"StarDraftDev", nullptr)) SetForegroundWindow(h);
        return {};
    }
    SetProcessDPIAware();
    HDC dc = GetDC(nullptr);
    const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    const auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    Window& w = window();
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc, wc.hInstance = inst, wc.lpszClassName = L"StarDraftDev", wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = ground(), wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    RECT r{0, 0, px(680), px(420)};
    AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE);
    const int W = r.right - r.left, H = r.bottom - r.top;
    w.hwnd = CreateWindowW(L"StarDraftDev", L"StarDraft Dev Launcher", WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - W) / 2, (GetSystemMetrics(SM_CYSCREEN) - H) / 2, W, H,
                           nullptr, nullptr, inst, nullptr);
    SetWindowLongPtrW(w.hwnd, GWLP_USERDATA, LONG_PTR(&w));
    NONCLIENTMETRICSW nm{sizeof nm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof nm, &nm, 0);
    HFONT font = CreateFontIndirectW(&nm.lfMessageFont);
    w.text = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS, px(16), px(12), px(648), px(20), w.hwnd, nullptr, inst, nullptr);
    w.bar = CreateWindowW(PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_MARQUEE, px(16), px(38), px(648), px(6), w.hwnd, nullptr, inst, nullptr);
    w.log = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, px(16), px(56), px(648), px(312), w.hwnd, nullptr, inst, nullptr);
    SendMessageW(w.log, EM_SETLIMITTEXT, 0, 0);
    HWND skip = CreateWindowW(L"BUTTON", L"Start last build", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(544), px(380), px(120), px(28), w.hwnd, HMENU(INT_PTR(IDOK)), inst, nullptr);
    for (HWND c : {w.text, skip}) SendMessageW(c, WM_SETFONT, WPARAM(font), TRUE);
    HFONT mono = CreateFontW(-px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    SendMessageW(w.log, WM_SETFONT, WPARAM(mono), TRUE);
    SendMessageW(w.bar, PBM_SETMARQUEE, TRUE, 30);
    EnableWindow(skip, !builds.newest().empty());
    w.say(L"Checking master\x2026"), SendMessageW(w.hwnd, WM_APP, 0, 0);
    ShowWindow(w.hwnd, SW_SHOWNORMAL), SetForegroundWindow(w.hwnd), UpdateWindow(w.hwnd);
    RedrawWindow(w.hwnd, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
    static fs::path ready;  // (the worker's answer: read when it is done)
    std::thread([&w, root, bin, cmake, builds] { ready = work(w, root, bin, cmake, builds), w.done = true, PostMessageW(w.hwnd, WM_APP, 0, 0); }).detach();
    while (!w.skip && !w.closed && !w.done) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT);
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);)
            if (!IsDialogMessageW(w.hwnd, &m)) TranslateMessage(&m), DispatchMessageW(&m);
    }
    if (w.closed) return {};
    EnableWindow(skip, FALSE);
    return w.skip ? builds.newest() : ready;
}

// Waits for the program's window and brings it to the front, not minimized: this process was the user's last click, so it can.
inline void bringToFront(const PROCESS_INFORMATION& pi) {
    Window& w = window();
    w.say(L"Starting StarDraft\x2026"), w.note(L"Starting StarDraft");
    AllowSetForegroundWindow(pi.dwProcessId);
    struct Find {
        DWORD pid;
        HWND found;
    } f{pi.dwProcessId, nullptr};
    for (int k = 0; k < 1500 && !f.found && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT; ++k) {
        EnumWindows([](HWND h, LPARAM p) -> BOOL {
            Find& x = *reinterpret_cast<Find*>(p);
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid != x.pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
            return x.found = h, FALSE;
        }, LPARAM(&f));
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) TranslateMessage(&m), DispatchMessageW(&m);
        if (!f.found) Sleep(20);
    }
    if (f.found) {
        if (IsIconic(f.found)) ShowWindow(f.found, SW_RESTORE);
        SetForegroundWindow(f.found);
    }
    ShowWindow(w.hwnd, SW_HIDE);
}

}  // namespace update
