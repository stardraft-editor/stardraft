// .dat editing end to end: the generated field layout against the game's files, edits to memory
// writes, saving and loading, and a project compiled with the edits by euddraft.
//
// usage: dat_test <install dir> <a Brood War map (.scx)> <scratch dir>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "stardraft/classic_settings.h"
#include "stardraft/dat_checks.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/dat_preview.h"
#include "stardraft/sprites.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/units.h"
#include "stardraft/wireframes.h"
#include "raw_mpq.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

int main(int argc, char** argv) {
    if (argc < 4) return std::fprintf(stderr, "usage: dat_test <install dir> <map.scx> <scratch dir>\n"), 2;
    std::string err;
    GameData data;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;

    // Every .dat the editor knows loads at the size its layout adds up to.
    for (const auto& s : DatSchema::all()) {
        DatTable t;
        check(t.load(data, s, err), s.name + ".dat loads (" + std::to_string(s.fileSize) + " bytes, " + std::to_string(s.fields.size()) +
                                        " fields)" + (err.empty() ? "" : ": " + err));
        err.clear();
    }

    // units.dat read through the layout agrees with the map editor's own units.dat reader.
    const DatSchema& us = *DatSchema::find("units");
    DatTable units;
    units.load(data, us, err);
    UnitTypes types;
    types.load(data, err);
    auto field = [&](const char* name) -> const DatField& {
        for (const auto& f : us.fields)
            if (f.name == name) return f;
        std::fprintf(stderr, "no field %s\n", name);
        std::exit(1);
    };
    const DatField &hp = field("Hit Points"), &flags = field("Special Ability Flags"), &pw = field("StarEdit Placement Box Width"),
                   &ph = field("StarEdit Placement Box Height"), &sl = field("Unit Size Left"), &sd = field("Unit Size Down"),
                   &size = field("Unit Size");
    int mismatches = 0;
    for (int u = 0; u < 228; ++u) {
        const UnitType& t = types[uint16_t(u)];
        mismatches += units.value(hp, u) != t.hitPoints || units.value(flags, u) != t.flags || units.value(pw, u) != t.placementWidth ||
                      units.value(ph, u) != t.placementHeight || units.value(sl, u) != t.sizeLeft || units.value(sd, u) != t.sizeDown;
    }
    check(mismatches == 0, "all 228 units: hit points, flags, placement box and collision box match (" + std::to_string(mismatches) + " differ)");
    check(hp.memory == 0x662350 && pw.memory + 2 == ph.memory && pw.stride() == 4, "memory layout: hit points at 0x662350, placement box interleaved");

    // Edits: Marine hit points 40 -> 60, Marine unit size Small -> Large; one changed byte inside a dword.
    check(units.value(hp, 0) == 40 * 256 && units.value(size, 0) == 1, "marine: 40 hit points, Small");
    units.set(hp, 0, 60 * 256);
    units.set(size, 0, 3);
    check(units.changedCount() == 2 && units.entryChanged(0) && !units.entryChanged(1), "two values changed, on the marine only");
    const std::string script = units.editsScript();
    std::printf("%s", script.c_str());
    check(script.find("SetMemory(0x662350, SetTo, 0x00003C00);") != std::string::npos, "hit points: a full dword write");
    const uint32_t sizeAddr = size.memory;
    char want[80];
    std::snprintf(want, sizeof want, "SetMemoryX(0x%06X, SetTo, 0x%08X, 0x%08X);", sizeAddr & ~3u, 3u << (8 * (sizeAddr & 3)), 0xFFu << (8 * (sizeAddr & 3)));
    check(script.find(want) != std::string::npos, std::string("unit size: one masked byte (") + want + ")");

    // Saved as a standard .dat and read back; no edits, no file.
    const fs::path scratch = argv[3];
    fs::create_directories(scratch);
    const fs::path edits = scratch / "units.dat";
    check(units.saveEdits(edits, err) && fs::file_size(edits) == us.fileSize, "edits saved as a complete units.dat");
    DatTable back;
    back.load(data, us, err);
    check(back.loadEdits(edits, err) && back.value(hp, 0) == 60 * 256 && back.changedCount() == 2, "and read back");
    units.reset(hp, 0), units.reset(size, 0);
    check(units.saveEdits(edits, err) && !fs::exists(edits), "with no edits left the file is removed");
    units.set(hp, 0, 60 * 256), units.set(size, 0, 3);

    // Strings, requirements and button sets.
    StatTxt strings;
    check(strings.load(data, err) && strings.count() > 1500, "stat_txt.tbl: " + std::to_string(strings.count()) + " strings");
    check(strings.build().size() <= strings.capacity(), "unchanged strings rebuild to no more than the game's size (" +
                                                          std::to_string(strings.build().size()) + " of " + std::to_string(strings.capacity()) + ")");
    check(strings.stock(0) == "Terran Marine", "string 0 is the Marine's name");
    check(StatTxt::unescape(StatTxt::escape(std::string("a<b\\x\x01\x05c\nd"))) == std::string("a<b\\x\x01\x05c\nd"), "escape and unescape agree");
    strings.set(0, "Space Marine");
    Requirements reqs;
    check(reqs.used() <= Requirements::capacity(), "the game's requirements fit (" + std::to_string(reqs.used()) + " of " +
                                                    std::to_string(Requirements::capacity()) + " bytes)");
    check(reqs.list(0, 0).used && reqs.list(0, 0).ops.size() == 3 && reqs.list(0, 0).ops[0] == RequirementOp{0xFF02, 111},
          "Marine: the current unit is a Barracks, then two more steps");
    {
        std::string e;
        check(reqs.editsScript(e).empty() && e.empty(), "no requirement edits: no code");
    }
    {  // (GitHub #229: every entry of every kind set to Always fits; they share one empty list a kind)
        Requirements all;
        for (int k = 0; k < Requirements::kKinds; ++k)
            for (int e = 0; e < Requirements::kind(k).entries; ++e) {
                RequirementList l;
                l.used = true;
                all.set(k, e, l);
            }
        std::string e;
        const std::string script = all.editsScript(e);
        check(e.empty() && !script.empty() && all.used() <= Requirements::capacity(),
              "requirements: every entry Always fits (" + std::to_string(all.used()) + " bytes) " + e);
    }
    RequirementList marine = reqs.list(0, 0);
    marine.ops.push_back({0xFF03, 112});  // must have an Academy
    reqs.set(0, 0, marine);
    ButtonSets buttons;
    check(buttons.set(7).size() == 9 && buttons.set(7)[0].pos == 1 && ButtonSets::action(buttons.set(7)[0].action), "SCV: nine buttons, functions known");
    std::vector<Button> scv = buttons.set(7);
    scv.pop_back();
    {  // A new button at the end goes to its place, and after the ones that are there.
        std::vector<Button> bs = {{1, 0}, {2, 0}, {9, 0}, {9, 1}, {2, 1}};
        check(ButtonSets::sortPlaces(bs, 4) == 2 && bs[1].icon == 0 && bs[2].pos == 2 && bs[2].icon == 1 && bs[3].icon == 0 && bs[4].icon == 1 && ButtonSets::sortPlaces(bs, 4) == 4,
              "buttons in the order of their places");
    }
    {  // A project's set keeps its order, and the game's list has the order of the places.
        ButtonSets b;
        std::vector<Button> bs = b.set(7);
        bs.push_back(bs[0]);
        b.set(7, bs);
        const auto order = b.gameOrder();
        const std::string code = b.editsScript();
        const auto line = [](const Button& x) {
            char s[64];
            std::snprintf(s, sizeof s, "0x%08X, 0x%08X, 0x%08X", unsigned(x.pos | x.icon << 16), unsigned(x.condition), unsigned(x.action));
            return std::string(s);
        };
        check(b.set(7).back() == bs[0] && order.size() == 1 && order.count(7) && order.at(7).size() == bs.size() && order.at(7)[0] == 0 && order.at(7).back() == 1 && order.at(7)[1] == 2 &&
                  code.find(line(bs[0])) < code.find(line(bs[1])) && code.rfind(line(bs[0])) < code.find(line(bs[1])),
              "buttons: the order of the game's list");
        b.setUnitSet(0, 7);
        check(b.gameOrder().count(0) && b.gameOrder().at(0) == order.at(7), "buttons: a unit that uses the set has the set's order");
        b.setUnitSet(0, 0);
        b.reset(7);
        check(b.gameOrder().empty(), "buttons: no order for the game's own sets");
    }
    buttons.set(7, scv);
    buttons.setUnitSet(0, 7);  // the Marine shows the SCV's (changed) card
    UnitLooks looks;
    check(looks.stockStatus(0) == 0x424980 && looks.stockDisplay(0) == 0x426F50 && UnitLooks::kindOf(looks.status(106), looks.display(106)) &&
              std::string(UnitLooks::kindOf(looks.status(106), looks.display(106))->name) == "Building",
          "status panels: a Marine's is a unit's, a Command Center's a building's");
    // R13: every unit's status panel has a name; the rank titles are stat_txt.tbl strings.
    {
        int unnamed = 0;
        for (int u = 0; u < UnitLooks::kUnits; ++u) unnamed += !UnitLooks::kindOf(looks.stockStatus(u), looks.stockDisplay(u));
        check(unnamed == 0, "status panels: every unit's has a name (" + std::to_string(unnamed) + " have none)");
        const DatField* rank = units.field("Rank/Sublabel");
        auto title = [&](int v) { return strings.stock(UnitLooks::kRankString - 1 + v); };
        check(rank && units.value(*rank, 0) == 2 && title(2) == "Private" && units.value(*rank, 32) == 4 && title(4) == "Corporal" &&
                  units.value(*rank, 1) == 5 && title(5) == "Specialist" && units.value(*rank, 20) == 17 && title(17) == "Marshall" &&
                  title(1) == "Private" && title(UnitLooks::kRanks - 1) == "Admiral",
              "ranks: Marine Private, Firebat Corporal, Ghost Specialist, Jim Raynor Marshall; 1 to 22 are Private to Admiral (" +
                  (rank ? title(2) + ", " + title(4) + ", " + title(5) + ", " + title(17) + ", " + title(22) : "") + ")");
        int maxRank = 0;
        for (int u = 0; u < UnitLooks::kUnits && rank; ++u) maxRank = std::max(maxRank, int(units.value(*rank, u)));
        check(maxRank < UnitLooks::kRanks, "ranks: the game's units use only named titles (largest " + std::to_string(maxRank) + ")");
    }
    // R13: the wireframes decode (SD and HD2), each a plausible picture.
    for (bool hd : {false, true}) {
        const char* q = hd ? "HD2" : "SD";
        Wireframes single, group, transport;
        std::string e1, e2, e3;
        const bool loaded = single.load(data, WireKind::Single, hd, false, e1) && group.load(data, WireKind::Group, hd, false, e2) &&
                            transport.load(data, WireKind::Transport, hd, false, e3);
        check(loaded && single.count() == UnitLooks::kWireframes && group.count() == UnitLooks::kGroupWireframes &&
                  transport.count() == UnitLooks::kTransportWireframes,
              std::string(q) + " wireframes: 228 single, 131 group, 106 transport (" + e1 + e2 + e3 + ")");
        if (!loaded) continue;
        const int box = hd ? 128 : 64;
        for (auto [u, name] : {std::pair{0, "Marine"}, {5, "Siege Tank"}, {72, "Carrier"}}) {
            const Sprite* s = single.picture(u, u == 72);
            int opaque = 0, green = 0, blue = 0;
            for (size_t i = 0; s && i + 3 < s->rgba.size(); i += 4)
                if (s->rgba[i + 3] > 128) {
                    ++opaque;
                    green += s->rgba[i + 1] > 2 * std::max(s->rgba[i], s->rgba[i + 2]) && s->rgba[i + 1] > 100;
                    blue += s->rgba[i + 2] > 2 * std::max(s->rgba[i], s->rgba[i + 1]) && s->rgba[i + 2] > 100;
                }
            const int area = s ? s->width * s->height : 0;
            check(s && s->width == box && s->height == box && opaque > area / 10 && opaque < area * 3 / 4 && green > opaque / 4 &&
                      (u == 72) == (blue > 0),
                  std::string(q) + " wireframe of the " + name + ": " + (s ? std::to_string(s->width) + "x" + std::to_string(s->height) : "none") +
                      ", " + std::to_string(opaque) + " pixels, " + std::to_string(green) + " green, " + std::to_string(blue) + " blue (shields)");
        }
        const Sprite* g = group.picture(5, false);
        const Sprite* t = transport.picture(0, false);
        check(g && g->width >= box / 4 && g->width <= box / 2 && t && t->width >= box / 4 && t->width <= box,
              std::string(q) + " group and transport wireframes: Siege Tank " + (g ? std::to_string(g->width) + "x" + std::to_string(g->height) : "none") +
                  ", Marine " + (t ? std::to_string(t->width) + "x" + std::to_string(t->height) : "none"));
    }
    {
        UnitLooks::Unit m;
        m.status = 0x425180, m.display = 0x427890, m.wireframe = 37, m.groupWireframe = 5, m.transportWireframe = 7;
        looks.set(0, m);
    }

    // D.4: portdata.dat (idle and talking portraits in two arrays each) and sfxdata.dat (its memory stops a map).
    DatTable port, sfx;
    check(port.load(data, *DatSchema::find("portdata"), err) && sfx.load(data, *DatSchema::find("sfxdata"), err), "portdata.dat and sfxdata.dat load");
    const DatField *portFile = port.field("Portrait File"), *smkChange = port.field("SMK Change"), *idleUnknown = port.field("Unknown1");
    const DatField *soundFile = sfx.field("Sound File"), *sfxFlags = sfx.field("Flags");
    check(portFile && smkChange && idleUnknown && portFile->address(0) == 0x655C58 && portFile->address(109) == 0x655C58 + 4 * 109 &&
              portFile->address(110) == 0x655E80 && smkChange->address(0) == 0x655E10 && smkChange->address(115) == 0x6560A8 + 5 &&
              idleUnknown->address(110) == 0x656118,
          "portdata.dat: idle values at 0x655C58 / 0x655E10 / 0x656038, talking values at 0x655E80 / 0x6560A8 / 0x656118");
    check(portFile && portFile->memoryRanges().size() == 2 && portFile->memoryRanges()[1] == std::pair<uint32_t, uint32_t>{0x655E80, 0x655E80 + 440},
          "portdata.dat Portrait File: two memory ranges");
    check(soundFile && sfxFlags && !sfxFlags->flags.empty() && sfxFlags->flags[0] == "Preload", "sfxdata.dat: Flags has its bit names");
    bool sfxStops = true;
    for (const DatField& f : sfx.schema().fields) sfxStops = sfxStops && sfx.stopsMap(f);
    check(sfxStops && portFile && !port.stopsMap(*portFile) && smkChange && port.stopsMap(*smkChange) && idleUnknown && port.stopsMap(*idleUnknown) &&
              !units.stopsMap(units.schema().fields[0]),
          "the fields that stop a map: all of sfxdata.dat, portdata.dat but Portrait File");
    if (portFile && smkChange && soundFile && sfxFlags) {
        port.set(*portFile, 0, port.stock(*portFile, 1));        // idle: the Marine's portrait shows the Ghost's
        port.set(*portFile, 110, port.stock(*portFile, 111));    // talking
        port.set(*smkChange, 115, port.stock(*smkChange, 115) ^ 1);
        const std::string pCode = port.editsScript();
        std::printf("%s", pCode.c_str());
        char w1[64], w2[64];
        std::snprintf(w1, sizeof w1, "SetMemory(0x655C58, SetTo, 0x%08X);", unsigned(port.stock(*portFile, 1)));
        std::snprintf(w2, sizeof w2, "SetMemory(0x655E80, SetTo, 0x%08X);", unsigned(port.stock(*portFile, 111)));
        check(pCode.find(w1) != std::string::npos && pCode.find(w2) != std::string::npos && pCode.find("0x6560A") == std::string::npos && port.writtenCount() == 2,
              "portdata edits: idle and talking portraits written at their own arrays, SMK Change left out");
        for (int e = 1; e <= 7; ++e) sfx.set(*soundFile, e, sfx.stock(*soundFile, e) + 1);
        const auto pNotes = port.editNotes(), sNotes = sfx.editNotes();
        for (const auto& m : sNotes) std::printf("      %s\n", m.c_str());
        check(sfx.changedCount() == 7 && sfx.writtenCount() == 0 && sfx.editsScript().find("SetMemory") == std::string::npos, "sound edits: no writes");
        check(pNotes.size() == 1 && pNotes[0].find("SMK Change") != std::string::npos && pNotes[0].find("entry 115)") != std::string::npos && sNotes.size() == 1 &&
                  sNotes[0].find("entry 1, 2, 3, 4, 5 and 2 more)") != std::string::npos && units.editNotes().empty(),
              "a note per field that Build leaves out, with its entries");
    }

    // A project with the edits, compiled by euddraft.
    const fs::path projParent = scratch / "projects";
    std::error_code ec;
    fs::remove_all(projParent, ec);
    EudProject pr;
    check(EudProject::create(projParent, "DatTest", argv[2], pr, err), "project created" + (err.empty() ? "" : ": " + err));
    check(units.saveEdits(pr.datFile("units"), err) && pr.writeGenerated({&units, &port, &sfx}, err), "edits saved and code generated in the project");
    check(fs::exists(pr.folder() / "generated" / "portdata.eps") && !fs::exists(pr.folder() / "generated" / "sfxdata.eps"),
          "portdata.eps written; no sfxdata.eps (only edits that stop a map)");
    // Copies that OneDrive leaves after a conflict (PRJ-125), and another source map (PRJ-124).
    {
        const fs::path dir = projParent / "SyncTest";
        EudProject sync, again;
        check(EudProject::create(projParent, "SyncTest", argv[2], sync, err), "project for the sync copies" + (err.empty() ? "" : ": " + err));
        check(sync.syncCopies({"My-PC"}).empty(), "a new project has no sync copies");
        fs::create_directories(dir / "dat", ec);
        for (const char* f : {"triggers.json", "triggers-My-PC.json", "Triggers-MY-PC-2.json", "triggers-old.json", "triggers-My-PC-old.json", "triggers-Other.json", "notes-My-PC.txt",
                              "SyncTest-My-PC.scx", "SyncTest-My-PC.scm", "project-My-PC.stardraft", "dat/units-My-PC.dat", "scripts/main-My-PC.eps"})
            std::ofstream(dir / f, std::ios::binary) << "x";
        std::string found;
        for (const auto& c : sync.syncCopies({"", "My-PC"})) found += c.copy.lexically_relative(dir).generic_string() + "|";
        check(found == "SyncTest-My-PC.scx|Triggers-MY-PC-2.json|dat/units-My-PC.dat|project-My-PC.stardraft|scripts/main-My-PC.eps|triggers-My-PC.json|", "the sync copies of this computer: " + found);
        for (const auto& c : sync.syncCopies({"My-PC"}))
            if (c.copy.filename() == "Triggers-MY-PC-2.json") check(c.file == dir / "triggers.json", "a copy names its file");
        const fs::path b1 = EudProject::backupPath(dir / "triggers-My-PC.json", dir / "triggers.json");
        std::ofstream(b1, std::ios::binary) << "x";
        const fs::path b2 = EudProject::backupPath(dir / "triggers-My-PC.json", dir / "triggers.json");
        check(b1.filename().string().rfind("triggers (backup 20", 0) == 0 && b1.extension() == ".json" && b2 != b1 && !fs::exists(b2), "backup names are free: " + b2.filename().string());
        check(sync.syncCopies({"My-PC"}).size() == 6, "a backup is no sync copy");
        check(sync.syncCopies({}).empty(), "no computer name: no sync copies");
        sync.setInputMap(dir / "SyncTest-My-PC.scx");
        check(sync.save(err) && again.open(dir, err) && again.inputMap() == dir / "SyncTest-My-PC.scx" && again.outputMap() == sync.outputMap(), "another source map is saved, the output stays");
        found.clear();
        for (const auto& c : again.syncCopies({"My-PC"})) found += c.copy.filename().string() + "|";
        check(found.find(".scx") == std::string::npos && found.find("triggers-My-PC.json") != std::string::npos, "the source map itself is no copy: " + found);
        const fs::path outside = projParent / "outside.scx";
        again.setInputMap(outside);
        check(again.inputMap() == outside && again.sectionLines("main").size() == 2, "a map outside the folder keeps its full path");
    }
    {
        std::string e1, e2;
        const std::string sCode = strings.editsScript(e1), rCode = reqs.editsScript(e2), bCode = buttons.editsScript();
        check(!sCode.empty() && e1.empty(), "string edits: code" + e1);
        check(!rCode.empty() && e2.empty() && rCode.find("0x660A70") != std::string::npos, "requirement edits: code, with the Marine's offset" + e2);
        check(bCode.find("SetMemory(0x51883C, SetTo, 8);") != std::string::npos, "button edits: SCV set count 8");
        check(bCode.find("const unitSetCount0 = dwread(0x51883C);") != std::string::npos && bCode.find("SetMemory(0x5187E8, SetTo, unitSetCount0);") != std::string::npos,
              "the Marine uses set 7: its entry gets set 7's count and pointer");
        const std::string lCode = looks.editsScript();
        check(lCode.find("SetMemory(0x5193A4, SetTo, 0x425180);") != std::string::npos && lCode.find("SetWirefram(0, 37);") != std::string::npos &&
                  lCode.find("SetGrpWire(0, 5);") != std::string::npos && lCode.find("SetTranWire(0, 7);") != std::string::npos,
              "unit display: the status panel written, the wireframes through eudplib");
        check(pr.writeGeneratedScript("strings.eps", sCode, err) && pr.writeGeneratedScript("requirements.eps", rCode, err) &&
                  pr.writeGeneratedScript("buttons.eps", bCode, err) && pr.writeGeneratedScript("unit_display.eps", lCode, err),
              "strings, requirements, buttons and unit display code written");
        {  // the triggers' code is written before the data edits' (prepareBuild), and still runs after them
            const auto at = [&](const char* name) {
                std::ifstream f(pr.file(), std::ios::binary);
                const std::string eds((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                return eds.find(std::string("generated/") + name);
            };
            check(pr.writeGeneratedScript("buttons.eps", "", err) && pr.writeGeneratedScript("triggers.eps", "function onPluginStart() {}\n", err) &&
                      pr.writeGeneratedScript("buttons.eps", bCode, err) && at("buttons.eps") < at("triggers.eps") && at("triggers.eps") != std::string::npos,
                  "the project file: the button edits before the triggers");
            check(pr.writeGeneratedScript("triggers.eps", "", err), "the triggers' code removed");
        }
        check(looks.saveEdits(pr.folder() / "dat" / "unit_display.json", err), "unit display saved");
        UnitLooks l2;
        check(l2.loadEdits(pr.folder() / "dat" / "unit_display.json", err) && l2.unit(0) == looks.unit(0) && l2.changedCount() == 1, "and read back");
        check(strings.saveEdits(pr.folder() / "dat" / "strings.json", err) && reqs.saveEdits(pr.folder() / "dat" / "requirements.json", err) &&
                  buttons.saveEdits(pr.folder() / "dat" / "buttons.json", err),
              "and saved");
        StatTxt s2;
        Requirements r2;
        ButtonSets b2;
        s2.load(data, err);
        check(s2.loadEdits(pr.folder() / "dat" / "strings.json", err) && s2.text(0) == "Space Marine" && s2.changedCount() == 1, "strings read back");
        check(r2.loadEdits(pr.folder() / "dat" / "requirements.json", err) && r2.list(0, 0) == marine && r2.changedCount() == 1, "requirements read back");
        check(b2.loadEdits(pr.folder() / "dat" / "buttons.json", err) && b2.set(7) == scv && b2.unitSet(0) == 7 && b2.changedCount() == 2, "button sets read back");
    }
    // New graphics for preplaced units (R8): the build's map leaves out the units that the remake code makes, and the
    // code makes each with its values. The project's map keeps them.
    std::vector<Unit> before, remakeUnits;
    std::vector<uint32_t> madeSerials, keptSerials;
    {
        std::vector<ArchiveFile> files;
        Bytes raw;
        check(readMapFiles(pr.inputMap(), files, err), "the project's map reads" + err);
        for (const ArchiveFile& f : files)
            if (f.name == kChkArchivePath) raw = f.data;
        Chk chk = Chk::parse(raw);
        before = readUnits(chk);
        SerialCounter serials(before);
        const uint16_t marine = 0, ghost = 1, carrier = 72, cc = 106, comsat = 107, mineral = 176, firebat = 32;
        auto add = [&](uint16_t type, uint8_t owner, auto&& change) {
            Unit u = makeUnit(types[type], owner, uint16_t(200 + 40 * (remakeUnits.size() % 10)), uint16_t(200 + 40 * (remakeUnits.size() / 10)));
            u.serial = serials.take();
            change(u);
            remakeUnits.push_back(u);
        };
        add(marine, 0, [](Unit&) {});                                                              // 0: no property
        add(marine, 1, [](Unit& u) { u.hitPoints = 50; });                                         // 1: hitpoint=50
        add(marine, 0, [](Unit& u) { u.hitPoints = 50; });                                         // 2: the same property
        add(ghost, 0, [](Unit& u) { u.energy = 30, u.validState |= UnitState::Cloaked, u.state |= UnitState::Cloaked; });  // 3
        add(marine, 0, [](Unit& u) { u.state |= UnitState::InTransit, u.validState |= UnitState::InTransit; });  // 4: in a transport: stays
        add(marine, 2, [](Unit& u) {
            u.validState |= UnitState::Hallucinated | UnitState::Invincible, u.state |= UnitState::Hallucinated | UnitState::Invincible;
        });  // 5
        add(mineral, 11, [](Unit& u) { u.resources = 777; });                                      // 6
        add(firebat, 0, [](Unit&) {});                                                             // 7: its graphics do not change
        add(cc, 0, [](Unit& u) { u.validState |= UnitState::InTransit, u.state |= UnitState::InTransit; });  // 8: lifted
        add(carrier, 3, [](Unit& u) { u.hangar = 4, u.shields = 25; });                           // 9
        add(cc, 0, [&](Unit& u) { u.relatedSerial = u.serial + 1, u.links = UnitLink::Addon; });  // 10: linked: stays
        add(comsat, 0, [](Unit& u) { u.links = UnitLink::Addon; });                                // 11: its add-on: stays
        std::vector<Unit> all = before;
        all.insert(all.end(), remakeUnits.begin(), remakeUnits.end());
        writeUnits(chk, all);
        check(writeMap(pr.inputMap(), chk.serialize(), files, err), "the units are in the project's map" + err);

        const std::vector<uint16_t> changed = {marine, ghost, carrier, cc, comsat, mineral};
        // The plan for these units alone (the map's own units can be of these types too: minerals).
        const EudProject::RemakePlan own = EudProject::planRemake(remakeUnits, types, changed);
        const std::vector<size_t> want = {0, 1, 2, 3, 5, 6, 8, 9};
        const EudProject::RemakePlan& plan = own;
        check(plan.made == want && plan.loaded == 1 && plan.linked == 2 && plan.noProperty == 0,
              "the plan: 8 units made, 1 in a transport and 2 linked stay (" + std::to_string(plan.made.size()) + ", " + std::to_string(plan.loaded) +
                  ", " + std::to_string(plan.linked) + ")");
        check(plan.properties == 6, "one unit property for each different set of values (" + std::to_string(plan.properties) + ")");
        // The code: a table with one record for each unit, in the UNIT order (x | y << 16, then type | player << 8 |
        // property set << 16, read with bit masks), and one loop with one case for each property set.
        auto record = [&](size_t i, unsigned set) {
            const Unit& u = remakeUnits[i];
            char r[64];
            std::snprintf(r, sizeof r, "    0x%08X, 0x%08X,", unsigned(u.x) | unsigned(u.y) << 16, unsigned(u.type) | unsigned(u.owner) << 8 | set << 16);
            return std::string(r) + "  # UNIT " + std::to_string(i) + ": " + types[u.type].name + "\n";
        };
        const std::string& c = plan.code;
        const std::string& t = plan.table;
        const std::vector<unsigned> setOf = {0, 1, 1, 2, 3, 4, 5, 6};  // the property set of each unit of `want`
        size_t pos = 0;
        bool inOrder = true;
        for (size_t k = 0; k < want.size(); ++k) {
            const std::string w = record(want[k], setOf[k]);
            const size_t found = t.find(w, pos);
            if (found == std::string::npos) std::printf("      missing, in order: %s", w.c_str());
            inOrder &= found != std::string::npos;
            pos = found == std::string::npos ? pos : found + w.size();
        }
        size_t records = 0;
        for (size_t f = t.find("  # UNIT "); f != std::string::npos; f = t.find("  # UNIT ", f + 1)) ++records;
        check(inOrder && records == want.size() && c.find("UNIT") == c.find("UNIT order") && c.find("import remake_units;") != std::string::npos,
              "the table (a Python module that the code imports) has one record for each unit, in the UNIT order, with its place, type, owner and set");
        const std::vector<std::string> cases = {
            "        case 0: CreateUnit(1, type, 1, player); break;\n",
            "        case 1: CreateUnitWithProperties(1, type, 1, player, UnitProperty(hitpoint=50)); break;\n",
            "        case 2: CreateUnitWithProperties(1, type, 1, player, UnitProperty(energy=30, cloaked=True)); break;\n",
            "        case 3: CreateUnitWithProperties(1, type, 1, player, UnitProperty(hallucinated=True, invincible=True)); break;\n",
            "        case 4: CreateUnitWithProperties(1, type, 1, player, UnitProperty(resource=777)); break;\n",
            "        case 5: CreateUnitWithProperties(1, type, 1, player, UnitProperty(intransit=True)); break;\n",
            "        case 6: CreateUnitWithProperties(1, type, 1, player, UnitProperty(shield=25, hanger=4)); break;\n",
        };
        bool allCases = true;
        for (const std::string& k : cases) allCases &= c.find(k) != std::string::npos;
        size_t creates = 0, loops = 0;
        for (size_t f = c.find(" CreateUnit"); f != std::string::npos; f = c.find(" CreateUnit", f + 1)) ++creates;
        for (size_t f = c.find("for ("); f != std::string::npos; f = c.find("for (", f + 1)) ++loops;
        check(allCases && creates == cases.size() && loops == 1 && c.find("for (var i = 0; i < 8; i++)") != std::string::npos &&
                  c.find("if (player < 8 && !playerexist(player)) continue;") != std::string::npos,
              "one loop over the table: one case for each property set, the units of empty slots left out");
        const EudProject::RemakePlan plain = EudProject::planRemake({remakeUnits[0]}, types, changed);
        check(plain.made.size() == 1 && plain.code.find("switch") == std::string::npos &&
                  plain.code.find("        CreateUnit(1, type, 1, player);\n") != std::string::npos,
              "no property sets: CreateUnit with no switch");
        check(c.find("EUDLoopCUnit") == std::string::npos && c.find("RemoveUnit") == std::string::npos, "no search for units at the start");
        const EudProject::RemakePlan tight = EudProject::planRemake(remakeUnits, types, changed, 2);
        check(tight.properties == 2 && tight.noProperty == 4 && tight.made.size() == 4,
              "two free unit properties: the units that need another one stay (" + std::to_string(tight.noProperty) + ")");
        check(EudProject::planRemake(all, types, {}).code.empty(), "no types: no code");
        check(c.find("dwbreak") == std::string::npos && c.find("const type = what & 0xFF;") != std::string::npos && c.find("const player = (what >> 8) & 0xFF;") != std::string::npos,
              "the records are read with bit masks (no dwbreak)");
        {  // At the map's edge: they stay in the map (GitHub commit review)
            std::vector<Unit> edgeUnits = {remakeUnits[0], remakeUnits[0], remakeUnits[0]};
            edgeUnits[1].x = 4;                  // its box past the left edge
            edgeUnits[2].y = uint16_t(64 * 32 - 2);  // past the bottom edge of a 64 x 64 map
            const EudProject::RemakePlan e = EudProject::planRemake(edgeUnits, types, changed, EudProject::kUnitProperties, 64, 64);
            check(e.made == std::vector<size_t>{0} && e.edge == 2, "units on or past the map's edge stay (" + std::to_string(e.edge) + ")");
        }

        // The option off: the .eds names the project's map, and no build map.
        check(pr.writeBuildMap({}, err) && !fs::exists(pr.buildMap()), "nothing to leave out: no build map");
        check(pr.writeEds(err) && [&] {
            std::ifstream f(pr.edsFile());
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str().find("input: " + pr.inputMap().filename().string()) != std::string::npos;
        }(), "and the .eds's input is the project's map");

        // The whole map: its own units of these types are made too.
        const EudProject::RemakePlan whole = EudProject::planRemake(all, types, changed);
        check(whole.made.size() >= own.made.size() && whole.made.back() == before.size() + 9, "the whole map's plan has these units too");
        check(pr.writeBuildMap(whole.made, err) && fs::exists(pr.buildMap()), "the build map is written" + err);
        check(pr.writeRemakeCode(whole, err) && fs::exists(pr.folder() / "generated" / "remake_units.py"), "remake.eps and its table written");
        Bytes built;
        check(readMapChk(pr.buildMap(), built, err), "the build map reads");
        const std::vector<Unit> left = readUnits(Chk::parse(built));
        for (size_t i : whole.made) madeSerials.push_back(all[i].serial);
        for (size_t i = 0; i < all.size(); ++i)
            if (std::find(whole.made.begin(), whole.made.end(), i) == whole.made.end()) keptSerials.push_back(all[i].serial);
        bool same = left.size() == keptSerials.size();
        for (size_t i = 0; same && i < left.size(); ++i) same = left[i].serial == keptSerials[i];
        check(same, "the build map has the other units, in their order (" + std::to_string(left.size()) + " of " + std::to_string(all.size()) + ")");
        Bytes projectChk;
        check(readMapChk(pr.inputMap(), projectChk, err) && readUnits(Chk::parse(projectChk)).size() == all.size(), "the project's map keeps all its units");
        std::printf("%s", own.code.c_str());
        check(pr.writeEds(err) && [&] {
            std::ifstream f(pr.edsFile());
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str().find("input: generated/" + pr.inputMap().filename().string()) != std::string::npos;
        }(), "the .eds's input is the build map");
        // A build that does not write the build map (the project opened again): no remake code, else the units are
        // there twice.
        EudProject reopened;
        check(reopened.open(pr.file(), err) && reopened.writeEds(err) && [&] {
            std::ifstream f(reopened.edsFile());
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str().find("[generated/remake.eps]") == std::string::npos && ss.str().find("input: generated/") == std::string::npos;
        }(), "without the build map: the .eds has no remake code");
    }

    std::ifstream eds(pr.file());
    std::stringstream edsText;
    edsText << eds.rdbuf();
    eds.close();  // (Windows: an open file cannot be replaced, and a save below replaces it)
    const std::string e = edsText.str();
    check(e.find("[generated/units.eps]") != std::string::npos && e.find("[generated/units.eps]") < e.find("[scripts/main.eps]"),
          "the .eds runs the generated code before the scripts");
    auto r = pr.compile({}, [](const std::string& l) {
        if (l.find("rror") != std::string::npos || l.find("Saving") != std::string::npos) std::printf("      | %s\n", l.c_str());
    });
    check(r.ok && fs::exists(pr.outputMap()), "euddraft builds the map with the edits");
    {
        Bytes out;
        check(rawmpq::readChk(pr.outputMap(), out), "the built map reads");
        const std::vector<Unit> outUnits = readUnits(Chk::parse(out));
        bool none = true, all = true;
        for (const Unit& u : outUnits) none &= std::find(madeSerials.begin(), madeSerials.end(), u.serial) == madeSerials.end();
        for (uint32_t s : keptSerials)
            all &= std::any_of(outUnits.begin(), outUnits.end(), [&](const Unit& u) { return u.serial == s; });
        check(none && all && outUnits.size() == keptSerials.size(),
              "the built map's UNIT section: without the units that the code makes, with the others (" + std::to_string(outUnits.size()) + ")");
    }
    // Removing the edits takes the generated code out again.
    units.reset(hp, 0), units.reset(size, 0);
    EudProject again;
    again.open(pr.file(), err);
    check(units.saveEdits(again.datFile("units"), err) && again.writeGenerated({&units}, err) &&
              !fs::exists(again.folder() / "generated" / "units.eps"),
          "no edits: no generated code");

    // View > Graphics > Edited graphics (VIEW-72): the selection circle and the Unit Direction come from the edited tables, and a
    // change of them is a change of the unit's look (the remake plan and the "old graphics" marker). A change of hit
    // points keeps the graphics key (VIEW-76).
    {
        const DatSchema &ss = *DatSchema::find("sprites"), &is = *DatSchema::find("images"), &fs_ = *DatSchema::find("flingy");
        DatTable spr, img, fl, un;
        spr.load(data, ss, err), img.load(data, is, err), fl.load(data, fs_, err), un.load(data, us, err);
        UnitSprites game, edited;
        // The values that crash the game (DatSchema::badValue): the game's own values are never bad, and the Iscript IDs
        // are those of iscript.bin.
        int bad = 0;
        std::string at;
        for (const DatSchema& sc : DatSchema::all()) {
            DatTable s;
            if (!s.load(data, sc, err)) continue;
            for (const DatField& f : sc.fields)
                for (int e = f.first; e <= f.last; ++e)
                    if (sc.badValue(f, s.stock(f, e)) && s.badValue(f, e, s.stock(f, e))) ++bad, at = sc.name + " " + f.name + " " + std::to_string(e) + " = " + std::to_string(s.stock(f, e));
        }
        check(bad == 0, "no value of the game is a bad one on its own entry (" + std::to_string(bad) + " " + at + ")");
        DatTable w;
        check(w.load(data, *DatSchema::find("weapons"), err), "weapons.dat loads again");
        const DatField& ex = *w.field("Explosion Type");
        check(w.badValue(ex, 0, 19) && w.badValue(ex, 0, 25) && !w.badValue(ex, 0, 24) && !w.badValue(ex, 106, w.stock(ex, 106)), "Explosion Type 19 is bad, 24 is not, and Feedback keeps its own");
        w.set(ex, 0, 19);
        const auto notes = w.editNotes();
        check(notes.size() == 1 && notes[0].find("weapons.dat Explosion Type: the value can crash the game") == 0 && w.writtenCount() == 1, "a bad value: in the map, with a note");
        UnitSprites stockSprites;
        const DatSchema& im = *DatSchema::find("images");
        const DatField* script = nullptr;
        for (const DatField& f : im.fields)
            if (f.name == "Iscript ID") script = &f;
        const bool loaded = stockSprites.load(data, err);
        const auto ids = stockSprites.scriptIds();
        std::string wrong;
        for (uint32_t v = 0; v < 600 && script; ++v)
            if (im.badValue(*script, v) == (std::find(ids.begin(), ids.end(), v) != ids.end())) wrong += " " + std::to_string(v);
        check(loaded && script && !ids.empty() && wrong.empty(), "Iscript IDs: those of iscript.bin (wrong:" + wrong + ")");
        check(game.load(data, err) && edited.load(data, err), "the game's graphics load twice");
        int gImg = -1, gOff = 0;
        game.selectionCircle(0, gImg, gOff);
        const int marineSprite = int(fl.value(*fl.field("Sprite"), un.value(*un.field("Graphics"), 0)));
        const uint64_t k0 = datGraphicsKey(&un, &fl, &spr, &img);
        spr.set(*spr.field("Sel.Circle Image"), marineSprite, 5);
        spr.set(*spr.field("Sel.Circle Offset"), marineSprite, 20);
        un.set(*un.field("Unit Direction"), 0, 8);
        edited.applyEdits(spr.bytes(), img.bytes());
        edited.applyUnitEdits(un.bytes(), fl.bytes());
        int eImg = -1, eOff = 0;
        check(edited.selectionCircle(0, eImg, eOff) && eImg == 561 + 5 && eOff == 20,
              "applyEdits: the Marine's edited selection circle (image " + std::to_string(eImg) + ", offset " + std::to_string(eOff) + "; the game's " +
                  std::to_string(gImg) + ", " + std::to_string(gOff) + ")");
        check(!edited.randomDirection(0) && edited.facingDirection(0) == 8 && game.randomDirection(0), "applyUnitEdits: the Marine's Unit Direction 8 (right)");
        const std::vector<uint16_t> changed = UnitSprites::changedUnitGraphics(game, edited);
        check(std::find(changed.begin(), changed.end(), uint16_t(0)) != changed.end(), "changedUnitGraphics: the Marine (circle and facing)");
        check(std::find(changed.begin(), changed.end(), uint16_t(7)) == changed.end(), "changedUnitGraphics: not the SCV");
        check(datGraphicsKey(&un, &fl, &spr, &img) != k0 && datGraphicsEdited(&un, &fl, &spr, &img), "the graphics key changes; graphics edits");
        const uint64_t k1 = datGraphicsKey(&un, &fl, &spr, &img);
        un.set(*un.field("Hit Points"), 0, 12345 * 256);
        check(datGraphicsKey(&un, &fl, &spr, &img) == k1, "a hit point edit keeps the graphics key");
        // A unit that the edits leave as it was, after a load of the game's tables again: the same as the game's.
        UnitSprites again;
        again.load(data, err);
        again.applyEdits(DatTable(spr).bytes(), img.bytes());
        int aImg = -1, aOff = 0;
        again.selectionCircle(7, aImg, aOff);
        int sImg = -1, sOff = 0;
        game.selectionCircle(7, sImg, sOff);
        check(aImg == sImg && aOff == sOff, "the SCV's selection circle stays the game's");
    }

    // A map that becomes a project: its own unit settings go into the project's .dat values (PRJ-85, feedback #341).
    {
        SettingDefaults def;
        check(def.load(data, err), "setting defaults load" + err);
        UnitSettings us = def.units;
        UpgradeSettings ug = def.upgrades;
        TechSettings te = def.techs;
        UnitSettings::Unit& it = us.units[50];  // Infested Terran
        it.useDefault = false, it.hitPoints = 3 * 256, it.armor = 200, it.buildTime = 600, it.minerals = 100, it.gas = 50;
        us.units[51].hitPoints = 999 * 256;  // (uses the defaults: not copied)
        const int iw = def.unitWeapons[50][0];  // its weapon
        us.weapons[size_t(iw)].damage = 200, us.weapons[size_t(iw)].bonus = 4;
        us.weapons[0].damage = 1;  // the Marine's (uses the defaults: not copied)
        ug.upgrades[0].useDefault = false, ug.upgrades[0].minerals = 123;
        te.techs[0].useDefault = false, te.techs[0].energy = 77;
        const fs::path dir = scratch / "settings_to_dat";
        fs::create_directories(dir, ec);
        auto file = [&](const std::string& dat) { return dir / (dat + ".dat"); };
        int moved = 0;
        check(classicSettingsToDat(us, ug, te, def, data, file, moved, err) && moved == 4, "settings to .dat: 4 entries" + err);
        auto value = [&](const char* dat, const char* name, int e) {
            DatTable t;
            std::string e2;
            t.load(data, *DatSchema::find(dat), e2), t.loadEdits(file(dat), e2);
            const DatField* f = t.field(name);
            return f ? t.value(*f, e) : 0xFFFFFFFFu;
        };
        check(value("units", "Hit Points", 50) == 3 * 256 && value("units", "Armor", 50) == 200 && value("units", "Build Time", 50) == 600 &&
                  value("units", "Mineral Cost", 50) == 100 && value("units", "Vespene Cost", 50) == 50,
              "the Infested Terran's values");
        check(value("units", "Hit Points", 51) == def.units.units[51].hitPoints, "a unit that uses the defaults keeps the game's values");
        check(value("weapons", "Damage Amount", iw) == 200 && value("weapons", "Damage Bonus", iw) == 4 &&
                  value("weapons", "Damage Amount", 0) == def.units.weapons[0].damage,
              "a changed weapon of a unit with its own settings, not of a unit with the defaults");
        check(!us.units[50].useDefault && us.units[50].hitPoints == def.units.units[50].hitPoints && us.weapons[size_t(iw)] == def.units.weapons[size_t(iw)] &&
                  ug.upgrades[0] == def.upgrades.upgrades[0] && te.techs[0] == def.techs.techs[0],
              "the map's settings get the default values (the unit keeps its own settings for its name)");
        check(value("upgrades", "Mineral Cost Base", 0) == 123 && value("techdata", "Energy Required", 0) == 77, "an upgrade and a technology");
        int none = -1;
        UnitSettings du = def.units;
        UpgradeSettings dg = def.upgrades;
        TechSettings dt = def.techs;
        const fs::path dir2 = scratch / "settings_to_dat_none";
        check(classicSettingsToDat(du, dg, dt, def, data, [&](const std::string& d) { return dir2 / (d + ".dat"); }, none, err) &&
                  none == 0 && !fs::exists(dir2 / "units.dat"),
              "a map with the defaults: no .dat values");

        // An imported project (PRJ-104b): its .dat edits already change the Infested Terran's hit points. EUD Editor 2
        // added its change to the map's value; EUD Editor 3's value stays. A value the edits do not change is the map's.
        for (const SettingsMerge mode : {SettingsMerge::AddDifference, SettingsMerge::EditsWin}) {
            const fs::path d3 = scratch / (mode == SettingsMerge::EditsWin ? "settings_merge_set" : "settings_merge_add");
            fs::create_directories(d3, ec);
            auto f3 = [&](const std::string& dat) { return d3 / (dat + ".dat"); };
            DatTable t;
            t.load(data, *DatSchema::find("units"), err);
            t.set(*t.field("Hit Points"), 50, def.units.units[50].hitPoints + 10 * 256);  // (the game's + 10)
            t.saveEdits(f3("units"), err);
            UnitSettings mu = def.units;
            UpgradeSettings mg = def.upgrades;
            TechSettings mt = def.techs;
            mu.units[50].useDefault = false, mu.units[50].hitPoints = 100 * 256, mu.units[50].armor = 7;
            int n = 0;
            check(classicSettingsToDat(mu, mg, mt, def, data, f3, n, err, mode), "settings merge" + err);
            DatTable r;
            r.load(data, *DatSchema::find("units"), err), r.loadEdits(f3("units"), err);
            const uint32_t hp = r.value(*r.field("Hit Points"), 50);
            check(mode == SettingsMerge::AddDifference ? hp == 110 * 256 : hp == def.units.units[50].hitPoints + 10 * 256,
                  mode == SettingsMerge::AddDifference ? "EUD Editor 2: the map's value plus the change" : "EUD Editor 3: its own value stays");
            check(r.value(*r.field("Armor"), 50) == 7, "a value only the map changes: the map's");
        }
        {  // A unit type the map places keeps its hit points in the map (the game makes those units before the .dat edits).
            UnitSettings mu = def.units;
            UpgradeSettings mg = def.upgrades;
            TechSettings mt = def.techs;
            mu.units[50].useDefault = false, mu.units[50].hitPoints = 100 * 256, mu.units[50].armor = 7;
            const std::set<int> placed = {50};
            int n = 0;
            const fs::path d4 = scratch / "settings_merge_placed";
            fs::create_directories(d4, ec);
            check(classicSettingsToDat(mu, mg, mt, def, data, [&](const std::string& d) { return d4 / (d + ".dat"); }, n, err, SettingsMerge::EditsWin, &placed) &&
                      mu.units[50].hitPoints == 100 * 256 && mu.units[50].armor == def.units.units[50].armor,
                  "a placed unit type: the map keeps its hit points, the other values go");
        }
    }

    // Combinations of values that crash the game or stop a unit (DAT-122 to DAT-124): the game's own data has none.
    {
        DatChecks checks;
        const auto now = [] { return std::chrono::steady_clock::now(); };
        const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
        const auto loading = now();
        check(checks.load(data, err), "the data checks load " + err);
        const auto loadedAt = now();
        std::map<std::string, DatTable> t;
        for (const char* n : {"units", "weapons", "flingy", "sprites", "images"}) check(t[n].load(data, *DatSchema::find(n), err), std::string(n) + err);
        const DatCheckTables tables{&t["units"], &t["weapons"], &t["flingy"], &t["sprites"], &t["images"]};
        const auto running = now();
        const auto stock = checks.run(tables, true);
        const auto ranAt = now();
        check(tables.changes() == 0, "the game's own data has no change for the data checks");
        std::printf("  data checks: load %.1f ms, run %.1f ms, changes %.2f ms\n", ms(loading, loadedAt), ms(running, ranAt), ms(ranAt, now()));
        {
            DatTable& u = t["units"];
            const DatField *points = u.field("Hit Points"), *weapon = u.field("Ground Weapon");
            u.set(*points, 0, 99 * 256);
            check(tables.changes() == 0, "hit points do not count for the data checks");
            u.set(*weapon, 0, 1);
            const uint64_t one = tables.changes();
            u.set(*weapon, 0, 2);
            check(one && tables.changes() && tables.changes() != one, "each ground weapon counts for the data checks");
            u.set(*points, 0, u.stock(*points, 0)), u.set(*weapon, 0, u.stock(*weapon, 0));
        }
        for (const DatProblem& p : stock) std::printf("  %s %d: %s\n", p.owner.dat.c_str(), p.owner.entry, p.text.c_str());
        check(stock.empty(), "the game's own data has no problem");

        // Each case was tried in the game: with the changed value it crashes (C), a unit stops or an image does not show (W), there is
        // no crash (N), or no report at all ("").
        struct Case {
            const char* what;
            std::vector<std::tuple<const char*, const char*, int, uint32_t>> values;
            const char *level, *owner, *text;
        };
        const int zealot = 65, templar = 67, scv = 247, sprite = 241, shadow = 240, marine = 239, bullet = 527;
        const std::vector<Case> cases = {
            {"a bullet's script on a unit", {{"images", "Iscript ID", marine, 232}}, "C", "units", "not made for units"},
            {"setfldirect in the first tick of a unit", {{"images", "Iscript ID", marine, 72}}, "C", "units", "not made for units"},
            {"setfldirect after one tick of a unit", {{"images", "Iscript ID", marine, 91}}, "W", "units", "cannot move"},
            {"a gas script on a unit", {{"images", "Iscript ID", marine, 125}}, "C", "units", "overlay file that image 239"},
            {"the overlay's field does not help", {{"images", "Iscript ID", marine, 125}, {"images", "Special Overlay", marine, 334}}, "C", "units", "overlay file that image 239"},
            {"a script that ends", {{"images", "Iscript ID", marine, 2}}, "C", "units", "the animation of the unit ends"},
            {"a script that ends in the shadow", {{"images", "Iscript ID", shadow, 2}}, "", "", ""},
            {"a script whose walking animation ends", {{"images", "Iscript ID", marine, 112}}, "C", "units", "when the unit moves"},
            {"an attack that needs an overlay file", {{"images", "Iscript ID", marine, 9}}, "C", "units", "when the unit attacks"},
            {"the same with Use Full Iscript off", {{"images", "Iscript ID", marine, 9}, {"images", "Use Full Iscript", marine, 0}}, "N", "", ""},
            {"Use Full Iscript off", {{"images", "Use Full Iscript", marine, 0}}, "W", "units", "Turn on Use Full Iscript"},
            {"a building's graphics on the Marine: no animation, and no word of Use Full Iscript", {{"units", "Graphics", 0, 94}}, "W", "units", "Its script has no animation for this"},
            {"a script with no death animation in the shadow", {{"images", "Iscript ID", shadow, 288}}, "C", "units", "image 240 has no death animation"},
            {"a script with no death animation", {{"images", "Iscript ID", marine, 335}}, "W", "units", "stays on the map"},
            {"switchul in the shadow", {{"images", "Iscript ID", shadow, 216}}, "C", "units", "not made for overlays"},
            {"sigorder later in the shadow", {{"images", "Iscript ID", shadow, 236}}, "", "", ""},
            {"an image that makes itself", {{"images", "Iscript ID", shadow, 78}}, "N", "", ""},
            {"an attack script on a sprite", {{"images", "Iscript ID", sprite, 80}}, "C", "units", "The script of sprite 236 needs a unit"},
            {"setfldirect in the first tick of a sprite", {{"images", "Iscript ID", sprite, 72}}, "N", "", ""},
            {"a unit's script on a bullet", {{"images", "Iscript ID", bullet, 91}}, "C", "weapons", "not made for weapons"},
            {"another bullet's script on a bullet", {{"images", "Iscript ID", bullet, 238}}, "", "", ""},
            {"a turret on the Marine", {{"units", "Subunit 1", 0, 4}}, "C", "units", "Special Overlay"},
            {"another turret on the Goliath", {{"units", "Subunit 1", 3, 6}}, "", "", ""},
            {"no attack", {{"images", "Iscript ID", marine, 75}}, "W", "units", "cannot attack and turns into a rock"},
            {"an air weapon for the Zealot", {{"units", "Air Weapon", zealot, 0}}, "W", "units", "cannot attack air units"},
            {"a ground weapon for the Medic, which has another attack order", {{"units", "Ground Weapon", 34, 0}}, "", "", ""},
            {"no spells", {{"images", "Iscript ID", 126, 78}}, "W", "units", "cannot cast spells"},
            {"frames that the SCV does not have", {{"images", "Iscript ID", scv, 78}}, "W", "units", "Image 247 is invisible"},
            {"draw function 11 on a unit", {{"images", "Draw Function", marine, 11}}, "C", "units", "only for health bars"},
            {"draw function 4 on a unit", {{"images", "Draw Function", marine, 4}}, "", "", ""},
            {"draw function 4 on a sprite", {{"images", "Draw Function", sprite, 4}}, "C", "units", "Draw function 4 of image 241"},
            {"draw function 4 on a bullet", {{"images", "Draw Function", bullet, 4}}, "C", "weapons", "Draw function 4 of image 527"},
            {"draw function 2 on a bullet", {{"images", "Draw Function", bullet, 2}}, "", "", ""},
            {"a weapon that starts an attack animation: at the weapon", {{"units", "Ground Weapon", 34, 0}, {"images", "Iscript ID", 944, 9}}, "C", "units", "when the unit attacks"},
            {"draw function 3 on a sprite", {{"images", "Draw Function", sprite, 3}}, "", "", ""},
            {"other hit points", {{"units", "Hit Points", templar, 256}}, "", "", ""},
        };
        for (const Case& k : cases) {
            for (const auto& [dat, field, entry, v] : k.values) t[dat].set(*t[dat].field(field), entry, v);
            const auto found = checks.run(tables);
            for (const auto& [dat, field, entry, v] : k.values) t[dat].reset(*t[dat].field(field), entry);
            bool ok = *k.level ? !found.empty() : found.empty();
            if (*k.level == 'N') ok = std::none_of(found.begin(), found.end(), [](const DatProblem& p) { return p.crash; });
            else if (*k.level)
                ok = std::any_of(found.begin(), found.end(), [&](const DatProblem& p) {
                    const auto& [dat, field, entry, v] = k.values.front();
                    return p.crash == (*k.level == 'C') && p.owner.dat == k.owner && p.text.find(k.text) != std::string::npos &&
                           std::any_of(p.places.begin(), p.places.end(), [&](const DatProblem::Place& at) { return at.dat == dat && at.entry == entry && at.field == field; });
                });
            check(ok, std::string("data checks: ") + k.what + (ok ? "" : found.empty() ? " (nothing found)" : " (" + found[0].text + ")"));
        }
        // The notes of Build, and a chain: the Marine gets the graphics of a bullet.
        t["units"].set(*t["units"].field("Graphics"), 0, t["weapons"].value(*t["weapons"].field("Graphics"), 0));
        const auto chain = datProblems(data, {&t["units"], &t["weapons"], &t["flingy"], &t["sprites"], &t["images"]});
        const auto notes = datProblemNotes(chain, true, {"Terran Marine"});
        check(chain.size() == 1 && chain[0].places.size() == 1 && chain[0].places[0].field == "Graphics" && notes.size() == 1 && notes[0].starts_with("Terran Marine: The game crashes when "),
              "data checks: a bullet's graphics for the Marine" + (notes.empty() ? std::string() : ": " + notes[0]));
    }

    std::printf("\n%d failures\n", failures);
    return failures ? 1 : 0;
}
