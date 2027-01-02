#include "stardraft/mods/cmbw.h"
#include "stardraft/media.h"

#include <StormLib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <map>
#include <atomic>
#include <mutex>
#include <optional>
#include <set>
#include <tuple>
#include <type_traits>

#include "byteio.h"
#include "mpq_files.h"
#include "sqlite_table.h"
#include "stardraft/classic_settings.h"
#include "stardraft/game_data.h"
#include "stardraft/isom.h"
#include "stardraft/isom_core.h"
#include "stardraft/map_file.h"
#include "stardraft/mods/terrain_rules.h"
#include "stardraft/sprites.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"
#include "stardraft/units.h"
#include "tbl.h"

namespace stardraft::cmbw {

namespace fs = std::filesystem;

namespace {

// --- Files: the loose mpq folder over the 1.16.1 MPQs ---------------------------------------------------------------

using mpq::childAnyCase;
using mpq::looseFile;
using mpq::nativePath;

// --- .datex tables --------------------------------------------------------------------------------------------------

// A .datex file: its fields in order, each `size` bytes for each of `count` entries.
class Datex {
public:
    Datex() = default;
    Datex(Bytes bytes, std::initializer_list<int> fieldSizes) : bytes_(std::move(bytes)) {
        int entry = 0;
        for (int s : fieldSizes) entry += s;
        count_ = entry ? bytes_.size() / size_t(entry) : 0;
        if (count_ * size_t(entry) != bytes_.size()) count_ = 0;  // not this layout
        size_t at = 0;
        for (int s : fieldSizes) fields_.push_back({at, s}), at += size_t(s) * count_;
    }
    size_t count() const { return count_; }
    // Field `field` (its place in the list) of entry `i`; `part` for a field of more values (a box: 2 or 4 u16).
    uint32_t get(size_t field, size_t i, int part = 0, int partSize = 0) const {
        const auto [at, size] = fields_[field];
        const int s = partSize ? partSize : size;
        const size_t o = at + i * size_t(size) + size_t(part * s);
        return s == 1 ? bytes_[o] : s == 2 ? readU16(bytes_, o) : readU32(bytes_, o);
    }
    template <class T>
    std::vector<T> column(size_t field) const {
        std::vector<T> out(count_);
        for (size_t i = 0; i < count_; ++i) out[i] = T(get(field, i));
        return out;
    }

private:
    Bytes bytes_;
    size_t count_ = 0;
    std::vector<std::pair<size_t, int>> fields_;
};

bool readDatex(const GameData& data, const std::string& name, std::initializer_list<int> fields, Datex& out, std::string& error) {
    Bytes b;
    if (!data.readFile("arr\\" + name + ".datex", b, error)) return false;
    out = Datex(std::move(b), fields);
    if (!out.count()) return error = "arr\\" + name + ".datex has an unexpected size", false;
    return true;
}

// units.datex: the fields of units.dat, with graphics and the two weapons 2 bytes wide.
enum UnitField : size_t {
    UGraphics, USubunit1, USubunit2, UInfestation, UConstruction, UDirection, UShieldEnable, UShields, UHitPoints,
    UElevation, UUnknown, URank, UCompIdle, UHumanIdle, UReturnIdle, UAttackUnit, UAttackMove, UGroundWeapon,
    UMaxGroundHits, UAirWeapon, UMaxAirHits, UAiInternal, UFlags, UTargetRange, USight, UArmorUpgrade, USize, UArmor,
    URightClick, UReady, UWhatStart, UWhatEnd, UPissStart, UPissEnd, UYesStart, UYesEnd, UPlacement, UAddonPos,
    UDimensions, UPortrait, UMinerals, UGas, UTime, URequirements, UGroupFlags, USupplyGiven, USupplyUsed,
    USpaceNeeded, USpaceGiven, UBuildScore, UDestroyScore, UMapString, UBroodWar, UAvailability,
};
const std::initializer_list<int> kUnitFields = {2, 2, 2, 2, 4, 1, 1, 2, 4, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 2, 1, 1, 4, 1, 1, 1, 1,
                                                1, 1, 2, 2, 2, 2, 2, 2, 2, 4, 4, 8, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 2, 2, 2, 1, 2};
// images.datex: as images.dat.
enum ImageField : size_t { IGrp, ITurns, IClickable, IFullIscript, IDrawIfCloaked, IDrawFunction, IRemap, IIscript,
                           IShield, IAttack, IDamage, ISpecial, ILanding, ILiftoff };
const std::initializer_list<int> kImageFields = {4, 1, 1, 1, 1, 1, 1, 4, 4, 4, 4, 4, 4, 4};
// sprites.datex: image, health bar, unknown, visible, selection circle, its vertical offset (all sprites).
const std::initializer_list<int> kSpriteFields = {2, 1, 1, 1, 1, 1};
// flingy.datex: as flingy.dat (sprite, top speed, acceleration, halt distance, turn radius, unused, move control).
const std::initializer_list<int> kFlingyFields = {2, 4, 2, 4, 1, 1, 1};

// A .tbl string's two parts after the first ("Terran Phalanx\0Tank Mode\0Ground Units\0"), "*" as empty.
std::pair<std::string, std::string> tblParts(const Bytes& tbl, size_t index, const std::string& first) {
    if (2 + 2 * index + 1 >= tbl.size()) return {};
    size_t o = std::min<size_t>(readU16(tbl, 2 + 2 * index) + first.size() + 1, tbl.size());
    auto next = [&]() {
        size_t e = o;
        while (e < tbl.size() && tbl[e]) ++e;
        std::string part(tbl.begin() + long(o), tbl.begin() + long(e));
        o = std::min(e + 1, tbl.size());
        return part == "*" ? std::string() : part;
    };
    std::string a = next();
    return {a, next()};
}

// The units' tech tiers by id (tools/plugins/cmbw/cmbw_units.py, from the website's export: the install has no tiers).
struct UnitTier {
    uint16_t id;
    uint8_t tier;
};
const UnitTier kUnitTiers[] = {
#include "cmbw_unit_tiers.inc"
};

std::string lowerText(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The parts of a unit's subtitle, trimmed ("Adrenaline, Upstart": Adrenaline and Upstart).
std::vector<std::string> subtitleParts(const std::string& subtitle) {
    std::vector<std::string> out;
    for (size_t at = 0; at <= subtitle.size();) {
        const size_t end = std::min(subtitle.find(',', at), subtitle.size());
        std::string part = subtitle.substr(at, end - at);
        while (!part.empty() && part.front() == ' ') part.erase(part.begin());
        while (!part.empty() && part.back() == ' ') part.pop_back();
        if (!part.empty()) out.push_back(part);
        at = end + 1;
    }
    return out;
}

// Each named unit's palette section and order, from the install's files only (unitnames.tbl: the name, part 2 the
// faction or a mode ("*": the default faction), part 3 the group; units.datex: the flags and the subunits):
// - The race: the name's first word when 3 or more units of the main groups have it (Terran, Askosi), else by units.dat's
//   group flags, else Neutral. Terran, Zerg and Protoss first, then the others in the order of their first units.
// - "Terran · Ground units" (with a middle dot; Ground units, Air units, Buildings by units.dat's flags) for the main
//   groups (Ground Units, Air Units, Buildings, Structures, Addons, Factional Units).
// - "Terran - Golden Republic · Ground units" for a Factional Units unit with a faction in part 2: a value that 2 or more
//   Factional Units units of the race have (subunits not counted). A value of one unit is a mode (Tank Mode): that unit
//   is in its race's sections. The factions in the order of their first units.
// - The race's "Special units" for the other groups (Special, Heroes, Powerups); Neutral units by their flags only.
// - "Subunits": the units that units.dat gives other units as subunits (turrets), after the races.
// - "Unused slots" ("Reserved", "unused", the Unused group) last.
// In each section the units by tier (kUnitTiers; the ones with no tier after), then by id.
// Each race's units of the main groups (its factions' too) are also in its main category ("Terran units"), by kind
// (Ground units, Air units, Buildings), then tier.
void placeUnits(std::vector<UnitType>& types, const std::set<uint16_t>& subunits) {
    static const std::set<std::string> kMain = {"ground units", "air units", "buildings", "structures", "addons", "factional units", "faction units"};
    auto factional = [](const UnitType& t) {
        const std::string g = lowerText(t.editorGroup);
        return g == "factional units" || g == "faction units";
    };
    auto firstWord = [](const std::string& name) { return name.substr(0, name.find(' ')); };
    std::map<std::string, std::pair<int, uint16_t>> words;  // (a first word: its units, its first unit)
    for (const UnitType& t : types) {
        if (t.name.empty() || !kMain.count(lowerText(t.editorGroup))) continue;
        ++words.emplace(firstWord(t.name), std::pair<int, uint16_t>{0, t.id}).first->second.first;
    }
    std::vector<std::string> races = {"Terran", "Zerg", "Protoss"};
    std::vector<std::pair<uint16_t, std::string>> more;
    for (const auto& [w, n] : words)
        if (n.first >= 3 && std::find(races.begin(), races.end(), w) == races.end()) more.push_back({n.second, w});
    std::sort(more.begin(), more.end());
    for (const auto& m : more) races.push_back(m.second);
    auto raceOf = [&](const UnitType& t) {
        const std::string w = firstWord(t.name);
        if (std::find(races.begin(), races.end(), w) != races.end()) return w;
        return std::string((t.groupFlags & UnitGroup::Zerg) ? "Zerg" : (t.groupFlags & UnitGroup::Terran) ? "Terran"
                         : (t.groupFlags & UnitGroup::Protoss) ? "Protoss" : "Neutral");
    };
    std::map<std::pair<std::string, std::string>, std::pair<int, uint16_t>> values;  // (race, part 2 value: its units, its first unit)
    for (const UnitType& t : types)
        if (!t.name.empty() && factional(t) && !subunits.count(t.id))
            for (const std::string& v : subtitleParts(t.subtitle))
                ++values.emplace(std::pair{raceOf(t), v}, std::pair<int, uint16_t>{0, t.id}).first->second.first;
    std::map<std::string, std::vector<std::pair<uint16_t, std::string>>> factions;
    for (const auto& [key, n] : values)
        if (n.first >= 2) factions[key.first].push_back({n.second, key.second});
    for (auto& [race, list] : factions) std::sort(list.begin(), list.end());
    std::map<uint16_t, int> tiers;
    for (const UnitTier& u : kUnitTiers) tiers.emplace(u.id, u.tier);

    const std::string dot = "\xC2\xB7";  // (UTF-8 middle dot)
    auto kind = [](const UnitType& t) { return (t.flags & 0x1) ? 2 : (t.flags & 0x4) ? 1 : 0; };  // (building, flyer, ground)
    static const char* kKinds[] = {"Ground units", "Air units", "Buildings"};
    for (UnitType& t : types) {
        if (t.name.empty()) continue;
        const std::string n = lowerText(t.name), group = lowerText(t.editorGroup);
        if (n == "reserved" || n == "unused" || group == "unused") {  // (the mod's free slots: last, in one section)
            t.paletteSection = "Unused slots";
            t.paletteOrder = 900000000 + t.id;
            continue;
        }
        if (subunits.count(t.id)) {
            t.paletteSection = "Subunits";
            t.paletteOrder = 800000000 + t.id;
            continue;
        }
        if (auto it = tiers.find(t.id); it != tiers.end()) t.paletteTier = it->second;
        const int place = (t.paletteTier > 0 ? std::min(t.paletteTier, 98) : 99) * 10000 + t.id;  // (below 1000000)
        const std::string race = raceOf(t);
        const int r = std::min(int(std::find(races.begin(), races.end(), race) - races.begin()), 7);  // (Neutral: after the races)
        const int k = kind(t);
        if (race != "Neutral" && !kMain.count(group)) {
            t.paletteSection = race + " " + dot + " Special units";
            t.paletteOrder = r * 100000000 + (96 + k) * 1000000 + place;
            continue;
        }
        int f = 0;  // (the faction: its place in the race's list, from 1; 0 none)
        std::string faction;
        if (auto it = factions.find(race); it != factions.end() && factional(t))
            for (const std::string& v : subtitleParts(t.subtitle))
                for (size_t i = 0; i < it->second.size() && !f; ++i)
                    if (it->second[i].second == v) f = int(i) + 1, faction = v;
        f = std::min(f, 30);
        t.paletteSection = race + (f ? " - " + faction : std::string()) + " " + dot + " " + kKinds[k];
        t.paletteOrder = r * 100000000 + (f ? 3 * f + k : k) * 1000000 + place;
        if (race != "Neutral")  // (the race's main category: its units and its factions' by kind, then tier)
            t.paletteGroup = race + " units", t.paletteGroupSection = kKinds[k], t.paletteGroupOrder = k * 1000000 + place;
    }
}

constexpr size_t kTownCenterMarker = 192;  // units.datex: Town Center Marker

bool loadTypes(const GameData& data, UnitTypes& out, std::string& error) {
    Datex d;
    if (!readDatex(data, "units", kUnitFields, d, error)) return false;
    Bytes names, stat;
    if (!data.readFile("rez\\unitnames.tbl", names, error) || !data.readFile("rez\\stat_txt.tbl", stat, error)) return false;
    const TblStrings n = parseTbl(names), s = parseTbl(stat);
    // arr\units.txt: a line for each id; "Extended Unit #N" is a free slot (no unit), whatever unitnames.tbl has there
    Bytes list;
    std::string listError;
    std::vector<bool> free(d.count());
    if (data.readFile("arr\\units.txt", list, listError))
        for (size_t at = 0, i = 0; at < list.size() && i < free.size(); ++i) {
            size_t e = at;
            while (e < list.size() && list[e] != '\n') ++e;
            free[i] = lowerText(std::string(list.begin() + long(at), list.begin() + long(e))).rfind("extended unit", 0) == 0;
            at = e + 1;
        }
    std::vector<UnitType> types(d.count());
    for (size_t i = 0; i < d.count(); ++i) {
        UnitType& t = types[i];
        t.id = uint16_t(i);
        if (i < n.strings.size() && !free[i]) {
            t.name = n.strings[i];
            std::tie(t.subtitle, t.editorGroup) = tblParts(names, i, t.name);
        }
        // (the mod's markers, as its Town Center Marker: they go on top of buildings; the data marks them no other way)
        t.blocksNothing = t.name.find("Marker") != std::string::npos;
        // (it stands for a town hall; the resource depot flag in the mod's data would change the game)
        t.townHallMarker = i == kTownCenterMarker;
        t.hasShields = d.get(UShieldEnable, i) != 0;
        t.shields = uint16_t(d.get(UShields, i));
        t.hitPoints = d.get(UHitPoints, i);
        t.elevation = uint8_t(d.get(UElevation, i));
        t.flags = d.get(UFlags, i);
        t.placementWidth = uint16_t(d.get(UPlacement, i, 0, 2)), t.placementHeight = uint16_t(d.get(UPlacement, i, 1, 2));
        t.sizeLeft = uint16_t(d.get(UDimensions, i, 0, 2)), t.sizeUp = uint16_t(d.get(UDimensions, i, 1, 2));
        t.sizeRight = uint16_t(d.get(UDimensions, i, 2, 2)), t.sizeDown = uint16_t(d.get(UDimensions, i, 3, 2));
        t.groupFlags = uint8_t(d.get(UGroupFlags, i));
        t.availability = uint16_t(d.get(UAvailability, i));
        t.attackUnitOrder = uint8_t(d.get(UAttackUnit, i));
        t.portrait = uint16_t(d.get(UPortrait, i));
        t.addonX = int16_t(d.get(UAddonPos, i, 0, 2)), t.addonY = int16_t(d.get(UAddonPos, i, 1, 2));
    }
    std::set<uint16_t> subunits;  // (the units that named units have as subunits; 228: none)
    for (size_t i = 0; i < d.count(); ++i)
        for (const size_t field : {USubunit1, USubunit2})
            if (const uint32_t v = d.get(field, i); !types[i].name.empty() && v != 228 && v < d.count()) subunits.insert(uint16_t(v));
    placeUnits(types, subunits);
    out.assign(std::move(types), s.strings);
    return true;
}

// The loose folder of the files that `open` gave `data` (empty: none).
fs::path gLoose;

// The mod's iscript files: scripts\iscript_*.bin in the loose folder, in the order whose index an images.datex iscript
// ID has in its high 16 bits (general 0, terran 1, protoss 2, zerg 3, askosi 4, bloodsummon 5: each image's ID against
// the scripts that iscript_<name>.txt says it uses); others after them, by name.
std::vector<std::string> iscriptFiles() {
    static const char* const kOrder[] = {"general", "terran", "protoss", "zerg", "askosi", "bloodsummon"};
    std::vector<std::string> out;
    std::error_code ec;
    for (auto it = fs::directory_iterator(childAnyCase(gLoose, "scripts"), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::u8string n = it->path().filename().u8string();
        std::string s(n.begin(), n.end());
        std::string l = s;
        std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (l.rfind("iscript_", 0) == 0 && l.size() > 4 && l.compare(l.size() - 4, 4, ".bin") == 0) out.push_back("scripts\\" + s);
    }
    auto rank = [](const std::string& path) {
        std::string l = path;
        std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        for (size_t i = 0; i < std::size(kOrder); ++i)
            if (l == std::string("scripts\\iscript_") + kOrder[i] + ".bin") return int(i);
        return int(std::size(kOrder));
    };
    std::sort(out.begin(), out.end(), [&](const std::string& a, const std::string& b) {
        const int ra = rank(a), rb = rank(b);
        return ra != rb ? ra < rb : a < b;
    });
    // (a file of the order that is not there keeps its place: the IDs after it point at the right files)
    std::vector<std::string> placed;
    for (size_t i = 0; i < std::size(kOrder); ++i) {
        const std::string want = std::string("scripts\\iscript_") + kOrder[i] + ".bin";
        auto it = std::find_if(out.begin(), out.end(), [&](const std::string& p) { return rank(p) == int(i); });
        placed.push_back(it != out.end() ? *it : want);
    }
    for (const std::string& p : out)
        if (rank(p) == int(std::size(kOrder))) placed.push_back(p);
    return placed;
}

// arr\game.db (since December 2026): the mod's program reads its images and sounds from this database, and the older files
// (images.datex, images.tbl, sounds.txt) are not kept up to date. A mod without it, or with one that cannot be read, has
// the older files.
bool readGameDb(const GameData& data, const std::string& table, const std::vector<std::string>& columns, std::vector<SqliteFile::Row>& out) {
    Bytes b;
    std::string err;
    SqliteFile db;
    return data.hasFile("arr\\game.db") && data.readFile("arr\\game.db", b, err) && db.open(b, err) && db.read(table, columns, out, err) && !out.empty();
}

// The images of game.db: an ID that it does not have is an image with no picture, as in the mod's program.
bool gameDbImages(const GameData& data, UnitSprites::Tables& t) {
    constexpr int64_t kMaxImages = 5000;
    std::vector<SqliteFile::Row> files, rows;
    if (!readGameDb(data, "iscript_files", {"id", "path"}, files) ||
        !readGameDb(data, "images", {"id", "rotation", "draw_function", "remapping", "iscript_file", "iscript_id", "grp", "attack_overlay",
                                     "damage_overlay", "special_overlay", "landing_dust_overlay", "liftoff_dust_overlay", "shield_overlay"}, rows))
        return false;
    // (a number in its range, else -1)
    auto number = [](const SqliteFile::Value& v, int64_t max) {
        const int64_t* n = std::get_if<int64_t>(&v);
        return n && *n >= 0 && *n <= max ? *n : int64_t(-1);
    };
    std::vector<std::string> scripts;
    for (const auto& r : files) {
        const std::string* path = std::get_if<std::string>(&r[1]);
        if (!path || number(r[0], 255) != int64_t(scripts.size())) return false;  // (the IDs are the places: 0, 1, 2, ...)
        scripts.push_back(*path);
    }
    const int64_t last = number(rows.back()[0], kMaxImages - 1);  // (the rows are in the order of their IDs)
    if (last < 0) return false;
    const size_t count = size_t(last) + 1;
    UnitSprites::Tables n;
    n.imageGrp.resize(count), n.imageTurns.resize(count), n.imageDrawFn.resize(count), n.imageRemap.resize(count), n.imageScriptId.resize(count);
    for (auto& o : n.imageOverlays) o.resize(count);
    std::map<std::string, uint32_t> places;
    for (const auto& r : rows) {
        const int64_t id = number(r[0], last), turns = number(r[1], 255), draw = number(r[2], 255), remap = number(r[3], 255),
                      file = number(r[4], int64_t(scripts.size()) - 1), script = number(r[5], 0xFFFF);
        if (id < 0 || turns < 0 || draw < 0 || remap < 0 || file < 0 || script < 0) return false;
        const size_t i = size_t(id);
        n.imageTurns[i] = uint8_t(turns), n.imageDrawFn[i] = uint8_t(draw), n.imageRemap[i] = uint8_t(remap);
        n.imageScriptId[i] = int(file << 16 | script);
        for (size_t k = 0; k < 7; ++k) {  // (the GRP, then the overlays in imageOverlays' order; NULL: none)
            const std::string* path = std::get_if<std::string>(&r[6 + k]);
            if (!path || path->empty()) continue;
            const uint32_t place = places.emplace(*path, uint32_t(places.size() + 1)).first->second;
            if (place > n.imagePaths.size()) n.imagePaths.push_back(*path);
            (k ? n.imageOverlays[k - 1] : n.imageGrp)[i] = place;
        }
    }
    if (n.imagePaths.empty()) return false;
    t.imageGrp = std::move(n.imageGrp), t.imageTurns = std::move(n.imageTurns), t.imageDrawFn = std::move(n.imageDrawFn);
    t.imageRemap = std::move(n.imageRemap), t.imageScriptId = std::move(n.imageScriptId), t.imagePaths = std::move(n.imagePaths);
    for (int k = 0; k < 6; ++k) t.imageOverlays[k] = std::move(n.imageOverlays[k]);
    t.iscriptFiles = std::move(scripts);
    return true;
}

bool loadSprites(const GameData& data, UnitSprites& out, std::string& error) {
    Datex units, flingy, sprites, images;
    if (!readDatex(data, "units", kUnitFields, units, error) || !readDatex(data, "flingy", kFlingyFields, flingy, error) ||
        !readDatex(data, "sprites", kSpriteFields, sprites, error))
        return false;
    UnitSprites::Tables t;
    t.unitFlingy = units.column<uint16_t>(UGraphics);
    t.unitSubunit = units.column<uint16_t>(USubunit1);
    t.unitDirection = units.column<uint8_t>(UDirection);
    t.flingySprite = flingy.column<uint16_t>(0);
    t.spriteImage = sprites.column<uint16_t>(0);
    t.spriteSelCircle = sprites.column<uint8_t>(4);
    t.spriteSelOffset = sprites.column<uint8_t>(5);
    // The mod's iscript files (scripts\iscript_<race>.bin, loose), then the game's for the scripts they do not have.
    if (!gameDbImages(data, t)) {
        if (!readDatex(data, "images", kImageFields, images, error)) return false;
        t.imageGrp = images.column<uint32_t>(IGrp);
        t.imageTurns = images.column<uint8_t>(ITurns);
        t.imageDrawFn = images.column<uint8_t>(IDrawFunction);
        t.imageRemap = images.column<uint8_t>(IRemap);
        t.imageScriptId = images.column<int>(IIscript);
        const ImageField lo[6] = {IAttack, IDamage, ISpecial, ILanding, ILiftoff, IShield};
        for (int k = 0; k < 6; ++k) t.imageOverlays[k] = images.column<uint32_t>(lo[k]);
        t.iscriptFiles = iscriptFiles();
    }
    t.iscriptFiles.push_back("scripts\\iscript.bin");
    t.scriptIdFile = true;
    return out.loadTables(data, std::move(t), error);
}

// weapons.datex, upgrades.datex, techdata.datex: as the .dat files.
enum WeaponField : size_t { WLabel, WGraphics, WUnused, WTargets, WMinRange, WMaxRange, WUpgrade, WDamageType, WBehavior,
                            WRemoveAfter, WExplosion, WInner, WMedium, WOuter, WDamage, WBonus, WCooldown, WFactor, WAngle,
                            WSpin, WOffsetX, WOffsetY, WError, WIcon };
const std::initializer_list<int> kWeaponFields = {2, 4, 1, 2, 4, 4, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 2, 2};
enum UpgradeField : size_t { GMinerals, GMineralsFactor, GGas, GGasFactor, GTime, GTimeFactor, GUnknown, GIcon, GLabel, GRace,
                             GMaxRepeats, GBroodWar };
const std::initializer_list<int> kUpgradeFields = {2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1};
enum TechField : size_t { TMinerals, TGas, TTime, TEnergy, TUnknown, TIcon, TLabel, TRace, TUnused, TBroodWar };
const std::initializer_list<int> kTechFields = {2, 2, 2, 2, 4, 2, 2, 1, 1, 1};

// The mod's names of a .datex file's entries: arr\<name>.txt, one line each (the labels that the mod's tools show).
std::vector<std::string> labelLines(const GameData& data, const std::string& name) {
    Bytes b;
    std::string err;
    std::vector<std::string> out;
    if (!data.readFile("arr\\" + name + ".txt", b, err)) return out;
    std::string line;
    for (uint8_t c : b) {
        if (c == '\n') out.push_back(std::move(line)), line.clear();
        else if (c != '\r') line += char(c);
    }
    if (!line.empty()) out.push_back(std::move(line));
    return out;
}

// The map's settings sections (UNIx, UPGx, TECx) hold the first 228 units, 130 weapons, 61 upgrades and 44 technologies:
// the game reads those entries of the mod's tables.
bool loadSettings(const GameData& data, SettingDefaults& out, std::string& error) {
    Datex u, w, g, t;
    if (!readDatex(data, "units", kUnitFields, u, error) || !readDatex(data, "weapons", kWeaponFields, w, error) ||
        !readDatex(data, "upgrades", kUpgradeFields, g, error) || !readDatex(data, "techdata", kTechFields, t, error))
        return false;
    if (u.count() < size_t(kSettingUnits) || w.count() < size_t(kSettingWeapons) || g.count() < size_t(kSettingUpgrades) ||
        t.count() < size_t(kSettingTechs))
        return error = "the .datex files have fewer entries than a map's settings", false;
    auto weapon = [](uint32_t id) { return uint8_t(id < uint32_t(kSettingWeapons) ? id : kSettingWeapons); };
    for (size_t i = 0; i < size_t(kSettingUnits); ++i) {
        UnitSettings::Unit& s = out.units.units[i];
        s = {true, u.get(UHitPoints, i), uint16_t(u.get(UShields, i)), uint8_t(u.get(UArmor, i)), uint16_t(u.get(UTime, i)),
             uint16_t(u.get(UMinerals, i)), uint16_t(u.get(UGas, i)), 0};
        UnitSettings::Availability& a = out.units.availability[i];
        a.global = true, a.player.fill(true), a.usesDefault.fill(true);
        const uint32_t sub = u.get(USubunit1, i);
        auto& ws = out.unitWeapons[i];
        ws = {weapon(u.get(UGroundWeapon, i)), weapon(u.get(UAirWeapon, i)), uint8_t(kSettingWeapons), uint8_t(kSettingWeapons)};
        if (sub < u.count()) ws[2] = weapon(u.get(UGroundWeapon, sub)), ws[3] = weapon(u.get(UAirWeapon, sub));
    }
    for (size_t i = 0; i < size_t(kSettingWeapons); ++i) {
        out.units.weapons[i] = {uint16_t(w.get(WDamage, i)), uint16_t(w.get(WBonus, i))};
        out.weaponIcon[i] = uint16_t(w.get(WIcon, i));
    }
    for (size_t i = 0; i < size_t(kSettingUpgrades); ++i) {
        out.upgrades.upgrades[i] = {true, uint16_t(g.get(GMinerals, i)), uint16_t(g.get(GMineralsFactor, i)), uint16_t(g.get(GGas, i)),
                                    uint16_t(g.get(GGasFactor, i)), uint16_t(g.get(GTime, i)), uint16_t(g.get(GTimeFactor, i))};
        UpgradeSettings::Levels& l = out.upgrades.levels[i];
        l.defaultMax = uint8_t(g.get(GMaxRepeats, i)), l.defaultStart = 0;
        l.max.fill(l.defaultMax), l.start.fill(0), l.usesDefault.fill(true);
        out.upgradeIcon[i] = uint16_t(g.get(GIcon, i));
    }
    for (size_t i = 0; i < size_t(kSettingTechs); ++i) {
        TechSettings::Tech& s = out.techs.techs[i];
        s = {true, uint16_t(t.get(TMinerals, i)), uint16_t(t.get(TGas, i)), uint16_t(t.get(TTime, i)), uint16_t(t.get(TEnergy, i))};
        TechSettings::Players& p = out.techs.players[i];
        p.defaultAvailable = true, p.defaultResearched = s.minerals == 0 && s.gas == 0;
        p.available.fill(true), p.researched.fill(p.defaultResearched), p.usesDefault.fill(true);
        out.techIcon[i] = uint16_t(t.get(TIcon, i));
    }
    out.weaponNames = labelLines(data, "weapons");
    out.upgradeNames = labelLines(data, "upgrades");
    out.techNames = labelLines(data, "techdata");
    return true;
}

// The terrains of the tile groups the mod's tilesets add (no isometric data in their .cv5), learned from the mod's maps
// (tools/plugins/cmbw/probes/cmbw_isom_learn.cpp): the Tiles list's terrain filter and the terrain checks then know
// them.
struct GroupTerrain {
    uint8_t era;
    uint16_t group, terrain, other;
};
const GroupTerrain kGroupTerrains[] = {
#include "cmbw_isom.inc"
};

// The mod's own pieces (a left and a right tile the maps use for one of the game's rects), from the same maps. The mod
// packs them as subtiles: a group's subtiles 0 and 1 are a piece, 2 and 3 another (some use the next group's subtile).
struct GroupPiece {
    uint8_t era;
    uint16_t left, right, game;
};
const GroupPiece kGroupPieces[] = {
#include "cmbw_isom_pieces.inc"
};

// Which of the mod terrains' pieces stand beside each other on the mod's maps
// (tools/plugins/cmbw/probes/cmbw_neighbors.cpp --inc), packed: base-64 numbers of 5 bits a character (the probe's
// writeInc tells the form).
const char* const kPieceNeighbors[] = {
#include "cmbw_neighbors.inc"
};

// Each pair of pieces of tileset `era` in kPieceNeighbors: a piece's left tile, its neighbor's left tile and the place
// (Tileset::pieceNeighbors: 0 under it, 1 a rect to the right and a row down, 2 to the right and a row up).
template <class F>
void forEachPieceNeighbor(int era, F&& f) {
    size_t line = 0;
    const char* at = kPieceNeighbors[0];
    auto digit = [&]() -> int {
        while (!*at)
            if (++line < std::size(kPieceNeighbors)) at = kPieceNeighbors[line];
            else return -1;
        const char c = *at++;
        return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : 63;
    };
    bool end = false;
    auto number = [&]() -> unsigned {
        unsigned v = 0;
        for (int shift = 0;; shift += 5) {
            const int d = digit();
            if (d < 0) return end = true, v;
            v |= unsigned(d & 31) << shift;
            if (!(d & 32)) return v;
        }
    };
    while (true) {
        const unsigned tileset = number(), pieces = number();
        if (end) return;
        unsigned a = 0;
        for (unsigned p = 0; p < pieces && !end; ++p) {
            a += number();
            unsigned count[3];
            for (unsigned& n : count) n = number();
            for (int place = 0; place < 3; ++place) {
                int b = int(a);
                for (unsigned k = 0; k < count[place] && !end; ++k) {
                    const unsigned z = number();
                    b += z & 1 ? -int((z + 1) / 2) : int(z / 2);
                    if (int(tileset) == era) f(uint16_t(a), uint16_t(b), place);
                }
            }
        }
    }
}

// The terrain rules override (useTerrainOverride): a rules file in place of the mod author's rules.
std::filesystem::path gTerrainOverride;
std::mutex gTerrainOverrideLock;  // (a tileset can load on a worker thread)
thread_local bool tSkipOverride = false;  // (skipTerrainOverride)

// The ISOM terrains of Cosmonarchy BW maps: the mod author's terrain rules (mapper_cm.isom, the Mod terrain mapper's;
// cmbw_mapper_rules.inc, which tools/plugins/cmbw/fetch_mapper_rules.py makes again from the newest file at each
// release), or only the terrain rules override's when one is set (useTerrainOverride). False: no rules could be read.
bool applyMapperRules(Tileset& t) {
    std::filesystem::path override;
    if (!tSkipOverride) {
        std::lock_guard<std::mutex> lock(gTerrainOverrideLock);
        override = gTerrainOverride;
    }
    terrainrules::Rules r;
    std::string err;
    std::error_code ec;
    if (!override.empty() && std::filesystem::exists(override, ec) && terrainrules::load(override, r, err) && terrainrules::apply(t, r)) return true;
    static const uint8_t kMapper[] = {
#include "cmbw_mapper_rules.inc"
    };
    r = {};
    return terrainrules::read(std::vector<uint8_t>(kMapper, kMapper + sizeof kMapper), r, err) && terrainrules::apply(t, r);
}

void loadTileset(Tileset& t) {
    for (const GroupTerrain& g : kGroupTerrains)
        if (g.era == (t.era & 7)) t.groupTerrains.push_back({g.group, g.terrain, g.other});
    for (const GroupPiece& p : kGroupPieces)
        if (p.era == (t.era & 7) && t.megatileFor(p.left) >= 0 && t.megatileFor(p.right) >= 0) t.groupPieces.push_back({p.left, p.right, p.game});
    applyMapperRules(t);  // (the mod author's terrain rules, or the override's)
    forEachPieceNeighbor(t.era & 7, [&t](uint16_t a, uint16_t b, int place) {
        t.pieceNeighbors.insert(Tileset::pieceNeighborKey(a, b, place));
        t.pieceNeighborTiles.insert(a), t.pieceNeighborTiles.insert(b);
    });
}

// A unit whose ready sound is one of the sounds `first` to `last` (sfxdata.dat entries), not units.datex's Ready Sound.
struct ReadyRange {
    uint16_t unit, first, last;
};
#include "cmbw_rules.inc"

// The mod's player colors: a map's COLR byte is the row of the mod's game\tunit.pcx (256 rows of 8) the game colors that
// player's units with; these have names.
const std::vector<std::string>& colorNames() {
    static const std::vector<std::string> names(std::begin(kColorNames), std::end(kColorNames));
    return names;
}

const UnitDataLoader kLoader{&loadTypes, &loadSprites, &loadSettings, &loadTileset, &colorNames, &crigRenameLocation, &gameTileGroups, nullptr, true};

}  // namespace

bool unitRanges(const GameData& data, uint16_t unit, UnitRanges& out) {
    // (the tables of each GameData, read once)
    struct Tables {
        Datex u, w;
        bool ok = false;
    };
    thread_local std::map<const GameData*, Tables> cache;  // (each thread its own)
    Tables& t = cache[&data];
    if (!t.ok) {
        std::string err;
        t.ok = readDatex(data, "units", kUnitFields, t.u, err) && readDatex(data, "weapons", kWeaponFields, t.w, err);
        if (!t.ok) return false;
    }
    if (unit >= t.u.count() || unit == 228) return false;
    auto range = [&](uint32_t w) { return w != 130 && w < t.w.count() ? int(t.w.get(WMaxRange, w)) : 0; };  // (130: none)
    out = {};
    uint32_t g = t.u.get(UGroundWeapon, unit), a = t.u.get(UAirWeapon, unit);
    const uint32_t turret = t.u.get(USubunit1, unit);
    if (g == 130 && a == 130 && turret != 228 && turret < t.u.count()) g = t.u.get(UGroundWeapon, turret), a = t.u.get(UAirWeapon, turret);
    out.ground = range(g), out.air = range(a), out.seek = int(t.u.get(UTargetRange, unit)), out.sight = int(t.u.get(USight, unit));
    out.flags = t.u.get(UFlags, unit), out.flyer = (out.flags & 0x4) != 0;
    out.cliff = !out.flyer && std::find(std::begin(kNoCliffRange), std::end(kNoCliffRange), unit) == std::end(kNoCliffRange);
    return true;
}

namespace {

// The mod's sounds: the table sounds of arr\game.db (readGameDb), or in an older version of the mod
// arr\sounds.txt, which has a line for each sound (line n: the file of the sound n, sfxdata.txt's entry n).
// arr\sfxdata.dat's Sound File is not the line: it is the game's own (a string of sfxdata.tbl), so the lines of the
// game's sounds are not at its values.
struct SoundTables {
    std::vector<std::string> names;
    bool tried = false;
};
const SoundTables& soundTables(const GameData& data) {
    thread_local std::map<const GameData*, SoundTables> cache;  // (each thread its own)
    SoundTables& t = cache[&data];
    if (t.tried) return t;
    t.tried = true;
    if (std::vector<SqliteFile::Row> rows; readGameDb(data, "sounds", {"id", "sound_file"}, rows)) {
        for (const auto& r : rows) {
            const int64_t* id = std::get_if<int64_t>(&r[0]);
            const std::string* file = std::get_if<std::string>(&r[1]);
            if (!id || *id < 0 || *id > 0xFFFF) continue;
            if (t.names.size() <= size_t(*id)) t.names.resize(size_t(*id) + 1);
            if (file) t.names[size_t(*id)] = *file;
        }
        return t;
    }
    std::string err;
    Bytes txt;
    if (!data.readFile("arr\\sounds.txt", txt, err)) return t;
    std::string line;
    for (uint8_t c : txt) {
        if (c == '\n') t.names.push_back(line), line.clear();
        else if (c != '\r') line += char(c);
    }
    t.names.push_back(line);
    return t;
}

}  // namespace

std::string soundFile(const GameData& data, uint32_t sfx) {
    const SoundTables& t = soundTables(data);
    if (!sfx || sfx >= t.names.size() || t.names[sfx].empty()) return {};
    return "sound\\" + t.names[sfx];
}

namespace {

// units.datex of `data` for the units' sounds (null: not read).
const Datex* soundUnits(const GameData& data) {
    struct Tables {
        Datex u;
        bool tried = false, ok = false;
    };
    thread_local std::map<const GameData*, Tables> cache;  // (each thread its own)
    Tables& t = cache[&data];
    if (!t.tried) {
        t.tried = true;
        std::string err;
        t.ok = readDatex(data, "units", kUnitFields, t.u, err);
    }
    return t.ok ? &t.u : nullptr;
}

}  // namespace

std::string unitReadySound(const GameData& data, uint16_t unit, uint32_t pick) {
    if (unit == 73 || unit == 85) return {};  // (the Steward and the Plasma Shell say nothing)
    if (unit == 14) return soundFile(data, 134);  // (the Morningstar: the Terran adjutant's "missile armed")
    for (const ReadyRange& r : kReadyRanges)
        if (r.unit == unit) return soundFile(data, r.first + pick % uint32_t(r.last - r.first + 1));
    const Datex* u = soundUnits(data);
    if (!u || unit >= u->count()) return {};
    return soundFile(data, u->get(UReady, unit));
}

std::string unitWhatSound(const GameData& data, uint16_t unit, uint32_t pick) {
    const Datex* u = soundUnits(data);
    if (!u || unit >= u->count()) return {};
    const uint32_t a = u->get(UWhatStart, unit), b = u->get(UWhatEnd, unit);
    if (!a || b < a) return {};
    return soundFile(data, a + pick % (b - a + 1));
}

int tileHeight(const Tileset& ts, uint16_t value) {
    const int m = ts.megatileFor(value);
    if (m < 0 || size_t(m) >= ts.minitileFlags.size()) return 0;
    int sum = 0;
    for (uint16_t f : ts.minitileFlags[size_t(m)])
        if (f & 1) sum += ((f >> 1) & 3) + int(int8_t(f >> 8));
    const int h = (sum + (sum < 0 ? -8 : 8)) / 16;
    return std::min(h, 127);
}

namespace {

// The one file of an SCMDraft brush archive (.scmdbrh: an MPQ without a listfile, so StormLib names it FileNNNNNNNN).
bool readBrushArchive(const fs::path& file, Bytes& out) {
    HANDLE a = nullptr;
    if (!SFileOpenArchive(nativePath(file).c_str(), 0, MPQ_OPEN_READ_ONLY | MPQ_OPEN_FORCE_MPQ_V1, &a)) return false;
    bool ok = false;
    SFILE_FIND_DATA fd;
    if (HANDLE find = SFileFindFirstFile(a, "*", &fd, nullptr)) {
        HANDLE f = nullptr;
        if (SFileOpenFileEx(a, fd.cFileName, SFILE_OPEN_FROM_MPQ, &f)) {
            DWORD high = 0, read = 0;
            const DWORD size = SFileGetFileSize(f, &high);
            out.resize(size == SFILE_INVALID_SIZE ? 0 : size);
            ok = !out.empty() && SFileReadFile(f, out.data(), DWORD(out.size()), &read, nullptr) && read == out.size();
            SFileCloseFile(f);
        }
        SFileFindClose(find);
    }
    SFileCloseArchive(a);
    return ok;
}

// A brush file's brushes: "BRSH" chunks (tags are written backwards, "HSRB"; each tag has a u32 size), each with NAME
// ("Folder\Name"), TSET (u16 tileset) and TERR (u16 width, u16 height, the tiles as u16). Some files had each 0x0A byte
// written as 0x0D 0x0A (a text-mode write): a brush whose sizes do not fit its bytes is read again with that undone,
// and left out when it still does not fit.
std::vector<TerrainStamp> parseBrushes(const Bytes& d, uint16_t era) {
    std::vector<TerrainStamp> out;
    std::map<std::string, int> seen;
    auto chunks = [](const Bytes& b, size_t from, size_t to) {
        std::map<std::string, Bytes> c;
        for (size_t p = from; p + 8 <= to;) {
            const std::string tag{char(b[p + 3]), char(b[p + 2]), char(b[p + 1]), char(b[p])};
            const size_t size = readU32(b, p + 4);
            if (p + 8 + size > to) break;
            c[tag].assign(b.begin() + long(p + 8), b.begin() + long(p + 8 + size));
            p += 8 + size;
        }
        return c;
    };
    auto fits = [](std::map<std::string, Bytes>& c) {
        const Bytes& t = c["TERR"];
        return c.count("NAME") && t.size() >= 4 && t.size() == 4 + 2 * size_t(readU16(t, 0)) * readU16(t, 2);
    };
    const uint8_t tag[4] = {'H', 'S', 'R', 'B'};
    std::vector<size_t> starts;
    for (size_t p = 0; p + 4 <= d.size(); ++p)
        if (std::equal(tag, tag + 4, d.begin() + long(p))) starts.push_back(p);
    for (size_t k = 0; k < starts.size(); ++k) {
        const size_t from = starts[k] + 8, to = k + 1 < starts.size() ? starts[k + 1] : d.size();
        auto c = chunks(d, from, to);
        if (!fits(c)) {  // (a text-mode write: 0x0D 0x0A back to 0x0A)
            Bytes span;
            for (size_t p = from; p < to; ++p)
                if (!(d[p] == 0x0D && p + 1 < to && d[p + 1] == 0x0A)) span.push_back(d[p]);
            c = chunks(span, 0, span.size());
            if (!fits(c)) continue;
        }
        if (c.count("TSET") && c["TSET"].size() >= 2 && readU16(c["TSET"], 0) != era) continue;
        const Bytes& t = c["TERR"];
        TerrainStamp s;
        s.era = era, s.width = readU16(t, 0), s.height = readU16(t, 2);
        if (s.width < 1 || s.height < 1 || s.width > kTerrainStampSizeMax || s.height > kTerrainStampSizeMax) continue;
        std::string name(c["NAME"].begin(), c["NAME"].end());
        name = name.substr(0, name.find('\0'));
        for (char& ch : name)
            if (ch == '\\' || ch == '/' || ch == '_') ch = ch == '_' ? '-' : '_';  // (folders: "_" makes the list's groups)
        name = "Cosmonarchy_" + name;
        if (const int n = ++seen[name]; n > 1) name += " " + std::to_string(n);  // (brushes that share a name: numbered)
        s.name = name;
        for (int i = 0; i < s.width * s.height; ++i) {
            const uint16_t v = readU16(t, 4 + 2 * size_t(i));
            s.tiles.push_back(v), s.mask.push_back(v != 0);  // (tile 0: not in the brush)
        }
        out.push_back(std::move(s));
    }
    return out;
}

}  // namespace

fs::path gameFolderOf(const fs::path& install);  // (below: the StarCraft folder of an install)
const std::vector<TerrainStamp>& brushStamps(const fs::path& install, uint16_t era) {
    thread_local std::map<uint16_t, std::vector<TerrainStamp>> cache;  // (each thread its own)
    auto [it, fresh] = cache.try_emplace(uint16_t(era & 7));
    if (fresh && !install.empty()) {
        static const char* kFiles[8] = {"badlands", "platform", "install", "ashworld", "jungle", "desert", "ice", "twilight"};
        const fs::path file = gameFolderOf(install) / "Maps" / "CMBW-Root" / "CMBW-editor" / "brush" /
                              (std::string("Cosmonarchy-") + kFiles[era & 7] + ".scmdbrh");
        Bytes d;
        if (readBrushArchive(file, d)) it->second = parseBrushes(d, uint16_t(era & 7));
    }
    return it->second;
}

// --- CRIGs ----------------------------------------------------------------------------------------------------------

namespace {
struct CrigRow {
    const char* kind;
    const char* names;
    const char* args;
    bool readsMore;
};
const CrigRow kCrigRows[] = {
#include "cmbw_crigs.inc"
};
std::vector<std::string> splitOn(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s)
        if (c == sep) out.push_back(cur), cur.clear();
        else cur += c;
    if (!cur.empty()) out.push_back(cur);
    return out;
}
// ("===", ">==" and the like: a var or timer condition that also makes the variable when there is none)
bool isQuotaOp(const std::string& w) {
    static const std::set<std::string> ops = {"=", "==", "!=", "<", ">", "<=", ">=", "===", "!==", "<==", ">=="};
    return ops.count(w) != 0;
}
// The commands that read a condition after them ("wait_until var ready == 1").
bool readsCondition(const CrigCommand& c) {
    static const std::set<std::string> names = {"wait_if", "wait_until", "exit_if", "exit_unless", "exit_preserve_if", "exit_preserve_unless"};
    return names.count(c.names.front()) != 0;
}
// The plugin's word characters (trigger_parser.cpp: is_word_char): a command's or a variable's name.
bool crigWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '*'; }
// A whole number as the plugin reads it (12, -3, 0x1F, true, false); nothing for another text.
std::optional<long long> crigInteger(const std::string& v) {
    std::string low = v;
    for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (low == "true") return 1;
    if (low == "false") return 0;
    const bool hex = v.rfind("0x", 0) == 0;
    const size_t from = hex ? 2 : !v.empty() && (v[0] == '-' || v[0] == '+') ? 1 : 0;
    if (v.size() <= from || v.size() - from > 9) return {};
    for (size_t i = from; i < v.size(); ++i)
        if (hex ? !std::isxdigit(static_cast<unsigned char>(v[i])) : !std::isdigit(static_cast<unsigned char>(v[i]))) return {};
    const long long n = std::stoll(v.substr(from), nullptr, hex ? 16 : 10);
    return v[0] == '-' ? -n : n;
}
// The first "$name" of a text (outside quotes) that no command of the map makes, or that has a text where the value is read as
// a number (`number`), as a problem; empty: none.
std::string crigVariableProblem(const std::string& text, const CrigMapInfo& map, bool number = false) {
    if (!map.variablesKnown) return {};
    bool quoted = false;
    for (size_t p = 0; p < text.size(); ++p) {
        if (text[p] == '"') quoted = !quoted;
        if (quoted || text[p] != '$') continue;
        size_t end = p + 1;
        while (end < text.size() && crigWordChar(text[end])) ++end;
        const std::string name = text.substr(p + 1, end - p - 1);
        if (name.empty()) return "a $ needs the name of a variable after it";
        if (!map.variables.count(name)) return "no command of the map makes the variable $" + name;
        if (number && map.variableType(name) == CrigMapInfo::Text) return "the variable $" + name + " has a text, not a number";
    }
    return {};
}
// A number on its own as a calculation has it, "1.5", "-25%" (-0.25), "(9)"; nothing for anything else.
std::optional<double> crigLiteral(std::string v) {
    while (v.size() > 2 && v.front() == '(' && v.back() == ')') v = v.substr(1, v.size() - 2);
    const bool percent = !v.empty() && v.back() == '%';
    if (percent) v.pop_back();
    const size_t from = !v.empty() && (v[0] == '+' || v[0] == '-') ? 1 : 0;
    if (v.size() > 12 || v.find_first_of("0123456789", from) == std::string::npos || v.find_first_not_of("0123456789.", from) != std::string::npos ||
        std::count(v.begin(), v.end(), '.') > 1)
        return {};
    return std::atof(v.c_str()) / (percent ? 100 : 1);
}
// The problem of a whole number with a minus: the plugin skips the sign (trigger_parser.h: get_integer, skip_numeric_delimiters), but
// not a variable's.
std::string crigSignProblem(const std::string& v) {
    if (v.size() < 2 || v[0] != '-' || !std::isdigit(static_cast<unsigned char>(v[1]))) return {};
    return "the game reads " + v + " as " + v.substr(1) + " here: use a variable that is " + v;
}
// The value has a value of the game ("[player_minerals 1]", outside quotes), which the plugin reads only in a calculation.
bool crigHasGetter(const std::string& v) {
    bool quoted = false;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] == '"') quoted = !quoted;
        if (quoted || v[i] != '[') continue;
        size_t from = i + 1;
        while (from < v.size() && (v[from] == ' ' || v[from] == '\t')) ++from;
        std::string name;
        for (; from < v.size() && crigWordChar(v[from]); ++from) name += char(std::tolower(static_cast<unsigned char>(v[from])));
        for (const CrigCommand& g : crigGetters())
            if (g.names.front() == name) return true;
    }
    return false;
}
const char* const kNoCalculation = "this value takes no calculation: set a variable to it first";
// The value of var and bank_link_var as the plugin reads it (trigger_parser.cpp: get_var_expression, parse_expression): numbers,
// quoted texts, variables, + - * / % and parentheses, or "random" and two numbers. What it gives, and the first problem.
struct CrigExpression {
    using Type = CrigMapInfo::VariableType;
    const std::string& s;
    const CrigMapInfo& map;
    size_t at = 0;
    std::string problem = {};
    bool unknown = false;  // (it has a variable whose types are not known yet)
    bool unit = false;     // (the command works on units: the getters of a unit can be used)

