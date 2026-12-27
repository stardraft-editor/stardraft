#include "stardraft/campaign_build.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <set>

#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dynamic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/map_file.h"
#include "stardraft/mods/cmbw.h"
#include "stardraft/strings.h"
#include "stardraft/units.h"

#include "text_util.h"

namespace fs = std::filesystem;

namespace stardraft {

namespace {

using text::lower;

constexpr uint8_t kDeathsCondition = 15, kSetDeathsAction = 45, kNextScenarioAction = 41, kExactly = 10, kAtLeast = 0, kAtMost = 1,
                  kCreateUnitAction = 44,
                  kCreateUnitPropsAction = 11, kAllPlayers = 17, kSetTo = 7;
constexpr int kClassicColors = 12;  // the colors of the 1.16.1 game (0-11); 12-21 are Remastered's (CRGB only)

std::string stemOf(const Campaign& c, size_t map) { return text::ofPath(c.mapFile(map).stem()); }
std::string mapLabel(const Campaign& c, size_t map) { return stemOf(c, map); }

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
    if (!fs::is_regular_file(c.mapFile(map), ec)) return error = "Could not open " + mapLabel(c, map) + ". The file does not exist", false;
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

// The same without the game's files, for the flow of the maps: the triggers as they are in the map file.
bool readSourceLight(const Campaign& c, size_t map, Source& out, std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(c.mapFile(map), ec)) return error = "The file does not exist", false;
    Bytes chk;
    if (!readMapChk(c.mapFile(map), chk, error)) return false;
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

std::set<int> campaignValuesIn(const CampaignDecision& dec, const ClassicTrigger& tr) {
    std::set<int> out;
    for (int o = 0; o < int(dec.outcomes.size()); ++o) {
        const auto holds = [&](uint32_t deaths) {
            for (int i = 0; i < tr.conditionCount(); ++i) {
                const ClassicCondition& k = tr.conditions[size_t(i)];
                if (k.type != kDeathsCondition || (k.flags & 2) || k.internal || k.unit != dec.unit || k.player != dec.player) continue;
                if (k.comparison == kExactly ? deaths != k.amount : k.comparison == kAtMost ? deaths > k.amount : deaths < k.amount) return false;
            }
            return true;
        };
        if (holds(uint32_t(o + 1)) || (o == 0 && holds(0))) out.insert(o);
    }
    return out;
}

std::string campaignVariantName(const Campaign& c, const CampaignVariant& v) {
    if (v.map < 0 || size_t(v.map) >= c.maps.size()) return {};
    std::string name = stemOf(c, size_t(v.map));
    for (size_t d = 0; d < v.outcomes.size(); ++d)
        if (v.outcomes[d] >= 0) name += std::string("_") + campaignOutcomeLetter(v.outcomes[d]);
    return name + text::ofPath(c.mapFile(size_t(v.map)).extension());
}

namespace {
// What the build knows of all maps.
struct Plan {
    std::vector<Source> sources;
    std::vector<std::set<int>> reads;
    std::vector<std::vector<int>> carried;
    std::vector<int> setMap;  // the map of each decision (-1: not in the campaign)
    std::vector<std::set<int>> sets;  // the decisions of each map (Campaign::decisionsSetIn) whose counter its triggers change
    std::vector<std::vector<CampaignVariant>> copies;  // the copies of each map that the build writes (planCopies)
};

// What each map reads, sets and carries, from its triggers (Plan::sources).
void planDecisions(const Campaign& c, Plan& p) {
    for (const Source& s : p.sources) p.reads.push_back(readsOf(c, s.triggers));
    for (const CampaignDecision& d : c.decisions) p.setMap.push_back(c.mapIndex(d.map));
    p.sets.assign(c.maps.size(), {});
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (const ClassicTrigger& tr : p.sources[k].triggers.triggers)
            for (int i = 0; i < tr.actionCount(); ++i) {
                const ClassicAction& a = tr.actions[size_t(i)];
                if (a.type != kSetDeathsAction) continue;
                for (size_t d = 0; d < c.decisions.size(); ++d)
                    if (p.setMap[d] == int(k) && c.decisions[d].unit == a.unit && c.decisions[d].player == a.player) p.sets[k].insert(int(d));
            }
    p.carried.assign(c.maps.size(), {});
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (size_t d = 0; d < c.decisions.size(); ++d) {
            if (p.setMap[d] < 0 || p.setMap[d] >= int(k)) continue;
            bool read = false;
            for (size_t j = k; j < c.maps.size(); ++j) read |= p.reads[j].count(int(d)) > 0;
            if (read) p.carried[k].push_back(int(d));
        }
}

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
                return error = "Two maps have the name \"" + stemOf(c, k) + "\". Give each map its own name", false;
    }
    p.sources.resize(c.maps.size());
    for (size_t k = 0; k < c.maps.size(); ++k)
        if (!readSource(data, c, k, p.sources[k], error)) return false;
    for (const CampaignDecision& d : c.decisions)
        if (c.mapIndex(d.map) < 0) return error = "The map of the scenario outcome \"" + d.name + "\" is not in the campaign", false;
    planDecisions(c, p);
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

// Where a Set next scenario text of copy v goes: the copy of the next map. The outcome of a decision that this map sets
// is the text's letter, else the one in `given` (decision -> outcome). An outcome that the next map carries and that
// neither gives stays -1 (in `noLetter`), or one that is set after this map (in `notSet`).
struct Next {
    CampaignVariant to;  // (map -1: the text names no map of the campaign)
    std::vector<int> noLetter, notSet;
    bool whole() const { return to.map >= 0 && noLetter.empty() && notSet.empty(); }
};
Next nextOf(const Campaign& c, const Plan& p, const CampaignVariant& v, const std::string& text, const std::map<int, int>& given) {
    Next n;
    std::string letters;
    const int j = n.to.map = c.nextMap(text, letters);
    n.to.outcomes.assign(c.decisions.size(), -1);
    if (j < 0) return n;
    const std::vector<int> mine = c.decisionsSetIn(v.map);
    for (int d : p.carried[size_t(j)]) {
        const auto at = std::find(mine.begin(), mine.end(), d);
        if (at != mine.end()) {
            const size_t li = size_t(at - mine.begin());
            const auto g = given.find(d);
            const int o = li < letters.size() ? letters[li] - 'A' : g != given.end() ? g->second : -1;
            if (o < 0 || o >= int(c.decisions[size_t(d)].outcomes.size())) n.noLetter.push_back(d);
            else n.to.outcomes[size_t(d)] = o;
        } else if (size_t(d) < v.outcomes.size() && v.outcomes[size_t(d)] >= 0) {
            n.to.outcomes[size_t(d)] = v.outcomes[size_t(d)];
        } else {
            n.notSet.push_back(d);
        }
    }
    return n;
}

// A trigger of copy v with Set next scenario rows, as the build writes it: once, or once for each outcome that its next
// map needs and that the map's triggers set while the game runs. Each of those has a condition on the counter; together
// they hold for every value (0, no outcome set: outcome A), so one of them runs where the source trigger runs.
struct Way {
    ClassicTrigger trigger;
    std::map<int, Next> next;  // (action row -> where it goes)
};
std::vector<Way> waysOf(const Campaign& c, const Plan& p, const CampaignVariant& v, const ClassicTrigger& tr, const StringTable& strings,
                        std::vector<std::string>* errors) {
    std::map<int, int> known;  // the outcomes that this trigger itself sets
    std::set<int> changes;     // the counters that it adds to or subtracts from
    const std::set<int>& sets = p.sets[size_t(v.map)];
    std::vector<int> rows;
    for (int i = 0; i < tr.actionCount(); ++i) {
        const ClassicAction& a = tr.actions[size_t(i)];
        if (a.flags & 2) continue;  // (turned off)
        if (a.type == kNextScenarioAction) rows.push_back(i);
        if (a.type != kSetDeathsAction) continue;
        for (int d : sets) {
            if (c.decisions[size_t(d)].unit != a.unit || c.decisions[size_t(d)].player != a.player) continue;
            if (a.modifier == kSetTo) known[d] = int(a.number) - 1, changes.erase(d);
            else known.erase(d), changes.insert(d);
        }
    }
    std::set<int> open;  // the decisions that only the counter gives
    for (int i : rows)
        for (int d : nextOf(c, p, v, strings.get(tr.actions[size_t(i)].text), known).noLetter) {
            std::string letters;
            c.nextMap(strings.get(tr.actions[size_t(i)].text), letters);
            const std::vector<int> mine = c.decisionsSetIn(v.map);
            const size_t li = size_t(std::find(mine.begin(), mine.end(), d) - mine.begin());
            const bool asked = campaignValuesIn(c.decisions[size_t(d)], tr).size() < c.decisions[size_t(d)].outcomes.size();
            if ((sets.count(d) || asked) && !known.count(d) && li >= letters.size()) open.insert(d);  // (not a wrong letter or a wrong value)
        }
    // (a condition on the counter: only the values with which the trigger runs; one value needs no condition more)
    std::map<int, std::set<int>> allowed;
    for (auto it = open.begin(); it != open.end();) {
        std::set<int> can = campaignValuesIn(c.decisions[size_t(*it)], tr);
        if (can.size() == 1 && !changes.count(*it)) {
            known[*it] = *can.begin(), it = open.erase(it);
            continue;
        }
        if (!can.empty()) allowed[*it] = std::move(can);
        ++it;
    }
    std::vector<Way> out(1);
    out[0].trigger = tr;
    std::vector<std::map<int, int>> given{known};
    for (int d : open) {
        const CampaignDecision& dec = c.decisions[size_t(d)];
        if (errors && changes.count(d))
            addOnce(*errors, "A trigger in " + mapLabel(c, size_t(v.map)) + " adds to or subtracts from the counter of \"" + dec.name +
                                 "\" and goes to the next map. Use two triggers");
        std::vector<Way> more;
        std::vector<std::map<int, int>> moreGiven;
        const int n = int(dec.outcomes.size());
        for (size_t w = 0; w < out.size(); ++w)
            for (int o = 0; o < n; ++o) {
                if (allowed.count(d) && !allowed[d].count(o)) continue;
                Way x = out[w];
                ClassicCondition k = makeClassicCondition(kDeathsCondition);
                k.unit = dec.unit, k.player = dec.player, k.amount = uint32_t(o + 1);
                k.comparison = o == 0 ? kAtMost : o == n - 1 ? kAtLeast : kExactly;
                if (!x.trigger.addCondition(k) && errors)
                    addOnce(*errors, "A trigger in " + mapLabel(c, size_t(v.map)) + " that goes to the next map has too many conditions. The build adds one for \"" + dec.name +
                                         "\", and a trigger has at most 16");
                more.push_back(std::move(x)), moreGiven.push_back(given[w]), moreGiven.back()[d] = o;
            }
        out = std::move(more), given = std::move(moreGiven);
    }
    for (size_t w = 0; w < out.size(); ++w)
        for (int i : rows) out[w].next[i] = nextOf(c, p, v, strings.get(tr.actions[size_t(i)].text), given[w]);
    return out;
}

// The copies that the build writes (Plan::copies): from the first map, each copy that a Set next scenario of a copy goes
// to; then the same from each map that no copy goes to, with all its combinations. False with `error` over the limit.
bool planCopies(const Campaign& c, Plan& p, std::string& error) {
    p.copies.assign(c.maps.size(), {});
    const auto tooMany = [&](size_t k, size_t n) {
        error = mapLabel(c, k) + " needs " + std::to_string(n) + " copies. A map has at most " + std::to_string(Campaign::kMaxVariants) +
                ". Read fewer scenario outcomes in this map or the maps after it";
        return false;
    };
    std::vector<StringTable> strings;
    for (const Source& s : p.sources) strings.push_back(StringTable::read(s.chk));
    for (size_t root = 0; root < c.maps.size(); ++root) {
        if (!p.copies[root].empty()) continue;
        size_t n = 1;
        for (int d : p.carried[root]) n *= c.decisions[size_t(d)].outcomes.size();
        if (n > size_t(Campaign::kMaxVariants)) return tooMany(root, n);
        std::vector<CampaignVariant> open = p.copies[root] = variantsOf(c, p, root);
        while (!open.empty()) {
            const CampaignVariant v = open.back();
            open.pop_back();
            std::vector<Next> nexts;
            for (const ClassicTrigger& tr : p.sources[size_t(v.map)].triggers.triggers)
                for (const Way& w : waysOf(c, p, v, tr, strings[size_t(v.map)], nullptr))
                    for (const auto& [row, next] : w.next)
                        if (next.whole()) nexts.push_back(next);  // (not whole: makeVariant and checkSource say why)
            for (const Next& next : nexts) {
                std::vector<CampaignVariant>& have = p.copies[size_t(next.to.map)];
                if (std::any_of(have.begin(), have.end(), [&](const CampaignVariant& w) { return w.outcomes == next.to.outcomes; })) continue;
                have.push_back(next.to), open.push_back(next.to);
                if (have.size() > 64) return tooMany(size_t(next.to.map), have.size());  // (enough to say so)
            }
        }
    }
    for (size_t k = 0; k < c.maps.size(); ++k) {
        if (p.copies[k].size() > size_t(Campaign::kMaxVariants)) return tooMany(k, p.copies[k].size());
        std::sort(p.copies[k].begin(), p.copies[k].end(), [](const CampaignVariant& a, const CampaignVariant& b) { return a.outcomes < b.outcomes; });
    }
    return true;
}

// Copy v of its map: the scenario with the first trigger and the next map names. Adds the checks of the copy (the
// length of each next map name; Classic: STR). Empty when the copy cannot be made (an error in the report).
Bytes makeVariant(const Campaign& c, const Plan& p, const CampaignVariant& v, CampaignBuildReport& report) {
    const size_t k = size_t(v.map);
    const Source& src = p.sources[k];
    Chk chk = src.chk;
    ClassicTriggers t = src.triggers;
    StringTable strings = StringTable::read(chk);
    const std::string label = campaignVariantName(c, v);
    const StringTable before = strings;
    std::vector<ClassicTrigger> made;
    for (const ClassicTrigger& tr : t.triggers)
        for (Way& way : waysOf(c, p, v, tr, before, &report.errors)) {
            for (const auto& [row, next] : way.next) {
                ClassicAction& a = way.trigger.actions[size_t(row)];
                const std::string text = before.get(a.text);
                if (next.to.map < 0) continue;  // (a check of the source map: the build stops)
                // The copies of the next map that the build writes (a next map name that is not one of them stops the build).
                const auto copies = [&] {
                    std::string out;
                    for (const CampaignVariant& w : p.copies[size_t(next.to.map)]) out += (out.empty() ? "" : ", ") + campaignVariantName(c, w);
                    return out;
                };
                for (int d : next.noLetter)
                    addOnce(report.errors, "In " + label + ", the next map \"" + text + "\" gives no value of \"" + c.decisions[size_t(d)].name +
                                               "\". The build writes only " + copies());
                for (int d : next.notSet)  // (the next map reads a decision that is set after this map)
                    addOnce(report.errors, "In " + label + ", the next map \"" + text + "\" reads \"" + c.decisions[size_t(d)].name +
                                               "\", which is not set before it. The build writes only " + copies());
                const std::string name = next.whole() ? campaignVariantName(c, next.to) : text;  // (not whole: an error above; nothing is written)
                if (name.size() > Campaign::kMaxNextName)
                    addOnce(report.errors, "In " + label + ", the next map name \"" + name + "\" has " + std::to_string(name.size()) +
                                               " bytes. The game reads at most " + std::to_string(Campaign::kMaxNextName) + " bytes");
                if (name != text) a.text = classicStringId(strings, name);
            }
            made.push_back(std::move(way.trigger));
        }
    t.triggers = std::move(made);
    if (!p.carried[k].empty()) t.triggers.insert(t.triggers.begin(), firstTrigger(c, v));
    if (c.target == CampaignTarget::Classic) {
        strings.setExtended(false);
        if (strings.strBytes() > kClassicStrMax) {
            addOnce(report.errors, label + " needs more than 65535 bytes of strings in STR. The 1.16.1 game reads no more. Make the texts shorter");
            return {};
        }
        setMapFormatVersion(chk, MapFormat::Classic);  // (Brood War 206 -> 205, StarCraft 64 -> 63; others stay)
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
    if (eud) addOnce(report.errors, label + " has EUD conditions or actions. The game does not load the next map after an EUD map");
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

// The checks of a map that reads decisions: units of a counter's type die in play, and the outcome changes.
void checkCounterUnits(const Campaign& c, const Plan& p, size_t k, CampaignBuildReport& report) {
    for (int d : p.reads[k]) {
        const CampaignDecision& dec = c.decisions[size_t(d)];
        bool used = false;
        for (const Unit& u : readUnits(p.sources[k].chk)) used |= u.type == dec.unit && u.owner == dec.player;
        for (const ClassicTrigger& tr : p.sources[k].triggers.triggers)
            for (int i = 0; i < tr.actionCount(); ++i) {
                const ClassicAction& a = tr.actions[size_t(i)];
                used |= (a.type == kCreateUnitAction || a.type == kCreateUnitPropsAction) && a.unit == dec.unit;
            }
        if (used)
            addOnce(report.warnings, mapLabel(c, k) + " has units of the counter of \"" + dec.name + "\" (unit " + std::to_string(dec.unit) +
                                         "). A death of one changes the value. Select another unit for the counter");
    }
}

// The checker messages of the whole campaign.
void check(const Campaign& c, const Plan& p, CampaignBuildReport& report) {
    std::vector<std::set<int>> named(c.decisions.size());  // the outcomes that the next map rows give
    std::set<int> reached;                                 // the maps that a next map row of another map goes to
    std::vector<bool> ends;                                // the maps with no next map row
    for (size_t k = 0; k < c.maps.size(); ++k) {
        checkSource(c, p, k, report);
        checkCounterUnits(c, p, k, report);
        bool any = false;
        const StringTable strings = StringTable::read(p.sources[k].chk);
        const std::vector<int> mine = c.decisionsSetIn(int(k));
        for (const ClassicTrigger& tr : p.sources[k].triggers.triggers) {
            std::set<std::string> nexts;  // the next maps of one trigger
            for (int i = 0; i < tr.actionCount(); ++i) {
                const ClassicAction& a = tr.actions[size_t(i)];
                if (a.type == kSetDeathsAction)
                    if (const CampaignDecision* d = c.decisionOf(a.unit, a.player)) {
                        const size_t di = size_t(d - c.decisions.data());
                        if (p.setMap[di] != int(k)) {
                            addOnce(report.warnings, mapLabel(c, k) + " changes the counter of \"" + d->name + "\". The build sets it");
                        } else if (a.modifier != kSetTo) {  // (any outcome)
                            for (int o = 0; o < int(d->outcomes.size()); ++o) named[di].insert(o);
                        } else if (a.number < 1 || a.number > d->outcomes.size()) {
                            addOnce(report.warnings, mapLabel(c, k) + " sets \"" + d->name + "\" to " + std::to_string(a.number) + ". It has the values 1 to " +
                                                         std::to_string(d->outcomes.size()));
                        } else {
                            named[di].insert(int(a.number) - 1);
                        }
                    }
                if (a.type != kNextScenarioAction) continue;
                any = true;
                nexts.insert(strings.get(a.text));
                std::string letters;
                const int j = c.nextMap(strings.get(a.text), letters);
                if (j < 0) continue;
                if (j != int(k)) reached.insert(j);
                for (size_t li = 0; li < letters.size() && li < mine.size(); ++li) named[size_t(mine[li])].insert(letters[li] - 'A');
            }
            if (nexts.size() > 1)
                addOnce(report.warnings, "A trigger in " + mapLabel(c, k) + " has " + std::to_string(nexts.size()) + " next maps. The game goes to the last one");
        }
        ends.push_back(!any);
        if (!any && k + 1 < c.maps.size()) addOnce(report.warnings, mapLabel(c, k) + " has no next map. The campaign stops after it");
    }
    for (size_t k = 1; k < c.maps.size(); ++k)  // (after a map with no next map: that message says it)
        if (!reached.count(int(k)) && !ends[k - 1]) addOnce(report.warnings, "No map goes to " + mapLabel(c, k));
    for (size_t d = 0; d < c.decisions.size(); ++d) {
        bool read = false;
        for (const auto& r : p.reads) read |= r.count(int(d)) > 0;
        if (!read) {
            addOnce(report.warnings, "No map reads the scenario outcome \"" + c.decisions[d].name + "\"");
            continue;
        }
        if (named[d].empty()) {
            addOnce(report.warnings, "No trigger in " + mapLabel(c, size_t(p.setMap[d])) + " sets the scenario outcome \"" + c.decisions[d].name + "\"");
            continue;
        }
        for (int o = 0; o < int(c.decisions[d].outcomes.size()); ++o)
            if (!named[d].count(o))
                addOnce(report.warnings, "No map goes to value \"" + c.decisions[d].outcomes[size_t(o)] + "\" of \"" + c.decisions[d].name + "\"");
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
            return error = "The counter of the scenario outcome \"" + dec.name + "\" is not a unit type and player of the game (unit " +
                           std::to_string(dec.unit) + ", Player " + std::to_string(dec.player + 1) + "). Select a unit of 0 to " +
                           std::to_string(UnitTypes::kCount - 1) + " and a player of 1 to 12",
                   false;
        if (dec.outcomes.size() < 2 || dec.outcomes.size() > size_t(Campaign::kMaxOutcomes))
            return error = "The scenario outcome \"" + dec.name + "\" has " + std::to_string(dec.outcomes.size()) + (dec.outcomes.size() == 1 ? " value" : " values") + ". A scenario outcome has 2 to " +
                           std::to_string(Campaign::kMaxOutcomes),
                   false;
        for (size_t e = 0; e < d; ++e)
            if (c.decisions[e].unit == dec.unit && c.decisions[e].player == dec.player)
                return error = "The scenario outcomes \"" + c.decisions[e].name + "\" and \"" + dec.name + "\" use the same counter. Give each its own counter", false;
    }
    if (!makePlan(data, c, p, error)) return false;
    if (!planCopies(c, p, error)) return false;
    // Each file of the build has its own name: a copy's name must not be another map's ("M2_A.scx" as a map and as
    // copy A of M2), else one file replaces the other and a next map name is not clear.
    // (Also a copy that this build does not write: a next map name can mean it.)
    const auto possible = [&](size_t k) {
        size_t n = 1;
        for (int d : p.carried[k]) n = std::min<size_t>(n * c.decisions[size_t(d)].outcomes.size(), 1000);
        return n < 1000 ? variantsOf(c, p, k) : p.copies[k];
    };
    std::set<std::string> names;
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (const CampaignVariant& v : possible(k)) {
            const std::string name = campaignVariantName(c, v);
            if (!names.insert(lower(text::ofPath(fs::u8path(name).stem()))).second)  // (by the name without its extension, as nextMap)
                return error = "Two files of the build are named \"" + name + "\". Give each map its own name", false;
        }
    return true;
}

// All copies of the campaign with the checks; the scenarios only when `out` is given.
void makeAll(const Campaign& c, const Plan& p, CampaignBuildReport& report, std::vector<std::pair<CampaignVariant, Bytes>>* out) {
    check(c, p, report);
    for (const auto& v : p.copies) report.copies.push_back(int(v.size()));
    for (size_t k = 0; k < c.maps.size(); ++k)
        for (const CampaignVariant& v : p.copies[k]) {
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
                return error = "Select a value of \"" + c.decisions[d].name + "\"", false;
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

// --- Changes of the campaign that also change its maps ---------------------------------------------------------------

CampaignFlow campaignFlow(const Campaign& c) {
    CampaignFlow flow;
    Plan p;
    p.sources.resize(c.maps.size());
    flow.maps.resize(c.maps.size());
    for (size_t k = 0; k < c.maps.size(); ++k) {
        CampaignFlowMap& m = flow.maps[k];
        if (!readSourceLight(c, k, p.sources[k], m.error)) {
            if (m.error.empty()) m.error = "Could not open the map";
            continue;
        }
        uint16_t w = 0, h = 0;
        readDimensions(p.sources[k].chk, w, h);
        m.width = w, m.height = h, m.era = readEra(p.sources[k].chk) & 7;
        const StringTable strings = StringTable::read(p.sources[k].chk);
        const Bytes sprp = p.sources[k].chk.effective("SPRP");
        if (sprp.size() >= 2) m.title = strings.get(uint32_t(sprp[0] | sprp[1] << 8));
    }
    planDecisions(c, p);
    std::vector<StringTable> strings;
    for (const Source& s : p.sources) strings.push_back(StringTable::read(s.chk));
    for (size_t k = 0; k < c.maps.size(); ++k) {
        flow.maps[k].reads.assign(p.reads[k].begin(), p.reads[k].end());
        flow.maps[k].sets.assign(p.sets[k].begin(), p.sets[k].end());
        flow.maps[k].carries = p.carried[k];
    }
    // The ways out of copy v (or, with no values, of its map) to node `target(next)` (-1: not shown).
    const auto linksOf = [&](const CampaignVariant& v, int from, std::vector<CampaignLink>& links, const std::function<int(const Next&)>& target) {
        const size_t k = size_t(v.map);
        for (const ClassicTrigger& tr : p.sources[k].triggers.triggers) {
            if (tr.disabled()) continue;
            for (const Way& w : waysOf(c, p, v, tr, strings[k], nullptr))
                for (const auto& [row, next] : w.next) {
                    if (next.to.map < 0) {
                        const std::string text = strings[k].get(tr.actions[size_t(row)].text);
                        auto& lost = flow.maps[k].lost;
                        if (std::find(lost.begin(), lost.end(), text) == lost.end()) lost.push_back(text);
                        continue;
                    }
                    // The values that this way needs: those of the next copy, of the trigger's own rows and of its conditions.
                    std::vector<std::set<int>> values(c.decisions.size());
                    bool can = true;
                    for (size_t d = 0; d < c.decisions.size(); ++d) {
                        const int n = int(c.decisions[d].outcomes.size());
                        const bool mine = p.setMap[d] == int(k);
                        if (mine && next.to.outcomes[d] >= 0) {
                            values[d] = {next.to.outcomes[d]};
                            continue;
                        }
                        int set = -1;
                        for (int i = 0; mine && i < tr.actionCount(); ++i)
                            if (const ClassicAction& a = tr.actions[size_t(i)];
                                a.type == kSetDeathsAction && !(a.flags & 2) && a.unit == c.decisions[d].unit && a.player == c.decisions[d].player && a.modifier == kSetTo)
                                set = int(a.number) - 1;
                        if (set >= 0 && set < n) values[d] = {set};
                        else if (std::set<int> a = campaignValuesIn(c.decisions[d], tr); int(a.size()) < n) values[d] = std::move(a);
                        const int had = d < v.outcomes.size() ? v.outcomes[d] : -1;
                        if (had >= 0 && !values[d].empty() && !values[d].count(had)) can = false;  // (this copy never goes there)
                        if (had >= 0) values[d].clear();  // (the copy says it)
                    }
                    const int to = can ? target(next) : -1;
                    if (to < 0) continue;
                    const auto same = std::find_if(links.begin(), links.end(), [&](const CampaignLink& l) { return l.from == from && l.to == to; });
                    if (same == links.end()) {
                        links.push_back({from, to, std::move(values)});
                        continue;
                    }
                    for (size_t d = 0; d < values.size(); ++d) {  // (empty: any value)
                        if (values[d].empty() || same->values[d].empty()) same->values[d].clear();
                        else same->values[d].insert(values[d].begin(), values[d].end());
                        if (same->values[d].size() == c.decisions[d].outcomes.size()) same->values[d].clear();
                    }
                }
        }
    };
    for (size_t k = 0; k < c.maps.size(); ++k) {
        CampaignVariant v;
        v.map = int(k), v.outcomes.assign(c.decisions.size(), -1);
        linksOf(v, int(k), flow.links, [](const Next& n) { return n.to.map; });
    }
    if (!planCopies(c, p, flow.error)) return flow;
    for (size_t k = 0; k < c.maps.size(); ++k) {
        flow.maps[k].copies = int(p.copies[k].size());
        flow.copies.insert(flow.copies.end(), p.copies[k].begin(), p.copies[k].end());
    }
    for (size_t i = 0; i < flow.copies.size(); ++i)
        linksOf(flow.copies[i], int(i), flow.copyLinks, [&](const Next& n) {
            for (size_t j = 0; j < flow.copies.size(); ++j)
                if (flow.copies[j].map == n.to.map && flow.copies[j].outcomes == n.to.outcomes) return int(j);
            return -1;
        });
    return flow;
}

std::set<uint16_t> campaignUsedUnits(const Campaign& c) {
    std::set<uint16_t> out;
    for (size_t k = 0; k < c.maps.size(); ++k) {
        Bytes bytes;
        std::string err;
        if (!readMapChk(c.mapFile(k), bytes, err)) continue;
        const Chk chk = Chk::parse(bytes);
        for (const Unit& u : readUnits(chk)) out.insert(u.type);
        for (const ClassicTrigger& t : readClassicTriggers(chk).triggers) {
            const auto params = [&](const ClassicDef* def, uint16_t unit) {
                if (!def) return;
                for (const ClassicParam& p : def->params)
                    if (p.kind == ClassicKind::Unit) out.insert(unit);
            };
            for (int i = 0; i < t.conditionCount(); ++i) params(classicConditionDef(t.conditions[size_t(i)].type), t.conditions[size_t(i)].unit);
            for (int i = 0; i < t.actionCount(); ++i) params(classicActionDef(t.actions[size_t(i)].type), t.actions[size_t(i)].unit);
        }
    }
    return out;
}

namespace {
// The maps whose Set next scenario texts change: `text(k, old text)` gives the new text of a text in map k. The new
// scenarios only; nothing is written.
bool newNextTexts(const Campaign& c, const std::function<std::string(size_t, const std::string&)>& text, std::map<size_t, Bytes>& out, std::string& error) {
    for (size_t k = 0; k < c.maps.size(); ++k) {
        std::error_code ec;
        if (!fs::exists(c.mapFile(k), ec)) continue;  // (a map that is not made yet)
        Bytes bytes;
        std::string err;
        if (!readMapChk(c.mapFile(k), bytes, err)) return error = "Could not open " + mapLabel(c, k) + ". " + err, false;
        Chk chk = Chk::parse(bytes);
        ClassicTriggers t = readClassicTriggers(chk);
        StringTable strings = StringTable::read(chk);
        bool changed = false;
        for (ClassicTrigger& tr : t.triggers)
            for (int i = 0; i < tr.actionCount(); ++i) {
                ClassicAction& a = tr.actions[size_t(i)];
                if (a.type != kNextScenarioAction) continue;
                const std::string old = strings.get(a.text), now = text(k, old);
                if (now != old) a.text = classicStringId(strings, now), changed = true;
            }
        if (!changed) continue;
        strings.write(chk);
        writeClassicTriggers(chk, t);
        out[k] = chk.serialize();
    }
    return true;
}
// Writes those scenarios into their maps (the maps' other files stay as they are).
bool writeScenarios(const Campaign& c, const std::map<size_t, Bytes>& made, std::vector<fs::path>& changed, std::string& error) {
    for (const auto& [k, chk] : made) {
        const fs::path file = c.mapFile(k);
        fs::path temp = file;
        temp += ".tmp";
        std::string err;
        std::error_code ec;
        const bool ok = copyMapWithChk(file, temp, chk, err);
        if (ok) fs::rename(temp, file, ec);
        if (!ok || ec) {
            const std::string why = ok ? ec.message() : err;
            fs::remove(temp, ec);
            return error = "Could not write " + mapLabel(c, k) + ". " + why, false;
        }
        changed.push_back(file);
    }
    return true;
}
}  // namespace

bool renameCampaignMap(Campaign& c, size_t i, const std::string& name, std::vector<fs::path>& changed, std::string& error) {
    if (i >= c.maps.size()) return error = "The map is not in the campaign", false;
    if (name.empty() || name.find_first_of("\\/:*?\"<>|") != std::string::npos || name.back() == '.' || name.back() == ' ' ||
        std::any_of(name.begin(), name.end(), [](char ch) { return static_cast<unsigned char>(ch) < 32; }))
        return error = "\"" + name + "\" has a character that a file name cannot have", false;
    if (name == stemOf(c, i)) return true;
    for (size_t k = 0; k < c.maps.size(); ++k)
        if (k != i && lower(stemOf(c, k)) == lower(name)) return error = "The campaign already has a map \"" + stemOf(c, k) + "\"", false;
    const fs::path from = c.mapFile(i);
    const std::string ext = text::ofPath(from.extension());
    const fs::path to = from.parent_path() / fs::u8path(name + ext);
    std::error_code ec;
    if (!fs::exists(from, ec)) return error = "Could not open " + mapLabel(c, i) + ". The file does not exist", false;
    if (fs::exists(to, ec) && !fs::equivalent(from, to, ec)) return error = "The folder already has a file \"" + name + ext + "\"", false;  // (only the case changes: the same file)
    std::map<size_t, Bytes> made;
    const auto text = [&](size_t, const std::string& old) {
        std::string letters;
        if (c.nextMap(old, letters) != int(i)) return old;
        std::string now = name;
        for (char letter : letters) now += std::string("_") + letter;
        return now + ext;
    };
    if (!newNextTexts(c, text, made, error) || !writeScenarios(c, made, changed, error)) return false;
    fs::rename(from, to, ec);
    if (ec) return error = "Could not rename " + mapLabel(c, i) + ". " + ec.message(), false;
    std::replace(changed.begin(), changed.end(), from, to);
    if (std::find(changed.begin(), changed.end(), to) == changed.end()) changed.push_back(to);
    const fs::path old = c.maps[i];
    c.maps[i] = old.parent_path() / to.filename();
    for (CampaignDecision& d : c.decisions)
        if (d.map == old) d.map = c.maps[i];
    return c.save(error);
}

bool removeCampaignDecision(Campaign& c, size_t i, std::vector<fs::path>& changed, std::string& error) {
    if (i >= c.decisions.size()) return error = "The campaign does not have this scenario outcome", false;
    const int setIn = c.mapIndex(c.decisions[i].map);
    const std::vector<int> mine = c.decisionsSetIn(setIn);
    const size_t place = size_t(std::find(mine.begin(), mine.end(), int(i)) - mine.begin());
    std::map<size_t, Bytes> made;
    const auto text = [&](size_t k, const std::string& old) {
        std::string letters;
        const int j = int(k) == setIn ? c.nextMap(old, letters) : -1;
        if (j < 0 || place >= letters.size()) return old;
        letters.erase(place, 1);
        std::vector<int> outcomes;
        for (char letter : letters) outcomes.push_back(letter - 'A');
        return c.nextMapText(j, outcomes);
    };
    if (setIn >= 0 && (!newNextTexts(c, text, made, error) || !writeScenarios(c, made, changed, error))) return false;
    c.decisions.erase(c.decisions.begin() + long(i));
    return c.save(error);
}

}  // namespace stardraft
