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
#include "stardraft/mod_files.h"
#include "stardraft/sprite_sheet.h"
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

// Sprite sheets and .grp files (stardraft/sprite_sheet.h).
static void sheets() {
    std::string err;
    std::vector<ArtPicture> cells;
    for (int i = 0; i < 7; ++i) cells.push_back(disc(40, 30, 20, 15, 6 + i, uint8_t(30 * i + 20)));
    ArtPicture sheet;
    SheetGrid grid;
    check(makeSheet(cells, 3, sheet, grid, err) && sheet.width == 120 && sheet.height == 90 && grid.rows == 3, "a sheet of 7 pictures", err);
    check(sheetCells(sheet, grid) == cells, "its cells are the pictures, without the empty ones at the end");
    check(guessGrid(sheet, "a.png", 0, 0, 0) == grid, "the grid from the empty lines between the pictures");
    check(guessGrid(sheet, "a.png", 7, 40, 30) == grid, "the grid from the size of the image's pictures");
    check(guessGrid(sheet, "tank 1x3 hd 6x2.png", 7, 40, 30).columns == 6 && guessGrid(sheet, "7x11 6x2.png", 0, 0, 0).rows == 2, "the grid in the name");
    const SheetGrid named = guessGrid(ArtPicture::blank(1088, 832), "marine 64x64.png", 5, 0, 0);
    check(named.columns == 17 && named.rows == 13 && named.cellW == 64 && guessGrid(ArtPicture::blank(1088, 832), "marine 17x13.png", 5, 0, 0) == named, "the size of a cell in the name", std::to_string(named.columns) + " x " + std::to_string(named.rows));
    ArtPicture solid = sheet;
    for (size_t i = 0; i < solid.rgba.size(); i += 4)
        if (!solid.rgba[i + 3]) solid.rgba[i] = 255, solid.rgba[i + 1] = 0, solid.rgba[i + 2] = 255, solid.rgba[i + 3] = 255;
    check(clearBackground(solid) && solid == sheet && !clearBackground(solid), "a background of one color goes");
    // An edge, gaps, and the frames down the columns.
    ArtPicture gaps = ArtPicture::blank(5 + 3 * 40 + 2 * 2, 4 + 3 * 30 + 2 * 3);
    SheetGrid g;
    g.columns = 3, g.rows = 3, g.left = 5, g.top = 4, g.gapX = 2, g.gapY = 3, g.down = true;
    check(g.fit(gaps.width, gaps.height) && g.cellW == 40 && g.cellH == 30, "the size of the cells between gaps");
    for (int i = 0; i < 7; ++i)
        for (int y = 0; y < 30; ++y) std::memcpy(gaps.at(g.x(g.column(i)), g.y(g.row(i)) + y), cells[size_t(i)].at(0, y), 160);
    check(sheetCells(gaps, g) == cells && g.column(3) == 1 && g.row(3) == 0, "the cells between gaps, down the columns");
    // A sheet with an edge around all of it: the cells keep their size.
    ArtPicture edge = ArtPicture::blank(2 * 12 + 5 * 40, 2 * 9 + 2 * 30);
    for (int i = 0; i < 10; ++i)
        for (int y = 5; y < 25; ++y) std::memset(edge.at(12 + i % 5 * 40 + 8, 9 + i / 5 * 30 + y), 255, 24 * 4);
    const SheetGrid around = guessGrid(edge, "a.png", 0, 0, 0);
    check(around.columns == 5 && around.rows == 2 && around.left == 12 && around.top == 9 && around.cellW == 40 && around.cellH == 30 && around.inside(edge.width, edge.height), "the grid of a sheet with an edge",
          std::to_string(around.columns) + "x" + std::to_string(around.rows) + " at " + std::to_string(around.left) + "," + std::to_string(around.top) + " cells " + std::to_string(around.cellW) + "x" + std::to_string(around.cellH));
    SheetGrid filled = around;
    filled.columns = filled.rows = 1;
    check(filled.fill(edge.width, edge.height) && filled == around, "as many cells as there is room for");
    SheetGrid none = g;
    none.columns = 200;
    check(!none.fit(gaps.width, gaps.height) && sheetCells(gaps, none).empty(), "a grid with no room");
    check(sheetLayer("ghost HD teamcolor 17x13.png") == "teamcolor" && sheetLayer("diffuse_ao.png") == "ao" && sheetLayer("chaos brightness.png").empty(), "the layer in a name");
    // .grp: each kind of line, and the same frames once.
    Grp grp;
    grp.width = grp.height = 255;
    Grp::Frame f{3, 4, 200, 5, std::vector<uint8_t>(1000)};
    for (size_t i = 0; i < 200; ++i) f.pixels[i] = 9, f.pixels[200 + i] = uint8_t(1 + i % 7), f.pixels[600 + i] = uint8_t(i % 5 ? 0 : 3), f.pixels[800 + i] = uint8_t(i < 150 ? 0 : i / 2);
    grp.frames = {f, f, {0, 0, 1, 1, {0}}};
    Bytes file, one;
    Grp back;
    check(writeGrp(grp, file, err) && back.parse(file) && back.frames.size() == 3 && back.frames[0].pixels == f.pixels && back.frames[1].pixels == f.pixels && back.frames[1].x == 3 && back.width == 255, "a .grp file is read again", err);
    grp.frames.resize(1);
    check(writeGrp(grp, one, err) && file.size() < one.size() + 40, "the same frames are there once");
    GrpColors colors;
    colors.palette.assign(1024, 0);
    colors.palette[4 * 20] = 200, colors.palette[4 * 30 + 1] = 200, colors.palette[4 * 9] = 210, colors.usable = {20, 30};
    AnimArt art;
    art.scale = 1;
    ArtPicture p = ArtPicture::blank(10, 8), t = p;
    const uint8_t red[4] = {205, 0, 0, 255}, white[4] = {255, 255, 255, 255};
    std::memcpy(p.at(4, 3), red, 4), std::memcpy(p.at(5, 3), red, 4), std::memcpy(t.at(5, 3), white, 4);
    setArtPicture(art, "diffuse", 0, p), setArtPicture(art, "teamcolor", 0, t);
    check(artGrp(art, colors, back, err) && back.width == 10 && back.frames[0].x == 4 && back.frames[0].pixels == std::vector<uint8_t>({20, 9}), "art as a .grp file, with the player color", err);
    AnimArt large = art;
    large.grow(300, 300);
    check(!artGrp(large, colors, back, err), "pictures that are too large for one", err);
    // .tbl
    Bytes tbl{2, 0, 6, 0, 8, 0, 'a', 0, 'b', 0};
    check(addTblString(tbl, "new.grp") == 3 && tbl == Bytes({3, 0, 8, 0, 10, 0, 12, 0, 'a', 0, 'b', 0, 'n', 'e', 'w', '.', 'g', 'r', 'p', 0}), "a text at the end of a .tbl file");
    Bytes cut{9, 0, 1};
    check(!addTblString(cut, "x") && cut.size() == 3, "a damaged .tbl file stays");
}

