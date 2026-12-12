// SC:R Enhanced (stardraft/mods/scr_enhanced.h): the script package after a map (the trailer), the SC4J install, the
// command lines of the script tool and the game, and what the tool and the DevTools server reply.

#include "stardraft/mods/scr_enhanced.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "../json.h"
#include "stardraft/map_file.h"

namespace fs = std::filesystem;

namespace stardraft::screnhanced {

namespace {

const uint8_t kMagic[8] = {'S', 'C', 'E', 'S', 0x1A, '\r', '\n', 0};
constexpr uint64_t kMaximumFileSize = 0x7FFFFFFF;  // (the mod's largest map file: MpqArchive.MAXIMUM_FILE_SIZE)
constexpr size_t kRecordFixedSize = 2 + 4 + 4 + 32;

uint16_t get16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t get32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t get64(const uint8_t* p) { return uint64_t(get32(p)) | (uint64_t(get32(p + 4)) << 32); }
void put16(Bytes& b, uint16_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void put32(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
void put64(Bytes& b, uint64_t v) { put32(b, uint32_t(v)), put32(b, uint32_t(v >> 32)); }

// A path in UTF-8 (runProcess's arguments), and back.
std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path pathOf(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

#ifdef _WIN32
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
#endif

// The footer in `footer` (a file's last kFooterSize bytes; `size`: the file's size). `found` false: no magic. False
// (`error`): the magic is there, but the footer is not valid.
struct Footer {
    uint16_t version = 0, flags = 0;
    uint32_t padding = 0, directory = 0;
    uint64_t size = 0;
};
bool readFooter(const uint8_t* footer, uint64_t size, bool& found, Footer& f, std::string& error) {
    found = std::memcmp(footer + kFooterSize - 8, kMagic, 8) == 0;
    if (!found) return true;
    f.version = get16(footer), f.flags = get16(footer + 2), f.padding = get32(footer + 4), f.directory = get32(footer + 8);
    f.size = get64(footer + 12);
    if (f.version != kTrailerVersion)
        return error = "the script package has the version " + std::to_string(f.version) + "; StarDraft reads the version 1", false;
    if (f.flags & ~kProtectedFlag) return error = "the script package has the unknown flags " + std::to_string(f.flags), false;
    if (f.size < uint64_t(kFooterSize) || f.size > size || f.padding > kMaximumPadding ||
        f.size - kFooterSize < uint64_t(f.directory) + f.padding || f.directory > kMaximumFileSize)
        return error = "the sizes of the script package do not fit the file", false;
    return true;
}

// The directory in `dir`: the records add up to `dataSize` and end where it ends.
bool readDirectory(const uint8_t* dir, size_t size, uint64_t dataSize, uint32_t& count, std::string& error) {
    if (size < 4) return error = "the directory of the script package is cut short", false;
    count = get32(dir);
    size_t at = 4;
    uint64_t stored = 0;
    std::vector<std::string> names;
    for (uint32_t i = 0; i < count; ++i) {
        if (size - at < 2) return error = "the directory of the script package is cut short", false;
        const size_t nameSize = get16(dir + at);
        if (size - at < kRecordFixedSize + nameSize) return error = "the directory of the script package is cut short", false;
        std::string name(reinterpret_cast<const char*>(dir + at + 2), nameSize);
        const uint32_t storedSize = get32(dir + at + 2 + nameSize), originalSize = get32(dir + at + 6 + nameSize);
        if (storedSize > originalSize || originalSize > kMaximumFileSize)
            return error = "the script package has the file " + name + " with sizes that do not fit", false;
        if (std::find(names.begin(), names.end(), name) != names.end())
            return error = "the script package has the file " + name + " two times", false;
        names.push_back(std::move(name));
        stored += storedSize;
        at += kRecordFixedSize + nameSize;
    }
    if (at != size) return error = "the directory of the script package has bytes after its last file", false;
    if (stored != dataSize) return error = "the files of the script package do not fill its data", false;
    if (std::find(names.begin(), names.end(), "manifest.json") == names.end())
        return error = "the script package has no manifest.json", false;
    return true;
}

// The trailer at the end of `tail` (the end of a file, all of the trailer).
bool readTail(const uint8_t* tail, size_t tailSize, const Footer& f, std::optional<ScriptTrailer>& out,
              std::string& error) {
    const uint8_t* start = tail + tailSize - f.size;
    for (uint32_t i = 0; i < f.padding; ++i)
        if (start[i]) return error = "the padding before the script package is not zero", false;
    const uint64_t bodySize = f.size - kFooterSize - f.padding, dataSize = bodySize - f.directory;
    ScriptTrailer t;
    t.flags = f.flags, t.directorySize = f.directory;
    if (!readDirectory(start + f.padding + dataSize, f.directory, dataSize, t.fileCount, error)) return false;
    t.body.assign(start + f.padding, start + f.padding + bodySize);
    out = std::move(t);
    return true;
}

// The offset of the MPQ header that the game reads (each 512 bytes, as StormLib looks), or -1.
int64_t mpqHeader(const Bytes& map) {
    for (size_t at = 0; at + 32 <= map.size(); at += 512)
        if (map[at] == 'M' && map[at + 1] == 'P' && map[at + 2] == 'Q' && map[at + 3] == 0x1A) return int64_t(at);
    return -1;
}

std::vector<std::string> words(const std::string& line) {
    std::istringstream s(line);
    std::vector<std::string> w;
    for (std::string x; s >> x;) w.push_back(x);
    return w;
}

// The link file as a JSON object: true with an empty object when there is no file.
bool readLinkJson(const fs::path& map, Json& j, std::string& error) {
    j = {}, j.type = Json::Type::Object;
    std::ifstream in(linkFile(map), std::ios::binary);
    if (!in) return true;
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    JsonParser p{text};
    j = p.value();
    if (!p.ok || j.type != Json::Type::Object) return error = "The file " + u8(linkFile(map).filename()) + " is not a JSON object.", false;
    return true;
}

}  // namespace

bool readTrailer(const Bytes& file, std::optional<ScriptTrailer>& out, std::string& error) {
    out.reset();
    if (file.size() < size_t(kFooterSize)) return true;
    bool found = false;
    Footer f;
    if (!readFooter(file.data() + file.size() - kFooterSize, file.size(), found, f, error)) return false;
    if (!found) return true;
    return readTail(file.data(), file.size(), f, out, error);
}

bool readTrailer(const fs::path& file, std::optional<ScriptTrailer>& out, std::string& error) {
    out.reset();
    std::ifstream in(file, std::ios::binary);
    if (!in) return error = "could not open " + file.string(), false;
    in.seekg(0, std::ios::end);
    const uint64_t size = uint64_t(in.tellg());
    if (size < uint64_t(kFooterSize)) return true;
    uint8_t footer[kFooterSize];
    in.seekg(std::streamoff(size - kFooterSize));
    if (!in.read(reinterpret_cast<char*>(footer), kFooterSize)) return error = "could not read " + file.string(), false;
    bool found = false;
    Footer f;
    if (!readFooter(footer, size, found, f, error)) return false;
    if (!found) return true;
    Bytes tail(size_t(f.size));
    in.seekg(std::streamoff(size - f.size));
    if (!in.read(reinterpret_cast<char*>(tail.data()), std::streamsize(tail.size()))) return error = "could not read " + file.string(), false;
    return readTail(tail.data(), tail.size(), f, out, error);
}

bool withTrailer(const Bytes& map, const ScriptTrailer& trailer, Bytes& out, std::string& error) {
    const int64_t header = mpqHeader(map);
    if (header < 0) return error = "the map has no MPQ archive", false;
    // The ranges that the game's map reader reads from the header (ScriptStorageUtils.findPaddingSize): a range that
    // starts inside the trailer would read its bytes; the padding up to its end keeps them zeros, and can reach
    // another range.
    auto i32 = [&](int64_t at) { return int64_t(int32_t(get32(map.data() + at))); };
    const int64_t hashStart = header + i32(header + 16), blockStart = header + i32(header + 20);
    const int64_t hashSize = int64_t(get32(map.data() + header + 24) & 0x0FFFFFFF) * 16, blockSize = int64_t(get32(map.data() + header + 28)) * 16;
    const int64_t archiveEnd = header + int64_t(get32(map.data() + header + 8));
    const int64_t starts[3] = {header, hashStart, blockStart}, ends[3] = {header + 0x2C, hashStart + hashSize, blockStart + blockSize};
    const int64_t mapSize = int64_t(map.size()), bodySize = int64_t(trailer.body.size()) + kFooterSize;
    int64_t end = mapSize;
    if (archiveEnd > end && archiveEnd - mapSize <= int64_t(kMaximumPadding)) end = archiveEnd;
    for (bool extended = true; extended;) {
        extended = false;
        for (int i = 0; i < 3; ++i) {
            if (starts[i] < 0 || ends[i] <= end || starts[i] >= end + bodySize) continue;
            if (ends[i] - mapSize > int64_t(kMaximumPadding)) return error = "an MPQ table of the map ends too far past the map", false;
            end = ends[i], extended = true;
        }
    }
    const uint32_t padding = uint32_t(end - mapSize);
    if (uint64_t(mapSize) + padding + uint64_t(bodySize) > kMaximumFileSize) return error = "the map with its script package is too large", false;
    out.clear();
    out.reserve(map.size() + padding + size_t(bodySize));
    out.insert(out.end(), map.begin(), map.end());
    out.insert(out.end(), padding, 0);
    out.insert(out.end(), trailer.body.begin(), trailer.body.end());
    put16(out, kTrailerVersion), put16(out, trailer.flags), put32(out, padding), put32(out, trailer.directorySize);
    put64(out, uint64_t(padding) + uint64_t(bodySize));
    out.insert(out.end(), std::begin(kMagic), std::end(kMagic));
    return true;
}

bool appendTrailer(const fs::path& file, const ScriptTrailer& trailer, std::string& error) {
    Bytes map;
    {
        std::ifstream in(file, std::ios::binary);
        if (!in) return error = "could not open " + file.string(), false;
        map.assign(std::istreambuf_iterator<char>(in), {});
    }
    Bytes out;
    if (!withTrailer(map, trailer, out, error)) return false;
    {
        std::ofstream o(file, std::ios::binary | std::ios::trunc);
        if (!o.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size())) || !o.flush())
            return error = "could not write " + file.string(), false;
    }
    // The file again: the same trailer, and the map's scenario through the MPQ (the padding kept its ranges).
    std::optional<ScriptTrailer> back;
    if (!readTrailer(file, back, error)) return error = "the written script package does not read back: " + error, false;
    if (!back || back->flags != trailer.flags || back->body != trailer.body) return error = "the written script package does not read back the same", false;
    Bytes chk;
    if (!readMapChk(file, chk, error)) return error = "the map with its script package does not open: " + error, false;
    return true;
}

// --- The SC4J install ------------------------------------------------------------------------------------------------

bool findInstall(const fs::path& root, Install& out, std::string& problem) {
    out = {};
    std::error_code ec;
    if (root.empty() || !fs::is_directory(root, ec)) return problem = "The folder is not there.", false;
    out.root = root;
#ifdef _WIN32
    for (const char* n : {"SC4J-cli.exe", "SC4J.bat"})
#else
    for (const char* n : {"SC4J"})
#endif
        if (const fs::path p = root / n; out.launcher.empty() && fs::is_regular_file(p, ec)) out.launcher = p;
    if (out.launcher.empty()) return problem = "The folder has no SC4J launcher. Select the folder of SC4J.", false;
    out.launchFile = root / "runtime" / "bin" / "sc4j-runtime.launch";
    if (!fs::is_regular_file(out.launchFile, ec)) return problem = "The folder has no SC4J runtime (runtime" + std::string(1, char(fs::path::preferred_separator)) + "bin). Select the folder of SC4J.", false;
#ifdef _WIN32
    const fs::path java = root / "java" / "bin" / "java.exe";
#else
    const fs::path java = root / "java" / "bin" / "java";
#endif
    out.java = fs::is_regular_file(java, ec) ? java : fs::path("java");
    if (const fs::path jar = root / "mods" / (std::string(kModId) + ".jar"); fs::is_regular_file(jar, ec)) out.modJar = jar;
    return true;
}

std::vector<std::string> launcherArgs(const Install& install, const std::vector<std::string>& args) {
    const std::string launcher = u8(install.launcher);
#ifdef _WIN32
    if (lower(install.launcher.extension().string()) == ".bat") {
        // (a batch file runs through cmd.exe, which runProcess gives its line as it is: /s takes the quotes around the
        // whole line away, each argument keeps its own)
        std::string line = "\"" + launcher + "\"";
        for (const std::string& a : args) line += " \"" + a + "\"";
        return {"cmd.exe", "/d", "/s", "/c", "\"" + line + "\""};
    }
#endif
    std::vector<std::string> out{launcher};
    out.insert(out.end(), args.begin(), args.end());
    return out;
}

std::vector<std::string> scriptToolArgs(const Install& install, const std::vector<std::string>& args) {
    std::vector<std::string> all{"tool", kModId, kScriptTool};
    all.insert(all.end(), args.begin(), args.end());
    return launcherArgs(install, all);
}

bool runtimeArgs(const Install& install, const fs::path& map, int inspectPort, std::vector<std::string>& out, std::string& error, bool melee) {
    out.clear();
    std::ifstream in(install.launchFile, std::ios::binary);
    if (!in) return error = "could not read " + install.launchFile.string(), false;
    if (install.modJar.empty()) return error = "the SC4J install has no SC:R Enhanced", false;
    out.push_back(u8(install.java));
    if (inspectPort > 0) out.push_back("-Dsc4j.scr-enhanced.inspect=" + std::to_string(inspectPort));
    const std::string home = u8(install.root / "runtime");
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos) continue;
        line.erase(0, first);
        for (size_t at; (at = line.find("${APP_HOME}")) != std::string::npos;) line.replace(at, 11, home);
        out.push_back(line);
    }
    for (const std::string& a : {std::string("--install"), u8(install.root), std::string("--mod"), u8(install.modJar), std::string("--")})
        out.push_back(a);
    if (melee) {
        for (const std::string& a : {std::string("--melee"), u8(map), std::string("--computer"), std::string("random")}) out.push_back(a);
    } else {
        out.push_back("--ums"), out.push_back(u8(map));
    }
    return true;
}

