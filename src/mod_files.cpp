#include "stardraft/mod_files.h"
#include "stardraft/mod_interface.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <utility>

#include "byteio.h"
#include "mod_disk.h"
#include "stardraft/dat_extras.h"
#include "stardraft/game_data.h"
#include "stardraft/hd_assets.h"
#include "stardraft/iscript.h"
#include "stardraft/media.h"
#include "stardraft/sprites.h"
#include "tbl.h"
#include "utf8.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
std::string lowerName(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool ends(const std::string& s, std::string_view with) { return s.size() >= with.size() && s.compare(s.size() - with.size(), with.size(), with) == 0; }

// The parts of a name; none: a name that leaves the folder, or one of StarDraft's own files.
std::vector<std::string> partsOf(const std::string& name) {
    std::vector<std::string> out(1);
    for (char c : name)
        if (c == '\\' || c == '/') out.emplace_back();
        else out.back() += c;
    for (const std::string& p : out)
        if (p.empty() || p[0] == '.' || p.find(':') != std::string::npos) return {};
    if (!validUtf8(name)) return {};  // (a name in a damaged or old .tbl can be no UTF-8: it is no file of the folder)
    return out;
}

bool readDisk(const fs::path& file, Bytes& out, std::string& error) {
    std::error_code ec;
    if (fs::is_directory(file, ec)) return error = "cannot read " + utf8(file), false;  // (Linux opens a folder too, and its read throws)
    std::ifstream in(file, std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(in), {});
    return (in.is_open() && !in.bad()) || (error = "cannot read " + utf8(file), false);
}
// In one step: a program that reads the file at this time gets the old one or the new one.
bool writeDisk(const fs::path& file, const Bytes& b, std::string& error) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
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

}  // namespace

std::vector<ModFolderFiles::Entry> ModFolderFiles::list(const std::vector<std::string>& gameNames) const {
    std::map<std::string, Entry> all;
    for (const std::string& n : gameNames)
        if (n.find('\\') != std::string::npos || n.find('/') != std::string::npos || n.find('.') != std::string::npos)  // (else a number for a name: not a path that the game asks for)
            all.try_emplace(lowerName(n), Entry{n, false, true});
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder_, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (utf8(it->path().filename()).rfind('.', 0) == 0) {  // (.git, .stardraft)
            it.disable_recursion_pending();
            continue;
        }
        std::error_code e2;
        if (!it->is_regular_file(e2)) continue;
        std::string n = utf8(it->path().lexically_relative(folder_));
        std::replace(n.begin(), n.end(), '/', '\\');
        const auto [at, fresh] = all.try_emplace(lowerName(n), Entry{n, true, false});
        at->second.mod = true;
    }
    std::vector<Entry> out;
    out.reserve(all.size());
    for (auto& [key, e] : all) out.push_back(std::move(e));
    return out;
}

std::string ModFolderFiles::place(const std::string& name) const {
    const std::string n = lowerName(name);
    if (!xmlTexts_ || !(n == "rez\\stat_txt.json" || (n.starts_with("locales\\") && ends(n, "\\assets\\rez\\stat_txt.json")))) return name;
    const std::string xml = name.substr(0, name.size() - 4) + "xml";
    return ModFolderFiles(game_, folder_).has(xml) ? xml : name;
}
bool ModFolderFiles::gameTexts(const std::string& name, Bytes& out, std::string& error) const {
    return game_.readFileOffThread(name, out, error) || game_.readFileOffThread("locales\\enUS\\Assets\\rez\\stat_txt.json", out, error);
}

fs::path ModFolderFiles::file(const std::string& name) const {
    const std::vector<std::string> parts = partsOf(place(name));
    if (parts.empty() || folder_.empty()) return {};  // (no folder: only the game's files)
    fs::path at = folder_;
    for (const std::string& part : parts) {
        std::error_code ec;
        fs::path found = at / fs::path(std::u8string(part.begin(), part.end()));
        const std::string want = lowerName(part);
        for (fs::directory_iterator it(at, ec), end; !ec && it != end; it.increment(ec))
            if (const fs::path here = it->path().filename(); here.native().size() <= want.size() && lowerName(utf8(here)) == want) {  // (the size first: a folder can have thousands of files)
                found = it->path();
                break;
            }
        at = std::move(found);
    }
    return at;
}