    char peek(size_t k = 0) const { return at + k < s.size() ? s[at + k] : char(0); }
    bool space(char c) const { return c == ' ' || c == '\t'; }
    bool digit(char c) const { return c >= '0' && c <= '9'; }
    void skip() {
        while (space(peek())) ++at;
    }
    Type fail(const std::string& what) {
        if (problem.empty()) problem = what;
        return Type::Any;
    }
    Type run() {
        skip();
        if (!peek()) return fail("the value is missing");
        const std::vector<std::string> w = crigWords(s.substr(at));
        if (w[0] == "random") {
            if (w.size() != 3) return fail("random needs two numbers");
            const std::string rest = w[1] + " " + w[2];
            if (rest.find_first_of("\"[%") != std::string::npos) return fail("random needs two numbers, or variables");
            if (const std::string p = crigVariableProblem(rest, map, true); !p.empty()) return fail(p);
            for (const std::string& number : {w[1], w[2]})
                if (const std::string p = crigSignProblem(number); !p.empty()) return fail(p);
            return Type::Number;
        }
        return whole();
    }
    // A calculation to the end of the text (get_number_expression: with no random).
    Type whole() {
        const Type t = sum(0, 0);
        skip();
        return problem.empty() && peek() ? fail("the game does not read \"" + s.substr(at) + "\"") : t;
    }
    Type sum(int minimum, int depth) {
        Type left = operand(depth);
        while (problem.empty()) {
            skip();
            const char op = peek();
            const int rank = op == '+' || op == '-' ? 1 : op == '*' || op == '/' || op == '%' ? 2 : 0;
            if (!rank || rank < minimum) break;
            if (op == '%' && (!space(s[at - 1]) || !space(peek(1)))) return fail("% needs a space before it and after it");
            ++at;
            skip();
            const size_t from = at;
            const Type right = sum(rank + 1, depth + 1);
            if (!problem.empty()) break;
            if ((op == '/' || op == '%') && crigLiteral(s.substr(from, s.find_last_not_of(" \t", at - 1) + 1 - from)) == 0.0) return fail(std::string("the game cannot calculate ") + op + " 0");
            if (op == '+' && left == Type::Text) continue;  // (a text takes texts and numbers)
            if (op == '+' && left == Type::Number && right == Type::Text) return fail("a number + a text: the text must be first");
            if (op != '+' && (left == Type::Text || right == Type::Text)) return fail(std::string("a text has no ") + op);
            if (op != '+' || right == Type::Number) left = left == Type::Any && op == '+' ? Type::Any : Type::Number;
        }
        return left;
    }
    Type operand(int depth) {
        if (depth >= 64) return fail("too many parentheses");
        skip();
        const char c = peek();
        if (!c) return fail("a value is missing at the end");
        if ((c == '+' || c == '-') && !digit(peek(1)) && peek(1) != '.') {
            ++at;
            const Type t = operand(depth + 1);
            return problem.empty() && t == Type::Text ? fail(std::string("a text has no ") + c) : Type::Number;
        }
        if (c == '(') {
            ++at;
            const Type t = sum(0, depth + 1);
            skip();
            if (problem.empty() && peek() != ')') return fail("a ) is missing");
            ++at;
            return t;
        }
        if (c == '[') return getter(depth);
        const size_t from = at;
        if (c == '"') {
            at = s.find('"', at + 1);
            if (at == std::string::npos) return at = s.size(), fail("a \" is missing at the end of the text");
            ++at;
            return Type::Text;
        }
        if (c == '$') {
            ++at;
            while (crigWordChar(peek())) ++at;
            if (const std::string p = crigVariableProblem(s.substr(from, at - from), map); !p.empty()) return fail(p);
            const std::string name = s.substr(from + 1, at - from - 1);
            if (const auto it = map.variables.find(name); it == map.variables.end() || !it->second) unknown = true;
            return map.variableType(name);
        }
        if (c == '+' || c == '-') ++at;
        while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '.' || peek() == '_') ++at;
        std::string n = s.substr(from, at - from);
        if (n.empty()) return fail("the game does not read \"" + s.substr(from) + "\"");
        // (one point at most, and a digit: "1.5", ".5")
        const size_t dot = n.find('.');
        std::string whole = n;
        if (dot != std::string::npos) whole.erase(dot, 1);
        const size_t first = whole.find_first_not_of("+-");
        const bool decimal = first != std::string::npos && whole.find_first_not_of("0123456789", first) == std::string::npos;
        if (!decimal && !(dot == std::string::npos && crigInteger(n[0] == '+' || n[0] == '-' ? n.substr(1) : n))) return fail("\"" + n + "\" is no number (a text has quotes, a variable has a $)");
        const double size = decimal ? std::atof(n.c_str() + (n[0] == '+' || n[0] == '-')) : 0;
        if (size > 2147483648.0 || (size == 2147483648.0 && n[0] != '-')) return fail(n + " is too large (at most 2147483647)");
        if (peek() == '%') ++at;  // (50%: 0.5)
        return Type::Number;
    }
    // [player_minerals 1]: a value of the game (parse_getter).
    Type getter(int depth) {
        ++at;
        skip();
        const size_t from = at;
        while (crigWordChar(peek())) ++at;
        std::string name = s.substr(from, at - from);
        for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        const auto& all = crigGetters();
        const auto it = std::find_if(all.begin(), all.end(), [&](const CrigCommand& g) { return g.names.front() == name; });
        if (it == all.end()) return fail("no value of the game has the name \"" + name + "\"");
        for (const CrigArg& a : it->args) {
            if (a.kind == "unit") {
                if (!unit) return fail("[" + name + "] needs a unit: only the commands for unit kills and unit vital stats have one");
                continue;
            }
            if (!space(peek())) return fail("[" + name + "] needs a player: [" + name + " 1]");
            skip();
            if (peek() == ']') return fail("[" + name + "] needs a player: [" + name + " 1]");
            const size_t value = at;
            const Type t = operand(depth + 1);
            if (!problem.empty()) return Type::Any;
            const auto player = crigLiteral(s.substr(value, at - value));  // (a fraction is cut off)
            const int number = player ? int(*player) : 1;
            if (t == Type::Text || ((number < 1 || number > 8) && number != 13)) return fail("[" + name + "] takes a player from 1 to 8, or 13 (the current player)");
        }
        skip();
        if (peek() != ']') return fail("a ] is missing after " + name);
        ++at;
        return Type::Number;
    }
};
// A time as the plugin reads it (trigger_parser.cpp: get_time_ticks): 10, 1.5s, 1m30s, 750ms, 24t; or a variable with a number.
std::string crigTimeProblem(const std::string& t, const CrigMapInfo& map) {
    if (t[0] == '$') {
        if (const std::string p = crigVariableProblem(t, map, true); !p.empty()) return p;
        const size_t end = std::find_if_not(t.begin() + 1, t.end(), crigWordChar) - t.begin();
        return end < t.size() ? "the game does not read \"" + t.substr(end) + "\"" : std::string();
    }
    const std::string bad = "\"" + t + "\" is no time (10s, 1m30s, 750ms, 24t)";
    for (size_t i = 0; i < t.size();) {
        if (t[i] == '+' || t[i] == '-') ++i;
        size_t digits = 0, points = 0;
        for (; i < t.size() && (std::isdigit(static_cast<unsigned char>(t[i])) || t[i] == '.'); ++i) t[i] == '.' ? ++points : ++digits;
        if (!digits || points > 1) return bad;
        if (i >= t.size()) break;
        if (t.compare(i, 2, "ms") == 0) i += 2;
        else if (std::string("hmst").find(t[i]) != std::string::npos) ++i;
        else return bad;
    }
    return {};
}
// The problem of a timer's value: a time, or random and two times (it takes no calculation).
std::string crigTimerProblem(const std::string& value, const CrigMapInfo& map) {
    const std::vector<std::string> w = crigWords(value);
    if (w.empty()) return {};
    if (w[0][0] == '"') return "a timer takes a time, not a text";
    if (w[0] == "random") {
        if (w.size() < 3) return "random needs two times";
        const std::string p = crigTimeProblem(w[1], map);
        return p.empty() ? crigTimeProblem(w[2], map) : p;
    }
    if (const std::string p = crigTimeProblem(w[0], map); !p.empty()) return p;
    return w.size() > 1 && std::string("+-*/%").find(w[1][0]) != std::string::npos ? "a timer takes no calculation: set a variable first" : std::string();
}
// The problem of a format's text and values (trigger_format.cpp: fmt's {} {0} {:.2f} {{ }}); empty: none.
// (after the ":": a number has only f and .2f; a text has a fill, a side, a width and a precision, "*>10.3")
bool crigFormatSpecOk(const std::string& spec, bool number) {
    size_t at = 0;
    const auto digits = [&] {
        const size_t from = at;
        while (at < spec.size() && std::isdigit(static_cast<unsigned char>(spec[at]))) ++at;
        return at > from && at - from < 10;
    };
    if (number) {
        if (at < spec.size() && spec[at] == '.' && (++at, !digits() || at >= spec.size())) return false;
        if (at < spec.size() && spec[at] == 'f') ++at;
        return at == spec.size();
    }
    const auto side = [&](size_t i) { return i < spec.size() && std::string("<>^").find(spec[i]) != std::string::npos; };
    size_t fill = 1;  // (one letter, which can have more bytes)
    while (fill < spec.size() && (static_cast<unsigned char>(spec[fill]) & 0xC0) == 0x80) ++fill;
    if (side(fill)) at = fill + 1;
    else if (side(0)) at = 1;
    if (at < spec.size() && spec[at] != '0') digits();
    if (at < spec.size() && spec[at] == '.' && (++at, !digits())) return false;
    if (at < spec.size() && (spec[at] == 's' || spec[at] == '?')) ++at;
    return at == spec.size();
}
std::string crigFormatProblem(const std::string& pattern, const std::string& values, const CrigMapInfo& map) {
    CrigExpression e{values, map};
    std::vector<CrigMapInfo::VariableType> types;
    for (e.skip(); e.peek(); e.skip()) {
        const size_t from = e.at;
        const auto type = e.operand(0);
        if (e.problem.empty() && e.peek() && !e.space(e.peek())) return "a space is missing between the values (a calculation has parentheses)";
        if (!e.problem.empty() || e.at == from) return e.problem;
        types.push_back(type);
    }
    const size_t given = types.size();
    if (pattern.size() < 2 || pattern.front() != '"') return {};  // (a variable's text: not known)
    size_t next = 0, needed = 0;
    bool counted = false, numbered = false;
    for (size_t i = 1; i + 1 < pattern.size(); ++i) {
        const char c = pattern[i];
        if ((c == '{' || c == '}') && pattern[i + 1] == c) {
            ++i;
            continue;
        }
        if (c == '}') return "a } needs a { before it (}} writes one)";
        if (c != '{') continue;
        const size_t end = pattern.find('}', i);
        if (end == std::string::npos || end + 1 >= pattern.size()) return "a { needs a } after it ({{ writes one)";
        const std::string index = pattern.substr(i + 1, std::min(end, pattern.find(':', i)) - i - 1);
        size_t which = 0;
        if (index.empty()) which = next++, counted = true;
        else if (index.size() > 3 || index.find_first_not_of("0123456789") != std::string::npos) return "\"{" + index + "}\" is no value: {} or a number, {0}";
        else which = size_t(std::stoi(index)), numbered = true;
        needed = std::max(needed, which + 1);
        const std::string field = pattern.substr(i, end + 1 - i);
        const size_t colon = field.find(':');
        if (const std::string spec = colon == std::string::npos ? "" : field.substr(colon + 1, field.size() - colon - 2); !spec.empty() && which < given && types[which] != CrigMapInfo::Any) {
            const bool number = types[which] == CrigMapInfo::Number;
            if (!crigFormatSpecOk(spec, number)) return "\"" + field + "\" does not fit a " + (number ? "number: {} or {:.2f}" : "text: {} or a width, {:>10}");
        }
        i = end;
    }
    if (counted && numbered) return "the text has {} and numbered values: use one of them";
    if (needed > given) return "the text needs " + std::to_string(needed) + (needed == 1 ? " value, " : " values, ") + std::to_string(given) + (given == 1 ? " is given" : " are given");
    return {};
}
}  // namespace