ModState modState(const std::vector<std::string>& listLines, const std::string& modId) {
    ModState m;
    bool in = false;
    for (const std::string& line : listLines) {
        const bool indented = !line.empty() && (line[0] == ' ' || line[0] == '\t');
        if (indented) {
            if (in) {
                const size_t first = line.find_first_not_of(" \t");
                if (first != std::string::npos) m.reasons.push_back(line.substr(first));
            }
            continue;
        }
        const std::vector<std::string> w = words(line);
        in = w.size() >= 2 && (w[0] == "READY" || w[0] == "WARNING" || w[0] == "ERROR") && w[1] == modId;
        if (in) m.found = true, m.status = w[0], m.reasons.clear();
    }
    return m;
}

bool listsTool(const std::vector<std::string>& toolLines, const std::string& modId, const std::string& tool) {
    return std::any_of(toolLines.begin(), toolLines.end(), [&](const std::string& line) {
        const std::vector<std::string> w = words(line);
        return w.size() >= 2 && w[0] == modId && w[1] == tool;
    });
}

// --- Script folders --------------------------------------------------------------------------------------------------

bool readScriptProject(const fs::path& folder, ScriptProject& out, std::string& problem) {
    out = {};
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) return problem = "The script folder is not there.", false;
    out.folder = folder;
    const bool ts = fs::is_regular_file(folder / "tsconfig.json", ec);
    out.typeScript = ts;
    out.scriptFolder = ts ? folder / "script" : folder;
    const fs::path manifest = out.scriptFolder / "manifest.json";
    std::ifstream in(manifest, std::ios::binary);
    if (!in) {
        problem = ts ? "The TypeScript project has no script" + std::string(1, char(fs::path::preferred_separator)) + "manifest.json."
                     : "The folder has no manifest.json. Select a script folder, or make one.";
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    JsonParser p{text};
    const Json j = p.value();
    std::string main = p.ok && j.type == Json::Type::Object ? j.str("main", "main.js") : "main.js";
    if (ts) {
        // (the source of the main script: src/<main without .js>.ts, else src/main.ts)
        fs::path src = folder / "src" / pathOf(main);
        src.replace_extension(".ts");
        out.mainFile = fs::is_regular_file(src, ec) ? src : folder / "src" / "main.ts";
    } else {
        out.mainFile = folder / pathOf(main);
    }
    out.builtMain = out.scriptFolder / pathOf(main);
    return true;
}

