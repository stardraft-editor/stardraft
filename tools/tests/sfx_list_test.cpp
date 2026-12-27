// The game's list of sounds and a mod's (stardraft/sfx_list.h), and the data of a mission (stardraft/mod_data.h).
// sfx_list_test [<StarCraft folder> [<a mod's folder> ...]]   (with a mod: its list, and each of its missions; nothing is written)
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "stardraft/dat_edit.h"
#include "stardraft/game_data.h"
#include "stardraft/mod_data.h"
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

static void table(const GameData& game) {
    std::string err;
    Bytes b;
    SfxList l;
    check(game.readFile("rez\\sfx.json", b, err) && l.read(b, err), "the game's list", err);
    Bytes out;
    check(l.write(l.sounds(), out, err) && out == b, "the game's list: byte for byte", err);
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
    if (argc > 1) {
        GameData game;
        std::string err;
        check(game.open(argv[1], err), "the game's files open", err);
        if (!err.empty()) return 1;
        table(game);
        for (int i = 2; i < argc; ++i) ofMod(game, argv[i]);
    }
    std::printf("%s\n", bad ? "FAILED" : "passed");
    return bad != 0;
}
