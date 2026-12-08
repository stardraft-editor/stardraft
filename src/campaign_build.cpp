#include "stardraft/campaign_build.h"

#include <algorithm>
#include <cctype>
#include <set>

#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dynamic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/map_file.h"
#include "stardraft/mods/cmbw.h"
#include "stardraft/strings.h"
#include "stardraft/units.h"

namespace fs = std::filesystem;

namespace stardraft {

namespace {

constexpr uint8_t kDeathsCondition = 15, kSetDeathsAction = 45, kNextScenarioAction = 41, kAllPlayers = 17, kSetTo = 7;
constexpr size_t kStrMax = 0xFFFF;  // the 1.16.1 game's STR: 16-bit offsets
constexpr int kClassicColors = 12;  // the colors of the 1.16.1 game (0-11); 12-21 are Remastered's (CRGB only)

std::string utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}
std::string stemOf(const Campaign& c, size_t map) { return utf8(c.mapFile(map).stem()); }
std::string mapLabel(const Campaign& c, size_t map) { return stemOf(c, map); }
std::string lower(std::string s) {
    for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// A message once (a check of a map can come from each of its copies).
void addOnce(std::vector<std::string>& to, std::string text) {
    if (std::find(to.begin(), to.end(), text) == to.end()) to.push_back(std::move(text));
}

// A source map as the build reads it: the flattened scenario and its other files.
struct Source {
    Chk chk;
    std::vector<ArchiveFile> files;
    ClassicTriggers triggers;
    bool eudProject = false;  // the map of an EUD project (dynamicTriggersEudProjectMap)
};

bool readSource(const GameData& data, const Campaign& c, size_t map, Source& out, std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(c.mapFile(map), ec)) return error = "Could not open " + mapLabel(c, map) + ". The file is not there", false;
    Editor ed(data);
    Bytes chk;
    std::string err;
    if (!ed.open(c.mapFile(map), err) || !ed.exportContent(chk, out.files, err)) {
        error = "Could not open " + mapLabel(c, map) + ". " + err;
        return false;
    }
    out.chk = Chk::parse(chk);
    out.triggers = readClassicTriggers(out.chk);
    out.eudProject = dynamicTriggersEudProjectMap(c.mapFile(map));
    return true;
}

// The decisions that a map's triggers read (Deaths conditions on a decision's counter).
std::set<int> readsOf(const Campaign& c, const ClassicTriggers& t) {
    std::set<int> out;
    for (const ClassicTrigger& tr : t.triggers)
        for (int i = 0; i < tr.conditionCount(); ++i) {
            const ClassicCondition& k = tr.conditions[size_t(i)];
            if (k.type != kDeathsCondition) continue;
            for (size_t d = 0; d < c.decisions.size(); ++d)
                if (c.decisions[d].unit == k.unit && c.decisions[d].player == k.player) out.insert(int(d));
        }
    return out;
}

ClassicTrigger firstTrigger(const Campaign& c, const CampaignVariant& v) {
    ClassicTrigger t = ClassicTrigger::make();
    t.players[kAllPlayers] = 1;
    int row = 0;
    for (size_t d = 0; d < c.decisions.size(); ++d) {
        if (d >= v.outcomes.size() || v.outcomes[d] < 0) continue;
        ClassicAction a = makeClassicAction(kSetDeathsAction);
        a.unit = c.decisions[d].unit, a.player = c.decisions[d].player, a.modifier = kSetTo, a.number = uint32_t(v.outcomes[d] + 1);
        t.actions[size_t(row++)] = a;
    }
    return t;
}

}  // namespace

std::string campaignVariantName(const Campaign& c, const CampaignVariant& v) {
    if (v.map < 0 || size_t(v.map) >= c.maps.size()) return {};
    std::string name = stemOf(c, size_t(v.map));
    for (size_t d = 0; d < v.outcomes.size(); ++d)
        if (v.outcomes[d] >= 0) name += std::string("_") + campaignOutcomeLetter(v.outcomes[d]);
    return name + utf8(c.mapFile(size_t(v.map)).extension());
}