Build typeScriptBuild(const ScriptProject& project, fs::path* newer) {
    if (!project.typeScript) return Build::Built;
    std::error_code ec;
    if (!fs::is_regular_file(project.builtMain, ec)) return Build::NotBuilt;
    // The newest file of `ext` under `dir` (not node_modules); false when there is none.
    auto newest = [](const fs::path& dir, const char* ext, fs::file_time_type& at, fs::path* file) {
        bool any = false;
        std::error_code e;
        for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, e);
             !e && it != fs::recursive_directory_iterator(); it.increment(e)) {
            if (it->is_directory(e)) {
                if (it->path().filename() == "node_modules") it.disable_recursion_pending();
                continue;
            }
            const std::string name = it->path().filename().string();
            auto ends = [&](const std::string& s) { return name.size() >= s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0; };
            if (!ends(ext) || ends(".d.ts")) continue;  // (a declaration file: tsc writes no .js for it)
            const fs::file_time_type t = it->last_write_time(e);
            if (e || (any && t <= at)) continue;
            at = t, any = true;
            if (file) *file = it->path();
        }
        return any;
    };
    fs::file_time_type built{}, source{};
    fs::path changed;
    if (!newest(project.scriptFolder, ".js", built, nullptr)) return Build::NotBuilt;
    if (newest(project.folder / "src", ".ts", source, &changed) && source > built) {
        if (newer) *newer = changed;
        return Build::Older;
    }
    return Build::Built;
}

