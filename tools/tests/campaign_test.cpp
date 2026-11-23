// Campaign outcomes (docs/dev/campaign-outcomes.md): the campaign file with its folders and decisions, and the build of
// a campaign of three maps: one copy of a map for each outcome that it reads, the first trigger of each copy, and each
// Set next scenario pointed at the correct copy.
//
// usage: campaign_test <install> <empty scratch folder>

#include <cstdio>
#include <filesystem>
#include <string>

#include "stardraft/campaign.h"
#include "stardraft/campaign_build.h"
#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/strings.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int gFailed = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++gFailed;
}

namespace {

constexpr uint8_t kDeaths = 15, kSetDeaths = 45, kNextScenario = 41, kVictory = 1, kDisplayText = 9;

// A trigger for Player 1 with these conditions and actions.
ClassicTrigger trigger(std::vector<ClassicCondition> conds, std::vector<ClassicAction> acts) {
    ClassicTrigger t;
    for (size_t i = 0; i < conds.size(); ++i) t.conditions[i] = conds[i];
    for (size_t i = 0; i < acts.size(); ++i) t.actions[i] = acts[i];
    t.players[0] = 1;
    return t;
}
ClassicAction nextMap(StringTable& s, const std::string& text) {
    ClassicAction a = makeClassicAction(kNextScenario);
    a.text = classicStringId(s, text);
    return a;
}
ClassicAction say(StringTable& s, const std::string& text) {
    ClassicAction a = makeClassicAction(kDisplayText);
    a.text = classicStringId(s, text);
    return a;
}
ClassicCondition outcomeIs(const CampaignDecision& d, int value) {
    ClassicCondition c = makeClassicCondition(kDeaths);
    c.unit = d.unit, c.player = d.player, c.comparison = 10, c.amount = uint32_t(value);
    return c;
}

// A new map with these triggers, saved at `file`.
bool makeMap(const GameData& data, const fs::path& file, const std::function<std::vector<ClassicTrigger>(StringTable&)>& make) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) return std::printf("new map: %s\n", err.c_str()), false;
    StringTable strings = ed.strings();
    ClassicTriggers t;
    t.triggers = make(strings);
    ed.setClassicTriggers(t, &strings);
    if (!ed.save(file, err)) return std::printf("save: %s\n", err.c_str()), false;
    return true;
}

