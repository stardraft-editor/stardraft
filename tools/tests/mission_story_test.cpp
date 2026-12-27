// The story texts before a mission (stardraft/mission_story.h), and their pictures in a mod.
// mission_story_test <new folder> [<StarCraft folder> [<a mod's folder> ...]]
// With the game's folder and mods' folders: each story text there is read, and written back the same.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "stardraft/game_data.h"
#include "stardraft/mission_story.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_files.h"
#include "stardraft/portraits.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() ? "" : (": " + more).c_str());
    bad += !ok;
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static std::string str(const Bytes& b) { return std::string(b.begin(), b.end()); }
static std::string show(const StorySetting& s) { return s.name + (s.value.empty() ? "" : "=" + s.value) + (s.own ? "" : " (before)"); }

static const std::string kText =
    "</COMMENT a story>\r\n\r\n</FADESPEED 100>\r\n</COMMENT ####>\r\n</DISPLAYTIME 5000>\r\n</BACKGROUND glue\\one\\A.pcx>\r\n</FONTCOLOR glue\\one\\tfont.pcx>\r\n\r\n</SCREENLOWERLEFT>\r\n\"ONE\"\r\n\r\nHere\r\n</PAGE>\r\n"
    "\r\n</COMMENT two>\r\n  </BACKGROUND glue\\two\\B.pcx>  \r\n</SHAKE 3>\r\n</BROKEN\r\nThe second page.\r\n</PAGE>\r\n"
    "\r\n</DISPLAYTIME 0>\r\n</VIDEO v\\one.webm>\r\n</SOUND s\\one.wav>\r\n</TEXTBOX>\r\n</PAGE>\r\n\r\nthe end\r\n";

