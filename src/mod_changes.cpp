#include "stardraft/mod_changes.h"

#include <algorithm>
#include <cctype>
#include <map>

#include "stardraft/classic_settings.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/firegraft.h"
#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"
#include "stardraft/iscript.h"
#include "stardraft/anim_file.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_interface.h"
#include "stardraft/mod_languages.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/mod_wires.h"
#include "stardraft/sfx_list.h"
#include "stardraft/units.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

constexpr int kClassicUnits = 228, kNewUnits = 261;  // (the numbers between stand for "none" and groups of units)
constexpr const char* kSfx = "rez\\sfx.json";

std::string lowerName(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// "locales\koKR\Assets\rez\a.txt": the name without its language, in lower case.
std::string plainName(const std::string& name) {
    const std::string n = lowerName(name);
    return n.size() > 20 && n.compare(0, 8, "locales\\") == 0 && n.compare(12, 8, "\\assets\\") == 0 ? n.substr(20) : n;
}
std::string fileName(const fs::path& p) {  // (as ModFolderFiles has it, in lower case)
    const auto s = p.u8string();
    return lowerName(std::string(s.begin(), s.end()));
}
std::string withoutQuality(std::string n) {
    for (const char* q : {"hd2\\", "sd\\"})
        if (n.rfind(q, 0) == 0) return n.substr(std::string(q).size());
    return n;
}

// Units that others make without a button that names them (larvae, eggs, merged units and the like).
struct Makes {
    int unit, other;
};
constexpr Makes kMakes[] = {{131, 35}, {132, 35}, {133, 35}, {35, 36}, {38, 97}, {43, 59}, {45, 40}, {2, 13}, {107, 33}, {83, 85}, {72, 73}, {82, 73}, {81, 73}, {108, 14}, {46, 202}, {60, 105}, {67, 68}, {61, 63}};

// The entry that a value points at, and its .dat (empty: none that counts here).
std::string target(const std::string& dat, const DatField& f) {
    if (f.name == "Sel.Circle Image" || (dat == "weapons" && f.name == "Unused")) return {};
    if (f.ref == "units") return dat == "units" && f.name.rfind("Subunit", 0) == 0 ? f.ref : std::string();
    if (!f.ref.empty()) return f.ref;
    if (f.name == "Icon" || f.name == "Highlight" || f.name == "Command Icon") return "icons";
    if (f.name == "Wireframe") return "wireframes";
    if (f.name == "Iscript ID") return "iscript";
    if (f.name == "Label" || f.name == "Target Error Message") return "strings";
    return {};
}

}  // namespace

struct ModChanges::Tables {
    std::map<std::string, DatTable> dat;
    ButtonSets buttons;
    std::vector<uint32_t> unitSets = DatTable::extendedDefault("units", 0x44);  // of classic files
    std::map<int, int> unitText;  // the text with the name of a new unit

    const DatTable* find(const std::string& name) const {
        const auto it = dat.find(name);
        return it == dat.end() ? nullptr : &it->second;
    }
    bool has(const DataEntry& e) const {
        if (e.first == "units" || e.first == "strings" || e.first == "icons" || e.first == "wireframes" || e.first == "iscript" || e.first == "buttons") {
            if (e.first != "units") return e.second >= 0;
        }
        const DatTable* t = find(e.first);
        if (!t || e.second < 0 || e.second >= t->schema().entries) return false;
        const auto [first, count] = t->reserved();
        return e.second < first || e.second >= first + count;
    }
    int buttonSet(int unit) const {
        const DatTable* t = find("units");
        if (t && t->extended())
            if (const DatField* f = t->field("Button Set")) return f->covers(unit) ? int(t->value(*f, unit)) : -1;
        return unit >= 0 && size_t(unit) < unitSets.size() ? int(unitSets[size_t(unit)]) : -1;
    }
};

