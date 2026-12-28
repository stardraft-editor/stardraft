// The game's list of sounds and a mod's (stardraft/sfx_list.h), and the data of a mission (stardraft/mod_data.h).
// sfx_list_test <new folder> [<StarCraft folder> [<a mod's folder> ...]]   (with a mod: its list, and each of its missions; nothing is written there)
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

#include "stardraft/dat_edit.h"
#include "stardraft/game_data.h"
#include "stardraft/mod_data.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_languages.h"
#include "stardraft/sfx_list.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& why = "") {
    if (!ok) ++bad;
    std::printf("%s %s%s%s\n", ok ? "ok  " : "BAD ", what.c_str(), ok || why.empty() ? "" : ": ", ok ? "" : why.c_str());
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static std::string text(const Bytes& b) { return std::string(b.begin(), b.end()); }
static std::string replaced(std::string s, const std::string& a, const std::string& b) {
    const size_t at = s.find(a);
    return at == std::string::npos ? "?" : s.replace(at, a.size(), b);
}

static void madeUp() {
    const std::string nl = "\r\n", entry =
        "          {\r\n            \"filePath\": \"Misc/One.wav\",\r\n            \"priority\": 1,\r\n            \"preload\": \"false\",\r\n            \"unitSpeech\": \"true\",\r\n"
        "            \"oneAtATime\": \"false\",\r\n            \"neverPreempt\": \"true\",\r\n            \"lengthAdjust\": -20,\r\n            \"minVolume\": 0,\r\n            \"ID\": \"SND_ONE\"\r\n          }";
    const std::string file = "{\r\n  \"sfx\": {\r\n    \"comments\": [ \"filePath: \\\"none\\\" {\" ],\r\n    \"original\": {\r\n      \"a\": { \"entries\": [ { \"filePath\": \"(null)\", \"ID\": \"SND_NONE\" } ] },\r\n"
                             "      \"b\": {\r\n        \"entries\": [\r\n" + entry + "\r\n        ]\r\n      }\r\n    },\r\n"
                             "    \"scr\": { \"x\": { \"entries\": [ { \"filePath\": \"x.wav\", \"ID\": \"SND_NEW\" } ] } }\r\n  }\r\n}";
    SfxList l;
    std::string err;
    Bytes out;
    check(l.read(bytes(file), err) && l.sounds().size() == 2, "the sounds of \"original\", without those of \"scr\"", err);
    if (l.sounds().size() != 2) return;
    const SfxEntry one = l.sounds()[1];
    check(one.file == "Misc/One.wav" && one.id == "SND_ONE" && one.priority == 1 && one.lengthAdjust == -20 && one.flags() == 0x22, "the values of a sound");
    check(l.write(l.sounds(), out, err) && text(out) == file, "no change: byte for byte", err);
    auto want = l.sounds();
    want[1].priority = 3, want[1].setFlags(0x11), want[1].file = "Custom/a \"b\".ogg";
    std::string expect = replaced(file, "\"priority\": 1", "\"priority\": 3");
    expect = replaced(expect, "\"preload\": \"false\"", "\"preload\": \"true\""), expect = replaced(expect, "\"unitSpeech\": \"true\"", "\"unitSpeech\": \"false\"");
    expect = replaced(expect, "\"oneAtATime\": \"false\"", "\"oneAtATime\": \"true\""), expect = replaced(expect, "\"neverPreempt\": \"true\"", "\"neverPreempt\": \"false\"");
    expect = replaced(expect, "Misc/One.wav", "Custom/a \\\"b\\\".ogg");
    check(l.write(want, out, err) && text(out) == expect, "changed values: only their characters", err);
    want = l.sounds(), want[0].priority = 2;
    SfxList again;
    check(l.write(want, out, err) && again.read(out, err) && again.sounds() == want, "a value that the entry did not have", err);
    want = l.sounds(), want.push_back(one), want.back().file = "New.wav", want.back().id = l.newId("New.wav");
    check(want.back().id == "SND_NEW_2" && l.newId("Custom\\One.x.wav") == "SND_ONE_X" && l.newId("One.wav", {"SND_ONE_2"}) == "SND_ONE_3", "new IDs, that no entry of the file has");
    check(l.write(want, out, err) && text(out) == replaced(file, entry, entry + "," + nl + replaced(replaced(entry, "Misc/One.wav", "New.wav"), "SND_ONE", "SND_NEW_2")), "a new sound looks as the ones before it", err);
    check(again.read(out, err) && again.sounds() == want, "and it is read back", err);
    want.resize(1);
    check(!l.write(want, out, err), "a sound cannot go");
    for (const std::string& broken : {std::string(), std::string("{"), file.substr(0, file.size() - 1), file + "x", std::string("{\"sfx\": {}}"), std::string("[]"), std::string(5000, '['), std::string("{\"sfx\":{\"original\":{}}}"),
                                      std::string("{\"sfx\":{\"original\":\"\\u12")})
        check(!l.read(bytes(broken), err) && !err.empty() && l.sounds().empty() && !l.write({}, out, err), "damaged: refused");
}

