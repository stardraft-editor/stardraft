#include "stardraft/game_watch.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace stardraft {
namespace gamewatch {

namespace {
constexpr size_t kHeader = 16, kDepth = 64;  // (the table has 2048 places: no trigger calls that deep)
constexpr size_t kChunk = size_t(1) << 20;

bool sameName(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

// Calls `look` with each part of the memory: its address, its bytes. The parts overlap by `overlap` bytes.
void eachPart(Memory& memory, size_t overlap, const std::function<bool()>& stop, const std::function<void(uint64_t, const uint8_t*, size_t)>& look) {
    std::vector<uint8_t> bytes(kChunk + overlap);
    for (const auto& [start, size] : memory.regions())
        for (uint64_t at = 0; at < size; at += kChunk) {
            if (stop && stop()) return;
            const size_t n = size_t(std::min<uint64_t>(size - at, kChunk + overlap));
            if (memory.read(start + at, bytes.data(), n)) look(start + at, bytes.data(), n);
        }
}

// The code after "EUD ERROR: 0x" at `p` (each letter `step` bytes).
std::optional<uint32_t> codeAt(const uint8_t* p, const uint8_t* end, size_t step) {
    static const char kText[] = "EUD ERROR: 0x";
    constexpr size_t n = sizeof kText - 1;
    if (size_t(end - p) < (n + 8) * step) return std::nullopt;
    auto letter = [&](size_t i) { return step == 2 && p[2 * i + 1] ? 0 : int(p[step * i]); };
    for (size_t i = 0; i < n; ++i)
        if (letter(i) != kText[i]) return std::nullopt;
    uint32_t code = 0;
    for (size_t i = n; i < n + 8; ++i) {
        const int c = letter(i);
        if (!std::isxdigit(c)) return std::nullopt;
        code = code << 4 | uint32_t(c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
    }
    return code;
}
void codesIn(const uint8_t* p, size_t n, std::set<uint32_t>& out) {
    const uint8_t* const end = p + n;
    while ((p = static_cast<const uint8_t*>(std::memchr(p, 'E', size_t(end - p))))) {
        if (end - p > 4 && (p[1] == 'U' || (p[1] == 0 && p[2] == 'U')))
            if (const auto code = codeAt(p, end, p[1] == 'U' ? 1 : 2)) out.insert(*code);
        if (++p >= end) break;
    }
}
constexpr size_t kCodeBytes = 2 * 21;
}  // namespace

#ifdef _WIN32
namespace {
class WindowsMemory final : public Memory {
public:
    explicit WindowsMemory(HANDLE process) : process_(process) {}
    ~WindowsMemory() override { CloseHandle(process_); }
    bool read(uint64_t address, void* out, size_t size) override {
        SIZE_T got = 0;
        return ReadProcessMemory(process_, reinterpret_cast<const void*>(uintptr_t(address)), out, size, &got) && got == size;
    }
    std::vector<std::pair<uint64_t, uint64_t>> regions() override {
        std::vector<std::pair<uint64_t, uint64_t>> out;
        MEMORY_BASIC_INFORMATION m{};
        for (uintptr_t at = 0; VirtualQueryEx(process_, reinterpret_cast<const void*>(at), &m, sizeof m) == sizeof m;) {
            const DWORD access = m.Protect & 0xFF;
            if (m.State == MEM_COMMIT && !(m.Protect & PAGE_GUARD) && (access == PAGE_READWRITE || access == PAGE_WRITECOPY || access == PAGE_EXECUTE_READWRITE))
                out.push_back({uint64_t(uintptr_t(m.BaseAddress)), uint64_t(m.RegionSize)});
            const uintptr_t next = uintptr_t(m.BaseAddress) + m.RegionSize;
            if (next <= at) break;
            at = next;
        }
        return out;
    }
    bool running() override {
        DWORD code = 0;
        return GetExitCodeProcess(process_, &code) && code == STILL_ACTIVE;
    }

private:
    HANDLE process_;
};
}  // namespace

std::vector<uint32_t> processes(const std::string& program) {
    std::vector<uint32_t> out;
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e)) {
        std::string name;
        for (const wchar_t* c = e.szExeFile; *c; ++c) name += *c < 128 ? char(*c) : '?';
        if (sameName(name, program)) out.push_back(e.th32ProcessID);
    }
    CloseHandle(all);
    return out;
}
std::unique_ptr<Memory> open(uint32_t process, std::string& error) {
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, process);
    if (h) return std::make_unique<WindowsMemory>(h);
    if (GetLastError() == ERROR_ACCESS_DENIED) error = "Windows does not permit StarDraft to read StarCraft's memory. Start StarDraft as administrator";
    return nullptr;
}
#elif defined(__linux__)
namespace {
class LinuxMemory final : public Memory {
public:
    LinuxMemory(uint32_t process, int file) : folder_("/proc/" + std::to_string(process)), file_(file) {}
    ~LinuxMemory() override { ::close(file_); }
    bool read(uint64_t address, void* out, size_t size) override { return ::pread(file_, out, size, off_t(address)) == ssize_t(size); }
    std::vector<std::pair<uint64_t, uint64_t>> regions() override {
        std::vector<std::pair<uint64_t, uint64_t>> out;
        std::ifstream maps(folder_ + "/maps");
        for (std::string line; std::getline(maps, line);) {
            unsigned long long a = 0, b = 0;
            char access[8] = "";
            if (std::sscanf(line.c_str(), "%llx-%llx %7s", &a, &b, access) == 3 && access[0] == 'r' && access[1] == 'w') out.push_back({a, b - a});
        }
        return out;
    }
    bool running() override {
        std::error_code ec;
        return fs::exists(folder_, ec);
    }

private:
    std::string folder_;
    int file_;
};
}  // namespace