MapUnits mapUnits(const GameData& game, const Chk& chk, const MissionChoices* choices) {
    MapUnits out;
    const Bytes owners = chk.effective("OWNR"), forces = chk.effective("FORC");
    const auto active = [&](int p) { return p < 8 && (owners.size() <= size_t(p) || (owners[size_t(p)] != 0 && owners[size_t(p)] != 7)); };
    // The players of a trigger's group; `run`: the ones that the trigger runs for.
    const auto playersOf = [&](uint32_t group, const std::set<int>& run) {
        std::set<int> to;
        if (group < 12) to.insert(int(group));
        else if (group == 13) to = run;
        else
            for (int p = 0; p < 8; ++p)
                if (active(p) && (group < 18 || group > 21 || (size_t(p) < forces.size() ? forces[size_t(p)] : 0u) == group - 18)) to.insert(p);
        return to;
    };
    const auto give = [&](const std::set<int>& to, int unit) {
        if (unit < kClassicUnits || unit >= kNewUnits)
            for (const int p : to) out.units[size_t(p)].insert(unit);
    };
    for (const Unit& u : readUnits(chk))
        if (u.owner < MapUnits::kPlayers) give({int(u.owner)}, u.type);
    for (const ClassicTrigger& t : readClassicTriggers(chk).triggers) {
        if (t.disabled()) continue;
        std::set<int> run;
        for (uint32_t g = 0; g < uint32_t(kClassicGroups); ++g)
            if (t.runsFor(int(g))) run.merge(playersOf(g, {}));
        for (const ClassicAction& a : t.actions) {
            if (a.flags & 2) continue;
            if (a.type == 44 || a.type == 11) give(playersOf(a.player, run), a.unit);  // Create units (with properties)
            if (a.type == 48) give(playersOf(a.number, run), a.unit);                  // Give units
        }
    }
    // What the map's settings let them use, then the files beside the map. A mod's own files say it in the end, so a "yes" of one of them counts.
    SettingDefaults defaults;
    std::string none;
    if (defaults.load(game, none)) {
        const UnitSettings u = readUnitSettings(chk, defaults);
        const UpgradeSettings g = readUpgradeSettings(chk, defaults);
        const TechSettings t = readTechSettings(chk, defaults);
        for (size_t p = 0; p < size_t(MapUnits::kPlayers); ++p) {
            for (size_t i = 0; i < u.availability.size(); ++i)
                if (const auto& a = u.availability[i]; !(a.usesDefault[p] ? a.global : a.player[p])) out.noUnits[p].insert(int(i));
            for (size_t i = 0; i < g.levels.size(); ++i)
                if (const auto& a = g.levels[i]; !(a.usesDefault[p] ? a.defaultMax : a.max[p]) && !(a.usesDefault[p] ? a.defaultStart : a.start[p])) out.noUpgrades[p].insert(int(i));
            for (size_t i = 0; i < t.players.size(); ++i)
                if (const auto& a = t.players[i]; !(a.usesDefault[p] ? a.defaultAvailable || a.defaultResearched : a.available[p] || a.researched[p])) out.noTechs[p].insert(int(i));
        }
    }
    const auto rows = [&](const MissionChoices& file) {
        for (const MissionChoice& c : file.choices())
            for (const ChoiceEffect& e : c.effects)
                for (const int n : e.players) {
                    const size_t p = size_t(n - 1);  // (the files count players from 1)
                    if (n < 1 || n > MapUnits::kPlayers) continue;
                    const auto set = [&](std::set<int>& no, bool can) { if (can) no.erase(e.id); };
                    if (e.kind == ChoiceEffect::Kind::Upgrade) set(out.noUpgrades[p], e.value > 0 || e.most > 0);
                    if (e.kind == ChoiceEffect::Kind::Tech) set(out.noTechs[p], e.value > 0 || e.most > 0);
                    if (e.kind == ChoiceEffect::Kind::Unit) set(out.noUnits[p], e.value > 0);
                }
    };
    if (choices) {
        rows(*choices);
        for (const MissionChoice& c : choices->choices())
            for (const ChoiceEffect& e : c.effects)
                if (e.kind == ChoiceEffect::Kind::Spawn)
                    for (const int n : e.players)
                        if (n >= 1 && n <= MapUnits::kPlayers && e.id >= 0) out.units[size_t(n - 1)].insert(e.id);
    }
    return out;
}

