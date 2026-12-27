// The files of the game with a mod's on top (stardraft/mod_files.h).
// mod_files_test <new folder> [<StarCraft folder> [all]]   (all: every picture of the game too)
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

#include "stardraft/game_data.h"
#include "stardraft/mod_files.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() ? "" : (": " + more).c_str());
    bad += !ok;
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static size_t filesIn(const fs::path& p) {
    size_t n = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) n += it->is_regular_file();
    return n;
}

static void folder(const fs::path& dir) {
    GameData none;
    fs::create_directories(dir / "Unit" / "Terran");
    std::ofstream(dir / "Unit" / "Terran" / "Marine.GRP", std::ios::binary) << "one";
    fs::create_directories(dir / ".git");
    std::ofstream(dir / ".git" / "config") << "x";
    const ModFolderFiles m(none, dir);
    std::string err;
    Bytes b;
    bool mod = false;

    const auto list = m.list({"unit\\terran\\marine.grp", "arr\\units.dat", "ff7a8ac2f7abe353b5c31f364bdb39bb"});
    check(list.size() == 2 && list[0].name == "arr\\units.dat" && !list[0].mod && list[1].mod && list[1].game, "the list: the game's names once, no .git, no number names");
    check(m.has("unit\\terran\\MARINE.grp") && m.read("unit\\terran\\marine.grp", b, mod, err) && mod && b == bytes("one"), "a file in any case of letters");
    check(!m.hasOld("unit\\terran\\marine.grp"), "no version before");
    check(m.write("unit\\terran\\marine.grp", bytes("two"), err) && filesIn(dir / "Unit") == 1, "a new file in the place of the old, spelled as it was", err);
    check(m.write("unit\\terran\\marine.grp", bytes("two"), err) && filesIn(dir / ".stardraft") == 1, "the same bytes: no version more");
    check(m.restore("unit\\terran\\marine.grp", err) && m.read("unit\\terran\\marine.grp", b, mod, err) && b == bytes("one"), "the version before", err);
    check(m.restore("unit\\terran\\marine.grp", err) && m.read("unit\\terran\\marine.grp", b, mod, err) && b == bytes("two") && filesIn(dir / ".stardraft") == 1, "and back", err);
    check(m.reset("unit\\terran\\marine.grp", err) && !m.has("unit\\terran\\marine.grp") && filesIn(dir / ".stardraft") == 2, "reset: out of the mod, and kept", err);
    check(m.restore("unit\\terran\\marine.grp", err) && m.read("unit\\terran\\marine.grp", b, mod, err) && b == bytes("two"), "back after reset", err);
    check(m.write("rez\\new.txt", bytes("a"), err) && fs::exists(dir / "rez" / "new.txt"), "a new folder", err);
    for (const char* n : {"..\\out.txt", "a\\..\\..\\out.txt", ".stardraft\\maps.json", "C:\\out.txt", "", "a\\\\b"}) check(!m.write(n, bytes("a"), err), std::string("refused: ") + n);
    // Two names of which one starts as the other: each has its own versions.
    check(m.write("rez\\new.txt.bak", bytes("1"), err) && m.write("rez\\new.txt.bak", bytes("2"), err) && !m.hasOld("rez\\new.txt") && m.hasOld("rez\\new.txt.bak"), "versions of the name alone");
}

static void damaged(const fs::path& dir) {
    GameData none;
    std::string err;
    const ModFolderFiles m(none, dir);
    Bytes b;
    bool mod = false;
    check(!m.has("unit\\\xB0\xA1.lof"), "a name that is no UTF-8 does not throw");
    check(!m.read("unit\\\xC0\xFF.lof", b, mod, err) && !mod, "and is no file of the mod");
    // One frame of 0 x 0 in a picture of 65535 x 65535.
    GameFilePicture p;
    check(!gameFilePicture(none, "a.grp", {1, 0, 255, 255, 255, 255, 0, 0, 0, 0, 0, 0, 0, 0}, 0, 0, p, err) && p.picture.empty(), "a .grp of 65535 x 65535 is refused");
    check(!gameFileReads("arr\\images.tbl", bytes("not a table of strings"), err), "a damaged .tbl", err);
    check(gameFileReads("arr\\images.tbl", {1, 0, 4, 0, 'a', 0}, err), "a .tbl of one string", err);
    check(!gameFileReads("scripts\\iscript.bin", bytes("not scripts"), err), "a damaged iscript.bin", err);
    check(gameFileReads("game\\other.bin", bytes("x"), err), "another file is not looked at");
}

