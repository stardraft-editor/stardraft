// The graphics files of StarCraft: Remastered (stardraft/anim_file.h): `anim_file_test <new folder> [<StarCraft folder>]`.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "stardraft/anim_file.h"
#include "stardraft/game_data.h"
#include "stardraft/hd_assets.h"
#include "stardraft/media.h"
#include "stardraft/mod_art.h"
#include "stardraft/sprites.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int gFailed = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s%s%s%s\n", ok ? "ok    " : "FAIL  ", what.c_str(), more.empty() ? "" : ": ", more.c_str());
    gFailed += !ok;
}

// The mean difference of the pixels that are there in both, and how many are there in one only.
static double apart(const ArtPicture& a, const ArtPicture& b, int& holes) {
    double sum = 0;
    size_t n = 0;
    holes = 0;
    if (a.width != b.width || a.height != b.height) return holes = -1, 999;
    for (size_t i = 0; i + 3 < a.rgba.size(); i += 4) {
        const bool x = a.rgba[i + 3] >= 128, y = b.rgba[i + 3] >= 128;
        holes += x != y;
        if (x && y)
            for (size_t c = 0; c < 3; ++c) sum += std::abs(int(a.rgba[i + c]) - int(b.rgba[i + c])), ++n;
    }
    return n ? sum / double(n) : 0;
}

static ArtPicture disc(int w, int h, int cx, int cy, int r, uint8_t red) {
    ArtPicture p = ArtPicture::blank(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) < r * r) {
                uint8_t* q = p.at(x, y);
                q[0] = red, q[1] = uint8_t(x * 255 / w), q[2] = uint8_t(y * 255 / h), q[3] = 255;
            }
    return p;
}