void ModChanges::load(const GameData& game, const fs::path& folder, const std::string& language) {
    changes_.clear(), notes_.clear();
    auto all = std::make_shared<Tables>();
    const ModFolderFiles files(game, folder);
    GameMod mod;
    std::string error;
    const auto note = [&] { if (!error.empty()) notes_.push_back(error), error.clear(); };
    if (!mod.open(folder, error)) return note();
    using Kind = ModChange::Kind;
    std::set<std::string> known;  // the files that were read for the changes of entries

    for (const DatSchema& sc : DatSchema::all()) {
        DatTable t;
        if (!t.load(game, sc, error) || (sc.name != "sfxdata" && !mod.loadTable(t, error))) {
            note();
            continue;
        }
        if (sc.name != "sfxdata") known.insert("arr\\" + sc.name + ".dat");
        const auto [first, count] = t.reserved();
        // The game has no file with the fields that only the extended format has: these have its values there.
        std::map<std::string, std::vector<uint32_t>> defaults;
        const DatField* const flags = t.field("Special Ability Flags");
        for (const DatField& f : t.schema().fields)
            if (t.extended() && f.index >= 1000) defaults[f.name] = DatTable::extendedDefault(sc.name, f.index - 1000);
        const auto isExtra = [&](const DatField& f, int e) {
            const auto d = defaults.find(f.name);
            if (d == defaults.end()) return false;
            if (size_t(e) >= d->second.size()) return true;
            uint32_t was = d->second[size_t(e)];
            const uint32_t now = t.value(f, e);
            if (now == was) return true;
            // (a new extended file has this flag for each unit that burrows but the Drone: DatTable::makeExtended)
            if (f.name == "AI Flags" && flags && flags->covers(e) && t.value(*flags, e) & 0x100000 && e != 41 && now == (was | 1)) return true;
            changes_.push_back({Kind::Value, {sc.name, e}, f.name, {}, was, now, {}, {}});
            return true;
        };
        const int half = sc.name == "portdata" ? 2 : 1;  // (portdata.dat: the idle portraits, then the talking ones)
        for (int e = 0; e < t.schema().entries && sc.name != "sfxdata"; ++e) {
            if (e >= first && e < first + count) continue;
            if (e % (t.schema().entries / half) >= sc.entries / half) {
                changes_.push_back({Kind::New, {sc.name, e}, {}, {}, 0, 0, {}, {}});
                continue;
            }
            for (const DatField& f : t.schema().fields)
                if (f.covers(e) && !isExtra(f, e) && t.changed(f, e)) changes_.push_back({Kind::Value, {sc.name, e}, f.name, {}, t.stock(f, e), t.value(f, e), {}, {}});
        }
        all->dat.emplace(sc.name, std::move(t));
    }

    // The requirements: the lists of the extended files, or the ones of a .fgp file.
    Requirements reqs;
    reqs.startMod();
    Firegraft fire;
    const bool other = mod.firegraftCounts(), read = other && mod.loadFiregraft(fire, error);
    note();
    bool allOfIt = read && fire.panelUnits().empty();  // (no table has the status panels)
    for (int k = 0; k < Requirements::kKinds; ++k) {
        const std::string dat = Requirements::kind(k).dat;
        const DatTable* t = all->find(dat);
        std::vector<RequirementList> lists;
        if (!t || !t->requirementLists(k, lists, error)) {
            note();
            continue;
        }
        if (other && !t->extended()) {
            const int n = int(lists.size());
            lists.clear();
            if (read && !fire.requirementLists(k, n, lists, error)) note(), lists.clear(), allOfIt = false;
        }
        reqs.setModLists(k, std::move(lists));
        const int most = std::min(reqs.entries(k), DatSchema::find(dat)->entries);
        for (int e = 0; e < most; ++e)
            if (reqs.changed(k, e)) changes_.push_back({Kind::Other, {dat, e}, "Requirements", {}, 0, 0, {}, {}});
    }

    if (!other || files.has("arr\\buttons.dat")) {
        if (mod.loadButtons(all->buttons, error)) known.insert("arr\\buttons.dat");
    } else if (read) {
        // (Another version of the game numbers the functions of the buttons in another way.)
        std::vector<int> sets, linked;
        if (fire.version() != "1.16.1") error = "the Firegraft file is for version " + fire.version() + " of the game, not 1.16.1";
        const DatTable* units = all->find("units");
        if (error.empty() && fire.buttonSets(all->buttons, sets, linked, error)) {
            for (int u = 0; u < kClassicUnits && units && !units->extended(); ++u)
                if (size_t(u) < sets.size() && size_t(u) < all->unitSets.size() && sets[size_t(u)] != int(all->unitSets[size_t(u)])) changes_.push_back({Kind::Other, {"units", u}, "Button Set", {}, 0, 0, {}, {}});
            if (units && !units->extended()) all->unitSets.assign(sets.begin(), sets.end());
        } else allOfIt = false;
    }
    note();
    if (allOfIt) known.insert(fileName(mod.firegraftFile()));
    for (int s = 0; s < all->buttons.count(); ++s)
        if (all->buttons.changed(s)) changes_.push_back({Kind::Other, {"buttons", s}, {}, {}, 0, 0, {}, {}});

    StatTxt texts;
    if (mod.loadTexts(texts, game, error, language)) {
        const ModFolderFiles inXml = files.withXmlTexts();
        known.insert(lowerName(inXml.place(languagePlace(inXml, "rez\\stat_txt.json", language).name)));
        for (const auto& [i, text] : texts.edits()) changes_.push_back({Kind::Text, {"strings", i + 1}, {}, {}, 0, 0, texts.stock(i), text});
        for (int u = kClassicUnits; all->find("units") && u < all->find("units")->schema().entries; ++u)
            if (const int at = texts.find("FIRST_UNIT_STRING-" + std::to_string(u)); at >= 0) all->unitText[u] = at + 1;
    }
    note();

    iscript::ModScripts scripts;
    if (files.has("scripts\\iscript.bin") || files.has("scripts\\iscript.txt")) {
        if (scripts.load(mod, game, error) && scripts.loaded()) {
            known.insert(mod_plugins::has(mod, "aice") ? "scripts\\iscript.txt" : "scripts\\iscript.bin");
            if (scripts.text().text() != scripts.gameText().text())
                for (const int id : scripts.text().ids()) {
                    const bool there = scripts.gameText().has(id);
                    if (!there || scripts.text().script(id) != scripts.gameText().script(id)) changes_.push_back({there ? Kind::Other : Kind::New, {"iscript", id}, {}, {}, 0, 0, {}, {}});
                }
        }
        note();
    }

    // The pictures and the colors of the tabs Icons, Wireframes, Interface and Colors.
    const std::string sizes[] = {"", "hd2\\", "sd\\"};
    const auto entry = [&](bool fresh, const char* dat, int e, const char* field = "") { changes_.push_back({fresh ? Kind::New : Kind::Other, {dat, e}, field, {}, 0, 0, {}, {}}); };
    const auto any = [&](const std::string& name) { return std::any_of(std::begin(sizes), std::end(sizes), [&](const std::string& s) { return files.has(s + name); }); };
    const auto knownSizes = [&](const std::string& name) {
        for (const std::string& s : sizes) known.insert(s + name);
    };
    if (const std::string icons = "unit\\cmdicons\\cmdicons.dds.grp"; any(icons)) {
        std::set<int> frames;
        int count = 0;
        bool ok = true;
        for (const std::string& s : sizes) {
            Bytes f;
            bool mod = false;
            DdsGrp now, was;
            if (!ok || !files.has(s + icons)) continue;
            ok = files.read(s + icons, f, mod, error) && now.read(f, error);
            if (std::string none; !game.readFileOffThread(s + icons, f, none) || !was.read(f, none)) was = {};
            count = std::max(count, int(was.frames.size()));
            for (size_t k = 0; ok && k < now.frames.size(); ++k)
                if (k >= was.frames.size() || now.frames[k].dds != was.frames[k].dds) frames.insert(int(k));
        }
        if (ok) knownSizes(icons);
        for (const int k : ok ? frames : std::set<int>{}) entry(k >= count, "icons", k);
        note();
    }
    for (const WireKind kind : {WireKind::Single, WireKind::Group, WireKind::Transport}) {
        const std::string name = lowerName(std::string("unit\\wirefram\\") + ModWires::name(kind));
        if (!any(name + ".dds.grp")) continue;
        int count = 0, there = 0;
        std::set<int> frames;
        if (ModWires(game, folder).survey(kind, count, frames, error)) {
            knownSizes(name + ".dds.grp"), known.insert(name + ".grp");
            Bytes f;
            DdsGrp was;
            if (std::string none; game.readFileOffThread("SD\\" + name + ".dds.grp", f, none) && was.read(f, none)) there = int(was.frames.size());
            for (const int k : frames) entry(k >= there, "wireframes", k, kind == WireKind::Single ? "" : kind == WireKind::Group ? "Group" : "Transport");
        }
        note();
    }
    {
        std::map<std::string, std::set<int>> read;
        const auto& all = interfacePictures();
        for (size_t i = 0; i < all.size(); ++i) {
            const std::string name = lowerName(std::string(all[i].file) + ".dds.grp");
            if (!any(name)) continue;
            const auto [it, fresh] = read.try_emplace(name);
            if (fresh && !ModInterface(game, folder).changed(all[i].file, it->second, error)) it->second.clear();
            else if (fresh) knownSizes(name);
            if (fresh) note();
            if (all[i].frame < 0 ? !it->second.empty() : it->second.count(all[i].frame) > 0) entry(false, "interface", int(i));
        }
    }
    if (files.has(PlayerColors::kUnits) || files.has(PlayerColors::kMinimap)) {
        PlayerColors colors;
        if (colors.load(game, folder, error)) {
            known.insert(PlayerColors::kUnits), known.insert(PlayerColors::kMinimap);
            for (int k = 0; k < colors.count(); ++k)
                if (k >= colors.gameCount() || colors.changed(k)) entry(k >= colors.gameCount(), "colors", k);
        }
        note();
    }

    // The sounds by their files, for the files of the mod too.
    std::map<std::string, std::vector<int>> soundOf;
    Bytes b;
    bool own = false;
    SfxList now, stock;
    bool heard = campaignRead(game, files, kSfx, b, own, error, language) && now.read(b, error);
    if (heard) {
        for (size_t i = 0; i < now.sounds().size(); ++i) soundOf[lowerName(now.sounds()[i].file)].push_back(int(i));
        if (own && (heard = campaignReadGame(game, kSfx, b, error, language) && stock.read(b, error))) {
            known.insert(lowerName(languagePlace(files, kSfx, language).name));
            for (size_t i = 0; i < now.sounds().size(); ++i) {
                if (i >= stock.sounds().size()) changes_.push_back({Kind::New, {"sfxdata", int(i)}, {}, {}, 0, 0, {}, {}});
                else if (now.sounds()[i].file != stock.sounds()[i].file) changes_.push_back({Kind::Sound, {"sfxdata", int(i)}, "Sound File", {}, 0, 0, stock.sounds()[i].file, now.sounds()[i].file});
                else if (now.sounds()[i] != stock.sounds()[i]) changes_.push_back({Kind::Other, {"sfxdata", int(i)}, {}, {}, 0, 0, {}, {}});
            }
        }
    }
    if (heard) error.clear();  // (of a place that does not have it)
    note();
    std::vector<std::pair<std::string, int>> portraits;  // the start of the file names of a portrait
    const std::vector<std::string> portraitNames = files.strings("arr\\portdata.tbl");
    if (const DatTable* t = all->find("portdata"))
        if (const DatField* f = t->field("Portrait File"))
            for (int e = f->first; e <= f->last && e < t->schema().entries; ++e)
                if (const uint32_t n = t->value(*f, e); n && n <= portraitNames.size() && !portraitNames[n - 1].empty()) portraits.push_back({"portrait\\" + lowerName(portraitNames[n - 1]), e});

    const auto rank = [](const DataEntry& e) {
        static const char* const kOrder[] = {"units", "weapons", "upgrades", "techdata", "buttons", "orders", "flingy", "sprites", "images", "iscript", "sfxdata", "portdata", "strings", "icons", "wireframes", "interface", "colors"};
        for (size_t i = 0; i < std::size(kOrder); ++i)
            if (e.first == kOrder[i]) return int(i);
        return 99;
    };
    std::stable_sort(changes_.begin(), changes_.end(), [&](const ModChange& a, const ModChange& c) { return std::make_pair(rank(a.at), a.at) < std::make_pair(rank(c.at), c.at); });

    // (The extended set has a mapdata.dat too: the same missions as the game's are no change.)
    if (Bytes maps; files.has("arr\\mapdata.dat") && files.read("arr\\mapdata.dat", b, own, error) && game.readFileOffThread("arr\\mapdata.dat", maps, error) && b.size() >= maps.size() && std::equal(maps.begin(), maps.end(), b.end() - std::ptrdiff_t(maps.size()))) known.insert("arr\\mapdata.dat");
    error.clear();

    std::vector<ModChange> rest;
    for (const auto& f : files.list({})) {
        const std::string plain = plainName(f.name), name = withoutQuality(plain);
        if (!f.mod || known.count(lowerName(f.name))) continue;
        ModChange c{Kind::File, {}, {}, f.name, 0, 0, {}, {}};
        std::vector<int> entries;
        std::string dat;
        if (int n = -1; name.rfind("anim\\main_", 0) == 0 && name.size() > 15 && name.ends_with(".anim")) {
            n = std::atoi(name.c_str() + 10);
            if (all->has({"images", n})) dat = "images", entries.push_back(n);
        } else if (name.rfind("sound\\", 0) == 0) {
            if (const auto it = soundOf.find(name.substr(6)); it != soundOf.end()) dat = "sfxdata", entries = it->second;
        } else if (name.rfind("portrait\\", 0) == 0) {
            dat = "portdata";
            for (const auto& [start, e] : portraits)
                if (name.rfind(start, 0) == 0) entries.push_back(e);
        }
        if (entries.empty()) rest.push_back(std::move(c));
        for (const int e : entries) {
            c.kind = Kind::EntryFile, c.at = {dat, e};
            const auto after = std::upper_bound(changes_.begin(), changes_.end(), c, [&](const ModChange& a, const ModChange& d) { return std::make_pair(rank(a.at), a.at) < std::make_pair(rank(d.at), d.at); });
            changes_.insert(after, c);
        }
    }
    changes_.insert(changes_.end(), rest.begin(), rest.end());
    tables_ = std::move(all);
}

