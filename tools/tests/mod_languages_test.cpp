// The languages of a mod (stardraft/mod_languages.h), and its story texts, maps and game texts in one.
// mod_languages_test <new folder>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "stardraft/dat_extras.h"
#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_languages.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() ? "" : (": " + more).c_str());
    bad += !ok;
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

static const std::string kKorean = "\xED\x95\xB4\xEB\xB3\x91", kChinese = "\xE9\x99\x86\xE6\x88\x98\xE9\x98\x9F\xE5\x91\x98", kRussian = "\xD0\x9C\xD0\xBE\xD1\x80\xD0\xBF\xD0\xB5\xD1\x85";
static const std::string kTexts = "rez\\stat_txt.json", kStory = "rez\\estt01.txt", kMap = "campaign\\terran\\terran01\\staredit\\scenario.chk";

// A game with English and Korean installed; German is in its list only.
class TestGame : public FileSource {
public:
    std::map<std::string, std::string> files;
    std::vector<std::string> more;
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const auto it = files.find(name);
        return it == files.end() ? (error = "not there", false) : (out = bytes(it->second), true);
    }
    bool hasFile(const std::string& name, uint64_t*) const override { return files.count(name) || std::find(more.begin(), more.end(), name) != more.end(); }
    std::vector<std::string> listFiles() const override {
        std::vector<std::string> out = more;
        for (const auto& [n, b] : files) out.push_back(n);
        return out;
    }
};
static std::string list(const std::vector<std::pair<std::string, std::string>>& texts) {
    std::string o = "[";
    for (const auto& [k, v] : texts) o += (o.size() > 1 ? ",\n" : "\n") + std::string("  {\n    \"id\": \"") + k + "\",\n    \"Key\": \"" + k + "\",\n    \"Value\": \"" + v + "\"\n  }";
    return o + "\n]\n";
}
struct Mod {
    fs::path folder;
    const GameData& game;
    ModFolderFiles files;
    Mod(const fs::path& at, const GameData& g) : folder(at), game(g), files(g, at) { fs::create_directories(at / "arr"); }
    void put(const std::string& name, const std::string& text) const {
        std::string e;
        if (!files.write(name, bytes(text), e, false)) check(false, "write " + name, e);
    }
    std::string get(const std::string& name) const {
        Bytes b;
        bool mod = false;
        std::string e;
        return files.has(name) && files.read(name, b, mod, e) ? std::string(b.begin(), b.end()) : "(none)";
    }
    // Every file that a player sees, but StarDraft's own.
    std::map<std::string, std::string> all() const {
        std::map<std::string, std::string> out;
        for (const auto& f : fs::recursive_directory_iterator(folder))
            if (f.is_regular_file())
                if (const std::string n = f.path().lexically_relative(folder).generic_string(); n[0] != '.') {
                    std::ifstream in(f.path(), std::ios::binary);
                    out[n] = {std::istreambuf_iterator<char>(in), {}};
                }
        return out;
    }
    // The text that a player of `language` sees, by the loader's order.
    std::string sees(const std::string& key, const std::string& language) const {
        LanguageList l;
        std::string e;
        UiTexts t;
        const LanguagePlace at = languagePlace(files, kTexts, language);
        if (!at.name.empty() && t.read(bytes(get(at.name)), e) && t.find(key)) return *t.find(key);
        Bytes b;
        UiTexts g;
        return languageReadGame(game, kTexts, language, b, e) && g.read(b, e) && g.find(key) ? *g.find(key) : "(none)";
    }
};