std::vector<size_t> crigAddList(bool actions) {
    std::vector<size_t> out;
    const auto& all = crigCommands();
    // (a vector: of two std::initializer_lists in a ?: only a copy is left, whose words are gone when the loop runs)
    const std::vector<std::string> kinds = actions ? std::vector<std::string>{"action", "local_action"} : std::vector<std::string>{"condition"};
    for (const std::string& kind : kinds)
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].kind == kind) out.push_back(i);
    return out;
}

namespace {
std::vector<CrigCommand> crigRows(bool getters) {
        std::vector<CrigCommand> v;
        for (const CrigRow& r : kCrigRows) {
            if ((std::string(r.kind) == "getter") != getters) continue;
            CrigCommand c;
            c.kind = r.kind, c.names = splitOn(r.names, '|'), c.readsMore = r.readsMore;
            for (const std::string& a : splitOn(r.args, ',')) {
                const size_t sp = a.find(' ');
                CrigArg arg;
                arg.kind = a.substr(0, sp), arg.name = sp == std::string::npos ? "" : a.substr(sp + 1);
                if (!arg.kind.empty() && arg.kind.back() == '?') arg.optional = true, arg.kind.pop_back();
                c.args.push_back(arg);
            }
            v.push_back(std::move(c));
        }
        return v;
}
}  // namespace