namespace {
// What the build knows of all maps.
struct Plan {
    std::vector<Source> sources;
    std::vector<std::set<int>> reads;
    std::vector<std::vector<int>> carried;
    std::vector<int> setMap;  // the map of each decision (-1: not in the campaign)
};

bool makePlan(const GameData& data, const Campaign& c, Plan& p, std::string& error) {
    // The copies are named after the maps, and the output folder must not hold the maps: a build never writes over a
    // source map.
    std::error_code ec;
    const fs::path out = fs::weakly_canonical(c.outputFolder(), ec);
    for (size_t k = 0; k < c.maps.size(); ++k) {
        std::error_code e2;
        if (fs::weakly_canonical(c.mapFile(k).parent_path(), e2) == out)
            return error = "The output folder holds " + mapLabel(c, k) + ". Select another output folder", false;
        for (size_t j = 0; j < k; ++j)
            if (lower(stemOf(c, j)) == lower(stemOf(c, k)))
                return error = "Two maps are named \"" + stemOf(c, k) + "\". Give each map its own name", false;
    }
    p.sources.resize(c.maps.size());
    for (size_t k = 0; k < c.maps.size(); ++k) {
        if (!readSource(data, c, k, p.sources[k], error)) return false;
        p.reads.push_back(readsOf(c, p.sources[k].triggers));
    }
    for (const CampaignDecision& d : c.decisions) {
        p.setMap.push_back(c.mapIndex(d.map));
        if (p.setMap.back() < 0) return error = "The map of the decision \"" + d.name + "\" is not in the campaign", false;
    }
    p.carried.assign(c.maps.size(), {});
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (size_t d = 0; d < c.decisions.size(); ++d) {
            if (p.setMap[d] >= int(k)) continue;
            bool read = false;
            for (size_t j = k; j < c.maps.size(); ++j) read |= p.reads[j].count(int(d)) > 0;
            if (read) p.carried[k].push_back(int(d));
        }
    return true;
}

// The copies of map k: each combination of the outcomes of the decisions that it carries.
std::vector<CampaignVariant> variantsOf(const Campaign& c, const Plan& p, size_t k) {
    std::vector<CampaignVariant> out(1);
    out[0].map = int(k), out[0].outcomes.assign(c.decisions.size(), -1);
    for (int d : p.carried[k]) {
        std::vector<CampaignVariant> next;
        for (const CampaignVariant& v : out)
            for (int o = 0; o < int(c.decisions[size_t(d)].outcomes.size()); ++o) {
                CampaignVariant w = v;
                w.outcomes[size_t(d)] = o;
                next.push_back(w);
            }
        out = std::move(next);
    }
    return out;
}

// The Classic target's version: Brood War 206 -> 205, StarCraft 64 -> 63 (the versions of the 1.16.1 game); others stay.
void classicVersion(Chk& chk) {
    const Section* ver = chk.find("VER ");
    if (!ver || ver->data.size() < 2) return;
    const int v = ver->data[0] | (ver->data[1] << 8);
    if (v == 206) chk.set("VER ", Bytes{205, 0});
    else if (v == 64) chk.set("VER ", Bytes{63, 0});
}

// Copy v of its map: the scenario with the first trigger and the next map names. Adds the checks of the copy (the
// length of each next map name; Classic: STR). Empty when the copy cannot be made (an error in the report).
Bytes makeVariant(const Campaign& c, const Plan& p, const CampaignVariant& v, CampaignBuildReport& report) {
    const size_t k = size_t(v.map);
    const Source& src = p.sources[k];
    Chk chk = src.chk;
    ClassicTriggers t = src.triggers;
    StringTable strings = StringTable::read(chk);
    const std::vector<int> mine = c.decisionsSetIn(v.map);
    const std::string label = campaignVariantName(c, v);
    for (ClassicTrigger& tr : t.triggers)
        for (int i = 0; i < tr.actionCount(); ++i) {
            ClassicAction& a = tr.actions[size_t(i)];
            if (a.type != kNextScenarioAction) continue;
            const std::string text = strings.get(a.text);
            std::string letters;
            const int j = c.nextMap(text, letters);
            if (j < 0) continue;  // (a check of the source map: the build stops)
            CampaignVariant target;
            target.map = j, target.outcomes.assign(c.decisions.size(), -1);
            // The copies of map j that the build writes (a next map name that is not one of them stops the build).
            const auto copies = [&] {
                std::string out;
                for (const CampaignVariant& w : variantsOf(c, p, size_t(j))) out += (out.empty() ? "" : ", ") + campaignVariantName(c, w);
                return out;
            };
            for (int d : p.carried[size_t(j)]) {
                const auto at = std::find(mine.begin(), mine.end(), d);
                if (at != mine.end()) {
                    const size_t li = size_t(at - mine.begin());
                    const int o = li < letters.size() ? letters[li] - 'A' : -1;
                    if (o < 0 || o >= int(c.decisions[size_t(d)].outcomes.size())) {
                        addOnce(report.errors, "In " + label + ", the next map \"" + text + "\" gives no outcome of \"" + c.decisions[size_t(d)].name +
                                                   "\". The build writes only " + copies());
                        continue;
                    }
                    target.outcomes[size_t(d)] = o;
                } else if (size_t(d) < v.outcomes.size() && v.outcomes[size_t(d)] >= 0) {
                    target.outcomes[size_t(d)] = v.outcomes[size_t(d)];
                } else {  // (the next map reads a decision that is set after this map)
                    addOnce(report.errors, "In " + label + ", the next map \"" + text + "\" reads \"" + c.decisions[size_t(d)].name +
                                               "\", which is not set before it. The build writes only " + copies());
                }
            }
            const bool whole = std::none_of(p.carried[size_t(j)].begin(), p.carried[size_t(j)].end(),
                                            [&](int d) { return target.outcomes[size_t(d)] < 0; });
            const std::string name = whole ? campaignVariantName(c, target) : text;  // (not whole: an error above; nothing is written)
            if (name.size() > Campaign::kMaxNextName)
                addOnce(report.errors, "In " + label + ", the next map name \"" + name + "\" has " + std::to_string(name.size()) +
                                           " bytes. The game reads at most " + std::to_string(Campaign::kMaxNextName) + " bytes");
            if (name != text) a.text = classicStringId(strings, name);
        }
    if (!p.carried[k].empty()) t.triggers.insert(t.triggers.begin(), firstTrigger(c, v));
    if (c.target == CampaignTarget::Classic) {
        strings.setExtended(false);
        if (strings.strBytes() > kStrMax) {
            addOnce(report.errors, label + " needs more than 65535 bytes of strings in STR. The 1.16.1 game reads no more. Make the texts shorter");
            return {};
        }
        classicVersion(chk);
    }
    strings.write(chk);
    writeClassicTriggers(chk, t);
    return chk.serialize();
}

// The checks of source map k that do not change with its copies (see CampaignBuildReport).
void checkSource(const Campaign& c, const Plan& p, size_t k, CampaignBuildReport& report) {
    const Source& src = p.sources[k];
    const std::string label = mapLabel(c, k);
    const StringTable strings = StringTable::read(src.chk);
    bool eud = false;
    for (const ClassicTrigger& tr : src.triggers.triggers) {
        for (int i = 0; i < tr.conditionCount(); ++i) eud |= classicEud(tr.conditions[size_t(i)]);
        for (int i = 0; i < tr.actionCount(); ++i) {
            const ClassicAction& a = tr.actions[size_t(i)];
            eud |= classicEud(a);
            std::string letters;
            if (a.type == kNextScenarioAction && c.nextMap(strings.get(a.text), letters) < 0)
                addOnce(report.errors, "In " + label + ", the next map \"" + strings.get(a.text) + "\" is not a map of the campaign");
        }
    }
    if (eud) addOnce(report.errors, label + " has EUD conditions or actions. The game does not go on to the next map after an EUD map");
    if (src.eudProject) addOnce(report.errors, label + " is the map of an EUD project. A campaign has classic maps only");
    const cmbw::MapSigns signs = cmbw::mapSigns(src.chk);
    if (signs.modUnits || signs.modSprites || signs.crigLines)  // (not the tiles: Remastered's tiles can look like the mod's)
        addOnce(report.errors, label + " is a Cosmonarchy BW map. A campaign has StarCraft maps only");
    if (c.target != CampaignTarget::Classic) return;
    const Section* colr = src.chk.find("COLR");
    if (const Section* crgb = src.chk.find("CRGB"); crgb && crgb->data.size() >= 32)
        for (int pl = 0; pl < 8; ++pl) {
            const uint8_t kind = crgb->data[24 + size_t(pl)], id = crgb->data[3 * size_t(pl) + 2];
            const std::string who = "Player " + std::to_string(pl + 1) + " in " + label;
            if (kind == 3 && id >= kClassicColors && id < Editor::kColorIds) {
                addOnce(report.errors, who + " has the color " + Editor::colorIdName(id) + ". Only Remastered has this color");
            } else if (kind != 3) {  // (the 1.16.1 game reads COLR only)
                const int shown = colr && colr->data.size() >= 8 ? colr->data[size_t(pl)] : pl;
                addOnce(report.warnings, who + " has a random, chosen or RGB color. The 1.16.1 game shows " +
                                             (shown < kClassicColors ? std::string(Editor::colorIdName(shown)) : "the COLR color"));
            }
        }
    for (const ArchiveFile& f : src.files)
        if (f.data.size() >= 4 && std::equal(f.data.begin(), f.data.begin() + 4, "OggS"))
            addOnce(report.warnings, "The sound " + f.name + " in " + label + " is Ogg Vorbis. The 1.16.1 game plays only WAV sounds");
}

// The checker messages of the whole campaign.
void check(const Campaign& c, const Plan& p, CampaignBuildReport& report) {
    std::vector<std::set<int>> named(c.decisions.size());  // the outcomes that the next map rows give
    for (size_t k = 0; k < c.maps.size(); ++k) {
        checkSource(c, p, k, report);
        bool any = false;
        const StringTable strings = StringTable::read(p.sources[k].chk);
        const std::vector<int> mine = c.decisionsSetIn(int(k));
        for (const ClassicTrigger& tr : p.sources[k].triggers.triggers)
            for (int i = 0; i < tr.actionCount(); ++i) {
                const ClassicAction& a = tr.actions[size_t(i)];
                if (a.type == kSetDeathsAction)
                    if (const CampaignDecision* d = c.decisionOf(a.unit, a.player))
                        addOnce(report.warnings, mapLabel(c, k) + " changes the counter of \"" + d->name + "\". The build sets it");
                if (a.type != kNextScenarioAction) continue;
                any = true;
                std::string letters;
                if (c.nextMap(strings.get(a.text), letters) < 0) continue;
                for (size_t li = 0; li < letters.size() && li < mine.size(); ++li) named[size_t(mine[li])].insert(letters[li] - 'A');
            }
        if (!any && k + 1 < c.maps.size()) addOnce(report.warnings, mapLabel(c, k) + " has no next map. The campaign stops after it");
    }
    for (size_t d = 0; d < c.decisions.size(); ++d) {
        bool read = false;
        for (const auto& r : p.reads) read |= r.count(int(d)) > 0;
        if (!read) {
            addOnce(report.warnings, "No map reads the decision \"" + c.decisions[d].name + "\"");
            continue;
        }
        for (int o = 0; o < int(c.decisions[d].outcomes.size()); ++o)
            if (!named[d].count(o))
                addOnce(report.warnings, "No map goes to outcome \"" + c.decisions[d].outcomes[size_t(o)] + "\" of \"" + c.decisions[d].name + "\"");
    }
}

// The plan and the limit of copies: false with `error` when the build cannot start.
bool prepare(const GameData& data, const Campaign& c, Plan& p, std::string& error) {
    if (c.maps.empty()) return error = "The campaign has no maps", false;
    // (a campaign.json from another program or edited by hand: addDecision does not let these in)
    for (size_t d = 0; d < c.decisions.size(); ++d) {
        const CampaignDecision& dec = c.decisions[d];
        // (the first trigger writes the counter: a unit or a player past the game's would be an EUD write)
        if (dec.unit >= UnitTypes::kCount || dec.player > 11)
            return error = "The counter of the decision \"" + dec.name + "\" is not a unit type and player of the game (unit " +
                           std::to_string(dec.unit) + ", Player " + std::to_string(dec.player + 1) + "). Select a unit of 0 to " +
                           std::to_string(UnitTypes::kCount - 1) + " and a player of 1 to 12",
                   false;
        if (dec.outcomes.size() < 2 || dec.outcomes.size() > size_t(Campaign::kMaxOutcomes))
            return error = "The decision \"" + dec.name + "\" has " + std::to_string(dec.outcomes.size()) + (dec.outcomes.size() == 1 ? " outcome" : " outcomes") + ". A decision has 2 to " +
                           std::to_string(Campaign::kMaxOutcomes),
                   false;
        for (size_t e = 0; e < d; ++e)
            if (c.decisions[e].unit == dec.unit && c.decisions[e].player == dec.player)
                return error = "The decisions \"" + c.decisions[e].name + "\" and \"" + dec.name + "\" use the same counter. Give each its own counter", false;
    }
    if (!makePlan(data, c, p, error)) return false;
    for (size_t k = 0; k < c.maps.size(); ++k) {
        size_t n = 1;
        for (int d : p.carried[k]) n *= c.decisions[size_t(d)].outcomes.size();
        if (n > size_t(Campaign::kMaxVariants))
            return error = mapLabel(c, k) + " needs " + std::to_string(n) + " copies. A map has at most " +
                           std::to_string(Campaign::kMaxVariants) + ". Read fewer decisions in this map or the maps after it",
                   false;
    }
    // Each file of the build has its own name: a copy's name must not be another map's ("M2_A.scx" as a map and as
    // copy A of M2), else one file replaces the other and a next map name is not clear.
    std::set<std::string> names;
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (const CampaignVariant& v : variantsOf(c, p, k)) {
            const std::string name = campaignVariantName(c, v);
            if (!names.insert(lower(utf8(fs::u8path(name).stem()))).second)  // (by the name without its extension, as nextMap)
                return error = "Two files of the build are named \"" + name + "\". Give each map its own name", false;
        }
    return true;
}

// All copies of the campaign with the checks; the scenarios only when `out` is given.
void makeAll(const Campaign& c, const Plan& p, CampaignBuildReport& report, std::vector<std::pair<CampaignVariant, Bytes>>* out) {
    check(c, p, report);
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (const CampaignVariant& v : variantsOf(c, p, k)) {
            Bytes chk = makeVariant(c, p, v, report);
            if (out) out->emplace_back(v, std::move(chk));
        }
}

std::string stopsText(size_t n) {
    return n == 1 ? "1 problem stops the build" : std::to_string(n) + " problems stop the build";
}
}  // namespace

