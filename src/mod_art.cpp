#include "stardraft/mod_art.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "byteio.h"
#include "stardraft/game_data.h"
#include "stardraft/hd_assets.h"
#include "stardraft/media.h"
#include "tbl.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {
std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

// A path in the mod with each part spelled as it is there (the loader takes any case of letters).
fs::path findPath(fs::path folder, std::initializer_list<std::string> parts) {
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

// All of the files, or none of them (an empty one: the file goes): what a file had comes back when a later one fails.
bool writeAll(const std::vector<std::pair<fs::path, Bytes>>& files, std::string& error) {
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

const char* folderOf(int scale) { return scale == 1 ? "SD" : "HD2"; }

// One image as a file of its own, and back.
AnimFile single(const AnimFile& all, const AnimFile::Image& im) {
    AnimFile one;
    one.scale = all.scale, one.type = 2, one.unknown = all.unknown, one.layerNames = all.layerNames, one.images = {im};
    return one;
}
bool sameImage(const AnimFile::Image& a, const AnimFile::Image& b) {
    if (a.ref != b.ref || a.boxWidth != b.boxWidth || a.boxHeight != b.boxHeight || a.frames.size() != b.frames.size() || a.layers.size() != b.layers.size()) return false;
    for (size_t l = 0; l < a.layers.size(); ++l)
        if (a.layers[l].width != b.layers[l].width || a.layers[l].height != b.layers[l].height || a.layers[l].file != b.layers[l].file) return false;
    return std::equal(a.frames.begin(), a.frames.end(), b.frames.begin(), [](const AnimFile::Frame& x, const AnimFile::Frame& y) {
        return x.x == y.x && x.y == y.y && x.xOff == y.xOff && x.yOff == y.yOff && x.width == y.width && x.height == y.height && x.unknown == y.unknown;
    });
}
}  // namespace

fs::path ModArt::file(int scale, int image) const {
    if (scale == 1) return findPath(folder_, {"SD", "mainSD.anim"});
    char n[32];
    std::snprintf(n, sizeof n, "main_%03d.anim", image);
    return scale == 2 ? findPath(folder_, {"HD2", "anim", n}) : findPath(folder_, {"anim", n});
}

int ModArt::shownFrom(int scale, int image) const {
    std::error_code ec;
    for (int hops = 0, i = image; hops < 4 && i >= 0; ++hops) {
        if (fs::exists(file(scale, i), ec)) return i;
        char n[48];
        std::snprintf(n, sizeof n, "%sanim\\main_%03d.anim", scale == 2 ? "HD2\\" : "", i);
        const int next = game_.hasFile(n) ? -1 : shownImage(game_, i);
        if (next == i) break;
        i = next;
    }
    return -1;
}

bool ModArt::read(int scale, int image, AnimFile& out, From& from, std::string& error) const {
    from = From::None, error.clear();
    if (image < 0) return false;
    std::error_code ec;
    const fs::path own = file(scale, image);
    Bytes b;
    AnimFile all, game;
    const bool there = fs::exists(own, ec);
    if (there && (!readDisk(own, b, error) || !all.read(b, error))) return error = utf8(own) + ": " + error, false;
    if (there && (all.images.empty() || (scale == 1 && all.type != 1))) return error = utf8(own) + " is an .anim file of an unknown kind", false;
    if (there && all.scale != scale) return error = utf8(own) + " has the graphics of another size", false;
    if (scale != 1) {
        if (there) return out = std::move(all), from = From::Mod, true;
        // (an image without art of its own shows another one's)
        for (int hops = 0, i = image; hops < 4; ++hops) {
            if (const fs::path others = file(scale, i); hops && fs::exists(others, ec)) {
                if (!readDisk(others, b, error) || !out.read(b, error) || out.images.empty() || out.scale != scale) return error = utf8(others) + " is damaged", false;
                return from = From::ModOther, true;
            }
            char n[48];
            std::snprintf(n, sizeof n, "%sanim\\main_%03d.anim", scale == 2 ? "HD2\\" : "", i);
            if (game_.readFileOffThread(n, b, error)) return out.read(b, error) && !out.images.empty() && (from = From::Game, true);
            const int next = shownImage(game_, i);
            if (next < 0 || next == i) break;
            i = next;
        }
        return error.clear(), false;
    }
    if (!game_.readFileOffThread("SD\\mainSD.anim", b, error) || !game.read(b, error)) return false;
    const auto at = [&](const AnimFile& f) { return image < int(f.images.size()) ? &f.images[size_t(image)] : nullptr; };
    const AnimFile::Image *mine = at(all), *its = at(game);
    if (mine && !(its && sameImage(*mine, *its))) from = From::Mod;
    else if (its) from = From::Game;
    const AnimFile& f = there ? all : game;
    const AnimFile::Image* im = f.shown(image);
    if (!im) return from = From::None, false;
    if (from == From::Game && !(its && game.shown(image) && sameImage(*im, *game.shown(image)))) from = From::ModOther;
    return out = single(f, *im), true;
}

bool ModArt::put(int scale, int image, const AnimFile& one, std::string& error) const {
    if (one.images.size() != 1 || one.scale != scale || image < 0) return error = "the art is of another size", false;
    if (scale != 1) return writeDisk(file(scale, image), one.write(), error);
    const fs::path own = file(1, image);
    std::error_code ec;
    Bytes b;
    AnimFile all;
    if (fs::exists(own, ec) ? !readDisk(own, b, error) : !game_.readFileOffThread("SD\\mainSD.anim", b, error)) return false;
    if (!all.read(b, error)) return error = utf8(own) + ": " + error, false;
    if (all.type != 1 || all.scale != 1) return error = utf8(own) + " is an .anim file of an unknown kind", false;
    AnimFile::Image im = one.images[0];
    im.layers.assign(all.layerNames.size(), {});
    for (size_t l = 0; l < one.layerNames.size() && l < one.images[0].layers.size(); ++l)
        if (const int to = all.layer(one.layerNames[l]); to >= 0) im.layers[size_t(to)] = one.images[0].layers[l];
    if (image >= int(all.images.size())) {
        AnimFile::Image none;
        none.ref = 0;
        all.images.resize(size_t(image) + 1, none);  // (the ones between show image 0)
    }
    all.images[size_t(image)] = std::move(im);
    return writeDisk(own, all.write(), error);
}

// .stardraft\old\main_NNN.hd.N.anim: `last` gets the highest N (0: none); the path is that one's.
fs::path ModArt::oldFile(int scale, int image, int& last) const {
    char start[48];
    std::snprintf(start, sizeof start, "main_%03d.%s.", image, scale == 4 ? "hd" : scale == 2 ? "hd2" : "sd");
    last = 0;
    std::error_code ec;
    const fs::path folder = folder_ / ".stardraft" / "old";
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = utf8(it->path().filename());
        if (n.rfind(start, 0) == 0) last = std::max(last, std::atoi(n.c_str() + std::char_traits<char>::length(start)));
    }
    return folder / (start + std::to_string(last) + ".anim");
}