const std::vector<CrigCommand>& crigCommands() {
    static const std::vector<CrigCommand> all = crigRows(false);
    return all;
}
const std::vector<CrigCommand>& crigGetters() {
    static const std::vector<CrigCommand> all = crigRows(true);
    return all;
}

namespace {
// The words of a line: where each starts and how long it is.
std::vector<std::pair<size_t, size_t>> crigWordSpans(const std::string& line) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size()) break;
        const size_t from = i;
        if (line[i] == '"') {
            i = line.find('"', i + 1);
            i = i == std::string::npos ? line.size() : i + 1;
        } else if (line[i] == '(') {
            int depth = 0;
            bool quoted = false;
            for (; i < line.size(); ++i) {
                if (line[i] == '"') quoted = !quoted;
                if (!quoted) depth += line[i] == '(' ? 1 : line[i] == ')' ? -1 : 0;
                if (depth == 0) {
                    ++i;
                    break;
                }
            }
        } else
            while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
        // (a set of players or units with spaces, "1 | 2": one value, as the game reads it; "|=" and "&=" are operators)
        const bool joins = !out.empty() && ((line[from] == '|' || line[from] == '&') && (from + 1 >= line.size() || line[from + 1] != '='));
        const char last = out.empty() ? ' ' : line[out.back().first + out.back().second - 1];
        if (joins || last == '|' || last == '&') out.back().second = i - out.back().first;
        else out.push_back({from, i - from});
    }
    return out;
}
// The kinds that take the rest of the line (cmbw_crigs.py: REST).
bool takesRest(const CrigArg& a) { return a.kind == "value" || a.kind == "timevalue" || a.kind == "values" || a.kind == "amount" || a.kind == "amountquota"; }
}  // namespace

std::vector<std::string> crigWords(const std::string& line) {
    std::vector<std::string> out;
    for (const auto& [from, size] : crigWordSpans(line)) out.push_back(line.substr(from, size));
    return out;
}

CrigLine parseCrigLine(const std::string& line) {
    CrigLine l;
    const auto spans = crigWordSpans(line);
    std::vector<std::string> w = crigWords(line);
    size_t k = 0;
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    if (k < w.size() && lower(w[k]) == "condition") l.condition = true, ++k;
    if (k < w.size()) {
        const std::string name = lower(w[k]);
        for (const CrigCommand& c : crigCommands())
            if ((c.kind == "condition") == l.condition && std::find(c.names.begin(), c.names.end(), name) != c.names.end()) l.command = &c;
    }
    if (!l.command) return CrigLine{nullptr, false, {}, line};
    ++k;
    for (const CrigArg& a : l.command->args) {
        if (k >= w.size()) break;
        // (after toggle and the like the command reads nothing more)
        if (takesRest(a) && a.name == "value" && l.values.size() == 2 && l.command->args[1].name == "operation" && !crigOperationHasValue(l.values[1])) break;
        // (the operator of a unit's value: "= 5", "=5", or none for =; the calculation is the rest)
        if (a.name == "op" && &a != &l.command->args.back() && (&a + 1)->kind == "amount") {
            std::string value = line.substr(spans[k].first, spans.back().first + spans.back().second - spans[k].first), op = "=";
            for (const char* o : {"+=", "-=", "*=", "/=", "%=", "|=", "&=", "^=", "=", "!"})
                if (value.rfind(o, 0) == 0) {
                    op = o;
                    value.erase(0, std::min(value.find_first_not_of(" \t", op.size()), value.size()));
                    break;
                }
            l.values.push_back(op);
            if (!value.empty()) l.values.push_back(value);
            k = w.size();
            break;
        }
        if (takesRest(a)) {  // (as it is written: the spaces in its texts stay)
            l.values.push_back(line.substr(spans[k].first, spans.back().first + spans.back().second - spans[k].first));
            k = w.size();
            break;
        }
        std::string v = w[k++];
        const bool quota = a.kind == "quota" || a.kind == "timequota";  // (an equality is the operator alone: "== terran")
        if (quota && isQuotaOp(v) && k < w.size()) v += " " + w[k++];  // (">= 5": the operator and its value)
        l.values.push_back(v);
    }
    for (; k < w.size(); ++k) l.rest += (l.rest.empty() ? "" : " ") + w[k];
    return l;
}

namespace {
std::string lowerWord(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// (one letter off: a letter more, less or other)
bool oneOff(const std::string& a, const std::string& b) {
    if (a == b || a.size() + 1 < b.size() || b.size() + 1 < a.size()) return false;
    size_t i = 0, j = 0;
    int edits = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) ++i, ++j;
        else {
            if (++edits > 1) return false;
            if (a.size() > b.size()) ++i;
            else if (b.size() > a.size()) ++j;
            else ++i, ++j;
        }
    }
    return edits + int(a.size() - i) + int(b.size() - j) <= 1;
}
// The command that a line's mistyped first word means (empty: no typo): a word with "_", as only commands have: a note's
// first word, "Kills to Cash", is no typo.
std::string crigTypo(const std::string& line) {
    const std::vector<std::string> w = crigWords(line);
    const size_t k = !w.empty() && lowerWord(w[0]) == "condition" ? 1 : 0;
    if (parseCrigLine(line).command || k >= w.size() || w[k].size() < 4 || w[k].find('_') == std::string::npos) return {};
    for (const CrigCommand& c : crigCommands())
        if (oneOff(lowerWord(w[k]), c.names.front())) return "no command \"" + w[k] + "\" (" + c.names.front() + "?)";
    return {};
}
// A Comment's text as its lines (CR LF, LF or CR between them).
std::vector<std::string> crigTextLines(const std::string& text) {
    std::vector<std::string> out(1);
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == char(10) || (text[i] == char(13) && (i + 1 >= text.size() || text[i + 1] != char(10)))) out.emplace_back();
        else if (text[i] != char(13)) out.back() += text[i];
    return out;
}
}  // namespace

std::vector<std::string> crigCommentProblems(const std::vector<std::string>& lines) {
    // (as the plugin reads a Comment: trigger_parser.cpp get_command, trigger_eval.h evaluate_comment_actions)
    std::vector<std::string> out(lines.size());
    bool first = true, hash = false, ran = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (line.empty()) continue;
        const size_t text = line.find_first_not_of(" \t");
        if (text == std::string::npos && first) continue;
        if (first && line.compare(text, 4, "#lua") == 0 && (text + 4 >= line.size() || !crigWordChar(line[text + 4]))) return out;  // (a script)
        // (a line that starts with "#" is a note; one with spaces before it only at the start or after another note)
        if (text != std::string::npos && line[text] == '#' && (text == 0 || first || hash)) {
            first = false, hash = true;
            continue;
        }
        first = hash = false;
        size_t at = 0;
        while (at < line.size() && !crigWordChar(line[at])) ++at;
        if (at >= line.size()) {  // (no word in the line: the plugin takes it as the Comment's end)
            for (size_t k = i + 1; k < lines.size(); ++k)
                if (parseCrigLine(lines[k]).command && !crigLooksLikeNote(lines[k])) {
                    out[i] = "the game stops reading the comment at this line";
                    break;
                }
            return out;
        }
        size_t end = at;
        while (end < line.size() && crigWordChar(line[end])) ++end;
        const std::string word = line.substr(at, end - at), name = lowerWord(word);
        const bool capital = word[0] >= 'A' && word[0] <= 'Z';
        if ((capital && !ran) || name == "condition") continue;
        const CrigCommand* command = nullptr;
        const CrigCommand* alike = nullptr;
        for (const CrigCommand& c : crigCommands()) {
            if (c.kind == "condition") continue;
            if (std::find(c.names.begin(), c.names.end(), name) != c.names.end()) command = &c;
            if (!alike && name.size() >= 4 && oneOff(name, c.names.front())) alike = &c;
        }
        if (command) {
            if (capital) out[i] = "the game runs this line as the command " + command->names.front() + " (a note after a command starts with #)";
            ran = true;
        } else if (ran)
            out[i] = "no command \"" + word + "\" (" + (alike ? alike->names.front() + "?" : "a note after a command starts with #") + ")";
    }
    return out;
}

std::vector<std::string> crigProblems(const Chk& chk) {
    std::vector<std::string> out;
    const ClassicTriggers t = readClassicTriggers(chk);
    const StringTable strings = StringTable::read(chk);
    for (size_t ti = 0; ti < t.triggers.size(); ++ti)
        for (const ClassicAction& a : t.triggers[ti].actions) {
            if (a.type != 47 || !a.text || (a.flags & 2) || a.text > strings.size()) continue;  // (Comments that are on)
            const std::string& text = strings.get(a.text);
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = start;
                while (end < text.size() && text[end] != char(10) && text[end] != char(13)) ++end;
                const std::string line = text.substr(start, end - start);
                start = end + 1;
                if (line.empty()) continue;
                if (const std::string what = crigTypo(line); !what.empty())
                    out.push_back("Trigger " + std::to_string(ti + 1) + ": \"" + line + "\": " + what);
            }
        }
    return out;
}

namespace {
void crigVariables(const Chk& chk, CrigMapInfo& map);
}  // namespace

CrigMapInfo crigMapInfo(const Chk& chk, size_t unitTypes) {
    CrigMapInfo m;
    m.unitTypes = unitTypes;
    m.locations.insert("anywhere");
    const StringTable strings = StringTable::read(chk);
    if (const Section* s = chk.find("MRGN"))
        for (size_t i = 0; i + 20 <= s->data.size(); i += 20)
            if (const uint32_t id = uint32_t(s->data[i + 16] | s->data[i + 17] << 8); id && id <= strings.size()) {
                std::string n = strings.get(id);
                for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
                m.locations.insert(n);
            }
    crigVariables(chk, m);
    return m;
}