// The lists of a mod by language.
class ListGame : public FileSource {
public:
    std::map<std::string, Bytes> files;
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const auto it = files.find(name);
        return it == files.end() ? (error = "not there: " + name, false) : (out = it->second, true);
    }
    bool hasFile(const std::string& name, uint64_t*) const override { return files.count(name) > 0; }
    std::vector<std::string> listFiles() const override { return {}; }
};
static void languages(const fs::path& scratch) {
    std::printf("--- the lists of the languages\n");
    const auto listOf = [](const std::vector<std::string>& names) {
        std::string s = "{\"sfx\": {\"original\": [";
        for (size_t i = 0; i < names.size(); ++i) s += std::string(i ? "," : "") + "\n{\"filePath\": \"" + names[i] + "\", \"priority\": 1, \"minVolume\": 0, \"ID\": \"S" + std::to_string(i) + "\"}";
        return s + "\n]}}\n";
    };
    const std::string plain = "rez\\sfx.json", ko = "locales\\koKR\\Assets\\rez\\sfx.json", en = "locales\\enUS\\Assets\\rez\\sfx.json", de = "locales\\deDE\\Assets\\rez\\sfx.json";
    auto own = std::make_unique<ListGame>();
    own->files[en] = bytes(listOf({"a", "b", "c"})), own->files[ko] = bytes(listOf({"a", "ko", "c"}));
    GameData game;
    game.open(std::move(own));
    int n = 0;
    std::string err;
    const auto mod = [&](const std::map<std::string, std::string>& files) {
        const fs::path at = scratch / ("lists" + std::to_string(++n));
        fs::create_directories(at / "arr");
        for (const auto& [name, t] : files) ModFolderFiles(game, at).write(name, bytes(t), err);
        return at;
    };
    const auto at = [&](const fs::path& folder, const std::string& name) {
        Bytes b;
        bool from = false;
        std::string e;
        const ModFolderFiles files(game, folder);
        return files.has(name) && files.read(name, b, from, e) ? text(b) : std::string("-");
    };
    const auto names = [&](const fs::path& folder, const std::string& name) {
        SfxList l;
        std::string s, e;
        if (at(folder, name) == "-") return std::string("-");
        if (!l.read(bytes(at(folder, name)), e)) return e;
        for (const SfxEntry& x : l.sounds()) s += (s.empty() ? "" : " ") + x.file + (x.priority == 1 ? "" : ":" + std::to_string(x.priority));
        return s;
    };
    const auto first = [](const ModSfxLists& l, size_t k) { return k < l.sounds().size() ? l.sounds()[k].file : std::string("?"); };
    // Which list shows: the language's own, the one for all, the English one, then the game's in the language.
    ModSfxLists l;
    const fs::path none = mod({}), all = mod({{plain, listOf({"p", "b", "c"})}, {ko, listOf({"a", "k", "c"})}}), english = mod({{en, listOf({"e", "b", "c"})}});
    check(l.load(game, none, "koKR", err) && first(l, 1) == "ko" && l.load(game, none, "", err) && first(l, 1) == "b" && l.load(game, none, "deDE", err) && first(l, 1) == "b", "no list in the mod: the game's of the language", err);
    check(l.load(game, all, "koKR", err) && first(l, 1) == "k" && l.forAll()[0].file == "p" && l.load(game, all, "deDE", err) && first(l, 0) == "p" && l.load(game, english, "deDE", err) && first(l, 0) == "e", "the mod's of the language, else the one for all", err);
    // A change for one language.
    const auto with = [&](size_t k, const std::string& file, int priority = 1) {
        auto w = l.sounds();
        if (k == w.size()) w.push_back(w.back()), w.back().id = l.newId(file, {});
        w[k].file = file, w[k].priority = priority;
        return w;
    };
    check(l.load(game, none, "koKR", err) && l.save(game, l.sounds(), err) && !fs::exists(none / "rez") && !fs::exists(none / "locales"), "no change: no file", err);
    check(l.save(game, with(1, "new"), err) && names(none, ko) == "a new c" && names(none, plain) == "a b c", "one language, no list yet: its own, and the game's for all", err + names(none, ko) + "|" + names(none, plain));
    check(l.save(game, with(3, "more"), err) && names(none, ko) == "a ko c more" && names(none, plain) == "a b c more", "a new sound has the same number in all", err);
    check(l.save(game, l.sounds(), err) && names(none, ko) == "-" && names(none, plain) == "-", "with no change left, both files go", err);
    check(l.load(game, english, "deDE", err) && l.save(game, with(2, "x"), err) && names(english, de) == "e b x" && at(english, plain) == at(english, en), "the English list becomes the one for all too", err);
    const fs::path korean1 = mod({{ko, listOf({"a", "k", "c", "own"})}});
    check(l.load(game, korean1, "koKR", err) && l.save(game, with(4, "more"), err) && names(korean1, plain) == "a k c own more" && names(korean1, ko) == "a k c own more", "the only list of the mod becomes the one for all too", err + names(korean1, plain));
    check(l.save(game, l.sounds(), err) && names(korean1, plain) == "-" && names(korean1, ko) == "a k c own" && ModFolderFiles(game, korean1).hasOld(ko), "and back; the versions before are kept", err);
    const fs::path korean2 = mod({{ko, listOf({"a", "k", "c", "own"})}});
    check(l.load(game, korean2, "", err) && first(l, 1) == "k" && l.save(game, with(2, "z", 5), err) && names(korean2, plain) == "a k z:5 own" && names(korean2, ko) == "a k z:5 own", "all languages, with the only list of the mod: it starts from that one", err + names(korean2, plain));
    // A change for all languages.
    const std::string korean = at(all, ko);
    check(l.load(game, all, "", err) && l.save(game, with(2, "z", 5), err) && names(all, plain) == "p b z:5" && names(all, ko) == "a k z:5", "all languages: also where a language has the same", err + names(all, ko));
    check(l.save(game, with(1, "y", 5), err) && names(all, plain) == "p y:5 c" && names(all, ko) == "a k:5 c", "a language's own file stays", err + names(all, ko));
    check(l.save(game, with(3, "n"), err) && names(all, plain) == "p b c n" && names(all, ko) == "a k c n", "a new sound goes into all", err);
    check(l.save(game, l.sounds(), err) && at(all, ko) == korean, "back: byte for byte", err);
    // Another program's change, and a damaged list.
    check(l.load(game, all, "", err) && ModFolderFiles(game, all).write(ko, bytes(listOf({"a", "k", "other"})), err, false) && !l.save(game, with(3, "n"), err) && names(all, plain) == "p b c", "a list that another program changed: nothing is written");
    const fs::path broken = mod({{plain, listOf({"p", "b", "c"})}, {ko, "{"}});
    check(!l.load(game, broken, "koKR", err) && !err.empty(), "a list that cannot be read");
    err.clear();
    check(l.load(game, broken, "", err) && l.save(game, with(3, "n"), err) && at(broken, ko) == "{" && names(broken, plain) == "p b c n", "it does not stop the others, and stays", err);
}