bool ModFolderFiles::has(const std::string& name) const {
    const fs::path p = file(name);
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec);
}

bool ModFolderFiles::read(const std::string& name, Bytes& out, bool& mod, std::string& error) const {
    mod = has(name);
    if (mod && place(name) != name) {
        Bytes xml, game;
        return readDisk(file(name), xml, error) && gameTexts(name, game, error) && StatTxt::fromXml(xml, game, out, error);
    }
    return mod ? readDisk(file(name), out, error) : game_.readFileOffThread(name, out, error);
}

std::vector<std::string> ModFolderFiles::strings(const std::string& name) const {
    Bytes b;
    bool mod = false;
    std::string error;
    return read(name, b, mod, error) ? parseTbl(b).strings : std::vector<std::string>();
}

// .stardraft\old\files\<name>.N: `last` gets the highest N (0: none); the path is that one's. `all`: each N, the lowest first.
fs::path ModFolderFiles::oldFile(const std::string& name, int& last, std::vector<int>* all) const {
    fs::path folder = folder_ / ".stardraft" / "old" / "files";
    const std::vector<std::string> parts = partsOf(lowerName(name));
    last = 0;
    if (parts.empty()) return {};
    for (size_t i = 0; i + 1 < parts.size(); ++i) folder /= fs::path(std::u8string(parts[i].begin(), parts[i].end()));
    const std::string start = parts.back() + ".";
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = lowerName(utf8(it->path().filename()));
        if (n.rfind(start, 0) == 0 && n.size() > start.size() && n.size() < start.size() + 9 && std::all_of(n.begin() + long(start.size()), n.end(), [](unsigned char c) { return std::isdigit(c); }))
            if (const int k = std::atoi(n.c_str() + start.size()); k > 0) {
                last = std::max(last, k);
                if (all) all->push_back(k);
            }
    }
    if (all) std::sort(all->begin(), all->end());
    const std::string own = start + std::to_string(last);
    return folder / fs::path(std::u8string(own.begin(), own.end()));
}

// The versions that stay (SCR-351): the first, which is the mod's from before StarDraft changed it, the last ones, and before these the last one of a day.
void ModFolderFiles::thinOld(const std::string& name) const {
    constexpr size_t kLast = 4, kDays = 10;
    int last = 0;
    std::vector<int> all;
    fs::path old = oldFile(name, last, &all);
    std::set<long long> days;
    for (size_t k = all.size() > kLast ? all.size() - kLast : 0; k-- > 1;) {
        old.replace_extension("." + std::to_string(all[k]));
        std::error_code ec;
        const auto when = fs::last_write_time(old, ec);
        const long long day = ec ? 0 : std::chrono::duration_cast<std::chrono::hours>(when.time_since_epoch()).count() / 24;
        if (days.size() >= kDays || !days.insert(day).second) fs::remove(old, ec);
    }
}

namespace {
thread_local ModFileRecord* gRecord = nullptr;
}
ModFileRecord::Scope::Scope(ModFileRecord& r) : before_(std::exchange(gRecord, &r)) {}
ModFileRecord::Scope::~Scope() { gRecord = before_; }
bool ModFileRecord::touch(const fs::path& folder, const std::string& name, const fs::path& file, std::string& error) {
    if (!gRecord || gRecord->folder_ != folder || gRecord->files_.count(lowerName(name))) return true;
    ModFileChange c{name, {}, {}};
    std::error_code ec;
    if (fs::is_regular_file(file, ec) && !readDisk(file, c.was, error)) return false;
    gRecord->files_.emplace(lowerName(name), std::move(c));
    return true;
}
std::vector<ModFileChange> ModFileRecord::changes() const {
    const GameData none;
    const ModFolderFiles files(none, folder_);
    std::vector<ModFileChange> out;
    for (const auto& [key, c] : files_) {
        ModFileChange to = c;
        std::string error;
        if (files.has(c.name)) readDisk(files.file(c.name), to.now, error);
        if (to.was != to.now) out.push_back(std::move(to));
    }
    return out;
}

bool ModFolderFiles::undo(const std::vector<ModFileChange>& step, bool redo, std::string& error) const {
    std::vector<std::pair<std::string, Bytes>> to;
    for (const ModFileChange& c : step) {
        Bytes is;
        if (has(c.name) && !readDisk(file(c.name), is, error)) return false;
        if (is != (redo ? c.was : c.now)) return error = "This file has a later change: " + c.name, false;
        to.push_back({c.name, redo ? c.now : c.was});
    }
    return change(to, error);
}

