#include "stardraft/mod_loader.h"

#include <cstdlib>
#include <fstream>
#include <regex>

#include "stardraft/process.h"

namespace stardraft::mod_loader {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

fs::path variable(const char* name) {
#ifdef _WIN32
    const std::wstring wide(name, name + std::char_traits<char>::length(name));
    const wchar_t* v = _wgetenv(wide.c_str());
#else
    const char* v = std::getenv(name);
#endif
    return v ? fs::path(v) : fs::path();
}

fs::path copyPath() {
    const fs::path data = variable("LOCALAPPDATA");
    return data.empty() ? fs::path() : data / "StarDraft" / "samase" / "samase64.exe";
}

fs::path chosen;  // (use)

}  // namespace

void use(const fs::path& file) { chosen = file; }

bool isProgram(const fs::path& file) {
    char head[2] = {};
    std::ifstream(file, std::ios::binary).read(head, 2);
    return head[0] == 'M' && head[1] == 'Z';
}

fs::path find() {
    std::error_code ec;
    if (const fs::path other = variable("STARDRAFT_SAMASE"); !other.empty()) return fs::is_regular_file(other, ec) ? other : fs::path();
    if (!chosen.empty()) return fs::is_regular_file(chosen, ec) ? chosen : fs::path();
    const fs::path own = copyPath();
    return !own.empty() && fs::is_regular_file(own, ec) ? own : fs::path();
}

bool parseListing(const std::string& json, uint64_t& size, std::string& url, std::string& version) {
    std::smatch m;
    if (!std::regex_search(json, m, std::regex(R"re("sha"\s*:\s*"([0-9a-f]{40})")re"))) return false;
    version = m[1];
    if (!std::regex_search(json, m, std::regex(R"re("size"\s*:\s*([0-9]{1,12}))re"))) return false;
    size = std::stoull(m[1]);
    if (!std::regex_search(json, m, std::regex(R"re("download_url"\s*:\s*"(https://raw\.githubusercontent\.com/BoneHorror/sezam/[^"\s]+/samase64\.exe)")re"))) return false;
    url = m[1];
    return size > 0;
}

bool install(std::string& error, const std::function<void(const std::string&)>& progress) {
    const fs::path to = copyPath();
    if (to.empty()) return error = "there is no folder for it on this system", false;
    std::string json, url, version;
    uint64_t size = 0;
    const int asked = runProcess({"curl", "-sSL", "--fail", "-H", "Accept: application/vnd.github+json",
                                  "https://api.github.com/repos/BoneHorror/sezam/contents/bin/samase64.exe"},
                                 {}, [&](const std::string& line) { json += line + "\n"; });
    if (asked != 0) return error = "GitHub did not answer (curl exit " + std::to_string(asked) + ")", false;
    if (!parseListing(json, size, url, version)) return error = std::string("samase64.exe is not at ") + kSource, false;
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    const fs::path part = to.parent_path() / "samase64.part";
    if (progress) progress("Downloading " + url);
    if (const int code = runProcess({"curl", "-sSL", "--fail", "--proto", "=https", "-o", utf8(part), url}, {}, progress); code != 0)
        return error = "the download did not complete (curl exit " + std::to_string(code) + ")", false;
    if (fs::file_size(part, ec) != size || ec || !isProgram(part)) {
        fs::remove(part, ec);
        return error = "the download is not complete, or an antivirus program blocked it", false;
    }
    fs::rename(part, to, ec);
    if (ec) return error = "cannot write " + utf8(to) + " (" + ec.message() + ")", false;
    std::ofstream(to.parent_path() / "VERSION") << version << "\n";
    return true;
}

std::vector<std::string> startArgs(const fs::path& loader, const fs::path& folder, const fs::path& map) {
    std::vector<std::string> out{utf8(loader), utf8(folder)};
    if (!map.empty()) out.push_back("--map"), out.push_back(utf8(map));
    return out;
}

std::vector<std::string> packArgs(const fs::path& loader, const fs::path& folder, const fs::path& program, const std::string& name) {
    return {utf8(loader), utf8(folder), "--pack", utf8(program), "--pack-name", name};
}

}  // namespace stardraft::mod_loader