static void made(const fs::path& scratch) {
    std::string err;
    int holes = 0, files = 0;
    const ArtPicture d = disc(64, 48, 30, 20, 15, 200);
    DdsTexture t;
    ArtPicture back;
    for (const bool bc3 : {false, true}) {
        check(t.parse(encodeDds(d, bc3, true, false)) && t.width == 64 && t.height == 48, "a texture is read again");
        back = {t.width, t.height, {}};
        decodeDds(t, 0, 0, 64, 48, back.rgba);
        const double e = apart(d, back, holes);
        check(e < 4 && holes == 0, bc3 ? "BC3 keeps the picture" : "BC1 keeps the picture and its holes", std::to_string(e) + ", " + std::to_string(holes));
    }
    for (const uint32_t size : {0u, 0xFFFFFFF9u, 0x7FFFFFFFu, 0x80000000u, 20000u})
        for (const size_t at : {12, 16}) {
            Bytes bad = encodeDds(d, false, true, false);
            for (size_t k = 0; k < 4; ++k) bad[at + k] = uint8_t(size >> (8 * k));
            check(!t.parse(bad), "a texture with a damaged size is an error", std::to_string(size));
        }
    // New art from pictures.
    const fs::path folder = scratch / "pictures";
    AnimArt art;
    art.scale = 4;
    fs::create_directories(folder);
    check(!importArt(folder, art, files, err) && files == 0, "a folder with no pictures", err);
    for (int f = 0; f < 3; ++f) {
        const ArtPicture p = f == 2 ? disc(80, 80, 40, 40, 20, 10) : disc(80, 80, 30, 34, 12, 255);
        writePngFile(folder / ("012_hd_diffuse_00" + std::to_string(f) + ".png"), 80, 80, p.rgba);
        writePngFile(folder / ("teamcolor_00" + std::to_string(f) + ".png"), 80, 80, disc(80, 80, 30, 34, 5, 255).rgba);
    }
    check(importArt(folder, art, files, err) && files == 6 && art.frames == 3 && art.width == 80, "pictures make art", err);
    AnimFile hd = AnimFile::blank(4), again;
    check(writeAnimArt(hd, 0, art, err) && again.read(hd.write(), err) && again.images.size() == 1 && again.images[0].frames.size() == 3, "a new file", err);
    check(again.images[0].frames[0].x == again.images[0].frames[1].x && again.images[0].frames[0].y == again.images[0].frames[1].y && again.images[0].frames[0].y != again.images[0].frames[2].y, "the same frames have one place");
    AnimImage shown;
    check(readAnimImage(again.write(), "new", 0, shown, err) && shown.frames.size() == 3 && shown.boxWidth == 80 && !shown.teamColor.data.empty() && shown.frames[2].xOff == 21, "the renderer reads it", err);
    // The other sizes.
    for (const int scale : {2, 1}) {
        AnimFile f = AnimFile::blank(scale);
        const AnimArt small = scaledArt(art, scale);
        check(small.width == 80 * scale / 4 && writeAnimArt(f, scale == 1 ? 5 : 0, small, err) && again.read(f.write(), err), "a smaller file, " + std::to_string(scale), err);
        AnimArt r;
        check(readAnimArt(again, scale == 1 ? 5 : 0, 0, 0, r, err) && r.frames == 3 && r.width == small.width, "it is read again", err + " " + std::to_string(r.width));
        const double e = apart(small.whole("diffuse", 2), r.whole("diffuse", 2), holes);
        check(e < 8 && holes == 0, "its picture", std::to_string(e) + ", " + std::to_string(holes));
    }
    check(again.images.size() == 6 && again.images[3].ref == 0, "an SD file has the images between");
    // One picture changes one frame; a larger one makes the canvas larger around the same middle.
    const fs::path one = scratch / "one";
    fs::create_directories(one);
    writePngFile(one / "diffuse_001.png", 100, 80, disc(100, 80, 50, 40, 10, 99).rgba);
    const ArtPicture old = art.whole("diffuse", 2);
    check(importArt(one, art, files, err) && files == 1 && art.width == 100 && art.height == 80 && art.whole("diffuse", 1).at(50, 40)[0] == 99, "one picture", err);
    check(std::memcmp(art.whole("diffuse", 2).at(50, 40), old.at(40, 40), 4) == 0 && art.boxWidth == 100, "the others stay in the middle");
    // A .grp file.
    Grp g;
    g.width = 10, g.height = 10, g.frames.push_back({2, 3, 2, 1, {8, 20}});
    std::vector<uint8_t> palette(1024, 77);
    const AnimArt grp = grpArt(g, palette, 4);
    check(grp.width == 40 && grp.whole("diffuse", 0).at(8, 12)[3] == 255 && grp.whole("diffuse", 0).at(7, 12)[3] == 0 && grp.whole("teamcolor", 0).at(11, 15)[0] == 255 &&
              grp.whole("teamcolor", 0).at(12, 12)[0] == 0, "a .grp file as art");
    for (const Bytes& bad : {Bytes{}, Bytes(400, 0), Bytes{'A', 'N', 'I', 'M', 4, 2}}) check(!again.read(bad, err), "a file that is not one", err);
    Bytes cut = hd.write();
    cut.resize(cut.size() - 5);
    check(!again.read(cut, err), "a file with its end missing", err);
}

