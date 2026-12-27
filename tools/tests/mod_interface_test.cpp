// The cursors, the resource icons and the player colors of a mod (stardraft/mod_interface.h): `mod_interface_test <new folder>
// [<StarCraft folder>]`.
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>

#include "stardraft/game_data.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_interface.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int gFailed = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s%s%s%s\n", ok ? "ok    " : "FAIL  ", what.c_str(), more.empty() ? "" : ": ", more.c_str());
    gFailed += !ok;
}
static Bytes diskBytes(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(in)), {});
}
static ArtPicture plain(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    ArtPicture p = ArtPicture::blank(w, h);
    for (size_t i = 0; i < p.rgba.size(); i += 4) p.rgba[i] = r, p.rgba[i + 1] = g, p.rgba[i + 2] = b, p.rgba[i + 3] = 255;
    return p;
}
static bool near(const uint8_t* q, int r, int g, int b) { return q[3] && std::abs(q[0] - r) < 12 && std::abs(q[1] - g) < 12 && std::abs(q[2] - b) < 12; }

// 32 bits for each pixel, as the game's cursors have.
static Bytes plainDds(const ArtPicture& p) {
    Bytes d = encodeDds(p, false, true, false);
    d.resize(128);
    const auto put = [&](size_t at, uint32_t v) { for (size_t k = 0; k < 4; ++k) d[at + k] = uint8_t(v >> (8 * k)); };
    put(20, uint32_t(p.width) * 4), put(80, 65), put(84, 0), put(88, 32), put(92, 0xFF), put(96, 0xFF00), put(100, 0xFF0000), put(104, 0xFF000000u);
    d.insert(d.end(), p.rgba.begin(), p.rgba.end());
    return d;
}
static Bytes pcx(const std::vector<uint8_t>& numbers, int w, int h) {
    Bytes b(128);
    b[0] = 10, b[1] = 5, b[2] = 1, b[3] = 8, b[8] = uint8_t(w - 1), b[10] = uint8_t(h - 1), b[65] = 1;
    b[66] = uint8_t((w + 1) / 2 * 2);  // (the lines have an even number of bytes)
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < b[66]; ++x) b.push_back(0xC1), b.push_back(x < w ? numbers[size_t(y * w + x)] : 0);
    b.push_back(12);
    for (int i = 0; i < 768; ++i) b.push_back(uint8_t(i * 7));
    return b;
}

// A game with each file, four player colors, and a palette of grays and reds.
struct MadeUpGame final : FileSource {
    std::map<std::string, Bytes> files;
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const auto it = files.find(name);
        return it != files.end() ? (out = it->second, true) : (error = "no " + name, false);
    }
    bool hasFile(const std::string& name, uint64_t*) const override { return files.count(name) > 0; }
    std::vector<std::string> listFiles() const override { return {}; }
    MadeUpGame() {
        for (const InterfacePicture& p : interfacePictures())
            for (const int scale : {4, 2, 1}) {
                DdsGrp g;
                g.header = {0, 0, 0, 0, 0, 0, uint8_t(scale), 16};
                for (int f = 0; f < (p.frame < 0 ? 3 : 12); ++f) {
                    const ArtPicture a = plain((p.frame < 0 ? 10 + 2 * f : 16) * scale, 12 * scale, uint8_t(20 * f), 100, 50);
                    DdsGrp::Frame fr;
                    fr.width = uint16_t(a.width), fr.height = uint16_t(a.height), fr.dds = p.frame < 0 && scale > 1 ? plainDds(a) : encodeDds(a, false, true, false);
                    g.frames.push_back(fr);
                }
                files[ModInterface::fileName(p.file, scale)] = g.write();
            }
        Bytes wpe(1024);
        for (int i = 0; i < 256; ++i) wpe[size_t(4 * i)] = uint8_t(i), wpe[size_t(4 * i + 1)] = wpe[size_t(4 * i + 2)] = uint8_t(i < 100 ? i : 0);
        files["tileset\\jungle.wpe"] = wpe;
        std::vector<uint8_t> units, mini;
        for (int c = 0; c < 4; ++c) {
            for (int s = 0; s < 8; ++s) units.push_back(uint8_t(150 + 10 * c - 5 * s));
            mini.push_back(uint8_t(150 + 10 * c));
        }
        files[PlayerColors::kUnits] = pcx(units, 32, 1), files[PlayerColors::kMinimap] = pcx(mini, 4, 1);
    }
};

