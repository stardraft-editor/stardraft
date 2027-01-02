// Effect pictures (stardraft/effect_picture.h).
//
// usage: effect_picture_test [<install> [<picture> <out folder> [both|hd|sd] [size] [dots] [background]]]
//        effect_picture_test <install> map <map.scx> <new folder> <picture>...
//        effect_picture_test <install> draw <file.dots> <out folder>   (each frame in HD and SD, to compare with the game)
//
// Without game data: the crop, the size, the background and the colors of a picture, the frames of an animation, and the
// file of a picture written and read. With an install: a small picture made of effects, twice (the same dots each time).
// With "map": euddraft builds a project with the map, the pictures and the blocks (the pictures go from the left to the
// right in the map's middle). With a picture: it is converted, and the folder gets the first frame in HD and SD, and the picture's file.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "stardraft/editor.h"
#include "stardraft/effect_picture.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_data.h"
#include "stardraft/media.h"
#include "stardraft/project_build.h"
#include "stardraft/triggers.h"

using namespace stardraft;
namespace fs = std::filesystem;

namespace {

int failed = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "  ok  " : "FAILED", what.c_str());
    if (!ok) ++failed;
}

// A red disk on white, `shift` pixels to the right.
std::vector<uint8_t> disk(int w, int h, int shift) {
    std::vector<uint8_t> px(size_t(w) * h * 4, 255);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int dx = x - w / 2 - shift, dy = y - h / 2;
            if (dx * dx + dy * dy < h * h / 9) px[(size_t(y) * w + x) * 4 + 1] = px[(size_t(y) * w + x) * 4 + 2] = 20;
        }
    return px;
}

