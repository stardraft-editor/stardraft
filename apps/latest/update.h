#pragma once

// StarDraft-dev-launcher.exe's part before the start: is the checkout on master, has it the newest commits (it takes them, with a merge
// when the checkout has commits of its own), do the sources need a build (it makes the quick one: CMakeLists.txt, stardraft_quick). A small window says
// what goes on: it is there at once, and stays until the window of StarDraft is.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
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
    HWND hwnd = nullptr, text = nullptr;
    std::mutex lock;
    std::wstring line, notes;  // what goes on now, and what is done (worker thread to window)
    std::atomic<bool> done{false}, start{false}, skip{false}, closed{false};
    void say(const std::wstring& s) {
        std::lock_guard g(lock);
        line = s;
        PostMessageW(hwnd, WM_APP, 0, 0);
    }
    void note(const std::wstring& s) {
        std::lock_guard g(lock);
        notes += s + L"\n", line.clear();
        PostMessageW(hwnd, WM_APP, 0, 0);
    }
};

inline std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
inline std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

// Runs a command with no window. Its output goes into the file `log`, then into `out`. The exit code; -1: it did not start, or
// it took longer than `ms` (then it is ended).
inline int run(std::wstring cmd, const fs::path& dir, std::string* out, const fs::path& log = {}, DWORD ms = INFINITE) {
    static std::atomic<int> runs{0};  // (several run at once)
    const fs::path file = log.empty() ? fs::temp_directory_path() / (L"stardraft-dev-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++runs) + L".txt") : log;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{sizeof si};
    si.dwFlags = STARTF_USESTDHANDLES, si.hStdOutput = si.hStdError = f;
    PROCESS_INFORMATION pi{};
    DWORD code = DWORD(-1);
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
        if (WaitForSingleObject(pi.hProcess, ms) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
        else TerminateProcess(pi.hProcess, 1);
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

// The worker: the editor to start (empty: none).
inline fs::path work(Window& w, const fs::path& root, const fs::path& bin, const std::wstring& cmake, const Builds& builds) {
    const auto left = [&] { return w.skip || w.closed; };  // (the user did not wait: no question comes any more)
    const auto ask = [&](const std::wstring& q) { return !left() && MessageBoxW(w.hwnd, q.c_str(), L"StarDraft Dev Launcher", MB_ICONWARNING | MB_YESNO | MB_SETFOREGROUND) == IDYES; };
    const auto count = [](const std::string& n, const wchar_t* what) { return wide(n) + L" " + what + (n == "1" ? L"" : L"s"); };
    const auto git = [&](const std::wstring& args, std::string* o, DWORD ms = INFINITE) { return run(L"git -c gc.auto=0 -c maintenance.auto=false " + args, root, o, {}, ms); };
    SetEnvironmentVariableW(L"GIT_TERMINAL_PROMPT", L"0"), SetEnvironmentVariableW(L"GCM_INTERACTIVE", L"never");  // (no question for a password)
    w.say(L"Checking master\x2026");
    // At the same time: the newest commit on GitHub (a question of half a second, no download), what is here, and the sources' times.
    std::string out, remote, branch, head;
    auto asked = std::async(std::launch::async, [&] { return git(L"ls-remote origin refs/heads/master", &remote, 5000); });
    auto here = std::async(std::launch::async, [&] { return git(L"rev-parse --abbrev-ref HEAD", &branch); });
    auto commit = std::async(std::launch::async, [&] { return git(L"rev-parse HEAD", &head); });
    auto scanned = std::async(std::launch::async, [&] { return newestSource(root); });
    const bool gitHere = here.get() == 0, reached = asked.get() == 0 && remote.size() >= 40;
    commit.get();
    fs::file_time_type newest = scanned.get();
    branch = trimmed(branch), head = trimmed(head), remote = reached ? remote.substr(0, 40) : std::string();
    if (!gitHere) {
        w.note(L"Git did not answer: the version is not checked");
    } else if (branch != "master") {
        if (!ask(L"The checkout is on " + (branch == "HEAD" ? std::wstring(L"no branch") : wide(branch)) + L", not on master.\n\nBuild and start it anyway?")) return {};
        w.note(L"On " + wide(branch) + L", not on master");
    } else if (!reached) {
        w.note(L"Could not reach GitHub: the newest commits are not checked");
    } else if (remote == head || git(L"merge-base --is-ancestor " + wide(remote) + L" HEAD", &out) == 0) {
        w.note(L"On master, up to date");
    } else if (w.say(L"Pulling\x2026"), git(L"fetch --quiet origin master", &out, 60000) != 0) {
        w.note(L"Could not get the newest commits from GitHub");
    } else {
        std::string behind, ahead;
        git(L"rev-list --count HEAD..origin/master", &behind), git(L"rev-list --count origin/master..HEAD", &ahead);
        behind = trimmed(behind), ahead = trimmed(ahead);
        // Commits that only this checkout has: a merge, not a rebase (which would change them, and needs a checkout with no
        // changed files). merge-tree tries it with no file touched, so a conflict (1) leaves the checkout as it was. (A git
        // before 2.38 has no such merge-tree: the merge itself is the try.)
        const bool own = ahead != "0";
        const auto merging = [&] { return git(L"rev-parse -q --verify MERGE_HEAD", nullptr) == 0; };
        const bool before = own && merging();  // (the user's own merge that is not done: it stays)
        const auto merge = [&] {
            if (!own) return git(L"merge --ff-only --quiet origin/master", &out) == 0;
            if (git(L"merge --no-edit --quiet -m \"Merge the newest master\" origin/master", &out) == 0) return true;
            if (!before && merging()) git(L"merge --abort", nullptr);  // (a conflict, a hook or a signature stopped it)
            return false;
        };
        if (own && git(L"merge-tree --write-tree --name-only --no-messages HEAD origin/master", &out) == 1) {
            const size_t files = out.find('\n');  // (the first line is the tree)
            if (!ask(L"The " + count(behind, L"newer commit") + L" on GitHub and the " + count(ahead, L"commit") + L" that only this checkout has change the same lines:\n\n" +
                     wide(trimmed(files == std::string::npos ? out : out.substr(files + 1)).substr(0, 700)) + L"\n\nNothing was merged. Build and start what is here?"))
                return {};
            w.note(L"On master, " + count(behind, L"commit") + L" behind");
        } else if (merge()) {
            w.note((own ? L"Merged " : L"Pulled ") + count(behind, L"commit")), newest = newestSource(root);
        } else if (!ask(L"Could not pull " + count(behind, L"commit") + L":\n\n" + wide(out.substr(0, 700)) + L"\n\nBuild and start what is here?")) {
            return {};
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
    w.say(L"Building\x2026");
    const fs::path log = bin / L"dev-build.log";
    const int code = run(L"\"" + cmake + L"\" --build \"" + bin.wstring() + L"\" --config Release --target stardraft_quick --parallel", bin, &out, log);
    std::error_code ec;
    if (code == 0) {
        std::ofstream(builds.stamp) << "The quick build has the sources up to this file's time (StarDraft-dev-launcher.exe)\n";
        fs::last_write_time(builds.stamp, newest, ec);
        return w.note(L"Built"), builds.quick;
    }
    std::wstring first;  // (the first error of the log)
    for (size_t at = 0; at < out.size() && first.empty();) {
        const size_t end = (std::min)(out.find('\n', at), out.size());
        const std::string l = out.substr(at, end - at);
        if (l.find(": error ") != std::string::npos || l.find(": fatal error ") != std::string::npos || l.find("CMake Error") != std::string::npos) first = wide(trimmed(l.substr(0, 400)));
        at = end + 1;
    }
    const std::wstring what = L"The build failed.\n\n" + first + L"\n\nThe log: " + log.wstring();
    if (const fs::path last = builds.newest(); !last.empty()) return ask(what + L"\n\nStart the last build?") ? last : fs::path();
    if (!left()) MessageBoxW(w.hwnd, what.c_str(), L"StarDraft Dev Launcher", MB_ICONERROR);
    return {};
}

constexpr COLORREF kGround = RGB(30, 41, 59), kInk = RGB(226, 232, 240);  // (blue: not the program's own look)
inline HBRUSH ground() {
    static const HBRUSH b = CreateSolidBrush(kGround);
    return b;
}
inline LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    Window* w = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (w && m == WM_APP) {
        std::lock_guard g(w->lock);
        SetWindowTextW(w->text, (w->notes + w->line).c_str());
        return 0;
    }
    if (w && m == WM_COMMAND && LOWORD(wp) == IDOK) return w->skip = true, 0;
    if (w && (m == WM_CLOSE || (m == WM_COMMAND && LOWORD(wp) == IDCANCEL))) return w->closed = true, 0;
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
    RECT r{0, 0, px(400), px(130)};
    AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE);
    const int W = r.right - r.left, H = r.bottom - r.top;
    w.hwnd = CreateWindowW(L"StarDraftDev", L"StarDraft Dev Launcher", WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - W) / 2, (GetSystemMetrics(SM_CYSCREEN) - H) / 2, W, H,
                           nullptr, nullptr, inst, nullptr);
    SetWindowLongPtrW(w.hwnd, GWLP_USERDATA, LONG_PTR(&w));
    NONCLIENTMETRICSW nm{sizeof nm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof nm, &nm, 0);
    HFONT font = CreateFontIndirectW(&nm.lfMessageFont);
    w.text = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_NOPREFIX, px(16), px(14), px(368), px(46), w.hwnd, nullptr, inst, nullptr);
    HWND bar = CreateWindowW(PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_MARQUEE, px(16), px(68), px(368), px(6), w.hwnd, nullptr, inst, nullptr);
    HWND skip = CreateWindowW(L"BUTTON", L"Start last build", WS_CHILD | WS_VISIBLE | WS_TABSTOP, px(264), px(88), px(120), px(28), w.hwnd, HMENU(INT_PTR(IDOK)), inst, nullptr);
    for (HWND c : {w.text, skip}) SendMessageW(c, WM_SETFONT, WPARAM(font), TRUE);
    SendMessageW(bar, PBM_SETMARQUEE, TRUE, 30);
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
    w.say(L"Starting\x2026");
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
