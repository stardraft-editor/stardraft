// Effect pictures (stardraft/effect_picture.h).
//
// usage: effect_picture_test [<install> [<picture> <out folder> [both|hd|sd] [size] [dots] [background]]]
//        effect_picture_test <install> map <map.scx> <new folder> <picture>...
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
    if (pictureColorPlayers(*ed).empty()) {  // (the pictures' colors need players that no one plays)
        std::vector<Editor::Player> all;
        std::vector<Editor::Force> forces;
        for (int p = 0; p < 12; ++p) {
            all.push_back(ed->player(p));
            if (p >= 2 && p < 8) all.back().controller = Editor::Controller::Inactive;
        }
        for (int i = 0; i < 4; ++i) forces.push_back(ed->force(i));
        ed->setPlayersAndForces(all, forces);
    }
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
        p.settings.size = 192, p.settings.dots = kEffectPictureDots / n;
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
        } else if (argc < 4) {
            PictureFrames f;
            f.width = f.height = 48;
            for (int i = 0; i < 2; ++i) f.rgba.push_back(disk(48, 48, i * 4)), f.ms.push_back(200);
            EffectPictureSettings s;
            s.size = 48, s.dots = 600;
            int cycles = 0;
            const PictureFrames p = preparePicture(f, s, cycles);
            EffectPicture a, b;
            check(convertPicture(kit, p, cycles, s, {}, 4, {}, a, error) && convertPicture(kit, p, cycles, s, {}, 4, {}, b, error) && a == b, "the same picture gives the same dots");
            check(int(a.dots.size()) <= s.dots && a.frames.size() == 3 && !a.empty(), "not more dots than the setting");
            check(a.errorHd < 0.25f && a.errorSd < 0.25f, "it looks like the picture: " + std::to_string(a.errorHd) + " HD, " + std::to_string(a.errorSd) + " SD");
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
            s.background = argc > 7;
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
