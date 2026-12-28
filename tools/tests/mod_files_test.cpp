// The files of the game with a mod's on top (stardraft/mod_files.h).
// mod_files_test <new folder> [<StarCraft folder> [all]]   (all: every picture of the game too)
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/terrain.h"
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
    check(m.restore("unit\\terran\\marine.grp", err) && m.read("unit\\terran\\marine.grp", b, mod, err) && b == bytes("two") && filesIn(dir / ".stardraft") == 2, "and back", err);
    check(m.reset("unit\\terran\\marine.grp", err) && !m.has("unit\\terran\\marine.grp") && filesIn(dir / ".stardraft") == 3, "reset: out of the mod, and kept", err);
    check(m.restore("unit\\terran\\marine.grp", err) && m.read("unit\\terran\\marine.grp", b, mod, err) && b == bytes("two"), "back after reset", err);
    check(m.write("rez\\new.txt", bytes("a"), err) && fs::exists(dir / "rez" / "new.txt"), "a new folder", err);
    for (const char* n : {"..\\out.txt", "a\\..\\..\\out.txt", ".stardraft\\maps.json", "C:\\out.txt", "", "a\\\\b"}) check(!m.write(n, bytes("a"), err), std::string("refused: ") + n);
    // Two names of which one starts as the other: each has its own versions.
    // Many changes: the first version and the last ones stay, and one of each day before.
    {
        const std::string n = "arr\\many.txt";
        const fs::path olds = dir / ".stardraft" / "old" / "files" / "arr";
        const auto all = [&] {
            std::string s;
            for (int k = 1; k < 200; ++k)
                if (std::ifstream in(olds / ("many.txt." + std::to_string(k)), std::ios::binary); in) s += " " + std::to_string(k) + ":" + std::string(std::istreambuf_iterator<char>(in), {});
            return s;
        };
        bool ok = m.write(n, bytes("0"), err);
        for (int k = 1; k <= 30; ++k) ok = ok && m.write(n, bytes(std::to_string(k)), err);
        check(ok && all() == " 1:0 26:25 27:26 28:27 29:28 30:29" , "thirty changes", err + all());
        for (int k = 31; k <= 60; ++k) {  // (one a day)
            ok = ok && m.write(n, bytes(std::to_string(k)), err);
            std::error_code ec;
            fs::last_write_time(olds / ("many.txt." + std::to_string(k)), fs::file_time_type::clock::now() - std::chrono::hours(24 * (100 - k)), ec);
        }
        check(ok && all() == " 1:0 47:46 48:47 49:48 50:49 51:50 52:51 53:52 54:53 55:54 56:55 57:56 58:57 59:58 60:59", "a change on each day", err + all());
        check(m.restore(n, err) && m.read(n, b, mod, err) && b == bytes("59") && m.restore(n, err) && m.read(n, b, mod, err) && b == bytes("60"), "Previous version is the last one", err);
        // Previous version of the first change: that version still never goes.
        const std::string one = "arr\\one.txt";
        ok = m.write(one, bytes("theirs"), err) && m.write(one, bytes("a"), err) && m.restore(one, err) && m.read(one, b, mod, err) && b == bytes("theirs");
        ok = ok && m.restore(one, err) && m.read(one, b, mod, err) && b == bytes("a") && m.restore(one, err);
        for (int k = 0; k < 20; ++k) ok = ok && m.write(one, bytes(std::to_string(k)), err);
        std::ifstream in(olds / "one.txt.1", std::ios::binary);
        check(ok && std::string(std::istreambuf_iterator<char>(in), {}) == "theirs", "the version before the first change stays", err);
        ok = m.change({{one, bytes("x")}, {n, {}}}, err);
        check(ok && !m.has(n) && m.restore(n, err) && m.read(n, b, mod, err) && b == bytes("60") && m.reset(n, err) && m.reset(one, err), "several files", err);
    }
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