namespace {
// The variables that the comment commands of the map's triggers make, and what they have (CrigMapInfo::variables).
void crigVariables(const Chk& chk, CrigMapInfo& map) {
    const ClassicTriggers t = readClassicTriggers(chk);
    const StringTable strings = StringTable::read(chk);
    std::vector<std::pair<std::string, std::string>> set;  // (a variable, the value that a command gives it)
    auto make = [&](std::string v, int types) {
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        if (!v.empty() && v.front() == '$') v.erase(0, 1);
        if (v.empty() || v.find_first_of(" \t") != std::string::npos) return std::string();
        map.variables[v] |= types;
        return v;
    };
    for (const ClassicTrigger& tr : t.triggers)
        for (const ClassicAction& a : tr.actions) {
            if (a.type != 47 || !a.text || a.text > strings.size()) continue;  // (Comments)
            for (const std::string& line : crigTextLines(strings.get(a.text))) {
                const CrigLine l = parseCrigLine(line);
                if (!l.command) continue;
                // ("condition var ready === 0", also after wait_until and the like: makes the variable when there is none)
                const CrigLine c = l.condition ? l : readsCondition(*l.command) ? parseCrigLine("condition " + l.rest) : CrigLine{};
                if (c.command && c.command->names.front() == "var" && c.values.size() > 1) {
                    std::string op;
                    for (char ch : c.values[1])
                        if (ch != ' ') op += ch;
                    if (isQuotaOp(op.substr(0, 3)) && op.compare(1, 2, "==") == 0) make(c.values[0], CrigMapInfo::Number);
                }
                if (l.condition || l.values.empty()) continue;
                const std::string& n = l.command->names.front();
                if (n == "var") {
                    const std::string op = l.values.size() > 1 ? l.values[1] : "", v = make(l.values[0], 0);
                    if (op == "=" && l.values.size() > 2) set.push_back({v, l.values[2]});
                    else if (op == "toggle" || (op.size() == 3 && op.compare(1, 2, "==") == 0)) make(l.values[0], CrigMapInfo::Number);
                } else if (n == "format") {
                    make(l.values[0], CrigMapInfo::Text);
                } else if (n == "show_button") {
                    make(l.values[0], CrigMapInfo::Number);
                } else if (n == "bank_link_var" || n == "campaign_link_var") {
                    const size_t k = n == "bank_link_var" ? 1 : 0;
                    if (l.values.size() <= k) continue;
                    const std::string v = make(l.values[k], 0);
                    if (l.values.size() > k + 1) set.push_back({v, l.values[k + 1]});
                }
            }
        }
    // (a variable that takes another one's value has what that one has: again until nothing changes. First without the values whose
    // variables are not known yet; what is not known after that can be both)
    map.variablesKnown = true;
    for (const bool last : {false, true}) {
        if (last)
            for (auto& [name, types] : map.variables)
                if (!types) types = CrigMapInfo::Number | CrigMapInfo::Text;
        for (bool changed = true; changed;) {
            changed = false;
            for (const auto& [name, value] : set) {
                if (name.empty()) continue;
                CrigExpression e{value, map};
                const CrigMapInfo::VariableType type = e.run();
                if (!e.problem.empty() || (type == CrigMapInfo::Any && e.unknown)) continue;
                int& has = map.variables[name];
                const int now = has | (type == CrigMapInfo::Any ? CrigMapInfo::Number | CrigMapInfo::Text : type);
                if (now != has) has = now, changed = true;
            }
        }
    }
}
}  // namespace

std::vector<std::string> orderNames(const GameData& data) { return labelLines(data, "orders"); }

std::string crigArgKind(const CrigArg& a) {
    if (a.kind != "number") return a.kind;
    if (a.name == "order_id") return "order";
    if (a.name == "secondary_unit_id") return "unit";
    if (a.name == "player" || a.name == "target_player" || a.name == "tyrannizing_player" || a.name == "infesting_player") return "player";
    if (a.name == "do_loop" || a.name == "do_shuffle" || a.name == "show" || a.name == "ignore_human_name" || a.name == "attach_to_nearest_resarea")
        return "flag";
    return a.kind;
}

bool crigTakesVariable(const CrigArg& a) {
    static const std::set<std::string> kinds = {"number", "decimal", "quota", "timequota", "time", "seconds", "bool", "unit", "units", "player", "players",
                                                "text", "value", "timevalue", "values", "amount", "amountquota"};
    return kinds.count(a.kind) != 0;
}

bool crigNamesVariable(const CrigCommand& c, size_t k) {
    if (k >= c.args.size() || c.args[k].kind != "name") return false;
    const std::string& n = c.names.front();
    return n == "var" || n == "format" || n == "print_var" || ((n == "bank_link_var" || n == "campaign_link_var") && c.args[k].name == "var");
}

namespace {
// Reads the parts of a calculation (crigParts). It reads only how it is written: what the values are is CrigExpression's.
struct CrigPartReader {
    const std::string& s;
    std::vector<CrigPart>& out;
    size_t at = 0;

    char peek(size_t k = 0) const { return at + k < s.size() ? s[at + k] : char(0); }
    void skip() {
        while (peek() == ' ' || peek() == '\t') ++at;
    }
    void add(CrigPart::Kind kind, size_t from) { out.push_back({kind, from, at - from}); }
    bool operand(int depth) {
        skip();
        const size_t from = at;
        // (a sign is a part of its operand: "-$n", "-(")
        while ((peek() == '+' || peek() == '-') && !std::isdigit(static_cast<unsigned char>(peek(1))) && peek(1) != '.') ++at, skip();
        const char c = peek();
        if (depth >= 64 || !c) return false;
        if (c == '(') {
            ++at;
            add(CrigPart::Open, from);
            if (!sum(depth + 1)) return false;
            skip();
            if (peek() != ')') return false;
            ++at;
            return add(CrigPart::Close, at - 1), true;
        }
        if (c == '[') {
            int open = 0;
            bool quoted = false;
            do {
                if (!peek()) return false;
                if (peek() == '"') quoted = !quoted;
                if (!quoted) open += peek() == '[' ? 1 : peek() == ']' ? -1 : 0;
                ++at;
            } while (open);
        } else if (c == '"') {
            const size_t end = s.find('"', at + 1);
            if (end == std::string::npos) return false;
            at = end + 1;
        } else if (c == '$') {
            ++at;
            if (!crigWordChar(peek())) return false;
            while (crigWordChar(peek())) ++at;
        } else {
            if (c == '+' || c == '-') ++at;
            const size_t digits = at;
            while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '.' || peek() == '_') ++at;
            if (at == digits) return false;
            if (peek() == '%') ++at;
        }
        return add(CrigPart::Value, from), true;
    }
    bool sum(int depth) {
        if (!operand(depth)) return false;
        for (skip(); peek() && std::string("+-*/%").find(peek()) != std::string::npos; skip()) {
            ++at;
            add(CrigPart::Operator, at - 1);
            if (!operand(depth)) return false;
        }
        return true;
    }
};
// Which part closes the parenthesis that part `i` opens.
size_t crigCloseOf(const std::vector<CrigPart>& parts, size_t i) {
    int depth = 0;
    for (; i < parts.size(); ++i) {
        depth += parts[i].kind == CrigPart::Open ? 1 : parts[i].kind == CrigPart::Close ? -1 : 0;
        if (!depth) break;
    }
    return i;
}
}  // namespace

std::vector<CrigPart> crigParts(const std::string& text, const std::string& kind) {
    std::vector<CrigPart> out;
    if (kind != "value" && kind != "values" && kind != "amount" && kind != "amountquota") return out;
    CrigPartReader r{text, out};
    r.skip();
    if (kind == "amountquota") {
        const size_t from = r.at;
        while (r.peek() && std::string("<>=!").find(r.peek()) != std::string::npos) ++r.at;
        r.add(CrigPart::Compare, from);
    }
    if (kind == "values") {
        for (; r.peek(); r.skip()) {
            if (!r.operand(0) || (r.peek() && r.peek() != ' ' && r.peek() != '\t')) return {};
        }
        return out;
    }
    if (kind == "value" && text.compare(r.at, 6, "random") == 0 && !crigWordChar(r.peek(6))) return {};
    if (!r.sum(0)) return {};
    r.skip();
    if (r.peek()) return {};
    return out;
}

std::string crigSetPart(const std::string& text, const std::string& kind, size_t i, const std::string& now) {
    const std::vector<CrigPart> parts = crigParts(text, kind);
    if (i >= parts.size()) return text;
    const CrigPart& p = parts[i];
    std::string before = text.substr(0, p.from), after = text.substr(p.from + p.size), value = now;
    if (p.kind == CrigPart::Operator || p.kind == CrigPart::Compare) {  // (a space at each side: "%" needs them, and "$n*" is a name)
        before.erase(before.find_last_not_of(" \t") + 1);
        after.erase(0, std::min(after.find_first_not_of(" \t"), after.size()));
        return (before.empty() ? "" : before + " ") + value + " " + after;
    }
    if (p.kind != CrigPart::Value) return text;
    const bool alone = kind != "values" && (parts.size() == 1 || (parts.size() == 2 && parts[0].kind == CrigPart::Compare));
    if (const auto own = crigParts(value, "value"); !alone && own.size() > 1 && crigCloseOf(own, 0) + 1 != own.size()) value = "(" + value + ")";
    if (!after.empty() && after[0] != ' ' && after[0] != ')') after = " " + after;
    return before + value + after;
}

// The parts that go with operand `i`: itself, and the parentheses that have only it.
static std::pair<size_t, size_t> crigOwnParts(const std::vector<CrigPart>& parts, size_t i) {
    size_t lo = i, hi = i;
    while (lo && hi + 1 < parts.size() && parts[lo - 1].kind == CrigPart::Open && parts[hi + 1].kind == CrigPart::Close) --lo, ++hi;
    return {lo, hi};
}

bool crigCanRemovePart(const std::string& text, const std::string& kind, size_t i) {
    const std::vector<CrigPart> parts = crigParts(text, kind);
    if (i >= parts.size() || parts[i].kind != CrigPart::Value) return false;
    const auto [lo, hi] = crigOwnParts(parts, i);
    return kind == "values" || (lo && parts[lo - 1].kind == CrigPart::Operator) || (hi + 1 < parts.size() && parts[hi + 1].kind == CrigPart::Operator);
}

std::string crigRemovePart(const std::string& text, const std::string& kind, size_t i) {
    if (!crigCanRemovePart(text, kind, i)) return text;
    const std::vector<CrigPart> parts = crigParts(text, kind);
    const auto endOf = [&](size_t k) { return parts[k].from + parts[k].size; };
    const auto [lo, hi] = crigOwnParts(parts, i);
    std::string out;
    if (lo && parts[lo - 1].kind == CrigPart::Operator) {
        const std::string after = text.substr(endOf(hi));  // (a space before "*": "$n*" is a name)
        out = text.substr(0, endOf(lo - 2)) + (after.empty() || after[0] == ' ' || after[0] == ')' ? "" : " ") + after;
    } else if (hi + 1 < parts.size() && parts[hi + 1].kind == CrigPart::Operator) out = text.substr(0, parts[lo].from) + text.substr(parts[hi + 2].from);
    else {  // (one of format's values)
        out = text.substr(0, parts[lo].from);
        std::string after = text.substr(endOf(hi));
        after.erase(0, std::min(after.find_first_not_of(" \t"), after.size()));
        out += after;
        out.erase(out.find_last_not_of(" \t") + 1);
        return out;
    }
    // (parentheses that have one operand left go: "(1) * 2" is "1 * 2")
    const std::vector<CrigPart> left = crigParts(out, kind);
    for (size_t k = 0; k + 2 < left.size(); ++k)
        if (left[k].kind == CrigPart::Open && left[k].size == 1 && left[k + 1].kind == CrigPart::Value && left[k + 2].kind == CrigPart::Close) {
            const std::string one = out.substr(left[k + 1].from, left[k + 1].size);
            const std::string after = out.substr(left[k + 2].from + 1);
            return out.substr(0, left[k].from) + one + (after.empty() || after[0] == ' ' || after[0] == ')' ? "" : " ") + after;
        }
    return out;
}

std::string crigAddPart(const std::string& text, const std::string& kind, const std::string& now) {
    std::string out = text;
    out.erase(out.find_last_not_of(" \t") + 1);
    const auto own = crigParts(now, "value");
    const std::string value = own.size() > 1 && crigCloseOf(own, 0) + 1 != own.size() ? "(" + now + ")" : now;
    if (out.empty()) return value;
    return out + (kind == "values" ? " " : " + ") + value;
}

std::string crigTypedValue(const std::string& kind, const std::string& typed) {
    const size_t a = typed.find_first_not_of(" \t"), b = typed.find_last_not_of(" \t");
    if (a == std::string::npos) return {};
    const std::string t = typed.substr(a, b - a + 1);
    if (kind == "text") return t.find('"') == std::string::npos && t[0] != '$' && t.find_first_of(" \t|&") != std::string::npos ? "\"" + t + "\"" : t;
    if ((kind != "value" && kind != "values") || t.find_first_of("\"$[(+*/%=") != std::string::npos) return t;
    const CrigMapInfo none;
    CrigExpression e{t, none};
    if (kind == "value") e.run();
    else
        for (e.skip(); e.peek() && e.problem.empty(); e.skip()) e.operand(0);
    const bool letters = std::any_of(t.begin(), t.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 128; });
    return !e.problem.empty() && letters && t.compare(0, 6, "random") != 0 ? "\"" + t + "\"" : t;
}

std::string crigVariableName(const std::string& typed) {
    const size_t a = typed.find_first_not_of(" \t$"), b = typed.find_last_not_of(" \t");
    std::string out;
    for (size_t i = a; a != std::string::npos && i <= b; ++i) {
        const char c = typed[i] == ' ' ? '_' : typed[i];
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.' || c == '*') out += c;
    }
    return out;
}

std::string crigValueProblem(const CrigLine& l, size_t k, const CrigMapInfo& map) {
    // (the game reads values loosely: "*" for any, a location by its number or as "(x y ~w ~h)" (a position: "(x y)" or a
    // location, its middle), true and false as
    // numbers, values left out; the mod's 418 maps: only what none of them does is marked, but for
    // set_player_name's names with a space and no quotes (5 lines: the second word goes to ignore_human_name))
    if (!l.command || k >= l.command->args.size()) return {};
    const CrigArg& a = l.command->args[k];
    if (k == l.values.size() && k && crigArgShown(l, k) && a.kind != "values" && (takesRest(a) || a.name == "operation" || a.name == "pattern"))
        return "the value is missing";
    if (k >= l.values.size() || l.values[k].empty()) return {};
    const std::string kind = crigArgKind(a);
    std::string v = l.values[k];
    if (a.kind == "name" && !k && (l.command->names.front() == "var" || l.command->names.front() == "timer") && v.front() != '"') {  // ("x=5"; a name can have "!")
        const size_t op = v.find_first_of("=<>"), end = op == std::string::npos ? op : v.find_first_not_of("=<>", op);
        if (op && end != std::string::npos) return "the operator in \"" + v + "\" needs a space before it";
    }
    if (!takesRest(a) && a.kind != "name" && crigHasGetter(l.values[k])) return kNoCalculation;
    static const std::set<std::string> numbers = {"number", "decimal", "time", "seconds", "bool", "quota", "timequota"};
    if (numbers.count(a.kind) && k && (v == "+" || v == "-" || v == "/" || v == "%")) return kNoCalculation;
    if (a.kind == "number")
        if (const std::string p = crigSignProblem(v); !p.empty()) return p;
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    std::string low = v;
    for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    const std::optional<long long> number = crigInteger(v);
    if (a.kind == "value") {
        CrigExpression e{l.values[k], map};
        const CrigMapInfo::VariableType type = e.run();
        if (!e.problem.empty() || type != CrigMapInfo::Text || a.name != "value" || k == 0) return e.problem;
        const std::string& op = l.values[k - 1];
        if (op == "+=" && map.variablesKnown && map.variableType(l.values[0]) == CrigMapInfo::Number)
            return "the variable " + l.values[0] + " has a number: a text cannot be added to it";
        return op != "=" && op != "+=" && op != "+==" ? "a text has no " + op + " (only = and +=)" : std::string();
    }
    if (a.kind == "amount" || a.kind == "amountquota") {  // (get_number_expression, get_number_quota: a calculation for each unit)
        std::string value = l.values[k];
        if (a.kind == "amountquota") {
            if (value == "*") return {};
            const std::string op = value.substr(0, value.find_first_not_of("<>=!"));
            static const std::set<std::string> ops = {"", ">=", "<=", "==", "!=", ">", "<", "=", "!"};
            if (!ops.count(op)) return "\"" + op + "\" is not one of: >=, <=, ==, !=, >, <";
            value.erase(0, std::min(value.find_first_not_of(" \t", op.size()), value.size()));
        }
        CrigExpression e{value, map};
        e.unit = true;
        e.skip();
        if (!e.peek()) return "the value is missing";
        const auto type = e.whole();
        if (!e.problem.empty()) return e.problem;
        if (type == CrigMapInfo::Text) return "a text is no number";
        // (a percent alone was a share of the maximum before; now 50% is 0.5 points. A factor, *= 50%, is right)
        const std::string op = a.kind == "amount" && k ? l.values[k - 1] : "";
        const size_t stat = a.kind == "amount" ? k - 2 : k - 1;
        if (op != "*=" && op != "/=" && value.find('%') != std::string::npos && crigLiteral(value).value_or(0) != 0 && k >= 2 && l.command->args[stat].name == "stat_type") {
            const std::string of = lowerWord(l.values[stat]);
            return value + " is a number here, not a share: " + value + " * [unit_max_" + (of == "shields" || of == "1" ? "shields" : of == "energy" || of == "2" ? "energy" : "health") + "]";
        }
        return {};
    }
    if (a.kind == "timevalue") {
        return crigTimerProblem(l.values[k], map);
    }
    if (a.name == "operation" && l.command->names.front() == "var" && map.variablesKnown && map.variableType(l.values[0]) == CrigMapInfo::Text &&
        v != "=" && v != "+=" && v != "+==" && v != "unset")
        return "the variable " + l.values[0] + " has a text: only =, += and unset";
    if (a.kind == "values") return crigFormatProblem(l.values[k - 1], l.values[k], map);
    if (a.kind == "text") {  // (a $name with no quotes is the text of a variable)
        if (l.values[k].front() == '$') {
            if (const std::string p = crigVariableProblem(l.values[k], map); !p.empty()) return p;
            if (map.variablesKnown && map.variableType(l.values[k].substr(1)) == CrigMapInfo::Number)
                return "the variable " + l.values[k] + " has a number, not a text (format makes a text of it)";
        }
        // (format's text with no values after it: its problem is here)
        return a.name == "pattern" && l.values.size() == k + 1 ? crigFormatProblem(l.values[k], "", map) : std::string();
    }
    if (a.kind == "quota" && l.condition && l.command->names.front() == "var") {  // (a text is compared with a text)
        const std::string& q = l.values[k];
        const size_t at = q.find_first_not_of("<>=! ");
        if (at == std::string::npos) return {};
        const std::string op = q.substr(0, q.find_first_not_of("<>=!"));
        std::string value = q.substr(at);
        if (value.size() > 2 && value.front() == '(' && value.back() == ')') {  // ("(5)", "( $n )": the game skips them before a number)
            const size_t from = value.find_first_not_of(" \t", 1), end = value.find_last_not_of(" \t", value.size() - 2);
            const std::string inner = from <= end && from < value.size() - 1 ? value.substr(from, end - from + 1) : "";
            const bool text = !inner.empty() && (inner[0] == '"' || (inner[0] == '$' && map.variableType(inner.substr(1)) == CrigMapInfo::Text));
            if (!text && !inner.empty() && inner.find_first_of(" \t+-*/%(", 1) == std::string::npos) value = inner;
        }
        if (value.front() == '[' || value.front() == '(' || (value.front() != '"' && value.back() == '%'))
            return "this condition takes a number, a text or a variable: set a variable to the calculation first";
        if (const std::string p = crigVariableProblem(value, map); !p.empty()) return p;
        const auto type = value.front() == '"' ? CrigMapInfo::Text : value.front() == '$' ? map.variableType(value.substr(1)) : CrigMapInfo::Number;
        if (type == CrigMapInfo::Text && !op.empty() && op[0] != '=' && op[0] != '!') return "a text has only == and !=";
        const auto has = map.variablesKnown ? map.variableType(l.values[0]) : CrigMapInfo::Any;
        if (value != "*" && has != CrigMapInfo::Any && type != CrigMapInfo::Any && has != type)
            return "the variable " + l.values[0] + (has == CrigMapInfo::Text ? " has a text, not a number" : " has a number, not a text");
        return {};
    }
    if (a.kind == "area" || a.kind == "position") {
        if (map.locations.count(low)) return {};
        if (!v.empty() && (v.front() == '(' || v.front() == '$')) return crigVariableProblem(l.values[k], map, true);
        return !v.empty() && v != "*" && !number && !map.locations.empty() ? "the map has no location \"" + v + "\"" : std::string();
    }
    if (kind == "unit" && number && map.unitTypes && *number >= (long long)map.unitTypes) return "no unit has the id " + v;
    // ($name: a variable that no command of the map makes is an error in the game; the names' case counts. A word can be
    // one too (its number), and the numbers of a recolor's stops)
    const bool stops = a.kind == "word" && !v.empty() && v.front() == '(';
    if (v.find('$') != std::string::npos && (crigTakesVariable(a) || stops || (a.kind == "word" && v.front() == '$')))
        return crigVariableProblem(l.values[k], map, true);
    if (kind == "bool" && (!number || *number < 0 || *number > 1)) return "\"" + v + "\" is not true or false";
    if (kind == "order" && number && map.orders && *number >= (long long)map.orders) return "no order has the id " + v;
    if (kind == "flag" && (!number || *number < 0 || *number > 1)) return "\"" + v + "\" is not 0 or 1";
    // (an enum of the plugin: one of its names, as written or in snake_case, any case; or a number)
    if (a.kind == "word" && !v.empty() && !number) {
        const std::vector<std::string>& words = crigWordChoices(l.command->names.front(), a.name);
        if (!words.empty()) {
            auto flat = [](std::string s) {
                s.erase(std::remove(s.begin(), s.end(), '_'), s.end());
                return s;
            };
            bool ok = false;
            for (const std::string& w : words) ok = ok || low == w || flat(low) == flat(w);
            if (!ok) {
                std::string list;
                for (size_t i = 0; i < words.size() && i < 8; ++i) list += (i ? ", " : "") + words[i];
                if (words.size() > 8) list += ", ...";
                return "\"" + v + "\" is not one of: " + list;
            }
        }
    }
    return {};
}