bool ModFolderFiles::write(const std::string& name, const Bytes& bytes, std::string& error, bool keepOld) const {
    if (const std::string xml = place(name); xml != name) {
        Bytes now, game;
        return readDisk(file(name), now, error) && gameTexts(name, game, error) && StatTxt::intoXml(bytes, game, now, error) && ModFolderFiles(game_, folder_).write(xml, now, error, keepOld);
    }
    const fs::path to = file(name);
    if (to.empty()) return error = "not a game file name: " + name, false;
    if (!ModFileRecord::touch(folder_, name, to, error)) return false;
    if (has(name)) {
        Bytes was;
        if (!readDisk(to, was, error)) return false;
        if (was == bytes) return true;
        int last = 0;
        fs::path old = keepOld ? oldFile(name, last) : fs::path();
        if (keepOld && !writeDisk(old.replace_extension("." + std::to_string(last + 1)), was, error)) return false;
        if (!writeDisk(to, bytes, error)) return false;
        if (keepOld) thinOld(name);
        return true;
    }
    return writeDisk(to, bytes, error);
}

bool ModFolderFiles::reset(const std::string& name, std::string& error, bool keepOld) const {
    if (const std::string xml = place(name); xml != name) return ModFolderFiles(game_, folder_).reset(xml, error, keepOld);
    if (!has(name)) return true;
    const fs::path own = file(name);
    if (!ModFileRecord::touch(folder_, name, own, error)) return false;
    Bytes was;
    int last = 0;
    fs::path old = oldFile(name, last);
    if (keepOld && (!readDisk(own, was, error) || !writeDisk(old.replace_extension("." + std::to_string(last + 1)), was, error))) return false;
    std::error_code ec;
    fs::remove(own, ec);
    if (ec) return error = "cannot remove " + utf8(own) + " (" + ec.message() + ")", false;
    if (keepOld) thinOld(name);
    return true;
}

bool ModFolderFiles::change(const std::vector<std::pair<std::string, Bytes>>& files, std::string& error) const {
    std::vector<std::pair<fs::path, Bytes>> all;
    std::vector<fs::path> olds;
    const auto failed = [&] {
        std::error_code ec;
        for (const fs::path& f : olds) fs::remove(f, ec);
        return false;
    };
    for (const auto& [name, bytes] : files) {
        const fs::path to = file(name);
        if (to.empty()) return error = "not a game file name: " + name, failed();
        if (!ModFileRecord::touch(folder_, name, to, error)) return failed();
        if (has(name)) {
            Bytes was;
            if (!readDisk(to, was, error)) return failed();
            if (was == bytes && !bytes.empty()) continue;
            int last = 0;
            fs::path old = oldFile(name, last);
            old.replace_extension("." + std::to_string(last + 1));
            if (!writeDisk(old, was, error)) return failed();
            olds.push_back(old);
        } else if (bytes.empty()) continue;
        all.emplace_back(to, bytes);
    }
    if (!moddisk::writeAll(all, error)) return failed();
    for (const auto& [name, bytes] : files) thinOld(name);
    return true;
}

bool ModFolderFiles::hasOld(const std::string& name) const {
    int last = 0;
    oldFile(name, last);
    return last > 0;
}

bool ModFolderFiles::restore(const std::string& name, std::string& error) const {
    int last = 0;
    std::vector<int> all;
    fs::path old = oldFile(name, last, &all);
    const fs::path own = file(name);
    if (!last) return error = "there is no version before this one", false;
    if (!ModFileRecord::touch(folder_, name, own, error)) return false;
    Bytes was, now;
    if (!readDisk(old, was, error)) return false;
    const bool had = has(name);
    if (had && !readDisk(own, now, error)) return false;
    // (the file of now is safe before the other one's goes)
    fs::path next = old;
    next += ".next";
    std::error_code ec;
    if (had && !writeDisk(next, now, error)) return false;
    if (!writeDisk(own, was, error)) return fs::remove(next, ec), false;
    if (!had) return fs::remove(old, ec), true;
    // (the first version stays where it is, so that it is never one of those that go: the file of now comes after it)
    if (all.size() == 1) old.replace_extension("." + std::to_string(last + 1));
    fs::rename(next, old, ec);
    return !ec || (error = "cannot write " + utf8(old), false);
}