// The game's campaigns in a mod (stardraft/mod_campaign.h).
static void story() {
    Bytes f = bytes("</COMMENT x>\r\n</SCREENLEFT>\r\nONE\r\n\r\nmore\r\n</PAGE>\r\n\r\n</TEXTBOX>\r\n</PAGE>\r\n</TEXTBOX>\r\n\"TWO\"\r\n</PAGE>\r\n");
    auto p = storyPages(f);
    check(p.size() == 3 && p[0] == "ONE\n\nmore" && p[1].empty() && p[2] == "\"TWO\"", "a story text's pages");
    const Bytes was = f;
    check(storySetPage(f, 0, p[0]) && storySetPage(f, 1, "") && f == was, "the same text: the same bytes");
    check(storySetPage(f, 1, "new\nline") && storySetPage(f, 0, "") && storyPages(f) == std::vector<std::string>{"", "new\nline", "\"TWO\""} && !storySetPage(f, 3, "x"), "a page's new text");
    check(storySetPage(f, 0, "ONE\n\nmore") && storySetPage(f, 1, "") && storyPages(f) == p, "and back");
    check(campaignMapPath("m/campaign/Terran/Terran01/StarEdit/Scenario.CHK") && !campaignMapPath("m/scenario.chk") && !campaignMapPath("staredit/other.chk"), "a mission's map by its path");
}
static void campaigns(const GameData& game, const fs::path& dir) {
    std::string err;
    fs::create_directories(dir);
    const ModFolderFiles m(game, dir);
    const auto t0 = std::chrono::steady_clock::now();
    auto l = campaignMissions(game, m);
    std::printf("     %zu missions, %.2f s\n", l.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    size_t maps = 0, named = 0, same = 0, own = 0, texts = 0;
    for (const auto& c : l) {
        Bytes b;
        bool mod = false;
        if (!c.map.empty()) ++maps, own += campaignRead(game, m, c.map, b, mod, err) && !mod && b.size() > 1000;
        named += !c.name.empty();
        ++texts;
        Bytes f;
        if (campaignRead(game, m, c.texts, f, mod, err)) {
            const Bytes was = f;
            const auto p = storyPages(f);
            for (size_t k = 0; k < p.size(); ++k) storySetPage(f, k, p[k]);
            same += f == was && !p.empty();
        }
        if (c.map.empty() ? c.pages.empty() : c.name.empty()) std::printf("     %s: no text\n", c.texts.c_str());
    }
    check(l.size() == 67 && maps == 64 && own == 64, "every mission has a map in the game", std::to_string(own) + " of " + std::to_string(maps));
    check(named == 64 && same == texts, "every mission has a name, and its text writes back the same", std::to_string(named) + ", " + std::to_string(same));
    check(l[1].name == "WASTELAND" && l[1].number == "1" && l[0].name == "BOOT CAMP" && l[0].pages.size() == 5 && l[0].pages[3].empty() && l[0].stories.size() == 2 && l[1].stories.size() == 1, "the first missions", l[1].name);
    // A text: the file for HD and the one for SD, whose pages are longer.
    check(campaignSetPage(game, m, l[0].texts, 4, "\"MINE\"\n\nHere", err) && campaignSetPage(game, m, l[0].texts, 2, "Second page.", err), "a changed story", err);
    Bytes sd, hd;
    bool mod = false;
    check(m.read("rez\\estt0t.txt", sd, mod, err) && mod && m.read("rez\\estt0t_hd.txt", hd, mod, err) && mod, "both files are in the mod", err);
    const auto sp = storyPages(sd), hp = storyPages(hd);
    check(sp.size() == 2 && hp.size() == 5 && sp[1] == "\"MINE\"\n\nHere" && hp[4] == sp[1] && hp[2] == "Second page." && sp[0].ends_with("Second page.") && sp[0].starts_with(hp[0]), "and both have it");
    check(!campaignSetPage(game, m, l[0].texts, 0, "a\n </PAGE>", err), "a line that is a tag is refused", err);
    l = campaignMissions(game, m);
    check(l[0].name == "MINE" && l[0].modTexts && !l[0].modMap && !l[1].modTexts, "the list has the mod's name");
    // A page for SD with words of its own stays, and so do all when a page for HD is a new one.
    {
        auto s = campaignStories(game, m, l[0].texts);
        MissionStory own(s[1].bytes), added(s[0].bytes);
        check(own.setText(0, "SD only", err) && campaignSetStory(m, s[1], own.bytes(), err) && campaignSetPage(game, m, l[0].texts, 0, "HD only", err) && storyPages(campaignStories(game, m, l[0].texts)[1].bytes)[0] == "SD only", "a text for SD of the user's stays", err);
        s = campaignStories(game, m, l[0].texts), added = MissionStory(s[0].bytes);
        check(added.add(4, err) && campaignSetStory(m, s[0], added.bytes(), err) && campaignSetPage(game, m, l[0].texts, 5, "A sixth page", err) && campaignStories(game, m, l[0].texts)[1].bytes == s[1].bytes, "and a new page for HD is not in it", err);
    }
    check(campaignResetTexts(m, l[0].texts, err) && !m.has("rez\\estt0t.txt") && !m.has("rez\\estt0t_hd.txt"), "the game's text again", err);
    {
        check(campaignSetPage(game, m, l[0].texts, 4, "\"MINE\"", err) && m.has("rez\\estt0t.txt") && m.has("rez\\estt0t_hd.txt"), "a change puts both files into the mod", err);
        auto s = campaignStories(game, m, l[0].texts);
        check(s[0].old && campaignStoryBack(m, s[0], err) && !m.has("rez\\estt0t.txt") && !m.has("rez\\estt0t_hd.txt"), "Previous version takes both out", err);
        s = campaignStories(game, m, l[0].texts);
        check(s[0].old && campaignStoryBack(m, s[0], err) && m.has("rez\\estt0t.txt") && m.has("rez\\estt0t_hd.txt") && campaignResetTexts(m, l[0].texts, err), "and puts them back", err);
    }
    // Each page written again as it is: the SD file has the same words on the same pages.
    const auto words = [](const std::string& t) {
        std::string w;
        for (char c : t)
            if (std::isalnum(static_cast<unsigned char>(c))) w += c;
        return w;
    };
    std::string differs;
    l = campaignMissions(game, m);
    for (const auto& c : l) {
        Bytes before, after;
        campaignRead(game, m, c.texts, before, mod, err);
        for (size_t k = 0; k < c.pages.size(); ++k)
            if (!c.pages[k].empty()) campaignSetPage(game, m, c.texts, k, c.pages[k], err);
        campaignRead(game, m, c.texts, after, mod, err);
        const auto a = storyPages(before), b = storyPages(after);
        for (size_t k = 0; k < a.size(); ++k)
            if (words(a[k]) != words(b[k])) differs += c.texts + " page " + std::to_string(k) + "; ";
        campaignResetTexts(m, c.texts, err);
    }
    std::printf("     SD pages that differ: %s\n", differs.c_str());
    check(std::count(differs.begin(), differs.end(), ';') <= 1, "the pages for HD and SD belong together");
    {   // A new name goes into the intro's files and the menu (SCR-359); the map as a file for the loader (SCR-361).
        const auto at = [&](const std::vector<CampaignMission>& v) { return *std::find_if(v.begin(), v.end(), [](const auto& c) { return c.number == "1" && c.campaign == 0; }); };
        const CampaignMission was = at(campaignMissions(game, m));
        check(campaignRename(game, m, was, "New home", err), "a mission's new name", err);
        const CampaignMission now = at(campaignMissions(game, m));
        const auto files = campaignStories(game, m, was.texts);
        bool both = !files.empty();
        for (const auto& f : files) both = both && storyPages(f.bytes).back().find("New home") != std::string::npos;
        check(now.name == "New home" && both && now.pages.size() == was.pages.size() && now.pages.back().size() - now.name.size() == was.pages.back().size() - was.name.size(), "in the files for HD and SD, and no other text changes", now.name);
        check(campaignMenuText(game, m, was.menuText).find("New home") != std::string::npos, "and in the menu", campaignMenuText(game, m, was.menuText));
        campaignResetTexts(m, was.texts, err);
        fs::remove(dir / "rez" / "gluHist.json");
        {
            const auto v = campaignMissions(game, m);
            const auto e = std::find_if(v.begin(), v.end(), [](const auto& c) { return c.kind == CampaignMission::Kind::Epilogue; });
            std::string why;
            check(e != v.end() && !campaignRename(game, m, *e, "The end", why) && !m.has(e->texts), "an epilogue has no name to change", why);
            check(campaignSetPage(game, m, was.texts, 0, was.pages[0] + "\nx", err) && campaignRename(game, m, was, "Neu", err, "deDE") && !m.has("rez\\gluHist.json"), "a name for one language is not in the menu of all", err);
            campaignResetTexts(m, was.texts, err, "deDE"), campaignResetTexts(m, was.texts, err);
        }
        fs::path packed;
        Bytes a, b;
        check(campaignPackMap(game, m, was.map, dir.parent_path() / "packed", packed, err) && campaignRead(game, m, was.map, a, mod, err) && readMapChk(packed, b, err) && a == b, "a mission's map as a map file", err);
    }
    // The mod's own mission list: its order, its changes, and what the plugin does not read.
    const std::string ini = "# mine\r\n[expzerg]\r\n  cinematic = 12, 32, 6\r\nmap = 57, 32, terran\r\n# between\r\nhidden = 58, 0x21, zerg\r\n[zerg]\r\n";
    const auto listed = [&] {
        Bytes b;
        m.read(campaignListFile, b, mod, err);
        return std::string(b.begin(), b.end());
    };
    const size_t all = l.size();
    m.write(campaignListFile, bytes(ini), err);
    std::string problem;
    l = campaignMissions(game, m, &problem);
    using K = CampaignMission::Kind;
    check(problem.empty() && l.size() == all + 1 && l[0].kind == K::Cinematic && l[0].cinematic == 6 && l[0].campaign == 5 && l[1].map == "campaign\\expprotoss\\protoss01\\staredit\\scenario.chk" && l[1].race == 1 &&
              l[1].number == "1" && l[2].hidden && l[2].race == 0 && l[3].campaign == 6 && l[3].at.line < 0, "the mod's own mission list", problem);
    check(campaignListMove(m, l[2].at, -1, err) && listed().find("hidden = 58, 0x21, zerg\r\n# between\r\nmap = 57") != std::string::npos, "a move keeps the comments", err + listed());
    check(!campaignListMove(m, l[0].at, -1, err), "and stays in its campaign");
    check(l[2].at.line == 3 && campaignListHide(m, l[2].at, false, err) && campaignListRace(m, l[2].at, 2, err) && listed().find("\nmap = 58, 0x21, protoss\r\n") != std::string::npos, "shown, and its race", err + listed());
    check(campaignListHide(m, l[0].at, true, err) && listed().find("\n  hidden_cinematic = 12, 32, 6\r\n") != std::string::npos, "a hidden cinematic", err + listed());
    CampaignListLine gone{1, "map = 1, 2"};
    m.write(campaignListFile, bytes("; new\r\n" + listed()), err);
    check(!campaignListHide(m, l[2].at, true, err) && listed().find("hidden = 58") == std::string::npos, "a list that changed since", err + listed());
    m.write(campaignListFile, bytes("[zerg]\r\nmap = 1, 2, zerg\r\nmap = 3, 4, zerg"), err);
    CampaignListLine end{2, "map = 3, 4, zerg"};
    check(campaignListMove(m, end, -1, err) && end.line == 1 && listed() == "[zerg]\r\nmap = 3, 4, zerg\r\nmap = 1, 2, zerg", "a move of the last line", err + listed());
    m.write(campaignListFile, bytes("[zerg]\nmap = 1, 2\n"), err);
    l = campaignMissions(game, m, &problem);
    check(problem.rfind("Line 2", 0) == 0 && l.size() == all && !campaignListHide(m, gone, true, err), "a list that the plugin does not read", problem);
    m.reset(campaignListFile, err);
    // The game's own order as a list. Missions leave it, come back, and are added.
    check(campaignListCreate(m, err) && !campaignListCreate(m, err), "a list with the game's order", err);
    const std::string first = listed();
    l = campaignMissions(game, m, &problem);
    const auto inList = [&] { return std::count_if(l.begin(), l.end(), [](const auto& c) { return c.at.line >= 0; }); };
    check(problem.empty() && inList() == 64 + 15 && !campaignRoom(l) && campaignMenuText(game, m, 2) == "1. Wasteland" && l[0].menuText == 1 && l[0].id == 1 && l[0].gameMap, "it has all missions and cinematics", problem + std::to_string(inList()));
    check(std::all_of(l.begin(), l.end(), [&](const auto& c) { return c.at.line < 0 || c.kind == K::Cinematic || c.home == 0; }) && std::count_if(l.begin(), l.end(), [](const auto& c) { return c.at.line >= 0 && !c.menuText; }) == 6, "also the hidden ones with no name");
    CampaignListLine added;
    check(!campaignAddMission(game, m, l, 0, "Mine", {}, added, err) && !m.has("arr\\mapdata.dat") && !m.has("rez\\gluHist.json") && listed() == first, "no number is free, and the mod has no extended files for a new one", err);
    {
        // A change that fails leaves the mod as it was: a list that changed since, and a file that cannot be written.
        const ModFolderFiles in(game, dir / "failed");
        check(campaignListCreate(in, err), "a list", err);
        auto was = campaignMissions(game, in);
        check(campaignListRemove(in, was[1].at, err), "with a free number", err);
        was = campaignMissions(game, in);
        const auto files = [&] { return std::count_if(fs::recursive_directory_iterator(dir / "failed"), fs::recursive_directory_iterator(), [](const auto& f) { return f.is_regular_file() && f.path().generic_string().find("/.stardraft/") == std::string::npos; }); };
        const auto before = files();
        check(!campaignAddMission(game, in, was, 0, "None", {3, "map = 1, 1, zerg"}, added, err) && files() == before, "no part of a mission after a line that is gone", std::to_string(files()));
        const fs::path list = in.file(campaignListFile);
        fs::permissions(list, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
        const bool made = campaignAddMission(game, in, was, 0, "None", {}, added, err);
        fs::permissions(list, fs::perms::owner_write, fs::perm_options::add);
        check(made || files() == before, "no part of a mission when the list cannot be written", std::to_string(files()));
        std::printf("      (read-only list: %s)\n", made ? "written" : err.c_str());
    }
    check(campaignListRemove(m, l[1].at, err) && !campaignListRemove(m, l[1].at, err), "a mission leaves the list", err);
    l = campaignMissions(game, m, &problem);
    const auto wasteland = std::find_if(l.begin(), l.end(), [](const auto& c) { return c.id == 2; });
    check(inList() == 64 + 14 && campaignRoom(l) && wasteland->campaign == 6 && wasteland->map == "campaign\\terran\\terran01\\staredit\\scenario.chk", "and is not in it");
    check(campaignListAgain(m, l, *wasteland, 0, l[0].at, added, err) && listed() == first, "and back at its place, with its name", err + listed());
    l = campaignMissions(game, m, &problem);
    check(campaignListRemove(m, l[1].at, err) && campaignAddMission(game, m, l = campaignMissions(game, m), 5, "My Own", {}, added, err), "a new mission takes its number", err);
    l = campaignMissions(game, m, &problem);
    const auto mine = std::find_if(l.begin(), l.end(), [&](const auto& c) { return c.at.line == added.line; });
    check(mine != l.end() && problem.empty() && mine->campaign == 5 && mine->id == 2 && mine->name == "My Own" && mine->pages.size() == 1 && mine->modMap && mine->race == 0 && campaignMenuText(game, m, mine->menuText) == "My Own" && !m.has("arr\\mapdata.dat"),
          "with a map, a text and a name", problem);
    Bytes made;
    uint16_t mw = 0, mh = 0;
    check(campaignRead(game, m, mine->map, made, mod, err) && readDimensions(Chk::parse(made), mw, mh) && mw == 128 && mh == 128, "its map opens", err);
    check(storyPages(campaignStories(game, m, mine->texts)[0].bytes) == std::vector<std::string>{"\"My Own\""}, "its text is one page");
    const std::string oldMap = mine->map, withMine = listed();
    const int ownName = mine->menuText;
    check(campaignListRemove(m, mine->at, err), "it leaves the list too", err);
    l = campaignMissions(game, m, &problem);
    const auto outOf = [&] { return std::find_if(l.begin(), l.end(), [](const auto& c) { return c.id == 2; }); };
    check(outOf()->campaign == 6 && outOf()->home == 5 && outOf()->menuText == ownName && outOf()->modFiles && campaignFreeMenuText(l) != ownName, "and keeps its campaign and its name", listed());
    check(campaignListAgain(m, l, *outOf(), outOf()->home, {}, added, err) && listed() == withMine && campaignListRemove(m, added, err), "with which it comes back", err + listed());
    l = campaignMissions(game, m, &problem);
    // A number whose files the mod has changed is not free: the new mission takes another one, with a folder of its own when that one has no text of its own.
    check(!campaignRoom(l) && !campaignAddMission(game, m, l, 0, "Second", l[0].at, added, err) && !m.has("campaign\\custom\\mission01\\staredit\\scenario.chk"), "a mission with files of the mod does not give its number", err);
    const auto shared = std::find_if(l.begin(), l.end(), [](const auto& c) { return c.id == 53; });  // (Zerg 4b of Brood War: one text for six maps)
    check(campaignListRemove(m, shared->at, err) && (l = campaignMissions(game, m, &problem), campaignRoom(l)), "a mission that shares its text leaves", err);
    check(campaignAddMission(game, m, l, 0, "Second", l[0].at, added, err) && listed().find(", 53, ") != std::string::npos, "a new mission with its number", err + listed());
    l = campaignMissions(game, m, &problem);
    Bytes stays;
    check(l[1].name == "Second" && l[1].at.line == added.line && l[1].map == "campaign\\custom\\mission01\\staredit\\scenario.chk" && !l[1].gameMap && l[1].texts == "campaign\\custom\\mission01\\rez\\pre_mission.txt" && m.read(oldMap, stays, mod, err) && stays == made && m.has("rez\\estt01.txt"),
          "gets a folder of its own", l[1].map + " " + l[1].texts);
    check(m.strings("arr\\mapdata.tbl").size() == 66 && l[2].map == "campaign\\terran\\terran02\\staredit\\scenario.chk", "and the others keep theirs");
    check(campaignSetMenuText(m, l[1].menuText, "Renamed", err) && campaignMenuText(game, m, l[1].menuText) == "Renamed" && !campaignSetMenuText(m, 0, "x", err) && !campaignSetMenuText(m, 3, " ", err), "another name in the menu", err);
    check(campaignListClear(m, 2, err) && (l = campaignMissions(game, m, &problem), problem.empty()) && std::none_of(l.begin(), l.end(), [](const auto& c) { return c.campaign == 2; }) && campaignAddMission(game, m, l, 2, "Alone", {}, added, err), "an empty campaign gets a mission", err + problem);
    l = campaignMissions(game, m, &problem);
    check(std::count_if(l.begin(), l.end(), [](const auto& c) { return c.campaign == 2 && c.name == "Alone"; }) == 1, "in its section", listed());
    for (const char* odd : {"", "[zerg]", "[zerg]\nmap = 1, 2, zerg", "# x\r\n[zerg]\r\nmap = 1, 2, zerg\r\nmap = 0, 0, zerg\r\nmap = 3, 3, zerg\r\n"}) {  // (0 ends the list: a new mission goes before it)
        m.write(campaignListFile, bytes(odd), err);
        const bool in = campaignListInsert(m, {1, 9, 5, 0}, {}, added, err) && campaignListInsert(m, {0, 10, 6, 1}, {}, added, err);
        l = campaignMissions(game, m, &problem);
        check(in && problem.empty() && std::count_if(l.begin(), l.end(), [](const auto& c) { return c.at.line >= 0 && ((c.id == 9 && c.campaign == 1) || (c.id == 10 && c.campaign == 0)); }) == 2, "missions into an odd list", err + problem + listed());
    }
    for (const std::string& f : {std::string(campaignListFile), oldMap, l[1].map, std::string("arr\\mapdata.dat"), std::string("arr\\mapdata.tbl"), std::string("rez\\gluHist.json"), std::string("rez\\estt01.txt"), std::string("rez\\estt01_hd.txt")})
        if (m.has(f)) m.reset(f, err);
    l = campaignMissions(game, m);
    // A mapdata.dat with more missions than the game's: as it is, and in the extended format (also with 2 bytes a value).
    Bytes longer, names;
    m.read("arr\\mapdata.dat", longer, mod, err), m.read("arr\\mapdata.tbl", names, mod, err);
    const auto le = [](Bytes& b, uint32_t v, int size) {
        for (int k = 0; k < size; ++k) b.push_back(uint8_t(v >> (8 * k)));
    };
    for (int kind = 0; kind < 3; ++kind) {
        const int width = kind == 2 ? 2 : 4;
        Bytes more;
        if (kind) more = {'D', 'a', 't', '+'}, le(more, 1, 2), le(more, 1, 2), le(more, 67, 4), le(more, 1, 4), le(more, 0, 2), le(more, width == 2 ? 1 : 2, 2), le(more, 28, 4), le(more, 67 * width, 4);
        for (size_t k = 0; k < longer.size(); k += 4) le(more, uint32_t(longer[k] | longer[k + 1] << 8), width);
        le(more, 0, width), le(more, 0, width);
        m.write("arr\\mapdata.dat", more, err), m.write("arr\\mapdata.tbl", names, err);
        check(campaignSetFolder(m, 66, "campaign\\expzerg\\extra", err) && !campaignSetFolder(m, 67, "campaign\\no", err), "the folder of an added mission", err);
        m.write("campaign\\expzerg\\extra\\rez\\pre_mission.txt", bytes("</SCREENLEFT>\n\"EXTRA\"\n</PAGE>\n"), err);
        const auto now = campaignMissions(game, m, &problem);
        check(problem.empty() && now.size() == l.size() + 1 && now.back().id == 66 && now.back().campaign == 6 && now.back().home == 5 && now.back().name == "EXTRA" && now[1].map == l[1].map, "a longer mapdata.dat", problem + std::to_string(now.size()));
        m.write(campaignListFile, bytes("[zerg]\nmap = 2, 66, zerg\n"), err);
        const auto listedNow = campaignMissions(game, m, &problem);
        const auto extra = std::find_if(listedNow.begin(), listedNow.end(), [](const auto& c) { return c.id == 66; });
        check(problem.empty() && extra != listedNow.end() && extra->at.line == 1 && extra->name == "EXTRA" && extra->number == "1", "in the mod's list", problem);
        CampaignListLine line;
        check(campaignListRemove(m, extra->at, err) && campaignAddMission(game, m, campaignMissions(game, m), 5, "More", {}, line, err), "and a new mission", err);
        m.reset(campaignListFile, err);
    }
    m.write("arr\\mapdata.dat", bytes("short"), err);
    campaignMissions(game, m, &problem);
    check(!problem.empty(), "a mapdata.dat of another format says so");
    for (const std::string& f : {std::string("arr\\mapdata.dat"), std::string("arr\\mapdata.tbl"), std::string("rez\\gluHist.json")})
        if (m.has(f)) m.reset(f, err);
    for (const auto& c : campaignMissions(game, m)) {
        if (c.modMap) campaignResetMap(m, c.map, err);
        if (c.modTexts) campaignResetTexts(m, c.texts, err);
    }
    l = campaignMissions(game, m, &problem);
    // A mod with a text for SD only: it is the mission's, and a change goes into both files.
    m.write("rez\\estt05.txt", bytes("</SCREENLEFT>\nOLD\n</PAGE>\n</SCREENLEFT>\n\"MOD\"\n</PAGE>\n"), err);
    l = campaignMissions(game, m);
    check(l[5].name == "MOD" && l[5].pages.size() == 2 && campaignSetPage(game, m, l[5].texts, 0, "NEW", err) && m.has("rez\\estt05_hd.txt"), "a mod with a text for SD only", l[5].name);
    l = campaignMissions(game, m);
    check(l[5].pages == std::vector<std::string>{"NEW", "\"MOD\""} && campaignSetPage(game, m, l[5].texts, 1, "\"TWO\"", err) && campaignRead(game, m, l[5].texts, sd, mod, err) && storyPages(sd) == std::vector<std::string>{"NEW", "\"TWO\""}, "and its next change");
    campaignResetTexts(m, l[5].texts, err);
    // A map with a sound, then one with none.
    Bytes chk;
    campaignRead(game, m, l[5].map, chk, mod, err);
    const fs::path scx = dir / "mine.scx", raw = dir / "mine.chk";
    check(writeMap(scx, chk, {{"staredit\\wav\\a.wav", bytes("sound")}, {"other.txt", bytes("x")}, {"staredit\\wav\\\xB0\xA1.wav", bytes("k")}, {"sound\\b.wav", bytes("b")}}, err), "a map with a sound", err);
    std::ofstream(raw, std::ios::binary).write(reinterpret_cast<const char*>(chk.data()), long(chk.size()));
    int sounds = 0, left = 0;
    const std::string wav = l[1].map.substr(0, l[1].map.size() - 12) + "wav\\a.wav";
    Bytes now;
    check(campaignReplaceMap(m, l[1].map, scx, sounds, left, err) && sounds == 1 && left == 2 && m.has(wav) && campaignRead(game, m, l[1].map, now, mod, err) && mod && now == chk, "a map in a mission's place, with its sound", err);
    check(campaignReplaceMap(m, l[1].map, raw, sounds, left, err) && sounds == 0 && !m.has(wav) && m.has(l[1].map), "a .chk there: the sound of the one before goes", err);
    check(!campaignReplaceMap(m, l[1].map, dir / "none.scx", sounds, left, err) && m.has(l[1].map), "no such file: the mod's map stays", err);
    {  // Undo of more than one file (SCR-360): all as they were, and again; another change of one of them: refused, and nothing changes.
        ModFileRecord r(m.folder());
        Bytes was, is;
        m.read(l[1].map, was, mod, err);
        m.write("rez\\mine.txt", bytes("before"), err);
        {
            const ModFileRecord::Scope scope(r);
            campaignReplaceMap(m, l[1].map, scx, sounds, left, err), campaignReplaceMap(m, l[2].map, scx, sounds, left, err), m.write("rez\\mine.txt", bytes("one"), err), m.write("rez\\mine.txt", bytes("two"), err);
            m.write("rez\\gone.txt", bytes("x"), err), m.reset("rez\\gone.txt", err);
        }
        m.write("rez\\other.txt", bytes("x"), err);
        const auto step = r.changes();
        const auto text = [&] { return m.read("rez\\mine.txt", is, mod, err) ? std::string(is.begin(), is.end()) : ""; };
        check(step.size() == 4 && text() == "two" && m.has(wav) && m.has(l[2].map), "the files of a step: two maps, a sound or two and a text", std::to_string(step.size()));
        check(m.undo(step, false, err) && text() == "before" && !m.has(wav) && !m.has(l[2].map) && m.read(l[1].map, is, mod, err) && is == was && m.has("rez\\other.txt"), "Undo of all of them", err);
        check(m.undo(step, true, err) && text() == "two" && m.has(wav) && m.has(l[2].map), "Redo", err);
        m.write("rez\\mine.txt", bytes("three"), err);
        check(!m.undo(step, false, err) && text() == "three" && m.has(wav) && m.has(l[2].map), "a later change of a file: refused", err);
        m.reset("rez\\mine.txt", err), m.reset("rez\\other.txt", err), campaignResetMap(m, l[2].map, err), err.clear();
    }
    std::ofstream(dir / "bad.chk") << "nothing";
    check(!campaignReplaceMap(m, l[1].map, dir / "bad.chk", sounds, left, err) && campaignRead(game, m, l[1].map, now, mod, err) && now == chk, "no map: refused", err);
    check(campaignResetMap(m, l[1].map, err) && !m.has(l[1].map), "the game's map again", err);
    // The mod's file for English comes before the plain one, so a change goes there.
    m.write("locales\\enUS\\Assets\\" + l[1].map, chk, err);
    check(campaignPlace(m, l[1].map).starts_with("locales") && campaignReplaceMap(m, l[1].map, raw, sounds, left, err) && !m.has(l[1].map), "a mod with files for English");
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: mod_files_test <new folder> [<StarCraft folder> [all]]"), 2;
    folder(argv[1]);
    overlays();
    damaged(argv[1]);
    story();
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) pictures(game), campaigns(game, fs::path(argv[1]) / "camp"), ofGame(game, argv[1], argc > 3);
        else check(false, "the game", err);
    }
    std::printf("%s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