bool campaignCarried(const GameData& data, const Campaign& c, std::vector<std::vector<int>>& carried, std::string& error) {
    Plan p;
    if (!makePlan(data, c, p, error)) return false;
    carried = p.carried;
    return true;
}

bool checkCampaign(const GameData& data, const Campaign& c, CampaignBuildReport& report, std::string& error) {
    Plan p;
    if (!prepare(data, c, p, error)) return false;
    makeAll(c, p, report, nullptr);
    return true;
}

bool buildCampaign(const GameData& data, const Campaign& c, CampaignBuildReport& report, std::string& error, const CampaignVariant* only) {
    Plan p;
    if (!prepare(data, c, p, error)) return false;
    std::vector<std::pair<CampaignVariant, Bytes>> made;
    if (only) {
        if (only->map < 0 || size_t(only->map) >= c.maps.size()) return error = "The map is not in the campaign", false;
        CampaignVariant v = *only;
        v.outcomes.resize(c.decisions.size(), -1);
        const auto& car = p.carried[size_t(v.map)];
        for (size_t d = 0; d < v.outcomes.size(); ++d) {
            const bool carried = std::find(car.begin(), car.end(), int(d)) != car.end();
            if (!carried) v.outcomes[d] = -1;
            else if (v.outcomes[d] < 0 || v.outcomes[d] >= int(c.decisions[d].outcomes.size()))
                return error = "Select an outcome of \"" + c.decisions[d].name + "\"", false;
        }
        checkSource(c, p, size_t(v.map), report);
        Bytes chk = makeVariant(c, p, v, report);
        made.emplace_back(v, std::move(chk));
    } else {
        makeAll(c, p, report, &made);
    }
    if (!report.errors.empty()) return error = stopsText(report.errors.size()), false;
    std::error_code ec;
    fs::create_directories(c.outputFolder(), ec);
    for (const auto& [v, chk] : made) {
        const std::string label = campaignVariantName(c, v);
        const fs::path file = c.outputFolder() / fs::u8path(label);
        if (!writeMap(file, chk, p.sources[size_t(v.map)].files, error)) return error = "Could not write " + label + ". " + error, false;
        report.written.push_back(file);
    }
    return true;
}

}  // namespace stardraft