static void order(const fs::path& scratch, const GameData& game) {
    using Who = LanguagePlace::Who;
    const auto langs = gameLanguages(game.listFiles());
    check(langs.size() == 4 && langs[0].code == "enUS" && langs[1].code == "deDE" && langs[2].code == "koKR" && langs[2].name == "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4" && langs[3].code == "xxYY" && langs[3].name == "xxYY", "the game's languages, English first, and no other folder");
    const Mod m(scratch / "order", game);
    const auto at = [&](const std::string& n, const char* l) { return languagePlace(m.files, n, l); };
    check(at("a.txt", "koKR").who == Who::Game && modLanguages(m.files).empty() && languageTarget(m.files, "a.txt", kAllLanguages) == "a.txt" && languageTarget(m.files, "a.txt", "koKR") == "locales\\koKR\\Assets\\a.txt", "no file of the mod: the game's");
    m.put("Locales\\kokr\\assets\\A.txt", "ko");
    check(modLanguages(m.files) == std::vector<std::string>{"koKR"} && at("a.txt", "koKR").who == Who::Own && at("a.txt", "deDE").who == Who::Other && at("a.txt", kAllLanguages).who == Who::Game, "one language's file, in any case of letters");
    m.put("locales\\ruRU\\Assets\\a.txt", "ru");
    check(at("a.txt", "deDE").who == Who::Game, "two others: which one shows is not known");
    m.put("locales\\enUS\\Assets\\a.txt", "en");
    check(at("a.txt", "deDE").name == "locales\\enUS\\Assets\\a.txt" && languageTarget(m.files, "a.txt", kAllLanguages) == "locales\\enUS\\Assets\\a.txt" && at("a.txt", kAllLanguages).who == Who::All, "the English one with no plain one");
    m.put("a.txt", "all");
    check(at("a.txt", "deDE").who == Who::All && at("a.txt", "enUS").who == Who::Own && languageTarget(m.files, "a.txt", kAllLanguages) == "a.txt" && languageTarget(m.files, "a.txt", kEnglishFirst) == "locales\\enUS\\Assets\\a.txt", "both: the plain one is for all");
    check(at("HD2\\a.txt", "deDE").name == "a.txt" && at("SD\\a.txt", "koKR").who == Who::Own, "the same without HD2 or SD");
}

static void wholeFiles(const fs::path& scratch, const GameData& game) {
    std::string err;
    const Mod m(scratch / "files", game);
    const std::string ko = languageFile("koKR", kStory), en = languageFile("enUS", kStory), ru = languageFile("ruRU", kStory);
    check(!languageWrite(m.files, {{kStory, bytes(kKorean)}}, "koKR", err) && m.all().empty() && err.find("all languages") != std::string::npos, "refused with no plain file", err);
    m.put(en, "en");
    check(languageWrite(m.files, {{kStory, bytes("en2")}}, kAllLanguages, err) && m.get(en) == "en2" && m.get(kStory) == "(none)", "all languages: the English file, as before", err);
    m.put(kStory, "plain");
    check(languageWrite(m.files, {{kStory, bytes(kKorean)}}, "koKR", err) && languageWrite(m.files, {{kStory, bytes("plain")}}, "ruRU", err) && m.get(ko) == kKorean && m.get(kStory) == "plain" && m.get(en) == "en2", "one language", err);
    check(!languageWrite(m.files, {{kStory, bytes("y")}, {"rez\\other.txt", bytes("y")}}, "koKR", err) && m.get(ko) == kKorean, "two files: both or none");
    check(languageWrite(m.files, {{kStory, bytes("new")}}, kAllLanguages, err) && m.get(kStory) == "new" && m.get(ru) == "new" && m.get(ko) == kKorean && m.get(en) == "en2", "all languages: a copy changes too, a translation stays", err);
    check(languageRestore(m.files, kStory, kAllLanguages, err) && m.get(kStory) == "plain" && m.get(ru) == "plain" && m.get(ko) == kKorean, "the version before, in the copy too", err);
    check(!languageWrite(m.files, {{kStory, std::nullopt}}, kAllLanguages, err) && m.get(kStory) == "plain", "the plain file cannot go while a language has its own", err);
    check(languageWrite(m.files, {{kStory, std::nullopt}}, "koKR", err) && m.get(ko) == "(none)" && languageWrite(m.files, {{kStory, std::nullopt}}, "enUS", err) && languageWrite(m.files, {{kStory, std::nullopt}}, kAllLanguages, err) && m.all().empty(), "each goes", err);
}