std::vector<uint32_t> processes(const std::string& program) {
    std::vector<uint32_t> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/proc", ec)) {
        const std::string id = e.path().filename().string();
        if (id.find_first_not_of("0123456789") != std::string::npos) continue;
        std::ifstream file(e.path() / "comm");
        std::string name;
        if (std::getline(file, name) && sameName(name, program.substr(0, 15))) out.push_back(uint32_t(std::strtoul(id.c_str(), nullptr, 10)));  // (15 letters at most)
    }
    return out;
}
std::unique_ptr<Memory> open(uint32_t process, std::string& error) {
    const int file = ::open(("/proc/" + std::to_string(process) + "/mem").c_str(), O_RDONLY | O_CLOEXEC);
    if (file >= 0) return std::make_unique<LinuxMemory>(process, file);
    error = "The system does not permit StarDraft to read StarCraft's memory";
    return nullptr;
}
#else
std::vector<uint32_t> processes(const std::string&) { return {}; }
std::unique_ptr<Memory> open(uint32_t, std::string& error) {
    error = "StarDraft cannot read StarCraft's memory on this system";
    return nullptr;
}
#endif

TraceMap parseTraceMap(const std::string& text) {
    TraceMap out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("H1: ", 0) == 0 && line.size() == 4 + 2 * kHeader) {
            for (size_t i = 4; i < line.size(); i += 2) out.header.push_back(uint8_t(std::strtoul(line.substr(i, 2).c_str(), nullptr, 16)));
        } else if (line.rfind(" - ", 0) == 0) {
            const size_t colon = line.find(" : "), b2 = line.rfind('|'), b1 = b2 == std::string::npos || b2 == 0 ? std::string::npos : line.rfind('|', b2 - 1);
            if (colon == std::string::npos || b1 == std::string::npos || b1 < colon) continue;
            Line l;
            std::string file = line.substr(colon + 3, b1 - colon - 3);
#ifndef _WIN32
            std::replace(file.begin(), file.end(), '\\', '/');
#endif
            l.file = fs::path(std::u8string(file.begin(), file.end()));
            l.function = line.substr(b1 + 1, b2 - b1 - 1);
            if (l.function.rfind("f_", 0) == 0) l.function.erase(0, 2);
            l.line = std::atoi(line.c_str() + b2 + 1);
            out.lines[uint32_t(std::strtoul(line.c_str() + 3, nullptr, 16))] = std::move(l);
        }
    }
    return out;
}
bool readTraceMap(const fs::path& file, TraceMap& out) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    std::ostringstream s;
    s << f.rdbuf();
    out = parseTraceMap(s.str());
    return out.header.size() == kHeader && !out.lines.empty();
}

