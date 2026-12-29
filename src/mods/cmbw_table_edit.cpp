// The Data workspace's tables on a Cosmonarchy BW map, and the trigger that has the map's changes to them
// (mods/cmbw_table_edit.h). How the game reads the lines: Cosmonarchy-GPTP systems/triggers/table_edit.h and
// trigger_parser.cpp:
//   - a list of ids is "5|7"; a value is a decimal or hexadecimal number up to 2^31 - 1, with no sign (a 16-bit value of
//     -1 is written as 65535);
//   - the unit flags are read by their names only (a number is read wrong), with |= to set and &= to clear;
//   - the ground and air weapon take no operator;
//   - an empty box or point value is 0, so a line has all of its numbers.
// A unit's Sprite is not in the mod's tables and has a command of its own, unit_sprite (triggers.cpp, trigger_system.cpp): in
// each frame the game gives the units of the type, also those on the map from before the triggers, the sprite's image. A unit's
// name is set_player_unit_name: the names of the units that the players have (not the texts of a unit type, as a button's).

#include "stardraft/mods/cmbw_table_edit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <set>

#include "../byteio.h"
#include "../tbl.h"
#include "stardraft/classic_settings.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/mods/cmbw.h"

namespace stardraft::cmbw {

std::vector<int> datexWidths(const std::string& name);  // (cmbw.cpp: the bytes of each array of units, weapons and flingy.datex)
std::vector<std::string> datexLabels(const GameData& data, const std::string& name);

const char* const kTableEditsMark = "# StarDraft data changes: use the Data workspace to change them";

namespace {

enum class Kind { Number, Bool, Weapon, Flags, UnitSprite };
struct Stat {
    const char *dat, *field, *stat;
    Kind kind;
    int part, parts;  // a point's or a box's numbers have one line
};
constexpr Stat kStats[] = {
    {"units", "Hit Points", "health", Kind::Number, 0, 1},
    {"units", "Shield Enable", "shields_enabled", Kind::Bool, 0, 1},
    {"units", "Shield Amount", "shields", Kind::Number, 0, 1},
    {"units", "Armor", "armor", Kind::Number, 0, 1},
    {"units", "Ground Weapon", "ground_weapon", Kind::Weapon, 0, 1},
    {"units", "Air Weapon", "air_weapon", Kind::Weapon, 0, 1},
    {"units", "Target Acquisition Range", "seek_range", Kind::Number, 0, 1},
    {"units", "Sight Range", "sight_range", Kind::Number, 0, 1},
    {"units", "Elevation Level", "elevation", Kind::Number, 0, 1},
    {"units", "Mineral Cost", "mineral_cost", Kind::Number, 0, 1},
    {"units", "Vespene Cost", "vespene_cost", Kind::Number, 0, 1},
    {"units", "Build Time", "time_cost", Kind::Number, 0, 1},
    {"units", "Supply Provided", "supply_provided", Kind::Number, 0, 1},
    {"units", "Supply Required", "supply_cost", Kind::Number, 0, 1},
    {"units", "Space Required", "space_cost", Kind::Number, 0, 1},
    {"units", "Space Provided", "space_provided", Kind::Number, 0, 1},
    {"units", "Build Score", "build_score", Kind::Number, 0, 1},
    {"units", "Destroy Score", "destroy_score", Kind::Number, 0, 1},
    {"units", "Staredit Group Flags", "group_flags", Kind::Flags, 0, 1},
    {"units", "Special Ability Flags", "base_property", Kind::Flags, 0, 1},
    {"units", "Unknown (old Movement)", "movement_flags", Kind::Flags, 0, 1},
    {"units", "Unit Direction", "start_direction", Kind::Number, 0, 1},
    {"units", "Portrait", "portrait_id", Kind::Number, 0, 1},
    {"units", "Ready Sound", "sound_ready", Kind::Number, 0, 1},
    {"units", "What Sound Start", "sound_what_first", Kind::Number, 0, 1},
    {"units", "What Sound End", "sound_what_last", Kind::Number, 0, 1},
    {"units", "Piss Sound Start", "sound_annoyed_first", Kind::Number, 0, 1},
    {"units", "Piss Sound End", "sound_annoyed_last", Kind::Number, 0, 1},
    {"units", "Yes Sound Start", "sound_yes_first", Kind::Number, 0, 1},
    {"units", "Yes Sound End", "sound_yes_last", Kind::Number, 0, 1},
    {"units", "StarEdit Placement Box Width", "building_dimensions", Kind::Number, 0, 2},
    {"units", "StarEdit Placement Box Height", "building_dimensions", Kind::Number, 1, 2},
    {"units", "Addon Horizontal (X) Position", "addon_placement", Kind::Number, 0, 2},
    {"units", "Addon Vertical (Y) Position", "addon_placement", Kind::Number, 1, 2},
    {"units", "Unit Size Left", "unit_bounds", Kind::Number, 0, 4},
    {"units", "Unit Size Up", "unit_bounds", Kind::Number, 1, 4},
    {"units", "Unit Size Right", "unit_bounds", Kind::Number, 2, 4},
    {"units", "Unit Size Down", "unit_bounds", Kind::Number, 3, 4},
    {"units", "Sprite", "unit_sprite", Kind::UnitSprite, 0, 1},
    {"weapons", "Damage Amount", "damage", Kind::Number, 0, 1},
    {"weapons", "Damage Bonus", "armor_pen", Kind::Number, 0, 1},
    {"weapons", "Damage Factor", "factor", Kind::Number, 0, 1},
    {"weapons", "Weapon Cooldown", "cooldown", Kind::Number, 0, 1},
    {"weapons", "Target Flags", "target_flags", Kind::Number, 0, 1},  // (read as a number: no names)
    {"weapons", "Minimum Range", "min_range", Kind::Number, 0, 1},
    {"weapons", "Maximum Range", "range", Kind::Number, 0, 1},
    {"weapons", "Outer Splash Range", "outer_splash", Kind::Number, 0, 1},
    {"weapons", "Medium Splash Range", "medium_splash", Kind::Number, 0, 1},
    {"weapons", "Inner Splash Range", "inner_splash", Kind::Number, 0, 1},
    {"weapons", "Weapon Behavior", "behavior", Kind::Number, 0, 1},
    {"weapons", "Remove After", "remove_after", Kind::Number, 0, 1},
    {"weapons", "Explosion Type", "explosion_type", Kind::Number, 0, 1},
    {"weapons", "Label", "label", Kind::Number, 0, 1},
    {"weapons", "Graphics", "flingy_id", Kind::Number, 0, 1},
    {"weapons", "Icon", "weapon_icon", Kind::Number, 0, 1},
    {"weapons", "Attack Angle", "attack_angle", Kind::Number, 0, 1},
    {"weapons", "Launch Spin", "launch_spin", Kind::Number, 0, 1},
    {"weapons", "Forward Offset", "forward_offset", Kind::Number, 0, 1},
    {"weapons", "Upward Offset", "vertical_offset", Kind::Number, 0, 1},
    {"flingy", "Sprite", "sprite_id", Kind::Number, 0, 1},
    {"flingy", "Speed", "top_speed", Kind::Number, 0, 1},
    {"flingy", "Acceleration", "acceleration", Kind::Number, 0, 1},
    {"flingy", "Halt Distance", "halt_distance", Kind::Number, 0, 1},
    {"flingy", "Turn Radius", "turn_speed", Kind::Number, 0, 1},
    {"flingy", "Movement Control", "movement_control", Kind::Number, 0, 1},
};
const Stat* statOf(const std::string& dat, const std::string& field) {
    for (const Stat& s : kStats)
        if (dat == s.dat && field == s.field) return &s;
    return nullptr;
}

// The names of a flag field's bits in the game's program, from bit 0.
const std::vector<const char*>& flagNames(const std::string& stat) {
    static const std::vector<const char*> unit = {
        "Building", "Addon", "Flyer", "Worker", "Subunit", "FlyingBuilding", "Hero", "RegeneratesHP", "AnimatedIdle", "Cloakable", "TwoUnitsIn1Egg",
        "NeutralAccessories", "ResourceDepot", "ResourceContainer", "RoboticUnit", "Detector", "Organic", "CreepBuilding", "Unused", "RequiredPsi", "Burrowable",
        "Spellcaster", "PermanentCloak", "NPCOrAccessories", "MorphFromOtherUnit", "MediumOverlay", "LargeOverlay", "AutoAttackAndMove", "Attack", "Invincible",
        "Mechanical", "ProducesUnits"};
    static const std::vector<const char*> group = {"Zerg", "Terran", "Protoss", "Men", "Building", "Factory", "Independent", "Neutral"};
    static const std::vector<const char*> movement = {
        "MovementFlags_OrderedAtLeastOnce", "MovementFlags_Accelerating", "MovementFlags_Braking", "MovementFlags_StartingAttack",
        "MovementFlags_Moving", "MovementFlags_Lifted", "MovementFlags_Unknown", "MovementFlags_AlwaysZero"};
    return stat == "base_property" ? unit : stat == "group_flags" ? group : movement;
}

const char* target(const std::string& dat) { return dat == "units" ? "unit" : dat == "weapons" ? "weapon" : "flingy"; }
const char* const kDats[] = {"units", "weapons", "flingy"};

// The .datex file's layout as a schema: the classic fields (their names, sections and choices) at the file's places, with
// the file's widths, for all its entries; only those that table_edit has. Kept for the run (a DatTable points at it).
const DatSchema* datexSchema(const std::string& dat, size_t fileSize) {
    static std::mutex lock;
    static std::map<std::pair<std::string, size_t>, std::unique_ptr<const DatSchema>> kept;
    std::lock_guard<std::mutex> hold(lock);
    const auto key = std::make_pair(dat, fileSize);
    if (const auto it = kept.find(key); it != kept.end()) return it->second.get();
    const DatSchema* classic = DatSchema::find(dat);
    const std::vector<int> widths = datexWidths(dat);
    size_t each = 0;
    for (int w : widths) each += size_t(w);
    if (!classic || !each || !fileSize || fileSize % each) return nullptr;
    auto s = std::make_unique<DatSchema>();
    s->name = dat, s->entries = int(fileSize / each), s->fileSize = uint32_t(fileSize), s->sections = classic->sections, s->cosmonarchy = true;
    int array = -1;
    uint32_t at = 0;
    for (const DatField& c : classic->fields) {
        if (c.groupIndex == 1) {
            if (array >= 0) at += uint32_t(widths[size_t(array)]) * uint32_t(s->entries);
            if (++array >= int(widths.size())) return nullptr;
        }
        if (!statOf(dat, c.name)) continue;
        DatField f = c;
        f.size = widths[size_t(array)] / c.group, f.first = 0, f.last = s->entries - 1, f.memory = 0, f.moreMemory.clear();
        f.fileOffset = at + uint32_t(f.size * (c.groupIndex - 1));
        s->fields.push_back(std::move(f));
    }
    if (dat == "units") {  // (a unit's Sprite: a column after the file's, which loadTableEdits adds)
        const auto graphics = std::find_if(classic->fields.begin(), classic->fields.end(), [](const DatField& f) { return f.name == "Graphics"; });
        if (graphics == classic->fields.end()) return nullptr;
        DatField f = *graphics;
        f.index = int(classic->fields.size()), f.name = "Sprite", f.ref = "sprites", f.size = 2, f.first = 0, f.last = s->entries - 1;
        f.memory = 0, f.moreMemory.clear(), f.fileOffset = uint32_t(fileSize);
        s->fields.push_back(std::move(f)), s->fileSize += uint32_t(2 * s->entries);
    }
    return (kept[key] = std::move(s)).get();
}

// A Comment's lines, without their ends.
std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> out;
    std::string line;
    for (char c : text) {
        if (c == '\n') out.push_back(std::move(line)), line.clear();
        else if (c != '\r') line += c;
    }
    if (!line.empty()) out.push_back(std::move(line));
    return out;
}
std::vector<std::string> split(const std::string& s, char at) {
    std::vector<std::string> out(1);
    for (char c : s) {
        if (c == at) out.emplace_back();
        else out.back() += c;
    }
    return out;
}
bool number(const std::string& s, uint32_t& v) {
    if (s.empty() || s.size() > 10 || !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
    const unsigned long long n = std::stoull(s);
    return n <= 0xFFFFFFFFull && (v = uint32_t(n), true);
}

// The lines that give the units on the map their share of a new maximum: a unit has its hit points and shields from before the
// trigger runs. The trigger runs for each player in the game; only the first run may do this (a factor), so a variable says
// that it is done.
const char* const kOnce[] = {"exit_if var stardraft_data = 1", "var stardraft_data = 1"};
const char* const kFill = "set_unit_vital_stat (0 0 8192 8192) * ";  // (all of the largest map: a location's name can change)
// (more than any unit has: the game stops at the maximum. Not "100%": a newer Cosmonarchy reads it as 1)
const std::string kFull = "65535";
std::string factorText(double f) {
    char b[48];
    std::snprintf(b, sizeof b, "%.6f", std::ceil(f * 1e6 - 1e-6) / 1e6);  // (up: a full unit is full again, as the game stops at the maximum)
    std::string s = b;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

// Text -> the ids that have it, in the order that the texts came.
struct Merged {
    std::vector<std::pair<std::string, std::string>> rows;  // (what is after the ids, the ids)
    void add(const std::string& text, int id) {
        for (auto& [t, ids] : rows)
            if (t == text) return void(ids += "|" + std::to_string(id));
        rows.push_back({text, std::to_string(id)});
    }
};

// The numbers of a line that is `before`, ids, `after` and one value ("table_edit flingy 5|7 sprite_id 40").
bool idsAndValue(const std::string& line, const std::string& before, const std::string& after, std::vector<int>& ids, uint32_t& value) {
    if (line.rfind(before, 0) != 0) return false;
    const size_t at = line.find(after, before.size());
    if (at == std::string::npos || !number(line.substr(at + after.size()), value)) return false;
    ids.clear();
    for (const std::string& i : split(line.substr(before.size(), at - before.size()), '|')) {
        uint32_t v = 0;
        if (!number(i, v) || v > 0xFFFF) return false;
        ids.push_back(int(v));
    }
    return true;
}
const char *const kUnitSprite = "unit_sprite * ", *const kSpriteId = " sprite_id ";
const char* const kUnitName = "set_player_unit_name * ";

// The unit and the name of a line that is `set_player_unit_name * 524 "Name"`.
bool nameLine(const std::string& line, int& unit, std::string& name) {
    const size_t from = std::string(kUnitName).size(), at = line.find(" \"", from);
    uint32_t u = 0;
    if (line.rfind(kUnitName, 0) != 0 || at == std::string::npos || !number(line.substr(from, at - from), u) || u > 0xFFFF) return false;
    if (line.back() != '"' || line.size() < at + 4 || line.find('"', at + 2) != line.size() - 1) return false;
    unit = int(u), name = line.substr(at + 2, line.size() - at - 3);
    return true;
}

// The line in `out` when it is one that tableEditsText writes.
bool readLine(const std::string& line, TableEdits& out) {
    int unit = 0;
    std::string name;
    if (nameLine(line, unit, name)) return unit < out.units.schema().entries && (out.names[unit] = name, true);
    std::vector<int> types;
    uint32_t sprite = 0;
    if (idsAndValue(line, kUnitSprite, kSpriteId, types, sprite)) {
        const DatField& f = *out.units.field("Sprite");
        if (sprite > f.maxValue() || std::any_of(types.begin(), types.end(), [&](int u) { return !f.covers(u); })) return false;
        for (int u : types) out.units.set(f, u, sprite);
        return true;
    }
    const std::vector<std::string> w = split(line, ' ');
    if (w.size() < 5 || w[0] != "table_edit") return false;
    DatTable* t = nullptr;
    std::string dat;
    for (const char* d : kDats)
        if (w[1] == target(d)) t = out.table(d), dat = d;
    if (!t) return false;
    std::vector<int> ids;
    for (const std::string& i : split(w[2], '|')) {
        uint32_t v = 0;
        if (!number(i, v) || v >= uint32_t(t->schema().entries)) return false;
        ids.push_back(int(v));
    }
    std::vector<const Stat*> stats;
    for (const Stat& s : kStats)
        if (dat == s.dat && w[3] == s.stat && s.kind != Kind::UnitSprite) stats.push_back(&s);
    if (stats.empty()) return false;
    const Stat& first = *stats[0];
    if (first.kind == Kind::Flags) {
        if (w.size() != 6 || (w[4] != "|=" && w[4] != "&=")) return false;
        const auto& names = flagNames(first.stat);
        uint32_t bits = 0;
        for (const std::string& n : split(w[5], '|')) {
            const auto it = std::find(names.begin(), names.end(), n);
            if (it == names.end()) return false;
            bits |= 1u << (it - names.begin());
        }
        const DatField& f = *t->field(first.field);
        for (int id : ids) t->set(f, id, w[4] == "|=" ? t->value(f, id) | bits : t->value(f, id) & ~bits);
        return true;
    }
    if (w.size() != 4 + stats.size()) return false;
    std::vector<uint32_t> values;
    for (size_t k = 0; k < stats.size(); ++k) {
        const DatField& f = *t->field(stats[k]->field);
        uint32_t v = 0;
        if (first.kind == Kind::Bool && (w[4] == "true" || w[4] == "false")) v = w[4] == "true";
        else if (first.kind == Kind::Bool || !number(w[4 + k], v) || v > f.maxValue()) return false;
        values.push_back(v);
    }
    for (size_t k = 0; k < stats.size(); ++k)
        for (int id : ids) t->set(*t->field(stats[k]->field), id, values[k]);
    return true;
}

bool isMarked(const std::string& text) { return text.rfind(kTableEditsMark, 0) == 0; }
struct Place {
    int trigger = -1, action = -1;
};
Place placeOf(const ClassicTriggers& t, const StringTable& strings) {
    for (size_t i = 0; i < t.triggers.size(); ++i)
        for (size_t a = 0; a < t.triggers[i].actions.size(); ++a)
            if (const ClassicAction& x = t.triggers[i].actions[a]; x.type == 47 && x.text && x.text <= strings.size() && isMarked(strings.get(x.text)))
                return {int(i), int(a)};
    return {};
}

}  // namespace

std::string tableEditStat(const std::string& dat, const std::string& field) {
    const Stat* s = statOf(dat, field);
    return s ? s->stat : "";
}

bool loadTableEdits(const GameData& data, const UnitSettings* map, TableEdits& out, std::string& error) {
    out = {};
    Bytes files[3];
    for (int k = 0; k < 3; ++k)
        if (!data.readFile(std::string("arr\\") + kDats[k] + ".datex", files[k], error)) return false;
    const DatSchema* schemas[3];
    for (int k = 0; k < 3; ++k)
        if (!(schemas[k] = datexSchema(kDats[k], files[k].size()))) return error = std::string("arr\\") + kDats[k] + ".datex has an unexpected size", false;
    for (int k = 0; k < 3; ++k) {
        if (!k) {  // (each unit's sprite: its flingy's)
            const std::vector<int> units = datexWidths("units");
            const size_t n = size_t(schemas[0]->entries), flingys = size_t(schemas[2]->entries), wide = size_t(units[0]);
            for (size_t u = 0; u < n; ++u) {
                const size_t f = wide == 1 ? files[0][u] : readU16(files[0], u * wide), s = f < flingys ? readU16(files[2], f * 2) : 0;
                files[0].push_back(uint8_t(s)), files[0].push_back(uint8_t(s >> 8));
            }
        }
        DatTable& t = *out.table(kDats[k]);
        t.setValues(*schemas[k], files[k], files[k]);
    }
    if (map) {  // (as the game reads UNIx: the units that do not use the defaults, and the weapons of those units)
        SettingDefaults defaults;
        std::string why;
        const bool weapons = defaults.load(data, why);
        const auto put = [](DatTable& t, const char* field, size_t e, uint32_t v) {
            if (const DatField* f = t.field(field); f && f->covers(int(e))) t.set(*f, int(e), v);
        };
        for (size_t u = 0; u < map->units.size(); ++u) {
            const UnitSettings::Unit& s = map->units[u];
            if (s.useDefault) continue;
            put(out.units, "Hit Points", u, s.hitPoints), put(out.units, "Shield Amount", u, s.shields), put(out.units, "Armor", u, s.armor);
            put(out.units, "Build Time", u, s.buildTime), put(out.units, "Mineral Cost", u, s.minerals), put(out.units, "Vespene Cost", u, s.gas);
            if (weapons)
                for (const uint8_t w : defaults.unitWeapons[u])
                    if (w < map->weapons.size())
                        put(out.weapons, "Damage Amount", w, map->weapons[w].damage), put(out.weapons, "Damage Bonus", w, map->weapons[w].bonus);
        }
        for (const char* d : kDats) {
            DatTable& t = *out.table(d);
            const Bytes now = t.bytes();
            t.setValues(t.schema(), now, now);
        }
    }
    std::map<std::string, int>& counts = out.counts;
    for (const char* d : kDats) counts[d] = out.table(d)->schema().entries;
    Bytes b;
    std::string none;
    if (data.readFile("arr\\sprites.datex", b, none)) counts["sprites"] = int(b.size() / 7);  // (7 bytes for each: cmbw.cpp's kSpriteFields)
    if (const size_t sounds = datexLabels(data, "sounds").size()) counts["sfxdata"] = int(sounds);
    counts["portdata"] = 1003;  // (the size of the game's table)
    for (const char* d : kDats) out.table(d)->setRefCounts(counts);
    return true;
}

std::string tableEditsText(const TableEdits& t) {
    std::vector<std::string> lines;
    for (const char* dat : kDats) {
        const DatTable& table = *t.table(dat);
        for (const Stat& s : kStats) {
            if (std::string(s.dat) != dat || s.part) continue;
            std::vector<const DatField*> fields;
            for (const Stat& p : kStats)
                if (std::string(p.dat) == dat && std::string(p.stat) == s.stat) fields.push_back(table.field(p.field));
            Merged rows;
            for (int e = 0; e < table.schema().entries; ++e) {
                if (std::none_of(fields.begin(), fields.end(), [&](const DatField* f) { return table.changed(*f, e); })) continue;
                if (s.kind == Kind::Flags) {
                    const uint32_t was = table.stock(*fields[0], e), now = table.value(*fields[0], e);
                    for (const bool on : {true, false}) {
                        const uint32_t bits = on ? now & ~was : was & ~now;
                        std::string names;
                        for (size_t b = 0; b < flagNames(s.stat).size(); ++b)
                            if (bits >> b & 1) names += (names.empty() ? "" : "|") + std::string(flagNames(s.stat)[b]);
                        if (!names.empty()) rows.add((on ? "|= " : "&= ") + names, e);
                    }
                    continue;
                }
                std::string values;
                for (const DatField* f : fields)
                    values += (values.empty() ? "" : " ") + (s.kind == Kind::Bool ? std::string(table.value(*f, e) ? "true" : "false") : std::to_string(table.value(*f, e)));
                rows.add(values, e);
            }
            for (const auto& [text, ids] : rows.rows)
                if (s.kind == Kind::UnitSprite) lines.push_back(kUnitSprite + ids + kSpriteId + text);
                else lines.push_back(std::string("table_edit ") + target(dat) + " " + ids + " " + s.stat + " " + text);
        }
    }
    for (const auto& [unit, name] : t.names) lines.push_back(kUnitName + std::to_string(unit) + " \"" + name + "\"");
    // The units on the map: their share of the new maximum.
    const DatField &hp = *t.units.field("Hit Points"), &on = *t.units.field("Shield Enable"), &sh = *t.units.field("Shield Amount");
    Merged fill;
    for (int e = 0; e < t.units.schema().entries; ++e) {
        if (const uint32_t was = t.units.stock(hp, e), now = t.units.value(hp, e); was != now && now)
            fill.add(was ? "65535 hitpoints *= " + factorText(double(now) / was) : "65535 hitpoints = " + kFull, e);
        const uint32_t was = t.units.stock(on, e) ? t.units.stock(sh, e) : 0, now = t.units.value(on, e) ? t.units.value(sh, e) : 0;
        if (was != now && now) fill.add(was ? "65535 shields *= " + factorText(double(now) / was) : "65535 shields = " + kFull, e);
    }
    std::vector<std::string> all{kTableEditsMark};
    all.insert(all.end(), lines.begin(), lines.end());
    all.insert(all.end(), t.other.begin(), t.other.end());
    if (!fill.rows.empty()) {
        for (const char* l : kOnce) all.push_back(l);
        for (const auto& [text, ids] : fill.rows) all.push_back(kFill + ids + " " + text);
    }
    if (all.size() == 1) return {};
    std::string out;
    for (const std::string& l : all) out += (out.empty() ? "" : "\r\n") + l;
    return out;
}

void readTableEditsText(const std::string& text, TableEdits& out) {
    out.other.clear(), out.names.clear();
    for (DatTable* t : {&out.units, &out.weapons, &out.flingy}) t->setBytes(t->stockBytes());
    for (const std::string& l : linesOf(text)) {
        if (l.empty() || l == kTableEditsMark || l == kOnce[0] || l == kOnce[1] || l.rfind(kFill, 0) == 0 || readLine(l, out)) continue;
        out.other.push_back(l);
    }
}

UnitSpriteEdits unitSpriteEdits(const std::string& text) {
    UnitSpriteEdits out;
    std::vector<int> ids;
    uint32_t v = 0;
    for (const std::string& l : linesOf(text)) {
        if (idsAndValue(l, kUnitSprite, kSpriteId, ids, v) && v <= 0xFFFF)
            for (int u : ids) out.units[uint16_t(u)] = uint16_t(v);
        else if (idsAndValue(l, "table_edit flingy ", kSpriteId, ids, v))
            out.flingy.insert(ids.begin(), ids.end());
    }
    return out;
}

std::map<int, std::string> unitNameEdits(const std::string& text) {
    std::map<int, std::string> out;
    int unit = 0;
    std::string name;
    for (const std::string& l : linesOf(text))
        if (nameLine(l, unit, name)) out[unit] = name;
    return out;
}
std::string unitNameText(const std::string& typed) {
    std::string out;
    bool letter = false;  // (a name of spaces and colors alone is none)
    for (const char c : typed) {
        if (c == '\r' || c == '\n' || c == '\t' || c == '\0') out += ' ';
        else out += c == '"' ? '\'' : c, letter |= static_cast<unsigned char>(c) > ' ';
    }
    return letter ? out : std::string();
}

std::string mapTableEdits(const Editor& ed) {
    bool any = false;  // (most maps have none: their triggers need not be read)
    for (uint32_t i = 1; i <= ed.strings().size() && !any; ++i) any = isMarked(ed.strings().get(i));
    if (!any) return {};
    const ClassicTriggers t = ed.classicTriggers();
    const Place p = placeOf(t, ed.strings());
    return p.trigger < 0 ? std::string() : ed.strings().get(t.triggers[size_t(p.trigger)].actions[size_t(p.action)].text);
}

bool setMapTableEdits(Editor& ed, const std::string& text) {
    ClassicTriggers t = ed.classicTriggers();
    StringTable strings = ed.strings();
    const Place p = placeOf(t, strings);
    if (p.trigger < 0 && text.empty()) return false;
    std::map<uint32_t, int> uses;
    for (const StringUse& u : ed.mapStringUses()) ++uses[u.id];
    const uint32_t old = p.trigger < 0 ? 0 : t.triggers[size_t(p.trigger)].actions[size_t(p.action)].text;
    const bool own = old && uses[old] <= 1;  // (another trigger's copy of the Comment keeps its text)
    if (text.empty()) {
        ClassicTrigger& tr = t.triggers[size_t(p.trigger)];
        tr.removeAction(p.action);
        if (!tr.actionCount()) t.triggers.erase(t.triggers.begin() + p.trigger);
        if (own) strings.set(old, "");
        return ed.setClassicTriggers(t, &strings);
    }
    uint32_t id = own ? old : 0;
    for (uint32_t i = 1; i <= strings.size() && !id; ++i)
        if (strings.get(i).empty() && !uses.count(i)) id = i;
    if (id) strings.set(id, text);
    else strings.set(id = uint32_t(strings.size() + 1), text);
    if (p.trigger >= 0) {
        t.triggers[size_t(p.trigger)].actions[size_t(p.action)].text = id;
    } else {
        ClassicTrigger tr = ClassicTrigger::make();
        tr.players[17] = 1;  // (all players: it runs in any game, whoever plays)
        ClassicAction a;
        a.type = 47, a.text = id;
        tr.addAction(a);
        t.triggers.insert(t.triggers.begin(), tr);  // (first: before a trigger that makes units)
    }
    return ed.setClassicTriggers(t, &strings);
}

std::vector<std::string> tableEntryNames(const GameData& data, const std::string& dat) {
    if (dat == "units") {
        Bytes b;
        std::string err;
        return data.readFile("rez\\unitnames.tbl", b, err) ? parseTbl(b).strings : std::vector<std::string>();
    }
    std::vector<std::string> out = datexLabels(data, dat == "sfxdata" ? "sounds" : dat);
    if (out.empty()) out = DatSchema::entryNames(dat);
    return out;
}

}  // namespace stardraft::cmbw