static void campaign(const fs::path& scratch, const GameData& game) {
    std::string err;
    const std::string page = "</BACKGROUND a.pcx>\r\nOne\r\n</PAGE>\r\n";
    const Mod m(scratch / "campaign", game);
    auto s = campaignStories(game, m.files, kStory, "koKR");
    check(s.size() == 1 && !s[0].mod && storyPages(s[0].bytes) == std::vector<std::string>{kKorean}, "the game's Korean story");
    s = campaignStories(game, m.files, kStory, "deDE");
    check(s.size() == 1 && !s[0].mod && storyPages(s[0].bytes) == std::vector<std::string>{"Wasteland"}, "a language that is not installed: the English one");
    check(!campaignSetPage(game, m.files, kStory, 0, kKorean, err, "koKR") && m.all().empty(), "a story of one language needs the plain one", err);
    check(campaignSetPage(game, m.files, kStory, 0, "Mine", err, kAllLanguages) && campaignSetPage(game, m.files, kStory, 0, kChinese, err, "zhCN") && campaignSetPage(game, m.files, kStory, 0, kRussian, err, "ruRU"), "then it goes", err);
    const auto pageOf = [&](const char* l) { return storyPages(campaignStories(game, m.files, kStory, l).at(0).bytes).at(0); };
    check(pageOf("zhCN") == kChinese && pageOf("ruRU") == kRussian && pageOf("koKR") == "Mine" && pageOf("enUS") == "Mine" && pageOf(kEnglishFirst) == "Mine", "each player sees the right one");
    s = campaignStories(game, m.files, kStory, "ruRU");
    check(s[0].own && !campaignStories(game, m.files, kStory, "deDE")[0].own, "whose file it is");
    auto other = s[0];
    check(campaignSetStory(m.files, s[0], bytes(page), err) && !campaignSetStory(m.files, other, bytes("x"), err) && s[0].old && campaignStoryBack(m.files, s[0], err) && pageOf("ruRU") == kRussian, "set, refused when it changed, and back");
    check(campaignResetTexts(m.files, kStory, err, "ruRU") && pageOf("ruRU") == "Mine" && pageOf("zhCN") == kChinese, "back to the text for all languages", err);
    {
        // Previous version of a story: in one language, and of the plain one while a language has its own.
        const Mod p(scratch / "previous", game);
        check(campaignSetPage(game, p.files, kStory, 0, "Mine", err, kAllLanguages) && campaignSetPage(game, p.files, kStory, 0, kChinese, err, "zhCN"), "a plain story and a Chinese one", err);
        const auto before = p.all();
        const auto all = campaignStories(game, p.files, kStory, kAllLanguages).at(0), zh = campaignStories(game, p.files, kStory, "zhCN").at(0);
        check(all.old && !campaignStoryBack(p.files, all, err) && p.all() == before, "the plain one stays while Chinese has its own", err);
        check(zh.old && campaignStoryBack(p.files, zh, err) && p.all().size() == 1 && campaignStoryBack(p.files, campaignStories(game, p.files, kStory, kAllLanguages).at(0), err) && p.all().empty(), "the Chinese one goes, then the plain one", err);
    }
    {
        // A mod with an English story and map only: another language's version makes the plain file of the English one, so the others keep it.
        const Mod p(scratch / "english only", game);
        p.put(languageFile("enUS", kStory), page);
        const auto before = p.all();
        check(campaignSetPage(game, p.files, kStory, 0, kKorean, err, "koKR") && p.get(kStory) == page && p.get(languageFile("enUS", kStory)) == page && p.all().size() == 3, "the English story is the plain one too", err);
        const auto ko = campaignStories(game, p.files, kStory, "koKR").at(0);
        check(ko.own && ko.old && storyPages(ko.bytes).at(0) == kKorean && campaignStoryBack(p.files, ko, err) && p.all() == before, "and back to the English one alone", err);
        check(languageWrite(p.files, {{kStory, bytes("en")}}, "enUS", err) && p.get(kStory) == page && p.get(languageFile("enUS", kStory)) == "en", "English as a language of its own", err);
        p.put(languageFile("enUS", kMap), "english map");
        const Bytes size{'D', 'I', 'M', ' ', 4, 0, 0, 0, 64, 0, 64, 0};
        std::ofstream(scratch / "b.chk", std::ios::binary).write(reinterpret_cast<const char*>(size.data()), std::streamsize(size.size()));
        int in = 0, out = 0;
        check(campaignReplaceMap(p.files, kMap, scratch / "b.chk", in, out, err, "koKR") && p.get(kMap) == "english map" && p.files.has(languageFile("koKR", kMap)), "a map too", err);
        const auto l = campaignMissions(game, p.files, nullptr, "koKR"), de = campaignMissions(game, p.files, nullptr, "deDE");
        check(l[1].modMap && l[1].ownMap && de[1].modMap && !de[1].ownMap, "whose map it is");
    }
    const auto missions = campaignMissions(game, m.files, nullptr, "zhCN");
    check(missions.size() > 1 && missions[1].modTexts && missions[1].pages == std::vector<std::string>{kChinese}, "the list of missions");

    Bytes chk{'D', 'I', 'M', ' ', 4, 0, 0, 0, 64, 0, 64, 0};
    std::ofstream(scratch / "a.chk", std::ios::binary).write(reinterpret_cast<const char*>(chk.data()), std::streamsize(chk.size()));
    int sounds = 0, left = 0;
    const auto was = m.all();
    check(!campaignReplaceMap(m.files, kMap, scratch / "a.chk", sounds, left, err, "koKR") && m.all() == was, "a map of one language needs the plain one", err);
    check(campaignReplaceMap(m.files, kMap, scratch / "a.chk", sounds, left, err, kAllLanguages) && campaignReplaceMap(m.files, kMap, scratch / "a.chk", sounds, left, err, "koKR") && m.files.has(languageFile("koKR", kMap)) && m.files.has(kMap), "a map of its own", err);
    m.put("campaign\\terran\\terran01\\staredit\\wav\\a.wav", "RIFF");
    chk.push_back(0);
    std::ofstream(scratch / "a.chk", std::ios::binary).write(reinterpret_cast<const char*>(chk.data()), std::streamsize(chk.size()));
    check(campaignReplaceMap(m.files, kMap, scratch / "a.chk", sounds, left, err, "koKR") && campaignResetMap(m.files, kMap, err, "koKR") && !m.files.has(languageFile("koKR", kMap)) && m.files.has(kMap) && m.files.has("campaign\\terran\\terran01\\staredit\\wav\\a.wav"), "and it goes, the plain one and its sounds stay", err);
}