// --- What a file shows ----------------------------------------------------------------------------------------------------------

GameFileKind gameFileKind(const std::string& name) {
    const std::string n = lowerName(name);
    const auto any = [&](std::initializer_list<const char*> list) { return std::any_of(list.begin(), list.end(), [&](const char* e) { return ends(n, e); }); };
    if (any({".png", ".jpg", ".dds", ".pcx", ".grp", ".anim", ".wpe"})) return GameFileKind::Picture;
    if (any({".json", ".txt", ".htm", ".html", ".xml", ".js", ".srt", ".css", ".ini", ".cfg", ".hlsl9", ".hlsl", ".glsl", ".md", ".py"}) || n == "samase\\plugins" || n == "samase\\plugins64" || n == "samase\\special_files") return GameFileKind::Text;
    if (any({".tbl"})) return GameFileKind::Strings;
    if (any({".wav", ".ogg"})) return GameFileKind::Sound;
    if (any({".webm", ".smk"})) return GameFileKind::Video;
    if (n.size() > 4 && n.compare(n.size() - 4, 3, ".lo") == 0 && std::string_view("abdfglosux").find(n.back()) != std::string_view::npos) return GameFileKind::Overlay;
    return GameFileKind::Other;
}

namespace {

bool pcxPicture(const Bytes& b, std::vector<uint8_t>& index, std::vector<uint8_t>& palette, int& w, int& h) {
    if (b.size() < 128 + 769 || b[0] != 10 || b[3] != 8 || b[65] != 1) return false;
    w = readU16(b, 8) - readU16(b, 4) + 1, h = readU16(b, 10) - readU16(b, 6) + 1;
    const int line = readU16(b, 66);
    if (w <= 0 || h <= 0 || line < w || size_t(line) * size_t(h) > (64u << 20)) return false;
    std::vector<uint8_t> raw;
    const size_t end = b.size() - 769, want = size_t(line) * size_t(h);
    for (size_t p = 128; raw.size() < want && p < end;) {
        const uint8_t c = b[p++];
        if ((c & 0xC0) == 0xC0 && p < end) raw.insert(raw.end(), size_t(c & 0x3F), b[p++]);
        else raw.push_back(c);
    }
    raw.resize(want);
    index.resize(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) std::copy_n(raw.begin() + long(size_t(y) * size_t(line)), w, index.begin() + long(size_t(y) * size_t(w)));
    palette.assign(b.end() - 768, b.end());
    return true;
}

// 32 bits for each pixel, red first: the game has such files beside the compressed ones.
bool plainDds(std::span<const uint8_t> d) { return d.size() >= 128 && std::memcmp(d.data(), "DDS ", 4) == 0 && readU32(d, 84) == 0 && readU32(d, 88) == 32 && readU32(d, 92) == 0xFF; }
bool ddsPicture(std::span<const uint8_t> d, ArtPicture& p) {
    if (DdsTexture t; t.parse(d)) return p.width = t.width, p.height = t.height, decodeDds(t, 0, 0, t.width, t.height, p.rgba), true;
    if (!plainDds(d)) return false;
    const size_t h = readU32(d, 12), w = readU32(d, 16);
    if (!w || !h || w > 32768 || h > 32768 || d.size() - 128 < w * h * 4) return false;
    p.width = int(w), p.height = int(h), p.rgba.assign(d.begin() + 128, d.begin() + long(128 + w * h * 4));
    return true;
}

// The colors that the game gives a .grp: a palette of 256 colors, RGB.
std::vector<uint8_t> grpColors(const GameData& game, const std::string& lower) {
    std::vector<uint8_t> pal(768);
    Bytes b;
    std::string err;
    if (game.readFileOffThread("tileset\\jungle.wpe", b, err) && b.size() >= 1024)
        for (size_t i = 0; i < 256; ++i) std::copy_n(b.begin() + long(4 * i), 3, pal.begin() + long(3 * i));
    std::vector<uint8_t> index, own;
    int w = 0, h = 0;
    const bool icons = lower.find("cmdicons") != std::string::npos;
    if (game.readFileOffThread(icons ? "unit\\cmdbtns\\ticon.pcx" : "game\\tunit.pcx", b, err) && pcxPicture(b, index, own, w, h)) {
        const std::vector<uint8_t> all = pal;
        // (ticon.pcx: 16 colors for each state of an icon; tunit.pcx: 8 for each player, in the colors 8 to 15)
        for (size_t i = 0; i < size_t(icons ? 16 : 8) && i < index.size(); ++i) std::copy_n(all.begin() + 3 * index[i], 3, pal.begin() + long(3 * (i + (icons ? 0 : 8))));
    }
    return pal;
}

}  // namespace

