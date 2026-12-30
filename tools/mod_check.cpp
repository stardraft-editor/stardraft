// Runs every reader that StarDraft has for a mod of StarCraft: Remastered (docs/spec/game-mods.md) on the files of one mod, and
// says which files StarDraft cannot read, or reads and does not write back the same.
//
//   mod_check <mod folder> <StarCraft folder> [--max <problems of one kind, 8>] [--only <reader>] [--no-video]
//
// One line for each problem ("reader  file: what"), then a line for each reader and the kinds of files that no reader takes.
// It writes nothing. A crash or a hang in a reader is a problem as any other (on Windows; a hang ends the program with code 3).
// Build it with /EHa on Windows, so that a wrong memory access is an exception.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <eh.h>
#endif

#include "../src/json.h"
#include "../src/tbl.h"
#include "stardraft/ai_script.h"
#include "stardraft/anim_file.h"
#include "stardraft/chk.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"
#include "stardraft/hd_assets.h"
#include "stardraft/iscript.h"
#include "stardraft/map_file.h"
#include "stardraft/mod_art.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_data.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/portraits.h"
#include "stardraft/sprites.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"
#include "stardraft/units.h"

namespace fs = std::filesystem;
using namespace stardraft;

namespace {

struct Reader {
    int files = 0, problems = 0;
    std::string note;
};
std::map<std::string, Reader> gReaders;
std::map<std::string, int> gSame;  // how many problems of one kind (the text without its numbers)
int gMax = 8;
std::string gOnly;
std::mutex gNowLock;
std::string gNow;
std::atomic<long long> gSince{0};

long long seconds() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::string utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
std::string lower(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool readDisk(const fs::path& file, Bytes& out) {
    std::ifstream in(file, std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(in), {});
    return in.is_open() && !in.bad();
}

void problem(const std::string& reader, const std::string& file, const std::string& what) {
    ++gReaders[reader].problems;
    std::string kind = reader + "|";
    for (const char c : what)
        if (!std::isdigit(static_cast<unsigned char>(c))) kind += c;
    const int n = ++gSame[kind.substr(0, reader.size() + 40)];
    if (n <= gMax) std::printf("%-12s %s: %s\n", reader.c_str(), file.c_str(), what.c_str());
    else if (n == gMax + 1) std::printf("%-12s (more like this are only counted)\n", reader.c_str());
    std::fflush(stdout);
}

// One reader on one file: what it throws is a problem of the file.
void with(const std::string& reader, const std::string& file, const std::function<void()>& f, bool counts = true) {
    if (!gOnly.empty() && gOnly != reader) return;
    {
        std::lock_guard<std::mutex> lock(gNowLock);
        gNow = reader + " " + file, gSince = seconds();
    }
    gReaders[reader].files += counts;
    try {
        f();
    } catch (const std::exception& e) {
        problem(reader, file, std::string("CRASH: ") + e.what());
    } catch (...) {
        problem(reader, file, "CRASH: an unknown exception");
    }
    gSince = 0;
}

void checkPlugins(const GameMod& mod, const ModFolderFiles& files) {
    with("plugins", "samase\\plugins", [&] {
        // (the loader's names for the list, 32-bit and 64-bit)
        int lists = 0;
        for (const char* name : {"samase\\plugins", "samase\\plugins.txt", "samase\\plugins64", "samase\\plugins64.txt"}) {
            if (!files.has(name)) continue;
            ++lists;
            Bytes b;
            readDisk(files.file(name), b);
            std::string text(b.begin(), b.end()), one;
            for (const char c : text + "\n") {
                if (c != '\n') {
                    if (c != '\r') one += c;
                    continue;
                }
                if (one.empty()) continue;
                bool known = false;
                for (const mod_plugins::Plugin& p : mod_plugins::known()) known |= lower(one).find(p.id) != std::string::npos && mod_plugins::has(mod, p.id);
                if (!known) problem("plugins", name, "StarDraft does not see the plugin \"" + one + "\"");
                one.clear();
            }
        }
        gReaders["plugins"].note = std::to_string(lists) + " lists, StarDraft sees " + std::to_string(mod_plugins::list(mod).size()) + " plugins";
    });
    with("mtl.ini", "samase\\mtl.ini", [&] {
        std::string ini;
        if (!mod_plugins::readText(mod_plugins::settingsFile(mod), ini)) return;
        for (const mod_plugins::Problem& p : mod_plugins::checkSettings(ini)) problem("mtl.ini", "samase\\mtl.ini line " + std::to_string(p.line), p.text);
    });
}

// The settings and .dat files of single missions (mtl reads them as from a map).
void checkMissionFiles(const std::vector<std::string>& own, const ModFolderFiles& files) {
    for (const std::string& n : own) {
        const std::string l = lower(n);
        if (l.rfind("campaign\\", 0) != 0) continue;
        if (l.ends_with("mtl_map.ini"))
            with("mtl_map.ini", n, [&] {
                std::string ini;
                if (!mod_plugins::readText(files.file(n), ini)) return problem("mtl_map.ini", n, "cannot be read");
                for (const mod_plugins::Problem& p : mod_plugins::checkSettings(ini)) problem("mtl_map.ini", n + " line " + std::to_string(p.line), p.text);
            });
    }
}

void checkOneDat(const std::string& reader, const std::string& name, const DatSchema& schema, const Bytes& b, const GameData& game) {
    DatTable t;
    std::string error;
    if (!t.load(game, schema, error)) return problem(reader, name, "the game's: " + error);
    const auto kind = GameMod::datKind(b, schema);
    if (kind == GameMod::DatKind::Unknown) return problem(reader, name, std::to_string(b.size()) + " bytes are neither format");
    if (kind == GameMod::DatKind::Classic) return t.setBytes(b);
    if (!t.setExtended(b, error)) return problem(reader, name, error);
    if (t.bytes() != b) problem(reader, name, "is not the same after it was read");
    t.classicBytes();
    for (int k = 0; k < Requirements::kKinds; ++k) {
        if (std::string(Requirements::kind(k).dat) != schema.name) continue;
        std::vector<RequirementList> lists, again;
        if (!t.requirementLists(k, lists, error)) {
            problem(reader, name, std::string("requirements of ") + Requirements::kind(k).name + ": " + error);
            continue;
        }
        for (size_t e = 0; e < lists.size(); ++e)
            for (const RequirementOp& o : lists[e].ops)
                if (!o.isUnit() && o.op != 0xFFFF && !Requirements::op(o.op)) problem(reader, name, "requirement of entry " + std::to_string(e) + ": unknown step " + std::to_string(o.op));
        DatTable copy = t;
        if (!copy.setRequirementLists(k, lists, error)) problem(reader, name, std::string("requirements of ") + Requirements::kind(k).name + " do not write: " + error);
        else if (!copy.requirementLists(k, again, error) || again != lists) problem(reader, name, std::string("requirements of ") + Requirements::kind(k).name + " change when they are written");
    }
    std::string why;
    if (schema.name != "portdata" && schema.name != "sfxdata" && !t.canAddEntry(why)) problem(reader, name, "takes no new entry: " + why);
}

void checkDats(GameMod& mod, const std::vector<std::string>& own, const ModFolderFiles& files, const GameData& game) {
    std::map<std::string, DatTable> tables;
    std::map<std::string, int> counts;
    std::string note;
    for (const DatSchema& s : DatSchema::all()) {
        std::error_code ec;
        if (!fs::exists(mod.datFile(s.name), ec)) continue;
        with("dat", "arr\\" + s.name + ".dat", [&] {
            Bytes b;
            if (!readDisk(mod.datFile(s.name), b)) return problem("dat", s.name + ".dat", "cannot be read");
            checkOneDat("dat", s.name + ".dat", s, b, game);
            DatTable t;
            std::string error;
            if (!t.load(game, s, error) || !mod.loadTable(t, error)) return problem("dat", s.name + ".dat", error);
            counts[s.name] = t.schema().entries;
            note += s.name + " " + std::to_string(t.schema().entries) + (t.extended() ? "" : " (classic)") + ", ";
            tables[s.name] = std::move(t);
        });
    }
    gReaders["dat"].note = note;
    bool any = false;
    for (const std::string& g : mod.extendedGaps(&any)) problem("dat", g + ".dat", "is missing or classic, and the others are extended");
    // What points past the end of another table.
    with("dat values", "arr", [&] {
        for (const auto& [name, t] : tables)
            for (const DatField& f : t.schema().fields) {
                const auto to = counts.find(f.ref);
                if (to == counts.end()) continue;
                for (int e = f.first; e <= f.last; ++e)
                    if (const uint32_t v = t.value(f, e); v >= uint32_t(to->second) && v != f.maxValue() && v != uint32_t(to->second) && t.changed(f, e))
                        problem("dat values", name + ".dat " + std::to_string(e), f.name + " is " + std::to_string(v) + ", and " + f.ref + ".dat has " + std::to_string(to->second) + " entries");
            }
    });
    for (const std::string& n : own) {
        const std::string l = lower(n);
        const size_t at = l.rfind("\\arr\\");
        if (at == std::string::npos || !l.ends_with(".dat")) continue;
        if (const DatSchema* s = DatSchema::find(l.substr(at + 5, l.size() - at - 9)))
            with("mission dat", n, [&] {
                Bytes b;
                if (!readDisk(files.file(n), b)) return problem("mission dat", n, "cannot be read");
                checkOneDat("mission dat", n, *s, b, game);
            });
    }
    with("buttons", "arr\\buttons.dat", [&] {
        ButtonSets sets, again;
        std::string error;
        if (!mod.loadButtons(sets, error)) return problem("buttons", "buttons.dat", error);
        if (!again.setModFile(sets.modFile(), error)) return problem("buttons", "buttons.dat", "does not read again: " + error);
        int buttons = 0;
        for (int s = 0; s < sets.count(); ++s) {
            if (sets.set(s) != again.set(s)) problem("buttons", "set " + std::to_string(s), "changes when it is written");
            for (const Button& b : sets.set(s)) {
                ++buttons;
                if (!ButtonSets::condition(b.condition)) problem("buttons", "set " + std::to_string(s), "unknown condition " + std::to_string(b.condition));
                if (!ButtonSets::action(b.action)) problem("buttons", "set " + std::to_string(s), "unknown action " + std::to_string(b.action));
            }
        }
        gReaders["buttons"].note = std::to_string(sets.count()) + " sets, " + std::to_string(buttons) + " buttons";
    });
    if (const fs::path fgp = mod.firegraftFile(); !fgp.empty()) problem("fgp", utf8(fgp), "no reader: the requirements are not shown, and the mod takes no new entries if its set is not extended");
}

void checkTexts(GameMod& mod, const GameData& game, const std::vector<std::string>& own, const ModFolderFiles& files) {
    with("texts", "stat_txt", [&] {
        StatTxt t;
        std::string error;
        if (!mod.loadTexts(t, game, error)) problem("texts", "rez\\stat_txt", error);
        else gReaders["texts"].note = std::to_string(t.count()) + " texts, " + std::to_string(t.changedCount()) + " changed";
        // (the file alone)
        Bytes b;
        if (!readDisk(mod.textFile(), b)) return;
        if (mod.textFile().extension() == ".xml") {
            Bytes stock, json, same = b;
            if (!game.readFile("locales\\enUS\\Assets\\rez\\stat_txt.json", stock, error) || !StatTxt::fromXml(b, stock, json, error) || !StatTxt::intoXml(json, stock, same, error)) return problem("texts", "rez\\stat_txt.xml", error);
            if (same != b) problem("texts", "rez\\stat_txt.xml", "is not the same when it is written with no change");
            return;
        }
        StatTxt alone;
        if (!alone.loadMod(game, b, error)) return problem("texts", "rez\\stat_txt.json", error);
        if (alone.modFile() != b) problem("texts", "rez\\stat_txt.json", "is not the same when it is written with no change");
    });
    for (const std::string& n : own) {
        const std::string l = lower(n);
        if (l.ends_with(".json"))
            with("json", n, [&] {
                Bytes b;
                readDisk(files.file(n), b);
                const size_t from = b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF ? 3 : 0;
                const std::string text(b.begin() + long(from), b.end());
                JsonParser p{text};
                p.value();
                if (!p.ok) problem("json", n, "is not read by StarDraft's JSON reader");
            });
        if (l.ends_with(".tbl"))
            with("tbl", n, [&] {
                Bytes b;
                std::string error;
                readDisk(files.file(n), b);
                if (!gameFileReads(n, b, error)) problem("tbl", n, error);
            });
    }
}

void checkScripts(const GameMod& mod, const GameData& game, const ModFolderFiles& files) {
    const bool text = files.has("scripts\\iscript.txt"), bin = files.has("scripts\\iscript.bin");
    if (!text && !bin) return;
    with("iscript", "scripts\\iscript", [&] {
        iscript::ModScripts s;
        std::string error;
        if (!s.load(mod, game, error)) return problem("iscript", "scripts", error);
        if (text && !s.plugin()) problem("iscript", "scripts\\iscript.txt", "StarDraft does not take it: it shows " + std::string(bin ? "iscript.bin" : "the game's scripts"));
        Bytes b;
        if (!text || !readDisk(files.file("scripts\\iscript.txt"), b)) return;
        Bytes made;
        std::vector<iscript::Problem> problems;
        const std::string all(b.begin(), b.end());
        const bool ok = iscript::compile(all, true, made, problems);
        for (const iscript::Problem& p : problems) problem("iscript", "iscript.txt line " + std::to_string(p.line), p.text);
        if (!ok && problems.empty()) problem("iscript", "iscript.txt", "does not compile, with no reason");
        iscript::Text t;
        t.set(all);
        if (t.text() != all) problem("iscript", "iscript.txt", "the text changes when it is read");
        const std::vector<int> ids = t.ids();
        const auto start = std::chrono::steady_clock::now();
        const iscript::Preview& shown = s.pictures();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        gReaders["iscript"].note = std::to_string(ids.size()) + " scripts, " + std::to_string(shown.files.size()) + " files for pictures in " + std::to_string(ms) + " ms";
        for (const int id : shown.gameScripts) problem("iscript", "IsId " + std::to_string(id), "the pictures show the game's script");
        const std::set<int> once(ids.begin(), ids.end());
        if (once.size() != ids.size()) problem("iscript", "iscript.txt", std::to_string(ids.size() - once.size()) + " IDs are there more than once");
        const iscript::Variables vars = t.variables();
        int raw = 0, noCopy = 0;
        for (const int id : once)
            with("iscript steps", "IsId " + std::to_string(id), [&] {
                iscript::Steps steps;
                const std::string one = t.script(id);
                if (!steps.set(one, true)) return problem("iscript steps", "IsId " + std::to_string(id), "has no steps");
                noCopy += !steps.canCopy();
                for (int a = 0; a < int(iscript::animations().size()); ++a)
                    for (const auto& step : steps.flow(a)) raw += step.kind == iscript::Steps::Step::Raw && (iscript::pluginLine(step.raw, vars).op.empty() || !iscript::pluginLine(step.raw, vars).problem.empty());
                Bytes single;
                std::vector<iscript::Problem> bad;
                const iscript::Variables others = t.variables(id);
                if (ok && !iscript::compile(one, true, single, bad, &others))
                    problem("iscript steps", "IsId " + std::to_string(id), "does not compile alone: " + (bad.empty() ? std::string("no reason") : "line " + std::to_string(bad[0].line) + ": " + bad[0].text));
            });
        gReaders["iscript steps"].note = std::to_string(raw) + " steps only as text, " + std::to_string(noCopy) + " scripts with blocks";
    });
}

void checkAi(const ModFolderFiles& files) {
    if (!files.has("scripts\\aiscript.bin")) return;
    Bytes ai, bw;
    readDisk(files.file("scripts\\aiscript.bin"), ai);
    const bool own = files.has("scripts\\bwscript.bin") && readDisk(files.file("scripts\\bwscript.bin"), bw);
    with("aiscript", "scripts\\aiscript.bin", [&] {
        const auto entries = aiscript::readEntries(ai, own ? &bw : nullptr);
        std::map<std::string, int> commands;
        int inBw = 0, extended = 0;
        for (const aiscript::Entry& e : entries)
            with("aiscript", "script " + e.id, [&] {
                aiscript::Script s;
                std::string error;
                inBw += e.bw;
                if (!e.offset) return problem("aiscript", "script " + e.id, "its code is in no file of the mod");
                const Bytes& from = e.bw ? bw : ai;
                if (!aiscript::decode(from, e, s, error)) {
                    const size_t at = error.rfind(' ');
                    const size_t place = at == std::string::npos ? from.size() : size_t(std::atoll(error.c_str() + at));
                    char op[24] = "";
                    if (place < from.size()) std::snprintf(op, sizeof op, " (0x%02X)", unsigned(from[place]));
                    return problem("aiscript", "script " + e.id + (e.bw ? " in bwscript" : ""), error + op);
                }
                for (const auto& b : s.blocks)
                    for (const auto& c : b.commands)
                        if (const auto* ci = aiscript::command(c.op)) extended += *ci->plugin != 0;
                for (const std::string& p : aiscript::check({s})) problem("aiscript", "script " + e.id, "check: " + p);
            }, false);
        gReaders["aiscript"].note = std::to_string(entries.size()) + " scripts, " + std::to_string(inBw) + " of them in bwscript.bin, " + std::to_string(extended) + " commands of aise, " + std::to_string(ai.size()) + " bytes";
        Bytes out;
        std::string error;
        if (!aiscript::build(ai, {}, out, error, 0, true)) problem("aiscript", "aiscript.bin", "cannot be written with no change: " + error);
    });
}

void checkCampaign(const GameMod& mod, const GameData& game, const ModFolderFiles& files, const std::vector<std::string>& own) {
    std::set<std::string> shown;
    with("campaign", "missions", [&] {
        std::string why;
        const auto missions = campaignMissions(game, files, &why);
        if (!why.empty()) problem("campaign", campaignListFile, why);
        int maps = 0, texts = 0;
        for (const CampaignMission& m : missions) {
            maps += m.modMap, texts += m.modTexts;
            shown.insert(lower(m.map)), shown.insert(lower(m.texts));
            if (!m.texts.empty()) shown.insert(lower(m.texts.substr(0, m.texts.rfind('.')) + "_hd.txt"));
            if (m.name.rfind("Mission ", 0) == 0) problem("campaign", m.at.text, "the list names a mission that StarDraft does not know");
        }
        gReaders["campaign"].note = std::to_string(missions.size()) + " missions, " + std::to_string(maps) + " with a map and " + std::to_string(texts) + " with a text of the mod";
    });
    std::map<std::string, std::set<std::string>> eras;
    for (const std::string& n : own) {
        const std::string l = lower(n);
        if (((l.starts_with("rez\\e") || l.starts_with("rez\\f")) && l.ends_with(".txt") && !shown.count(l)) || l.find("rez\\pre_mission") != std::string::npos) problem("campaign", n, "a text that the Campaign page does not show");
        if (l.ends_with("\\staredit\\availability.ini")) problem("campaign", n, "the mod loader does not read this file");
        if (l.ends_with("scenario.chk") && !shown.count(l)) problem("campaign", n, "a map that the Campaign page does not show");
        const bool chk = l.ends_with(".chk"), archive = l.ends_with(".scx") || l.ends_with(".scm");
        if (!chk && !archive) continue;
        with("maps", n, [&] {
            Bytes b;
            std::string error;
            if (chk ? !readDisk(files.file(n), b) : !readMapChk(files.file(n), b, error)) return problem("maps", n, "does not open: " + error);
            if (archive) {
                std::vector<ArchiveFile> in;
                std::vector<std::string> unreadable;
                if (!readMapFiles(files.file(n), in, error, {}, &unreadable)) problem("maps", n, error);
                if (!unreadable.empty()) problem("maps", n, std::to_string(unreadable.size()) + " files in it do not read, first " + unreadable[0]);
                for (const ArchiveFile& f : in)
                    if (const std::string fl = lower(f.name); !fl.ends_with(".wav") && !fl.ends_with(".ogg") && fl != "staredit\\scenario.chk") eras["in maps: " + fl.substr(fl.rfind('\\') + 1)].insert(n);
            }
            ParseReport r;
            const Chk c = Chk::parse(b, &r);
            uint16_t w = 0, h = 0;
            if (!readDimensions(c, w, h) || !w || !h) return problem("maps", n, "has no size");
            if (r.truncatedSection || r.negativeSize || r.loopDetected || r.jumpBeforeStart) problem("maps", n, "the scenario has damaged sections");
            if (c.serialize() != b && !r.trailingBytes) problem("maps", n, "the scenario changes when it is written");
            for (const char* need : {"MTXM", "STR ", "TRIG", "UNIT", "ERA "}) {
                bool there = false;
                for (const Section& s : c.sections) there |= s.name.str() == need || (std::string(need) == "STR " && s.name.str() == "STRx");
                if (!there) problem("maps", n, std::string("has no section ") + need);
            }
        });
    }
    std::string note;
    for (const auto& [what, in] : eras) note += what + " x" + std::to_string(in.size()) + ", ";
    gReaders["maps"].note = note + std::to_string(mod.maps().size()) + " on the Mod page";
}

void checkFiles(const std::vector<std::string>& own, const ModFolderFiles& files, const GameData& game, bool videos) {
    for (const std::string& n : own) {
        const std::string l = lower(n);
        const GameFileKind kind = gameFileKind(n);
        Bytes b;
        if (kind == GameFileKind::Picture) {
            const std::string reader = "picture " + (l.ends_with(".dds.grp") ? std::string(".dds.grp") : l.substr(l.rfind('.')));
            with(reader, n, [&] {
                if (!readDisk(files.file(n), b)) return problem(reader, n, "cannot be read");
                GameFilePicture p;
                std::string error;
                int frames = 0, bad = 0;
                if (!gameFilePicture(game, n, b, 0, 0, p, error)) problem(reader, n, error + (b.size() >= 4 ? " (" + std::to_string(b.size()) + " bytes, starts " + [&] {
                    char h[40];
                    std::snprintf(h, sizeof h, "%02X %02X %02X %02X", b[0], b[1], b[2], b[3]);
                    return std::string(h);
                }() + ")" : ""));
                else frames = p.frames;
                for (int f = 1; f < std::min(frames, 40); ++f) bad += !gameFilePicture(game, n, b, 0, f, p, error);
                if (bad) problem(reader, n, std::to_string(bad) + " frames do not show: " + error);
                if (l.ends_with(".anim")) {
                    AnimFile a;
                    if (a.read(b, error) && a.write() != b) problem(reader, n, "is not the same when it is written with no change");
                }
                if (l.ends_with(".dds.grp")) {
                    DdsGrp g;
                    if (g.read(b, error) && g.write() != b) problem(reader, n, "is not the same when it is written with no change");
                }
            });
        } else if (kind == GameFileKind::Overlay) {
            with("overlay", n, [&] {
                OverlayFile o;
                std::string error;
                readDisk(files.file(n), b);
                if (!o.read(b, error)) problem("overlay", n, error);
                else if (o.write() != b) problem("overlay", n, "is not the same when it is written with no change");
            });
        } else if (kind == GameFileKind::Video && videos) {
            with("video", n, [&] {
                PortraitVideo v;
                std::string error;
                readDisk(files.file(n), b);
                if (!(l.ends_with(".smk") ? decodeSmacker(b, v, error) : decodeWebm(b, v, error, 16u << 20))) problem("video", n, error);
                else if (v.frames.empty()) problem("video", n, "has no pictures");
            });
        } else if (kind == GameFileKind::Text) {
            with("text", n, [&] {
                readDisk(files.file(n), b);
                gameFileText(n, b);
            });
        }
    }
}

// What a map with the mod draws: each image's art, the portraits, the tilesets.
void checkMapData(const GameMod& mod, const GameData& game, const ModFolderFiles& files) {
    GameData data;
    std::string error;
    with("map data", "open", [&] {
        if (!mod_data::open(data, game, mod.folder(), error)) return problem("map data", "open", error);
        UnitTypes types;
        UnitSprites sprites;
        if (!types.load(data, error)) problem("map data", "unit types", error);
        if (!sprites.load(data, error)) problem("map data", "sprites", error);
        int noName = 0;
        for (size_t i = mod_data::kFirstNewUnit; i < types.size(); ++i) noName += types[uint16_t(i)].name.rfind("Extra unit #", 0) == 0;
        gReaders["map data"].note = std::to_string(types.size()) + " units, " + std::to_string(noName) + " new ones with no name";
        for (const std::string& n : mod_data::notes(data)) problem("map data", "notes", n);
    });
    if (!data.isOpen()) return;
    const auto images = mod_data::table(data, "images");
    const ModArt art(game, mod.folder());
    if (images)
        for (int i = 0; i < images->schema().entries; ++i) {
            char name[32];
            std::snprintf(name, sizeof name, "anim\\main_%03d.anim", i);
            const bool hd = files.has(name), hd2 = files.has(std::string("HD2\\") + name);
            if (!hd && !hd2) continue;
            with("image art", "image " + std::to_string(i), [&] {
                for (const int scale : {4, 2}) {
                    AnimFile one;
                    AnimArt pictures;
                    ModArt::From from;
                    std::string why;
                    if (!art.read(scale, i, one, from, why)) {
                        if (!why.empty()) problem("image art", "image " + std::to_string(i) + (scale == 4 ? " HD" : " HD2"), why);
                        continue;
                    }
                    if (!one.images.empty() && !one.images[0].frames.empty() && !readAnimArt(one, 0, 0, 0, pictures, why)) problem("image art", "image " + std::to_string(i) + (scale == 4 ? " HD" : " HD2"), why);
                }
                AnimImage shown;
                std::string why;
                if (!loadAnimImage(data, i, GraphicsQuality::HD, shown, why)) problem("image art", "image " + std::to_string(i) + " on a map", why);
            });
        }
    with("image names", "images.dat", [&] {
        const DatField* f = images ? images->field("GRP File") : nullptr;
        const auto names = files.strings("arr\\images.tbl");
        if (!f) return;
        for (int i = f->first; i <= f->last; ++i)
            if (const uint32_t v = images->value(*f, i); v > names.size()) problem("image names", "image " + std::to_string(i), "GRP File " + std::to_string(v) + " is past the end of images.tbl (" + std::to_string(names.size()) + ")");
        gReaders["image names"].note = std::to_string(names.size()) + " names" + (files.has("arr\\images.tbl") ? " (the mod's)" : "");
    });
    with("portraits", "portdata", [&] {
        const auto ports = mod_data::table(data, "portdata");
        const auto names = files.strings("arr\\portdata.tbl");
        const DatField* f = ports ? ports->field("Portrait File") : nullptr;
        if (!ports || !f) return problem("portraits", "portdata.dat", "has no field Portrait File");
        int art1 = 0;
        std::set<uint32_t> seen;
        for (const DatField& p : ports->schema().fields) {
            if (p.name.find("Portrait File") == std::string::npos && p.name.find("Portrait") == std::string::npos) continue;
            for (int e = p.first; e <= p.last; ++e) {
                const uint32_t v = ports->value(p, e);
                if (!v || !seen.insert(v).second) continue;
                if (v > names.size()) {
                    problem("portraits", p.name + " " + std::to_string(e), "is " + std::to_string(v) + ", and portdata.tbl has " + std::to_string(names.size()) + " names");
                    continue;
                }
                Bytes b;
                std::string why;
                if (readPortraitFile(data, names[v - 1], 0, GraphicsQuality::HD2, false, b, why)) ++art1;
                else problem("portraits", names[v - 1], why);
            }
        }
        gReaders["portraits"].note = std::to_string(ports->schema().entries) + " entries, " + std::to_string(names.size()) + " names, " + std::to_string(art1) + " with a video";
    });
    for (uint16_t era = 0; era < 8; ++era)
        with("tilesets", "tileset " + std::to_string(era), [&] {
            Tileset own, stock;
            std::string why;
            if (!own.load(data, era, why)) return problem("tilesets", "tileset " + std::to_string(era), why);
            if (!stock.load(game, era, why)) return;
            if (own.groups.size() != stock.groups.size() || own.megatiles != stock.megatiles || own.minitiles != stock.minitiles)
                gReaders["tilesets"].note += std::to_string(era) + ": " + std::to_string(own.groups.size()) + " groups, " + std::to_string(own.megatiles.size()) + " megatiles; ";
        });
    with("stars", "parallax", [&] {
        StarField s;
        std::string why;
        for (const GraphicsQuality q : {GraphicsQuality::HD, GraphicsQuality::HD2, GraphicsQuality::SD})
            if (!readStarField(data, q, false, s, why)) problem("stars", "parallax", why);
    });
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::puts("usage: mod_check <mod folder> <StarCraft folder> [--max <n>] [--only <reader>] [--no-video]"), 2;
#ifdef _WIN32
    _set_se_translator([](unsigned code, _EXCEPTION_POINTERS*) {
        char t[48];
        std::snprintf(t, sizeof t, "memory error 0x%08X", code);
        throw std::runtime_error(t);
    });
#endif
    bool videos = true;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--no-video") videos = false;
        else if (a == "--max" && i + 1 < argc) gMax = std::atoi(argv[++i]);
        else if (a == "--only" && i + 1 < argc) gOnly = argv[++i];
    }
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(5));
            const long long since = gSince;
            if (!since || seconds() - since < 180) continue;
            std::lock_guard<std::mutex> lock(gNowLock);
            std::printf("HANG: more than 3 minutes in %s\n", gNow.c_str());
            std::fflush(stdout);
            std::_Exit(3);
        }
    }).detach();

    GameData game;
    GameMod mod;
    std::string error;
    if (!game.open(argv[2], error)) return std::printf("The game does not open: %s\n", error.c_str()), 2;
    if (!mod.open(argv[1], error)) return std::printf("The mod does not open: %s\n", error.c_str()), 1;
    const ModFolderFiles files(game, mod.folder());
    const std::vector<std::string> gameNames = game.listFiles();
    std::set<std::string> inGame;
    for (const std::string& n : gameNames) inGame.insert(lower(n));
    std::vector<std::string> own;
    std::map<std::string, std::pair<int, std::string>> other;  // (the kinds of files that no reader takes, with one of them)
    int only = 0;
    for (const auto& e : files.list(gameNames)) {
        if (!e.mod) continue;
        own.push_back(e.name);
        only += !e.game;
        const std::string l = lower(e.name), base = l.substr(l.rfind('\\') + 1);
        const size_t dot = base.rfind('.');
        if (gameFileKind(e.name) != GameFileKind::Other || l.ends_with(".dat") || l.ends_with(".chk") || l.ends_with(".scx") || l.ends_with(".scm")) continue;
        auto& o = other[dot == std::string::npos ? base : base.substr(dot)];
        if (!o.first++) o.second = e.name;
    }
    std::printf("%zu files, %d of them are not in the game\n", own.size(), only);

    checkPlugins(mod, files);
    checkMissionFiles(own, files);
    checkDats(mod, own, files, game);
    checkTexts(mod, game, own, files);
    checkScripts(mod, game, files);
    checkAi(files);
    checkCampaign(mod, game, files, own);
    checkMapData(mod, game, files);
    checkFiles(own, files, game, videos);

    std::printf("\n%-20s %7s %9s\n", "reader", "files", "problems");
    int all = 0;
    for (const auto& [name, r] : gReaders) std::printf("%-20s %7d %9d  %s\n", name.c_str(), r.files, r.problems, r.note.c_str()), all += r.problems;
    std::printf("\nNo reader (shown as bytes):\n");
    for (const auto& [ext, o] : other) std::printf("  %-20s %5d  %s\n", ext.c_str(), o.first, o.second.c_str());
    std::fflush(stdout);
    std::_Exit(all ? 1 : 0);  // (the watching thread)
}
