#include "mpq_files.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <type_traits>

#include "tbl.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace mpq {

std::basic_string<TCHAR> nativePath(const fs::path& p) {
    static_assert(std::is_same_v<TCHAR, fs::path::value_type>, "build the library with UNICODE on Windows");
    return p.native();
}

// The 1.16.1 name of a file: backslashes, and without Remastered's "SD\" folder (its SD files are the 1.16.1 ones).
static std::string mpqName(std::string name) {
    std::replace(name.begin(), name.end(), '/', '\\');
    if (name.size() > 3 && (name[0] == 'S' || name[0] == 's') && (name[1] == 'D' || name[1] == 'd') && name[2] == '\\') name.erase(0, 3);
    return name;
}

// `name` in the folder `dir`: as written, else (Linux and macOS, whose file names have case) the entry whose name is
// the same in any case, as Windows finds it. Empty `dir`: empty.
fs::path childAnyCase(const fs::path& dir, const std::string& name) {
    std::error_code ec;
    fs::path p = dir / fs::path(name);  // (the names are ASCII)
#ifndef _WIN32
    if (!dir.empty() && !fs::exists(p, ec)) {
        auto low = [](std::string s) {
            for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
            return s;
        };
        const std::string want = low(name);
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (low(it->path().filename().string()) == want) return it->path();
    }
#endif
    return p;
}
// The loose file of a 1.16.1 name (arr\units.datex) under `loose`: each part of the name a folder down (a backslash is
// no folder mark outside Windows), each part in any case (childAnyCase).
fs::path looseFile(const fs::path& loose, const std::string& n) {
    if (loose.empty()) return {};  // (no loose folder: the MPQs only)
    fs::path p = loose;
    size_t from = 0;
    while (from <= n.size()) {
        const size_t to = std::min(n.find('\\', from), n.size());
        if (to > from) p = childAnyCase(p, n.substr(from, to - from));
        from = to + 1;
    }
    return p;
}

namespace {

class LayeredFiles final : public FileSource {
public:
    LayeredFiles(fs::path loose, const std::vector<fs::path>& mpqs) : loose_(std::move(loose)) {
        for (const fs::path& p : mpqs) {
            HANDLE h = nullptr;
            if (SFileOpenArchive(nativePath(p).c_str(), 0, MPQ_OPEN_READ_ONLY, &h)) archives_.push_back(h);
        }
    }
    ~LayeredFiles() override {
        for (HANDLE h : archives_) SFileCloseArchive(h);
    }
    size_t archives() const { return archives_.size(); }

    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const std::string n = mpqName(name);
        {
            std::ifstream in(looseFile(loose_, n), std::ios::binary);
            if (in) {
                out.assign(std::istreambuf_iterator<char>(in), {});
                return true;
            }
        }
        if (auto it = extra_.find(lower(n)); it != extra_.end()) return out = it->second, true;
        std::lock_guard lock(mutex_);  // StormLib reads of one archive one at a time
        for (HANDLE a : archives_) {
            HANDLE f = nullptr;
            if (!SFileOpenFileEx(a, n.c_str(), SFILE_OPEN_FROM_MPQ, &f)) continue;
            DWORD high = 0;
            const DWORD size = SFileGetFileSize(f, &high);
            out.resize(size);
            DWORD read = 0;
            const bool ok = size == SFILE_INVALID_SIZE ? false : (size == 0 || (SFileReadFile(f, out.data(), size, &read, nullptr) && read == size));
            SFileCloseFile(f);
            if (ok) return true;
        }
        error = "file not found: " + name;
        return false;
    }

    bool hasFile(const std::string& name, uint64_t* size) const override {
        const std::string n = mpqName(name);
        std::error_code ec;
        const fs::path p = looseFile(loose_, n);
        if (fs::is_regular_file(p, ec)) {
            if (size) *size = fs::file_size(p, ec);
            return true;
        }
        if (auto it = extra_.find(lower(n)); it != extra_.end()) {
            if (size) *size = it->second.size();
            return true;
        }
        std::lock_guard lock(mutex_);
        for (HANDLE a : archives_) {
            HANDLE f = nullptr;
            if (!SFileOpenFileEx(a, n.c_str(), SFILE_OPEN_FROM_MPQ, &f)) continue;
            DWORD high = 0;
            if (size) *size = SFileGetFileSize(f, &high);
            SFileCloseFile(f);
            return true;
        }
        return false;
    }

    std::vector<std::string> listFiles() const override {
        std::set<std::string> names;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(loose_, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec)) {
                const std::u8string r = it->path().lexically_relative(loose_).u8string();  // (fs::relative asks the disk: slow)
                names.insert(mpqName(std::string(r.begin(), r.end())));
            }
        std::vector<std::string> sounds;
        std::string none;
        if (Bytes tbl; readFile("arr\\sfxdata.tbl", tbl, none)) sounds = parseTbl(tbl).strings;
        std::lock_guard lock(mutex_);
        if (inArchives_.empty())  // (they do not change; StormLib reads a part of each file that has no name)
            for (HANDLE a : archives_) {
                SFILE_FIND_DATA fd;
                HANDLE find = SFileFindFirstFile(a, "*", &fd, nullptr);
                if (!find) continue;
                do inArchives_.insert(fd.cFileName);
                while (SFileFindNextFile(find, &fd));
                SFileFindClose(find);
            }
        names.insert(inArchives_.begin(), inArchives_.end());
        // The game's MPQs list only some of their files: the sounds are also those that arr\sfxdata.tbl names.
        std::set<std::string> known;
        for (const std::string& n : names) known.insert(lower(n));
        for (const std::string& s : sounds) {
            const std::string n = "sound\\" + s;
            if (!known.insert(lower(n)).second) continue;
            for (HANDLE a : archives_)
                if (SFileHasFile(a, n.c_str())) {
                    names.insert(n);
                    break;
                }
        }
        return {names.begin(), names.end()};
    }

private:
    static std::string lower(std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }
    fs::path loose_;
    std::map<std::string, Bytes> extra_;
    std::vector<HANDLE> archives_;  // the first one first
    mutable std::mutex mutex_;
    mutable std::set<std::string> inArchives_;  // the names of the archives' files (listFiles)
};

}  // namespace

std::unique_ptr<FileSource> layeredFiles(fs::path loose, const std::vector<fs::path>& mpqs) {
    auto files = std::make_unique<LayeredFiles>(std::move(loose), mpqs);
    if (!files->archives()) return nullptr;
    return files;
}

std::vector<fs::path> gameArchives(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const char* m : {"patch_rt.mpq", "BrooDat.mpq", "StarDat.mpq", "BroodWar.mpq", "StarCraft.mpq"})
        if (const fs::path f = childAnyCase(dir, m); fs::is_regular_file(f, ec)) out.push_back(f);
    return out;
}

}  // namespace mpq

bool isClassicInstall(const fs::path& dir) {
    std::error_code ec;
    if (dir.empty() || fs::exists(dir / ".build.info", ec)) return false;
    for (const char* m : {"StarDat.mpq", "BrooDat.mpq"})
        if (!fs::is_regular_file(mpq::childAnyCase(dir, m), ec)) return false;
    return !fs::is_regular_file(mpq::looseFile(mpq::childAnyCase(dir, "mpq"), "arr\\units.datex"), ec);
}

}  // namespace stardraft