static bool tooLarge(int w, int h) { return int64_t(w) * h > kMostPicturePixels; }  // (a damaged file can say 65535 x 65535)
static bool readPicture(const GameData& game, const std::string& name, const Bytes& b, int image, int frame, GameFilePicture& out, std::string& error);
bool gameFilePicture(const GameData& game, const std::string& name, const Bytes& bytes, int image, int frame, GameFilePicture& out, std::string& error) {
    if (!readPicture(game, name, bytes, image, frame, out, error)) return out.picture = {}, false;
    if (tooLarge(out.picture.width, out.picture.height)) return out.picture = {}, error = "The picture is too large", false;
    return true;
}
static bool readPicture(const GameData& game, const std::string& name, const Bytes& b, int image, int frame, GameFilePicture& out, std::string& error) {
    out = {};
    const std::string n = lowerName(name);
    ArtPicture& p = out.picture;
    const auto unknown = [&] { return error = "StarDraft cannot show this file", false; };
    if (ends(n, ".png") || ends(n, ".jpg")) {
        const std::string s(b.begin(), b.end());
        return decodePicture(s, p.width, p.height, p.rgba, 32768) || unknown();  // (a sprite sheet can be wide)
    }
    if (ends(n, ".dds")) {
        return ddsPicture(b, p) || unknown();
    }
    if (ends(n, ".dds.grp")) {
        DdsGrp g;
        if (!g.read(b, error)) return false;
        out.frames = int(g.frames.size());
        return (frame >= 0 && frame < out.frames && ddsPicture(g.frames[size_t(frame)].dds, p)) || unknown();
    }
    if (ends(n, ".anim")) {
        AnimFile a;
        if (!a.read(b, error)) return false;
        out.images = int(a.images.size());
        if (image < 0 || image >= out.images) return unknown();
        out.frames = int(a.images[size_t(image)].frames.size());
        if (!out.frames) return error = a.images[size_t(image)].ref ? "This image shows the graphics of image " + std::to_string(a.images[size_t(image)].ref) : "This image has no graphics", false;
        return readAnimPicture(a, image, 0, 0, "diffuse", frame, p) || unknown();
    }
    if (ends(n, ".wpe")) {
        if (b.size() < 1024) return unknown();
        p = ArtPicture::blank(256, 256);
        for (size_t y = 0; y < 256; ++y)
            for (size_t x = 0; x < 256; ++x) {
                const size_t c = (y / 16 * 16 + x / 16) * 4, at = (y * 256 + x) * 4;
                std::copy_n(b.begin() + long(c), 3, p.rgba.begin() + long(at)), p.rgba[at + 3] = 255;
            }
        return true;
    }
    if (ends(n, ".pcx")) {
        std::vector<uint8_t> index, pal;
        int w = 0, h = 0;
        if (!pcxPicture(b, index, pal, w, h)) return unknown();
        p = ArtPicture::blank(w, h);
        for (size_t i = 0; i < index.size(); ++i) std::copy_n(pal.begin() + 3 * index[i], 3, p.rgba.begin() + long(4 * i)), p.rgba[4 * i + 3] = 255;
        return true;
    }
    Grp g;
    if (!g.parse(b) || g.frames.empty() || !g.width || !g.height || tooLarge(g.width, g.height)) return unknown();
    out.frames = int(g.frames.size());
    if (frame < 0 || frame >= out.frames) return unknown();
    const std::vector<uint8_t> pal = grpColors(game, n);
    p = ArtPicture::blank(g.width, g.height);
    const Grp::Frame& f = g.frames[size_t(frame)];
    for (int y = 0; y < f.height && y + f.y < g.height; ++y)
        for (int x = 0; x < f.width && x + f.x < g.width; ++x)
            if (const uint8_t c = f.pixels[size_t(y) * f.width + size_t(x)]) {
                const size_t at = (size_t(y + f.y) * g.width + size_t(x + f.x)) * 4;
                std::copy_n(pal.begin() + 3 * c, 3, p.rgba.begin() + long(at)), p.rgba[at + 3] = 255;
            }
    return true;
}