static void overlays() {
    OverlayFile o;
    std::string err;
    o.points = 2, o.frames = {{{1, -2}, {-128, 127}}, {{0, 0}, {5, 6}}};
    OverlayFile p;
    check(p.read(o.write(), err) && p == o, "an overlay file and back");
    check(!p.read(bytes("abc"), err) && !p.read({2, 0, 0, 0, 1, 0, 0, 0, 16, 0, 0, 0, 200, 0, 0, 0, 1, 1}, err), "a damaged one is refused");
    check(gameFileKind("unit\\terran\\scv.LOO") == GameFileKind::Overlay && gameFileKind("a.log2") == GameFileKind::Other && gameFileKind("x.DDS.grp") == GameFileKind::Picture, "the kinds");
}

static void pictures(const GameData& game) {
    std::string err;
    for (const char* n : {"SD\\game\\observer\\nconsole_APMbox.dds", "Carbot\\glue\\palzd\\pepopup.DDS"}) {
        Bytes b, made;
        GameFilePicture p, q;
        check(game.readFile(n, b, err) && gameFilePicture(game, n, b, 0, 0, p, err) && pictureAsFile(n, b, p.picture, made) && gameFilePicture(game, n, made, 0, 0, q, err) &&
                  q.picture.width == p.picture.width && q.picture.height == p.picture.height && made.size() <= b.size() + b.size() / 2, std::string("a picture into ") + n, err);
    }
}

static void ofGame(const GameData& game, const fs::path& dir, bool all) {
    std::string err;
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<std::string> names = game.listFiles();
    const auto list = ModFolderFiles(game, dir).list(names);
    std::printf("     %zu names, %zu in the list, %.1f s\n", names.size(), list.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    check(list.size() > 50000, "the game's files");
    std::map<std::string, std::pair<int, int>> done;  // by ending: shown, and not
    std::map<std::string, std::string> firstBad;
    int same = 0, exact = 0, overlayFiles = 0;
    for (const auto& e : list) {
        const GameFileKind k = gameFileKind(e.name);
        Bytes b;
        if (k == GameFileKind::Overlay) {
            OverlayFile o, again;  // (some files have one list for more than one frame: ours is longer)
            ++overlayFiles;
            if (game.readFile(e.name, b, err) && o.read(b, err) && again.read(o.write(), err) && again == o) ++same, exact += o.write() == b;
            else std::printf("     %s: %s\n", e.name.c_str(), err.c_str());
        }
        if (k != GameFileKind::Picture) continue;
        const std::string ext = e.name.substr(e.name.find_last_of('.'));
        auto& [good, not_] = done[ext];
        if (!all && good + not_ >= 12) continue;
        GameFilePicture p;
        if (e.name.find("mainSD") != std::string::npos && !all) continue;
        const bool ok = game.readFile(e.name, b, err) && gameFilePicture(game, e.name, b, 0, 0, p, err);
        ++(ok ? good : not_);
        if (!ok && firstBad[ext].size() < 400) firstBad[ext] += e.name + " (" + err + "); ";
    }
    check(same == overlayFiles && exact > 90, "every overlay file writes back", std::to_string(exact) + " with the same bytes, " + std::to_string(same) + " of " + std::to_string(overlayFiles));
    for (const auto& [ext, n] : done) {
        std::printf("     %s: %d shown, %d not  %s\n", ext.c_str(), n.first, n.second, firstBad[ext].c_str());
        check(n.first > 0 && n.second <= 4, "pictures of " + ext);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: mod_files_test <new folder> [<StarCraft folder> [all]]"), 2;
    folder(argv[1]);
    overlays();
    damaged(argv[1]);
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) pictures(game), ofGame(game, argv[1], argc > 3);
        else check(false, "the game", err);
    }
    std::printf("%s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