static void table(const GameData& game) {
    std::string err;
    Bytes b;
    SfxList l;
    check(game.readFile("rez\\sfx.json", b, err) && l.read(b, err), "the game's list", err);
    Bytes out;
    check(l.write(l.sounds(), out, err) && out == b, "the game's list: byte for byte", err);
    for (const GameLanguage& g : gameLanguages(game.listFiles()))
        if (Bytes of; game.readFile(languageFile(g.code, "rez\\sfx.json"), of, err)) std::printf("     %s: %s\n", g.code.c_str(), of == b ? "the same list" : "a list of its own");
    err.clear();
    DatTable t;
    check(t.load(game, *DatSchema::find("sfxdata"), err) && int(l.sounds().size()) == t.schema().entries, "as many sounds as sfxdata.dat has", err);
    if (bad) return;
    int alike = 0;
    std::vector<std::vector<uint32_t>> rows;
    for (int e = 0; e < t.schema().entries; ++e) {
        const SfxEntry& s = l.sounds()[size_t(e)];
        const auto v = [&](int k) { return t.value(t.schema().fields[size_t(k)], e); };
        alike += int(v(1)) == s.priority && v(2) == s.flags() && v(3) == (uint32_t(s.lengthAdjust) & 0xFFFF) && int(v(4)) == s.minVolume;
        rows.push_back({v(0), v(1), v(2), v(3), v(4)});
    }
    check(alike == t.schema().entries, "the values are those of sfxdata.dat");
    // The table with more sounds: the game's values, a new entry, and back.
    const std::vector<std::string> names = {"None", "one.wav", "two.wav"};
    const Bytes classic = t.bytes();
    check(t.setRows(rows, names, err) && t.extended() && t.changedCount() == 0 && t.classicBytes() == classic, "the table of a mod: the game's values", err);
    const Bytes before = t.bytes();
    rows.push_back({2, 5, 0x20, 0, 7});
    check(t.setRows(rows, names, err) && t.schema().entries == 1145 && t.value(t.schema().fields[4], 1144) == 7 && t.changedCount() == 0, "a new sound", err);
    check(t.addEntry(1144, err) && t.schema().entries == 1146 && t.value(t.schema().fields[1], 1145) == 5 && t.schema().fields[0].valueNames == names, "a copy of it", err);
    t.setBytes(before);
    check(t.bytes() == before && t.schema().entries == 1144 && t.schema().fields[0].valueNames == names, "Undo of both");
    check(!t.setExtended(before, err), "a file sfxdata.dat in that format is refused");
}