// The frames of a .grp or .dds.grp file, each a picture of the file's size or of its own.
static bool fileFrames(const GameData& game, const std::string& n, const Bytes& b, std::vector<ArtPicture>& out, std::string& error) {
    if (ends(n, ".dds.grp")) {
        DdsGrp g;
        if (!g.read(b, error)) return false;
        for (const DdsGrp::Frame& f : g.frames) {
            ArtPicture p;
            if (!ddsPicture(f.dds, p) || tooLarge(p.width, p.height)) return error = "StarDraft cannot show this file", false;
            out.push_back(std::move(p));
        }
        return true;
    }
    Grp g;
    if (!g.parse(b) || g.frames.empty() || !g.width || !g.height || int64_t(g.width) * g.height * int64_t(g.frames.size()) > 8192 * 8192) return error = "StarDraft cannot show this file", false;
    const std::vector<uint8_t> pal = grpColors(game, n);
    for (const Grp::Frame& f : g.frames) {
        ArtPicture p = ArtPicture::blank(g.width, g.height);
        for (int y = 0; y < f.height && y + f.y < g.height; ++y)
            for (int x = 0; x < f.width && x + f.x < g.width; ++x)
                if (const uint8_t c = f.pixels[size_t(y) * f.width + size_t(x)]) std::copy_n(pal.begin() + 3 * c, 3, p.at(x + f.x, y + f.y)), p.at(x + f.x, y + f.y)[3] = 255;
        out.push_back(std::move(p));
    }
    return true;
}
static int fileSheetColumns(const std::vector<ArtPicture>& frames, bool grp) {
    int w = 1, h = 1;
    for (const ArtPicture& p : frames) w = std::max(w, p.width), h = std::max(h, p.height);
    return sheetColumns(int(frames.size()), w, h, grp && frames.size() % 17 == 0);
}

bool gameFileSheet(const GameData& game, const std::string& name, const Bytes& bytes, int image, ArtPicture& sheet, SheetGrid& grid, std::string& error) {
    const std::string n = lowerName(name);
    if (ends(n, ".anim")) {
        AnimFile a;
        AnimArt art;
        return a.read(bytes, error) && readAnimArt(a, image, 0, 0, art, error) && artSheet(art, "diffuse", art.frames % 17 == 0, sheet, grid, error);
    }
    std::vector<ArtPicture> frames;
    if (!ends(n, ".grp")) return error = "StarDraft cannot show this file", false;
    return fileFrames(game, n, bytes, frames, error) && makeSheet(frames, fileSheetColumns(frames, !ends(n, ".dds.grp")), sheet, grid, error);
}

bool unitGrpColors(const GameData& game, GrpColors& out, std::string& error) {
    out = {};
    Bytes wpe, tunit;
    std::vector<uint8_t> index, own;
    int w = 0, h = 0;
    if (!game.readFileOffThread("tileset\\jungle.wpe", wpe, error) || !game.readFileOffThread("game\\tunit.pcx", tunit, error)) return false;
    if (wpe.size() < 1024 || !pcxPicture(tunit, index, own, w, h) || index.size() < 7 * 8) return error = "the colors of the game are damaged", false;
    out.palette.assign(wpe.begin(), wpe.begin() + 1024);
    for (size_t i = 0; i < 8; ++i) std::copy_n(wpe.begin() + 4 * index[6 * 8 + i], 3, out.palette.begin() + long(4 * (8 + i)));  // (the white player)
    for (size_t i = 0; i < 256; ++i) out.palette[4 * i + 3] = i ? 255 : 0;
    for (const uint8_t k : PlayerColors::choices())
        if (k && (k < 8 || k > 15)) out.usable.push_back(k);
    return true;
}