static void pages() {
    const MissionStory s(bytes(kText));
    std::string err;
    check(s.pages() == 3 && s.text(0) == "\"ONE\"\n\nHere" && s.text(1) == "The second page." && s.text(2).empty(), "the pages and their texts");
    check(show(s.setting(0, StoryPart::Picture)) == "BACKGROUND=glue\\one\\A.pcx" && show(s.setting(1, StoryPart::Picture)) == "BACKGROUND=glue\\two\\B.pcx" && show(s.setting(2, StoryPart::Picture)) == "VIDEO=v\\one.webm", "a page's picture or video");
    check(show(s.setting(1, StoryPart::Place)) == "SCREENLOWERLEFT (before)" && show(s.setting(2, StoryPart::Fade)) == "FADESPEED=100 (before)" && show(s.setting(1, StoryPart::Time)) == "DISPLAYTIME=5000 (before)", "what a page takes from the ones before it");
    check(s.setting(0, StoryPart::Sound).name.empty() && s.setting(2, StoryPart::Sound).value == "s\\one.wav", "a sound is of its page only");
    check(s.others(0).empty() && s.others(1) == std::vector<std::string>{"</SHAKE 3>", "</BROKEN"}, "commands that are not known");

    MissionStory t = s;
    check(t.set(1, StoryPart::Picture, "BACKGROUND", "glue\\mine\\c.pcx", err), "another picture", err);
    std::string want = kText;
    want.replace(want.find("glue\\two\\B.pcx"), 14, "glue\\mine\\c.pcx");
    check(str(t.bytes()) == want, "changes the value of its line only");
    // The second page takes its time from the first one: it keeps it.
    t = s;
    check(t.set(0, StoryPart::Time, "DISPLAYTIME", "7000", err) && t.setting(0, StoryPart::Time).value == "7000" && show(t.setting(1, StoryPart::Time)) == "DISPLAYTIME=5000", "the pages after it keep their time", err);
    want = kText;
    want.replace(want.find("5000"), 4, "7000"), want.insert(want.find("  </BACKGROUND"), "</DISPLAYTIME 5000>\r\n");
    check(str(t.bytes()) == want, "with a line of its own", str(t.bytes()));
    t = s;
    check(t.set(0, StoryPart::Sound, "SOUND", "s\\two.wav", err) && str(t.bytes()).find("tfont.pcx>\r\n</SOUND s\\two.wav>\r\n\r\n</SCREENLOWERLEFT>") != std::string::npos && t.clearSound(0, err) && t.bytes() == s.bytes(), "a sound added and taken away", err);
    t = s;
    check(t.set(2, StoryPart::Picture, "BACKGROUND", "a.pcx", err) && str(t.bytes()).find("\r\n</BACKGROUND a.pcx>\r\n</SOUND") != std::string::npos, "a picture in place of a video", err);
    check(t.set(2, StoryPart::Place, "SCREENTOP", "", err) && str(t.bytes()).find("</SCREENTOP>\r\n</PAGE>") != std::string::npos, "the place of the text", err);
    t = s;
    for (const auto& [part, name, value] : {std::tuple{StoryPart::Picture, "BACKGROUND", "a>b"}, {StoryPart::Picture, "SOUND", "a"}, {StoryPart::Time, "DISPLAYTIME", "5 s"}, {StoryPart::Place, "SCREENTOP", "x"}, {StoryPart::Picture, "VIDEO", ""}, {StoryPart::Picture, "VIDEO", "a\nb"}})
        check(!t.set(0, part, name, value, err) && t.bytes() == s.bytes(), "refused: " + std::string(name) + " " + (std::string(value) == "a\nb" ? "(two lines)" : value));

    check(t.setText(1, "New\ntext", err) && t.text(1) == "New\ntext" && !t.setText(1, "a\n </PAGE>", err) && t.setText(1, "The second page.", err) && t.bytes() == s.bytes(), "a text and back", err);
    check(t.setText(2, "Words", err) && t.setText(2, "", err) && t.bytes() == s.bytes(), "a text on an empty page and back");
    for (size_t p = 0; p < 3; ++p) check(t.duplicate(p, err) && t.pages() == 4 && t.text(p + 1) == s.text(p) && t.remove(p + 1, err) && t.bytes() == s.bytes(), "page " + std::to_string(p + 1) + " two times, and one deleted", err);
    check(t.add(2, err) && t.pages() == 4 && t.text(3).empty() && show(t.setting(3, StoryPart::Picture)) == std::string("BACKGROUND=") + MissionStory::kBlack && show(t.setting(3, StoryPart::Place)) == "SCREENLOWERLEFT" && t.remove(3, err) && t.bytes() == s.bytes(), "an empty page after a video", err);
    check(t.add(0, err) && show(t.setting(1, StoryPart::Picture)) == "BACKGROUND=glue\\one\\A.pcx" && t.text(2) == s.text(1), "an empty page after a picture", err);

    // Pages that move keep what they show, and the comment at the top stays there.
    t = s;
    const auto look = [](const MissionStory& m, size_t p) {
        std::string o = m.text(p);
        for (int k = 0; k < kStoryParts; ++k) o += "|" + m.setting(p, StoryPart(k)).name + "=" + m.setting(p, StoryPart(k)).value;
        return o;
    };
    check(t.move(2, 0, err) && t.pages() == 3 && t.text(1) == s.text(0) && t.text(2) == s.text(1) && look(t, 1) == look(s, 0) && look(t, 2) == look(s, 1) && t.setting(0, StoryPart::Picture) == s.setting(2, StoryPart::Picture), "the last page first", err);
    check(str(t.bytes()).starts_with("</COMMENT a story>\r\n\r\n") && str(t.bytes()).ends_with("</PAGE>\r\n\r\nthe end\r\n") && str(t.bytes()).find("</BROKEN\r\nThe second") != std::string::npos, "the rest of the file stays");
    t = s;
    check(t.move(0, 2, err) && look(t, 0) == look(s, 1) && look(t, 2) == look(s, 0), "the first page last", err);
    t = s;
    check(t.remove(0, err) && t.pages() == 2 && look(t, 0) == look(s, 1) && look(t, 1) == look(s, 2) && t.remove(0, err) && !t.remove(0, err), "a deleted page, but not the only one", err);

    MissionStory lf(bytes("A page\n</PAGE>\n</BACKGROUND b.pcx>\nmore\n</PAGE>"));
    check(lf.pages() == 2 && lf.move(1, 0, err) && lf.set(1, StoryPart::Time, "DISPLAYTIME", "10", err) && str(lf.bytes()).find('\r') == std::string::npos && lf.text(0) == "more" && lf.text(1) == "A page", "line ends as the file has them, and a file with no last one", err);
    check(show(lf.setting(1, StoryPart::Picture)) == std::string("BACKGROUND=") + MissionStory::kBlack, "a page with no picture does not get another one's");
    check(MissionStory(bytes("")).pages() == 0 && MissionStory(bytes("no page")).pages() == 0, "a text with no page");
    MissionStory none;
    check(none.add(0, err) && none.pages() == 1 && none.setText(0, "x", err) && none.text(0) == "x", "a page in an empty text", str(none.bytes()));
    const std::string bom = "\xEF\xBB\xBFWords\r\n</PAGE>\r\n";
    MissionStory u(bytes(bom));
    check(u.text(0) == "Words" && u.setText(0, "\xED\x95\x9C", err) && str(u.bytes()) == "\xEF\xBB\xBF\xED\x95\x9C\r\n</PAGE>\r\n" && !u.setText(0, "\xFF", err), "UTF-8 with a mark", err);
}