bool ModArt::keepOld(int scale, int image, std::string& error) const {
    AnimFile one;
    From from = From::None;
    if (!read(scale, image, one, from, error)) return error.empty();  // (a damaged file stays where it is)
    if (from != From::Mod) return true;
    int last = 0;
    oldFile(scale, image, last);
    const std::string kind = scale == 4 ? "hd" : scale == 2 ? "hd2" : "sd";
    char n[64];
    std::snprintf(n, sizeof n, "main_%03d.%s.%d.anim", image, kind.c_str(), last + 1);
    return writeDisk(folder_ / ".stardraft" / "old" / n, one.write(), error);
}

bool ModArt::write(int scale, int image, const AnimFile& one, std::string& error) const { return keepOld(scale, image, error) && put(scale, image, one, error); }

bool ModArt::reset(int scale, int image, std::string& error) const {
    const fs::path own = file(scale, image);
    std::error_code ec;
    if (!fs::exists(own, ec)) return true;
    if (!keepOld(scale, image, error)) return false;
    if (scale == 1) {
        Bytes b, g;
        AnimFile all, game;
        if (!readDisk(own, b, error) || !game_.readFileOffThread("SD\\mainSD.anim", g, error) || !all.read(b, error) || !game.read(g, error)) return false;
        if (image < int(game.images.size()) && image < int(all.images.size())) all.images[size_t(image)] = game.images[size_t(image)];
        else if (image + 1 == int(all.images.size())) all.images.pop_back();
        else if (image < int(all.images.size())) all.images[size_t(image)] = {}, all.images[size_t(image)].ref = 0;
        while (all.images.size() > game.images.size() && all.images.back().ref == 0) all.images.pop_back();
        if (Bytes now = all.write(); now != g) return writeDisk(own, now, error);
    }
    fs::remove(own, ec);
    return !ec || (error = "cannot remove " + utf8(own) + " (" + ec.message() + ")", false);
}

bool ModArt::hasOld(int scale, int image) const {
    int last = 0;
    oldFile(scale, image, last);
    return last > 0;
}

bool ModArt::restore(int scale, int image, std::string& error) const {
    int last = 0;
    const fs::path old = oldFile(scale, image, last);
    Bytes b;
    AnimFile one;
    if (!last) return error = "there is no version before this one", false;
    AnimFile now;
    From from = From::None;
    if (!readDisk(old, b, error) || !one.read(b, error) || (!read(scale, image, now, from, error) && !error.empty())) return false;
    // (the art of now is safe before the file of the other one goes: a copy with the next number, then in its place)
    fs::path next = old;
    next += ".next";
    if (from == From::Mod && !writeDisk(next, now.write(), error)) return false;
    std::error_code ec;
    if (!put(scale, image, one, error)) return fs::remove(next, ec), false;
    if (from != From::Mod) return fs::remove(old, ec), true;
    fs::rename(next, old, ec);
    return !ec || (error = "cannot write " + utf8(old), false);
}