std::string crigRestProblem(const CrigLine& l, const CrigMapInfo& map) {
    if (!l.command || l.rest.empty()) return {};
    // ("print \"Wins: \" + $wins", "wait $delay * 2": the game reads only what is before the operator)
    if (!l.command->readsMore && !l.values.empty() && l.values.size() == l.command->args.size() && std::string("+-*/%").find(l.rest[0]) != std::string::npos) {
        const std::string& last = l.values.back();
        const size_t from = std::min(last.find_first_not_of("<>=! "), last.size());
        const bool operand = from < last.size() && (std::isdigit(static_cast<unsigned char>(last[from])) || last[from] == '$' || last[from] == '"');
        // (all of the rest is a calculation: "wait 5s - 2nd wave" has a note)
        if (operand && crigParts(last.substr(from) + " " + l.rest.substr(0, l.rest.find(" #")), "value").size() > 2) return kNoCalculation;
    }
    if (readsCondition(*l.command)) {
        const CrigLine c = parseCrigLine("condition " + l.rest);
        for (size_t k = 0; k < c.values.size(); ++k)
            if (const std::string p = crigValueProblem(c, k, map); !p.empty()) return p;
        return {};
    }
    // (the commands that read numbers there: the others skip what is left of their line)
    static const std::set<std::string> numbers = {"recolor", "recolor_loop_add", "unit_sprite", "clear_unit_sprite", "set_unit_stat", "modify_control_group", "table_edit"};
    return numbers.count(l.command->names.front()) ? crigVariableProblem(l.rest, map, true) : std::string();
}

std::vector<std::string> crigValueProblems(const Chk& chk, const CrigMapInfo& map) {
    std::vector<std::string> out;
    const ClassicTriggers t = readClassicTriggers(chk);
    const StringTable strings = StringTable::read(chk);
    for (size_t ti = 0; ti < t.triggers.size(); ++ti)
        for (size_t ai = 0; ai < t.triggers[ti].actions.size(); ++ai) {
            const ClassicAction& a = t.triggers[ti].actions[ai];
            if (a.type != 47 || !a.text || (a.flags & 2) || a.text > strings.size()) continue;  // (Comments that are on)
            const std::vector<std::string> lines = crigTextLines(strings.get(a.text)), read = crigCommentProblems(lines);
            for (size_t i = 0; i < lines.size(); ++i) {
                auto problem = [&](const std::string& what) {
                    if (!what.empty())
                        out.push_back("Trigger " + std::to_string(ti + 1) + ", action " + std::to_string(ai + 1) + ": \"" + lines[i] + "\": " + what);
                };
                if (crigTypo(lines[i]).empty()) problem(read[i]);  // (a typo: crigProblems has it)
                const CrigLine l = parseCrigLine(lines[i]);
                if (!l.command || crigLooksLikeNote(lines[i])) continue;
                for (size_t k = 0; k < l.command->args.size(); ++k) problem(crigValueProblem(l, k, map));
                problem(crigRestProblem(l, map));
            }
        }
    return out;
}

bool crigLooksLikeNote(const std::string& line) {
    const size_t i = line.find_first_not_of(" 	");
    return i != std::string::npos && line[i] >= 'A' && line[i] <= 'Z';
}

std::string crigHelp(const CrigCommand& c) {
    static const std::pair<const char*, const char*> kHelp[] = {
#include "cmbw_crig_docs.inc"
    };
    const std::string key = (c.kind == "condition" ? "condition " : "") + c.names.front();
    for (const auto& [name, help] : kHelp)
        if (key == name) return help;
    return {};
}

std::string crigTitle(const CrigCommand& c) {
    std::string s = c.names.front();
    for (char& ch : s)
        if (ch == '_') ch = ' ';
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = char(s[0] - 'a' + 'A');
    return s;
}

std::string crigNewLine(const CrigCommand& c) {
    CrigLine l;
    l.command = &c, l.condition = c.kind == "condition";
    for (const CrigArg& a : c.args) {
        if (a.optional) break;
        l.values.push_back(crigFirstValue(c, a));
    }
    return crigLineText(l);
}

std::string crigFirstValue(const CrigCommand& c, const CrigArg& a) {
    const auto& words = crigWordChoices(c.names.front(), a.name);
    return a.kind != "word" || words.empty() ? crigDefaultValue(a.kind) : words.front();  // (a word: the first the mod lists)
}

bool crigOperationHasValue(const std::string& operation) { return !operation.empty() && operation.back() == '='; }

bool crigArgShown(const CrigLine& l, size_t k) {
    if (!l.command || k >= l.command->args.size()) return false;
    if (k < l.values.size()) return true;
    const CrigArg& a = l.command->args[k];
    if (a.kind == "values") return true;  // (format's: a place to add them)
    return !a.optional && !(k == 2 && a.name == "value" && l.values.size() == 2 && l.command->args[1].name == "operation" && !crigOperationHasValue(l.values[1]));
}

namespace {

constexpr uint8_t kCommentType = 47, kDisabledFlag = 2;

// The rows of a trigger back into Comments. `strings` null: a trial (a text that is not the Comment's string gives the
// id 0xFFFFFFFF, so the trigger is not the same). `own`: the strings the page made (changed in place while one Comment
// uses them; the new ones are added). `actions`: how many actions it needs (more than 64 do not fit).
ClassicTrigger crigExpandOne(const ClassicTrigger& in, const StringTable& read, StringTable* strings, std::set<uint32_t>* own = nullptr,
                             size_t* actions = nullptr) {
    ClassicTrigger out = in;
    out.actions.assign(size_t(kClassicActions), ClassicAction{});
    out.conditions = {};
    struct Line {
        int64_t at;  // a condition's line: its place in its Comment (-1: before the others, a new or a moved one)
        std::string text;
    };
    struct Comment {
        int group;
        int slot;    // its place in the actions
        int depth;   // its rows' depth (rows of another depth are another Comment)
        std::vector<std::string> lines;  // the action rows' lines, in the rows' order
        std::vector<Line> conds;         // the condition rows' lines
        uint32_t text = 0;
        uint8_t flags = 0;
        bool crlf = true;
    };
    std::vector<Comment> comments;
    std::vector<ClassicAction> acts;
    int newGroup = 1 << 20, open = -1;  // open: the comment the last row went into (-1: none)
    // The Comments that held conditions only: back at their places among the action rows.
    std::set<int> withActions;
    for (int i = 0; i < in.actionCount(); ++i)
        if (in.actions[size_t(i)].type == kClassicCrigType && in.actions[size_t(i)].crig) withActions.insert(in.actions[size_t(i)].crig->group);
    std::map<int, std::vector<const ClassicCrig*>> onlyAt;  // place -> the first row of each such group
    for (int i = 0; i < in.conditionCount(); ++i) {
        const ClassicCondition& k = in.conditions[size_t(i)];
        if (k.type != kClassicCrigType || !k.crig || k.crig->group < 0 || withActions.count(k.crig->group) || (k.flags & kDisabledFlag)) continue;
        auto& g = onlyAt[k.crig->at];
        if (std::none_of(g.begin(), g.end(), [&](const ClassicCrig* c) { return c->group == k.crig->group; })) g.push_back(k.crig.p.get());
    }
    auto conditionsOnly = [&](int place) {
        const auto it = onlyAt.find(place);
        if (it == onlyAt.end()) return;
        for (const ClassicCrig* first : it->second) {
            ClassicAction slot;
            slot.type = kCommentType;
            comments.push_back(Comment{first->group, int(acts.size()), 0, {}, {}, first->text, first->flags, first->crlf});
            acts.push_back(slot);
        }
        onlyAt.erase(it), open = -1;
    };
    for (int i = 0; i < in.actionCount(); ++i) {
        conditionsOnly(i);
        const ClassicAction& a = in.actions[size_t(i)];
        if (a.type != kClassicCrigType || !a.crig) {
            acts.push_back(a), open = -1;
            continue;
        }
        const ClassicCrig& c = *a.crig.p;
        // A row turned off: a turned-off Comment of its own (a Comment's line cannot be off alone).
        const bool off = (a.flags & kDisabledFlag) != 0;
        const bool join = !off && open >= 0 && comments[size_t(open)].depth == a.depth && (c.group < 0 || comments[size_t(open)].group == c.group);
        if (!join) {
            ClassicAction slot;
            slot.type = kCommentType, slot.depth = a.depth;
            comments.push_back(Comment{off || c.group < 0 ? newGroup++ : c.group, int(acts.size()), a.depth, {}, {}, off ? 0u : c.text,
                                       uint8_t(off ? c.flags | kDisabledFlag : c.flags), c.crlf});
            acts.push_back(slot), open = int(comments.size()) - 1;
        }
        comments[size_t(open)].lines.push_back(c.line);
        if (off) open = -1;
    }
    while (!onlyAt.empty()) conditionsOnly(onlyAt.begin()->first);  // (those after the last row)
    std::vector<ClassicCondition> conds;
    for (int i = 0; i < in.conditionCount(); ++i) {
        const ClassicCondition& k = in.conditions[size_t(i)];
        if (k.type != kClassicCrigType || !k.crig) {
            conds.push_back(k);
            continue;
        }
        const ClassicCrig& c = *k.crig.p;
        const bool off = (k.flags & kDisabledFlag) != 0;  // (turned off: a turned-off Comment of its own at the top)
        int to = -1;
        for (size_t j = 0; j < comments.size() && to < 0 && !off; ++j)
            if (comments[j].group == c.group && comments[j].depth == 0 && !(comments[j].flags & kDisabledFlag)) to = int(j);
        for (size_t j = 0; j < comments.size() && to < 0 && !off; ++j)
            if (comments[j].depth == 0 && !(comments[j].flags & kDisabledFlag)) to = int(j);
        if (to < 0) {  // (no comment of commands: a new one at the top)
            ClassicAction slot;
            slot.type = kCommentType;
            acts.insert(acts.begin(), slot);
            for (Comment& cm : comments) ++cm.slot;
            comments.insert(comments.begin(), Comment{off || c.group < 0 ? newGroup++ : c.group, 0, 0, {}, {}, off ? 0u : c.text,
                                                      uint8_t(off ? c.flags | kDisabledFlag : c.flags), c.crlf});
            to = 0;
        }
        Comment& cm = comments[size_t(to)];
        cm.conds.push_back({c.group == cm.group ? int64_t(c.index) : -1, c.line});
    }
    std::set<uint32_t> used;  // (the strings of this trigger's Comments so far: one of them is not changed in place)
    for (Comment& cm : comments) {
        // The action rows' lines in their order; each condition's line back at its place (new ones first).
        std::vector<std::string> lines = cm.lines;
        std::stable_sort(cm.conds.begin(), cm.conds.end(), [](const Line& a, const Line& b) { return a.at < b.at; });
        size_t front = 0;
        for (const Line& l : cm.conds)
            if (l.at < 0) lines.insert(lines.begin() + std::ptrdiff_t(front++), l.text);
            else lines.insert(lines.begin() + std::ptrdiff_t(std::min<size_t>(size_t(l.at), lines.size())), l.text);
        std::string text;
        for (size_t i = 0; i < lines.size(); ++i) text += (i ? (cm.crlf ? "\r\n" : "\n") : "") + lines[i];
        ClassicAction& slot = acts[size_t(cm.slot)];
        if (cm.text && read.get(cm.text) == text) slot.text = cm.text;  // (the same text: its string, shared or not)
        else if (!strings) slot.text = 0xFFFFFFFFu;
        else if (cm.text && own && own->count(cm.text) && !used.count(cm.text)) strings->set(cm.text, text), slot.text = cm.text;  // (the page's own)
        else {
            const uint32_t before = strings->size();
            slot.text = classicStringId(*strings, text);
            if (own && slot.text > before) own->insert(slot.text);
            else if (own) own->erase(slot.text);  // (a string with the same text: shared now, never changed in place)
        }
        used.insert(slot.text);
        slot.flags = cm.flags;
    }
    if (actions) *actions = std::max(acts.size(), conds.size() > out.conditions.size() ? out.actions.size() + 1 : 0);
    for (size_t i = 0; i < acts.size() && i < out.actions.size(); ++i) out.actions[i] = acts[i];
    for (size_t i = 0; i < conds.size() && i < out.conditions.size(); ++i) out.conditions[i] = conds[i];
    return out;
}

bool hasCrigRows(const ClassicTrigger& t) {
    for (int i = 0; i < t.actionCount(); ++i)
        if (t.actions[size_t(i)].type == kClassicCrigType) return true;
    for (int i = 0; i < t.conditionCount(); ++i)
        if (t.conditions[size_t(i)].type == kClassicCrigType) return true;
    return false;
}

// A trigger's Comments of commands as rows (crigCollapse), or the trigger as it is.
ClassicTrigger crigCollapseOne(const ClassicTrigger& t, const StringTable& strings) {
    ClassicTrigger rows = t;
    rows.conditions = {};
    std::vector<ClassicAction> acts;
    std::vector<ClassicCondition> conds;
    for (int i = 0; i < t.conditionCount(); ++i) conds.push_back(t.conditions[size_t(i)]);
    int group = 0;
    for (int i = 0; i < t.actionCount(); ++i) {
        const ClassicAction& a = t.actions[size_t(i)];
        std::vector<std::string> lines;
        bool crlf = true, ok = a.type == kCommentType && a.text && !(a.flags & kDisabledFlag);
        if (ok) {
            const std::string text = strings.get(a.text);
            crlf = text.find("\r\n") != std::string::npos || text.find('\n') == std::string::npos;
            std::string cur;
            for (char ch : text)
                if (ch == '\n') lines.push_back(cur), cur.clear();
                else if (ch != '\r') cur += ch;
            lines.push_back(cur);
            bool command = false;  // (a Comment of text only stays a Comment)
            for (const std::string& l : lines) command = command || parseCrigLine(l).command;
            ok = command;
        }
        if (!ok) {
            acts.push_back(a);
            continue;
        }
        for (size_t k = 0; k < lines.size(); ++k) {
            auto c = std::make_shared<ClassicCrig>(ClassicCrig{lines[k], group, int(k), int(acts.size()), a.text, a.flags, crlf});
            if (parseCrigLine(lines[k]).condition) {
                ClassicCondition row;
                row.type = kClassicCrigType, row.crig.p = c;
                conds.push_back(row);
            } else {
                ClassicAction row;
                row.type = kClassicCrigType, row.depth = a.depth, row.crig.p = c;
                acts.push_back(row);
            }
        }
        ++group;
    }
    if (!group || conds.size() > rows.conditions.size()) return t;
    acts.resize(std::max(acts.size(), size_t(kClassicActions)));  // (more than 64 rows: a mod's lines, fewer Comments)
    rows.actions = std::move(acts);
    for (size_t i = 0; i < conds.size(); ++i) rows.conditions[i] = conds[i];
    return crigExpandOne(rows, strings, nullptr) == t ? rows : t;  // (else: comment mode)
}

}  // namespace

ClassicTriggers crigExpand(const ClassicTriggers& in, StringTable& strings, std::set<uint32_t>* own, ClassicTriggers* reread) {
    ClassicTriggers out = in;
    if (reread) *reread = in;
    for (size_t i = 0; i < out.triggers.size(); ++i) {
        if (!hasCrigRows(out.triggers[i])) continue;
        out.triggers[i] = crigExpandOne(out.triggers[i], strings, &strings, own);
        if (reread) reread->triggers[i] = crigCollapseOne(out.triggers[i], strings);
    }
    return out;
}

bool crigFits(const ClassicTriggers& t, const StringTable& strings) {
    for (const ClassicTrigger& tr : t.triggers) {
        if (!hasCrigRows(tr)) {  // (more than 64 rows: a trigger that had command rows)
            if (tr.actionCount() > kClassicActions) return false;
            continue;
        }
        size_t actions = 0;
        crigExpandOne(tr, strings, nullptr, nullptr, &actions);
        if (actions > size_t(kClassicActions)) return false;
    }
    return true;
}

int crigActionCount(const ClassicTrigger& t) {
    if (!hasCrigRows(t)) return t.actionCount();
    size_t actions = 0;
    crigExpandOne(t, StringTable{}, nullptr, nullptr, &actions);
    return int(actions);
}