static void ofMod(const GameData& game, const fs::path& folder) {
    std::printf("--- a mod\n");
    std::string err;
    GameData data;
    check(mod_data::open(data, game, folder, err), "it opens", err);
    Bytes b, out;
    SfxList l, stock;
    check(data.readFile("rez\\sfx.json", b, err) && l.read(b, err), "its list", err);
    check(l.write(l.sounds(), out, err) && out == b, "its list: byte for byte", err);
    game.readFile("rez\\sfx.json", b, err), stock.read(b, err);
    int changed = 0, past = 0, above = 0, most = 0;
    for (size_t i = 0; i < stock.sounds().size() && i < l.sounds().size(); ++i) changed += !(stock.sounds()[i] == l.sounds()[i]);
    const auto units = mod_data::table(data, "units");
    for (const char* name : {"Ready Sound", "What Sound Start", "What Sound End", "Piss Sound Start", "Piss Sound End", "Yes Sound Start", "Yes Sound End"})
        if (const DatField* f = units ? units->field(name) : nullptr)
            for (int u = f->first; u <= f->last; ++u) {
                const int v = int(units->value(*f, u));
                past += v >= int(l.sounds().size()), above += v >= 1144, most = std::max(most, v);
            }
    std::printf("     %zu sounds, %d of the game's changed; the units: %d values from 1144 up (highest %d), %d past the list\n", l.sounds().size(), changed, above, most, past);
    auto want = l.sounds();
    want.push_back(want.back()), want.back().id = l.newId("new.wav");
    SfxList again;
    check(l.write(want, out, err) && again.read(out, err) && again.sounds() == want, "a new sound behind the last one", err);
    // Its missions.
    int missions = 0, own = 0, lights = 0, tables = 0, differ = 0;
    std::error_code ec;
    std::vector<fs::path> maps;
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().filename() == "mtl_map.ini" || it->path().extension() == ".dat")
            if (const fs::path m = it->path().parent_path().parent_path(); m != folder && it->path().generic_u8string().find(u8"/campaign/") != std::u8string::npos) maps.push_back(m / "staredit" / "scenario.chk");
    std::sort(maps.begin(), maps.end());
    maps.erase(std::unique(maps.begin(), maps.end()), maps.end());
    for (const fs::path& map : maps) {
        ++missions, own += mod_data::mapHasData(folder, map);
        GameData of;
        if (!mod_data::open(of, game, folder, err, map)) check(false, "a mission opens", err);
        const auto light = mod_data::lighting(of);
        lights += light && !mod_data::lightingFile(of).empty();
        for (const char* dat : {"units", "weapons", "flingy", "upgrades", "techdata", "sprites", "orders", "portdata"}) {
            const auto mine = mod_data::table(of, dat), mods = mod_data::table(data, dat);
            if (!mine || !mods) continue;
            int d = mine->schema().entries != mods->schema().entries;
            for (const DatField& f : mine->schema().fields)
                if (const DatField* g = mods->field(f.name))
                    for (int e = f.first; e <= f.last; ++e) d += mine->value(f, e) != mods->value(*g, e);
            tables += d > 0, differ += d;
        }
        for (const std::string& n : mod_data::notes(of)) std::printf("     note: %s\n", n.c_str());
    }
    std::printf("     %d missions with files, %d with data that counts; %d have a light of their own; %d tables differ from the mod's, in %d values\n", missions, own, lights, tables, differ);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    madeUp();
    if (argc < 2) return std::puts("usage: sfx_list_test <new folder> [<StarCraft folder> [<a mod's folder> ...]]"), 2;
    if (fs::exists(argv[1]) && !fs::is_empty(argv[1])) return std::puts("the folder is not empty"), 2;
    fs::create_directories(argv[1]);
    languages(argv[1]);
    if (argc > 2) {
        GameData game;
        std::string err;
        check(game.open(argv[2], err), "the game's files open", err);
        if (!err.empty()) return 1;
        table(game);
        for (int i = 3; i < argc; ++i) ofMod(game, argv[i]);
    }
    std::printf("%s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
