#include "mcp_system.h"

#include <chrono>
#include <cstdlib>
#include <random>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace stardraft::mcp {

#ifdef _WIN32
namespace {

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
// One word of a command line, as CommandLineToArgvW reads it back.
std::wstring word(const std::wstring& a) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t ch : a) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        out.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += ch;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

}  // namespace

std::unique_ptr<Child> Child::start(const std::vector<std::string>& args, const fs::path& workDir,
                                    const std::vector<std::pair<std::string, std::string>>& env, const fs::path& output) {
    std::wstring line;
    for (const std::string& a : args) line += (line.empty() ? L"" : L" ") + word(wide(a));
    // This program's environment with the values of `env` in place of its own.
    std::wstring block;
    if (wchar_t* own = GetEnvironmentStringsW()) {
        for (const wchar_t* p = own; *p; p += wcslen(p) + 1) {
            const std::wstring entry = p;
            const std::wstring name = entry.substr(0, entry.find(L'=', 1));
            bool given = false;
            for (const auto& [k, v] : env) given = given || _wcsicmp(name.c_str(), wide(k).c_str()) == 0;
            if (!given) block += entry, block += L'\0';
        }
        FreeEnvironmentStringsW(own);
    }
    for (const auto& [k, v] : env) block += wide(k) + L"=" + wide(v), block += L'\0';
    block += L'\0';
    // Only the output file goes to the program: this program's own input and output are the protocol's.
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    HANDLE out = output.empty() ? INVALID_HANDLE_VALUE : CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    std::unique_ptr<Child> child;
    HANDLE list[2] = {nul, out};
    const DWORD count = out == INVALID_HANDLE_VALUE ? 1 : 2;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<uint8_t> room(size);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul, si.StartupInfo.hStdError = nul, si.StartupInfo.hStdOutput = count == 2 ? out : nul;
    if (nul != INVALID_HANDLE_VALUE && (output.empty() || count == 2) && InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) {
        PROCESS_INFORMATION pi{};
        if (UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, count * sizeof(HANDLE), nullptr, nullptr) &&
            CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                           block.data(), workDir.empty() ? nullptr : workDir.c_str(), &si.StartupInfo, &pi)) {
            CloseHandle(pi.hThread);
            child.reset(new Child);
            child->process_ = reinterpret_cast<intptr_t>(pi.hProcess);
        }
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    return child;
}
Child::~Child() { CloseHandle(reinterpret_cast<HANDLE>(process_)); }
bool Child::running() {
    if (ended_) return false;
    if (WaitForSingleObject(reinterpret_cast<HANDLE>(process_), 0) == WAIT_TIMEOUT) return true;
    DWORD code = 0;
    GetExitCodeProcess(reinterpret_cast<HANDLE>(process_), &code);
    code_ = int(code), ended_ = true;
    return false;
}
void Child::kill() {
    if (!running()) return;
    TerminateProcess(reinterpret_cast<HANDLE>(process_), 1);
    WaitForSingleObject(reinterpret_cast<HANDLE>(process_), 5000);
    running();
}

SharedLock::SharedLock(const fs::path& file) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    OVERLAPPED at{};
    LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &at);
    handle_ = reinterpret_cast<intptr_t>(h);
}
SharedLock::~SharedLock() {
    if (handle_ != -1) CloseHandle(reinterpret_cast<HANDLE>(handle_));  // (the lock goes with it)
}

fs::path ownProgram() {
    std::wstring s(32768, L'\0');
    s.resize(GetModuleFileNameW(nullptr, s.data(), DWORD(s.size())));
    return fs::path(s);
}
bool isLink(const fs::path& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}
bool makePrivateFolder(const fs::path& p) { return CreateDirectoryW(p.c_str(), nullptr) != 0; }  // (in the user's own temporary folder)

#else

std::unique_ptr<Child> Child::start(const std::vector<std::string>& args, const fs::path& workDir,
                                    const std::vector<std::pair<std::string, std::string>>& env, const fs::path& output) {
    if (args.empty()) return nullptr;
    // (all memory before the fork: the child only makes system calls)
    std::vector<std::string> values;
    for (char** e = environ; *e; ++e) {
        const std::string entry = *e, name = entry.substr(0, entry.find('='));
        bool given = false;
        for (const auto& [k, v] : env) given = given || name == k;
        if (!given) values.push_back(entry);
    }
    for (const auto& [k, v] : env) values.push_back(k + "=" + v);
    std::vector<char*> envp, argv;
    for (std::string& v : values) envp.push_back(v.data());
    envp.push_back(nullptr);
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const std::string dir = workDir.string(), out = output.empty() ? std::string("/dev/null") : output.string();
    int fds[2];  // (the child writes here when the program did not start; a start closes it)
    if (pipe(fds) != 0) return nullptr;
    fcntl(fds[0], F_SETFD, FD_CLOEXEC), fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    const pid_t pid = fork();
    if (pid == 0) {
        setsid();  // (Ctrl+C in a terminal, or its end, does not end the program)
        const int in = open("/dev/null", O_RDWR), to = open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (in >= 0 && to >= 0 && dup2(in, 0) >= 0 && dup2(to, 1) >= 0 && dup2(in, 2) >= 0 && (dir.empty() || chdir(dir.c_str()) == 0))
            execve(argv[0], argv.data(), envp.data());
        const char no = 1;
        if (write(fds[1], &no, 1) < 0) _exit(126);
        _exit(127);
    }
    close(fds[1]);
    char no = 0;
    ssize_t got = 0;
    while (pid > 0 && (got = read(fds[0], &no, 1)) < 0 && errno == EINTR) {}
    close(fds[0]);
    if (pid <= 0) return nullptr;
    std::unique_ptr<Child> child(new Child);
    child->process_ = pid;
    if (got > 0) {
        waitpid(pid, nullptr, 0);
        child->ended_ = true;
        return nullptr;
    }
    return child;
}
Child::~Child() = default;
bool Child::running() {
    if (ended_) return false;
    int status = 0;
    const pid_t got = waitpid(pid_t(process_), &status, WNOHANG);
    if (got == 0 || (got < 0 && errno == EINTR)) return true;
    code_ = got > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1, ended_ = true;
    return false;
}
void Child::kill() {
    if (!running()) return;
    ::kill(pid_t(process_), SIGKILL);
    for (int i = 0; i < 100 && running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

SharedLock::SharedLock(const fs::path& file) {
    const int f = open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (f < 0) return;
    while (flock(f, LOCK_EX) != 0 && errno == EINTR) {}
    handle_ = f;
}
SharedLock::~SharedLock() {
    if (handle_ != -1) close(int(handle_));
}

fs::path ownProgram() {
    std::error_code ec;
#ifdef __APPLE__
    char buf[4096];
    uint32_t n = sizeof buf;
    return _NSGetExecutablePath(buf, &n) == 0 ? fs::canonical(buf, ec) : fs::path();
#else
    return fs::read_symlink("/proc/self/exe", ec);
#endif
}
bool isLink(const fs::path& p) {
    std::error_code ec;
    return fs::is_symlink(fs::symlink_status(p, ec));
}
bool makePrivateFolder(const fs::path& p) { return mkdir(p.c_str(), 0700) == 0; }
#endif

std::string randomHex(int bytes) {
    std::random_device device;  // (each supported system's: its own secure random numbers)
    std::string out;
    for (int i = 0; i < bytes; ++i) {
        const unsigned v = device() & 0xFF;
        out += "0123456789abcdef"[v >> 4], out += "0123456789abcdef"[v & 15];
    }
    return out;
}

}  // namespace stardraft::mcp