fs::path linkFile(const fs::path& map) {
    fs::path f = map;
    return f.replace_extension(kLinkExtension);
}

bool readLink(const fs::path& map, Link& link, std::string& error) {
    link = {};
    Json j;
    if (!readLinkJson(map, j, error)) return false;
    if (const std::string script = j.str("script"); !script.empty()) {
        const fs::path f = pathOf(script);
        link.folder = (f.is_absolute() ? f : map.parent_path() / f).lexically_normal();
    }
    link.melee = j.str("run") == "melee";
    return true;
}

bool writeLink(const fs::path& map, const Link& link, std::string& error) {
    Json j;
    std::string ignored;
    if (!readLinkJson(map, j, ignored)) j = {}, j.type = Json::Type::Object;  // (a damaged file: written again)
    std::vector<JsonField> fields;
    if (!link.folder.empty()) {
        std::error_code ec;
        fs::path rel = fs::relative(link.folder, map.parent_path(), ec);
        if (ec || rel.empty()) rel = link.folder;  // (another drive: the full path)
        Json s;
        s.type = Json::Type::String, s.s = u8(rel.is_absolute() ? rel : fs::path(rel.generic_u8string()));
        fields.push_back({"script", s});
    }
    if (link.melee) {
        Json r;
        r.type = Json::Type::String, r.s = "melee";
        fields.push_back({"run", r});
    }
    for (JsonField& f : j.fields)
        if (f.first != "script" && f.first != "run") fields.push_back(std::move(f));
    const fs::path file = linkFile(map);
    std::error_code ec;
    if (fields.empty()) {  // (all the defaults: no file)
        fs::remove(file, ec);
        if (ec) return error = "Could not remove " + u8(file) + ".", false;
        return true;
    }
    j.fields = std::move(fields);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << jsonText(j) << "\n";
    out.close();
    if (!out) return error = "Could not write " + u8(file) + ".", false;
    return true;
}