ClassicTriggers crigCollapse(const ClassicTriggers& in, const StringTable& strings) {
    ClassicTriggers out = in;
    for (ClassicTrigger& t : out.triggers) t = crigCollapseOne(t, strings);
    return out;
}

namespace {
// The words (their indexes in `w`) that a line's command takes as a location, from word k on; `condition`: the words are
// a condition's with no "condition" before them (the rest of exit_if, wait_until and the like). `positions`: also the
// words that the command takes as a position (a location's name there is its middle).
void crigAreaWords(const std::vector<std::string>& w, size_t k, bool condition, std::vector<size_t>& out, bool positions = false) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    if (!condition && k < w.size() && lower(w[k]) == "condition") condition = true, ++k;
    if (k >= w.size()) return;
    const CrigCommand* command = nullptr;
    for (const CrigCommand& c : crigCommands())
        if ((c.kind == "condition") == condition && std::find(c.names.begin(), c.names.end(), lower(w[k])) != c.names.end()) command = &c;
    if (!command) return;
    ++k;
    for (const CrigArg& a : command->args) {
        if (k >= w.size()) return;
        const size_t at = k++;
        if ((a.kind == "quota" || a.kind == "timequota") && isQuotaOp(w[at]) && k < w.size()) ++k;  // (">= 5": two words)
        if (a.kind == "area" || (positions && a.kind == "position")) out.push_back(at);
    }
    // (a command that reads a condition after it: its locations too)
    if (readsCondition(*command)) crigAreaWords(w, k, true, out, positions);
}
}  // namespace

bool crigLineUsesLocation(const std::string& line, const std::string& name) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    auto unquote = [](const std::string& s) { return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s; };
    if (name.empty() || crigLooksLikeNote(line)) return false;
    const std::vector<std::string> w = crigWords(line);
    std::vector<size_t> at;
    crigAreaWords(w, 0, false, at, true);
    const std::string want = lower(name);
    for (size_t i : at)
        if (lower(unquote(w[i])) == want) return true;
    return false;
}

bool crigLineUsesUnitType(const std::string& line, int unitType) {
    if (unitType < 0 || crigLooksLikeNote(line)) return false;
    const CrigLine l = parseCrigLine(line);
    if (!l.command) return false;
    for (size_t i = 0; i < l.values.size() && i < l.command->args.size(); ++i)
        if ((l.command->args[i].kind == "unit" || l.command->args[i].kind == "units") && l.values[i] == std::to_string(unitType)) return true;
    return false;
}

std::string crigRenameLocation(const std::string& text, const std::string& from, const std::string& to) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    auto unquote = [](const std::string& s) { return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s; };
    // (a name with a quote cannot be written in a line; one with a space or a tab is quoted)
    if (to.empty() || to.find('"') != std::string::npos) return text;
    const std::string old = lower(from), now = to.find_first_of(" \t") != std::string::npos ? "\"" + to + "\"" : to;
    std::string out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = start;
        while (end < text.size() && text[end] != char(10) && text[end] != char(13)) ++end;
        std::string line = text.substr(start, end - start);
        if (!crigLooksLikeNote(line)) {
            // Only the location's words change, in place: the rest of the line keeps its bytes (aliases, spacing).
            const std::vector<std::string> w = crigWords(line);
            const auto spans = crigWordSpans(line);
            std::vector<size_t> areas;
            crigAreaWords(w, 0, false, areas);
            for (size_t n = areas.size(); n-- > 0;)
                if (lower(unquote(w[areas[n]])) == old) line.replace(spans[areas[n]].first, spans[areas[n]].second, now);
        }
        out += line;
        if (end < text.size()) out += text[end];  // (the line's end as it was: CR or LF)
        start = end + 1;
    }
    return out;
}

bool crigHasCommand(const std::string& text) {
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (parseCrigLine(line).command) return true;
        at = end + 1;
    }
    return false;
}

std::string crigLineText(const CrigLine& l) {
    if (!l.command) return l.rest;
    std::string out = (l.condition ? "condition " : "") + l.command->names.front();
    for (const std::string& v : l.values)
        if (!v.empty()) out += " " + v;
    if (!l.rest.empty()) out += " " + l.rest;
    return out;
}

namespace {
// The words of the plugin's enum arguments (generated from Cosmonarchy-GPTP: tools/plugins/cmbw/cmbw_crigs.py).
struct CrigWordRow {
    const char* key;  // "command.argument"
    const char* type;
    const char* words;  // a space between them
};
const CrigWordRow kCrigWords[] = {
#include "cmbw_crig_words.inc"
};
const std::map<std::string, std::vector<std::string>>& crigWordTable() {
    static const std::map<std::string, std::vector<std::string>> table = [] {
        std::map<std::string, std::vector<std::string>> t;
        for (const CrigWordRow& r : kCrigWords) {
            std::vector<std::string>& v = t[r.key];
            std::string w;
            for (const char* p = r.words;; ++p) {
                if (*p == ' ' || !*p) {
                    if (!w.empty()) v.push_back(w);
                    w.clear();
                    if (!*p) break;
                } else {
                    w += *p;
                }
            }
        }
        return t;
    }();
    return table;
}
}  // namespace

const std::vector<std::string>& crigWordChoices(const std::string& command, const std::string& arg) {
    // The plugin's enums (generated); unit_sound's animation also takes "*" (any).
    static const std::vector<std::string> none;
    static const std::vector<std::string> animations = [] {
        auto it = crigWordTable().find("unit_sound.animation");
        std::vector<std::string> v = it == crigWordTable().end() ? std::vector<std::string>{} : it->second;
        v.push_back("*");
        return v;
    }();
    if (command == "unit_sound" && arg == "animation") return animations;
    if (auto it = crigWordTable().find(command + "." + arg); it != crigWordTable().end()) return it->second;
    return none;
}

std::string crigDefaultValue(const std::string& kind) {
    if (kind == "area") return "Anywhere";
    if (kind == "players" || kind == "player") return "1";
    if (kind == "units") return "*";
    if (kind == "unit") return "0";
    if (kind == "quota") return ">= 1";
    if (kind == "timequota") return "<= 1s";  // (within the last second: the mod's own operator for a time)
    if (kind == "equality") return "==";
    if (kind == "time") return "1s";
    if (kind == "value") return "0";
    if (kind == "timevalue") return "10s";
    if (kind == "values") return {};
    if (kind == "amount") return "1";
    if (kind == "amountquota") return ">= 1";
    if (kind == "seconds" || kind == "decimal") return "1";
    if (kind == "bool") return "true";
    if (kind == "text") return "\"text\"";
    if (kind == "position") return "(0 0)";
    if (kind == "number") return "1";
    return "name";
}

// --- The establishing shot ------------------------------------------------------------------------------------------

const std::vector<std::pair<std::string, std::string>>& establishingShotPlaces() {
    static const std::vector<std::pair<std::string, std::string>> places = {
        {"SCREENUPPERLEFT", "Upper left"}, {"SCREENTOP", "Top"},       {"SCREENUPPERRIGHT", "Upper right"},
        {"SCREENLEFT", "Left"},            {"SCREENCENTER", "Center"}, {"SCREENRIGHT", "Right"},
        {"SCREENLOWERLEFT", "Lower left"}, {"SCREENBOTTOM", "Bottom"}, {"SCREENLOWERRIGHT", "Lower right"}};
    return places;
}

EstablishingShot parseEstablishingShot(const std::string& text) {
    EstablishingShot s;
    s.fadeMs = -1;
    EstablishingShot::Page page;
    bool body = false;  // the page's place or text has come (its tags before it are done)
    auto upper = [](std::string t) {
        for (char& c : t) c = char(std::toupper(static_cast<unsigned char>(c)));
        return t;
    };
    auto take = [&](std::string l) {
        while (!l.empty() && (l.back() == '\r' || l.back() == '\n')) l.pop_back();
        if (l.size() >= 3 && l.compare(0, 2, "</") == 0 && l.back() == '>') {
            const std::string inner = l.substr(2, l.size() - 3);
            const size_t sp = inner.find(' ');
            const std::string tag = upper(inner.substr(0, sp)), arg = sp == std::string::npos ? "" : inner.substr(sp + 1);
            if (tag == "FADESPEED") return void(s.fadeMs = std::atoi(arg.c_str()));
            if (tag == "PAGE") {
                while (!page.lines.empty() && page.lines.back().empty()) page.lines.pop_back();  // (the blank lines before it)
                s.pages.push_back(std::move(page)), page = {}, body = false;
                return;
            }
            for (const auto& [p, name] : establishingShotPlaces())
                if (tag == p) {
                    if (body) break;  // (a second place in a page: kept as a line)
                    page.place = p, body = true;
                    return;
                }
            if (!body) {  // (the page's own tags, before its place)
                if (tag == "COMMENT") return void(page.comments.push_back(arg));
                if (tag == "BACKGROUND") return void(page.background = arg);
                if (tag == "FONTCOLOR") return void(page.font = arg);
                if (tag == "DISPLAYTIME") return void(page.displayMs = std::atoi(arg.c_str()));
                return void(page.tags.push_back(l));
            }
        }
        if (!body && l.empty()) return;  // (blank lines between the tags)
        page.lines.push_back(l), body = true;
    };
    std::string line;
    for (char c : text) {
        if (c == '\n') take(line), line.clear();
        else line += c;
    }
    if (!line.empty()) take(line);
    while (!page.lines.empty() && page.lines.back().empty()) page.lines.pop_back();
    if (body || !page.lines.empty()) s.pages.push_back(std::move(page));
    return s;
}

std::string establishingShotText(const EstablishingShot& s) {
    // (as the mod's example: FADESPEED once, then each page's comments, its display time, picture and font, its place,
    // its text and </PAGE>; a blank line between them)
    std::string out;
    auto put = [&](const std::string& l) { out += l + "\r\n"; };
    if (s.fadeMs >= 0) put("</FADESPEED " + std::to_string(s.fadeMs) + ">"), put("");
    for (const EstablishingShot::Page& p : s.pages) {
        for (const std::string& c : p.comments) put("</COMMENT " + c + ">");
        for (const std::string& t : p.tags) put(t);
        if (p.displayMs >= 0) put("</DISPLAYTIME " + std::to_string(p.displayMs) + ">");
        if (!p.background.empty()) put("</BACKGROUND " + p.background + ">");
        if (!p.font.empty()) put("</FONTCOLOR " + p.font + ">");
        put("</" + p.place + ">");
        for (const std::string& l : p.lines) put(l);
        put("</PAGE>");
        if (&p != &s.pages.back()) put("");
    }
    return out;
}

bool decodePcx8(const std::vector<uint8_t>& pcx, int& w, int& h, std::vector<uint8_t>& indexes, std::array<uint8_t, 768>& palette) {
    if (pcx.size() < 128 + 769 || pcx[0] != 10 || pcx[2] != 1 || pcx[3] != 8 || pcx[65] != 1) return false;  // (8-bit, one plane, RLE)
    w = readU16(pcx, 8) - readU16(pcx, 4) + 1, h = readU16(pcx, 10) - readU16(pcx, 6) + 1;
    const int stride = readU16(pcx, 66);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || stride < w) return false;
    const size_t palAt = pcx.size() - 768;
    if (pcx[palAt - 1] != 12) return false;  // (the 256-color palette's mark)
    std::vector<uint8_t> idx(size_t(stride) * size_t(h));
    size_t p = 128, o = 0;
    while (o < idx.size() && p < palAt - 1) {
        uint8_t b = pcx[p++];
        size_t run = 1;
        if ((b & 0xC0) == 0xC0) {
            run = b & 0x3F;
            if (p >= palAt - 1) break;
            b = pcx[p++];
        }
        for (; run && o < idx.size(); --run) idx[o++] = b;
    }
    std::copy(pcx.end() - 768, pcx.end(), palette.begin());
    if (stride != w)
        for (int y = 1; y < h; ++y) std::copy_n(idx.begin() + ptrdiff_t(y) * stride, w, idx.begin() + ptrdiff_t(y) * w);
    idx.resize(size_t(w) * size_t(h));
    indexes = std::move(idx);
    return true;
}

bool decodePcxRgba(const std::vector<uint8_t>& pcx, int& w, int& h, std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> idx;
    std::array<uint8_t, 768> palette;
    if (!decodePcx8(pcx, w, h, idx, palette)) return false;
    rgba.assign(idx.size() * 4, 255);
    for (size_t i = 0; i < idx.size(); ++i) std::copy_n(&palette[size_t(idx[i]) * 3], 3, &rgba[i * 4]);
    return true;
}

namespace {

constexpr std::string_view kShotFontMark = "StarDraft text colors";  // (in the PCX header's unused bytes, from 74)
constexpr int kShotFontSlots = 24;  // (the colors that the game copies from a FONTCOLOR picture: 192 bytes)

// The place of a text code's color among the font's colors, as the mod's exe plugin finds it (get_color_handle); -1: none.
int shotFontSlot(int code) {
    if (code == 1) return 0;  // (the color that a text starts with, SetFontHandle; the code itself goes back to the color before)
    if (code >= 0x02 && code <= 0x08) return code - 2;
    if (code >= 0x0E && code <= 0x11) return code - 7;
    if (code >= 0x15 && code <= 0x1F) return code - 10;
    return -1;
}

}  // namespace

std::vector<uint8_t> establishingShotFont(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& gameFont) {
    int w = 0, h = 0, fw = 0, fh = 0;
    std::vector<uint8_t> px, font;
    std::array<uint8_t, 768> pal, fontPal;
    if (!decodePcx8(picture, w, h, px, pal) || !decodePcx8(gameFont, fw, fh, font, fontPal) || font.size() < size_t(kShotFontSlots) * 8) return {};
    // The nearest color (red, green and blue weighted as the eye sees them). Not 0 and 255: 0 can be drawn as nothing.
    std::map<uint8_t, uint8_t> made;
    auto nearest = [&](uint8_t from) {
        const auto [it, isNew] = made.try_emplace(from, uint8_t(1));
        if (!isNew) return it->second;
        const uint8_t* a = &fontPal[size_t(from) * 3];
        long best = -1;
        for (int i = 1; i < 255; ++i) {
            const uint8_t* b = &pal[size_t(i) * 3];
            const long mean = (long(a[0]) + b[0]) / 2, r = long(a[0]) - b[0], g = long(a[1]) - b[1], bl = long(a[2]) - b[2];
            const long d = ((512 + mean) * r * r >> 8) + 4 * g * g + ((767 - mean) * bl * bl >> 8);
            if (best < 0 || d < best) best = d, it->second = uint8_t(i);
        }
        return it->second;
    };
    const int n = kShotFontSlots * 8;
    std::vector<uint8_t> out(128, 0);
    out[0] = 10, out[1] = 5, out[2] = 1, out[3] = 8;
    out[8] = uint8_t(n - 1), out[12] = 72, out[14] = 72, out[65] = 1, out[66] = uint8_t(n), out[68] = 1;
    std::copy(kShotFontMark.begin(), kShotFontMark.end(), out.begin() + 74);
    for (int i = 0; i < n; ++i) {
        const uint8_t v = nearest(font[size_t(i)]);
        if ((v & 0xC0) == 0xC0) out.push_back(0xC1);
        out.push_back(v);
    }
    out.push_back(12);
    out.insert(out.end(), pal.begin(), pal.end());
    return out;
}

bool isEstablishingShotFont(const std::vector<uint8_t>& file) {
    return file.size() > 128 && file[0] == 10 && std::equal(kShotFontMark.begin(), kShotFontMark.end(), file.begin() + 74);
}

bool establishingShotTextColors(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& font, std::array<int, 32>& colors) {
    int fw = 0, fh = 0;
    std::vector<uint8_t> indexes;
    std::array<uint8_t, 768> fontPal;
    if (picture.size() < 128 + 769 || picture[picture.size() - 769] != 12 || !decodePcx8(font, fw, fh, indexes, fontPal)) return false;
    const uint8_t* pal = picture.data() + picture.size() - 768;
    for (int code = 0; code < 32; ++code) {
        const int slot = shotFontSlot(code);
        const size_t at = size_t(std::max(slot, 0)) * 8 + 1;  // (a color's second index: the letter's face)
        const uint8_t* c = pal + (at < indexes.size() ? size_t(indexes[at]) * 3 : 0);
        colors[size_t(code)] = slot < 0 || at >= indexes.size() ? -1 : c[0] << 16 | c[1] << 8 | c[2];
    }
    return true;
}

std::vector<uint8_t> establishingShotPicture(std::vector<uint8_t> file) {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (decodePcxRgba(file, w, h, rgba)) return file;
    if (!decodePicture(std::string(file.begin(), file.end()), w, h, rgba, 16384)) return {};
    return encodePcx8(rgba, w, h, 1920, 1080, true);
}