std::set<DataEntry> ModChanges::uses(const MapUnits& map) const {
    std::set<DataEntry> out;
    if (!tables_) return out;
    const Tables& t = *tables_;
    std::vector<DataEntry> open;
    const auto add = [&](const std::string& dat, int e) {
        if (t.has({dat, e}) && out.insert({dat, e}).second) open.push_back({dat, e});
    };
    // First each player's units, with what their buttons make.
    for (size_t p = 0; p < map.units.size(); ++p) {
        std::set<int> units, sets;
        std::vector<int> next(map.units[p].begin(), map.units[p].end());
        const auto buttons = [&](auto&& self, int set) -> void {
            if (set < 0 || set >= t.buttons.count() || !sets.insert(set).second) return;
            add("buttons", set);
            for (const Button& b : t.buttons.set(set)) {
                const ButtonFunctionDef* a = ButtonSets::action(b.action);
                const std::string arg = a && a->arg ? a->arg : "";
                if (arg == "units" && map.noUnits[p].count(b.actionArg)) continue;
                if (arg == "upgrades" && map.noUpgrades[p].count(b.actionArg)) continue;
                if (arg == "techdata" && map.noTechs[p].count(b.actionArg)) continue;
                if (arg == "units") next.push_back(b.actionArg);
                else if (arg == "buttons") self(self, t.buttonSet(b.actionArg));
                else if (!arg.empty()) add(arg, b.actionArg);
                add("icons", b.icon);
                for (const int s : {b.enabledString, b.disabledString})
                    if (s) add("strings", s);
            }
        };
        while (!next.empty()) {
            const int u = next.back();
            next.pop_back();
            if (!t.has({"units", u}) || !units.insert(u).second) continue;
            add("units", u);
            for (const Makes& m : kMakes)
                if (m.unit == u && !map.noUnits[p].count(m.other)) next.push_back(m.other);
            buttons(buttons, t.buttonSet(u));
        }
    }
    // Then where their values lead.
    const DatTable* weapons = t.find("weapons");
    const DatField* spell = weapons ? weapons->field("Unused") : nullptr;  // (the technology that a weapon belongs to)
    while (!open.empty()) {
        const DataEntry e = open.back();
        open.pop_back();
        if (e.first == "units") {
            if (e.second < kClassicUnits) add("strings", e.second + 1);
            else if (const auto it = t.unitText.find(e.second); it != t.unitText.end()) add("strings", it->second);
        }
        if (e.first == "techdata" && spell && e.second > 0)
            for (int w = spell->first; w <= spell->last; ++w)
                if (int(weapons->value(*spell, w)) == e.second) add("weapons", w);
        const DatTable* table = t.find(e.first);
        if (!table) continue;
        for (const DatField& f : table->schema().fields) {
            const std::string dat = f.covers(e.second) ? target(e.first, f) : std::string();
            if (dat.empty()) continue;
            const int v = int(table->value(f, e.second));
            if (dat == "strings" && !v) continue;
            add(dat, v);
            if (const DatTable* p = dat == "portdata" ? t.find(dat) : nullptr; p && v < p->schema().entries / 2) add(dat, v + p->schema().entries / 2);  // (the talking one)
            if (dat == "sfxdata" && f.name.ends_with(" Start"))  // (all sounds up to the last one)
                if (const DatField* end = table->field(f.name.substr(0, f.name.size() - 5) + "End"); end && end->covers(e.second))
                    for (int s = v + 1; s <= int(table->value(*end, e.second)); ++s) add(dat, s);
        }
    }
    return out;
}

bool missionOwns(const CampaignMission& m, const std::string& file) {
    const std::string name = plainName(file);
    if (!m.map.empty()) {
        const std::string map = lowerName(m.map), end = "\\staredit\\scenario.chk", dir = map.ends_with(end) ? map.substr(0, map.size() - end.size() + 1) : map;
        if (name.rfind(dir, 0) == 0) return true;
    }
    if (!m.texts.empty() && name == lowerName(m.texts)) return true;
    return std::any_of(m.stories.begin(), m.stories.end(), [&](const CampaignStory& s) { return name == lowerName(s.name); });
}

}  // namespace stardraft