bool sheetAsFile(const GameData& game, const std::string& name, const Bytes& was, const ArtPicture& sheet, Bytes& out, std::string& error) {
    const std::string n = lowerName(name);
    const bool dds = ends(n, ".dds.grp");
    std::vector<ArtPicture> frames;
    if (!ends(n, ".grp")) return error = "The picture cannot go into this file", false;
    if (!fileFrames(game, n, was, frames, error)) return false;
    ArtPicture old;
    SheetGrid grid;
    if (!makeSheet(frames, fileSheetColumns(frames, !dds), old, grid, error)) return false;
    if (sheet.width != old.width || sheet.height != old.height)
        return error = "The sprite sheet must have the size of the extracted one: " + std::to_string(old.width) + " x " + std::to_string(old.height), false;
    const auto cell = [&](int i, int w, int h) {
        ArtPicture p = ArtPicture::blank(w, h);
        for (int y = 0; y < h; ++y) std::copy_n(sheet.at(grid.x(grid.column(i)), grid.y(grid.row(i)) + y), size_t(w) * 4, p.at(0, y));
        return p;
    };
    // (a paint program can change the color of a pixel that nobody sees)
    const auto same = [](const ArtPicture& a, const ArtPicture& b) {
        for (size_t i = 0; i < a.rgba.size(); i += 4)
            if (a.rgba[i + 3] != b.rgba[i + 3] || (a.rgba[i + 3] && !std::equal(&a.rgba[i], &a.rgba[i] + 3, &b.rgba[i]))) return false;
        return true;
    };
    if (dds) {
        DdsGrp g;
        if (!g.read(was, error)) return false;
        for (int i = 0; i < int(frames.size()); ++i)
            if (const ArtPicture p = cell(i, frames[size_t(i)].width, frames[size_t(i)].height); !same(p, frames[size_t(i)])) g.set(i, p);
        return out = g.write(), true;
    }
    Grp g;
    GrpColors colors;
    g.parse(was);
    if (!unitGrpColors(game, colors, error)) return false;
    const std::vector<uint8_t> pal = grpColors(game, n);
    for (size_t i = 0; i < 256; ++i) std::copy_n(pal.begin() + long(3 * i), 3, colors.palette.begin() + long(4 * i));
    const bool icons = n.find("cmdicons") != std::string::npos;
    if (icons) {
        colors.usable.clear();
        for (uint8_t k = 1; k < 16; ++k) colors.usable.push_back(k);
    }
    for (int i = 0; i < int(frames.size()); ++i) {
        const ArtPicture p = cell(i, g.width, g.height);
        if (same(p, frames[size_t(i)])) continue;
        AnimArt art;
        art.scale = 1;
        setArtPicture(art, "diffuse", 0, p);
        // The colors of player 1 are those of each player.
        ArtPicture team = ArtPicture::blank(p.width, p.height);
        for (size_t k = 0; k < p.rgba.size() && !icons; k += 4)
            for (size_t c = 8; c < 16 && !team.rgba[k + 3]; ++c)
                if (p.rgba[k + 3] && std::equal(&p.rgba[k], &p.rgba[k] + 3, &colors.palette[4 * c])) std::fill_n(&team.rgba[k], 4, uint8_t(255));
        setArtPicture(art, "teamcolor", 0, team);
        Grp one;
        if (!artGrp(art, colors, one, error)) return false;
        g.frames[size_t(i)] = std::move(one.frames[0]);
    }
    return writeGrp(g, out, error);
}

bool pictureAsFile(const std::string& name, const Bytes& was, const ArtPicture& picture, Bytes& out) {
    if (!ends(lowerName(name), ".dds") || picture.empty()) return false;
    const auto put32 = [&](size_t at, uint32_t v) { for (size_t k = 0; k < 4; ++k) out[at + k] = uint8_t(v >> (8 * k)); };
    if (plainDds(was)) {
        out.assign(was.begin(), was.begin() + 128);
        put32(12, uint32_t(picture.height)), put32(16, uint32_t(picture.width)), put32(20, uint32_t(picture.width) * 4);
        out.insert(out.end(), picture.rgba.begin(), picture.rgba.end());
        return true;
    }
    DdsTexture t;
    out = encodeDds(picture, !t.parse(was) || t.format == DdsTexture::BC3, true, false);
    return !out.empty();
}

bool gameFileReads(const std::string& name, const Bytes& bytes, std::string& error) {
    const std::string n = lowerName(name);
    if (ends(n, ".tbl") && (bytes.size() < 2 || parseTbl(bytes).bad)) return error = "The .tbl file is damaged", false;
    std::string text;
    if (n != "scripts\\iscript.bin") return true;
    if (!iscript::decompile(bytes, false, text, error)) return false;
    iscript::Text t;
    t.set(text);
    return !t.ids().empty() || (error = "The file has no scripts", false);
}