void withoutGame() {
    PictureFrames f;
    f.width = 120, f.height = 60;
    for (int i = 0; i < 4; ++i) f.rgba.push_back(disk(120, 60, i * 4)), f.ms.push_back(200);
    EffectPictureSettings s;
    s.size = 96, s.background = true;
    int cycles = 0;
    PictureFrames p = preparePicture(f, s, cycles);
    check(p.width == 96 && p.height == 48 && p.rgba.size() == 4, "the longer side is the size, all 4 frames are kept");
    check(cycles == 5, "200 ms a frame is 5 game frames");
    s.speed = 200;
    preparePicture(f, s, cycles);
    check(cycles == 2, "double speed: 2 game frames");
    s.speed = 100, s.frames = 2;
    p = preparePicture(f, s, cycles);
    check(p.rgba.size() == 2 && cycles == 10, "2 frames at most: the same time in all");
    s.frames = 36, s.background = false;
    p = preparePicture(f, s, cycles);
    check(p.rgba[0][3] == 0 && p.width == 96 && p.height > 48, "without the background: the disk alone fills the size");
    s.background = true, s.cropX = 60, s.cropY = 0, s.cropWidth = 60, s.cropHeight = 60;
    p = preparePicture(f, s, cycles);
    check(p.width == 96 && p.height == 96, "the crop");
    s = {}, s.size = 60, s.hue = 120;
    p = preparePicture(f, s, cycles);
    const uint8_t* mid = &p.rgba[0][(size_t(p.height / 2) * p.width + p.width / 2) * 4];
    check(mid[1] > mid[0] && mid[1] > mid[2], "hue 120: red becomes green");
    EffectPicture e, back;
    e.width = 10, e.height = 12, e.colors = {0xFF8000}, e.dots = {{927, 3, 6, 0, true}, {60, 1, 10, -1, false}};
    e.frames = {{{0, -5, 6}, {1, 2, 3}}, {{1}}, {{1, 2, 3}}};
    std::string why;
    check(back.parse(e.text(), why) && back == e, "the file of a picture, written and read");
    check(!back.parse(e.text().substr(0, 90), why) && back.empty(), "a cut file is not read");
    std::string gif = "GIF89a";
    PictureFrames none;
    check(!decodePictureFrames(gif, none, why) && !why.empty(), "a broken GIF gives an error");
    // Four frames of 8 x 8 pixels; the second and the third go back to the frame before them (disposal 3).
    const std::string hex =
        "47494638396108000800810000ffffff0000ff00000000000021ff0b4e45545343415045322e30030100000021f904040a00"
        "00002c000000000800080000081600030018481080c082030f225488b0a1c387100104040021f9040d0a0000002c00000000"
        "0800080081000000ff000000000000000008150001000820b0a04082060f2654b8b0a1c3870b03020021f9040d0a0000002c"
        "020000000300040081000000ff0000000000000000080b000100082090e0c08201010021f904050a0000002c040000000300"
        "040081000000ff0000000000000000080b000100082090e0c0820101003b";
    std::string four;
    for (size_t i = 0; i < hex.size(); i += 2) four += char(std::stoi(hex.substr(i, 2), nullptr, 16));
    f = {};
    const auto at = [&](size_t frame, int x) { const uint8_t* p = &f.rgba[frame][size_t(x) * 4]; return p[0] << 16 | p[1] << 8 | p[2]; };
    check(decodePictureFrames(four, f, why) && f.rgba.size() == 4 && f.ms[1] == 100, "a GIF's frames");
    check(f.rgba.size() == 4 && at(3, 0) == 0x0000FF && at(3, 2) == 0xFFFFFF && at(3, 4) == 0xFFFFFF && at(3, 6) == 0xFF0000, "a frame that goes back to the one before it");
    // A very slow animation has a file that can be read.
    EffectPictureSettings slow;
    slow.frames = 1, slow.speed = 25, f.ms.assign(4, 60000);
    preparePicture(f, slow, cycles);
    e.cycles = cycles;
    check(cycles == 1000 && back.parse(e.text(), why) && back == e, "a very slow animation, written and read");
    // The map's code: the units are the given player's, and the one that moves the dots has no order after it moved.
    const std::string code = effectPictureCode({{&e, "a", {0}}}, 7);
    {  // TRG-332: after the moves, the unit goes back with the spare sprite, and its own sprite comes back after that
        const size_t done = code.find("function sd_pcPutDone()"), end = code.find("\n}", done);
        const std::string f = code.substr(done, end - done);
        const size_t spare = f.find("0x0C / 4, sd_pcSpare)"), move = f.find("MoveUnit("), back = f.find("sd_pcWas[i])");
        check(spare != std::string::npos && spare < move && move < back && back != std::string::npos, "the moving unit's own sprite never moves");
    }
    check(code.find("function sd_pcTally(") < code.find("    sd_pcTally("), "the counts of the units go with it");
    check(code.find("CreateUnit(1, 47, 255, 7);") != std::string::npos && code.find("GiveUnits(1, 33, owner, 254, 11);") != std::string::npos && code.find("MoveUnit(1, 33, 11, 254, 255);") != std::string::npos,
          "the units' player, and Player 12 for the one that stays");
    check(code.find("GiveUnits(1, 47, 7, 255, 11);") != std::string::npos, "the units that make the dots go to Player 12 at once");
    check(code.find("bwrite(ptr + 0x4D, 23);") != std::string::npos && code.find("sd_pcWas[i] = dwread_epd(c + 3 + i);") != std::string::npos, "no order, also after a move");
    {  // TRG-381: the dots that never move are made at their places, after the longer lists
        EffectPicture still;
        still.width = still.height = 20, still.colors = {0xFF0000};
        still.dots = {{953, 209, 17, -1, false}, {953, 209, 0, 0, false}, {953, 209, 101, -1, false}}, still.frames = {{{0, -5, 3}, {1, 2, 4}, {2, -600, 0}}};
        const std::vector<EffectPictureDot> pool(4, {953, 209, 17, -1, false});
        const std::string fixed = effectPictureCode({{&still, "Logo", {2}, false, {{500, 300}}}}, 7, pool, {{{953, 209, 6, -1, false}, 40, 50}, {{953, 209, 6, -1, false}, 900, 50}, {{953, 209, 6, -1, false}, 5000, 50}}, 4096, 4096);
        // (what is outside the map is left out)
        const auto at = [](int x, int y) { return std::to_string(x | y << 16); };
        check(fixed.find("const sd_pcFixedAt = EUDArray(list(" + at(40, 50) + ", " + at(900, 50) + "));") != std::string::npos, "the places of the fixed dots");
        check(fixed.find("        if (y > low) y = low;\n        sd_pcAt = x + y * 65536;\n        sd_pcHigh = 13;") != std::string::npos && fixed.find("if (sd_pcMade >= 7) {") != std::string::npos && fixed.find("if (sd_pcReady >= 7 && sd_pcCarrier != 0) { sd_pcMadeAll = 1; return 1; }") != std::string::npos, "they wait for the units' sprites");
        check(fixed.find("if (i < 7) sd_pcSprite[i] =") != std::string::npos && fixed.find("if (d >= 7) return;") != std::string::npos, "and no code reads their sprites");
        check(code.find("sd_pcFixedAt") == std::string::npos && code.find("sd_pcBackTo") == std::string::npos, "a map without them has none of it");
        const std::string more = moreSpritesCode(100, "ready() == 1", "go();", false), all = moreSpritesCode(0, "1 == 1", "", true);
        check(more.find("Db(" + std::to_string(3100 * 36) + ")") != std::string::npos && more.find("0x64EED8") == std::string::npos && all.find("0x64EED8") != std::string::npos && all.find("0x64B2E0") != std::string::npos, "the longer lists");
    }
    // Pictures beside each other: the one at the right or below is made first, so it lies over the black edge of the other.
    EffectPicture box, small;
    box.width = box.height = 100, box.dots = {{192, 1, 102, -1, false}}, box.frames = {{{0, 0, 0}}};
    small = box, small.width = small.height = 40, small.dots[0].image = 210;
    const auto use = [](const EffectPicture& p, bool pixels, std::vector<std::array<int, 2>> at) { return EffectPictureUse{&p, "p", {}, pixels, std::move(at)}; };
    using Order = std::vector<size_t>;
    const auto left = use(box, true, {{500, 500}}), right = use(small, true, {{600, 520}}), under = use(box, true, {{520, 640}});
    check(effectPictureOrder({left, right, under}) == Order{1, 2, 0} && effectPictureOrder({right, under, left}) == Order{0, 1, 2}, "the picture at the right or below is made first");
    check(effectPictureOrder({left, use(box, false, {{640, 500}})}) == Order{1, 0} && effectPictureOrder({use(box, false, {{500, 500}}), right}) == Order{0, 1}, "a painted picture has no edge");
    check(effectPictureOrder({left, use(box, true, {{2000, 500}}), use(box, true, {})}) == Order{0, 1, 2}, "pictures far from each other, or shown nowhere, keep their order");
    check(effectPictureOrder({left, use(box, true, {{597, 500}})}) == Order{1, 0} && effectPictureOrder({left, use(box, true, {{590, 480}})}) == Order{1, 0}, "pictures that lie a little over each other");
    const auto round = use(box, true, {{500, 500}, {900, 500}}), between = use(box, true, {{700, 500}});
    check(effectPictureOrder({round, between}) == Order{0, 1}, "no order fits: as they are");
    check(effectPictureOrder({use(box, true, {{590, 500}}), between, use(box, true, {{600, 620}, {900, 500}})}).back() == 0, "a picture beside two that cover each other is made last");
    const std::string two = effectPictureCode({left, right}, 7);
    check(two.find("const sd_pcFirst = EUDArray(list(1, 0));") != std::string::npos, "each picture knows where its dots are");
}

