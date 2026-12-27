// The wireframes of a mod (stardraft/mod_wires.h): `mod_wires_test <new folder> [<StarCraft folder>]`. The results are in the folder as
// PNG files too, to look at.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>

#include "stardraft/game_data.h"
#include "stardraft/hd_assets.h"
#include "stardraft/media.h"
#include "stardraft/mod_wires.h"
#include "stardraft/sprites.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int gFailed = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s%s%s%s\n", ok ? "ok    " : "FAIL  ", what.c_str(), more.empty() ? "" : ": ", more.c_str());
    gFailed += !ok;
}
static const uint8_t kIndex[] = {208, 211, 209, 210, 193, 192, 216, 217, 218, 219, 193, 192};  // the cells in the classic files: places, shades
static const WireKind kKinds[] = {WireKind::Single, WireKind::Group, WireKind::Transport};
static std::string sizeName(int scale) { return scale == 4 ? "HD" : scale == 2 ? "HD2" : "SD"; }

static Bytes diskBytes(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(in)), {});
}
static void toDisk(const fs::path& f, const Bytes& b) {
    fs::create_directories(f.parent_path());
    std::ofstream(f, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
static void png(const fs::path& f, const ArtPicture& p) {
    fs::create_directories(f.parent_path());
    if (!p.empty()) writePngFile(f, p.width, p.height, p.rgba);
}

// The pixels that differ by more than `by` in a channel (a pixel that is not there has no color).
static int apart(const ArtPicture& a, const ArtPicture& b, int by) {
    if (a.width != b.width || a.height != b.height) return -1;
    int n = 0;
    for (size_t i = 0; i < a.rgba.size(); i += 4) {
        bool other = std::abs(a.rgba[i + 3] - b.rgba[i + 3]) > by;
        if (a.rgba[i + 3] && b.rgba[i + 3])
            for (size_t c = 0; c < 3; ++c) other |= std::abs(a.rgba[i + c] - b.rgba[i + c]) > by;
        n += other;
    }
    return n;
}

static void frameOf(ArtPicture& p, int x0, int y0, int x1, int y1, int thick, uint8_t v) {
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (x < x0 + thick || y < y0 + thick || x >= x1 - thick || y >= y1 - thick) {
                uint8_t* q = p.at(x, y);
                q[0] = q[1] = q[2] = v, q[3] = 255;
            }
}

// A strip of made-up boxes: a part in each quarter of the cell, two outlines around them. `n` moves them.
static ArtPicture boxes(int cellW, int cellH, int cells, int scale, int n, bool shades) {
    ArtPicture p = ArtPicture::blank(cellW * cells, cellH);
    const int u = scale, w = cellW / u, h = cellH / u;
    const auto box = [&](int cell, int x0, int y0, int x1, int y1) { frameOf(p, cell * cellW + x0 * u, y0 * u, cell * cellW + x1 * u, y1 * u, u, 255); };
    const int s = n % 3;
    box(0, 4 + s, 4, w / 2 - 1, h / 2 - 1), box(1, w / 2 + 1, 4, w - 4, h / 2 - 1), box(2, 4 + s, h / 2 + 1, w / 2 - 1, h - 4), box(3, w / 2 + 1, h / 2 + 1, w - 4, h - 4);
    if (!shades) box(4, 1 + s, 1, w - 1, h - 1), box(5, 2 + s, 2, w - 2, h - 2);
    return p;
}

// A game with three frames in each set, the last one in four shades.
struct MadeUpGame final : FileSource {
    std::map<std::string, Bytes> files;
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const auto it = files.find(name);
        return it != files.end() ? (out = it->second, true) : (error = "no " + name, false);
    }
    bool hasFile(const std::string& name, uint64_t*) const override { return files.count(name) > 0; }
    std::vector<std::string> listFiles() const override { return {}; }
    MadeUpGame() {
        for (const WireKind kind : kKinds) {
            Bytes grp = {1, 0, 64, 0, 64, 0, 0, 0, 1, 1, 14, 0, 0, 0, 2, 0, 0x81};
            std::string error;
            for (const int scale : {4, 2, 1}) {
                DdsGrp g;
                g.header = {0, 0, 0, 0, 0, 0, uint8_t(scale), 16};
                for (int f = 0; f < 3; ++f) {
                    const int side = (kind == WireKind::Single || (kind == WireKind::Transport && f == 1) ? 64 : 32) * scale;
                    WireStrip s;
                    s.cellW = s.cellH = side, s.shades = f == 2;
                    s.picture = boxes(side, side, kind == WireKind::Single && scale != 1 ? 8 : 6, scale, f, f == 2);
                    const ArtPicture p = wireFilePicture(kind, scale, s);
                    DdsGrp::Frame fr;
                    fr.width = uint16_t(p.width), fr.height = uint16_t(p.height), fr.dds = encodeDds(p, scale != 1, true, false);
                    g.frames.push_back(fr);
                    if (scale == 1) {
                        std::vector<uint8_t> px(size_t(side) * size_t(side));
                        for (int c = 0; c < 6; ++c)
                            for (int y = 0; y < side; ++y)
                                for (int x = 0; x < side; ++x)
                                    if (p.at(c * side + x, y)[3]) px[size_t(y) * size_t(side) + size_t(x)] = kIndex[f == 2 ? c + 6 : c];
                        if (!setGrpFrame(grp, f, side, side, px, error)) check(false, "a made-up .grp file", error);
                    }
                }
                files[std::string(scale == 2 ? "HD2\\" : scale == 1 ? "SD\\" : "") + "unit\\wirefram\\" + ModWires::name(kind) + ".dds.grp"] = g.write();
            }
            files[std::string("unit\\wirefram\\") + ModWires::name(kind) + ".grp"] = grp;
        }
    }
};

// An ordinary picture: a gray ship with bright lines on nothing.
static ArtPicture ship(int w, int h) {
    ArtPicture p = ArtPicture::blank(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double u = (x + 0.5) / w * 2 - 1, v = (y + 0.5) / h * 2 - 1;
            const double body = u * u / 0.8 + v * v / 0.25, wing = std::abs(v) / 0.95 + std::abs(u) * 0.9;
            if (body >= 1 && wing >= 1) continue;
            const bool line = (body < 1 && body > 0.86) || (wing < 1 && wing > 0.9 && body >= 1) || (body < 0.16 && body > 0.1) || (std::abs(u) < 0.02 && body < 1);
            uint8_t* q = p.at(x, y);
            q[0] = uint8_t(line ? 250 : 70 + 40 * (1 - std::abs(v))), q[1] = q[0], q[2] = uint8_t(line ? 250 : 120), q[3] = 255;
        }
    return p;
}

static bool sameFrames(const DdsGrp& a, const DdsGrp& b, int but) {
    if (a.header.size() != b.header.size() || a.frames.size() > b.frames.size()) return false;
    for (size_t i = 0; i < a.frames.size(); ++i)
        if (int(i) != but && (a.frames[i].dds != b.frames[i].dds || a.frames[i].width != b.frames[i].width || a.frames[i].height != b.frames[i].height || a.frames[i].unknown != b.frames[i].unknown)) return false;
    return true;
}

static void edits(const fs::path& scratch, const GameData& game, const std::string& what, const std::vector<int>& frames) {
    std::string err;
    WireColors colors;
    const bool colored = colors.load(game, {}, err);
    for (const WireKind kind : kKinds) {
        const std::string set = what + ", " + ModWires::name(kind);
        const ModWires art(game, scratch / what / ModWires::name(kind));
        const fs::path pictures = scratch / "pictures" / what;
        std::vector<int> scales;
        int count = 0;
        std::set<int> changed;
        check(art.survey(kind, count, changed, err) && count > frames.back() && changed.empty() && !art.there(kind, 4), set + ": a mod with none of the files", std::to_string(count) + " frames " + err);
        for (const int f : frames) {
            const std::string one = set + " " + std::to_string(f);
            std::map<int, WireStrip> was;
            std::map<int, DdsGrp> before;
            ModArt::From from;
            bool ok = true;
            for (const int scale : {4, 2, 1}) ok &= art.frame(kind, scale, f, was[scale], from, err) && art.read(kind, scale, before[scale], from, err);
            check(ok && was[4].cellW == 4 * was[1].cellW && was[2].cellW == 2 * was[1].cellW && was[4].cellH == 4 * was[1].cellH && was[4].shades == was[1].shades && was[2].shades == was[1].shades, one + ": a strip in each size",
                  std::to_string(was[4].picture.width) + " x " + std::to_string(was[4].picture.height) + (was[4].shades ? ", shades " : ", places ") + err);
            if (!ok) continue;
            for (const int scale : {4, 2, 1}) png(pictures / (std::string(ModWires::name(kind)) + "_" + std::to_string(f) + "_" + sizeName(scale) + ".png"), was[scale].picture);
            const bool file = art.there(kind, 4);
            check(art.set(kind, f, was[4].picture, -1, scales, err) && scales.empty() && art.there(kind, 4) == file, one + ": its own strip changes nothing", err);

            // One cell of the HD strip.
            ArtPicture edit = was[4].picture;
            frameOf(edit, was[4].cellW + was[4].cellW / 4, was[4].cellH / 4, was[4].cellW * 7 / 4, was[4].cellH * 3 / 4, 8, 255);
            check(art.set(kind, f, edit, -1, scales, err) && scales == std::vector<int>{4, 2, 1}, one + ": a changed cell goes into the three sizes", err);
            for (const int scale : {4, 2, 1}) {
                WireStrip now;
                DdsGrp after;
                if (!art.frame(kind, scale, f, now, from, err) || !art.read(kind, scale, after, from, err)) {
                    check(false, one + " " + sizeName(scale), err);
                    continue;
                }
                bool others = now.cells() == was[scale].cells();
                for (int c = 0; others && c < now.cells(); ++c)
                    if (c != 1 && c != 6 && (kind == WireKind::Single || scale == 1)) others = apart(now.cell(c), was[scale].cell(c), 0) <= (scale == 1 ? 0 : now.cellW * now.cellH / 100);
                int there = 0;
                for (size_t i = 3; i < now.picture.rgba.size(); i += 4) there += now.picture.rgba[i] >= 128;
                check(others && there > 0 && apart(now.cell(1), was[scale].cell(1), 60) > 0 && sameFrames(before[scale], after, f), one + " " + sizeName(scale) + ": the cell changed, the others and the other frames did not", err);
                if (scale == 4) {
                    WireStrip again;
                    std::vector<int> none;
                    // (a small picture has one color a pixel: where another cell has one too, the first cell stays)
                    WireStrip want{edit, was[4].cellW, was[4].cellH};
                    for (int c = 0; kind != WireKind::Single && c < 6; c += c ? 1 : 2)
                        for (int y = 0; y < now.cellH; ++y)
                            for (int x = 0; x < now.cellW; ++x)
                                if (was[4].picture.at(c * now.cellW + x, y)[3])
                                    for (WireStrip* s : {&want, &now}) std::fill_n(s->picture.at(now.cellW + x, y), 4, uint8_t(0));
                    const int differ = apart(now.cell(1), want.cell(1), 24);
                    art.frame(kind, scale, f, now, from, err);
                    check(differ <= now.cellW * now.cellH / 200, one + ": HD looks as the strip does", std::to_string(differ) + " pixels differ");
                    check(art.set(kind, f, now.picture, -1, none, err) && none.empty(), one + ": the exported strip changes nothing", err);
                }
            }
            // A strip of SD: this size only.
            WireStrip sd = was[1], hd;
            for (size_t i = 0; i < size_t(sd.cellW) * 4; ++i) sd.picture.rgba[i] = 255;  // (part 1's first line)
            for (int c = 1; c < 6; ++c) std::fill_n(sd.picture.at(c * sd.cellW, 0), size_t(sd.cellW) * 4, uint8_t(0));
            const Bytes hdBytes = diskBytes(art.file(kind, 4));
            check(art.set(kind, f, sd.picture, -1, scales, err) && scales == std::vector<int>{1} && hdBytes == diskBytes(art.file(kind, 4)) && art.frame(kind, 1, f, hd, from, err) && apart(hd.picture, sd.picture, 0) == 0,
                  one + ": an SD strip changes SD only", err);
            // An ordinary picture.
            const ArtPicture p = ship(300, 200);
            std::map<int, bool> outlined;
            for (const int scale : {4, 2, 1}) outlined[scale] = art.frame(kind, scale, f, hd, from, err) && hd.outlined();
            check(art.set(kind, f, p, -1, scales, err) && scales.size() == 3, one + ": an ordinary picture", err);
            for (const int scale : {4, 2, 1}) {
                WireStrip now;
                if (!art.frame(kind, scale, f, now, from, err)) {
                    check(false, one + " " + sizeName(scale), err);
                    continue;
                }
                const bool parts = now.drawn(0) + now.drawn(1) + now.drawn(2) + now.drawn(3) >= (now.shades ? 2 : 4), outlines = now.drawn(4) && now.drawn(5);
                check(parts && now.shades == was[scale].shades && now.cellW == was[scale].cellW && outlines == outlined[scale], one + " " + sizeName(scale) + ": the parts and the outlines");
                const std::string n = std::string(ModWires::name(kind)) + "_" + std::to_string(f) + "_picture_" + sizeName(scale);
                png(pictures / (n + ".png"), now.picture);
                if (colored) png(pictures / (n + "_shown.png"), wireShown(now, colors.full, true, colors));
            }
            check(art.survey(kind, count, changed, err) && changed.count(f), one + ": it is a changed one", err);
            check(!fs::is_empty(scratch / what / ModWires::name(kind) / ".stardraft" / "old"), one + ": the pictures before are kept");
        }
        // The classic file, when the mod has one.
        const int f = frames[0];
        Bytes classic;
        const std::string classicName = std::string("unit\\wirefram\\") + ModWires::name(kind) + ".grp";
        check(!art.there(kind, 0) && game.readFile(classicName, classic, err), set + ": no classic file that the mod did not have", err);
        toDisk(art.file(kind, 0), classic);
        check(art.set(kind, f, ship(120, 200), -1, scales, err), set + ": with a classic file", err);
        Grp a, b;
        WireStrip sd;
        ModArt::From from;
        bool same = a.parse(classic) && b.parse(diskBytes(art.file(kind, 0))) && a.frames.size() == b.frames.size() && art.frame(kind, 1, f, sd, from, err);
        for (size_t i = 0; same && i < a.frames.size(); ++i) same = (int(i) == f) != (a.frames[i].pixels == b.frames[i].pixels);
        int wrong = 0;
        if (same) {
            const Grp::Frame& g = b.frames[size_t(f)];
            for (int y = 0; y < sd.cellH; ++y)
                for (int x = 0; x < sd.cellW; ++x) {
                    int want = 0;
                    for (int c = 0; c < 6; ++c)
                        if (sd.picture.at(c * sd.cellW + x, y)[3]) want = kIndex[sd.shades ? c + 6 : c];
                    const bool in = x >= g.x && y >= g.y && x < g.x + g.width && y < g.y + g.height;
                    wrong += want != (in ? g.pixels[size_t(y - g.y) * g.width + size_t(x - g.x)] : 0);
                }
        }
        check(same && !wrong, set + ": the classic frame has SD's pixels, the others stay", std::to_string(wrong) + " wrong");
        const size_t size = fs::file_size(art.file(kind, 0));
        art.set(kind, f, ship(200, 120), -1, scales, err), art.set(kind, f, ship(120, 200), -1, scales, err);
        check(fs::file_size(art.file(kind, 0)) == size, set + ": the classic file does not grow with each change", std::to_string(size));

        // A new frame.
        art.survey(kind, count, changed, err);
        check(!art.set(kind, count + 1, ship(90, 90), f, scales, err) && !err.empty(), set + ": a frame after a gap", err);
        check(art.set(kind, count, ship(90, 90), f, scales, err) && scales.size() == 3, set + ": a new frame", err);
        int more = 0;
        check(art.survey(kind, more, changed, err) && more == count + 1 && changed.count(count) && !art.reset(kind, count, err), set + ": it is there, and has no game's", err);
        check(art.copy(kind, f, count + 1, scales, err) && scales.size() == 3 && art.survey(kind, more, changed, err) && more == count + 2, set + ": a copy", err);
        {
            WireStrip a1, b1;
            Grp g;
            bool alike = true;
            for (const int scale : {4, 2, 1}) alike = alike && art.frame(kind, scale, f, a1, from, err) && art.frame(kind, scale, count + 1, b1, from, err) && (kind != WireKind::Single || apart(a1.picture, b1.picture, 0) == 0);
            check(alike && g.parse(diskBytes(art.file(kind, 0))) && int(g.frames.size()) == count + 2 && g.frames[size_t(f)].pixels == g.frames[size_t(count) + 1].pixels, set + ": the copy is the same", err);
        }
        // All of the files or none.
        const Bytes was4 = diskBytes(art.file(kind, 4)), was1 = diskBytes(art.file(kind, 1));
        for (const int scale : {4, 0}) {
            fs::permissions(art.file(kind, scale), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
            const bool wrote = art.set(kind, f, ship(150, 90), -1, scales, err);
            fs::permissions(art.file(kind, scale), fs::perms::owner_write, fs::perm_options::add);
            check(!wrote && scales.empty() && was4 == diskBytes(art.file(kind, 4)) && was1 == diskBytes(art.file(kind, 1)), set + ": a file that cannot change: none does", err);
        }
        // Pictures that are none, and a damaged file.
        check(!art.set(kind, f, ArtPicture::blank(50, 50), -1, scales, err), set + ": an empty picture", err);
        ArtPicture full = ArtPicture::blank(50, 50);
        std::fill(full.rgba.begin(), full.rgba.end(), uint8_t(255));
        check(!art.set(kind, f, full, -1, scales, err), set + ": a picture with no transparent pixels", err);
        Bytes cut = was1;
        cut.resize(cut.size() / 2);
        toDisk(art.file(kind, 1), cut);
        check(!art.set(kind, f, ship(80, 80), -1, scales, err) && !err.empty() && diskBytes(art.file(kind, 1)) == cut && diskBytes(art.file(kind, 4)) == was4, set + ": a damaged file stays as it is", err);
        toDisk(art.file(kind, 1), was1);
        const Bytes classicNow = diskBytes(art.file(kind, 0));
        toDisk(art.file(kind, 0), Bytes(20, 255));
        check(!art.set(kind, f, ship(80, 80), -1, scales, err) && diskBytes(art.file(kind, 0)) == Bytes(20, 255) && diskBytes(art.file(kind, 4)) == was4, set + ": so does a damaged classic one", err);
        toDisk(art.file(kind, 0), classicNow);
        // The game's again.
        const ModWires fresh(game, scratch / what / (std::string(ModWires::name(kind)) + "-reset"));
        toDisk(fresh.file(kind, 0), classic);
        bool ok = true;
        for (const int each : frames) ok = ok && fresh.set(kind, each, ship(99, 77), -1, scales, err);
        for (const int each : frames) ok = ok && fresh.reset(kind, each, err);
        check(ok && !fresh.there(kind, 4) && !fresh.there(kind, 2) && !fresh.there(kind, 1) && !fresh.there(kind, 0), set + ": no files when all are the game's", err);
    }
}

// Every frame of the game: its strip gives the same picture, and SD tells the same pixels as the classic file.
// `by`: how much a made-up file's colors can differ from the exact ones.
static void ofGame(const GameData& game, const fs::path& scratch, int by) {
    std::string err;
    for (const WireKind kind : kKinds) {
        const std::string set = ModWires::name(kind);
        const ModWires art(game, scratch / "none");
        ModArt::From from;
        DdsGrp sd;
        Bytes b;
        Grp classic;
        check(art.read(kind, 1, sd, from, err) && game.readFile("unit\\wirefram\\" + set + ".grp", b, err) && classic.parse(b) && classic.frames.size() == sd.frames.size(), set + ": as many frames in SD as in the classic file", err);
        std::vector<WireStrip> strips;
        int odd = 0;
        for (size_t f = 0; f < sd.frames.size(); ++f) {
            strips.emplace_back();
            if (!art.frame(kind, 1, int(f), strips.back(), from, err)) check(false, set + " " + std::to_string(f), err);
            const Grp::Frame& g = classic.frames[f];
            const WireStrip& s = strips.back();
            int wrong = 0;
            for (int y = 0; y < s.cellH; ++y)
                for (int x = 0; x < s.cellW; ++x) {
                    int want = 0;
                    for (int c = 0; c < 6; ++c)
                        if (s.picture.at(c * s.cellW + x, y)[3]) want = kIndex[s.shades ? c + 6 : c];
                    const bool in = x >= g.x && y >= g.y && x < g.x + g.width && y < g.y + g.height;
                    wrong += want != (in ? g.pixels[size_t(y - g.y) * g.width + size_t(x - g.x)] : 0);
                }
            if (wrong) ++odd, std::printf("      %s %d: %d pixels are others in the classic file\n", set.c_str(), int(f), wrong);
        }
        check(odd <= 3,  // (one pixel of 107, and the placeholders 226 and 227)
              set + ": SD's cells are the classic file's colors", std::to_string(odd) + " frames differ");
        for (const int scale : {4, 2, 1}) {
            DdsGrp g;
            if (!art.read(kind, scale, g, from, err)) {
                check(false, set + " " + sizeName(scale), err);
                continue;
            }
            int bad = 0, shades = 0;
            for (size_t f = 0; f < g.frames.size(); ++f) {
                const ArtPicture p = g.picture(int(f));
                const WireStrip s = wireStrip(kind, scale, p, &strips[f]);
                shades += s.shades != strips[f].shades;
                // (HD2's small pictures have mixed colors at their edges: there the shape is the same)
                ArtPicture back = wireFilePicture(kind, scale, s), want = p;
                if (scale == 2 && kind != WireKind::Single)
                    for (ArtPicture* q : {&back, &want})
                        for (size_t i = 0; i < q->rgba.size(); i += 4) q->rgba[i] = q->rgba[i + 1] = q->rgba[i + 2] = 0;
                if (const int n = apart(back, want, by); n) ++bad, std::printf("      %s %s %d: %d (%d x %d, was %d x %d)\n", set.c_str(), sizeName(scale).c_str(), int(f), n, back.width, back.height, want.width, want.height);
            }
            check(!bad && !shades, set + " " + sizeName(scale) + ": each frame is the same after its strip", std::to_string(g.frames.size()) + " frames, " + std::to_string(bad) + " differ, " + std::to_string(shades) + " of another kind");
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: mod_wires_test <new folder> [<StarCraft folder>]"), 2;
    const auto start = std::chrono::steady_clock::now();
    {
        GameData game;
        game.open(std::make_unique<MadeUpGame>());
        edits(argv[1], game, "made", {0, 1, 2});
        ofGame(game, argv[1], 6);
    }
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) ofGame(game, argv[1], 1), edits(argv[1], game, "game", {0, 7, 37, 65});
        else check(false, "the game opens", err);
    }
    std::printf("%s, %.1f s\n", gFailed ? "FAILED" : "all passed", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    return gFailed ? 1 : 0;
}