static void ofGame(const fs::path& scratch, const GameData& game) {
    std::string err;
    Bytes b;
    int outside = 0, zero = 0, green = 0, normals = 0;
    double worst = 0;
    std::string worstOf;
    for (const int image : {0, 5, 27, 149, 235, 400, 920}) {
        for (const char* folder : {"", "HD2\\"}) {
            char n[48];
            std::snprintf(n, sizeof n, "%sanim\\main_%03d.anim", folder, image);
            AnimFile f, g;
            if (!game.readFile(n, b, err)) continue;
            if (!f.read(b, err) || f.write() != b) {
                check(false, std::string(n) + ": written as it was", err);
                continue;
            }
            for (const auto& fr : f.images[0].frames) {
                zero += !fr.width || !fr.height;
                outside += fr.xOff < 0 || fr.yOff < 0 || fr.xOff + fr.width > f.images[0].boxWidth || fr.yOff + fr.height > f.images[0].boxHeight;
            }
            AnimArt a, r;
            if (!readAnimArt(f, 0, 0, 0, a, err)) {
                check(false, std::string(n) + ": its pictures", err);
                continue;
            }
            g = f;
            err.clear();
            const bool ok = (writeAnimArt(g, 0, a, err) && g.read(g.write(), err) && readAnimArt(g, 0, 0, 0, r, err) && r.frames == a.frames && r.width == a.width && r.layers.size() == a.layers.size());
            check(ok, std::string(n) + ": made again", err + std::to_string(f.write().size()) + " > " + std::to_string(g.write().size()));
            int missing = 0;
            for (const std::string& l : animArtLayers()) {
                if (!a.layers.contains(l)) continue;
                double sum = 0;
                const int step = std::max(1, a.frames / 6);
                int k = 0;
                for (int i = 0; i < a.frames; i += step, ++k) {
                    ArtPicture x = a.whole(l, i), y = r.whole(l, i);
                    const ArtPicture d = a.whole("diffuse", i);
                    for (size_t p = 3; p < d.rgba.size(); p += 4)
                        if (!d.rgba[p]) x.rgba[p] = y.rgba[p] = 0;  // (only what is seen)
                    int holes = 0;
                    sum += apart(x, y, holes), missing += l == "diffuse" ? holes : 0;
                }
                if (sum / k > worst) worst = sum / k, worstOf = std::string(n) + " " + l;
            }
            check(missing < 40, std::string(n) + ": what is there", std::to_string(missing));
            const int nl = f.layer("normal");
            if (nl >= 0 && !f.images[0].layers[size_t(nl)].file.empty()) {
                DdsTexture t;
                std::vector<uint8_t> px;
                t.parse(f.images[0].layers[size_t(nl)].file), decodeDds(t, 0, 0, t.width, t.height, px), ++normals;
                long g1 = 0;
                for (size_t i = 0; i < px.size(); i += 4) g1 += px[i + 1];
                green += g1 / long(px.size() / 4) > 0;
            }
        }
    }
    std::printf("      frames outside of the box %d, empty %d, normals %d with green %d\n", outside, zero, normals, green);
    check(worst < 6, "the layers stay the same", worstOf + " " + std::to_string(worst));
    AnimFile sd;
    check(game.readFile("SD\\mainSD.anim", b, err) && sd.read(b, err) && sd.images.size() == 999 && sd.write() == b, "SD\\mainSD.anim is written as it was", err);
    AnimArt a;
    check(readAnimArt(sd, 0, 64, 64, a, err) && a.width == 64 && !a.declared && a.layers.size() == 2, "an image of it", err);
    const AnimFile::Frame before = sd.images[0].frames[3];
    check(writeAnimArt(sd, 0, a, err) && sd.images[0].boxWidth == 0 && std::abs(sd.images[0].frames[3].xOff - before.xOff) < 2, "it goes back in", err + std::to_string(before.xOff) + " " + std::to_string(sd.images[0].frames[3].xOff));
    AnimFile sd2;
    check(sd2.read(sd.write(), err) && sd2.images[1].layers[0].file == sd.images[1].layers[0].file && sd2.images[998].frames.size() == sd.images[998].frames.size(), "the others stay", err);
    // As files.
    AnimFile hd;
    int n = 0;
    AnimArt h, same;
    err.clear();
    const bool ok = (game.readFile("anim\\main_239.anim", b, err) && hd.read(b, err) && readAnimArt(hd, 0, 0, 0, h, err) && exportArt(h, scratch / "marine", n, err) && n == h.frames * int(h.layers.size()));
    check(ok, "exported",
          err + std::to_string(n) + " files, " + std::to_string(h.width) + " x " + std::to_string(h.height));
    same = h;
    check(importArt(scratch / "marine", same, n, err) && same.width == h.width && same.whole("diffuse", 1).rgba == h.whole("diffuse", 1).rgba, "imported again", err);
    ArtPicture p;
    check(readAnimPicture(hd, 0, 0, 0, "teamcolor", 1, p) && p == h.whole("teamcolor", 1), "one picture alone");
    // The command icons.
    for (const char* name : {"unit\\cmdicons\\cmdicons.dds.grp", "HD2\\unit\\cmdicons\\cmdicons.dds.grp", "SD\\unit\\cmdicons\\cmdicons.dds.grp"}) {
        DdsGrp g;
        if (!game.readFile(name, b, err)) {
            std::printf("      no %s\n", name);
            continue;
        }
        check(g.read(b, err) && g.write() == b, std::string(name) + ": written as it was", err);
        if (g.frames.empty()) continue;
        const int count = int(g.frames.size());
        const ArtPicture q = g.picture(0);
        g.set(count, q);
        int holes = 0;
        check(int(g.frames.size()) == count + 1 && apart(g.picture(count), q, holes) < 5, std::string(name) + ": a new icon", std::to_string(count) + ", " + std::to_string(q.width) + " x " + std::to_string(q.height));
    }
}