static void files(const fs::path& dir) {
    GameData none;
    std::string err;
    fs::create_directories(dir / "rez");
    std::ofstream(dir / "rez" / "mine.txt", std::ios::binary) << kText;
    const ModFolderFiles m(none, dir);
    auto stories = campaignStories(none, m, "rez\\mine.txt");
    check(stories.size() == 1 && stories[0].mod && !stories[0].old && str(stories[0].bytes) == kText, "a mod's text");
    CampaignStory s = stories[0];
    MissionStory t(s.bytes);
    t.setText(1, "Mine", err);
    check(campaignSetStory(m, s, t.bytes(), err) && s.old && MissionStory(campaignStories(none, m, "rez\\mine.txt")[0].bytes).text(1) == "Mine", "a change in the mod's file", err);
    check(!campaignSetStory(m, stories[0], stories[0].bytes, err), "refused after another change", err);
    check(campaignStoryBack(m, s, err) && str(campaignStories(none, m, "rez\\mine.txt")[0].bytes) == kText, "the version before", err);
    fs::create_directories(dir / "locales" / "enUS" / "Assets" / "rez");
    std::ofstream(dir / "locales" / "enUS" / "Assets" / "rez" / "mine.txt", std::ios::binary) << "Other\n</PAGE>\n";
    s = campaignStories(none, m, "rez\\mine.txt")[0];
    check(str(s.bytes) == "Other\n</PAGE>\n" && campaignSetStory(m, s, bytes("New\n</PAGE>\n"), err), "the file of the language comes first", err);
    std::ifstream plain(dir / "rez" / "mine.txt", std::ios::binary);
    check(std::string(std::istreambuf_iterator<char>(plain), {}) == kText, "and it is the one that changes");

    // A wide picture: the middle of it, and one that is narrow: black at its sides.
    ArtPicture wide = ArtPicture::blank(400, 100), tall = ArtPicture::blank(30, 90);
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 400; ++x) wide.at(x, y)[0] = x < 133 || x >= 267 ? 200 : 100, wide.at(x, y)[3] = 255;
    for (size_t i = 0; i < tall.rgba.size(); ++i) tall.rgba[i] = 255;
    const ArtPicture a = storyView(wide, 64), b = storyView(tall, 64);
    check(a.width == 64 && a.height == 48 && a.at(2, 20)[0] == 100 && a.at(61, 20)[0] == 100 && b.at(2, 20)[0] == 0 && b.at(32, 20)[0] == 255 && b.at(61, 20)[0] == 0, "the part of a picture that a screen shows");
    std::string value;
    check(storyAddFile(none, m, "My Video!", ".webm", bytes("x"), value, err) && value == "interstitials\\my_video.webm" && storyAddFile(none, m, "My Video!", ".webm", bytes("x"), value, err) && value == "interstitials\\my_video_2.webm", "a new file never takes the place of another one", value);
}