void ModArt::grpBox(int grp, int& width, int& height) const {
    width = height = 0;
    std::string error;
    Bytes b;
    if (grp <= 0) return;
    const auto get = [&](std::initializer_list<std::string> parts, const std::string& name) {
        std::error_code ec;
        const fs::path own = findPath(folder_, parts);
        return fs::exists(own, ec) ? readDisk(own, b, error) : game_.readFileOffThread(name, b, error);
    };
    if (!get({"arr", "images.tbl"}, "arr\\images.tbl")) return;
    const std::vector<std::string> names = parseTbl(b).strings;
    if (grp > int(names.size())) return;
    std::string n = names[size_t(grp) - 1];
    std::replace(n.begin(), n.end(), '/', '\\');
    const size_t cut = n.find('\\');
    if (cut == std::string::npos ? !get({"unit", n}, "unit\\" + n)
                                 : !get({"unit", n.substr(0, cut), n.substr(cut + 1)}, "unit\\" + n)) return;
    if (b.size() >= 6) width = readU16(b, 2), height = readU16(b, 4);
}

// --- The command icons -------------------------------------------------------------------------------------------------------

fs::path ModArt::iconFile(int scale) const {
    return scale == 4 ? findPath(folder_, {"unit", "cmdicons", "cmdicons.dds.grp"}) : findPath(folder_, {folderOf(scale), "unit", "cmdicons", "cmdicons.dds.grp"});
}

bool ModArt::hasIcons() const {
    std::error_code ec;
    return fs::exists(iconFile(4), ec) || fs::exists(iconFile(2), ec);
}

bool ModArt::readIcons(int scale, DdsGrp& out, From& from, std::string& error) const {
    std::error_code ec;
    const fs::path own = iconFile(scale);
    Bytes b;
    from = fs::exists(own, ec) ? From::Mod : From::Game;
    if (from == From::Mod) return (readDisk(own, b, error) && out.read(b, error)) || (error = utf8(own) + ": " + error, false);
    return game_.readFileOffThread(std::string(scale == 4 ? "" : scale == 2 ? "HD2\\" : "SD\\") + "unit\\cmdicons\\cmdicons.dds.grp", b, error) && out.read(b, error);
}

bool ModArt::keepOldIcon(int icon, std::string& error) const {
    if (!hasIcons()) return true;
    DdsGrp mod, game;
    From from;
    Bytes b;
    if (!readIcons(4, mod, from, error) || !game_.readFileOffThread("unit\\cmdicons\\cmdicons.dds.grp", b, error) || !game.read(b, error)) return false;
    if (icon < 0 || icon >= int(mod.frames.size()) || (icon < int(game.frames.size()) && mod.frames[size_t(icon)].dds == game.frames[size_t(icon)].dds)) return true;
    const ArtPicture p = mod.picture(icon);
    if (p.empty()) return true;
    const fs::path folder = folder_ / ".stardraft" / "old";
    std::error_code ec;
    fs::create_directories(folder, ec);
    fs::path to;
    for (int n = 1; n == 1 || fs::exists(to, ec); ++n) to = folder / ("icon_" + std::to_string(icon) + "." + std::to_string(n) + ".png");
    return writePngFile(to, p.width, p.height, p.rgba) || (error = "cannot write " + utf8(to), false);
}

bool ModArt::resetIcon(int icon, std::string& error) const {
    if (!hasIcons()) return true;
    if (!keepOldIcon(icon, error)) return false;
    std::vector<std::pair<fs::path, Bytes>> files;
    for (const int scale : {4, 2, 1}) {
        DdsGrp mod, game;
        From from;
        Bytes b;
        if (!readIcons(scale, mod, from, error)) return false;
        if (from != From::Mod) continue;
        if (!game_.readFileOffThread(std::string(scale == 4 ? "" : scale == 2 ? "HD2\\" : "SD\\") + "unit\\cmdicons\\cmdicons.dds.grp", b, error) || !game.read(b, error)) return false;
        if (icon < 0 || icon >= int(game.frames.size()) || icon >= int(mod.frames.size())) return error = "the game has no such icon", false;
        mod.frames[size_t(icon)] = game.frames[size_t(icon)];
        Bytes now = mod.write();
        if (now == b) now.clear();
        files.emplace_back(iconFile(scale), std::move(now));
    }
    return writeAll(files, error);
}

bool ModArt::setIcon(int icon, const ArtPicture& picture, std::string& error) const {
    if (picture.empty()) return error = "the picture is empty", false;
    if (!keepOldIcon(icon, error)) return false;
    std::vector<std::pair<fs::path, Bytes>> files;
    for (const int scale : {4, 2, 1}) {
        DdsGrp g;
        From from;
        if (!readIcons(scale, g, from, error)) return false;
        if (icon < 0 || icon > int(g.frames.size()) || g.frames.empty()) return error = "the command icon files have different numbers of icons", false;
        const DdsGrp::Frame& like = g.frames[size_t(icon < int(g.frames.size()) ? icon : 0)];
        const int w = like.width, h = like.height;
        g.set(icon, resizedPicture(picture, w, h));
        files.emplace_back(iconFile(scale), g.write());
    }
    return writeAll(files, error);
}

}  // namespace stardraft
