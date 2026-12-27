// Campaign outcomes (docs/dev/campaign-outcomes.md): the campaign file with its folders and decisions, and the build of
// a campaign of three maps: one copy of a map for each outcome that it reads, the first trigger of each copy, and each
// Set next scenario pointed at the correct copy. The targets (Remastered, Classic) and the checks of the build; old and
// damaged campaign files.
//
// usage: campaign_test <install> <empty scratch folder>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include "stardraft/campaign.h"
#include "stardraft/campaign_build.h"
#include "stardraft/campaign_maps.h"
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

// A new map with these triggers, saved at `file`; `more` changes the map before the save.
bool makeMap(const GameData& data, const fs::path& file, const std::function<std::vector<ClassicTrigger>(StringTable&)>& make,
             const std::function<void(Editor&)>& more = nullptr) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) return std::printf("new map: %s\n", err.c_str()), false;
    StringTable strings = ed.strings();
    ClassicTriggers t;
    t.triggers = make(strings);
    ed.setClassicTriggers(t, &strings);
    if (more) more(ed);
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
// The VER of a map file (0: none).
int versionOf(const fs::path& file) {
    Bytes bytes;
    std::string err;
    if (!readMapChk(file, bytes, err)) return 0;
    const Chk chk = Chk::parse(bytes);
    const Section* v = chk.find("VER ");
    return v && v->data.size() >= 2 ? v->data[0] | (v->data[1] << 8) : 0;
}
bool hasSection(const fs::path& file, const char (&name)[5]) {
    Bytes bytes;
    std::string err;
    return readMapChk(file, bytes, err) && Chk::parse(bytes).has(SectionName(name));
}
// The map's strings as STRx (a map that Remastered wrote).
bool toStrx(const fs::path& file) {
    Bytes bytes;
    std::string err;
    if (!readMapChk(file, bytes, err)) return false;
    Chk chk = Chk::parse(bytes);
    StringTable s = StringTable::read(chk);
    s.setExtended(true);
    s.write(chk);
    return writeMap(file, chk.serialize(), {}, err);
}
bool writeText(const fs::path& file, const std::string& text) {
    std::ofstream out(file, std::ios::binary);
    out << text;
    return bool(out);
}
bool hasMessage(const std::vector<std::string>& list, const std::string& part) {
    return std::any_of(list.begin(), list.end(), [&](const std::string& s) { return s.find(part) != std::string::npos; });
}
void show(const CampaignBuildReport& r) {
    for (const std::string& e : r.errors) std::printf("      error: %s\n", e.c_str());
    for (const std::string& w : r.warnings) std::printf("      warning: %s\n", w.c_str());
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
    const std::vector<std::string> want = {"Mission 1.scx", "Mission 2_A.scx", "Mission 2_B.scx", "Mission 3_A_A.scx",
                                           "Mission 3_A_C.scx", "Mission 3_B_A.scx", "Mission 3_B_C.scx"};
    check(names == want, "the files: Mission 1, 2 copies of Mission 2 (Weapon), 4 of Mission 3 (Weapon and Ally; no map goes to Fenix)");
    for (const std::string& n : names) std::printf("      %s\n", n.c_str());
    for (const std::string& w : report.warnings) std::printf("      warning: %s\n", w.c_str());
    check(std::find(report.warnings.begin(), report.warnings.end(), "No map goes to value \"Fenix\" of \"Ally\"") != report.warnings.end() &&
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
    check(!buildCampaign(data, big, over, err) && err.find("needs 18 copies") != std::string::npos, "more than 8 copies of a map: the build stops");
    std::printf("      (%s)\n", err.c_str());
    check(c.nextMap("", letters) == -1 && c.nextMap(".scx", letters) == -1 && c.nextMap("_", letters) == -1, "an empty next map text names no map");

    // --- The campaign file: the version, the target, old and damaged files --------------------------------------------
    check(c.target == CampaignTarget::Remastered, "the default target is Remastered");
    {
        std::ifstream in(dir / Campaign::kFileName, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        check(text.find("\"version\": 2") != std::string::npos && text.find("\"target\": \"remastered\"") != std::string::npos,
              "campaign.json has the version and the target");
    }
    const fs::path old = fs::path(argv[2]) / "Old";
    fs::create_directories(old, ec);
    Campaign o;
    check(writeText(old / Campaign::kFileName, "{\"version\": 1, \"name\": \"Old\", \"maps\": [\"a.scx\", \"b.scx\"]}") && o.load(old, err) &&
              o.maps.size() == 2 && o.target == CampaignTarget::Remastered && o.decisions.empty() && o.source == fs::path("source"),
          "a version 1 file opens: Remastered, no decisions, the default folders");
    check(writeText(old / Campaign::kFileName, "{\"version\": 2, \"name\": \"Old\", \"target\": \"classic\", \"maps\": []}") && o.load(old, err) &&
              o.target == CampaignTarget::Classic,
          "the Classic target reads");
    check(writeText(old / Campaign::kFileName, "{\"version\": 2, \"target\": \"cmbw\", \"maps\": 5, \"decisions\": [1, {\"name\": \"X\", \"outcomes\": 3, \"counter\": []}]}") &&
              o.load(old, err) && o.target == CampaignTarget::Remastered && o.maps.empty() && o.decisions.size() == 1,
          "an unknown target and fields of the wrong type: the file opens, Remastered");
    check(writeText(old / Campaign::kFileName, "{\"version\": 3, \"maps\": []}") && !o.load(old, err) && err.find("newer version") != std::string::npos,
          "a file of a newer version does not open");
    check(writeText(old / Campaign::kFileName, "[1, 2") && !o.load(old, err) && writeText(old / Campaign::kFileName, "") && !o.load(old, err),
          "a damaged or empty file does not open");

    // --- The targets ---------------------------------------------------------------------------------------------------
    // Two maps: A goes to B. B's strings are STRx (as Remastered writes them).
    const fs::path tdir = fs::path(argv[2]) / "Targets";
    Campaign t;
    check(t.create(tdir, "Targets", err), "a second campaign");
    const fs::path ta = tdir / "source" / "A.scx", tb = tdir / "source" / "B.scx";
    t.add(ta), t.add(tb);
    check(makeMap(data, ta, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "B.scx"), makeClassicAction(kVictory)})};
          }) && makeMap(data, tb, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {say(s, "B loaded")})}; }) &&
              toStrx(tb),
          "maps A and B (B with STRx)");
    CampaignBuildReport rr;
    check(buildCampaign(data, t, rr, err) && rr.errors.empty() && rr.warnings.empty() && versionOf(tdir / "output" / "A.scx") == 206 &&
              hasSection(tdir / "output" / "B.scx", "STRx"),
          "Remastered: the maps keep VER 206 and STRx");
    show(rr);
    t.target = CampaignTarget::Classic;
    CampaignBuildReport rc;
    check(buildCampaign(data, t, rc, err) && rc.errors.empty() && versionOf(tdir / "output" / "A.scx") == 205 && versionOf(tdir / "output" / "B.scx") == 205 &&
              hasSection(tdir / "output" / "B.scx", "STR ") && !hasSection(tdir / "output" / "B.scx", "STRx"),
          "Classic: VER 205 and STR");
    show(rc);
    check(t.save(err) && o.load(tdir, err) && o.target == CampaignTarget::Classic, "the target is saved");

    // Checks that stop the build: nothing is written.
    const auto fresh = [&](const char* name) {
        Campaign x = t;
        x.output = fs::path(name);
        return x;
    };
    // Remastered-only colors: Player 1 has color 13 (CRGB); Player 2 a random color.
    check(makeMap(data, tb, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {say(s, "B loaded")})}; },
                  [](Editor& ed) {
                      Editor::Player p1 = ed.player(0), p2 = ed.player(1);
                      p1.color = {Editor::PlayerColor::Id, 13, 0}, p2.color = {Editor::PlayerColor::Random, 0, 0};
                      ed.setPlayer(0, p1), ed.setPlayer(1, p2);
                  }),
          "B with a Remastered color and a random color");
    Campaign colors = fresh("out-colors");
    CampaignBuildReport rcol;
    check(!buildCampaign(data, colors, rcol, err) && hasMessage(rcol.errors, "Player 1 in B has the color") && rcol.errors.size() == 1 &&
              hasMessage(rcol.warnings, "Player 2 in B has a random") && rcol.written.empty() && !fs::exists(colors.outputFolder() / "A.scx"),
          "Classic: a color of 12 or more stops the build (no file); a random color is a warning");
    show(rcol);
    colors.target = CampaignTarget::Remastered;
    CampaignBuildReport rcol2;
    check(buildCampaign(data, colors, rcol2, err) && rcol2.errors.empty() && rcol2.warnings.empty(), "Remastered: the same colors build");

    // Strings that do not fit STR: Classic stops, Remastered builds.
    check(makeMap(data, tb, [&](StringTable& s) {
              std::vector<ClassicTrigger> out;
              for (int i = 0; i < 40; ++i) out.push_back(trigger({makeClassicCondition(22)}, {say(s, std::to_string(i) + std::string(2000, 'x'))}));
              return out;
          }),
          "B with 80000 bytes of text");
    Campaign big2 = fresh("out-strings");
    CampaignBuildReport rs;
    check(!buildCampaign(data, big2, rs, err) && hasMessage(rs.errors, "B.scx needs more than 65535 bytes of strings") && rs.written.empty(), "Classic: strings past 65535 bytes stop the build");
    show(rs);
    big2.target = CampaignTarget::Remastered;
    CampaignBuildReport rs2;
    check(buildCampaign(data, big2, rs2, err) && rs2.errors.empty() && hasSection(big2.outputFolder() / "B.scx", "STRx"), "Remastered: the same strings build (STRx)");

    // For every target: a next map that is not in the campaign, an EUD condition, a name of more than 31 characters.
    for (const CampaignTarget target : {CampaignTarget::Remastered, CampaignTarget::Classic}) {
        const char* tn = target == CampaignTarget::Classic ? "Classic" : "Remastered";
        check(makeMap(data, ta, [&](StringTable& s) {
                  ClassicCondition eud = makeClassicCondition(kDeaths);
                  eud.player = 1000, eud.comparison = 10;
                  return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "Nowhere.scx"), makeClassicAction(kVictory)}),
                                                     trigger({eud}, {say(s, "EUD")})};
              }) && makeMap(data, tb, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {say(s, "B")})}; }),
              "A with a next map outside the campaign and an EUD condition");
        Campaign bad = fresh(target == CampaignTarget::Classic ? "out-bad-classic" : "out-bad-remastered");
        bad.target = target;
        CampaignBuildReport rb;
        const bool built = buildCampaign(data, bad, rb, err);
        check(!built && hasMessage(rb.errors, "In A, the next map \"Nowhere.scx\" is not a map of the campaign") &&
                  hasMessage(rb.errors, "A has EUD conditions or actions") && rb.errors.size() == 2 && !fs::exists(bad.outputFolder() / "A.scx") &&
                  err == "2 problems stop the build",
              (std::string(tn) + ": a next map outside the campaign and EUD stop the build").c_str());
        show(rb);
        CampaignBuildReport rk;
        check(checkCampaign(data, bad, rk, err) && rk.errors == rb.errors && rk.written.empty(), (std::string(tn) + ": the checks only give the same errors").c_str());
    }

    // A next map name of more than 31 characters (a copy's name with its letter).
    const fs::path ldir = fs::path(argv[2]) / "Long";
    Campaign l;
    check(l.create(ldir, "Long", err), "a third campaign");
    const fs::path la = ldir / "source" / "A.scx", lb = ldir / "source" / "The second mission of Long.scx";  // (30 characters)
    l.add(la), l.add(lb);
    check(l.addDecision("Way", la, {"Left", "Right"}, err), "a decision in A");
    const CampaignDecision way = l.decisions[0];
    check(makeMap(data, la, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "The second mission of Long_B.scx"), makeClassicAction(kVictory)})};
          }) && makeMap(data, lb, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({outcomeIs(way, 2)}, {say(s, "Right")})}; }),
          "A goes to a copy of a map with a long name");
    for (const CampaignTarget target : {CampaignTarget::Remastered, CampaignTarget::Classic}) {
        l.target = target;
        CampaignBuildReport rl;
        check(!buildCampaign(data, l, rl, err) && hasMessage(rl.errors, "\"The second mission of Long_B.scx\" has 32 bytes") && rl.written.empty(),
              target == CampaignTarget::Classic ? "Classic: a next map name of 32 characters stops the build" : "Remastered: a next map name of 32 characters stops the build");
        show(rl);
    }

    // A map named as a copy of another map ("M2_A" and copy A of "M2"): the build stops before it writes.
    const fs::path ndir = fs::path(argv[2]) / "Names";
    Campaign n;
    check(n.create(ndir, "Names", err), "a fourth campaign");
    const fs::path n1 = ndir / "source" / "M1.scx", n2 = ndir / "source" / "M2.scx", n3 = ndir / "source" / "M2_A.scx";
    n.add(n1), n.add(n2), n.add(n3);
    check(n.addDecision("Path", n1, {"Left", "Right"}, err), "a decision in M1");
    const CampaignDecision path = n.decisions[0];
    check(makeMap(data, n1, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "M2_B.scx")})}; }) &&
              makeMap(data, n2, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({outcomeIs(path, 1)}, {nextMap(s, "M2_A.scx")})}; }) &&
              makeMap(data, n3, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {say(s, "end")})}; }),
          "M1, M2 and M2_A");
    CampaignBuildReport rn;
    check(!buildCampaign(data, n, rn, err) && err.find("Two files of the build are named \"M2_A.scx\"") != std::string::npos &&
              !fs::exists(ndir / "output" / "M1.scx"),
          "a map named as another map's copy: the build stops");
    std::printf("      (%s)\n", err.c_str());

    // Decisions from a hand-edited file: one outcome, or two decisions on one counter.
    Campaign h = n;
    h.maps.pop_back();
    h.decisions[0].outcomes = {"Only"};
    CampaignBuildReport rh;
    check(!checkCampaign(data, h, rh, err) && err.find("has 1 value.") != std::string::npos, "a decision with 1 outcome: the check stops");
    h.decisions[0].outcomes = {"Left", "Right"};
    h.decisions.push_back(h.decisions[0]);
    h.decisions[1].name = "Copy";
    check(!checkCampaign(data, h, rh, err) && err.find("use the same counter") != std::string::npos, "two decisions on one counter: the check stops");

    // A counter past the game's unit types (a hand-edited file): the first trigger would be an EUD write.
    Campaign u = h;
    u.decisions.pop_back();
    u.decisions[0].unit = 300;
    CampaignBuildReport ru;
    check(!buildCampaign(data, u, ru, err) && err.find("is not a unit type and player of the game") != std::string::npos &&
              !fs::exists(ndir / "output" / "M1.scx"),
          "a counter of unit 300: the build stops");
    u.decisions[0].unit = 181, u.decisions[0].player = 20;
    check(!checkCampaign(data, u, ru, err) && err.find("Player 21") != std::string::npos, "a counter of Player 21: the check stops");

    // A next map without the letter of a decision that the next map carries: M1 goes to "M2.scx", but the build writes
    // only M2_A and M2_B. The build stops, for both targets.
    const fs::path wdir = fs::path(argv[2]) / "Letters";
    Campaign w;
    check(w.create(wdir, "Letters", err), "a fifth campaign");
    const fs::path w1 = wdir / "source" / "M1.scx", w2 = wdir / "source" / "M2.scx";
    w.add(w1), w.add(w2);
    check(w.addDecision("Weapon", w1, {"Battlecruiser", "Nuke"}, err), "Weapon in M1");
    const CampaignDecision wweapon = w.decisions[0];
    check(makeMap(data, w1, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "M2.scx"), makeClassicAction(kVictory)})}; }) &&
              makeMap(data, w2, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({outcomeIs(wweapon, 2)}, {say(s, "Nuke")})}; }),
          "M1 goes to M2.scx; M2 reads Weapon");
    for (const CampaignTarget target : {CampaignTarget::Remastered, CampaignTarget::Classic}) {
        w.target = target;
        CampaignBuildReport rw;
        check(!buildCampaign(data, w, rw, err) &&
                  hasMessage(rw.errors, "In M1.scx, the next map \"M2.scx\" gives no value of \"Weapon\". The build writes only M2_A.scx, M2_B.scx") &&
                  !fs::exists(wdir / "output" / "M1.scx"),
              target == CampaignTarget::Classic ? "Classic: a next map with no outcome letter stops the build" : "Remastered: a next map with no outcome letter stops the build");
        show(rw);
    }
    // A wrong letter (C: Weapon has 2 outcomes) also stops it.
    check(makeMap(data, w1, [&](StringTable& s) { return std::vector<ClassicTrigger>{trigger({makeClassicCondition(22)}, {nextMap(s, "M2_C.scx"), makeClassicAction(kVictory)})}; }),
          "M1 goes to M2_C.scx");
    CampaignBuildReport rwc;
    check(!buildCampaign(data, w, rwc, err) && hasMessage(rwc.errors, "the next map \"M2_C.scx\" gives no value of \"Weapon\""), "a wrong outcome letter stops the build");

    // --- Outcomes that the triggers set while the game runs ------------------------------------------------------------
    // R1 sets Way (3 outcomes) with Set deaths rows; its last trigger goes to "R2.scx" with no letter. The build makes one
    // trigger for each outcome, and one of them holds for every value of the counter.
    const fs::path rdir = fs::path(argv[2]) / "Run";
    Campaign g;
    check(g.create(rdir, "Run", err), "a sixth campaign");
    const fs::path r1 = rdir / "source" / "R1.scx", r2 = rdir / "source" / "R2.scx";
    g.add(r1), g.add(r2);
    check(g.addDecision("Way", r1, {"Left", "Middle", "Right"}, err), "Way in R1");
    const CampaignDecision gway = g.decisions[0];
    const auto setOutcome = [&](int value) {
        ClassicAction a = makeClassicAction(kSetDeaths);
        a.unit = gway.unit, a.player = gway.player, a.modifier = 7, a.number = uint32_t(value);
        return a;
    };
    const auto always = [] { return makeClassicCondition(22); };
    const auto reader = [&](StringTable& s) {
        return std::vector<ClassicTrigger>{trigger({outcomeIs(gway, 1)}, {say(s, "Left")}), trigger({outcomeIs(gway, 2)}, {say(s, "Middle")}),
                                           trigger({outcomeIs(gway, 3)}, {say(s, "Right")})};
    };
    check(makeMap(data, r1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({always()}, {setOutcome(2)}), trigger({always()}, {setOutcome(3)}),
                                                 trigger({always()}, {say(s, "won"), nextMap(s, "R2.scx"), makeClassicAction(kVictory)})};
          }) && makeMap(data, r2, reader),
          "R1 sets Way in two triggers and goes to R2.scx; R2 reads it");
    CampaignBuildReport rr1;
    check(buildCampaign(data, g, rr1, err) && rr1.written.size() == 4 && rr1.errors.empty(), "it builds: R1 and 3 copies of R2");
    show(rr1);
    check(rr1.warnings == std::vector<std::string>{"No map goes to value \"Left\" of \"Way\""}, "one warning: no trigger sets Left");
    {
        const Built b = readBuilt(rdir / "output" / "R1.scx");
        const auto& tr = b.triggers.triggers;
        check(b.ok && tr.size() == 5 && nextTexts(b) == std::vector<std::string>{"R2_A.scx", "R2_B.scx", "R2_C.scx"},
              "the trigger that goes on is there once for each outcome");
        bool one = tr.size() == 5;
        for (uint32_t value = 0; one && value < 6; ++value) {  // (at most 1, exactly 2, at least 3)
            int holds = 0;
            for (size_t i = 2; i < 5; ++i) {
                const ClassicCondition& k = tr[i].conditions[1];
                one &= k.type == kDeaths && k.unit == gway.unit && k.player == gway.player && tr[i].actionCount() == 3;
                holds += k.comparison == 0 ? value >= k.amount : k.comparison == 1 ? value <= k.amount : value == k.amount;
            }
            one &= holds == 1;
        }
        check(one, "for each value of the counter, one of them holds (0: outcome A)");
    }
    // The trigger that goes on sets the outcome itself: one trigger, the copy of that outcome only.
    check(makeMap(data, r1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({always()}, {setOutcome(3), nextMap(s, "R2.scx"), makeClassicAction(kVictory)})};
          }),
          "R1 sets Right in the trigger that goes on");
    CampaignBuildReport rr2;
    check(buildCampaign(data, g, rr2, err) && rr2.written.size() == 2 && nextTexts(readBuilt(rdir / "output" / "R1.scx")) == std::vector<std::string>{"R2_C.scx"},
          "it goes to R2_C, the only copy of R2");
    // A value past the outcomes; a trigger with two next maps; units of the counter's type in the map that reads it.
    check(makeMap(data, r1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({always()}, {setOutcome(4)}),
                                                 trigger({always()}, {nextMap(s, "R2_A.scx"), nextMap(s, "R2_B.scx"), makeClassicAction(kVictory)})};
          }) && makeMap(data, r2, [&](StringTable& s) {
              auto t = reader(s);
              ClassicAction make = makeClassicAction(44);
              make.unit = gway.unit;
              t.push_back(trigger({always()}, {make}));
              return t;
          }),
          "R1 sets outcome 4 and has two next maps in a trigger; R2 makes units of the counter");
    CampaignBuildReport rr3;
    check(checkCampaign(data, g, rr3, err) && hasMessage(rr3.warnings, "R1 sets \"Way\" to 4") && hasMessage(rr3.warnings, "A trigger in R1 has 2 next maps") &&
              hasMessage(rr3.warnings, "R2 has units of the counter of \"Way\""),
          "three warnings");
    show(rr3);
    check(campaignUsedUnits(g).count(gway.unit) == 1 && campaignUsedUnits(g).count(119) == 0, "the units that the maps use");
    // 16 conditions: no room for the build's one.
    check(makeMap(data, r1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({always()}, {setOutcome(1)}),
                                                 trigger(std::vector<ClassicCondition>(16, always()), {nextMap(s, "R2.scx")})};
          }) && checkCampaign(data, g, rr3, err),
          "a trigger with 16 conditions goes on");
    check(hasMessage(rr3.errors, "has too many conditions"), "no room for the condition: the build stops");

    // --- Edit, remove, rename -------------------------------------------------------------------------------------------
    CampaignDecision to = gway;
    to.name = "Road", to.outcomes = {"West", "Middle", "East", "North"}, to.unit = 119;
    check(g.editDecision(0, to, err) && g.decisions[0].name == "Road" && g.decisions[0].outcomes.size() == 4 && g.decisions[0].unit == 119, "a decision changes");
    check(g.addDecision("Second", r1, {"X", "Y"}, err, {181}) && g.decisions[1].unit == 91, "a new decision: not a unit to avoid");
    to.name = "Second";
    check(!g.editDecision(0, to, err), "not to a name in use");
    to.name = "Road", to.unit = 91;
    check(!g.editDecision(0, to, err), "not to a counter in use");
    std::vector<fs::path> changed;
    const auto sourceNexts = [&](const fs::path& f) { return nextTexts(readBuilt(f)); };
    check(makeMap(data, r1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({always()}, {nextMap(s, "R2_C_B.scx"), makeClassicAction(kVictory)}),
                                                 trigger({always()}, {nextMap(s, "R1.scx")})};
          }) && removeCampaignDecision(g, 0, changed, err) && changed.size() == 1 && g.decisions.size() == 1 &&
              sourceNexts(r1) == std::vector<std::string>{"R2_B.scx", "R1.scx"},
          "a removed decision takes its letter out of the next map rows");
    changed.clear();
    check(renameCampaignMap(g, 1, "The Fall", changed, err) && changed.size() == 2 && fs::exists(rdir / "source" / "The Fall.scx") && !fs::exists(r2) &&
              sourceNexts(r1) == std::vector<std::string>{"The Fall_B.scx", "R1.scx"},
          "a renamed map: its file and the next map rows");
    changed.clear();
    check(renameCampaignMap(g, 0, "Start", changed, err) && sourceNexts(rdir / "source" / "Start.scx") == std::vector<std::string>{"The Fall_B.scx", "Start.scx"} &&
              g.decisions[0].map == fs::path("source/Start.scx"),
          "the map that sets a decision and goes to itself: renamed too");
    Campaign saved;
    check(saved.load(rdir, err) && saved.maps[0] == fs::path("source/Start.scx") && saved.maps[1] == fs::path("source/The Fall.scx"), "campaign.json has the new names");
    check(!renameCampaignMap(g, 0, "the fall", changed, err) && !renameCampaignMap(g, 0, "a/b", changed, err) && !renameCampaignMap(g, 0, "", changed, err),
          "not to a name in use, a path or no name");
    check(renameCampaignMap(g, 0, "START", changed, err), "only the case changes");

    // --- The flow of the maps, a link, a new map, copied parts ------------------------------------------------------------
    const fs::path fdir = fs::path(argv[2]) / "Flow";
    Campaign f;
    check(f.create(fdir, "Flow", err), "a campaign for the flow");
    const fs::path f1 = fdir / "source" / "Mission 1.scx";
    check(makeMap(data, f1, [&](StringTable& s) {
              return std::vector<ClassicTrigger>{trigger({makeClassicCondition(2)}, {say(s, "Done"), makeClassicAction(kVictory)}),
                                                 trigger({makeClassicCondition(2)}, {makeClassicAction(2)})};
          }, [&](Editor& ed) {
              UnitSettings u = ed.unitSettings();
              u.units[0].useDefault = false, u.units[0].hitPoints = 99 * 256;
              ed.setUnitSettings(u, {{0, "Raider"}});
              ed.setSwitchName(3, "Gate open");
              ed.setScenarioText("The Start", "First map");
              Editor::Force force = ed.force(1);
              force.name = "Rebels", ed.setForce(1, force);
          }) && f.add(f1) && f.save(err),
          "its first map");
    check(campaignNextName(f, 0) == "Mission 2", "the next map's name");
    const auto openMap = [&](int i) {
        auto ed = std::make_unique<Editor>(data);
        if (!ed->open(f.mapFile(size_t(i)), err)) std::printf("open: %s\n", err.c_str());
        return ed;
    };
    CampaignParts some;
    some.settings = some.unitNames = some.switches = some.players = true;
    check(newCampaignMap(f, data, *openMap(0), 0, "Mission 2", false, some, 1, err) && f.maps.size() == 2, "a new map after it");
    {
        const auto ed = openMap(1);
        const UnitSettings u = ed->unitSettings();
        check(u.units[0].hitPoints == 99 * 256 && ed->strings().get(u.units[0].nameString) == "Raider" && ed->switchName(3) == "Gate open" && ed->force(1).name == "Rebels" &&
                  ed->scenarioName() == "Mission 2" && ed->width() == 64,
              "it has the unit settings with their names, the switches and the forces, and its own title");
    }
    check(!newCampaignMap(f, data, *openMap(0), 0, "mission 2", false, some, 1, err), "not a second map with the name");
    check(newCampaignMap(f, data, *openMap(0), 0, "Mission 2b", true, {}, 2, err) && openMap(2)->classicTriggers().triggers.size() == 2, "a copy of the map");
    check(f.addDecision("Side", f1, {"Left", "Middle", "Right"}, err) && f.save(err), "a scenario outcome of three values");
    const auto link = [&](int from, int to, int d, int v, bool& victory) {
        const auto ed = openMap(from);
        return linkCampaignMap(*ed, f, from, to, d, v, victory, err) && ed->save(ed->path(), err);
    };
    bool victory = false;
    check(link(0, 1, -1, -1, victory) && !victory, "a link: the Victory trigger gets the next map");
    CampaignFlow flow = campaignFlow(f);
    check(flow.links.size() == 1 && flow.links[0].from == 0 && flow.links[0].to == 1 && flow.links[0].values[0].empty() && flow.maps[0].title == "The Start", "the flow: one way");
    check(link(0, 2, 0, 1, victory), "a branch for the value in the middle");
    flow = campaignFlow(f);
    const auto valuesOn = [&](int from, int to) {
        for (const CampaignLink& l : flow.links)
            if (l.from == from && l.to == to) return l.values[0];
        return std::set<int>{-1};
    };
    check(flow.links.size() == 2 && valuesOn(0, 1) == std::set<int>{0, 2} && valuesOn(0, 2) == std::set<int>{1}, "the flow: each way has its values");
    check(link(0, 2, 0, 2, victory), "a second value goes the same way");
    flow = campaignFlow(f);
    check(valuesOn(0, 1) == std::set<int>{0} && valuesOn(0, 2) == std::set<int>{1, 2} && openMap(0)->classicTriggers().triggers.size() == 4, "no trigger that never runs is added");
    check(link(1, 2, -1, -1, victory) && victory, "a map with no Victory trigger gets one");
    {
        const auto ed = openMap(1);
        check(unlinkCampaignMap(*ed, f, 1, 2) == 1 && ed->save(ed->path(), err) && campaignFlow(f).links.size() == 2, "a link goes");
    }
    // (Mission 2b reads the outcome, and only the values that go to it make copies)
    {
        const auto ed = openMap(2);
        StringTable s = ed->strings();
        ed->addClassicTrigger(trigger({outcomeIs(f.decisions[0], 3)}, {say(s, "Right")}), -1, &s);
        check(ed->save(ed->path(), err), "a map that reads the outcome");
    }
    flow = campaignFlow(f);
    check(flow.maps[2].copies == 2 && flow.copies.size() == 4 && flow.copyLinks.size() == 3 && flow.maps[2].reads == std::vector<int>{0}, "the flow of the copies");
    CampaignBuildReport fr;
    check(buildCampaign(data, f, fr, err) && fs::exists(fdir / "output" / "Mission 2b_B.scx") && fs::exists(fdir / "output" / "Mission 2b_C.scx") &&
              !fs::exists(fdir / "output" / "Mission 2b_A.scx") && hasMessage(fr.warnings, "No trigger in Mission 1 sets"),
          "the build writes those copies only");
    {
        const auto to = openMap(2);
        CampaignParts all;
        all.title = all.locations = all.terrain = true;
        check(copyCampaignParts(*to, *openMap(1), all, err) && to->scenarioName() == "Mission 2" && to->canUndo(), "parts into another map");
        to->undo();
        check(to->scenarioName() == "The Start" && !to->canUndo(), "one undo step");
    }
    // A map into another place: the maps around it lead to it and from it.
    {
        CampaignParts none;
        check(newCampaignMap(f, data, *openMap(0), 0, "Mission 9", false, none, 3, err), "a map with no links");
        const auto place = [&](int map, int from, int to) {
            CampaignMove plan;
            if (!planCampaignMove(f, campaignFlow(f), map, from, to, plan, err)) return false;
            for (const CampaignMoveStep& step : plan.steps) {
                const auto ed = openMap(step.map);
                if (!applyCampaignMoveStep(*ed, f, step, err) || !ed->canUndo() || !ed->save(ed->path(), err)) return false;
            }
            placeCampaignMap(f, map, plan.place);
            flow = campaignFlow(f);
            return f.save(err);
        };
        check(place(3, 0, 1) && f.maps[1].filename() == "Mission 9.scx" && flow.links.size() == 3 && valuesOn(0, 1) == std::set<int>{0} && valuesOn(0, 3) == std::set<int>{1, 2} &&
                  valuesOn(1, 2) != std::set<int>{-1},
              "a map onto a branch: only that value goes to it");
        check(place(1, 3, -1) && f.maps[3].filename() == "Mission 9.scx" && flow.links.size() == 3 && valuesOn(0, 1) == std::set<int>{0} && valuesOn(2, 3) != std::set<int>{-1},
              "the same map to the end: the branch goes past its old place");
        check(place(3, kCampaignAllBefore, 2) && f.maps[2].filename() == "Mission 9.scx" && valuesOn(0, 2) == std::set<int>{1, 2} && valuesOn(2, 3) != std::set<int>{-1} && flow.links.size() == 3,
              "before the map that it came after");
        CampaignMove same;
        check(planCampaignMove(f, flow, 2, 0, 3, same, err) && !same.any, "its own place: nothing changes");
        check(!planCampaignMove(f, flow, 0, 2, 3, same, err), "not a map with branches");
        check(planCampaignMove(f, flow, 2, -1, -1, same, err) && same.place == -1 && same.steps.size() == 1 && same.steps[0].map == 0 && same.steps[0].to == std::vector<std::pair<int, int>>{{2, 3}},
              "out of the campaign: the map before it goes to the map after it");
        check(place(2, 3, -1), "back to the end");
    }
    fs::remove(f.mapFile(1), ec);
    flow = campaignFlow(f);
    check(!flow.maps[1].error.empty() && flow.links.size() == 3, "a map that is not there: the others show");

    std::printf("%s: %d failed\n", gFailed ? "FAILED" : "passed", gFailed);
    return gFailed ? 1 : 0;
}