// Pages with no command of a kind, before a page that gets one.
static void noCommands() {
    std::string err;
    const std::string four = "One\r\n</PAGE>\r\nTwo\r\n</PAGE>\r\n</VIDEO v.webm>\r\n</PAGE>\r\n";
    for (const auto& [part, name, value, picture, video] : {std::tuple{StoryPart::Time, "DISPLAYTIME", "900", "DISPLAYTIME=5000", "DISPLAYTIME=0"}, {StoryPart::Fade, "FADESPEED", "7", "FADESPEED=100", "FADESPEED=100"}, {StoryPart::Place, "SCREENTOP", "", "SCREENLEFT", "SCREENLEFT"}}) {
        MissionStory t(bytes(four));
        check(t.set(0, part, name, value, err) && show(t.setting(1, part)) == picture, std::string("the page after a first ") + name + " does not get it", str(t.bytes()));
        MissionStory v(bytes("One\r\n</PAGE>\r\n</VIDEO v.webm>\r\n</PAGE>\r\n"));
        check(v.set(0, part, name, value, err) && show(v.setting(1, part)) == video, std::string("nor does a video, ") + name, str(v.bytes()));
        MissionStory m(bytes("One\n</PAGE>\n" + ("</" + std::string(name) + (*value ? " " : "") + value + ">\nTwo\n</PAGE>\n")));
        check(m.move(1, 0, err) && m.text(1) == "One" && show(m.setting(1, part)) == picture, std::string("nor after a move, ") + name, str(m.bytes()));
    }
    MissionStory a(bytes(four));
    check(a.add(0, err) && a.pages() == 4 && show(a.setting(2, StoryPart::Place)) == "SCREENLEFT" && show(a.setting(2, StoryPart::Time)) == "DISPLAYTIME=5000", "nor after a new page", str(a.bytes()));
}
// Copy and paste of pages, also into another text.
static void copies() {
    std::string err;
    const MissionStory s(bytes(kText));
    for (size_t p = 0; p < s.pages(); ++p) {
        MissionStory t = s, other(bytes("Words\n</PAGE>\n</DISPLAYTIME 9>\nMore\n</PAGE>\n"));
        check(t.paste(2, s.copy(p), err) && t.pages() == 4 && t.text(3) == s.text(p) && t.others(3) == s.others(p) && str(t.bytes()).find("\n</PAGE>\n") == std::string::npos, "page " + std::to_string(p + 1) + " copied", err + s.copy(p));
        for (int k = 0; k < kStoryParts; ++k) check(t.setting(3, StoryPart(k)).value == s.setting(p, StoryPart(k)).value && t.setting(3, StoryPart(k)).name == s.setting(p, StoryPart(k)).name, "with its values");
        check(other.paste(0, s.copy(p), err) && other.pages() == 3 && other.text(1) == s.text(p) && other.text(2) == "More" && show(other.setting(2, StoryPart::Place)) == "SCREENLEFT" && show(other.setting(2, StoryPart::Picture)) == std::string("BACKGROUND=") + MissionStory::kBlack && other.setting(2, StoryPart::Time).value == "9", "into another text, whose pages stay the same", str(other.bytes()));
    }
    MissionStory t = s;
    check(!t.paste(0, "only words", err) && err == "The clipboard has no page" && !t.paste(9, s.copy(0), err) && t.bytes() == s.bytes(), "a text with no page is refused");
}
// Texts from before UTF-8, and a page looked for after another program's change.
static void oldTexts() {
    std::string err;
    const std::string korean = "\xC7\xD1\xB1\xDB\xC0\xD4\xB4\xCF\xB4\xD9", utf8 = "\xED\x95\x9C\xEA\xB8\x80\xEC\x9E\x85\xEB\x8B\x88\xEB\x8B\xA4";
    const std::string file = korean + "\r\n</PAGE>\r\nCaf\xE9\r\n</PAGE>\r\n";
    MissionStory s(bytes(file));
    check(s.text(0) == utf8 && s.text(1) == "Caf\xC3\xA9", "Korean and Western European pages", s.text(0) + " " + s.text(1));
    check(s.setText(0, s.text(0), err) && str(s.bytes()) == file, "the same text: the same bytes");
    check(s.setText(0, utf8 + "!", err) && s.text(0) == utf8 + "!" && s.text(1) == "Caf\xC3\xA9" && str(s.bytes()).find("Caf\xE9") != std::string::npos, "a change loses no letter", err);
    const MissionStory was(bytes("A\n</PAGE>\nB\n</PAGE>\nC\n</PAGE>\n")), more(bytes("New\n</PAGE>\nA\n</PAGE>\nB\n</PAGE>\nC\n</PAGE>\n")), other(bytes("A\n</PAGE>\nX\n</PAGE>\nC\n</PAGE>\n")), twice(bytes("B\n</PAGE>\nB\n</PAGE>\n"));
    check(more.find(was, 1) == 2 && was.find(was, 1) == 1 && other.find(was, 1) == MissionStory::npos && twice.find(was, 1) == MissionStory::npos, "the page after another program's change");
}
// Damaged videos.
static void videos() {
    std::string err;
    PortraitVideo v;
    Bytes deep;
    for (int i = 0; i < 2000000; ++i) deep.push_back(0xA6), deep.push_back(0xFF);
    check(!decodeWebm(deep, v, err), "elements in elements without end are refused", err);
    // Tracks in a track, and then a codec for the outer one.
    Bytes in;
    for (int i = 0; i < 100; ++i) in.push_back(0xAE), in.push_back(0x80);
    for (const int b : {0x86, 0x85, int('V'), int('_'), int('V'), int('P'), int('9')}) in.push_back(uint8_t(b));
    Bytes track{0xAE, 0x40, uint8_t(in.size())};
    track.insert(track.end(), in.begin(), in.end());
    err.clear();
    check(!decodeWebm(track, v, err) && err == "no frames", "tracks in a track", err);
}
// Previous version takes back all that a change wrote.
static void previous(const fs::path& dir) {
    GameData none;
    std::string err;
    const auto put = [&](const char* name, const std::string& text) {
        fs::create_directories(dir / "rez");
        std::ofstream(dir / "rez" / name, std::ios::binary) << text;
    };
    const ModFolderFiles m(none, dir);
    const auto read = [&](const std::string& name) {
        Bytes b;
        bool mod = false;
        return m.has(name) && m.read(name, b, mod, err) ? str(b) : std::string("-");
    };
    const std::string hd = "One\n</PAGE>\nTwo\n</PAGE>\n", sd = "One Two\n</PAGE>\n", texts = "rez\\two.txt", hdTexts = "rez\\two_hd.txt";
    put("two.txt", sd), put("two_hd.txt", hd);
    check(campaignSetPage(none, m, texts, 1, "Three", err) && read(hdTexts).find("Three") != std::string::npos && read(texts).find("Three") != std::string::npos, "a change in both files", err);
    const std::string hdNew = read(hdTexts), sdNew = read(texts);
    auto s = campaignStories(none, m, texts);
    check(s.size() == 2 && s[0].old && campaignStoryBack(m, s[0], err) && read(hdTexts) == hd && read(texts) == sd, "Previous version of both", err);
    s = campaignStories(none, m, texts);
    check(s[1].old && campaignStoryBack(m, s[1], err) && read(hdTexts) == hdNew && read(texts) == sdNew, "and the change again, from the other file", err);
    check(campaignResetTexts(m, texts, err) && read(texts) == "-" && read(hdTexts) == "-", "both files leave the mod", err);

    // Reset of a text in the folder of the language, for SD alone and for both.
    const std::string english = "locales\\enUS\\Assets\\";
    const auto putAt = [&](const std::string& name, const std::string& text) {
        const fs::path p = m.file(name);
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    };
    putAt(english + "rez\\lang.txt", sd), putAt(english + "rez\\lang_hd.txt", hd), putAt("rez\\lang.txt", "Plain\n</PAGE>\n");
    err.clear();
    check(campaignResetTexts(m, "rez\\lang.txt", err) && read(english + "rez\\lang.txt") == "-", "a reset in the language's folder", err);
    s = campaignStories(none, m, "rez\\lang.txt");
    check(s.size() == 1 && str(s[0].bytes) == "Plain\n</PAGE>\n" && s[0].old && campaignStoryBack(m, s[0], err) && read(english + "rez\\lang.txt") == sd && read(english + "rez\\lang_hd.txt") == hd, "and back", err);

    // Reset of a mission's own text beside its map: the text of the game's name shows, and has the version before.
    const auto first = [&] { return campaignMissions(none, m)[1]; };
    const std::string shared = first().texts, own = first().map.substr(0, first().map.rfind("\\staredit\\")) + "\\rez\\pre_mission.txt";
    putAt(shared, "Shared\n</PAGE>\n");
    check(first().stories.size() == 1 && !first().stories[0].old, "a text that never changed");
    putAt(own, sd);
    check(first().texts == own && campaignResetTexts(m, own, err) && read(own) == "-" && first().texts == shared, "the reset of a mission's own text", err);
    check(first().stories[0].old && campaignStoryBack(m, first().stories[0], err) && read(own) == sd && first().texts == own && read(shared) == "Shared\n</PAGE>\n", "and back", err);
    check(first().stories[0].old && campaignStoryBack(m, first().stories[0], err) && read(own) == "-", "and the reset again", err);
    s = first().stories;
    check(campaignSetStory(m, s[0], bytes("Later\n</PAGE>\n"), err) && first().stories[0].old && campaignStoryBack(m, first().stories[0], err) && read(shared) == "Shared\n</PAGE>\n" && read(own) == "-", "a later change of the shared text comes first", err);

    // The Files page (or another program) changes the text that shows after a reset: Previous version is of that file, and the reset stays.
    putAt(own, sd);
    check(campaignResetTexts(m, own, err) && first().stories[0].old, "a reset once more", err);
    check(m.write(shared, bytes("Replaced\n</PAGE>\n"), err) && first().stories[0].old && campaignStoryBack(m, first().stories[0], err) && read(own) == "-" && read(shared) == "Shared\n</PAGE>\n", "a file replaced since then", err);

    // A neighbor page that is not UTF-8.
    put("old.txt", "Caf\xE9 Two\n</PAGE>\n"), put("old_hd.txt", "Caf\xE9\n</PAGE>\nTwo\n</PAGE>\n");
    err.clear();
    check(campaignSetPage(none, m, "rez\\old.txt", 1, "Three", err) && read("rez\\old_hd.txt") == "Caf\xE9\n</PAGE>\nThree\n</PAGE>\n" && read("rez\\old.txt").find("Caf\xC3\xA9") == 0 && read("rez\\old.txt").find("Three") != std::string::npos, "a page beside one that is not UTF-8", err + read("rez\\old.txt"));
    err.clear();
    check(!campaignSetPage(none, m, "rez\\old.txt", 1, "a\n</PAGE>", err) && !err.empty(), "a refused text says why", err);
}

