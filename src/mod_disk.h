#pragma once
// The files of a mod on the disk: found in any case of letters, written in one step, and several at once or none of them.
#include <cctype>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft::moddisk {

namespace fs = std::filesystem;

inline std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

// A path in the mod with each part spelled as it is there (the loader takes any case of letters).
inline fs::path findPath(fs::path folder, std::initializer_list<std::string> parts) {
    for (const std::string& part : parts) {
        std::error_code ec;
        fs::path found = folder / part;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string n = utf8(it->path().filename());
            if (n.size() == part.size() && std::equal(n.begin(), n.end(), part.begin(), [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); })) {
                found = it->path();
                break;
            }
        }
        folder = found;
    }
    return folder;
}

inline bool readDisk(const fs::path& file, Bytes& out, std::string& error) {
    std::error_code ec;
    out.clear();
    if (fs::is_directory(file, ec)) return error = "cannot read " + utf8(file), false;  // (Linux opens a folder too, and its read throws)
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    const std::streamoff size = in.is_open() ? std::streamoff(in.tellg()) : -1;
    if (size < 0) return error = "cannot read " + utf8(file), false;
    out.resize(size_t(size));
    in.seekg(0);
    if (size) in.read(reinterpret_cast<char*>(out.data()), size);
    return in.good() || (out.clear(), error = "cannot read " + utf8(file), false);
}

// In one step: a program that reads the file at this time gets the old one or the new one.
inline bool writeDisk(const fs::path& file, const Bytes& b, std::string& error) {
    // (elsewhere than on Windows a rename goes over a read-only file: its user said that it does not change)
    std::error_code sec;
    if (const fs::file_status st = fs::status(file, sec); fs::exists(st) &&
        (st.permissions() & (fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write)) == fs::perms::none)
        return error = "cannot write " + utf8(file) + " (it is read-only)", false;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
        out.flush();
        if (!out) return out.close(), fs::remove(part, ec), error = "cannot write " + utf8(file), false;
    }
    fs::rename(part, file, ec);
    if (!ec) return true;
    error = "cannot write " + utf8(file) + " (" + ec.message() + ")";
    fs::remove(part, ec);
    return false;
}

// All of the files, or none of them (an empty one: the file goes): what a file had comes back when a later one fails.
inline bool writeAll(const std::vector<std::pair<fs::path, Bytes>>& files, std::string& error) {
    std::vector<std::pair<fs::path, Bytes>> was;
    for (const auto& [path, bytes] : files) {
        std::error_code ec;
        Bytes b;
        bool ok = !fs::exists(path, ec) || readDisk(path, b, error);
        if (ok) ok = bytes.empty() ? (fs::remove(path, ec), !ec || (error = "cannot remove " + utf8(path) + " (" + ec.message() + ")", false)) : writeDisk(path, bytes, error);
        if (ok) {
            was.emplace_back(path, std::move(b));
            continue;
        }
        std::string other;
        for (const auto& [p, old] : was)
            if (old.empty()) fs::remove(p, ec);
            else writeDisk(p, old, other);
        return false;
    }
    return true;
}

}  // namespace stardraft::moddisk
