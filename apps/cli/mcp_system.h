#pragma once
// What the MCP server (mcp.inc) asks of the system: a program that it starts and does not wait for, a lock between the
// servers of this user, and this program's own file.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace stardraft::mcp {

// A program that was started: no console window, no input, its output to a file or nowhere. It goes on when this object goes.
class Child {
public:
    ~Child();
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    // Null: it could not start. `env`: names and values that only it gets, with those that this program has.
    static std::unique_ptr<Child> start(const std::vector<std::string>& args, const std::filesystem::path& workDir,
                                        const std::vector<std::pair<std::string, std::string>>& env = {}, const std::filesystem::path& output = {});
    bool running();
    int exitCode() const { return code_; }  // (after running() said false)
    void kill();

private:
    Child() = default;
    intptr_t process_ = 0;
    int code_ = -1;
    bool ended_ = false;
};

// One request at a time over all servers of this user: two of them can have the same map open. Held while the object lives.
class SharedLock {
public:
    explicit SharedLock(const std::filesystem::path& file);
    ~SharedLock();
    SharedLock(const SharedLock&) = delete;
    SharedLock& operator=(const SharedLock&) = delete;

private:
    intptr_t handle_ = -1;
};

std::filesystem::path ownProgram();
bool isLink(const std::filesystem::path& p);     // a symbolic link, or a Windows junction or other reparse point
std::string randomHex(int bytes);                // from the system's own random numbers
// A new empty folder that only this user can use.
bool makePrivateFolder(const std::filesystem::path& p);

}  // namespace stardraft::mcp