std::set<uint32_t> errorCodes(Memory& memory, const std::function<bool()>& stop) {
    std::set<uint32_t> out;
    eachPart(memory, kCodeBytes, stop, [&](uint64_t, const uint8_t* p, size_t n) { codesIn(p, n, out); });
    return out;
}

bool Watch::find(Memory& memory, const std::function<bool()>& stop) {
    table_ = 0, before_.clear(), stack_.clear(), since_ = {}, told_ = false;
    if (map_.header.size() != kHeader) return false;
    uint32_t first;
    std::memcpy(&first, map_.header.data(), 4);
    eachPart(memory, kCodeBytes, stop, [&](uint64_t at, const uint8_t* p, size_t n) {
        codesIn(p, n, before_);
        for (size_t i = (4 - at % 4) % 4; !table_ && i + kHeader <= n; i += 4) {
            uint32_t v;
            std::memcpy(&v, p + i, 4);
            if (v == first && std::memcmp(p + i, map_.header.data(), kHeader) == 0) table_ = at + i;
        }
    });
    return table_ != 0;
}

std::unique_ptr<Memory> Watch::findIn(std::vector<std::unique_ptr<Memory>> games, const std::function<bool()>& stop) {
    for (auto& game : games)
        if (find(*game, stop)) return std::move(game);
    return nullptr;
}

std::vector<Line> Watch::linesOf(const std::vector<uint32_t>& stack) const {
    std::vector<Line> out;
    for (auto id = stack.rbegin(); id != stack.rend(); ++id)
        if (const auto l = map_.lines.find(*id); l != map_.lines.end()) out.push_back(l->second);
    return out;
}
std::optional<uint32_t> Watch::newCode(Memory& memory, bool orOnly) {
    const auto codes = errorCodes(memory);
    for (const uint32_t code : codes)
        if (!before_.count(code)) return code;
    return orOnly && codes.size() == 1 ? std::optional(*codes.begin()) : std::nullopt;
}

Watch::State Watch::poll(Memory& memory, Clock::time_point now, Stop& out) {
    uint8_t bytes[kHeader + 4 * kDepth];
    if (!table_) return State::Gone;
    if (!memory.read(table_, bytes, sizeof bytes) || std::memcmp(bytes, map_.header.data(), kHeader) != 0) {
        table_ = 0;
        if (!told_ && !stack_.empty() && memory.running())  // (the game let the map go as it stopped it)
            if (const auto code = newCode(memory)) out = {linesOf(stack_), code};
        return State::Gone;
    }
    std::vector<uint32_t> stack(kDepth);
    std::memcpy(stack.data(), bytes + kHeader, 4 * kDepth);
    while (!stack.empty() && !stack.back()) stack.pop_back();
    if (stack != stack_ || since_ == Clock::time_point{}) {
        stack_ = std::move(stack), since_ = now, told_ = false;
        return State::Plays;
    }
    if (told_ || stack_.empty() || now - since_ < kStill) return State::Plays;
    told_ = true;
    out = {linesOf(stack_), newCode(memory, true)};
    return State::Stopped;
}

}  // namespace gamewatch
}  // namespace stardraft