static bool store(const ModFolderFiles& files, const ModFileChanges& changes) {
    std::string err;
    for (const auto& [name, b] : changes)
        if (!(b.empty() ? files.reset(name, err) : files.write(name, b, err))) return check(false, "a file is written", err), false;
    return true;
}

static void pictures(const GameData& game, const fs::path& folder, const std::string& what) {
    const ModInterface art(game, folder);
    const ModFolderFiles files(game, folder);
    std::string err;
    std::set<int> changed;
    for (const auto& [file, frame] : {std::pair{std::string("cursor\\arrow"), 1}, {std::string("cursor\\magg"), 2}, {std::string("game\\icons"), 3}}) {
        const std::string of = what + ", " + file + ": ";
        std::array<DdsGrp, 3> was;
        for (int s = 0; s < 3; ++s) check(art.read(file, 4 >> s, was[size_t(s)], err), of + "size " + std::to_string(4 >> s) + " reads", err);
        for (int s = 0; s < 3; ++s) {
            Bytes b;
            check(game.readFile(ModInterface::fileName(file, 4 >> s), b, err) && was[size_t(s)].write() == b, of + "the same bytes after a read and a write");
        }
        ModFileChanges c;
        check(art.set(file, {frame}, plain(64, 64, 230, 30, 200), c, err) && c.size() == 3, of + "a picture goes into all three sizes", err);
        if (!store(files, c)) return;
        for (int s = 0; s < 3; ++s) {
            DdsGrp now;
            Bytes disk = diskBytes(files.file(ModInterface::fileName(file, 4 >> s)));
            const DdsGrp& before = was[size_t(s)];
            bool rest = now.read(disk, err) && now.frames.size() == before.frames.size(), color = false;
            for (size_t k = 0; rest && k < now.frames.size(); ++k) {
                const auto &a = now.frames[k], &b = before.frames[k];
                rest = a.width == b.width && a.height == b.height && a.unknown == b.unknown && a.dds.size() == b.dds.size() && std::equal(a.dds.begin() + 80, a.dds.begin() + 88, b.dds.begin() + 80) && (int(k) == frame) == (a.dds != b.dds);
            }
            if (const ArtPicture p = art.picture(now, frame); !p.empty()) color = near(p.at(file == "cursor\\arrow" ? 1 : p.width / 2, file == "cursor\\arrow" ? 1 : p.height / 2), 230, 30, 200);
            check(rest, of + "size " + std::to_string(4 >> s) + ": only its frame changed, with its size and kind");
            check(color, of + "size " + std::to_string(4 >> s) + ": the frame has the color");
        }
        check(art.changed(file, changed, err) && changed == std::set<int>{frame}, of + "one frame is changed", err);
        // The mod has only one size: the others follow it.
        store(files, {{ModInterface::fileName(file, 2), {}}, {ModInterface::fileName(file, 1), {}}});
        DdsGrp sd;
        const bool read = art.read(file, 1, sd, err);
        const ArtPicture p = art.picture(sd, frame);
        check(read && !p.empty() && near(p.at(file == "cursor\\arrow" ? 1 : p.width / 2, file == "cursor\\arrow" ? 1 : p.height / 2), 230, 30, 200), of + "a size that the mod does not have shows its picture of another size", err);
        c.clear();
        check(art.set(file, {0}, plain(9, 40, 10, 220, 10), c, err) && store(files, c), of + "a second picture", err);
        check(art.changed(file, changed, err) && changed == std::set<int>({0, frame}), of + "two frames are changed");
        c.clear();
        check(art.reset(file, {0}, c, err) && store(files, c) && art.changed(file, changed, err) && changed == std::set<int>{frame}, of + "one is the game's again", err);
        c.clear();
        check(art.reset(file, {frame}, c, err) && c.size() == 3 && c[0].second.empty() && c[1].second.empty() && c[2].second.empty(), of + "with no picture of the mod left, its files go", err);
        store(files, c);
        check(!files.has(ModInterface::fileName(file, 4)) && !files.has(ModInterface::fileName(file, 2)) && !files.has(ModInterface::fileName(file, 1)), of + "no file is left");
        c.clear();
        check(!art.set(file, {99}, plain(4, 4, 1, 1, 1), c, err) && c.empty(), of + "a frame that is not there is an error");
        // A mod's file with another number of frames.
        const int count = int(was[0].frames.size());
        for (const int frames : {0, 1, count + 2}) {
            const std::string n = of + std::to_string(frames) + " frames in the mod: ";
            DdsGrp odd = was[0];
            while (int(odd.frames.size()) > frames) odd.frames.pop_back();
            while (int(odd.frames.size()) < frames) odd.frames.push_back(was[0].frames[0]);
            c.clear();
            store(files, {{ModInterface::fileName(file, 4), odd.write()}});
            if (frames) {
                DdsGrp hd2, sd;
                check(art.read(file, 2, hd2, err) && art.read(file, 1, sd, err) && int(hd2.frames.size()) == frames && int(sd.frames.size()) == frames, n + "the other sizes have as many", err);
                bool same = true;
                for (const DdsGrp* g : {&hd2, &sd})
                    for (size_t k = 0; k < g->frames.size(); ++k) same &= art.picture(*g, int(k)).width == g->frames[k].width;
                check(same && (frames <= count || std::abs(sd.frames.back().width * 4 - odd.frames.back().width) < 4), n + "each picture is as large as its frame");
                check(art.set(file, {}, plain(64, 64, 230, 30, 200), c, err) && c.size() == 3, n + "a picture for all frames", err);
                bool all = c.size() == 3;
                for (const auto& [name, b] : c) {
                    DdsGrp g;
                    all &= g.read(b, err) && int(g.frames.size()) == frames;
                    for (size_t k = 0; all && k < g.frames.size(); ++k) {
                        const ArtPicture a = art.picture(g, int(k));
                        const int at = file == "cursor\\arrow" ? 0 : 1;
                        all = !a.empty() && near(a.at(a.width * at / 2, a.height * at / 2), 230, 30, 200);
                    }
                }
                check(all, n + "is in every frame of every size");
                c.clear();
            }
            check(art.changed(file, changed, err) && int(changed.size()) == std::abs(count - frames), n + "the ones that differ are changed", err);
            check(art.reset(file, {}, c, err) && c.size() == 3 && c[0].second.empty() && c[1].second.empty() && c[2].second.empty(), n + "a reset of the whole file gives the game's", err);
            c.clear();
            check(art.reset(file, std::vector<int>(changed.begin(), changed.end()), c, err) && store(files, c) && art.changed(file, changed, err) && changed.empty(), n + "a reset of these frames too", err);
            store(files, {{ModInterface::fileName(file, 4), {}}, {ModInterface::fileName(file, 2), {}}, {ModInterface::fileName(file, 1), {}}});
        }
        DdsGrp huge = was[0];
        huge.frames[0].width = huge.frames[0].height = 65535;
        c.clear();
        store(files, {{ModInterface::fileName(file, 4), huge.write()}});
        check(!art.set(file, {0}, plain(4, 4, 1, 1, 1), c, err) && c.empty(), of + "a frame with a damaged size is an error");
        store(files, {{ModInterface::fileName(file, 4), {}}});
    }
    // A damaged file of the mod is an error and stays.
    store(files, {{ModInterface::fileName("cursor\\time", 4), Bytes{1, 2, 3}}});
    ModFileChanges c;
    check(!art.set("cursor\\time", {0}, plain(4, 4, 1, 1, 1), c, err) && c.empty() && !art.changed("cursor\\time", changed, err), what + ": a damaged file is an error", err);
    store(files, {{ModInterface::fileName("cursor\\time", 4), {}}});
}