std::string gameFileText(const std::string& name, const Bytes& b) {
    std::string out, err;
    const GameFileKind kind = gameFileKind(name);
    // The game's text: UTF-8, or one byte for each letter; its control characters as <1>.
    const auto plain = [](const std::string& s) {
        std::string t;
        for (size_t i = 0; i < s.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
            bool whole = more > 0 && i + size_t(more) < s.size() + 0;
            for (int k = 1; whole && k <= more; ++k) whole = (static_cast<unsigned char>(s[i + size_t(k)]) & 0xC0) == 0x80;
            if (c < 32 && c != '\t') t += "<" + std::to_string(int(c)) + ">";
            else if (c < 0x80) t += char(c);
            else if (whole) t.append(s, i, size_t(more) + 1), i += size_t(more);
            else t += char(0xC0 | c >> 6), t += char(0x80 | (c & 0x3F));
        }
        return t;
    };
    if (kind == GameFileKind::Text) {
        std::string line;
        size_t p = b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF ? 3 : 0;
        for (; p < b.size(); ++p) {
            if (b[p] == '\r' && p + 1 < b.size() && b[p + 1] == '\n') continue;
            if (b[p] == '\n') out += plain(line) + "\n", line.clear();
            else line += char(b[p]);
        }
        return out + plain(line);
    }
    if (kind == GameFileKind::Strings) {
        const TblStrings t = parseTbl(b);
        for (size_t i = 0; i < t.strings.size(); ++i) out += std::to_string(i + 1) + "\t" + plain(t.strings[i]) + "\n";
        return out;
    }
    if (OverlayFile lo; kind == GameFileKind::Overlay && lo.read(b, err)) {
        for (size_t f = 0; f < lo.frames.size(); ++f) {
            out += std::to_string(f);
            for (const auto& [x, y] : lo.frames[f]) out += "\t" + std::to_string(int(x)) + ", " + std::to_string(int(y));
            out += "\n";
        }
        return out;
    }
    for (size_t p = 0; p < b.size() && p < 4096; p += 16) {
        char t[16];
        std::snprintf(t, sizeof t, "%06X  ", unsigned(p));
        out += t;
        std::string letters;
        for (size_t k = 0; k < 16; ++k) {
            if (p + k < b.size()) {
                std::snprintf(t, sizeof t, "%02X ", b[p + k]);
                out += t, letters += b[p + k] >= 32 && b[p + k] < 127 ? char(b[p + k]) : '.';
            } else {
                out += "   ";
            }
        }
        out += " " + letters + "\n";
    }
    return out;
}

// --- .lo? ------------------------------------------------------------------------------------------------------------------------
// u32 frames, u32 points in each, a u32 place in the file for each frame, then the points: s8 x, s8 y.

bool OverlayFile::read(const Bytes& b, std::string& error) {
    *this = {};
    const uint32_t n = b.size() >= 8 ? readU32(b, 0) : 0, per = b.size() >= 8 ? readU32(b, 4) : 0;
    if (b.size() < 8 || n > 4096 || per > 255 || 8 + 4 * size_t(n) > b.size()) return error = "the overlay file is damaged", false;
    points = int(per);
    for (uint32_t f = 0; f < n; ++f) {
        const size_t at = readU32(b, 8 + 4 * size_t(f));
        if (at > b.size() || 2 * size_t(per) > b.size() - at) return *this = {}, error = "the overlay file is damaged", false;
        auto& list = frames.emplace_back();
        for (size_t k = 0; k < per; ++k) list.push_back({int8_t(b[at + 2 * k]), int8_t(b[at + 2 * k + 1])});
    }
    return true;
}

Bytes OverlayFile::write() const {
    Bytes b;
    const auto put = [&](size_t v) { for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k))); };
    put(frames.size()), put(size_t(points));
    for (size_t f = 0; f < frames.size(); ++f) put(8 + 4 * frames.size() + 2 * size_t(points) * f);
    for (const auto& list : frames)
        for (size_t k = 0; k < size_t(points); ++k) {
            const auto [x, y] = k < list.size() ? list[k] : std::pair<int8_t, int8_t>{};
            b.push_back(uint8_t(x)), b.push_back(uint8_t(y));
        }
    return b;
}

}  // namespace stardraft
