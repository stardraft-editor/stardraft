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
#include "stardraft/firegraft.h"
#include "stardraft/game_mod.h"
#include "stardraft/mission_choices.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_changes.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_interface.h"
#include "stardraft/mod_wires.h"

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
        const Bytes maps = DatTable::extendedFile("mapdata");
        files["arr\\mapdata.dat"] = Bytes(maps.end() - 65 * 4, maps.end());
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
static void le(Bytes& b, uint32_t v, int size) {
    for (int k = 0; k < size; ++k) b.push_back(uint8_t(v >> (8 * k)));
}
// A portdata.dat in the extended format with `n` portraits, all values 0.
static Bytes portraits(uint32_t n) {
    Bytes b = {'D', 'a', 't', '+'};
    le(b, 1, 2), le(b, 7, 2), le(b, n, 4), le(b, 6, 4);
    uint32_t at = 16 + 6 * 12;
    for (int id = 0; id < 6; ++id) {
        const int size = id < 2 ? 4 : 1;
        le(b, uint32_t(id), 2), le(b, size == 4 ? 2 : 0, 2), le(b, at, 4), le(b, n * uint32_t(size), 4), at += n * uint32_t(size);
    }
    b.resize(at, 0);
    return b;
}
// A .fgp file: the marine has a set with one button, which makes a medic, and no requirement of a barracks is left.
static Bytes firegraft() {
    Bytes b;
    const auto part = [&](const char* name, const Bytes& body) { b.insert(b.end(), name, name + 4), le(b, uint32_t(body.size()), 4), b.insert(b.end(), body.begin(), body.end()); };
    uint32_t make = 0;
    while (make < ButtonSets::actions().size() && std::string(ButtonSets::actions()[make].arg ? ButtonSets::actions()[make].arg : "") != "units") ++make;
    Bytes sets;
    le(sets, 1, 2), le(sets, 199, 1), le(sets, 1, 1);
    le(sets, 1, 2), le(sets, 0, 2), le(sets, 0, 4), le(sets, make, 4), le(sets, 0, 2), le(sets, 34, 2), le(sets, 0, 2), le(sets, 0, 2);
    part("FgPa", {'1', '.', '1', '6', '.', '1', 0}), part("Unit", {1, 0, 0, 1, 200, 0xFF, 0xFF, 0}), part("Buts", sets);
    part("UntR", {1, 0, 7, 2, 0x05, 0xFF, 0xFF, 0xFF, 1});
    for (const char* name : {"UpgR", "TecR", "TecU", "OrdR"}) part(name, {0, 0});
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
    error.clear();

    const auto load = [&](const char* folder, const std::string& language = {}) {
        ModChanges c;
        c.load(game, scratch / folder, language);
        return c;
    };
    const auto fileRows = [](const ModChanges& c) {
        std::string t;
        for (const ModChange& x : c.changes())
            if (x.kind == K::File) t += x.file + ";";
        return t;
    };
    {  // The extended set with no edit changes nothing, and a new unit counts on a map and in a trigger.
        const auto extended = [&](const char* folder, bool add) {
            GameMod m2;
            check(GameMod::create(scratch / folder, m2, error), "an extended mod", error);
            std::vector<DatTable> own2;
            for (const std::string& name : GameMod::extendedSet())
                if (const DatSchema* s = DatSchema::find(name)) {
                    own2.emplace_back();
                    check(own2.back().load(game, *s, error) && m2.loadTable(own2.back(), error), name, error);
                }
            std::vector<DatTable*> to;
            for (DatTable& t : own2) to.push_back(&t);
            check(m2.extend(to, error), "the extended set", error);
            for (DatTable& t : own2)
                if (add && t.schema().name == "units") check(t.addEntry(0, error) && t.schema().entries == 262 && m2.saveTable(t, error), "a new unit", error);
        };
        extended("extended", false);
        const ModChanges same = load("extended");
        check(same.changes().empty() && same.notes().empty(), "an extended mod with no edit changes nothing", list(same.changes()) + (same.notes().empty() ? "" : same.notes()[0]));
        extended("unit", true);
        const ModChanges more = load("unit");
        check(more.changes().size() == 1 && more.changes()[0].kind == K::New && more.changes()[0].at == DataEntry{"units", 261}, "the new unit is the one change", list(more.changes()));
        check(more.uses(mapUnits(game, Chk::parse(section("UNIT", unit(261, 0))))).count({"units", 261}) && !more.uses(mapUnits(game, Chk::parse(section("UNIT", unit(229, 0))))).count({"units", 229}), "a new unit on a map, and no group of units");
        {  // Fields that only the extended format has: their values in the game are the defaults of the format.
            const ModFolderFiles in(game, scratch / "extended");
            GameMod m2;
            DatTable t;
            check(m2.open(scratch / "extended", error) && t.load(game, *DatSchema::find("units"), error) && m2.loadTable(t, error), "units.dat again", error);
            const auto put2 = [&](const char* field, int e, uint32_t v) {
                const DatField* f = t.field(field);
                check(f != nullptr, std::string("a value of ") + field);
                if (f) t.set(*f, e, v);
            };
            put2("Button Set", 5, 0), put2("Linked Button Unit", 0, 34), put2("Command Icon", 34, 3);
            check(m2.saveTable(t, error), "a save", error);
            const ModChanges c = load("extended");
            const auto is = [&](size_t i, int e, const char* field, uint32_t was, uint32_t now) {
                return i < c.changes().size() && c.changes()[i].kind == K::Value && c.changes()[i].at == DataEntry{"units", e} && c.changes()[i].field == field && c.changes()[i].was == was && c.changes()[i].now == now;
            };
            const uint32_t linked = DatTable::extendedDefault("units", 0x45)[0], icon = DatTable::extendedDefault("units", 0x43)[34], set = DatTable::extendedDefault("units", 0x44)[5];
            check(c.changes().size() == 3 && is(0, 0, "Linked Button Unit", linked, 34) && is(1, 5, "Button Set", set, 0) && is(2, 34, "Command Icon", icon, 3), "changes of fields of the extended format", list(c.changes()));
        }
        trigger[320 + 24] = uint8_t(261 & 0xFF), trigger[320 + 25] = 261 >> 8, trigger[320 + 28] = 0, trigger[320 + 16] = 0;
        check(more.uses(mapUnits(game, Chk::parse(section("TRIG", trigger)))).count({"units", 261}), "a new unit of a trigger");
        // Two more portraits: each half has them at its end.
        ModFolderFiles(game, scratch / "unit").write("arr\\portdata.dat", portraits(112), error);
        std::string at;
        const ModChanges ports = load("unit");
        for (const ModChange& c : ports.changes())
            if (c.at.first == "portdata") at += std::to_string(c.at.second) + (c.kind == K::New ? "n " : " ");
        check(at == "110n 111n 222n 223n ", "new portraits", at + (ports.notes().empty() ? "" : ports.notes()[0]));
        check(ports.uses(mapUnits(game, Chk::parse(section("UNIT", unit(0, 0))))).count({"portdata", 112}), "a unit's talking portrait");
    }
    {  // A .fgp file, with a name that no code page has.
        const std::string name = "firegraft\\\xED\x95\x9C\xEA\xB8\x80\xC3\xB6.fgp";
        fs::create_directories(scratch / "fgp" / "arr");
        const ModFolderFiles in(game, scratch / "fgp");
        in.write(name, firegraft(), error);
        const ModChanges c = load("fgp");
        const auto count = [&](const ModChanges& of2, const std::string& dat) { return std::count_if(of2.changes().begin(), of2.changes().end(), [&](const auto& x) { return x.at.first == dat; }); };
        check(count(c, "buttons") == 1 && count(c, "units") > 0 && fileRows(c).empty(), "the buttons and requirements of a .fgp file", list(c.changes()) + (c.notes().empty() ? "" : c.notes()[0]));
        check(c.uses(mapUnits(game, Chk::parse(section("UNIT", unit(0, 0))))).count({"units", 34}), "what a button of a .fgp file makes");
        in.write(name, bytes("x"), error);
        const ModChanges bad1 = load("fgp");
        check(fileRows(bad1) == name + ";" && !count(bad1, "buttons") && !bad1.notes().empty(), "a .fgp file that cannot be read is under the other files", list(bad1.changes()));
        in.write("arr\\buttons.dat", bytes("x"), error);
        check(fileRows(load("fgp")) == "arr\\buttons.dat;" + name + ";", "a buttons.dat that cannot be read too", list(load("fgp").changes()));
    }
    {  // The texts and sounds of one language.
        fs::create_directories(scratch / "lang" / "arr");
        const ModFolderFiles in(game, scratch / "lang");
        const auto texts = [&](const std::string& marine) { return bytes("[\n{\"id\": \"FIRST_UNIT_STRING\", \"Key\": \"FIRST_UNIT_STRING\", \"Value\": \"" + marine + "\"}\n]\n"); };
        const std::string ko = "locales\\koKR\\Assets\\rez\\", ru = "locales\\ruRU\\Assets\\rez\\stat_txt.json";
        in.write("rez\\stat_txt.json", texts("Rifleman"), error), in.write(ko + "stat_txt.json", texts("Korean"), error), in.write(ru, texts("Russian"), error), in.write(ko + "sfx.json", bytes(sounds), error);
        const auto text = [](const ModChanges& c) {
            for (const ModChange& x : c.changes())
                if (x.kind == K::Text) return x.nowText;
            return std::string();
        };
        const auto sound = [](const ModChanges& c) { return std::any_of(c.changes().begin(), c.changes().end(), [](const auto& x) { return x.kind == K::Sound; }); };
        const auto lists = [&](const ModChanges& c, const std::string& f) { return (";" + fileRows(c)).find(";" + f + ";") != std::string::npos; };
        const ModChanges plain = load("lang"), korean = load("lang", "koKR");
        check(text(plain) == "Rifleman" && lists(plain, ko + "stat_txt.json") && lists(plain, ru) && !lists(plain, "rez\\stat_txt.json"), "the texts for all languages, and the other languages' files", list(plain.changes()));
        check(text(korean) == "Korean" && !lists(korean, ko + "stat_txt.json") && lists(korean, ru) && lists(korean, "rez\\stat_txt.json") && sound(korean) && !lists(korean, ko + "sfx.json"), "the texts and sounds of one language", list(korean.changes()));
    }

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
        {  // The pictures and the colors of the tabs Icons, Wireframes, Interface and Colors.
            const fs::path at = scratch / "pictures";
            fs::create_directories(at / "arr");
            const ModFolderFiles to(real, at);
            const auto same = [&](const std::string& name) { check(real.readFile(name, b, error) && to.write(name, b, error), name, error); };
            for (const char* s : {"", "HD2\\", "SD\\"})
                for (const char* n : {"unit\\cmdicons\\cmdicons.dds.grp", "cursor\\arrow.dds.grp", "game\\icons.dds.grp"}) same(std::string(s) + n);
            same("SD\\unit\\wirefram\\grpwire.dds.grp"), same(PlayerColors::kUnits), same(PlayerColors::kMinimap);
            ModChanges c;
            c.load(real, at);
            check(c.changes().empty() && c.notes().empty(), "the game's own pictures are no change", list(c.changes()) + (c.notes().empty() ? "" : c.notes()[0]));
            ArtPicture red;
            red.width = red.height = 64, red.rgba.assign(64 * 64 * 4, 255);
            for (size_t i = 0; i < red.rgba.size(); i += 4) red.rgba[i + 1] = red.rgba[i + 2] = 0, red.rgba[i + 3] = i < 1024 ? 0 : 255;  // (its first lines: no pixels)
            ModFileChanges set;
            const ModInterface art(real, at);
            const int gas = interfaceCursors() + 1;
            std::vector<int> scales;
            PlayerColors colors;
            bool ok = art.set(interfacePictures()[0].file, {}, red, set, error) && art.set("game\\icons", {interfacePictures()[size_t(gas)].frame}, red, set, error);
            for (const auto& [name, bytes2] : set) ok = ok && to.write(name, bytes2, error);
            ok = ok && ModArt(real, at).setIcon(5, red, error) && ModWires(real, at).set(WireKind::Group, 7, red, 7, scales, error);
            set.clear();
            ok = ok && colors.load(real, at, error) && colors.setMinimap(1, PlayerColors::choices()[3], set, error);
            for (const auto& [name, bytes2] : set) ok = ok && to.write(name, bytes2, error);
            check(ok, "a picture of each kind", error);
            c.load(real, at);
            std::string got;
            for (const ModChange& x : c.changes()) got += x.at.first + " " + std::to_string(x.at.second) + " " + x.field + (x.kind == K::Other ? "; " : "? ") + x.file;
            check(got == "icons 5 ; wireframes 7 Group; interface 0 ; interface " + std::to_string(gas) + " ; colors 1 ; ", "each is an entry, and no file is left", got);
            check(to.write("cursor\\arrow.dds.grp", bytes("x"), error), "a damaged file", error);
            c.load(real, at);
            check(!c.notes().empty() && fileRows(c).find("cursor\\arrow.dds.grp") != std::string::npos, "it is under the other files", fileRows(c));
        }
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