static void colors(const GameData& game, const fs::path& folder, const std::string& what) {
    const ModFolderFiles files(game, folder);
    std::string err;
    PlayerColors p;
    check(p.load(game, folder, err) && p.count() >= 4, what + ": the colors load", err);
    for (const char* name : {PlayerColors::kUnits, PlayerColors::kMinimap}) {
        Bytes b, again;
        std::vector<uint8_t> n, m;
        int w = 0, h = 0;
        check(game.readFile(name, b, err) && readPcxNumbers(b, n, w, h), what + ": " + name + " reads", std::to_string(w) + " x " + std::to_string(h));
        again = b;
        check(writePcxNumbers(again, n) && readPcxNumbers(again, m, w, h) && m == n && std::equal(b.begin(), b.begin() + 128, again.begin()) && std::equal(b.end() - 769, b.end(), again.end() - 769), what + ": " + name + " has the same colors, header and palette after a write");
        Bytes cut(b.begin(), b.begin() + 400);
        check(!readPcxNumbers(cut, m, w, h) && !writePcxNumbers(cut, n), what + ": a damaged " + name + " is an error");
    }
    const int was = p.unit(1), wasShade = p.unit(1, 5), mini = p.minimap(1);
    ModFileChanges c;
    check(p.setUnit(1, 180, c, err) && c.size() == 1 && c[0].first == PlayerColors::kUnits && store(files, c), what + ": the color of the units changes", err);
    check(p.load(game, folder, err) && p.unit(1) == 180 && p.unitChanged(1) && !p.minimapChanged(1) && p.minimap(1) == mini && !p.changed(0) && !p.changed(2), what + ": only that one");
    const auto sum = [&](int s) { const uint32_t v = p.rgb(p.unit(1, s)); return (v >> 16) + ((v >> 8) & 255) + (v & 255); };
    bool falls = true, shared = true;
    for (int s = 0; s < PlayerColors::kShades; ++s) {
        if (s) falls &= sum(s) <= sum(s - 1);
        shared &= std::count(PlayerColors::choices().begin(), PlayerColors::choices().end(), uint8_t(p.unit(1, s))) == 1;
    }
    check(falls && shared && sum(7) < sum(0), what + ": its shades get darker, in colors of all tilesets");
    c.clear();
    check(p.setMinimap(1, 40, c, err) && c.size() == 1 && store(files, c) && p.load(game, folder, err) && p.minimap(1) == 40 && p.unit(1) == 180, what + ": the minimap color changes", err);
    c.clear();
    check(p.setUnit(1, was, c, err) && c.size() == 1 && c[0].second.empty(), what + ": the game's color again gives the game's file");
    c.clear();
    check(p.reset({1}, c, err) && c.size() == 2 && store(files, c) && p.load(game, folder, err) && p.unit(1) == was && p.unit(1, 5) == wasShade && p.minimap(1) == mini && !p.changed(1), what + ": reset", err);
    check(!files.has(PlayerColors::kUnits) && !files.has(PlayerColors::kMinimap), what + ": no file is left");
    c.clear();
    check(!p.setUnit(99, 40, c, err) && !p.setMinimap(-1, 40, c, err) && c.empty(), what + ": a color that is not there is an error");
}

