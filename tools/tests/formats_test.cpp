// StarDraft's own files (docs/spec/formats.md, "StarDraft's own files"): the samples in tools/tests/data/formats, a folder
// for each release that changed a file, open and mean the same as when they were written. Needs no game data.
//
// For each file: a sample of any release reads as the contents that this test makes; the newest sample is what the
// program writes now, byte for byte (a format that changes without a new sample fails here); a file of a newer version
// is refused, or kept as it is. The lists of the blocks (triggers, dynamic triggers, AI scripts): each block, value and
// choice in a sample is still known.
//
// usage: formats_test <new scratch dir>
//        formats_test --write <dir>   writes the samples of this version (at a release, or after a change of a format)

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "stardraft/ai_blocks.h"
#include "stardraft/ai_script.h"
#include "stardraft/campaign_values.h"
#include "stardraft/dat_extras.h"
#include "stardraft/dynamic_blocks.h"
#include "stardraft/dynamic_triggers.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_mod.h"
#include "stardraft/layers.h"
#include "stardraft/map_history.h"
#include "stardraft/map_notes.h"
#include "stardraft/media.h"
#include "stardraft/passages.h"
#include "stardraft/settings.h"
#include "stardraft/terrain_stamp.h"
#include "stardraft/triggers.h"
#include "stardraft/ui_screen.h"

using namespace stardraft;
namespace fs = std::filesystem;
namespace ai = stardraft::aiscript;

