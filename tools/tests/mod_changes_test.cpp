// What a mod changes, and what a map uses of the game's data (stardraft/mod_changes.h).
// mod_changes_test <new folder> [<StarCraft folder>]
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"
#include "stardraft/mission_choices.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_changes.h"
#include "stardraft/mod_files.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() ? "" : (": " + more).c_str());
    bad += !ok;
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

static void put(Bytes& file, const std::string& dat, const std::string& field, int entry, uint32_t v) {
    for (const DatField& f : DatSchema::find(dat)->fields)
        if (f.name == field)
            for (int k = 0; k < f.size; ++k) file[f.fileOffset + size_t(entry - f.first) * f.stride() + size_t(k)] = uint8_t(v >> (8 * k));
}

// A game whose .dat files are zeros but for a few values: marine (0), medic (34) and barracks (111).
class TestGame : public FileSource {
public:
    std::map<std::string, Bytes> files;
    TestGame() {
        for (const DatSchema& sc : DatSchema::all()) files["arr\\" + sc.name + ".dat"] = Bytes(sc.fileSize, 0);
        Bytes& units = files["arr\\units.dat"];
        for (int u = 0; u < 228; ++u) put(units, "units", "Ground Weapon", u, 130), put(units, "units", "Air Weapon", u, 130), put(units, "units", "Subunit 1", u, 228), put(units, "units", "Subunit 2", u, 228);
        put(units, "units", "Ground Weapon", 0, 5), put(units, "units", "Graphics", 0, 7);
        put(units, "units", "What Sound Start", 0, 20), put(units, "units", "What Sound End", 0, 23);
        put(files["arr\\flingy.dat"], "flingy", "Sprite", 7, 8), put(files["arr\\sprites.dat"], "sprites", "Image File", 8, 9), put(files["arr\\weapons.dat"], "weapons", "Damage Upgrade", 5, 3);
        std::string sounds = "{\"sfx\": {\n\"original\": [";
        for (int i = 0; i < DatSchema::find("sfxdata")->entries; ++i)
            sounds += std::string(i ? "," : "") + "\n{\"filePath\": \"" + (i ? "a/s" + std::to_string(i) + ".wav" : "(null)") + "\", \"id\": \"S" + std::to_string(i) + "\", \"priority\": 1}";
        files["locales\\enUS\\Assets\\rez\\sfx.json"] = files["rez\\sfx.json"] = bytes(sounds + "\n]\n}}\n");
        files["locales\\enUS\\Assets\\rez\\stat_txt.json"] = bytes("[\n{\"id\": \"FIRST_UNIT_STRING\", \"Key\": \"FIRST_UNIT_STRING\", \"Value\": \"Marine\"},\n{\"id\": \"U1\", \"Key\": \"U1\", \"Value\": \"Ghost\"}\n]\n");
    }
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        const auto it = files.find(name);
        return it == files.end() ? (error = "not there: " + name, false) : (out = it->second, true);
    }
    bool hasFile(const std::string& name, uint64_t*) const override { return files.count(name) > 0; }
    std::vector<std::string> listFiles() const override { return {}; }
};