// --- What the script tool prints -------------------------------------------------------------------------------------

bool parseFinding(const std::string& line, Finding& out) {
    out = {};
    for (const char* kind : {": error: ", ": warning: "}) {
        const size_t at = line.find(kind);
        if (at == std::string::npos || at == 0) continue;
        std::string where = line.substr(0, at);
        out.error = kind[2] == 'e';
        out.message = line.substr(at + std::strlen(kind));
        // "<file>:<line>": the last ':' with digits after it (a Windows path has a ':' after its drive letter too)
        const size_t colon = where.rfind(':');
        if (colon != std::string::npos && colon + 1 < where.size() &&
            std::all_of(where.begin() + std::ptrdiff_t(colon) + 1, where.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            out.line = std::atoi(where.c_str() + colon + 1);
            where.resize(colon);
        }
        out.file = where;
        return true;
    }
    return false;
}

std::string packedFile(const std::vector<std::string>& lines) {
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
        const std::string& l = *it;
        const size_t into = l.find(" resources into ");
        if (l.rfind("Packed ", 0) != 0 || into == std::string::npos || l.back() != '.') continue;
        return l.substr(into + 16, l.size() - into - 17);
    }
    return {};
}

std::string packedCompatibility(const std::vector<std::string>& lines) {
    for (const std::string& l : lines) {
        if (l.rfind("The map is enhanced-only", 0) == 0) return "enhanced-only";
        if (l.rfind("The map is compatible", 0) == 0) return "compatible";
    }
    return {};
}