// A mod with more colors, and a row of minimap colors for each of two tilesets.
static void moreColors(const GameData& game, const fs::path& folder) {
    const ModFolderFiles files(game, folder);
    std::vector<uint8_t> units(48), mini(12);
    for (size_t i = 0; i < units.size(); ++i) units[i] = uint8_t(20 + i);
    for (size_t i = 0; i < mini.size(); ++i) mini[i] = uint8_t(20 + i);
    std::string err;
    store(files, {{PlayerColors::kUnits, pcx(units, 48, 1)}, {PlayerColors::kMinimap, pcx(mini, 6, 2)}});
    PlayerColors p;
    ModFileChanges c;
    check(p.load(game, folder, err) && p.count() == 6 && p.changed(5) && p.minimap(5) == 25, "a mod with six colors", err);
    check(p.setMinimap(5, 60, c, err) && store(files, c) && p.load(game, folder, err) && p.minimap(5) == 60, "its sixth on the minimap", err);
    std::vector<uint8_t> n;
    int w = 0, h = 0;
    check(readPcxNumbers(diskBytes(files.file(PlayerColors::kMinimap)), n, w, h) && n[5] == 60 && n[11] == 60 && n[4] == 24, "in both rows");
    int gw = 0, gh = 0;
    Bytes b;
    std::vector<uint8_t> own;
    c.clear();
    check(game.readFile(PlayerColors::kMinimap, b, err) && readPcxNumbers(b, own, gw, gh) && p.reset({1, 5}, c, err) && store(files, c) && p.load(game, folder, err) && !p.changed(1) && p.minimap(5) == 60, "a reset, with a color that the game does not have", err);
    check(readPcxNumbers(diskBytes(files.file(PlayerColors::kMinimap)), n, w, h) && n[1] == own[1] && n[7] == own[1] && n[0] == 20 && n[6] == 26, "the game's color is in both rows");
    store(files, {{PlayerColors::kUnits, {}}, {PlayerColors::kMinimap, {}}});
}