static Bytes section(const char* name, const Bytes& data) {
    Bytes b(name, name + 4);
    for (int k = 0; k < 4; ++k) b.push_back(uint8_t(data.size() >> (8 * k)));
    b.insert(b.end(), data.begin(), data.end());
    return b;
}
static Bytes unit(int type, int owner) {
    Bytes b(36, 0);
    b[8] = uint8_t(type), b[9] = uint8_t(type >> 8), b[16] = uint8_t(owner);
    return b;
}
static std::string list(const std::vector<ModChange>& all) {
    std::string t;
    for (const ModChange& c : all) t += c.at.first + ":" + std::to_string(c.at.second) + " " + c.field + c.file + " " + std::to_string(c.was) + ">" + std::to_string(c.now) + c.wasText + ">" + c.nowText + "; ";
    return t;
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: mod_changes_test <new folder> [<StarCraft folder>]"), 2;
    const fs::path scratch = argv[1];
    if (fs::exists(scratch) && !fs::is_empty(scratch)) return std::puts("the folder is not empty"), 2;
    fs::create_directories(scratch / "mod" / "arr");
    auto own = std::make_unique<TestGame>();
    Bytes units = own->files["arr\\units.dat"], weapons = own->files["arr\\weapons.dat"];
    std::string sounds(own->files["rez\\sfx.json"].begin(), own->files["rez\\sfx.json"].end());
    GameData game;
    game.open(std::move(own));
    const ModFolderFiles files(game, scratch / "mod");
    std::string error;
    using K = ModChange::Kind;

    ModChanges none;
    none.load(game, scratch / "mod");
    check(none.changes().empty(), "an empty mod changes nothing", list(none.changes()));

    put(units, "units", "Hit Points", 0, 256), put(units, "units", "Hit Points", 34, 512), put(units, "units", "Armor", 99, 3);
    put(weapons, "weapons", "Damage Amount", 5, 9);
    sounds.replace(sounds.find("a/s22.wav"), 9, "new/x.wav");
    files.write("arr\\units.dat", units, error), files.write("arr\\weapons.dat", weapons, error), files.write("rez\\sfx.json", bytes(sounds), error);
    files.write("rez\\stat_txt.json", bytes("[\n{\"id\": \"FIRST_UNIT_STRING\", \"Key\": \"FIRST_UNIT_STRING\", \"Value\": \"Rifleman\"}\n]\n"), error);
    for (const char* f : {"anim\\main_009.anim", "HD2\\anim\\main_009.anim", "anim\\main_010.anim", "sound\\new\\x.wav", "rez\\other.txt", ".stardraft\\x.txt", "campaign\\terran\\terran01\\staredit\\wav\\a.wav", "locales\\koKR\\Assets\\rez\\estt01.txt"})
        files.write(f, bytes("x"), error);
    ModChanges mod;
    mod.load(game, scratch / "mod");
    const auto& all = mod.changes();
    std::string notes;
    for (const auto& n : mod.notes()) notes += n + "; ";
    const auto of = [&](const DataEntry& e, const std::string& field = {}) { return std::find_if(all.begin(), all.end(), [&](const auto& c) { return c.at == e && (field.empty() || c.field == field); }); };
    const auto has = [&](const DataEntry& e) { return of(e) != all.end(); };
    check(has({"units", 0}) && of({"units", 0})->field == "Hit Points" && of({"units", 0})->was == 0 && of({"units", 0})->now == 256 && has({"units", 34}) && has({"units", 99}) && of({"weapons", 5})->now == 9, "values of .dat files", list(all) + notes);
    check(has({"sfxdata", 22}) && of({"sfxdata", 22})->kind == K::Sound && of({"sfxdata", 22})->nowText == "new/x.wav" && of({"sfxdata", 22})->wasText == "a/s22.wav", "a sound");
    check(has({"strings", 1}) && of({"strings", 1})->nowText == "Rifleman" && of({"strings", 1})->wasText == "Marine", "a text");
    check(std::count_if(all.begin(), all.end(), [](const auto& c) { return c.kind == K::EntryFile && c.at == DataEntry{"images", 9}; }) == 2 && std::count_if(all.begin(), all.end(), [](const auto& c) { return c.kind == K::EntryFile && c.at == DataEntry{"sfxdata", 22}; }) == 1, "files of entries");
    check(std::count_if(all.begin(), all.end(), [](const auto& c) { return c.kind == K::File; }) == 3 && all.back().kind == K::File, "the other files, at the end", list(all));

    CampaignMission m;
    m.map = "campaign\\terran\\terran01\\staredit\\scenario.chk", m.texts = "rez\\estt01.txt";
    check(missionOwns(m, "campaign\\terran\\terran01\\staredit\\wav\\a.wav") && missionOwns(m, "locales\\koKR\\Assets\\rez\\estt01.txt") && missionOwns(m, "locales\\enUS\\Assets\\Campaign\\Terran\\Terran01\\arr\\units.dat") && !missionOwns(m, "rez\\other.txt") &&
              !missionOwns(m, "campaign\\terran\\terran010\\staredit\\scenario.chk"),
          "a mission's own files");

    const auto usesOf = [&](const Bytes& chk, const MissionChoices* choices = nullptr) { return mod.uses(mapUnits(game, Chk::parse(chk), choices)); };
    std::set<DataEntry> use = usesOf(section("UNIT", unit(0, 0)));
    check(use.count({"units", 0}) && use.count({"weapons", 5}) && use.count({"upgrades", 3}) && use.count({"flingy", 7}) && use.count({"sprites", 8}) && use.count({"images", 9}) && use.count({"sfxdata", 22}) && use.count({"strings", 1}) && !use.count({"units", 34}) &&
              !use.count({"weapons", 130}) && !use.count({"images", 10}),
          "a placed unit leads to its weapon, graphics, sounds and name");
    check(!usesOf({}).count({"units", 0}), "an empty map uses no units");

    // A trigger for player 2 that makes a medic for force 1; player 2 is in force 2, player 1 in force 1.
    Bytes trigger(2400, 0);
    trigger[320 + 26] = 44, trigger[320 + 16] = 18, trigger[320 + 24] = 34, trigger[320 + 27] = 1, trigger[2372 + 1] = 1;
    Bytes chk = section("OWNR", Bytes{6, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    for (const Bytes& s : {section("FORC", Bytes{0, 1, 2, 3, 0, 0, 0, 0}), section("TRIG", trigger)}) chk.insert(chk.end(), s.begin(), s.end());
    MapUnits who = mapUnits(game, Chk::parse(chk));
    check(who.units[0].count(34) && !who.units[1].count(34) && !who.units[4].count(34) && usesOf(chk).count({"units", 34}), "units of a trigger, for a force");
    trigger[320 + 28] = 2;
    check(!usesOf(section("TRIG", trigger)).count({"units", 34}), "an action that is off does nothing");

    MissionChoices choices;
    choices.read(bytes("[control:-700 choice:1]\r\nname = Easy\r\nspawn 34 10 10 3\r\n"), error);
    who = mapUnits(game, Chk::parse(Bytes{}), &choices);
    check(who.units[2].count(34) && usesOf({}, &choices).count({"units", 34}), "a unit of a choice", error);

    if (argc > 2) {
        GameData real;
        if (!real.open(fs::path(argv[2]), error)) return std::printf("cannot open StarCraft: %s\n", error.c_str()), 1;
        fs::create_directories(scratch / "real" / "arr");
        const ModFolderFiles in(real, scratch / "real");
        ModChanges lens;
        lens.load(real, scratch / "real");
        check(lens.changes().empty() && lens.notes().empty(), "an empty mod changes nothing of the game", list(lens.changes()) + (lens.notes().empty() ? "" : lens.notes()[0]));
        Bytes b;
        bool from = false;
        for (const auto& mission : campaignMissions(real, in)) {
            if (mission.map.empty() || !campaignRead(real, in, mission.map, b, from, error)) continue;
            const auto u = lens.uses(mapUnits(real, Chk::parse(b)));
            const size_t n = size_t(std::count_if(u.begin(), u.end(), [](const auto& e) { return e.first == "units"; }));
            std::printf("      %s: %zu units, %zu entries%s\n", mission.name.c_str(), n, u.size(), u.count({"units", 7}) ? ", SCV" : "");
            if (mission.name == "WASTELAND") {
                check(u.count({"units", 0}) && u.count({"units", 7}) && u.count({"weapons", 0}) && u.count({"units", 32}) == 0 && u.count({"units", 12}) == 0, "Wasteland: marines and SCVs, no firebats and battlecruisers");
                check(u.count({"units", 37}) && u.count({"strings", 1}) && u.count({"techdata", 19}) == 0, "zerglings, and no storm");
            }
        }
    }
    std::printf("%d failed\n", bad);
    return bad ? 1 : 0;
}