// Undo in the list for all languages leaves a translation that was the same for a while.
static void kept(const fs::path& scratch, const GameData& game) {
    std::string err;
    const std::string de = languageFile("deDE", kTexts), one = list({{"U0", "One"}}), two = list({{"U0", "Two"}});
    LanguageList l;
    {
        const Mod m(scratch / "kept", game);
        m.put(kTexts, one), m.put(de, two);
        check(languageListRead(game, m.files, kTexts, kAllLanguages, l, err) && languageListWrite(game, m.files, l, bytes(two), true, err) && languageListWrite(game, m.files, l, bytes(one), true, err) && m.get(kTexts) == one && m.get(de) == two, "undo: the translation that was the same stays", m.get(de) + err);
    }
    const std::string ko = languageFile("koKR", kTexts), three = list({{"U0", "Three"}});
    const auto change = [&](const Mod& m, const char* language, const std::string& to) {  // (read again each time, as after a language is selected)
        LanguageList a;
        return languageListRead(game, m.files, kTexts, language, a, err) && languageListWrite(game, m.files, a, bytes(to), true, err);
    };
    {
        const Mod m(scratch / "again", game);
        m.put(kTexts, one), m.put(de, two);
        check(change(m, "", two) && change(m, "", three) && m.get(de) == two && change(m, "", one) && m.get(de) == two, "read again in between: it stays too", m.get(de) + err);
        check(change(m, "deDE", three) && change(m, "", three) && change(m, "", one) && m.get(de) == three, "and a new translation", m.get(de) + err);
    }
    {
        const Mod m(scratch / "none", game);
        const std::string other = list({{"U1", "x"}}), unit = list({{"U0", "One"}, {"NEW", "New"}});
        m.put(kTexts, unit), m.put(ko, other);
        check(change(m, "", list({{"U0", "Two"}, {"NEW", "Newer"}})) && m.sees("U0", "koKR") == "Two" && m.sees("NEW", "koKR") == "Newer" && change(m, "", unit) && m.get(ko).find("U0") == std::string::npos && m.get(ko).find("NEW") == std::string::npos,
              "a list without the text gets it, and Undo leaves none", m.get(ko) + err);
        check(change(m, "", list({{"U0", "Two"}, {"NEW", "New"}})) && change(m, "", list({{"U0", "Three"}, {"NEW", "New"}})) && m.sees("U0", "koKR") == "Three", "it follows the next change", m.get(ko) + err);
    }
    {
        // The layout of a screen: a translation that is the same for one step of a drag, and a copy.
        const Mod m(scratch / "layout", game);
        const std::string s = "rez\\gluMain.ui.json", own = languageFile("koKR", s), copy = languageFile("deDE", s);
        const auto put = [&](const char* to) { return languageWrite(m.files, {{s, bytes(to)}}, kAllLanguages, err); };
        m.put(s, "a"), m.put(own, "b"), m.put(copy, "a");
        check(put("b") && put("c") && m.get(own) == "b" && m.get(copy) == "c", "a layout that was the same for a step stays", m.get(own) + err);
        check(put("b") && put("a") && m.get(own) == "b" && m.get(copy) == "a", "undo leaves it too, and the copy follows", m.get(own) + err);
        check(languageWrite(m.files, {{s, bytes("a")}}, "koKR", err) && put("d") && m.get(own) == "d", "the user makes it a copy: it follows", m.get(own) + err);
    }
    {
        const Mod m(scratch / "back", game);
        m.put(kTexts, "[\n]\n"), m.put(de, two);
        std::optional<Bytes> want = bytes(list({{"U0", "Marine"}}));
        check(languageListRead(game, m.files, kTexts, "deDE", l, err), "read", err);
        languageListBack(game, l, want);
        check(!want && languageListWrite(game, m.files, l, want, true, err) && m.all().empty(), "a language that is not installed, back to the game's: no English text for its players", err);
        m.put(de, list({{"U0", "Marine"}, {"U1", "Two"}}));
        want = bytes(list({{"U0", "Marine"}, {"U1", "Ghost"}}));
        check(languageListRead(game, m.files, kTexts, "deDE", l, err), "read", err);
        languageListBack(game, l, want);
        UiTexts t;
        check(want && t.read(*want, err) && t.find("U0") && !t.find("U1"), "only the text that changed goes", err);
    }
}
// New entries: a key that no list of the mod has, and the text in all of them.
static void created(const fs::path& scratch, const GameData& game) {
    std::string err;
    const Mod m(scratch / "created", game);
    const std::string ko = languageFile("koKR", kTexts);
    m.put(kTexts, list({{"U0", "One"}, {"MOD_STRING-4", "Mine"}, {"UNIT-9", "Left over"}})), m.put(ko, list({{"U0", "KO"}, {"MOD_STRING-5", "Theirs"}}));
    check(languageListKeys(m.files, kTexts) == std::set<std::string>{"U0", "MOD_STRING-4", "MOD_STRING-5", "UNIT-9"}, "the keys of all lists");
    GameMod mod;
    StatTxt t;
    check(mod.open(m.folder, err) && mod.loadTexts(t, game, err, "koKR"), "open", err);
    const int a = t.add("", 0), b = t.add("UNIT-9", 0);
    const std::string key = a < 0 ? "" : t.key(a);
    check(b >= 0 && key != "MOD_STRING-4" && key != "MOD_STRING-5" && mod.saveTexts(t, err, &game) && m.sees(key, "enUS") == "KO" && m.sees("UNIT-9", "enUS") == "KO" && m.sees("MOD_STRING-4", "enUS") == "Mine", "in a language: a free key, and no text of another entry", key + err);
    if (b >= 0) t.set(b, kKorean);
    check(mod.saveTexts(t, err, &game) && m.sees("UNIT-9", "koKR") == kKorean && m.sees("UNIT-9", "enUS") == "KO", "then it is translated", err);
    m.put(ko, list({{"U0", "KO"}, {"UNIT-10", "Left over"}}));
    StatTxt all;
    check(mod.loadTexts(all, game, err) && all.add("UNIT-10", 0) >= 0 && mod.saveTexts(all, err, &game) && m.sees("UNIT-10", "koKR") == "One", "for all languages: the same", err);
}
static void lists(const fs::path& scratch, const GameData& game) {
    std::string err;
    const std::string ko = languageFile("koKR", kTexts), en = languageFile("enUS", kTexts), de = languageFile("deDE", kTexts);
    const auto set = [&](const Mod& m, const char* language, const std::string& key, const std::string& text, bool create = false) {
        GameMod mod;
        StatTxt t;
        if (!mod.open(m.folder, err) || !mod.loadTexts(t, m.game, err, language)) return false;
        const int at = create ? t.add(key, 0) : t.find(key);
        if (at < 0) return err = "no text " + key, false;
        t.set(at, text);
        return mod.saveTexts(t, err, &m.game);
    };
    {
        const Mod m(scratch / "lists", game);
        GameMod mod;
        StatTxt t, all;
        check(mod.open(m.folder, err) && mod.loadTexts(t, game, err, "koKR", &all) && t.text(0) == "KO marine" && mod.saveTexts(t, err, &game) && m.all().empty(), "to select a language writes nothing", err);
        t.set(0, kKorean);
        check(mod.saveTexts(t, err, &game) && m.sees("U0", "koKR") == kKorean && m.sees("U1", "koKR") == "KO ghost", "a Korean text", err);
        check(m.get(kTexts) == "[\n]\n" && m.sees("U0", "enUS") == "Marine" && m.sees("U0", "deDE") == "Marine", "the others keep theirs: the plain list is empty");
        t.reset(0);
        check(mod.saveTexts(t, err, &game) && m.all().empty(), "undone: both files go", err);
        check(set(m, "deDE", "U1", kRussian) && m.sees("U1", "deDE") == kRussian && m.get(de).find("Marine") == std::string::npos, "a language that is not installed: its file has the changed text only", m.get(de));
        check(set(m, "koKR", "U1", kKorean), "a second one", err);
        const std::string german = m.get(de);
        check(set(m, kAllLanguages, "U0", "Rifleman") && m.sees("U0", "enUS") == "Rifleman" && m.sees("U0", "deDE") == "Rifleman" && m.sees("U0", "koKR") == "Rifleman" && m.sees("U1", "koKR") == kKorean && m.sees("U1", "deDE") == kRussian, "all languages: the translations stay", m.sees("U0", "koKR") + err);
        check(set(m, kAllLanguages, "U0", "Marine") && m.sees("U0", "koKR") == "KO marine" && m.get(de) == german, "back to the game's: the Korean words of the game again", m.sees("U0", "koKR"));
        check(set(m, kAllLanguages, "NEW", "Extra", true) && m.sees("NEW", "koKR") == "Extra" && m.sees("NEW", "deDE") == "Extra", "a new text is in each list");
        check(set(m, "koKR", "NEW2", kKorean, true) && m.sees("NEW2", "koKR") == kKorean && m.sees("NEW2", "deDE") == kKorean && m.sees("NEW2", "enUS") == kKorean && m.sees("U0", "enUS") == "Marine", "a new one made in Korean is there for the others too", err);
    }
    {
        const Mod m(scratch / "english", game);
        m.put(en, list({{"U0", "Mine"}, {"U1", "Yours"}}));
        check(set(m, kAllLanguages, "U0", "Two") && m.all().size() == 1 && m.sees("U0", "deDE") == "Two", "only an English file: changed as before", err);
        const std::string was = m.get(en);
        check(set(m, "enUS", "U0", "Three") && m.sees("U0", "enUS") == "Three" && m.sees("U0", "deDE") == "Two" && m.get(kTexts) == was, "English alone: the others get a copy of what they had", err);
        check(set(m, "koKR", "U0", kKorean) && m.sees("U1", "koKR") == "Yours" && m.sees("U0", "enUS") == "Three", "Korean starts with what its players see", err);
        check(set(m, kAllLanguages, "U1", "Ours") && m.sees("U1", "koKR") == "Ours" && m.sees("U1", "enUS") == "Ours" && m.sees("U0", "enUS") == "Three", "all languages: the plain list, and the texts that were the same", err);
        m.put(ko, "[{");
        const auto before = m.all();
        check(!set(m, kAllLanguages, "U1", "x") && m.all() == before, "a damaged list of a language: nothing changes", err);
    }
    {
        const Mod m(scratch / "plugins", game);
        m.put("samase\\plugins", "mtl.dll\n");
        check(!set(m, "koKR", "U0", kKorean) && m.all().size() == 1, "with the plugins that count the texts: the plain list first", err);
        check(set(m, kAllLanguages, "U0", "x") && set(m, "koKR", "U0", kKorean), "then it goes", err);
    }
    {
        const Mod m(scratch / "stale", game);
        LanguageList l;
        check(languageListRead(game, m.files, kTexts, "koKR", l, err), "read", err);
        m.put(kTexts, list({{"U0", "Other"}}));
        check(!languageListWrite(game, m.files, l, bytes("[\n]\n"), true, err) && !m.files.has(ko), "refused when the list for all languages changed", err);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: mod_languages_test <new folder>"), 2;
    const fs::path scratch = argv[1];
    if (fs::exists(scratch) && !fs::is_empty(scratch)) return std::puts("the folder is not empty"), 2;
    fs::create_directories(scratch);
    auto files = std::make_unique<TestGame>();
    files->files[languageFile("enUS", kTexts)] = list({{"U0", "Marine"}, {"U1", "Ghost"}, {"U2", "Vulture"}});
    files->files[languageFile("koKR", kTexts)] = list({{"U0", "KO marine"}, {"U1", "KO ghost"}, {"U2", "KO vulture"}});
    files->files[languageFile("enUS", kStory)] = "</BACKGROUND a.pcx>\r\nWasteland\r\n</PAGE>\r\n";
    files->files[languageFile("koKR", kStory)] = "</BACKGROUND a.pcx>\r\n" + kKorean + "\r\n</PAGE>\r\n";
    files->more = {languageFile("deDE", kTexts), languageFile("NOLA", "a.txt"), languageFile("xxYY", "a.txt"), "locales\\ruRU\\EditLocal.dll", "rez\\a.txt"};
    GameData game;
    game.open(std::move(files));
    order(scratch, game);
    wholeFiles(scratch, game);
    campaign(scratch, game);
    lists(scratch, game);
    kept(scratch, game);
    created(scratch, game);
    std::printf("%d failed\n", bad);
    return bad ? 1 : 0;
}