static void ofMod(const fs::path& scratch, const GameData& game) {
    std::string err;
    const fs::path folder = scratch / "mod";
    fs::create_directories(folder / "SD");
    fs::create_directories(folder / "ANIM");
    const ModArt art(game, folder);
    ModArt::From from;
    for (const int scale : {4, 2, 1}) {
        const std::string n = "scale " + std::to_string(scale);
        AnimFile one, back;
        check(art.read(scale, 239, one, from, err) && from == ModArt::From::Game && one.scale == scale && one.images.size() == 1 && !fs::exists(art.file(scale, 239)), n + ": the game's art", err);
        AnimArt a;
        check(readAnimArt(one, 0, 64, 64, a, err), n + ": pictures", err);
        for (AnimArt::Frame& f : a.layers["diffuse"]) std::fill(f.picture.rgba.begin(), f.picture.rgba.end(), uint8_t(255));
        AnimFile first = one;
        check(writeAnimArt(first, 0, a, err) && art.write(scale, 239, first, err) && art.read(scale, 239, back, from, err) && from == ModArt::From::Mod && back.write() == first.write(), n + ": the mod's art", err);
        check(!art.hasOld(scale, 239), n + ": the game's art is not kept");
        AnimFile second = one;
        for (AnimArt::Frame& f : a.layers["diffuse"]) std::fill(f.picture.rgba.begin(), f.picture.rgba.end(), uint8_t(80));
        check(writeAnimArt(second, 0, a, err) && art.write(scale, 239, second, err) && art.hasOld(scale, 239) && art.restore(scale, 239, err) && art.read(scale, 239, back, from, err) && back.write() == first.write() && art.hasOld(scale, 239) && art.restore(scale, 239, err) && art.read(scale, 239, back, from, err) && back.write() == second.write() && art.restore(scale, 239, err),
              n + ": the version before", err);
        check(art.reset(scale, 239, err) && !fs::exists(art.file(scale, 239)) && art.hasOld(scale, 239) && art.read(scale, 239, back, from, err) && from == ModArt::From::Game, n + ": the game's again", err);
        // An image that shows another one, and a new image.
        check(art.read(scale, 150, back, from, err) && from == ModArt::From::Game && !back.images[0].frames.empty(), n + ": image 150 shows another one", err);
        const int other = shownImage(game, 150);
        AnimFile seen;
        check(other >= 0 && other != 150 && art.write(scale, other, first, err) && art.read(scale, 150, seen, from, err) && from == ModArt::From::ModOther && seen.images[0].layers[0].file == first.images[0].layers[0].file &&
                  (scale == 1 || (art.shownFrom(scale, 150) == other && art.shownFrom(scale, other) == other && art.shownFrom(scale, 239) < 0)) && art.reset(scale, other, err),
              n + ": image 150 shows the mod's art of image " + std::to_string(other), err);
        // Files that are not what the game makes.
        AnimFile odd;
        odd.scale = uint8_t(scale), odd.type = scale == 1 ? 2 : 1, odd.layerNames = one.layerNames;
        if (scale == 1) odd.images = one.images;
        const Bytes bytes = odd.write();
        const fs::path at = art.file(scale, 5);
        std::ofstream(at, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        check(!art.read(scale, 5, back, from, err) && !err.empty() && !art.write(scale, 5, one, err) && fs::file_size(at) == bytes.size(), n + ": a file of an unknown kind stays", err);
        fs::remove(at);
        // Pictures of the glow outside the diffuse one, and no diffuse picture.
        AnimArt glow;
        glow.scale = scale, glow.frames = 1, glow.width = glow.height = glow.boxWidth = glow.boxHeight = 64;
        glow.layers["emissive"].push_back({0, 0, disc(64, 64, 32, 32, 30, 200)});
        AnimFile out = one;
        check(!writeAnimArt(out, 0, glow, err), n + ": no diffuse picture", err);
        glow.layers["diffuse"].push_back({24, 24, disc(16, 16, 8, 8, 6, 200)});
        check(writeAnimArt(out, 0, glow, err) && out.images[0].frames[0].width >= 58, n + ": a glow outside the picture", err + std::to_string(out.images[0].frames[0].width));
        check(!art.read(scale, 1001, back, from, err) && err.empty() && from == ModArt::From::None, n + ": a new image has none", err);
        check(art.write(scale, 1001, one, err) && art.read(scale, 1001, back, from, err) && from == ModArt::From::Mod, n + ": it gets some", err);
        check(art.reset(scale, 1001, err) && !fs::exists(art.file(scale, 1001)), n + ": and none again", err);
    }
    int w = 0, h = 0;
    art.grpBox(245, w, h);
    check(w > 0 && h > 0, "the box of a .grp", std::to_string(w) + " x " + std::to_string(h));
    DdsGrp g;
    const ArtPicture p = disc(100, 100, 50, 50, 40, 200);
    check(!art.hasIcons() && art.readIcons(4, g, from, err) && from == ModArt::From::Game, "the game's icons", err);
    const int count = int(g.frames.size());
    check(art.setIcon(3, p, err) && art.setIcon(count, p, err) && art.hasIcons(), "a changed icon and a new one", err);
    for (const int scale : {4, 2, 1})
        check(art.readIcons(scale, g, from, err) && from == ModArt::From::Mod && int(g.frames.size()) == count + 1 && g.picture(count).width == 32 * scale && g.picture(3).rgba == g.picture(count).rgba,
              "icons of scale " + std::to_string(scale), err);
    check(!art.setIcon(count + 5, p, err), "an icon after a gap", err);
    fs::permissions(art.iconFile(2), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
    const bool wrote = art.setIcon(count + 1, p, err);
    fs::permissions(art.iconFile(2), fs::perms::owner_write, fs::perm_options::add);
    check(!wrote && art.readIcons(4, g, from, err) && int(g.frames.size()) == count + 1, "a file that cannot change: none of the three does", err);
    check(art.resetIcon(3, err) && art.readIcons(4, g, from, err) && g.picture(3).rgba != p.rgba && fs::exists(folder / ".stardraft" / "old" / "icon_3.1.png"), "the game's icon again", err);
    check(art.setIcon(4, p, err) && !art.resetIcon(count, err), "a new icon has no game's", err);
    const ModArt other(game, scratch / "mod2");
    check(other.setIcon(3, p, err) && other.hasIcons() && other.resetIcon(3, err) && !other.hasIcons(), "no files when all icons are the game's", err);
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: anim_file_test <new folder> [<StarCraft folder>]"), 2;
    const auto start = std::chrono::steady_clock::now();
    made(argv[1]);
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) ofGame(argv[1], game), ofMod(argv[1], game);
        else check(false, "the game opens", err);
    }
    std::printf("%s, %.1f s\n", gFailed ? "FAILED" : "all passed", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    return gFailed ? 1 : 0;
}