std::vector<uint8_t> encodePcx8(const std::vector<uint8_t>& rgba, int width, int height, int outW, int outH, bool bars) {
    if (width <= 0 || height <= 0 || rgba.size() < size_t(width) * size_t(height) * 4 || outW <= 0 || outH <= 0) return {};
    // Where the picture is: all of it, or (bars) the largest box of its shape, in the middle.
    int boxW = outW, boxH = outH;
    if (bars) {
        const double k = std::min(double(outW) / width, double(outH) / height);
        boxW = std::clamp(int(width * k + 0.5), 1, outW), boxH = std::clamp(int(height * k + 0.5), 1, outH);
        if (boxW * 100 >= outW * 99 && boxH * 100 >= outH * 99) boxW = outW, boxH = outH;  // (1366 x 768: no thin lines)
    }
    const int left = (outW - boxW) / 2, top = (outH - boxH) / 2;
    auto part = [&](int sx, int sy, int k) {
        const uint8_t* p = &rgba[(size_t(sy) * size_t(width) + size_t(sx)) * 4];
        return bars ? unsigned(p[k]) * p[3] / 255 : unsigned(p[k]);
    };
    // Each out pixel is the mean of the source pixels that it covers, or (scaled up) between the four nearest ones.
    std::vector<uint8_t> px(size_t(outW) * size_t(outH) * 3);
    const bool up = boxW > width || boxH > height;
    for (int y = 0; y < boxH; ++y)
        for (int x = 0; x < boxW; ++x) {
            uint8_t* out = &px[(size_t(y + top) * size_t(outW) + size_t(x + left)) * 3];
            if (up) {
                const double fx = std::clamp((x + 0.5) * width / boxW - 0.5, 0.0, width - 1.0), fy = std::clamp((y + 0.5) * height / boxH - 0.5, 0.0, height - 1.0);
                const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
                const double ax = fx - x0, ay = fy - y0;
                for (int k = 0; k < 3; ++k)
                    out[k] = uint8_t((part(x0, y0, k) * (1 - ax) + part(x1, y0, k) * ax) * (1 - ay) + (part(x0, y1, k) * (1 - ax) + part(x1, y1, k) * ax) * ay + 0.5);
                continue;
            }
            const int x0 = int(int64_t(x) * width / boxW), x1 = std::max(x0 + 1, int(int64_t(x + 1) * width / boxW));
            const int y0 = int(int64_t(y) * height / boxH), y1 = std::max(y0 + 1, int(int64_t(y + 1) * height / boxH));
            unsigned sum[3] = {}, n = 0;
            for (int sy = y0; sy < y1 && sy < height; ++sy)
                for (int sx = x0; sx < x1 && sx < width; ++sx, ++n)
                    for (int k = 0; k < 3; ++k) sum[k] += part(sx, sy, k);
            for (int k = 0; k < 3; ++k) out[k] = uint8_t(n ? sum[k] / n : 0);
        }
    // Median cut: the colors (5 bits a channel, counted) in boxes; the box with the widest channel (weighted by its
    // pixels) is cut at its median, until 256 boxes; each box's color the mean of its pixels.
    std::vector<uint32_t> count(32768, 0);
    auto key = [&](size_t i) { return (px[i] >> 3) << 10 | (px[i + 1] >> 3) << 5 | (px[i + 2] >> 3); };
    for (size_t i = 0; i < px.size(); i += 3) ++count[key(i)];
    std::vector<uint16_t> colors;
    for (uint16_t c = 0; c < 32768; ++c)
        if (count[c]) colors.push_back(c);
    struct Box {
        size_t from, to;  // colors[from, to)
    };
    std::vector<Box> boxes{{0, colors.size()}};
    auto channel = [](uint16_t c, int k) { return (c >> (10 - 5 * k)) & 31; };
    while (boxes.size() < 256) {
        int best = -1, bestChannel = 0;
        double bestScore = 0;
        for (size_t b = 0; b < boxes.size(); ++b) {
            if (boxes[b].to - boxes[b].from < 2) continue;
            int lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
            uint64_t pixels = 0;
            for (size_t i = boxes[b].from; i < boxes[b].to; ++i) {
                pixels += count[colors[i]];
                for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], channel(colors[i], k)), hi[k] = std::max(hi[k], channel(colors[i], k));
            }
            for (int k = 0; k < 3; ++k)
                if (const double score = double(hi[k] - lo[k]) * std::sqrt(double(pixels)); score > bestScore) bestScore = score, best = int(b), bestChannel = k;
        }
        if (best < 0) break;
        Box& b = boxes[size_t(best)];
        std::sort(colors.begin() + long(b.from), colors.begin() + long(b.to),
                  [&](uint16_t a, uint16_t c) { return channel(a, bestChannel) < channel(c, bestChannel); });
        uint64_t total = 0, half = 0;
        for (size_t i = b.from; i < b.to; ++i) total += count[colors[i]];
        size_t cut = b.from + 1;
        for (size_t i = b.from; i + 1 < b.to; ++i) {
            half += count[colors[i]];
            if (half * 2 >= total) {
                cut = i + 1;
                break;
            }
            cut = i + 2;
        }
        cut = std::min(cut, b.to - 1);
        const Box second{cut, b.to};
        b.to = cut;
        boxes.push_back(second);
    }
    uint8_t palette[768] = {};
    std::vector<uint8_t> boxOf(32768, 0);
    for (size_t b = 0; b < boxes.size(); ++b) {
        uint64_t sum[3] = {}, n = 0;
        for (size_t i = boxes[b].from; i < boxes[b].to; ++i) {
            const uint32_t c = count[colors[i]];
            n += c;
            for (int k = 0; k < 3; ++k) sum[k] += uint64_t(channel(colors[i], k) * 8 + 4) * c;
            boxOf[colors[i]] = uint8_t(b);
        }
        for (int k = 0; k < 3; ++k) palette[b * 3 + size_t(k)] = uint8_t(n ? sum[k] / n : 0);
    }
    // The file: the header, each row run-length coded, then 12 and the palette.
    const int stride = (outW + 1) & ~1;
    std::vector<uint8_t> out(128, 0);
    auto put16 = [&](size_t at, int v) { out[at] = uint8_t(v), out[at + 1] = uint8_t(v >> 8); };
    out[0] = 10, out[1] = 5, out[2] = 1, out[3] = 8;
    put16(8, outW - 1), put16(10, outH - 1), put16(12, 72), put16(14, 72);
    out[65] = 1, put16(66, stride), put16(68, 1);
    for (int y = 0; y < outH; ++y) {
        std::vector<uint8_t> row(size_t(stride), 0);
        for (int x = 0; x < outW; ++x) row[size_t(x)] = boxOf[key((size_t(y) * size_t(outW) + size_t(x)) * 3)];
        for (size_t x = 0; x < row.size();) {
            size_t run = 1;
            while (x + run < row.size() && run < 63 && row[x + run] == row[x]) ++run;
            if (run > 1 || (row[x] & 0xC0) == 0xC0) out.push_back(uint8_t(0xC0 | run));
            out.push_back(row[x]);
            x += run;
        }
    }
    out.push_back(12);
    out.insert(out.end(), palette, palette + 768);
    return out;
}

// The StarCraft 1.16.1 folder of an install (its MPQs and Maps): the install itself in Crown Launcher's layout
// (<launcher>\Cosmonarchy has the mod's mpq folder and the game's MPQs together), else the Starcraft folder beside it
// (the Fraud Launcher's layout: Cosmonarchy\Prerelease or Release, and Cosmonarchy\Starcraft).
fs::path gameFolderOf(const fs::path& install) {
    std::error_code ec;
    if (fs::is_regular_file(childAnyCase(install, "StarCraft.mpq"), ec) || fs::is_regular_file(childAnyCase(install, "BrooDat.mpq"), ec)) return install;
    return childAnyCase(install.parent_path(), "Starcraft");
}

std::wstring registryText(bool user, const wchar_t* key, const wchar_t* value);  // (cmbw_registry.cpp: Windows only)

// Crown Launcher's Cosmonarchy folder (<folder>\mpq: the mod's data; <folder>\Maps\CMBW-Root: its maps and editor
// files): the one the launcher writes in HKCU\Software\The No-Frauds Club\Cosmonarchy, RootPath (kept up to date with
// its Settings > Cosmonarchy folder), else its Data\location.json's ("game_dir", relative to Data or a full path). The
// launcher's folder: where its setup put it (the uninstall entry's InstallLocation), else C:\CrownLauncher (its setup's
// default), under the user's programs or the program folders.
fs::path crownLauncherInstall() {
    std::vector<fs::path> launchers;
#ifdef _WIN32
    if (const std::wstring root = registryText(true, L"Software\\The No-Frauds Club\\Cosmonarchy", L"RootPath"); !root.empty())
        if (fs::path in = installIn(fs::path(root)); !in.empty()) return in;
    if (const std::wstring at = registryText(true, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{dc9d9d84-06ff-4389-b946-8a3857d4fa2a}_is1",
                                             L"InstallLocation");
        !at.empty())
        launchers.push_back(fs::path(at));
    launchers.push_back("C:\\CrownLauncher");
    for (const char* v : {"LOCALAPPDATA", "ProgramFiles", "ProgramFiles(x86)"})
        if (const char* p = std::getenv(v)) {
            launchers.push_back(fs::path(p) / "CrownLauncher");
            if (std::string(v) == "LOCALAPPDATA") launchers.push_back(fs::path(p) / "Programs" / "CrownLauncher");
        }
#endif
    for (const fs::path& l : launchers) {
        fs::path game = l / "Cosmonarchy";
        std::ifstream in(l / "Data" / "location.json", std::ios::binary);
        if (in) {
            const std::string t((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (const size_t k = t.find("\"game_dir\""); k != std::string::npos)
                if (const size_t a = t.find('"', t.find(':', k) + 1); a != std::string::npos)
                    if (const size_t b = t.find('"', a + 1); b != std::string::npos) {
                        std::string dir;
                        for (size_t i = a + 1; i < b; ++i) {  // (JSON: \\ is one backslash)
                            if (t[i] == '\\' && i + 1 < b) ++i;
                            dir += t[i];
                        }
                        const fs::path d = fs::u8path(dir);
                        game = d.is_absolute() ? d : (l / "Data" / d).lexically_normal();
                    }
        }
        if (fs::path found = installIn(game); !found.empty()) return found;
    }
    return {};
}

fs::path gChosenInstall;  // (useInstall)
std::mutex gChosenInstallLock;  // (a worker thread can open the mod's data)

fs::path installIn(const fs::path& folder) {
    std::error_code ec;
    if (folder.empty()) return {};
    if (fs::is_regular_file(looseFile(folder, "mpq\\arr\\units.datex"), ec)) return folder;
    for (const char* channel : {"Prerelease", "Release"})
        if (const fs::path c = childAnyCase(folder, channel); fs::is_regular_file(looseFile(c, "mpq\\arr\\units.datex"), ec)) return c;
    return {};
}

void useInstall(const fs::path& install) {
    std::lock_guard<std::mutex> lock(gChosenInstallLock);
    gChosenInstall = install;
}

fs::path findInstall() {
    {
        std::lock_guard<std::mutex> lock(gChosenInstallLock);
        if (!gChosenInstall.empty()) return gChosenInstall;
    }
    if (fs::path in = crownLauncherInstall(); !in.empty()) return in;  // (Crown Launcher's, the mod's launcher now)
    for (const char* v : {"ProgramFiles(x86)", "ProgramFiles"})
        if (const char* p = std::getenv(v))
            if (fs::path in = installIn(fs::path(p) / "Cosmonarchy"); !in.empty()) return in;
#ifndef _WIN32
    if (const char* home = std::getenv("HOME"))  // (Linux and macOS: Crown Launcher's default, ~/Cosmonarchy)
        if (fs::path in = installIn(fs::path(home) / "Cosmonarchy"); !in.empty()) return in;
#endif
    return {};
}

std::vector<std::array<uint16_t, 4>> learnPieceNeighbors(const GameData& data, const fs::path& mapsFolder) {
    std::set<uint16_t> pieces[8];  // each era's mod terrains' edge and wall pieces (left tiles; a fill beside a fill needs no rule)
    for (int e = 0; e < 8; ++e) {
        Tileset t;
        std::string err;
        if (!t.load(data, uint16_t(e), err)) continue;
        const auto terrains = tileGroupTerrains(t);
        for (const auto& m : t.modTerrains)
            for (size_t i = 0; i + m.gapPieces < m.pieces.size(); ++i)  // (not the gaps' null tiles)
                if (const auto& pc = m.pieces[i]; pc[0] < terrains.size() && terrains[pc[0]][1]) pieces[e].insert(pc[1]);
    }
    std::set<std::array<uint16_t, 4>> seen;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(mapsFolder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path p = it->path();
        if (p.extension() != ".scx" && p.extension() != ".scm") continue;
        Bytes raw;
        std::string err;
        if (!readMapFile(p, raw, err)) continue;
        const Chk chk = Chk::parse(raw);
        const Section* era = chk.find("ERA ");
        if (!era || era->data.size() < 2) continue;
        const uint16_t e = uint16_t((era->data[0] | era->data[1] << 8) & 7);
        const TerrainLayer t = readTerrain(chk);
        auto piece = [&](int x, int y) -> int {
            if (x < 0 || y < 0 || x >= t.width || y >= t.height) return -1;
            const uint16_t v = t.tiles[size_t(y) * t.width + x];
            return pieces[e].count(v) ? v : -1;
        };
        for (int y = 0; y < t.height; ++y)
            for (int x = 0; x + 1 < t.width; x += 2) {
                const int a = piece(x, y);
                if (a < 0) continue;
                if (const int b = piece(x, y + 1); b >= 0) seen.insert({e, uint16_t(a), uint16_t(b), 0});
                if (const int b = piece(x + 2, y + 1); b >= 0) seen.insert({e, uint16_t(a), uint16_t(b), 1});
                if (const int b = piece(x + 2, y - 1); b >= 0) seen.insert({e, uint16_t(a), uint16_t(b), 2});
            }
    }
    return {seen.begin(), seen.end()};
}

bool open(GameData& data, const fs::path& install, std::string& error) {
    std::error_code ec;
    const fs::path loose = childAnyCase(install, "mpq");
    if (!fs::is_regular_file(looseFile(loose, "arr\\units.datex"), ec)) return error = "no Cosmonarchy data in " + install.string(), false;
    const fs::path sc = gameFolderOf(install);
    auto files = mpq::layeredFiles(loose, mpq::gameArchives(sc));
    if (!files) return error = "no StarCraft 1.16.1 MPQs in " + sc.string(), false;
    gLoose = loose;
    data.open(std::move(files), &kLoader);
    return true;
}

bool openGame(GameData& data, const fs::path& install, std::string& error) {
    const fs::path sc = gameFolderOf(install);
    auto files = mpq::layeredFiles({}, mpq::gameArchives(sc));
    if (!files) return error = "no StarCraft 1.16.1 MPQs in " + sc.string(), false;
    data.open(std::move(files));
    return true;
}

size_t gameTileGroups(int era) {
    static std::mutex m;
    static std::map<int, size_t> known;
    std::lock_guard<std::mutex> lock(m);
    if (const auto it = known.find(era & 7); it != known.end()) return it->second;
    size_t n = 0;
    std::error_code ec;
    if (const fs::path install = findInstall(); !install.empty()) {
        const fs::path sc = gameFolderOf(install);
        std::vector<fs::path> mpqs;
        for (const char* f : {"patch_rt.mpq", "BrooDat.mpq", "StarDat.mpq"})
            if (const fs::path g = childAnyCase(sc, f); fs::is_regular_file(g, ec)) mpqs.push_back(g);
        const auto files = mpq::layeredFiles({}, mpqs);  // (no loose folder: the game's files only)
        Bytes cv5;
        std::string err;
        if (files && files->readFile(std::string("TileSet\\") + tilesetName(uint16_t(era & 7)) + ".cv5", cv5, err)) n = cv5.size() / 52;
    }
    return known[era & 7] = n;
}

// --- The mining simulation's units ----------------------------------------------------------------------------------

std::vector<uint8_t> simUnits(const std::vector<uint8_t>& in, const UnitTypes& types) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 36 <= in.size(); i += 36) {
        uint16_t type = uint16_t(in[i + 8] | in[i + 9] << 8);
        if (type < types.size()) {
            const UnitType& t = types[type];
            const uint8_t race = t.groupFlags & (UnitGroup::Zerg | UnitGroup::Terran | UnitGroup::Protoss);
            auto byRace = [&](uint16_t terran, uint16_t zerg, uint16_t protoss) {
                return race == UnitGroup::Zerg ? zerg : race == UnitGroup::Protoss ? protoss : terran;  // (Askosi: as Terran)
            };
            if (t.is(UnitFlag::Worker) && !t.is(UnitFlag::Building)) type = byRace(7, 41, 64);
            else if (t.is(UnitFlag::ResourceDepot) && type != 214) type = byRace(106, 131, 154);  // (not the start location)
            else if (t.is(UnitFlag::ResourceContainer)) {
                if ((t.groupFlags & UnitGroup::Neutral) || !race)
                    type = t.placementWidth <= 64 && t.placementHeight <= 32 ? (type >= 176 && type <= 178 ? type : uint16_t(176)) : uint16_t(188);
                else
                    type = byRace(110, 149, 157);
            } else if (type >= 228)
                continue;
        } else if (type >= 228)
            continue;
        out.insert(out.end(), in.begin() + long(i), in.begin() + long(i) + 36);
        out[out.size() - 28] = uint8_t(type), out[out.size() - 27] = uint8_t(type >> 8);
    }
    return out;
}

void useTerrainOverride(const std::filesystem::path& file) {
    std::lock_guard<std::mutex> lock(gTerrainOverrideLock);
    gTerrainOverride = file;
}
MapSigns mapSigns(const Chk& chk, const Bytes* gameCv5) {
    MapSigns m;
    auto u16 = [](const Bytes& d, size_t at) { return uint16_t(d[at] | d[at + 1] << 8); };
    constexpr uint16_t kGameUnits = 228, kGameSprites = 517;
    {
        const Bytes units = chk.effective("UNIT");  // (36 bytes each, the unit's id at 8)
        for (size_t i = 0; i + 36 <= units.size(); i += 36)
            if (u16(units, i + 8) >= kGameUnits) ++m.modUnits;
    }
    {
        const Bytes thg2 = chk.effective("THG2");  // (10 bytes each: the id at 0, the flags at 8; 0x1000: a sprite)
        for (size_t i = 0; i + 10 <= thg2.size(); i += 10) {
            const bool sprite = (u16(thg2, i + 8) & 0x1000) != 0;
            if (u16(thg2, i) >= (sprite ? kGameSprites : kGameUnits)) ++(sprite ? m.modSprites : m.modUnits);
        }
    }
    const Section* dim = chk.find("DIM ");  // (the map's tiles: the rest of MTXM is not shown)
    if (const Section* era = chk.find("ERA "); era && era->data.size() >= 2)
        if (const size_t groups = gameTileGroups(u16(era->data, 0) & 7))
            if (const Section* mtxm = chk.find("MTXM"); mtxm && dim && dim->data.size() >= 4)
                for (size_t i = 0, n = size_t(u16(dim->data, 0)) * u16(dim->data, 2) * 2; i + 2 <= std::min(mtxm->data.size(), n); i += 2) {
                    const uint16_t tile = u16(mtxm->data, i);
                    if (size_t(tile >> 4) < groups) continue;
                    // (Remastered has it: a megatile at the tile's place in its group, 52 bytes a group, the megatiles at 20)
                    const size_t at = size_t(tile >> 4) * 52 + 20 + size_t(tile & 15) * 2;
                    if (gameCv5 && at + 2 <= gameCv5->size() && u16(*gameCv5, at)) continue;
                    ++m.modTiles;
                }
    const ClassicTriggers t = readClassicTriggers(chk);
    const StringTable strings = StringTable::read(chk);
    for (const ClassicTrigger& tr : t.triggers)
        for (const ClassicAction& a : tr.actions) {
            if (a.type != 47 || !a.text || (a.flags & 2) || a.text > strings.size()) continue;  // (Comments that are on)
            const std::string& text = strings.get(a.text);
            size_t start = 0;
            while (start < text.size()) {
                size_t end = start;
                while (end < text.size() && text[end] != char(10) && text[end] != char(13)) ++end;
                const CrigLine l = parseCrigLine(text.substr(start, end - start));
                start = end + 1;
                if (l.command && l.command->names.front().find('_') != std::string::npos) ++m.crigLines;
            }
        }
    return m;
}

void skipTerrainOverride(bool on) { tSkipOverride = on; }

std::vector<int> datexWidths(const std::string& name) {
    if (name == "units") return kUnitFields;
    if (name == "weapons") return kWeaponFields;
    if (name == "flingy") return kFlingyFields;
    return {};
}
std::vector<std::string> datexLabels(const GameData& data, const std::string& name) { return labelLines(data, name); }

}  // namespace stardraft::cmbw