struct Built {
    ClassicTriggers triggers;
    StringTable strings;
    bool ok = false;
};
Built readBuilt(const fs::path& file) {
    Built b;
    Bytes bytes;
    std::string err;
    if (!readMapChk(file, bytes, err)) return b;
    const Chk chk = Chk::parse(bytes);
    b.triggers = readClassicTriggers(chk), b.strings = StringTable::read(chk), b.ok = true;
    return b;
}
// The texts of the Set next scenario actions of a built map, in order.
std::vector<std::string> nextTexts(const Built& b) {
    std::vector<std::string> out;
    for (const ClassicTrigger& t : b.triggers.triggers)
        for (int i = 0; i < t.actionCount(); ++i)
            if (t.actions[size_t(i)].type == kNextScenario) out.push_back(b.strings.get(t.actions[size_t(i)].text));
    return out;
}
// The first trigger sets each counter to its value: (unit, player, value) in order.
bool firstSets(const Built& b, const std::vector<std::array<uint32_t, 3>>& want) {
    if (b.triggers.triggers.empty()) return false;
    const ClassicTrigger& t = b.triggers.triggers[0];
    if (!t.players[17] || t.conditions[0].type != 22 || t.actionCount() != int(want.size())) return false;
    for (size_t i = 0; i < want.size(); ++i) {
        const ClassicAction& a = t.actions[i];
        if (a.type != kSetDeaths || a.unit != want[i][0] || a.player != want[i][1] || a.modifier != 7 || a.number != want[i][2]) return false;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "usage: campaign_test <install> <empty scratch folder>\n"), 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string err;
    GameData data;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
    const fs::path dir = fs::path(argv[2]) / "Outcomes";
    std::error_code ec;

    // The campaign file: its folders and its decisions.
    Campaign c;
    check(c.create(dir, "Outcomes", err) && fs::is_directory(dir / "source") && fs::is_directory(dir / "output"),
          "a new campaign has its source and output folders");
    const fs::path m1 = dir / "source" / "Mission 1.scx", m2 = dir / "source" / "Mission 2.scx", m3 = dir / "source" / "Mission 3.scx";
    check(c.add(m1) && c.add(m2) && c.add(m3), "three maps in the source folder");
    check(c.addDecision("Weapon", m1, {"Battlecruiser", "Nuke"}, err) && c.decisions[0].unit == 181 && c.decisions[0].player == 7,
          "a decision: its counter is Cantina of Player 8");
    check(c.addDecision("Ally", m2, {"Raynor", "Fenix", "Kerrigan"}, err) && c.decisions[1].unit == 91, "a second decision: the next free unit (Unused)");
    check(!c.addDecision("Weapon", m1, {"A", "B"}, err) && !c.addDecision("One", m1, {"A"}, err), "a name in use or one outcome: no decision");
    check(c.save(err), "saved");
    Campaign back;
    check(back.load(dir, err) && back.decisions.size() == 2 && back.decisions[1].outcomes.size() == 3 && back.decisions[1].unit == 91 &&
              back.decisions[1].map == fs::path("source/Mission 2.scx") && back.source == fs::path("source"),
          "read again: the folders and the decisions");
    std::string letters;
    check(c.nextMap("Mission 2_B.scx", letters) == 1 && letters == "B" && c.nextMap("mission 3_A_C.SCX", letters) == 2 && letters == "AC" &&
              c.nextMap("Other.scx", letters) == -1,
          "a Set next scenario text: the map and the outcome letters");

    // The maps. Mission 1 sets Weapon (two Next map rows). Mission 2 reads Weapon and sets Ally. Mission 3 reads both.
    const CampaignDecision weapon = c.decisions[0], ally = c.decisions[1];
    check(makeMap(data, m1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "Mission 2_A.scx"), makeClassicAction(kVictory)}),
                                                 trigger({makeClassicCondition(22)}, {nextMap(s, "Mission 2_B.scx"), makeClassicAction(kVictory)})};
          }) &&
              makeMap(data, m2, [&](StringTable& s) {
                  return std::vector<ClassicTrigger>{trigger({outcomeIs(weapon, 2)}, {say(s, "Nukes ready")}),
                                                     trigger({makeClassicCondition(22)}, {nextMap(s, "Mission 3_A.scx")}),
                                                     trigger({makeClassicCondition(22)}, {nextMap(s, "Mission 3_C.scx")})};
              }) &&
              makeMap(data, m3, [&](StringTable& s) {
                  return std::vector<ClassicTrigger>{trigger({outcomeIs(weapon, 1), outcomeIs(ally, 3)}, {say(s, "Kerrigan and a Battlecruiser")})};
              }),
          "three source maps");

    CampaignBuildReport report;
    err.clear();
    check(buildCampaign(data, c, report, err), "the campaign builds");
    if (!err.empty()) std::printf("  (%s)\n", err.c_str());
    std::vector<std::string> names;
    for (const fs::path& f : report.written) names.push_back(f.filename().string());
    const std::vector<std::string> want = {"Mission 1.scx", "Mission 2_A.scx", "Mission 2_B.scx", "Mission 3_A_A.scx", "Mission 3_A_B.scx",
                                           "Mission 3_A_C.scx", "Mission 3_B_A.scx", "Mission 3_B_B.scx", "Mission 3_B_C.scx"};
    check(names == want, "the files: Mission 1, 2 copies of Mission 2 (Weapon), 6 of Mission 3 (Weapon and Ally)");
    for (const std::string& n : names) std::printf("      %s\n", n.c_str());
    for (const std::string& w : report.warnings) std::printf("      warning: %s\n", w.c_str());
    check(std::find(report.warnings.begin(), report.warnings.end(), "No map goes to outcome \"Fenix\" of \"Ally\"") != report.warnings.end() &&
              report.warnings.size() == 1,
          "one warning: no Next map row goes to Fenix");

    const Built b1 = readBuilt(dir / "output" / "Mission 1.scx");
    check(b1.ok && nextTexts(b1) == std::vector<std::string>{"Mission 2_A.scx", "Mission 2_B.scx"} && b1.triggers.triggers.size() == 2,
          "Mission 1: no first trigger, the Next map rows as they are");
    const Built b2 = readBuilt(dir / "output" / "Mission 2_B.scx");
    check(b2.ok && firstSets(b2, {{181, 7, 2}}), "Mission 2_B: the first trigger sets Weapon's counter to 2 (Nuke)");
    check(nextTexts(b2) == std::vector<std::string>{"Mission 3_B_A.scx", "Mission 3_B_C.scx"}, "Mission 2_B: the Next map rows carry Nuke on");
    const Built b2a = readBuilt(dir / "output" / "Mission 2_A.scx");
    check(b2a.ok && firstSets(b2a, {{181, 7, 1}}) && nextTexts(b2a) == std::vector<std::string>{"Mission 3_A_A.scx", "Mission 3_A_C.scx"},
          "Mission 2_A: counter 1, the Next map rows carry Battlecruiser on");
    const Built b3 = readBuilt(dir / "output" / "Mission 3_A_C.scx");
    check(b3.ok && firstSets(b3, {{181, 7, 1}, {91, 7, 3}}) && b3.triggers.triggers.size() == 2, "Mission 3_A_C: the first trigger sets both counters");
    Bytes src;
    check(readMapChk(m2, src, err) && readClassicTriggers(Chk::parse(src)).triggers.size() == 3, "the source map does not change");

    // One copy only.
    fs::remove(dir / "output" / "Mission 2_B.scx", ec);
    CampaignBuildReport one;
    CampaignVariant v;
    v.map = 1, v.outcomes = {1, -1};
    check(buildCampaign(data, c, one, err, &v) && one.written.size() == 1 && one.written[0].filename() == "Mission 2_B.scx" &&
              fs::exists(dir / "output" / "Mission 2_B.scx"),
          "one copy: Mission 2_B only");

    // A build never writes over a source map; the next map rows read lowercase letters.
    Campaign same = c;
    same.output = "source";
    CampaignBuildReport none;
    check(!buildCampaign(data, same, none, err) && none.written.empty() && err.find("output folder holds") != std::string::npos,
          "the output folder is the source folder: no build");
    check(c.nextMap("mission 2_b.scx", letters) == 1 && letters == "B", "a lowercase outcome letter reads");

    // The limit: a third decision with 3 outcomes makes Mission 3 need 18 copies.
    Campaign big = c;
    check(big.addDecision("Base", m2, {"North", "South", "East"}, err), "a third decision");
    makeMap(data, m3, [&](StringTable& s) {
        ClassicCondition baseCond = outcomeIs(big.decisions[2], 1);
        return std::vector<ClassicTrigger>{trigger({outcomeIs(weapon, 1), outcomeIs(ally, 3), baseCond}, {say(s, "x")})};
    });
    CampaignBuildReport over;
    check(!buildCampaign(data, big, over, err) && err.find("needs 18 variants") != std::string::npos, "more than 8 copies of a map: the build stops");
    std::printf("      (%s)\n", err.c_str());

    std::printf("%s: %d failed\n", gFailed ? "FAILED" : "passed", gFailed);
    return gFailed ? 1 : 0;
}
