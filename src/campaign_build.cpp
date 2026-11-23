#include "stardraft/campaign_build.h"

#include <algorithm>
#include <cctype>
#include <set>

#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/map_file.h"
#include "stardraft/strings.h"

namespace fs = std::filesystem;

namespace stardraft {

namespace {

constexpr uint8_t kDeathsCondition = 15, kSetDeathsAction = 45, kNextScenarioAction = 41, kAllPlayers = 17, kSetTo = 7;

std::string utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}
std::string stemOf(const Campaign& c, size_t map) { return utf8(c.mapFile(map).stem()); }
std::string mapLabel(const Campaign& c, size_t map) { return stemOf(c, map); }

// A source map as the build reads it: the flattened scenario and its other files.
struct Source {
    Chk chk;
    std::vector<ArchiveFile> files;
    ClassicTriggers triggers;
};

bool readSource(const GameData& data, const Campaign& c, size_t map, Source& out, std::string& error) {
    Editor ed(data);
    Bytes chk;
    std::string err;
    if (!ed.open(c.mapFile(map), err) || !ed.exportContent(chk, out.files, err)) {
        error = "Could not open " + mapLabel(c, map) + ". " + err;
        return false;
    }
    out.chk = Chk::parse(chk);
    out.triggers = readClassicTriggers(out.chk);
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
        for (size_t j = 0; j < k; ++j) {
            std::string a = stemOf(c, j), b = stemOf(c, k);
            for (char& ch : a) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            for (char& ch : b) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            if (a == b) return error = "Two maps are named \"" + stemOf(c, k) + "\". Give each map its own name", false;
        }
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

bool writeVariant(const Campaign& c, const Plan& p, const CampaignVariant& v, CampaignBuildReport& report, std::string& error) {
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
            if (a.type != kNextScenarioAction || !a.text) continue;
            const std::string text = strings.get(a.text);
            std::string letters;
            const int j = c.nextMap(text, letters);
            if (j < 0) continue;  // (a map outside the campaign: as it is)
            CampaignVariant target;
            target.map = j, target.outcomes.assign(c.decisions.size(), -1);
            for (int d : p.carried[size_t(j)]) {
                const auto at = std::find(mine.begin(), mine.end(), d);
                if (at != mine.end()) {
                    const size_t li = size_t(at - mine.begin());
                    const int o = li < letters.size() ? letters[li] - 'A' : -1;
                    if (o < 0 || o >= int(c.decisions[size_t(d)].outcomes.size())) {
                        report.warnings.push_back(label + ": the next map \"" + text + "\" gives no outcome of \"" + c.decisions[size_t(d)].name + "\"");
                        continue;
                    }
                    target.outcomes[size_t(d)] = o;
                } else if (size_t(d) < v.outcomes.size() && v.outcomes[size_t(d)] >= 0) {
                    target.outcomes[size_t(d)] = v.outcomes[size_t(d)];
                } else {  // (the next map reads a decision that is set after this map)
                    report.warnings.push_back(label + ": the next map \"" + text + "\" reads \"" + c.decisions[size_t(d)].name +
                                              "\", which is not set before it");
                }
            }
            if (std::any_of(p.carried[size_t(j)].begin(), p.carried[size_t(j)].end(), [&](int d) { return target.outcomes[size_t(d)] < 0; }))
                continue;  // (a warning above; the text stays)
            const std::string name = campaignVariantName(c, target);
            if (name != text) a.text = classicStringId(strings, name);
        }
    if (!p.carried[k].empty()) t.triggers.insert(t.triggers.begin(), firstTrigger(c, v));
    strings.write(chk);
    writeClassicTriggers(chk, t);
    std::error_code ec;
    fs::create_directories(c.outputFolder(), ec);
    const fs::path file = c.outputFolder() / fs::u8path(label);
    if (!writeMap(file, chk.serialize(), src.files, error)) return error = "Could not write " + label + ". " + error, false;
    report.written.push_back(file);
    return true;
}

// The checker messages of the whole campaign.
void check(const Campaign& c, const Plan& p, CampaignBuildReport& report) {
    std::vector<std::set<int>> named(c.decisions.size());  // the outcomes that the next map rows give
    for (size_t k = 0; k < c.maps.size(); ++k) {
        bool any = false;
        const StringTable strings = StringTable::read(p.sources[k].chk);
        const std::vector<int> mine = c.decisionsSetIn(int(k));
        for (const ClassicTrigger& tr : p.sources[k].triggers.triggers)
            for (int i = 0; i < tr.actionCount(); ++i) {
                const ClassicAction& a = tr.actions[size_t(i)];
                if (a.type == kSetDeathsAction)
                    if (const CampaignDecision* d = c.decisionOf(a.unit, a.player))
                        report.warnings.push_back(mapLabel(c, k) + " changes the counter of \"" + d->name + "\". The build sets it");
                if (a.type != kNextScenarioAction) continue;
                any = true;
                std::string letters;
                if (c.nextMap(strings.get(a.text), letters) < 0) continue;
                for (size_t li = 0; li < letters.size() && li < mine.size(); ++li) named[size_t(mine[li])].insert(letters[li] - 'A');
            }
        if (!any && k + 1 < c.maps.size()) report.warnings.push_back(mapLabel(c, k) + " has no next map. The campaign stops after it");
    }
    for (size_t d = 0; d < c.decisions.size(); ++d) {
        bool read = false;
        for (const auto& r : p.reads) read |= r.count(int(d)) > 0;
        if (!read) {
            report.warnings.push_back("No map reads the decision \"" + c.decisions[d].name + "\"");
            continue;
        }
        for (int o = 0; o < int(c.decisions[d].outcomes.size()); ++o)
            if (!named[d].count(o))
                report.warnings.push_back("No map goes to outcome \"" + c.decisions[d].outcomes[size_t(o)] + "\" of \"" + c.decisions[d].name + "\"");
    }
}
}  // namespace

bool campaignCarried(const GameData& data, const Campaign& c, std::vector<std::vector<int>>& carried, std::string& error) {
    Plan p;
    if (!makePlan(data, c, p, error)) return false;
    carried = p.carried;
    return true;
}

bool buildCampaign(const GameData& data, const Campaign& c, CampaignBuildReport& report, std::string& error, const CampaignVariant* only) {
    if (c.maps.empty()) return error = "The campaign has no maps", false;
    Plan p;
    if (!makePlan(data, c, p, error)) return false;
    for (size_t k = 0; k < c.maps.size(); ++k) {
        size_t n = 1;
        for (int d : p.carried[k]) n *= c.decisions[size_t(d)].outcomes.size();
        if (n > size_t(Campaign::kMaxVariants))
            return error = mapLabel(c, k) + " needs " + std::to_string(n) + " variants. A map has at most " +
                           std::to_string(Campaign::kMaxVariants) + ". Read fewer decisions in this map or the maps after it",
                   false;
    }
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
        return writeVariant(c, p, v, report, error);
    }
    check(c, p, report);
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (const CampaignVariant& v : variantsOf(c, p, k))
            if (!writeVariant(c, p, v, report, error)) return false;
    return true;
}

}  // namespace stardraft