static int failures = 0;
static void check(bool ok, const std::string& what, const std::string& why = {}) {
    std::printf("%s  %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), ok || why.empty() ? "" : ": ", ok ? "" : why.c_str());
    if (!ok) ++failures;
}
static std::string readAll(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
static void writeAll(const fs::path& f, const std::string& text) {
    fs::create_directories(f.parent_path());
    std::ofstream(f, std::ios::binary) << text;
}
// The first line that differs.
static std::string difference(const std::string& want, const std::string& got) {
    size_t i = 0;
    while (i < want.size() && i < got.size() && want[i] == got[i]) ++i;
    const auto line = [i](const std::string& s) {
        const size_t from = i ? s.rfind('\n', i - 1) + 1 : 0;  // (npos + 1: 0)
        return s.substr(from, std::min<size_t>(s.find('\n', i), s.size()) - from).substr(0, 300);
    };
    return "\n  expected " + line(want) + "\n  got      " + line(got);
}
static std::string textOf(const Bytes& b) { return {b.begin(), b.end()}; }
static Bytes bytesOf(const std::string& s) { return {s.begin(), s.end()}; }
static fs::path scratch;

// --- The files ---------------------------------------------------------------------------------------------------------

struct Format {
    std::string file;                   // its place in a release's folder
    std::function<std::string()> make;  // the sample's contents, written now
    // Reads a text and writes what was read. False: refused.
    std::function<bool(const std::string&, std::string& again, std::string& error)> read;
    std::string version, newer;  // the part of the text with the version, and that of a later one (empty: no version)
    bool sameBytes = true;       // the newest sample is what the program writes, byte for byte (no: it is packed)
};

static TriggerCall call(const char* id, std::vector<std::string> args = {}) {
    const TriggerDef* d = TriggerDef::find(id);
    if (!d) return check(false, std::string("the block ") + id), TriggerCall{};
    TriggerCall c = TriggerCall::make(*d);
    for (size_t i = 0; i < args.size() && i < c.args.size(); ++i) c.args[i] = args[i];
    return c;
}
static bool loadTriggers(const std::string& text, TriggerSet& set, std::string& error) {
    writeAll(scratch / "triggers.json", text);
    return set.load(scratch / "triggers.json", error);
}

// Each kind of node and variable, parameters, lists, a value block, turned-off and folded blocks.
static std::string triggersText() {
    using K = TriggerVariable::Kind;
    TriggerSet s;
    const auto variable = [&](const char* name, K kind, const char* initial) -> TriggerNode& {
        s.roots[0].children.push_back(TriggerSet::newVariable(name, kind));
        s.roots[0].children.back().variable.initial = initial;
        return s.roots[0].children.back();
    };
    variable("gold", K::Number, "100").comment = "The gold of \xEB\xAA\xA8\xEB\x93\xA0";
    variable("open", K::Flag, "1");
    variable("kills", K::PerPlayer, "0").variable.playerValues = {"1", "2", "3", "4", "5", "6", "7", "8"};
    variable("types", K::Array, "0").variable.holds = "UnitType";
    s.roots[0].children.back().variable.size = 4, s.roots[0].children.back().variable.playerValues = {"0", "37"};
    variable("hero", K::Unit, "").variable.unitEachPlayer = true;
    variable("count", K::Constant, "12");
    variable("title", K::Text, "Hello").variable.size = 100;
    variable("squad", K::UnitGroup, "").variable.sizeConstant = "count";
    TriggerVariable& timer = variable("wave", K::Timer, "30").variable;
    timer.timerFrames = true, timer.timerAgain = false, timer.timerAtStart = false, timer.timerEachPlayer = true;
    TriggerNode reward = TriggerSet::newTrigger("Reward");
    reward.params = {TriggerSet::newParam("who", "Player"), TriggerSet::newParam("amount", "Number"), TriggerSet::newParam("kind", "UnitType")};
    reward.sentence = "Give {who} {amount} for {kind}";
    s.roots[0].children.push_back(reward);
    TriggerNode ready = TriggerSet::newTrigger("Ready");
    ready.own = TriggerNode::Own::Condition;
    s.roots[0].children.push_back(ready);
    TriggerNode folder = TriggerSet::newFolder("Waves");
    TriggerNode t = TriggerSet::newTrigger("First wave");
    t.once = true, t.comment = "One time";
    t.conditions = {call("cond.bring"), call("cond.always")};
    TriggerCall make = call("act.createunit");
    make.enabled = false;
    TriggerCall when = call("act.if");
    when.folded = true;
    if (when.lists.size() > 1) when.lists[1] = {make, call("act.createunit")};
    t.actions = {when, call("act.newvar", {"Number", "local"})};
    for (const TriggerDef& d : TriggerDef::all())  // (a value block in the first number that can have one)
        if (d.value && make.args.size() == make.argBlocks.size()) {
            const TriggerDef* unit = TriggerDef::find("act.createunit");
            for (size_t i = 0; i < unit->params.size(); ++i)
                if (unit->params[i].type == "Number") {
                    TriggerCall with = call("act.createunit");
                    with.argBlocks[i] = {TriggerCall::make(d)}, with.args[i].clear();
                    t.actions.push_back(with);
                    break;
                }
            break;
        }
    folder.children = {t};
    s.roots[2].children = {folder};
    TriggerNode off = TriggerSet::newTrigger("Off");
    off.enabled = false;
    s.roots[1].children = {off};
    return s.text();
}

static MapNotes notesOf(bool plain) {
    MapNotes n;
    MapNote line;
    line.id = 1, line.color = 0xFF8000, line.width = 6, line.closed = true, line.fill = 40, line.pts = {{10, 20}, {300, 40}, {200, 500}};
    MapNote text;
    text.kind = MapNote::Kind::Text, text.id = 2, text.x = 64, text.y = 96, text.size = 32, text.background = true, text.shadow = false, text.text = "Expand here\n\xEC\x97\xAC\xEA\xB8\xB0";
    n.items = {line, text};
    if (plain) return n;
    MapNote image;
    image.kind = MapNote::Kind::Image, image.id = 3, image.picture = 0x1234ABCD, image.x = 5, image.y = 6, image.w = 320, image.h = 200, image.transparency = 25;
    image.name = "Sketch", image.locked = true, image.level = 2;
    n.items.push_back(image);
    return n;
}

static LayerStack layersOf() {
    LayerStack s;
    Unit u;
    u.serial = 7, u.x = 320, u.y = 352, u.type = 106, u.owner = 2;
    s.background.units.push_back({u, 320, 352, true});
    MapLayer& cliffs = s.add("Cliffs", 0);
    cliffs.corners = {{{3, 4}, 5}, {{4, 5}, 6}}, cliffs.tiles = {{{8, 9}, 0x1234}}, cliffs.locked = true;
    Doodad d;
    d.id = 12, d.x = 100, d.y = 200, d.owner = 11, d.noOverlay = true;
    cliffs.doodads.push_back({d, 100, 200, false});
    MapSprite m;
    m.id = 300, m.x = 40, m.y = 50, m.owner = 1, m.flags = 0x1000;
    cliffs.sprites.push_back({m, 40, 50, true});
    const uint32_t from = cliffs.id;
    MapLayer& copy = s.add("Copy", 1);
    copy.linkedTo = from, copy.linkDx = 4, copy.linkDy = 2, copy.visible = false;
    return s;
}

static MapHistory historyOf() {
    MapHistory h;
    HistoryState s;
    s.parts = {{"chk:DIM ", {64, 0, 64, 0}}, {"chk:UNIT", Bytes(72, 1)}, {"map:names", {1, 0, 1, 0, 'A'}, 2}};
    h.start(s);
    h.mapSeed = 0x1122334455667788ull, h.seedDraws = 9;
    h.setLabel(0, "The start");
    HistoryEntry e;
    e.time = 1767132866, e.name = "Add %d units", e.count = 2, e.seedFrom = 3, e.seedTo = 5;
    e.laid = packHistorySteps({0, 0, 1, 2, 2});
    s.parts[1].data.resize(108, 7);
    h.add(e, s);
    h.setLabel(1, "Two units");
    HistoryEntry back;
    back.kind = HistoryEntry::Kind::Restore, back.time = 1767132900, back.name = "Restore", back.restored = 0;
    s.parts[1].data.resize(72);
    h.add(back, s);
    return h;
}
// All that a history says (the packed parts: what they unpack to).
static std::string historyText(const MapHistory& h) {
    std::string o = "seed " + std::to_string(h.mapSeed) + " " + std::to_string(h.seedDraws) + "\n";
    for (size_t n = 0; n <= h.size(); ++n) {
        HistoryState s;
        std::string err;
        if (n) {
            const HistoryEntry& e = h.entry(n);
            std::vector<uint32_t> steps;
            if (!e.laid.empty() && !unpackHistorySteps(e.laid, steps)) o += "bad steps ";
            o += std::to_string(int(e.kind)) + " " + std::to_string(e.time) + " " + e.name + " " + std::to_string(e.count) + " " + std::to_string(e.seedFrom) + " " +
                 std::to_string(e.seedTo) + " " + std::to_string(e.restored) + " steps";
            for (const uint32_t v : steps) o += " " + std::to_string(v);
        }
        o += " [" + h.label(n) + "]";
        if (!h.stateAt(n, s, err)) o += err;
        for (const HistoryPart& p : s.parts) o += " " + p.key + "+" + std::to_string(p.gap) + "=" + textOf(p.data);
        o += "\n";
    }
    return o;
}

static DynProgram dynamicOf() {
    using K = DynBlock::Kind;
    DynProgram p;
    const auto block = [&](K kind, const char* name) -> DynBlock& {
        p.blocks.emplace_back();
        p.blocks.back().kind = kind, p.blocks.back().name = name;
        return p.blocks.back();
    };
    const auto of = [](const char* id) {
        DynCall c;
        c.id = id;
        return c;
    };
    DynCall set = of(kDynSetId), var = of(kDynVarId), run = of(kDynCallId), give = of(kDynReturnId), when = of(kDynIfId), loop = of(kDynWhileId), each = dynamicNewRepeat();
    var.name = "n", var.expr = "3", set.name = "gold", set.op = "+", set.expr = "n * 2", give.expr = "n";
    run.name = "Reward", run.args = {{"Player1", false}, {"n", true}};
    when.expr = "n > 2", when.actions = {set}, when.alt = {run}, when.hasElse = true;
    loop.expr = "n < 9", loop.actions = {set}, each.actions = {when};
    DynBlock& t = block(K::Trigger, "Waves");
    t.comment = "Each player", t.preserve = true, t.players = {"Player1", "Force2"}, t.conditions = {dynamicNewCall(*dynamicDef("cond.bring"))}, t.actions = {var, each, loop};
    DynBlock& f = block(K::Function, "Reward");
    f.params = {{"who", DynType::Player, false}, {"amount", DynType::Number, true}}, f.actions = {give};
    DynBlock& g = block(K::Global, "gold");
    g.value = "5", g.size = 8;
    block(K::Constant, "MOST").value = "12";
    block(K::Units, "Weak").props = {{"Health", "50"}, {"Cloaked", "true"}};
    block(K::Main, "main").actions = {run};
    block(K::Code, "Own code").code = "fn own() {\n}\n";
    return p;
}

static ai::Project aiOf(bool all) {
    ai::Project p;
    ai::Doc d;
    d.id = "AB01", d.name = "Rush", d.flags = 1;
    if (!all) {
        ai::Node label = ai::makeNode(ai::Node::Kind::Label), repeat = ai::makeNode(ai::Node::Kind::Repeat), off = ai::makeNode(ai::Node::Kind::BuildStep);
        label.text = "again", off.enabled = false;
        ai::Node go = ai::makeCommand(ai::commandByName("goto")->op);
        go.labels = {"again"};
        repeat.lists[0] = {off, ai::makeNode(ai::Node::Kind::Every)};
        d.body = {label, repeat, go};
        p.keep = ai::Keep::Melee;
    } else {
        for (const ai::KindInfo& k : ai::kinds())
            if (k.kind != ai::Node::Kind::Command) d.body.push_back(ai::makeNode(k.kind));
        for (const ai::CommandInfo& c : ai::commands()) d.body.push_back(ai::makeCommand(c.op));
        for (const uint8_t op : ai::conditions()) {
            ai::Node n = ai::makeNode(ai::Node::Kind::If);
            n.op = op, n.args.assign(ai::conditionParams(op).size(), 0);
            d.body.push_back(n);
        }
    }
    p.scripts = {d};
    return p;
}

static UiScreen screenOf(bool mod) {
    UiScreen s;
    std::string err;
    const int k = uiAdd(s, UiKind::TextLeft, {1, 2, 30, 40}, err);
    uiSetText(s, k, mod ? "own" : "game", err), uiSetId(s, k, 5, err);
    if (mod) {
        UiStandIn in;
        in.own = -4, in.under = {{8, "below"}};
        s.standIns[5] = in;
    }
    return s;
}

static passages::Passages passagesOf() {
    passages::Passages p;
    passages::RampMapping r;
    r.name = "Jungle ramp", r.era = 4, r.facing = 3, r.repeat = true, r.grid = 1, r.gridAuto = false, r.terrains = {{"Dirt", "High Dirt"}};
    r.cells = {{1, 2, 0x123, passages::kSlope, passages::kHigh}, {2, 2, -1, passages::kWallA, passages::kLow}};
    passages::BridgeMapping b;
    b.name = "Bridge", b.era = 0, b.deck = 1, b.terrains = {{"Dirt", "Water", "Mud"}}, b.cells = {{3, 4, 77, passages::kDeck, passages::kUnmarked}};
    p.ramps = {r}, p.bridges = {b};
    return p;
}

static SavedValues valuesOf() {
    SavedValues v;
    v.bank = "sd0123456789abcdef.bank", v.script = "SV00", v.unit = 119, v.next = 3;
    v.values = {{"v1", "Gold", false, 250, 121}, {"v2", "Met Raynor", true, 1, 145}};
    return v;
}

static TerrainStamp stampOf() {
    TerrainStamp s;
    s.name = "Cliff (north)", s.era = 4, s.width = 3, s.height = 2, s.tiles = {1, 2, 3, 0, 5, 65535}, s.mask = {1, 1, 1, 0, 1, 1}, s.created = 1767132866;
    return s;
}

static std::string settingsText() {
    const std::map<std::string, Settings::Value> v{{"Layout/Volume", int64_t(70)}, {"Negative", int64_t(-3)}, {"Language", std::string("ko \xED\x95\x9C")}, {"Recent", std::vector<std::string>{"a.scx", "C:\\b.scx"}}, {"Empty", std::vector<std::string>{}}};
    const std::map<std::string, std::string> foreign{{"Later", "{\"a\": [1.5, true]}"}};
    return Settings::toText(v, &foreign);
}

static DynamicTriggerOutput outputOf() {
    DynamicTriggerOutput o;
    o.first = 12, o.count = 3, o.crc = 0x89ABCDEF, o.strings = {4, 9}, o.cuwpSlots = {1}, o.wavSlots = {0, 2}, o.switches = {7}, o.deathCounters = {{3, 120}};
    return o;
}

// The project file of a folder with nothing else.
static bool projectFile(const std::string& text, std::string& again, std::string& error) {
    const fs::path f = scratch / "project" / EudProject::kFileName;
    writeAll(f, text);
    EudProject p;
    if (!p.open(f, error) || !p.save(error)) return false;
    again = readAll(f);
    return true;
}

template <class T>
static auto extras(T, const char* file) {  // (dat_extras.h: each has the same functions; `file` for the error)
    return [file](const std::string& text, std::string& again, std::string& error) {
        T t;
        if constexpr (requires { t.loadLines(Bytes{}); }) t.loadLines(bytesOf("Terran Marine\nTerran Ghost\nTerran Vulture\n"));
        writeAll(scratch / file, text);
        if (!t.loadEdits(scratch / file, error)) return false;
        again = t.editsText();
        return true;
    };
}

static std::vector<Format> formats() {
    const std::string v1 = "\"version\": 1", v99 = "\"version\": 99";
    std::vector<Format> all;
    all.push_back({"project/project.stardraft",
                   [] {
                       return std::string("# StarDraft project. Build writes Sample.eds for euddraft from this file.\r\n\r\n[project]\r\nname: Sample\r\nmap: Sample.scx\r\n"
                                          "output: Sample_EUD.scx\r\ndebug: 1\r\ntrace: 1\r\nremake: 1\r\nlater: kept\r\n\r\n[eudTurbo]\r\n\r\n[generated/triggers.eps]\r\n\r\n"
                                          "[scripts/main.eps]\r\n\r\n[MSQC]\r\nKeyDown(A) : keys, 1\r\nNotTyping ; x \\: y : 2\r\n\r\n[laterPlugin]\r\nvalue : 3\r\n");
                   },
                   projectFile, "name: Sample", "name: Sample\r\nformat: 2"});
    all.push_back({"project/triggers.json", triggersText,
                   [](const std::string& text, std::string& again, std::string& error) {
                       TriggerSet s;
                       if (!loadTriggers(text, s, error)) return false;
                       again = s.text();
                       return s.save(scratch / "triggers.json", error);  // (a newer one opens, and is not written)
                   },
                   "\"version\": 9", v99});
    all.push_back({"project/dat/strings.json",
                   [] {
                       StatTxt t;
                       t.loadLines(bytesOf("Terran Marine\nTerran Ghost\nTerran Vulture\n"));
                       t.set(0, "Hero \xEC\x98\x81"), t.set(2, std::string("m\x03") + "Bike");
                       return t.editsText();
                   },
                   extras(StatTxt(), "strings.json"), v1, v99});
    all.push_back({"project/dat/requirements.json",
                   [] {
                       Requirements r;
                       for (int k = 0; k < Requirements::kKinds; ++k) r.set(k, 3, {true, {{0xFF02, 106}, {0xFF01, 0}, {111, 0}}});
                       r.set(0, 5, {false, {}});
                       return r.editsText();
                   },
                   extras(Requirements(), "requirements.json"), v1, v99});
    all.push_back({"project/dat/buttons.json",
                   [] {
                       ButtonSets b;
                       b.set(0, {{1, 228, 0x4282D0, 0x424440, 1, 2, 664, 0}, {9, 10, 0x4283F0, 0x4233F0, 0, 65535, 3, 4}});
                       b.setUnitSet(7, 41);
                       return b.editsText();
                   },
                   extras(ButtonSets(), "buttons.json"), v1, v99});
    all.push_back({"project/dat/unit_display.json",
                   [] {
                       UnitLooks l;
                       UnitLooks::Unit u;
                       u.status = 0x426F50, u.display = 0x4274F0, u.wireframe = 3, u.groupWireframe = 4, u.transportWireframe = 5;
                       l.set(0, u);
                       return l.editsText();
                   },
                   extras(UnitLooks(), "unit_display.json"), v1, v99});
    all.push_back({"project/media.json",
                   [] {
                       ProjectMedia m;
                       m.tracks = {{"Theme", "music/Theme.ogg", 91000}}, m.images = {{"Logo", "dots/Logo.png", 32, 16}}, m.ee3Folder = "TriggerEditor";
                       std::string err;
                       m.save(scratch / "media.json", err);
                       return readAll(scratch / "media.json");
                   },
                   [](const std::string& text, std::string& again, std::string& error) {
                       writeAll(scratch / "media.json", text);
                       ProjectMedia m;
                       if (!m.load(scratch / "media.json", error) || !m.save(scratch / "media.json", error)) return false;
                       again = readAll(scratch / "media.json");
                       return true;
                   },
                   v1, v99});
    all.push_back({"project/aiscripts.json", [] { return aiOf(false).text(); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       ai::Project p;
                       if (!p.fromText(text, error)) return false;
                       again = p.text();
                       return true;
                   },
                   v1, v99});
    const auto notes = [](const std::string& text, std::string& again, std::string& error) {
        MapNotes n;
        if (!MapNotes::parse(bytesOf(text), n)) return error = "not read", false;
        again = textOf(n.serialize());
        return true;
    };
    all.push_back({"map/map-notes-1.json", [] { return textOf(notesOf(true).serialize()); }, notes, v1, v99});
    all.push_back({"map/map-notes.json", [] { return textOf(notesOf(false).serialize()); }, notes, "\"version\": 2", v99});
    all.push_back({"map/layers.bin", [] { return textOf(layersOf().serialize()); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       LayerStack s;
                       if (LayerStack::newer(bytesOf(text))) return error = "newer", false;
                       if (!LayerStack::parse(bytesOf(text), s)) return error = "not read", check(false, "layers.bin is damaged"), false;
                       again = textOf(s.serialize());
                       return true;
                   },
                   "LAY2", "LAY3"});
    all.push_back({"map/layers-base.bin", [] { return textOf(packLayerBase({{"MTXM", {1, 2, 3, 4}}, {"ISOM", {9}}, {"TILE", {}}})); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       std::vector<std::pair<std::string, Bytes>> s;
                       if (!unpackLayerBase(bytesOf(text), s)) return error = "not read", false;
                       again = textOf(packLayerBase(s));
                       return true;
                   },
                   "LAY2", "LAY3"});
    all.push_back({"map/history.bin", [] { return textOf(historyOf().serialize()); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       MapHistory h;
                       bool newer = false;
                       if (!MapHistory::parse(bytesOf(text), h, error, &newer)) {
                           if (!newer) check(false, "history.bin is damaged", error);
                           return false;
                       }
                       again = historyText(h);
                       return true;
                   },
                   std::string("SDHI\x02", 5), std::string("SDHI\x03", 5), false});
    all.push_back({"map/dynamic-triggers.json", [] { return dynamicProgramJson(dynamicOf()); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       DynProgram p;
                       if (!parseDynamicProgram(text, p, error)) return false;
                       again = dynamicProgramJson(p);
                       return true;
                   },
                   "\"version\": 3", v99});
    all.push_back({"map/dynamic-triggers.txt", [] { return outputOf().text(); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       DynamicTriggerOutput o;
                       if (!DynamicTriggerOutput::parse(text, o)) return error = "not read", false;
                       again = o.text();
                       return true;
                   },
                   "dynamic-triggers 1", "dynamic-triggers 99"});
    all.push_back({"user/settings.json", settingsText,  // (the map's map.json has the same form)
                   [](const std::string& text, std::string& again, std::string& error) {
                       std::map<std::string, Settings::Value> v;
                       std::map<std::string, std::string> foreign;
                       if (!Settings::fromText(text, v, &foreign)) return error = "not read", false;
                       again = Settings::toText(v, &foreign);
                       return true;
                   },
                   "", ""});
    all.push_back({"user/stamp.scterrain", [] { return terrainStampText(stampOf()); },  // (a newer one with these fields reads: FMT-86)
                   [](const std::string& text, std::string& again, std::string& error) {
                       TerrainStamp s;
                       if (!parseTerrainStamp(text, s, error)) return false;
                       again = terrainStampText(s);
                       return true;
                   },
                   "", ""});
    all.push_back({"user/ramps.scpass", [] { return passages::toText(passagesOf()); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       passages::Passages p;
                       if (!passages::parse(text, p, error)) return false;
                       again = passages::toText(p);
                       return true;
                   },
                   "\"version\": 2", v99});
    all.push_back({"mod/mod.json", [] { return std::string("{\"version\": 1, \"name\": \"My mod\"}\n"); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       writeAll(scratch / "mod" / ".stardraft" / "mod.json", text);
                       fs::create_directories(scratch / "mod" / "arr");
                       GameMod m;
                       if (!m.open(scratch / "mod", error)) return check(false, "a mod opens", error), false;
                       const std::string name = m.name();
                       if (!m.setName("Other", error) || !m.setName(name, error)) {
                           check(readAll(scratch / "mod" / ".stardraft" / "mod.json") == text, "mod.json of a newer version stays as it is");
                           return false;
                       }
                       again = readAll(scratch / "mod" / ".stardraft" / "mod.json");
                       return true;
                   },
                   v1, v99});
    all.push_back({"mod/maps.json", [] { return std::string("{\"version\": 1, \"maps\": [\n  \"../Maps/One.scx\",\n  \"Two.scm\"\n]}\n"); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       const fs::path file = scratch / "mod" / ".stardraft" / "maps.json";
                       writeAll(file, text);
                       fs::create_directories(scratch / "mod" / "arr");
                       GameMod m;
                       if (!m.open(scratch / "mod", error)) return check(false, "a mod opens", error), false;
                       writeAll(scratch / "mod" / "New.scx", "map");
                       if (!m.addMap(scratch / "Three.scx", error) || !m.removeMap(scratch / "Three.scx", error)) {
                           check(readAll(file) == text, "maps.json of a newer version stays as it is");
                           return false;
                       }
                       again = readAll(file);
                       return true;
                   },
                   v1, v99});
    all.push_back({"mod/values.json", [] { return valuesOf().text(); },
                   [](const std::string& text, std::string& again, std::string& error) {
                       SavedValues v;
                       if (!v.fromText(text, error)) return false;
                       again = v.text();
                       return true;
                   },
                   v1, v99});
    all.push_back({"mod/screens.json",
                   [] {
                       const UiScreen s = screenOf(true);
                       return uiStandInsWrite("", "rez\\gluMain.ui.json", {{"123", &s}});
                   },
                   [](const std::string& text, std::string& again, std::string& error) {
                       UiScreen s = screenOf(true);
                       s.standIns.clear();
                       uiStandInsRead(text, "rez\\gluMain.ui.json", "123", screenOf(false), s);
                       if (s.standIns.empty()) {
                           const UiScreen mine = screenOf(true);
                           check(uiStandInsWrite(text, "rez\\other.ui.json", {{"1", &mine}}) == text, "screens.json of a newer version stays as it is");
                           return error = "not read", false;
                       }
                       again = uiStandInsWrite("", "rez\\gluMain.ui.json", {{"123", &s}});
                       return true;
                   },
                   v1, v99});
    return all;
}

// --- The lists of the blocks -------------------------------------------------------------------------------------------

// Each block with its default values.
static std::string allTriggersText() {
    TriggerSet s;
    TriggerNode t = TriggerSet::newTrigger("All");
    t.conditions.clear();
    std::vector<TriggerCall> values;
    for (const TriggerDef& d : TriggerDef::all()) (d.value ? values : d.condition ? t.conditions : t.actions).push_back(TriggerCall::make(d));
    TriggerNode v = TriggerSet::newTrigger("Values");  // (as actions: only read and written)
    v.actions = values;
    s.roots[2].children = {t, v};
    return s.text();
}
// "type<TAB>choice": the choices of the types that the blocks' values have.
static std::string allChoicesText() {
    std::set<std::string> lines;
    const auto type = [&](const std::string& name) {
        if (const TriggerType* t = triggerType(name))
            for (const TriggerChoice& c : t->choices) lines.insert(name + "\t" + c.code);
    };
    for (const TriggerDef& d : TriggerDef::all())
        for (const TriggerParam& p : d.params) type(p.type);
    for (const std::string& t : TriggerSet::paramTypes()) lines.insert("parameter\t" + t), type(t);
    for (const std::string& t : TriggerSet::variableTypes()) lines.insert("variable\t" + t);
    std::string o;
    for (const std::string& l : lines) o += l + "\n";
    return o;
}
static std::string allDynamicText() {
    DynProgram p;
    DynBlock t;
    t.name = "All";
    for (const DynDef& d : dynamicDefs()) (d.condition ? t.conditions : t.actions).push_back(dynamicNewCall(d));
    p.blocks = {t};
    return dynamicProgramJson(p);
}

static void unknownIn(const std::vector<TriggerCall>& calls, std::string& out, size_t& count) {
    for (const TriggerCall& c : calls) {
        ++count;
        if (!TriggerDef::find(c.def)) out += " " + c.def;
        for (const auto& a : c.extraArgs) out += " " + c.def + "." + a.first;
        for (const auto& l : c.extraLists)
            if (l.first != "values") out += " " + c.def + "." + l.first;
        if (!c.extra.empty()) out += " " + c.def + c.extra;
        for (const auto& l : c.lists) unknownIn(l, out, count);
    }
}

static void checkLists(const fs::path& folder, const std::string& release) {
    std::string err, bad;
    size_t n = 0;
    if (const fs::path f = folder / "blocks" / "triggers.json"; fs::exists(f)) {
        TriggerSet s;
        const bool read = loadTriggers(readAll(f), s, err);
        for (const TriggerNode& r : s.roots)
            for (const TriggerNode& t : r.children) unknownIn(t.conditions, bad, n), unknownIn(t.actions, bad, n);
        check(read && n && bad.empty(), release + ": each of the " + std::to_string(n) + " trigger blocks is known, with its values", err + bad);
    }
    if (const fs::path f = folder / "blocks" / "trigger-choices.txt"; fs::exists(f)) {
        const std::string now = "\n" + allChoicesText();
        std::ifstream in(f, std::ios::binary);
        bad.clear(), n = 0;
        for (std::string l; std::getline(in, l); ++n)
            if (now.find("\n" + l + "\n") == std::string::npos) bad += " [" + l + "]";
        check(n && bad.empty(), release + ": each of the " + std::to_string(n) + " choices of the trigger blocks is known", bad);
    }
    if (const fs::path f = folder / "blocks" / "dynamic-triggers.json"; fs::exists(f)) {
        DynProgram p;
        const bool read = parseDynamicProgram(readAll(f), p, err = {});
        bad.clear(), n = 0;
        for (const DynBlock& b : p.blocks)
            for (const auto* list : {&b.conditions, &b.actions})
                for (const DynCall& c : *list)
                    if (++n; !c.raw.empty()) bad += " " + c.raw;
        check(read && n && bad.empty(), release + ": each of the " + std::to_string(n) + " dynamic trigger blocks is known", err + bad);
    }
    if (const fs::path f = folder / "blocks" / "aiscripts.json"; fs::exists(f)) {
        ai::Project p;
        const bool read = p.fromText(readAll(f), err = {});
        check(read && !p.scripts.empty() && !p.scripts[0].body.empty(), release + ": each AI script block is known", err);
    }
}

// ------------------------------------------------------------------------------------------------------------------------

int main(int argc, char** argv) {
    const bool write = argc > 2 && std::string(argv[1]) == "--write";
    if (argc != (write ? 3 : 2)) return std::fprintf(stderr, "usage: formats_test <new scratch dir> | --write <dir>\n"), 2;
    scratch = write ? fs::temp_directory_path() / "stardraft-formats" : fs::path(argv[1]);
    fs::create_directories(scratch);
    const std::vector<Format> all = formats();
    if (write) {
        const fs::path to = argv[2];
        for (const Format& f : all) writeAll(to / f.file, f.make());
        writeAll(to / "blocks" / "triggers.json", allTriggersText());
        writeAll(to / "blocks" / "trigger-choices.txt", allChoicesText());
        writeAll(to / "blocks" / "dynamic-triggers.json", allDynamicText());
        writeAll(to / "blocks" / "aiscripts.json", aiOf(true).text());
        std::printf("%zu files and the lists of the blocks written to %s\n", all.size(), argv[2]);
        return failures ? 1 : 0;
    }

    std::vector<fs::path> releases;  // "1.0", "1.2", "1.10": the oldest first
    for (const auto& e : fs::directory_iterator(fs::path(STARDRAFT_SOURCE_DIR) / "tools" / "tests" / "data" / "formats"))
        if (e.is_directory()) releases.push_back(e.path());
    const auto numbers = [](const fs::path& p) {
        std::vector<int> out;
        std::stringstream in(p.filename().string());
        for (std::string part; std::getline(in, part, '.');) out.push_back(std::atoi(part.c_str()));
        return out;
    };
    std::sort(releases.begin(), releases.end(), [&](const fs::path& a, const fs::path& b) { return numbers(a) < numbers(b); });
    check(!releases.empty(), "there are samples");

    for (const Format& f : all) {
        std::string made = f.make(), want = made, err, newest;
        if (!f.sameBytes) {
            const bool read = f.read(made, want, err);
            check(read, f.file + ": what is written now reads", err);
        }
        for (const fs::path& r : releases) {
            if (!fs::exists(r / f.file)) continue;
            newest = readAll(r / f.file);
            std::string again;
            err.clear();
            const bool read = f.read(newest, again, err);
            check(read && again == want, r.filename().string() + ": " + f.file + " reads, with all that it has", err.empty() ? difference(want, again) : err);
        }
        check(!newest.empty(), f.file + " has a sample");
        if (f.sameBytes) check(newest == made, f.file + " is written as in the newest sample (else: a new sample, formats.md FMT-104)", difference(newest, made));
        if (f.version.empty()) continue;
        std::string later = made, again;
        const size_t at = later.find(f.version);
        check(at != std::string::npos, f.file + " has its version", made.substr(0, 200));
        if (at == std::string::npos) continue;
        later.replace(at, f.version.size(), f.newer);
        check(!f.read(later, again, err), f.file + " of a newer version is refused");
    }
    for (const fs::path& r : releases) checkLists(r, r.filename().string());

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
