#include "stardraft/mission_map.h"

#include <algorithm>
#include <iterator>
#include <vector>

#include "byteio.h"
#include "stardraft/classic_settings.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/terrain.h"
#include "stardraft/units.h"

namespace stardraft {

namespace {

constexpr int kHybrid = 63;           // the version that both games read
constexpr size_t kOriginalVer = 10;   // (IVER, as in the game's own maps)
constexpr uint8_t kBroodWarEra = 5;   // Desert, Arctic and Twilight are of Brood War

int versionOf(const Chk& chk) {
    const Section* s = chk.find("VER ");
    return s && s->data.size() >= 2 ? readU16(s->data, 0) : -1;
}

// An original section and the one for Brood War: arrays of `rows` values for each entry, the first `count` of `all` entries. `pad`: one byte
// after the first array of the one for Brood War.
struct Pair {
    SectionName original, broodWar;
    size_t count, all;
    std::vector<size_t> widths;  // of each array's values
    bool pad = false;
};
size_t arraysSize(const std::vector<size_t>& widths, size_t entries) {
    size_t n = 0;
    for (const size_t w : widths) n += w * entries;
    return n;
}
const std::vector<Pair>& pairs() {
    static const std::vector<Pair> kPairs = [] {
        // (for each of 12 players: highest, at the start; for all: highest, at the start; for each player: uses those)
        const std::vector<size_t> levels(38, 1);
        return std::vector<Pair>{{"UPGS", "UPGx", size_t(kOriginalUpgrades), size_t(kSettingUpgrades), {1, 2, 2, 2, 2, 2, 2}, true},
                                 {"TECS", "TECx", size_t(kOriginalTechs), size_t(kSettingTechs), {1, 2, 2, 2, 2}},
                                 {"UPGR", "PUPx", size_t(kOriginalUpgrades), size_t(kSettingUpgrades), levels},
                                 {"PTEC", "PTEx", size_t(kOriginalTechs), size_t(kSettingTechs), levels}};
    }();
    return kPairs;
}
constexpr size_t kUnitsPart = size_t(kSettingUnits) * 16;  // UNIS, UNIx: the units, then two arrays of 2 bytes for each weapon

bool original(const Pair& p, const Bytes& from, Bytes& to) {
    if (from.size() < arraysSize(p.widths, p.all) + p.pad) return false;
    size_t at = 0;
    for (size_t k = 0; k < p.widths.size(); ++k) {
        to.insert(to.end(), from.begin() + long(at), from.begin() + long(at + p.count * p.widths[k]));
        at += p.all * p.widths[k] + (!k && p.pad);
    }
    return true;
}

}  // namespace

MissionMapFit missionMapFit(const GameData& game, const Chk& chk, std::string* what) {
    const int version = versionOf(chk);
    const bool sections = std::all_of(pairs().begin(), pairs().end(), [&](const Pair& p) { return chk.has(p.original); }) && chk.has("UNIS") && chk.has("IVER");
    if (version >= 0 && version <= kHybrid && sections) return MissionMapFit::Fits;
    std::vector<std::string> has;
    const auto add = [&](const std::string& name) {
        if (!name.empty() && std::find(has.begin(), has.end(), name) == has.end()) has.push_back(name);
    };
    const int era = readEra(chk) & 7;
    if (era >= kBroodWarEra) add(era == 5 ? "Desert" : era == 6 ? "Arctic" : "Twilight");
    UnitTypes types;
    std::string error;
    if (types.load(game, error)) {
        const auto unit = [&](uint16_t id) {
            if (id < types.size() && (types[id].availability & UnitAvail::BroodWarOnly)) add(types[id].name);
        };
        for (const Unit& u : readUnits(chk)) unit(u.type);
        std::vector<ClassicAiScript> scripts;
        for (const ClassicTrigger& t : readClassicTriggers(chk).triggers) {
            if (t.disabled()) continue;
            for (const ClassicAction& a : t.actions) {
                if (a.flags & 2) continue;
                if (a.type == 44 || a.type == 11) unit(a.unit);  // (Create units, also with properties)
                if (a.type != 15 && a.type != 16) continue;      // (Run AI script, also at a location)
                if (scripts.empty()) scripts = loadClassicAiScripts(game);
                for (const ClassicAiScript& s : scripts)
                    if (s.broodWar && s.id == a.number) add(s.name);
            }
        }
    }
    if (what) {
        what->clear();
        for (size_t k = 0; k < has.size() && k < 3; ++k) *what += (k ? ", " : "") + has[k];
        if (has.size() > 3) *what += ", \xE2\x80\xA6";
    }
    return has.empty() ? MissionMapFit::Converts : MissionMapFit::BroodWar;
}

bool missionMapConvert(Chk& chk, std::string& error) {
    Chk out = chk;
    const int version = versionOf(chk);
    const char* const kDamaged = "The map has no unit, upgrade or technology settings, or damaged ones";
    if (version < 0) return error = "This file is not a map", false;
    // The values that the map has now are the ones of its version. An original section that is there already stays when the Brood War one is not.
    for (const Pair& p : pairs()) {
        const Section* from = chk.find(p.broodWar);
        Bytes to;
        if (from ? !original(p, from->data, to) : !chk.has(p.original)) return error = kDamaged, false;
        if (from && (settingsBroodWar(chk) || !chk.has(p.original))) out.set(p.original, std::move(to));
    }
    if (const Section* from = chk.find("UNIx"); from && (settingsBroodWar(chk) || !chk.has("UNIS"))) {
        const size_t damage = size_t(kSettingWeapons) * 2, kept = size_t(kOriginalWeapons) * 2;
        if (from->data.size() < kUnitsPart + 2 * damage) return error = kDamaged, false;
        const auto at = from->data.begin() + long(kUnitsPart);
        Bytes to(from->data.begin(), at);
        to.insert(to.end(), at, at + long(kept)), to.insert(to.end(), at + long(damage), at + long(damage + kept));
        out.set("UNIS", std::move(to));
    } else if (!from && !chk.has("UNIS")) {
        return error = kDamaged, false;
    }
    if (!out.has("IVER")) out.set("IVER", Bytes{uint8_t(kOriginalVer), 0});
    if (version > kHybrid) out.set("VER ", Bytes{uint8_t(kHybrid), 0});
    if (!setMapFormatStrings(out, MapFormat::Classic)) return error = "The map has too many texts for a StarCraft campaign. Make them shorter.", false;
    return chk = std::move(out), true;
}

bool missionMapStart(Chk& chk, const GameData& game, int race, std::string& error) {
    uint16_t w = 0, h = 0;
    UnitTypes types;
    if (!readDimensions(chk, w, h)) return error = "This file is not a map", false;
    if (!types.load(game, error)) return false;
    constexpr uint16_t kStart = 214;
    Bytes slots(12, 0), races(12, 7);
    slots[0] = 6, slots[11] = 7, races[0] = uint8_t(race), races[11] = 4;  // (6: human; 7: neutral. 7: no race; 4: neutral)
    chk.set("IOWN", slots), chk.set("OWNR", slots), chk.set("SIDE", races);
    std::vector<Unit> units = readUnits(chk);
    Unit start = makeUnit(types[kStart], 0, uint16_t(w * 16), uint16_t(h * 16));
    start.serial = nextSerial(units);
    units.push_back(start), writeUnits(chk, units);
    return true;
}

}  // namespace stardraft