// A picture of square pixels: what the game shows is the picture, pixel by pixel.
void pixelTests(const PictureKit& kit) {
    const uint32_t colors[] = {0xFFFFFF, 0x820000, 0xBCB834, 0x808080, 0x000000, 0x410000, 0x05073A, 0x249824};
    PictureFrames f;
    f.width = f.height = 24;
    for (int t = 0; t < 2; ++t) {
        std::vector<uint8_t> px(24 * 24 * 4, 0);
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x)
                if ((x - 12) * (x - 12) + (y - 12) * (y - 12) < 140) {
                    const uint32_t c = colors[(x / 3 * 7 + y / 4 * 5 + (x * y > 200 ? t : 0)) % 8];
                    uint8_t* p = &px[size_t(y * 24 + x) * 4];
                    p[0] = uint8_t(c >> 16), p[1] = uint8_t(c >> 8), p[2] = uint8_t(c), p[3] = 255;
                }
        f.rgba.push_back(px), f.ms.push_back(200);
    }
    for (const int side : {38, 1}) {  // plain white: pixels of 5, which 96 and 128 are no multiples of, and one large pixel
        PictureFrames w;
        w.width = w.height = side;
        w.rgba.emplace_back(size_t(side) * side * 4, uint8_t(255)), w.ms.push_back(0);
        EffectPictureSettings s;
        s.pixels = s.background = true, s.dots = 2400;
        int cycles = 0;
        const PictureFrames p = preparePicture(w, s, cycles);
        EffectPicture e;
        std::string why;
        const bool made = convertPicture(kit, p, cycles, s, {}, 0, {}, e, why);
        int black = 0;
        for (const auto& d : e.dots) black += d.look == 101;
        check(made && p.block == (side == 1 ? 96 : 5) && black <= 6, "a black edge of " + std::to_string(black) + " dots with pixels of " + std::to_string(p.block));
    }
    {  // a small picture: pixels of one map pixel
        PictureFrames w;
        w.width = w.height = 32;
        for (int i = 0; i < 32 * 32; ++i)
            for (const int v : {i / 32 % 2 ? 0x24 : 255, i / 32 % 2 ? 0x98 : 255, i / 32 % 2 ? 0x24 : 255, 255}) w.rgba.resize(1), w.rgba[0].push_back(uint8_t(v));
        w.ms.push_back(0);
        EffectPictureSettings s;
        s.pixels = s.background = true, s.size = 32, s.dots = 2400;
        int cycles = 0;
        const PictureFrames p = preparePicture(w, s, cycles);
        EffectPicture e;
        std::string why;
        const bool made = convertPicture(kit, p, cycles, s, {}, 0, {}, e, why);
        check(made && e.width == 32 && e.errorSd < 0.03f, "rows of one map pixel, white and green: " + std::to_string(e.dots.size()) + " dots, " + std::to_string(e.errorSd) + " " + why);
    }
    for (const int frames : {1, 2}) {
        PictureFrames of = f;
        of.rgba.resize(size_t(frames)), of.ms.resize(size_t(frames));
        EffectPictureSettings s;
        s.pixels = true, s.dots = 2400;
        int cycles = 0;
        const PictureFrames p = preparePicture(of, s, cycles);
        check(p.block == 8, "each pixel of a small file has 8 map pixels");
        EffectPicture e, back;
        std::string why;
        const bool made = convertPicture(kit, p, cycles, s, {}, 0, {}, e, why);
        check(made && e.colors.empty() && e.width == p.width && e.height == p.height, "square pixels: " + std::to_string(e.dots.size()) + " dots, " + std::to_string(e.moves()) + " moves " + why);
        check(back.parse(e.text(), why) && back == e, "their file, written and read");
        for (int t = 0; made && t < 2 * frames; ++t) {  // (also after the animation goes back)
            int w = 0, h = 0, wrong = 0;
            std::vector<uint8_t> px;
            drawEffectPicture(kit, e, t, true, 200, w, h, px);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    static const uint8_t outside[4] = {};  // (round the picture: nothing, or black)
                    const int ix = x - 200, iy = y - 200;
                    const bool in = ix >= 0 && iy >= 0 && ix < p.width && iy < p.height;
                    const uint8_t *a = &px[(size_t(y) * w + x) * 4], *b = in ? &p.rgba[size_t(t % frames)][(size_t(iy) * p.width + ix) * 4] : outside;
                    const bool none = b[3] < 128;
                    for (int k = 0; k < 3; ++k) wrong += std::abs((a[3] ? a[k] : 0) - (none ? 0 : b[k])) > (in && b[2] == 0x3A ? 60 : 6) || (!none && a[3] < 250);
                }
            check(w == p.width + 400 && wrong == 0, "frame " + std::to_string(t) + " is the picture: " + std::to_string(wrong) + " wrong");
        }
    }
}