static bool isStory(const std::string& name) {
    std::string n = name;
    for (char& c : n) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    const std::string f = n.substr(n.find_last_of('\\') + 1);
    return f.ends_with(".txt") && (f.starts_with("est") || f.starts_with("epilog") || f.starts_with("finz") || f == "pre_mission.txt");
}
struct Seen {
    size_t files = 0, pages = 0, same = 0, hidden = 0;
    std::map<std::string, size_t> commands;
};
static void whole(const std::string& name, const Bytes& b, Seen& seen) {
    MissionStory s(b);
    std::string err;
    ++seen.files, seen.pages += s.pages();
    bool ok = s.bytes() == b;  // (a mod can have a text with no page)
    for (size_t p = 0; p < s.pages(); ++p) {
        ok = ok && s.setText(p, s.text(p), err);
        for (int k = 0; k < kStoryParts; ++k)
            if (const StorySetting v = s.setting(p, StoryPart(k)); v.own) ok = ok && s.set(p, StoryPart(k), v.name, v.value, err), ++seen.commands[v.name];
        for (const std::string& o : s.others(p)) ++seen.commands["not known: " + o];
        ok = ok && s.duplicate(p, err) && s.remove(p + 1, err);
    }
    seen.same += ok && s.bytes() == b;
    if (!ok || s.bytes() != b) std::printf("     differs: %s %s\n", name.c_str(), err.c_str());
}