static void sheetsOfGame(const GameData& game) {
    std::string err;
    Bytes b, out;
    GrpColors colors;
    check(unitGrpColors(game, colors, err) && colors.usable.size() > 150, "the colors for a .grp file", err + std::to_string(colors.usable.size()));
    for (const char* name : {"unit\\terran\\marine.grp", "unit\\protoss\\carrier.grp", "unit\\cmdicons\\cmdicons.dds.grp", "cursor\\arrow.dds.grp"}) {
        ArtPicture sheet;
        SheetGrid grid;
        if (!game.readFile(name, b, err)) {
            check(false, name, err);
            continue;
        }
        const bool dds = std::string(name).ends_with(".dds.grp");
        check(gameFileSheet(game, name, b, 0, sheet, grid, err), std::string(name) + ": a sheet", err + std::to_string(sheet.width) + " x " + std::to_string(sheet.height));
        Grp was, now;
        const bool same = sheetAsFile(game, name, b, sheet, out, err);
        if (dds) check(same && out == b, std::string(name) + ": the same sheet changes nothing", err);
        else {
            check(same && was.parse(b) && now.parse(out) && was.frames.size() == now.frames.size(), std::string(name) + ": the sheet as a file", err + std::to_string(b.size()) + " > " + std::to_string(out.size()));
            bool all = true;
            for (size_t i = 0; i < now.frames.size() && i < was.frames.size(); ++i) all &= now.frames[i].pixels == was.frames[i].pixels && now.frames[i].x == was.frames[i].x;
            check(all && out.size() < b.size() * 11 / 10, "its frames are the same, and it is as small");
        }
        // One cell changes: one frame does.
        const int i = std::min(3, grid.cells() - 1), x = grid.x(grid.column(i)) + grid.cellW / 2, y = grid.y(grid.row(i)) + grid.cellH / 2;
        for (int k = 0; k < 16; ++k) {
            uint8_t* q = sheet.at(x + k % 4, y + k / 4);
            q[0] = q[1] = q[2] = q[3] = 255;
        }
        check(sheetAsFile(game, name, b, sheet, out, err) && out != b, "a changed cell", err);
        if (dds) {
            DdsGrp c, d;
            int n = 0;
            if (c.read(b, err) && d.read(out, err))
                for (size_t k = 0; k < c.frames.size(); ++k) n += c.frames[k].dds != d.frames[k].dds;
            check(n == 1, "changes one frame", std::to_string(n));
        } else if (now.parse(out)) {
            int n = 0;
            for (size_t k = 0; k < now.frames.size(); ++k) n += now.frames[k].pixels != was.frames[k].pixels;
            check(n == 1, "changes one frame", std::to_string(n));
        }
        sheet.width = 1, sheet.height = 1, sheet.rgba.resize(4);
        check(!sheetAsFile(game, name, b, sheet, out, err), "a sheet of another size", err);
    }
    // The marine's HD art: a sheet and back, and as a .grp file as large as the game's.
    AnimFile hd;
    AnimArt art;
    ArtPicture sheet;
    SheetGrid grid;
    Grp grp, its;
    check(game.readFile("anim\\main_239.anim", b, err) && hd.read(b, err) && readAnimArt(hd, 0, 0, 0, art, err) && artSheet(art, "diffuse", true, sheet, grid, err) && grid.columns == 17, "a sheet of HD art",
          err + std::to_string(sheet.width) + " x " + std::to_string(sheet.height));
    const std::vector<ArtPicture> cells = sheetCells(sheet, grid);
    check(!cells.empty() && int(cells.size()) <= art.frames && cells[20] == art.whole("diffuse", 20) && guessGrid(sheet, "x.png", art.frames, art.width, art.height) == grid, "its cells and its grid");
    check(artGrp(art, colors, grp, err) && int(grp.frames.size()) == art.frames && writeGrp(grp, out, err) && its.parse(out), "HD art as a .grp file", err + std::to_string(grp.width) + " x " + std::to_string(grp.height));
    size_t player = 0;
    for (const uint8_t c : grp.frames[0].pixels) player += c >= 8 && c < 16;
    check(player > 10, "with player colors", std::to_string(player));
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

// HD and HD2 have one list of frames, and the textures of HD2 are half of those of HD (as in all files of the game).
static void together(const ModArt& art, int image, const std::string& what) {
    std::string err;
    AnimFile hd, half;
    ModArt::From from;
    bool same = art.read(4, image, hd, from, err) && art.read(2, image, half, from, err) && hd.images[0].frames.size() == half.images[0].frames.size() && hd.images[0].boxWidth == half.images[0].boxWidth;
    for (size_t i = 0; same && i < hd.images[0].frames.size(); ++i) {
        const AnimFile::Frame &a = hd.images[0].frames[i], &b = half.images[0].frames[i];
        same = a.x == b.x && a.y == b.y && a.xOff == b.xOff && a.yOff == b.yOff && a.width == b.width && a.height == b.height;
    }
    for (size_t l = 0; same && l < hd.images[0].layers.size(); ++l) {
        const AnimFile::Layer &a = hd.images[0].layers[l], &b = half.images[0].layers[l];
        same = a.file.empty() || b.file.empty() || (a.width == b.width * 2 && a.height == b.height * 2 && a.width % 8 == 0 && a.height % 8 == 0);
    }
    check(same, what + ": HD and HD2 have the same places", err);
}

// Missing frames, and the shadow of an image made as the game's shadow is made from the game's image.
static void unitParts(const GameData& game) {
    AnimArt a;
    for (int i = 0; i < 34; ++i) setArtPicture(a, "diffuse", i, disc(40, 40, 20, 20, 5, uint8_t(i + 1)));
    repeatFrames(a, 80, true);
    const auto same = [&](int f, int g) { return a.whole("diffuse", f) == a.whole("diffuse", g); };
    check(a.frames == 80 && same(34, 0) && same(50, 16) && same(51, 17) && same(79, 11) && !same(34, 17), "frames again, in sets of directions");
    AnimArt one;
    setArtPicture(one, "diffuse", 0, disc(40, 40, 20, 20, 5, 9));
    repeatFrames(one, 30, true);
    check(one.frames == 30 && one.whole("diffuse", 29) == one.whole("diffuse", 0), "one picture in all frames");
    AnimArt large;
    large.scale = 4;
    setArtPicture(large, "diffuse", 0, disc(1024, 1024, 512, 512, 500, 9));
    check(shadowArt(large, {}).height <= 1024, "the shadow of a picture of the largest size fits in a .grp file too");
    std::string err;
    const ModArt mod(game, {});
    int w = 0, h = 0, frames = 0;
    mod.grpBox(245, w, h, &frames);
    check(w == 64 && h == 64 && frames == 229, "the Marine's .grp: its size and number of frames", std::to_string(w) + " " + std::to_string(h) + " " + std::to_string(frames));
    for (const auto& [unit, shadow, low, high] : {std::tuple{239, 240, 0.25, 0.5}, std::tuple{218, 219, 0.9, 1.1}}) {
        AnimFile f;
        AnimArt u, s;
        ModArt::From from;
        check(mod.read(4, unit, f, from, err) && readAnimArt(f, 0, 0, 0, u, err) && mod.read(4, shadow, f, from, err) && readAnimArt(f, 0, 0, 0, s, err), "an image and its shadow", err);
        const ShadowShape shape = shadowShape(u, s);
        const AnimArt made = shadowArt(u, shape);
        double both = 0, any = 0;
        for (int k = 0; k < 17; k += 4) {
            const ArtPicture x = made.whole("diffuse", k), y = s.whole("diffuse", k);
            const int w = std::min(x.width, y.width), h = std::min(x.height, y.height);
            for (int j = 0; j < h; ++j)
                for (int i = 0; i < w; ++i) {
                    const bool p = x.at(i + (x.width - w) / 2, j + (x.height - h) / 2)[3] > 127, q = y.at(i + (y.width - w) / 2, j + (y.height - h) / 2)[3] > 127;
                    both += p && q, any += p || q;
                }
        }
        check(shape.height > low && shape.height < high && both > any * 0.7, "a shadow like the game's: image " + std::to_string(unit), std::to_string(shape.height) + " " + std::to_string(shape.drop) + " " + std::to_string(both / any));
    }
}

static void ofMod(const fs::path& scratch, const GameData& game) {
    unitParts(game);
    {
        const ModArt none(game, scratch / "none");
        for (const int image : {0, 239, 541}) together(none, image, "the game's image " + std::to_string(image));
    }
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
        AnimFile first;
        check(art.writeArt(239, {{scale, a}}, err) && art.read(scale, 239, first, from, err) && from == ModArt::From::Mod && first.write() != one.write(), n + ": the mod's art", err);
        if (scale != 1) together(art, 239, n);
        check(scale == 2 || !art.hasOld(scale, 239), n + ": the game's art is not kept");
        AnimFile second;
        for (AnimArt::Frame& f : a.layers["diffuse"]) std::fill(f.picture.rgba.begin(), f.picture.rgba.end(), uint8_t(80));
        check(art.writeArt(239, {{scale, a}}, err) && art.read(scale, 239, second, from, err) && second.write() != first.write() && art.hasOld(scale, 239) && art.restore(scale, 239, err) && art.read(scale, 239, back, from, err) && back.write() == first.write() && art.hasOld(scale, 239) && art.restore(scale, 239, err) && art.read(scale, 239, back, from, err) && back.write() == second.write() && art.restore(scale, 239, err),
              n + ": the version before", err);
        if (scale != 1) together(art, 239, n + ", the version before");
        check(art.reset(scale, 239, err) && !fs::exists(art.file(scale, 239)) && art.hasOld(scale, 239) && art.read(scale, 239, back, from, err) && from == ModArt::From::Game, n + ": the game's again", err);
        // An image that shows another one, and a new image.
        check(art.read(scale, 150, back, from, err) && from == ModArt::From::Game && !back.images[0].frames.empty(), n + ": image 150 shows another one", err);
        const int other = shownImage(game, 150);
        AnimFile seen;
        check(other >= 0 && other != 150 && art.writeArt(other, {{scale, a}}, err) && art.read(scale, 150, seen, from, err) && from == ModArt::From::ModOther && art.read(scale, other, first, from, err) && seen.images[0].layers[0].file == first.images[0].layers[0].file &&
                  (scale == 1 || (art.shownFrom(scale, 150) == other && art.shownFrom(scale, other) == other && art.shownFrom(scale, 239) < 0)) && art.reset(scale, other, err),
              n + ": image 150 shows the mod's art of image " + std::to_string(other), err);
        // Files that are not what the game makes.
        AnimFile odd;
        odd.scale = uint8_t(scale), odd.type = scale == 1 ? 2 : 1, odd.layerNames = one.layerNames;
        if (scale == 1) odd.images = one.images;
        const Bytes bytes = odd.write();
        const fs::path at = art.file(scale, 5);
        std::ofstream(at, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        check(!art.read(scale, 5, back, from, err) && !err.empty() && !art.writeArt(5, {{scale, a}}, err) && fs::file_size(at) == bytes.size(), n + ": a file of an unknown kind stays", err);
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
        check(art.writeArt(1001, {{scale, a}}, err) && art.read(scale, 1001, back, from, err) && from == ModArt::From::Mod, n + ": it gets some", err);
        check(art.reset(scale, 1001, err) && !fs::exists(art.file(scale, 1001)), n + ": and none again", err);
    }
    // Another number of frames in one size: the other one gets the same. The same number: it keeps its pictures.
    {
        AnimArt big, own;
        AnimFile f;
        big.frames = 3, big.width = big.boxWidth = 101, big.height = big.boxHeight = 75;
        for (int i = 0; i < 3; ++i) big.layers["diffuse"].push_back({9 + 3 * i, 7, disc(61, 47, 30, 23, 20 + i, 200)});
        check(art.writeArt(239, {{4, big}}, err) && art.read(2, 239, f, from, err) && from == ModArt::From::Mod && f.images[0].frames.size() == 3, "HD2 from new HD art", err);
        together(art, 239, "new HD art");
        own = scaledArt(big, 2);
        for (AnimArt::Frame& x : own.layers["diffuse"])
            for (size_t i = 0; i < x.picture.rgba.size(); i += 4) x.picture.rgba[i] = 0;
        check(art.writeArt(239, {{2, own}}, err) && art.writeArt(239, {{4, big}}, err) && art.read(2, 239, f, from, err) && readAnimArt(f, 0, 0, 0, own, err), "own HD2 art, then HD art", err);
        together(art, 239, "own art in both");
        const ArtPicture p = own.whole("diffuse", 1);
        const uint8_t* q = p.at(p.width / 2, p.height / 2);
        check(q[3] == 255 && q[0] < 20 && q[1] > 100, "HD2 keeps its pictures", std::to_string(q[0]) + " " + std::to_string(q[1]) + " " + std::to_string(q[3]));
        fs::permissions(art.file(4, 239), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
        const Bytes was = f.write();
        const auto versions = [&] {
            std::map<std::string, Bytes> all;
            for (const auto& e : fs::directory_iterator(folder / ".stardraft" / "old")) {
                std::ifstream in(e.path(), std::ios::binary);
                all[e.path().filename().string()] = Bytes((std::istreambuf_iterator<char>(in)), {});
            }
            return all;
        };
        const auto before = versions();
        big.frames = 2, big.layers["diffuse"].pop_back();
        const bool wrote = art.writeArt(239, {{4, big}}, err);
        fs::permissions(art.file(4, 239), fs::perms::owner_write, fs::perm_options::add);
        check(!wrote && art.read(2, 239, f, from, err) && f.write() == was && versions() == before, "HD cannot change: HD2 and the versions before do not", err);
        check(art.reset(4, 239, err) && !fs::exists(art.file(4, 239)) && !fs::exists(art.file(2, 239)), "Reset is for both", err);
    }
    // A mod whose HD art has a version before and that has no HD2 art: Previous version goes back and forward.
    {
        const fs::path at = scratch / "older";
        const ModArt older(game, at);
        const auto one = [&](uint8_t red, int frames) {
            AnimArt a;
            a.frames = frames, a.width = a.height = a.boxWidth = a.boxHeight = 64;
            for (int i = 0; i < frames; ++i) {
                a.layers["diffuse"].push_back({0, 0, disc(64, 64, 32, 32, 20, 200)});
                ArtPicture& p = a.layers["diffuse"].back().picture;
                for (size_t k = 0; k < p.rgba.size(); k += 4) p.rgba[k] = red;
            }
            return a;
        };
        const auto red = [&](int scale) {
            AnimFile f;
            AnimArt a;
            if (!older.read(scale, 7, f, from, err) || !readAnimArt(f, 0, 0, 0, a, err)) return -1;
            const ArtPicture p = a.whole("diffuse", 0);
            return int(p.at(p.width / 2, p.height / 2)[0]) / 100;
        };
        check(older.writeArt(7, {{4, one(20, 2)}}, err) && older.writeArt(7, {{4, one(220, 3)}}, err) && red(4) == 2 && red(2) == 2, "two versions", err);
        fs::remove(older.file(2, 7));
        fs::remove(at / ".stardraft" / "old" / "main_007.hd2.1.anim");
        for (int i = 0; i < 4; ++i) {
            const int want = i % 2 ? 2 : 0;
            check(older.restore(4, 7, err) && red(4) == want && red(2) == want, "back and forward " + std::to_string(i), err + std::to_string(red(4)) + " " + std::to_string(red(2)));
            together(older, 7, "back and forward");
        }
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
    check(art.setIcons({{count + 1, p}, {count + 2, p}, {5, p}}, err) && art.readIcons(1, g, from, err) && int(g.frames.size()) == count + 3, "several icons at once", err);
    check(!art.setIcons({{count + 3, p}, {count + 9, p}}, err) && art.readIcons(1, g, from, err) && int(g.frames.size()) == count + 3, "none of them when one cannot go in", err);
    fs::permissions(art.iconFile(2), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
    const bool wrote = art.setIcon(count + 3, p, err);
    fs::permissions(art.iconFile(2), fs::perms::owner_write, fs::perm_options::add);
    check(!wrote && art.readIcons(4, g, from, err) && int(g.frames.size()) == count + 3, "a file that cannot change: none of the three does", err);
    check(art.resetIcon(3, err) && art.readIcons(4, g, from, err) && g.picture(3).rgba != p.rgba && fs::exists(folder / ".stardraft" / "old" / "icon_3.1.png"), "the game's icon again", err);
    check(art.setIcon(4, p, err) && !art.resetIcon(count, err), "a new icon has no game's", err);
    const ModArt other(game, scratch / "mod2");
    check(other.setIcon(3, p, err) && other.hasIcons() && other.resetIcon(3, err) && !other.hasIcons(), "no files when all icons are the game's", err);
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: anim_file_test <new folder> [<StarCraft folder>]"), 2;
    const auto start = std::chrono::steady_clock::now();
    made(argv[1]), sheets();
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) sheetsOfGame(game), ofGame(argv[1], game), ofMod(argv[1], game);
        else check(false, "the game opens", err);
    }
    std::printf("%s, %.1f s\n", gFailed ? "FAILED" : "all passed", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    return gFailed ? 1 : 0;
}
