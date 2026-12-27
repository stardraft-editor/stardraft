#include "stardraft/campaign_maps.h"

#include <algorithm>
#include <map>
#include <set>

#include "stardraft/campaign_build.h"
#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/locations.h"
#include "stardraft/strings.h"

#include "text_util.h"

namespace fs = std::filesystem;

namespace stardraft {

namespace {

using text::lower;

constexpr uint8_t kVictoryAction = 1, kDefeatAction = 2, kNextScenarioAction = 41, kSetDeathsAction = 45;
constexpr uint8_t kCommandCondition = 2, kDeathsCondition = 15;
constexpr uint8_t kAtLeast = 0, kAtMost = 1, kExactly = 10, kSetTo = 7;
constexpr uint32_t kAllPlayers = 17, kNonAlliedVictory = 26;
constexpr uint16_t kBuildings = 231;

bool on(const ClassicAction& a) { return !(a.flags & 2); }
int findAction(const ClassicTrigger& t, uint8_t type) {  // (the last one: the game goes to that next map)
    for (int i = t.actionCount() - 1; i >= 0; --i)
        if (t.actions[size_t(i)].type == type && on(t.actions[size_t(i)])) return i;
    return -1;
}

// `make` changes a copy of the map; the map then takes the copy's scenario as one undo step.
template <class F>
bool asOneStep(Editor& ed, std::string& error, F make) {
    if (ed.isProtectedMap()) return error = "The map is protected", false;
    Editor work(ed.gameData());
    if (!work.openChk(ed.chk(), error) || !make(work)) return false;
    return ed.takeScenario(work);
}

// The values that a decision can have when a trigger has run: the one that it sets, else those that its conditions let in.
std::set<int> valuesAfter(const ClassicTrigger& t, const CampaignDecision& d) {
    std::set<int> out = campaignValuesIn(d, t);
    for (int i = 0; i < t.actionCount(); ++i)
        if (const ClassicAction& a = t.actions[size_t(i)]; a.type == kSetDeathsAction && on(a) && a.unit == d.unit && a.player == d.player && a.modifier == kSetTo)
            out = {int(a.number) - 1};
    return out;
}

// The trigger with the next map `textId`: its last Set next scenario, or a new action before Victory.
bool setNext(ClassicTrigger& t, uint32_t textId) {
    if (const int i = findAction(t, kNextScenarioAction); i >= 0) return t.actions[size_t(i)].text = textId, true;
    ClassicAction a = makeClassicAction(kNextScenarioAction);
    a.text = textId;
    const int v = findAction(t, kVictoryAction);
    return t.addAction(a, v);
}
}  // namespace

bool campaignPartFromName(const std::string& name, CampaignParts& p) {
    if (name == "settings") return p.settings = true;
    if (name == "unit_names") return p.unitNames = true;
    if (name == "title") return p.title = true;
    if (name == "players") return p.players = true;
    if (name == "switches") return p.switches = true;
    if (name == "locations") return p.locations = true;
    if (name == "terrain") return p.terrain = true;
    return false;
}

bool copyCampaignParts(Editor& to, const Editor& from, const CampaignParts& parts, std::string& error) {
    if (from.isProtectedMap()) return error = "The settings of a protected map cannot be copied", false;
    return asOneStep(to, error, [&](Editor& work) {
        if (parts.terrain && !work.copyTerrain(from.chk(), error)) return false;
        if (parts.settings && !work.copyMapData(from.chk(), error)) return false;
        if (parts.unitNames) {
            const UnitSettings theirs = from.unitSettings();
            UnitSettings ours = work.unitSettings();
            const SettingDefaults* defaults = work.settingDefaults();
            const StringTable strings = from.strings();
            std::vector<std::pair<int, std::string>> names;
            for (size_t i = 0; i < theirs.units.size() && i < ours.units.size(); ++i) {
                const auto& t = theirs.units[i];
                const std::string name = t.useDefault || !t.nameString ? std::string() : strings.get(t.nameString);
                if (name.empty()) continue;
                // (a unit at the game's values keeps them; "use default" would give the game's name too)
                if (auto& u = ours.units[i]; u.useDefault && defaults) u = defaults->units.units[i], u.useDefault = false;
                names.push_back({int(i), name});
            }
            if (!names.empty()) work.setUnitSettings(ours, names);
        }
        if (parts.title) work.setScenarioText(from.scenarioName(), from.scenarioDescription());
        if (parts.players) {
            std::vector<Editor::Player> players;
            std::vector<Editor::Force> forces;
            for (int p = 0; p < 12; ++p) players.push_back(from.player(p));
            for (int f = 0; f < 4; ++f) forces.push_back(from.force(f));
            work.setPlayersAndForces(players, forces);
        }
        if (parts.switches)
            for (int i = 0; i < 256; ++i) work.setSwitchName(i, from.switchName(i));
        if (parts.locations) {
            Chk chk = work.chk();
            const std::vector<Location> theirs = readLocations(from.chk());
            std::vector<Location> ours = readLocations(chk);
            if (ours.size() < theirs.size()) ours.resize(theirs.size());
            StringTable strings = StringTable::read(chk);
            const StringTable names = from.strings();
            for (size_t i = 0; i < theirs.size(); ++i) {
                if (int(i) == kAnywhereLocation) continue;
                ours[i] = theirs[i];
                const std::string name = theirs[i].nameString ? names.get(theirs[i].nameString) : std::string();
                const uint32_t id = name.empty() ? 0 : classicStringId(strings, name);
                if (id > 0xFFFF) return error = "The map has too many strings", false;
                ours[i].nameString = uint16_t(id);
            }
            strings.write(chk);
            writeLocations(chk, ours);
            if (!work.openChk(chk, error)) return false;
        }
        return true;
    });
}

bool linkCampaignMap(Editor& ed, const Campaign& c, int from, int to, int decision, int value, bool& madeVictory, std::string& error) {
    madeVictory = false;
    if (from < 0 || size_t(from) >= c.maps.size() || to < 0 || size_t(to) >= c.maps.size()) return error = "The map is not in the campaign", false;
    if (ed.isProtectedMap()) return error = "The map is protected", false;
    const CampaignDecision* d = nullptr;
    if (decision >= 0) {
        if (size_t(decision) >= c.decisions.size()) return error = "The campaign does not have this scenario outcome", false;
        d = &c.decisions[size_t(decision)];
        if (value < 0 || size_t(value) >= d->outcomes.size()) return error = "The scenario outcome \"" + d->name + "\" does not have this value", false;
        if (const int m = c.mapIndex(d->map); m < 0 || m > from) return error = "The scenario outcome \"" + d->name + "\" is set after this map", false;
    }
    const std::string next = c.nextMapText(to, {});
    if (next.size() > Campaign::kMaxNextName)
        return error = "The next map name \"" + next + "\" has " + std::to_string(next.size()) + " bytes. The game reads at most " + std::to_string(Campaign::kMaxNextName), false;
    ClassicTriggers t = ed.classicTriggers();
    StringTable strings = ed.strings();
    const uint32_t textId = classicStringId(strings, next);

    // The triggers that go to the next map: those with Victory, else those with a next map (not a Defeat trigger's restart).
    const auto ends = [&](const ClassicTrigger& x) { return !x.disabled() && findAction(x, kVictoryAction) >= 0; };
    const auto goes = [&](const ClassicTrigger& x) { return !x.disabled() && findAction(x, kNextScenarioAction) >= 0 && findAction(x, kDefeatAction) < 0; };
    const bool apart = std::any_of(t.triggers.begin(), t.triggers.end(), [&](const ClassicTrigger& x) { return goes(x) && !ends(x); });
    if (std::none_of(t.triggers.begin(), t.triggers.end(), [&](const ClassicTrigger& x) { return apart ? goes(x) : ends(x); })) {
        ClassicTrigger v = ClassicTrigger::make();
        ClassicCondition k = makeClassicCondition(kCommandCondition);
        k.player = kNonAlliedVictory, k.comparison = kAtMost, k.amount = 0, k.unit = kBuildings;
        v.conditions[0] = k;
        v.actions[0] = makeClassicAction(kVictoryAction);
        bool human = false;
        for (int p = 0; p < 8; ++p)
            if (ed.player(p).controller == Editor::Controller::Human) v.players[size_t(p)] = 1, human = true;
        if (!human) v.players[kAllPlayers] = 1;
        t.triggers.push_back(std::move(v));
        madeVictory = true;
    }
    std::vector<ClassicTrigger> made;
    bool any = false, full = false;
    for (ClassicTrigger& x : t.triggers) {
        if (!(apart ? goes(x) : ends(x))) {
            made.push_back(std::move(x));
            continue;
        }
        const std::set<int> can = d ? valuesAfter(x, *d) : std::set<int>();
        if (!d || !can.count(value) || can.size() == 1) {
            if (!d || can.count(value)) any = true, full |= !setNext(x, textId);
            made.push_back(std::move(x));
            continue;
        }
        // One trigger for the value, and the trigger as it is now for the values under it and over it.
        any = true;
        const int last = int(d->outcomes.size()) - 1;
        const auto part = [&](uint8_t comparison, int amount, bool go) {
            ClassicTrigger p = x;
            ClassicCondition k = makeClassicCondition(kDeathsCondition);
            k.unit = d->unit, k.player = d->player, k.comparison = comparison, k.amount = uint32_t(amount);
            full |= !p.addCondition(k);
            if (go) full |= !setNext(p, textId);
            made.push_back(std::move(p));
        };
        if (value == 0) part(kAtMost, 1, true);  // (0: no value set, so value A)
        else part(value == last ? kAtLeast : kExactly, value + 1, true);
        if (*can.begin() < value) part(kAtMost, value, false);
        if (*can.rbegin() > value) part(kAtLeast, value + 2, false);
    }
    if (full) return error = "A trigger that ends the map is full. A trigger has at most 16 conditions and 64 actions", false;
    if (!any) return error = "No trigger that ends the map has this value of \"" + d->name + "\"", false;
    t.triggers = std::move(made);
    ed.setClassicTriggers(t, &strings);
    return true;
}

int unlinkCampaignMap(Editor& ed, const Campaign& c, int, int to) {
    ClassicTriggers t = ed.classicTriggers();
    const StringTable strings = ed.strings();
    int n = 0;
    for (ClassicTrigger& x : t.triggers)
        for (int i = x.actionCount() - 1; i >= 0; --i) {
            std::string letters;
            if (const ClassicAction& a = x.actions[size_t(i)]; a.type == kNextScenarioAction && c.nextMap(strings.get(a.text), letters) == to) x.removeAction(i), ++n;
        }
    if (n) ed.setClassicTriggers(t);
    return n;
}

bool planCampaignMove(const Campaign& c, const CampaignFlow& flow, int map, int from, int to, CampaignMove& plan, std::string& error) {
    const int n = int(c.maps.size());
    plan = {};
    if (map < 0 || map >= n || from >= n || to >= n || from == map || to == map) return error = "The map cannot move there", false;
    std::vector<std::vector<std::pair<int, int>>> ways(size_t(n), std::vector<std::pair<int, int>>{});
    for (const CampaignLink& l : flow.links) {
        auto& w = ways[size_t(l.from)];
        if (std::none_of(w.begin(), w.end(), [&](const auto& x) { return x.first == l.to; })) w.push_back({l.to, l.to});
    }
    int next = -1;
    for (const auto& [old, now] : ways[size_t(map)]) {
        if (old == map) continue;
        if (next >= 0) return error = "The map has more than one next map", false;
        next = old;
    }
    // The map goes out: what led to it leads to its next map.
    for (int k = 0; k < n; ++k)
        for (auto& way : ways[size_t(k)])
            if (k != map && way.second == map) way.second = next;
    // It goes in.
    const bool in = from >= 0 || to >= 0;
    const auto lead = [&](int k) {
        auto& w = ways[size_t(k)];
        for (auto& way : w)
            if (way.second == to) way.second = map;
        if (to < 0 && w.empty()) w.push_back({-1, map});
    };
    if (from >= 0) lead(from);
    else if (from == kCampaignAllBefore)
        for (int k = 0; k < n; ++k)
            if (k != map) lead(k);
    auto& mine = ways[size_t(map)];
    for (auto& way : mine)
        if (in && way.first != map) way.second = to;
    if (next < 0 && to >= 0) mine.push_back({-1, to});
    for (int k = 0; k < n; ++k) {
        CampaignMoveStep step{k, {}};
        for (const auto& way : ways[size_t(k)])
            if (way.first != way.second) step.to.push_back(way);
        if (!step.to.empty()) plan.steps.push_back(std::move(step));
    }
    if (!in) return plan.place = -1, plan.any = !plan.steps.empty(), true;
    const int at = to >= 0 ? to : from + 1;
    plan.place = at > map ? at - 1 : at;
    plan.any = !plan.steps.empty() || plan.place != map;
    return true;
}

bool applyCampaignMoveStep(Editor& ed, const Campaign& c, const CampaignMoveStep& step, std::string& error) {
    return asOneStep(ed, error, [&](Editor& work) {
        ClassicTriggers t = work.classicTriggers();
        StringTable strings = work.strings();
        bool changed = false;
        for (const auto& [old, now] : step.to)
            if (now >= 0 && c.nextMapText(now, {}).size() > Campaign::kMaxNextName)
                return error = "The next map name \"" + c.nextMapText(now, {}) + "\" is too long. The game reads at most " + std::to_string(Campaign::kMaxNextName) + " bytes", false;
        for (ClassicTrigger& x : t.triggers)
            for (int i = x.actionCount() - 1; i >= 0; --i) {
                ClassicAction& a = x.actions[size_t(i)];
                if (a.type != kNextScenarioAction) continue;
                std::string letters;
                const int goes = c.nextMap(strings.get(a.text), letters);
                const auto way = std::find_if(step.to.begin(), step.to.end(), [&](const auto& w) { return w.first >= 0 && w.first == goes; });
                if (way == step.to.end()) continue;
                if (way->second < 0) x.removeAction(i);
                else a.text = classicStringId(strings, c.nextMapText(way->second, {}));
                changed = true;
            }
        if (changed) work.setClassicTriggers(t, &strings);
        bool made = false;
        for (const auto& [old, now] : step.to)
            if (old < 0 && !linkCampaignMap(work, c, step.map, now, -1, -1, made, error)) return false;
        return true;
    });
}

void placeCampaignMap(Campaign& c, int map, int place) {
    const fs::path file = c.maps[size_t(map)];
    c.maps.erase(c.maps.begin() + map);
    c.maps.insert(c.maps.begin() + std::clamp(place, 0, int(c.maps.size())), file);
}

std::string campaignNextName(const Campaign& c, int from) {
    if (from < 0 || size_t(from) >= c.maps.size()) return "Mission 1";
    const fs::path file = c.mapFile(size_t(from));
    const std::string name = text::ofPath(file.stem());
    // The last number in the name ("Mission 1", "02 - The Raid").
    size_t end = name.size();
    while (end > 0 && !(name[end - 1] >= '0' && name[end - 1] <= '9')) --end;
    size_t at = end;
    while (at > 0 && end - at < 6 && name[at - 1] >= '0' && name[at - 1] <= '9') --at;
    const bool first = end == name.size() || at == 0;  // (a number in the middle is part of the words)
    int n = first && end > at ? std::stoi(name.substr(at, end - at)) : 1;
    for (;;) {
        std::string num = std::to_string(++n);
        while (first && num.size() < end - at) num = "0" + num;
        const std::string now = !first || end == at ? name + " " + num : name.substr(0, at) + num + name.substr(end);
        std::error_code ec;
        bool used = false;
        for (const char* ext : {".scx", ".scm"}) used |= fs::exists(file.parent_path() / fs::u8path(now + ext), ec);
        for (size_t k = 0; k < c.maps.size(); ++k) used |= lower(text::ofPath(c.mapFile(k).stem())) == lower(now);
        if (!used) return now;
    }
}

int campaignPlaceAfter(int from, const std::vector<int>& next) {
    int at = from;
    for (int n : next) at = std::max(at, n);
    return at + 1;
}

bool newCampaignMap(Campaign& c, const GameData& data, const Editor& like, int from, const std::string& name, bool copy, const CampaignParts& parts, int at,
                    std::string& error) {
    if (name.empty() || name.find_first_of("\\/:*?\"<>|") != std::string::npos || name.back() == '.' || name.back() == ' ' ||
        std::any_of(name.begin(), name.end(), [](char ch) { return static_cast<unsigned char>(ch) < 32; }))
        return error = "\"" + name + "\" has a character that a file name cannot have", false;
    if (like.isProtectedMap()) return error = "A new map cannot use the settings of a protected map", false;
    for (size_t k = 0; k < c.maps.size(); ++k)
        if (lower(text::ofPath(c.mapFile(k).stem())) == lower(name)) return error = "The campaign already has a map \"" + name + "\"", false;
    const fs::path dir = from >= 0 && size_t(from) < c.maps.size() ? c.mapFile(size_t(from)).parent_path() : c.sourceFolder();
    const fs::path file = dir / fs::u8path(name + ".scx");
    std::error_code ec;
    if (fs::exists(file, ec)) return error = "The folder already has a file \"" + name + ".scx\"", false;

    Editor ed(data);
    if (copy) {
        // (from the file: its sounds come with it)
        if (!ed.open(like.path(), error)) return false;
        ClassicTriggers t = ed.classicTriggers();
        for (ClassicTrigger& x : t.triggers)
            for (int i = x.actionCount() - 1; i >= 0; --i) {
                const ClassicAction& a = x.actions[size_t(i)];
                if (a.type == kNextScenarioAction || (a.type == kSetDeathsAction && c.decisionOf(a.unit, a.player))) x.removeAction(i);
            }
        ed.setClassicTriggers(t);
    } else {
        // (the tileset's plain ground: what badlands' dirt becomes in it)
        const uint16_t era = uint16_t(like.era() & 7);
        const std::vector<uint16_t> ground = Editor::tilesetTerrainMap(0, era, 1);
        if (!ed.newMap(like.width(), like.height(), era, era && ground.size() > 1 ? ground[1] : 1, error)) return false;
        if (parts.any() && !copyCampaignParts(ed, like, parts, error)) return false;
        if (!parts.title) ed.setScenarioText(name, ed.scenarioDescription());
    }
    if (!ed.save(file, error)) return false;
    Campaign now = c;
    if (!now.add(file)) return error = "The map is already in the campaign", false;
    const fs::path added = now.maps.back();
    now.maps.pop_back();
    now.maps.insert(now.maps.begin() + std::clamp(at, 0, int(now.maps.size())), added);
    if (!now.save(error)) return false;
    c = std::move(now);
    return true;
}

}  // namespace stardraft