// Several files change in one step or not at all.
static void allOrNone(const GameData& game, const fs::path& folder) {
    const ModFolderFiles files(game, folder);
    std::string err;
    std::error_code ec;
    check(files.change({{"cursor\\a.grp", {1}}, {"HD2\\cursor\\a.grp", {2}}, {"SD\\cursor\\none.grp", {}}}, err) && diskBytes(files.file("cursor\\a.grp")) == Bytes{1} && !files.has("SD\\cursor\\none.grp"), "two files in one step", err);
    fs::create_directories(folder / "SD" / "cursor" / "a.grp", ec);  // (a folder is where the third file goes)
    err.clear();
    check(!files.change({{"cursor\\a.grp", {5}}, {"HD2\\cursor\\a.grp", {}}, {"cursor\\b.grp", {6}}, {"SD\\cursor\\a.grp", {7}}}, err) && !err.empty(), "a file that cannot be written is an error", err);
    check(diskBytes(files.file("cursor\\a.grp")) == Bytes{1} && diskBytes(files.file("HD2\\cursor\\a.grp")) == Bytes{2} && !files.has("cursor\\b.grp"), "and the others are as before, also the removed one");
    check(!files.hasOld("cursor\\a.grp") && !files.hasOld("HD2\\cursor\\a.grp"), "with no version before them");
    fs::remove(folder / "SD" / "cursor" / "a.grp", ec);
    check(files.change({{"cursor\\a.grp", {5}}, {"HD2\\cursor\\a.grp", {}}}, err) && !files.has("HD2\\cursor\\a.grp") && files.hasOld("HD2\\cursor\\a.grp") && files.restore("HD2\\cursor\\a.grp", err) && diskBytes(files.file("HD2\\cursor\\a.grp")) == Bytes{2}, "a file that goes comes back with restore", err);
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: mod_interface_test <new folder> [<StarCraft folder>]"), 2;
    const fs::path folder = argv[1];
    {
        const ArtPicture p = fittedPicture(plain(10, 10, 200, 0, 0), 40, 20, false), q = fittedPicture(plain(10, 10, 200, 0, 0), 40, 20, true);
        check(p.width == 40 && p.height == 20 && !p.at(5, 10)[3] && p.at(20, 10)[3] && !p.at(35, 10)[3], "a picture of another shape is in the middle");
        check(q.at(5, 10)[3] && !q.at(25, 10)[3], "or at the corner");
        GameData game;
        game.open(std::make_unique<MadeUpGame>());
        pictures(game, folder / "made", "made"), colors(game, folder / "made", "made"), moreColors(game, folder / "made"), allOrNone(game, folder / "files");
    }
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) {
            pictures(game, folder / "game", "game"), colors(game, folder / "game", "game");
            const ModInterface art(game, folder / "game");
            for (const InterfacePicture& p : interfacePictures())
                for (const int scale : {4, 2, 1}) {
                    DdsGrp g;
                    bool ok = art.read(p.file, scale, g, err) && int(g.frames.size()) > p.frame;
                    for (size_t k = 0; ok && k < g.frames.size(); ++k) ok = art.picture(g, int(k)).width == g.frames[k].width;
                    if (!ok) check(false, std::string("the game's ") + p.file + " " + std::to_string(scale), err);
                }
            // The colors that all tilesets have are the ones that the program offers.
            std::vector<Bytes> all;
            for (const char* t : {"badlands", "platform", "install", "ashworld", "jungle", "Desert", "Ice", "Twilight"}) {
                all.emplace_back();
                check(game.readFile(std::string("tileset\\") + t + ".wpe", all.back(), err), std::string("the palette of ") + t, err);
            }
            std::vector<uint8_t> same;
            for (size_t i = 0; i < 256; ++i)
                if (std::all_of(all.begin(), all.end(), [&](const Bytes& b) { return b.size() >= 1024 && std::equal(b.begin() + long(4 * i), b.begin() + long(4 * i + 3), all[0].begin() + long(4 * i)); })) same.push_back(uint8_t(i));
            check(same == PlayerColors::choices(), "the colors to choose are the same in all tilesets", std::to_string(same.size()));
        } else check(false, "the game opens", err);
    }
    std::printf("%s\n", gFailed ? "FAILED" : "all passed");
    return gFailed ? 1 : 0;
}