std::string readFile(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void buildMap(const GameData& data, const PictureKit& kit, int argc, char** argv) {
    std::string err;
    auto ed = std::make_unique<Editor>(data);
    EudProject pr;
    const fs::path dir = fs::u8path(argv[4]);
    fs::create_directories(dir);
    if (!ed->open(argv[3], err) || !EudProject::create(dir, "pictures", argv[3], pr, err)) return check(false, "a project with the map: " + err);
    fs::create_directories(pr.folder() / "pictures");
    ProjectMedia m;
    TriggerSet set;
    TriggerNode start = TriggerSet::newTrigger("Start");
    const auto make = [](const char* id) {
        TriggerCall c;
        c.def = id;
        for (const auto& p : TriggerDef::find(id)->params) c.args.push_back(p.def);
        return c;
    };
    const std::vector<int> players = pictureColorPlayers(*ed);
    std::printf("      %zu players are free, controllers", players.size());
    for (int p = 0; p < 8; ++p) std::printf(" %d", int(ed->player(p).controller));
    std::printf("\n");
    std::vector<uint32_t> given;
    const int n = argc - 5;
    for (int i = 0; i < n; ++i) {
        const fs::path from = fs::u8path(argv[5 + i]);
        ProjectPicture p;
        p.name = "Picture " + std::to_string(i + 1), p.file = "pictures/" + std::to_string(i + 1) + from.extension().string();
        p.settings.size = 192, p.settings.dots = kEffectPictureDots / n, p.settings.pixels = std::getenv("K_PIXELS") != nullptr;
        fs::copy_file(from, pr.folder() / fs::u8path(p.file), fs::copy_options::overwrite_existing);
        PictureFrames f;
        int cycles = 0;
        EffectPicture e;
        const bool made = decodePictureFrames(readFile(from), f, err) &&
                          convertPicture(kit, preparePicture(f, p.settings, cycles), cycles, p.settings, given, std::max(0, int(players.size()) - int(given.size())), {}, e, err) &&
                          writePictureDots(pr.folder(), p, e, err);
        check(made, p.name + ": " + std::to_string(e.dots.size()) + " dots, " + std::to_string(e.colors.size()) + " colors, " + std::to_string(e.moves()) + " moves " + err);
        for (const uint32_t c : e.colors)
            if (std::find(given.begin(), given.end(), c) == given.end()) given.push_back(c);
        m.pictures.push_back(p);
        TriggerCall show = make("act.pictureshow");
        const int x = ed->width() * 16 + (2 * i - n + 1) * 112, y = ed->height() * 16;
        const int loc = ed->createLocation(Rect{x - 16, y - 16, x + 16, y + 16}, false, 3, p.name);
        show.args[0] = p.name, show.args[1] = std::to_string(loc + 1);
        start.actions.push_back(show);
        std::printf("      %s: x %d y %d, location %d\n", p.name.c_str(), x, y, loc + 1);
    }
    check(m.save(mediaFileOf(pr), err), "media.json " + err);
    set.roots[1].children.push_back(start);
    check(set.save(triggersFileOf(pr), err), "triggers.json " + err);
    BuildReport report;
    const bool ready = prepareBuild(pr, *ed, data, BuildOpen{}, report, err);
    for (const std::string& e : report.triggerErrors) std::printf("      %s\n", e.c_str());
    check(ready, "Build before euddraft " + report.failedStep + " " + err);
    if (!ready) return;
    std::string log;
    const auto r = compileBuild(pr, [&](const std::string& line) { log += line + "\n"; });
    if (!r.ok) std::printf("%s\n", log.c_str());
    check(r.ok, "euddraft builds the map with the pictures: " + pr.outputMap().string());
    const fs::path colorCode = pr.folder() / "generated" / "player_colors.py";
    if (fs::exists(colorCode)) {  // (PRJ-131) a player's RGB color takes out the section that has their colors: they get colors of the palette
        check(readFile(colorCode).find("setsection") != std::string::npos, "picture colors alone: they are in the CRGB section");
        std::vector<Editor::Player> all;
        std::vector<Editor::Force> forces;
        for (int p = 0; p < 12; ++p) all.push_back(ed->player(p));
        for (int f = 0; f < 4; ++f) forces.push_back(ed->force(f));
        all[0].color = {Editor::PlayerColor::Custom, 0, 0x123456};
        ed->setPlayersAndForces(all, forces);
        const bool both = prepareBuild(pr, *ed, data, BuildOpen{}, report, err);
        const std::string code = readFile(colorCode);
        check(both && code.find("delsection") != std::string::npos && code.find("setsection") == std::string::npos && code.find("for the pictures") != std::string::npos,
              "picture colors with a custom player color: both from the palette " + err);
        const auto again = compileBuild(pr, [&](const std::string& line) { log += line + "\n"; });
        if (!again.ok) std::printf("%s\n", log.c_str());
        check(again.ok, "euddraft builds the map with both");
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) withoutGame();
    if (argc >= 2) {
        GameData data;
        std::string error;
        if (!data.open(argv[1], error)) return std::printf("FAILED open: %s\n", error.c_str()), 1;
        PictureKit kit;
        const auto t0 = std::chrono::steady_clock::now();
        const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
        if (!kit.load(data, error)) return std::printf("FAILED kit: %s\n", error.c_str()), 1;
        std::printf("the effects: %.1f s\n", seconds());
        if (argc > 5 && std::string(argv[2]) == "map") {
            buildMap(data, kit, argc, argv);
        } else if (argc > 4 && std::string(argv[2]) == "draw") {
            std::string text = readFile(fs::u8path(argv[3])), why;
            text.erase(0, text.find("stardraft effect picture"));  // (the settings' line)
            EffectPicture e;
            if (!e.parse(text, why)) return std::printf("FAILED %s\n", why.c_str()), 1;
            const fs::path to = fs::u8path(argv[4]);
            fs::create_directories(to);
            for (int t = 0; t < std::max(1, int(e.frames.size()) - 1); ++t)
                for (const bool hd : {true, false}) {
                    int w = 0, h = 0;
                    std::vector<uint8_t> px;
                    drawEffectPicture(kit, e, t, hd, 80, w, h, px);  // (with what is outside it)
                    writePngFile(to / ((hd ? "hd" : "sd") + std::to_string(t) + ".png"), w, h, px);
                }
        } else if (argc < 4) {
            PictureFrames f;
            f.width = f.height = 48;
            for (int i = 0; i < 2; ++i) f.rgba.push_back(disk(48, 48, i * 4)), f.ms.push_back(200);
            EffectPictureSettings s;
            s.size = 48, s.dots = 600;
            int cycles = 0;
            const PictureFrames p = preparePicture(f, s, cycles);
            EffectPicture a, b;
            pixelTests(kit);
            check(convertPicture(kit, p, cycles, s, {}, 4, {}, a, error) && convertPicture(kit, p, cycles, s, {}, 4, {}, b, error) && a == b, "the same picture gives the same dots");
            check(int(a.dots.size()) <= s.dots && a.frames.size() == 3 && !a.empty(), "not more dots than the setting");
            check(a.errorHd < 0.25f && a.errorSd < 0.25f, "it looks like the picture: " + std::to_string(a.errorHd) + " HD, " + std::to_string(a.errorSd) + " SD");
            int w = 0, h = 0, outside = 0;
            std::vector<uint8_t> px;
            drawEffectPicture(kit, a, 0, false, 80, w, h, px);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) outside += px[(size_t(y) * w + x) * 4 + 3] > 0 && (x < 60 || y < 60 || x >= w - 60 || y >= h - 60);
            check(outside == 0, "no paint far from the picture: " + std::to_string(outside) + " pixels");
        } else {
            std::ifstream in(fs::u8path(argv[2]), std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            PictureFrames f;
            EffectPictureSettings s;
            if (!decodePictureFrames(bytes, f, error)) return std::printf("FAILED %s\n", error.c_str()), 1;
            const std::string look = argc > 4 ? argv[4] : "both";
            s.look = look == "hd" ? PictureFor::Hd : look == "sd" ? PictureFor::Sd : PictureFor::Both;
            if (argc > 5) s.size = std::atoi(argv[5]);
            if (argc > 6) s.dots = std::atoi(argv[6]);
            s.background = argc > 7, s.pixels = std::getenv("K_PIXELS") != nullptr;
            int cycles = 0;
            const PictureFrames p = preparePicture(f, s, cycles);
            EffectPicture e;
            if (!convertPicture(kit, p, cycles, s, {}, kEffectPictureColors, [&](float d, const EffectPicture& x) { if (std::getenv("K_LOG")) std::printf("%.2f: %zu dots, %.1f s\n", d, x.dots.size(), seconds()); return true; }, e, error)) return std::printf("FAILED %s\n", error.c_str()), 1;
            std::printf("%zu frames, %zu dots, %zu colors, %zu moves, error HD %.3f SD %.3f, %.1f s\n", p.rgba.size(), e.dots.size(), e.colors.size(), e.moves(), e.errorHd, e.errorSd, seconds());
            const fs::path to = fs::u8path(argv[3]);
            fs::create_directories(to);
            std::ofstream(to / "picture.txt", std::ios::binary) << e.text();
            for (const bool hd : {true, false})
                for (const int frame : {0, int(p.rgba.size()) / 2}) {
                    int w = 0, h = 0;
                    std::vector<uint8_t> px;
                    drawEffectPicture(kit, e, frame, hd, 12, w, h, px);
                    writePngFile(to / ((hd ? "hd" : "sd") + std::to_string(frame ? 1 : 0) + ".png"), w, h, px);
                }
        }
    }
    std::printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed ? 1 : 0;
}