static void game(const fs::path& dir, const std::string& install, const std::vector<std::string>& mods) {
    GameData data;
    std::string err;
    if (!data.open(install, err)) return check(false, "the game's files", err);
    Seen seen;
    size_t away = 0;
    const std::vector<std::string> names = data.listFiles();
    for (const std::string& n : names) {
        if (!isStory(n) || n.find("rez") == std::string::npos) continue;
        Bytes b;
        if (data.readFile(n, b, err)) whole(n, b, seen);
        else ++away;  // (a language that is not installed)
    }
    check(seen.files > 80 && seen.same == seen.files, "each story text of the game is written back the same", std::to_string(seen.same) + " of " + std::to_string(seen.files) + " files, " + std::to_string(seen.pages) + " pages (" + std::to_string(away) + " not installed)");
    for (const auto& [c, n] : seen.commands) std::printf("     %s: %zu\n", c.c_str(), n);
    for (size_t i = 0; i < mods.size(); ++i) {
        Seen own;
        const fs::path root = fs::path(mods[i]);
        for (const auto& e : fs::recursive_directory_iterator(root)) {
            if (!e.is_regular_file() || !isStory(e.path().filename().string())) continue;
            std::ifstream in(e.path(), std::ios::binary);
            whole(e.path().filename().string(), Bytes(std::istreambuf_iterator<char>(in), {}), own);
        }
        check(own.same == own.files, "mod " + std::to_string(i + 1), std::to_string(own.same) + " of " + std::to_string(own.files) + " files, " + std::to_string(own.pages) + " pages");
        for (const auto& [c, n] : own.commands)
            if (c.starts_with("not")) std::printf("     %s: %zu\n", c.c_str(), n);
        const ModFolderFiles m(data, root);
        const auto missions = campaignMissions(data, m);
        size_t pictures = 0, found = 0;
        for (const auto& c : missions)
            for (const auto& f : c.stories) {
                const MissionStory s(f.bytes);
                for (size_t p = 0; p < s.pages(); ++p) {
                    StoryFile at;
                    const std::string v = s.setting(p, StoryPart::Picture).value;
                    if (v.empty()) continue;
                    ++pictures;
                    if (storyFile(data, m, v, false, at)) ++found;
                    else std::printf("     not found: page %zu of %s\n", p + 1, f.name.c_str());
                }
            }
        const StoryChoices l = storyChoices(m, names, missions);
        std::printf("     %zu of %zu pictures and videos found; to choose from: %zu pictures, %zu font colors, %zu videos, %zu sounds\n", found, pictures, l.pictures.size(), l.fonts.size(), l.videos.size(), l.sounds.size());
    }
    // A picture of the user's: three files that read again, and none that was there.
    const ModFolderFiles m(data, dir / "game");
    ArtPicture mine = ArtPicture::blank(1000, 600);
    for (int y = 0; y < 600; ++y)
        for (int x = 0; x < 1000; ++x) mine.at(x, y)[0] = uint8_t(x / 4), mine.at(x, y)[1] = uint8_t(y / 3), mine.at(x, y)[3] = 255;
    std::string value;
    const auto t0 = std::chrono::steady_clock::now();
    check(storyAddPicture(data, m, "My picture", mine, value, err) && value == "glue\\screens\\my_picture.pcx", "a picture of the user's", err + value);
    std::printf("     %.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    const auto size = [&](const std::string& name) {
        Bytes b;
        bool mod = false;
        GameFilePicture p;
        return m.read(name, b, mod, err) && mod && gameFilePicture(data, name, b, 0, 0, p, err) ? std::to_string(p.picture.width) + "x" + std::to_string(p.picture.height) + " " + std::to_string(p.picture.at(p.picture.width / 2, 0)[0]) : err;
    };
    const std::string sizes = size("glue\\screens\\my_picture.dds") + ", " + size("HD2\\glue\\screens\\my_picture.dds") + ", " + size("SD\\glue\\screens\\my_picture.dds");
    check(sizes == "3200x1920 123, 1600x960 123, 640x480 124" || sizes.starts_with("3200x1920 12"), "at the game's three sizes", sizes);
    check(storyAddPicture(data, m, "My picture", mine, value, err) && value == "glue\\screens\\my_picture_2.pcx", "and the next one is another file", value);
    UiRect r;
    check(storyPlace(data, m, "SCREENLOWERLEFT", r) && r == UiRect{10, 240, 520, 220} && storyPlace(data, m, "TEXTBOX", r) && r == UiRect{100, 400, 440, 75} && !storyPlace(data, m, "SCREEN", r), "the places of the text");
    Bytes font;
    uint32_t rgb = 0;
    check(data.readFile("glue\\palta\\tfont.pcx", font, err) && storyFontColor(font, rgb) && rgb == 0xA4B4F8, "a font color", err);
}

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: mission_story_test <new folder> [<StarCraft folder> [<mod folder> ...]]\n"), 2;
    const fs::path dir = fs::path(argv[1]);
    std::error_code ec;
    if (fs::exists(dir, ec) && !fs::is_empty(dir, ec)) return std::printf("the folder is not empty\n"), 2;
    pages();
    noCommands();
    copies();
    oldTexts();
    videos();
    files(dir / "files");
    previous(dir / "previous");
    if (argc > 2) game(dir, argv[2], std::vector<std::string>(argv + 3, argv + argc));
    std::printf("%s\n", bad ? "FAILED" : "all ok");
    return bad ? 1 : 0;
}