// --- DevTools --------------------------------------------------------------------------------------------------------

std::string inspectListUrl(int port) { return "http://127.0.0.1:" + std::to_string(port) + "/json/list"; }

std::string devtoolsUrl(const std::string& jsonList) {
    JsonParser p{jsonList};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Array) return {};
    for (const Json& t : j.items)
        if (t.type == Json::Type::Object && t.str("title").rfind("SC:R Enhanced script", 0) == 0) return t.str("devtoolsFrontendUrl");
    return {};
}

std::string devtoolsOverHttp(const std::string& devtoolsUrl, int browserPort) {
    const size_t q = devtoolsUrl.find('?');
    if (q == std::string::npos || q + 1 >= devtoolsUrl.size()) return {};
    return "http://127.0.0.1:" + std::to_string(browserPort) + "/devtools/js_app.html" + devtoolsUrl.substr(q);
}

std::string newTabUrl(int browserPort, const std::string& url) {
    static const char* const kHex = "0123456789ABCDEF";
    std::string out = "http://127.0.0.1:" + std::to_string(browserPort) + "/json/new?";
    for (const unsigned char c : url) {  // (the browser reads the whole query as the address: its ? & = encoded)
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
        else out += '%', out += kHex[c >> 4], out += kHex[c & 15];
    }
    return out;
}

std::vector<std::string> blankTabs(const std::string& jsonList) {
    std::vector<std::string> out;
    JsonParser p{jsonList};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Array) return out;
    for (const Json& t : j.items)
        if (t.type == Json::Type::Object && t.str("type") == "page" && t.str("url") == "about:blank" && !t.str("id").empty()) out.push_back(t.str("id"));
    return out;
}

int activePort(const std::string& fileText) {
    int port = 0;
    for (const char c : fileText) {
        if (c < '0' || c > '9') break;
        port = port * 10 + (c - '0');
        if (port > 65535) return 0;
    }
    return port;
}

}  // namespace stardraft::screnhanced
