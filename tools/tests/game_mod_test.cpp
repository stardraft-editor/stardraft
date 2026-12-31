// A StarCraft: Remastered mod's folder (include/stardraft/game_mod.h; docs/spec/game-mods.md): the .dat files opened,
// changed, saved and opened again with nothing lost, the files that stay as they are, and the export's layout.
//
// usage: game_mod_test <scratch dir> [install dir]   (the install: also with the game's own .dat files)

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/classic_settings.h"
#include "stardraft/game_mod.h"
#include "stardraft/hd_assets.h"
#include "stardraft/map_file.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_data.h"
#include "stardraft/sprites.h"
#include "stardraft/units.h"
#include "stardraft/mod_loader.h"
#include "stardraft/mod_plugins.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
// `err`: the message of the call that `ok` is from (a reference: read after the call).
static void check(bool ok, const std::string& what, const std::string& err = {}) {
    std::printf("%s  %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), err.empty() ? "" : ": ", err.c_str());
    if (!ok) ++failures;
}

#include "mod_expr_test.inc"
static Bytes read(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(in)), {});
}
static void write(const fs::path& f, const Bytes& b) {
    fs::create_directories(f.parent_path());
    std::ofstream(f, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
// The files of a folder, relative, with "/".
static std::set<std::string> files(const fs::path& folder) {
    std::set<std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(folder))
        if (e.is_regular_file()) out.insert(e.path().lexically_relative(folder).generic_string());
    return out;
}
// Bytes that differ from place to place, so that a value at a wrong place shows.
static Bytes pattern(size_t n, unsigned seed) {
    Bytes b(n);
    for (size_t i = 0; i < n; ++i) b[i] = uint8_t((i * 31 + seed + (i >> 8)) & 0xFF);
    return b;
}
static DatTable table(const DatSchema& s, const Bytes& stock) {
    DatTable t;
    t.setValues(s, stock, stock);
    return t;
}

static void roundTrip(const fs::path& scratch, const DatSchema& s, const Bytes& stock) {
    const fs::path folder = scratch / ("trip-" + s.name);
    std::string err;
    GameMod mod;
    check(GameMod::create(folder, mod, err), s.name + ": a new mod is made", err);
    DatTable t = table(s, stock);
    check(mod.loadTable(t, err) && t.bytes() == stock && mod.saveTable(t, err) && files(folder).empty(), s.name + ": no edits, no file");

    // Every value of every field: a new value, saved, and read back at the same place. The other bytes stay.
    int wrong = 0, values = 0;
    for (const DatField& f : s.fields)
        for (int e = f.first; e <= f.last; ++e) t.set(f, e, (t.stock(f, e) ^ uint32_t(e * 7 + f.index + 1)) & f.maxValue());
    check(mod.saveTable(t, err), s.name + ": saved", err);
    check(files(folder) == std::set<std::string>{"arr/" + s.name + ".dat"} && read(folder / "arr" / (s.name + ".dat")).size() == s.fileSize,
          s.name + ": arr/" + s.name + ".dat, the size of the game's file");
    GameMod again;
    DatTable back = table(s, stock);
    check(again.open(folder, err) && again.loadTable(back, err), s.name + ": opened again", err);
    for (const DatField& f : s.fields)
        for (int e = f.first; e <= f.last; ++e, ++values) wrong += back.value(f, e) != ((t.stock(f, e) ^ uint32_t(e * 7 + f.index + 1)) & f.maxValue());
    check(!wrong && back.bytes() == t.bytes(), s.name + ": " + std::to_string(values) + " values read back, " + std::to_string(wrong) + " wrong");
    check(again.saveTable(back, err) && read(folder / "arr" / (s.name + ".dat")) == t.bytes(), s.name + ": a save with no change keeps the bytes");

    // The mod had the file when it was opened: it stays, also with the game's values.
    back.setBytes(stock);
    check(again.saveTable(back, err) && read(folder / "arr" / (s.name + ".dat")) == stock, s.name + ": the mod's own file stays with the game's values");
    // The mod did not have it when it was opened: it goes when the edits go.
    t.setBytes(stock);
    check(!mod.saveTable(t, err), s.name + ": a file that another program wrote is not removed");
}

// --- The extended format, written here from its description and not with the library's code ---
static void le(Bytes& b, uint32_t v, int size) {
    for (int k = 0; k < size; ++k) b.push_back(uint8_t(v >> (8 * k)));
}
struct Arr {
    int id, size;
    std::vector<uint32_t> values;
};
static Bytes extendedFile(uint32_t entries, uint32_t minor, const std::vector<Arr>& arrays) {
    Bytes b = {'D', 'a', 't', '+'}, body;
    le(b, 1, 2), le(b, minor, 2), le(b, entries, 4), le(b, uint32_t(arrays.size()), 4);
    for (const Arr& a : arrays) {
        le(b, uint32_t(a.id), 2), le(b, a.size == 4 ? 2 : a.size - 1, 2);
        le(b, uint32_t(16 + arrays.size() * 12 + body.size()), 4), le(b, uint32_t(a.values.size() * size_t(a.size)), 4);
        for (uint32_t v : a.values) le(body, v, a.size);
    }
    b.insert(b.end(), body.begin(), body.end());
    return b;
}
// The classic values of a .dat as the format's arrays, with `extra` more entries (99 in each).
static std::vector<Arr> arraysOf(const DatTable& t, int extra) {
    const DatSchema& s = t.schema();
    std::vector<Arr> out;
    for (size_t i = 0; i < s.fields.size(); ++i) {
        const DatField& f = s.fields[i];
        if (f.groupIndex != 1) continue;
        const int id = out.empty() ? 0 : out.back().id + 1;
        if (s.name == "portdata") {
            for (int half = 0; half < 2; ++half) {
                Arr a{int(i) * 2 + half, f.size, {}};
                for (int e = 0; e < 110; ++e) a.values.push_back(t.value(f, e + half * 110));
                out.push_back(a);
            }
            continue;
        }
        if (s.name == "techdata" && id == 4) {  // two 16-bit arrays
            out.push_back({4, 2, std::vector<uint32_t>(size_t(s.entries + extra), 0)});
            out.push_back({5, 2, std::vector<uint32_t>(size_t(s.entries + extra), 0)});
            continue;
        }
        Arr a{id, f.size, {}};
        for (int e = 0; e < s.entries + extra; ++e)
            for (int m = 0; m < f.group; ++m) a.values.push_back(e < s.entries ? t.value(s.fields[i + size_t(m)], e) : 99);
        out.push_back(a);
    }
    return out;
}
static int differs(const Bytes& a, const Bytes& b) {
    int n = a.size() == b.size() ? 0 : 1000000;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) n += a[i] != b[i];
    return n;
}

// The texts of a mod in the older form of the file, rez\stat_txt.xml, which the loader takes before a .json beside it. `made`: with FIRST_UNIT_STRING-261.
static void modXmlTexts(const fs::path& folder, const GameData& game, const StatTxt& made) {
    std::string err;
    const fs::path file = folder / "rez" / "stat_txt.json", xml = folder / "rez" / "stat_txt.xml", korean = folder / "locales" / "koKR" / "Assets" / "rez";
    const auto text = [](const fs::path& f) { const Bytes b = read(f); return std::string(b.begin(), b.end()); };
    const auto put = [](const fs::path& f, const std::string& s) { fs::create_directories(f.parent_path()), write(f, Bytes(s.begin(), s.end())); };
    const auto with = [](std::string s, const std::string& a, const std::string& b) { const size_t at = s.find(a); return at == s.npos ? "no " + a : s.replace(at, a.size(), b); };
    const Bytes json = read(file);
    GameMod mod;
    StatTxt t;
    const std::string damaged = "<strings>\n<string><id>A</id>\n<value>1</string></strings>";
    put(xml, damaged);
    check(mod.open(folder, err) && !mod.loadTexts(t, game, err) && !mod.saveTexts(t, err, &game) && read(file) == json && text(xml) == damaged, "xml: a damaged file stays, and the .json file beside it");
    check(!mod.loadTexts(t, game, err) && err == "stat_txt.xml: line 3 is not valid", "xml: the line of the damage", err);

    // The game's own .xml has the same texts as its .json (but one line of STR_CONSUME_REQ).
    Bytes stock, again;
    game.readFile("locales\\enUS\\Assets\\rez\\stat_txt.xml", stock, err);
    write(xml, stock);
    const int stop = made.find("STR_STOP"), stim = made.find("STR_RSRCH_STIM"), unit = made.find("FIRST_UNIT_STRING-261");
    check(mod.loadTexts(t, game, err) && t.count() == unit && t.changedCount() == 1 && t.changed(t.find("STR_CONSUME_REQ")) && t.rest(1) == made.rest(1), "xml: the game's file has the game's texts", err);
    check(mod.saveTexts(t, err, &game) && read(xml) == stock && mod.textFile() == xml, "xml: no change, the same bytes", err);
    const std::string before = text(xml), was = t.text(stim);
    t.set(1, "A & B <C>\n\x03" "D\\n"), t.set(stop, std::string("x\0Halt", 6));
    const int own = t.add("FIRST_UNIT_STRING-261", 0);
    t.set(own, "Big Marine");
    std::string want = with(before, "<value>Terran Ghost</value>", "<value>A &amp; B &lt;C&gt;\r\n\x03" "D\\n</value>");
    want = with(want, "s\x07\x03S\x01top</value>", "x\x07Halt</value>");
    want = with(want, "</strings>", "    <string>\r\n        <id>FIRST_UNIT_STRING_261</id>\r\n        <value>Big Marine</value>\r\n    </string>\r\n</strings>");
    check(mod.saveTexts(t, err, &game) && text(xml) == want && read(file) == json, "xml: only the changed texts change in the file, and a .json file beside it stays", err);
    t.set(2, "Again");
    check(mod.saveTexts(t, err, &game) && text(xml) == with(want, "<value>Terran Vulture</value>", "<value>Again</value>"), "xml: a second change", err);
    GameMod second;
    StatTxt back;
    check(second.open(folder, err) && second.loadTexts(back, game, err) && back.text(1) == t.text(1) && back.text(stop) == t.text(stop) && back.text(own) == "Big Marine" && back.rest(own) == made.rest(0) && back.text(stim) == was, "xml: read again", err);
    put(xml, before);
    back.set(0, "X");
    check(!second.saveTexts(back, err, &game) && text(xml) == before, "xml: a file that another program changed stays", err);

    // A file from another program: its own form, and one language's from before UTF-8.
    const std::string head = "\xEF\xBB\xBF<?xml version=\"1.0\"?>\n<!-- <a> --><strings>\n<string><id>FIRST_UNIT_STRING_1</id><value>A&#x4;&lt;&apos;& b</value></string>", mid = "<string><value><![CDATA[<Four>]]></value><note a='>'/><id> FIRST_UNIT_STRING_300 </id></string>",
                      tail = "<string><id>MY_OWN_1</id><value/></string></strings>\n";
    put(xml, head + mid + tail);
    check(second.loadTexts(back, game, err) && back.text(1) == "A\x04<'& b" && !back.changed(0) && back.count() == unit + 2 && back.text(back.find("FIRST_UNIT_STRING-300")) == "<Four>" && back.text(back.find("MY_OWN_1")).empty(), "xml: another program's file", err);
    back.set(back.find("MY_OWN_1"), "Mine");
    check(second.saveTexts(back, err, &game) && text(xml) == head + mid + "<string><id>MY_OWN_1</id><value>Mine</value></string></strings>\n", "xml: the rest of it stays", err);
    put(korean / "stat_txt.xml", "<strings><string><id>FIRST_UNIT_STRING</id><value>\xC7\xD1\xB1\xDB</value></string></strings>");
    check(second.loadTexts(back, game, err, "koKR") && back.text(0) == "\xED\x95\x9C\xEA\xB8\x80" && second.textFile("koKR") == korean / "stat_txt.xml", "xml: a Korean file from before UTF-8", err);
    // A change for all languages in the .xml: the Korean list gets a new text too, in its own .xml.
    check(second.loadTexts(back, game, err) && back.add("MOD_STRING-9", 3) >= 0 && second.saveTexts(back, err, &game) && text(xml).find("<id>MOD_STRING-9</id>") != std::string::npos && text(korean / "stat_txt.xml").find("<id>MOD_STRING-9</id>") != std::string::npos &&
              !fs::exists(korean / "stat_txt.json"), "xml: a new text goes into each language's file", err);
    fs::remove(xml), fs::remove_all(folder / "locales");
    check(second.loadTexts(back, game, err) && second.textFile() == file, "xml: without it, the .json file counts again", err);
}

// The requirement lists and the button sets of a mod.
// The texts of a mod: rez\stat_txt.json.
static void modTexts(const fs::path& scratch, const GameData& game) {
    std::string err;
    const fs::path folder = scratch / "texts", file = folder / "rez" / "stat_txt.json";
    GameMod mod;
    StatTxt t, tbl;
    check(GameMod::create(folder, mod, err) && mod.loadTexts(t, game, err) && tbl.load(game, err), "texts: the game's", err);
    int wrong = 0;
    for (int i = 0; i < tbl.count() && i < t.count(); ++i) wrong += t.text(i) != tbl.text(i);
    check(t.count() > tbl.count() && !t.changedCount() && wrong < 40, "texts: they are stat_txt.tbl's, with more at the end", std::to_string(t.count()) + ", other: " + std::to_string(wrong));
    Bytes stock;
    game.readFile("locales\\enUS\\Assets\\rez\\stat_txt.json", stock, err);
    check(t.modFile() == stock && t.asLoaded() && mod.saveTexts(t, err) && !fs::exists(file), "texts: no change, no file", err);
    const std::string odd = "a\\b \"q\"\n\x03" "C\x01 \xC3\xB6";
    const int stop = t.find("STR_STOP");
    check(stop >= 0 && t.text(stop) == std::string("s\0\3S\1top", 8), "texts: a button's type 0");
    t.set(0, odd), t.set(stop, std::string("x\0Halt", 6));
    const int unit = t.add("FIRST_UNIT_STRING-261", 0), other = t.add("", stop);
    t.set(unit, "Big Marine");
    check(unit == t.count() - 2 && other == unit + 1 && mod.saveTexts(t, err) && fs::exists(file), "texts: changed and new ones", err);
    check(t.add("FIRST_UNIT_STRING-261", 1) == unit && t.text(unit) == "Big Marine" && t.count() == other + 1, "texts: a key that is there");
    const Bytes written = read(file);
    const std::string s(written.begin(), written.end());
    check(s.find("Big Marine\\\\u0000*\\\\u0000Ground Units") != std::string::npos && s.find("\"x\\\\u0007Halt\"") != std::string::npos, "texts: written as the game has them");
    GameMod second;
    StatTxt back;
    check(second.open(folder, err) && second.loadTexts(back, game, err) && back.count() == t.count() && back.text(0) == odd && back.text(stop) == t.text(stop) &&
              back.text(unit) == "Big Marine" && back.find("FIRST_UNIT_STRING-261") == unit && back.changed(0) && !back.changed(1), "texts: read again", err);
    check(back.modFile() == written && back.asLoaded(), "texts: written again, the same bytes");
    const std::string edits = t.editsText();
    t.setEditsText("", err);
    check(t.count() == unit && t.asLoaded() && t.find("FIRST_UNIT_STRING-261") < 0 && mod.saveTexts(t, err) && !fs::exists(file), "texts: all undone, the file goes", err);
    err.clear();
    check(t.setEditsText(edits, err) && t.modFile() == written && mod.saveTexts(t, err), "texts: done again", err);
    // A file from another program: one line, single escapes, another field, a comma at the end, and an entry with no text.
    const std::string own = "[{\"id\":\"x\",\"n\":[1,{\"a\":null}],\"Key\":\"FIRST_UNIT_STRING\",\"Value\":\"One\\u0000*\"},{\"Key\":\"K\"},{\"Key\":\"MINE\",\"Value\":\"a\\u0007Go\"},]";
    write(file, Bytes(own.begin(), own.end()));
    check(!mod.saveTexts(back, err) || read(file).size() == own.size(), "texts: a file that another program changed stays", err);
    check(second.loadTexts(back, game, err) && back.count() == unit + 1 && back.text(0) == "One" && back.text(1) == t.text(1) && back.text(unit) == std::string("a\0Go", 4) && back.modFile().size() == own.size(), "texts: another program's file", err);
    back.set(0, "Two"), back.set(1, "Three"), back.add("NEW", unit);
    const Bytes b = back.modFile();
    const std::string now(b.begin(), b.end());
    check(now.starts_with("[{\"id\":\"x\",\"n\":[1,{\"a\":null}],\"Key\":\"FIRST_UNIT_STRING\",\"Value\":\"Two\\\\u0000*\"},{\"Key\":\"K\"},{\"Key\":\"MINE\",\"Value\":\"a\\u0007Go\"}") && now.ends_with(",]"),
          "texts: the rest of it stays", now);
    check(second.loadTexts(back, game, err), "texts: read again", err);
    back.set(0, "Two");
    modXmlTexts(folder, game, t);
    write(file, Bytes{'[', '{', 'x'});
    check(!second.loadTexts(back, game, err) && !second.saveTexts(back, err) && read(file).size() == 3, "texts: a damaged file stays", err);
}

static void requirementsAndButtons(const fs::path& scratch, const GameData& game) {
    std::string err;
    const fs::path folder = scratch / "requirements";
    GameMod mod;
    check(GameMod::create(folder, mod, err), "requirements: a new mod", err);
    std::vector<std::unique_ptr<DatTable>> own;
    std::vector<DatTable*> all;
    std::map<std::string, DatTable*> of;
    for (const DatSchema& s : DatSchema::all()) {
        own.push_back(std::make_unique<DatTable>());
        check(own.back()->load(game, s, err) && mod.loadTable(*own.back(), err), "requirements: " + s.name, err);
        all.push_back(own.back().get()), of[s.name] = all.back();
    }
    // Samase's default lists are the game's, but for two orders (Tatti 3 gives these a list, as it has no "always").
    const Requirements stock;
    Requirements reqs;
    reqs.startMod();
    std::set<std::string> other;
    for (int k = 0; k < Requirements::kKinds; ++k) {
        std::vector<RequirementList> lists;
        check(of[Requirements::kind(k).dat]->requirementLists(k, lists, err) && int(lists.size()) >= Requirements::kind(k).entries, std::string("requirements: the default lists, ") + Requirements::kind(k).name, err);
        for (int e = 0; e < Requirements::kind(k).entries && e < int(lists.size()); ++e)
            if (!(lists[size_t(e)] == stock.stock(k, e))) other.insert(std::string(Requirements::kind(k).name) + " " + std::to_string(e));
        reqs.setModLists(k, std::move(lists));
    }
    std::string names;
    for (const std::string& o : other) names += o + ", ";
    check(other == std::set<std::string>{"orders 102", "orders 36"}, "requirements: the default lists are the game's but for two orders", names);
    check(!reqs.changedCount() && reqs.editsText().empty(), "requirements: no change at first");
    // Samase's default button sets are the game's, by units.dat's Button Set: this proves the numbers of the functions.
    ButtonSets buttons;
    const ButtonSets gameSets;
    check(mod.loadButtons(buttons, err) && buttons.count() == 99 && buttons.set(0).empty() && !buttons.changedCount(), "buttons: the default sets", err);
    const std::vector<uint32_t> setOf = DatTable::extendedDefault("units", 0x44);
    names.clear();
    for (int u = 0; u < ButtonSets::kSets && u < int(setOf.size()); ++u)
        if (buttons.set(int(setOf[size_t(u)])) != gameSets.stock(u)) names += std::to_string(u) + ", ";
    check(names.empty(), "buttons: the default sets are the game's", names);

    check(!of["units"]->setRequirementLists(0, reqs.lists(0), err), "requirements: not into a classic file", err);
    check(mod.extend(all, err), "requirements: the extended set", err);
    // A save with no change of the model writes nothing; the file is the one that extend made.
    const fs::path file = folder / "arr" / "buttons.dat";
    const Bytes made = read(file);
    check(buttons.modFile() == made && mod.saveButtons(buttons, err) && read(file) == made, "buttons: written as Tatti 3 writes them", err);
    // Each kind: a list with every step, an empty one, none, and the rest as they were.
    for (int k = 0; k < Requirements::kKinds; ++k) {
        DatTable& t = *of[Requirements::kind(k).dat];
        const std::string name = std::string("requirements: ") + Requirements::kind(k).name;
        const Bytes before = t.bytes();
        std::vector<RequirementList> lists, back;
        check(t.requirementLists(k, lists, err) && t.setRequirementLists(k, lists, err), name + ": written again", err);
        check(t.requirementLists(k, back, err) && back == lists, name + ": the same lists", err);
        lists[1] = {true, {{0xFF02, 7}, {0xFF01}, {300}, {0xFF40, 260, 12}, {0xFF41, 9}, {0xFF25, 3}, {0xFF1F}, {5}, {0xFFFF}, {0xFF20}, {6}, {0xFFFF}, {0xFF21}, {8}}};
        lists[2] = {true, {}}, lists[3] = {false, {}};
        check(t.setRequirementLists(k, lists, err) && t.requirementLists(k, back, err) && back == lists, name + ": every kind of step, an empty list and none", err);
        int wrong = 0;
        DatTable old = t;
        old.setBytes(before);
        for (size_t i = 0; i < t.schema().fields.size(); ++i) {  // (each file has its own places)
            const DatField &f = t.schema().fields[i], &g = old.schema().fields[i];
            for (int e = f.first; e <= f.last; ++e) wrong += t.value(f, e) != old.value(g, e);
        }
        check(!wrong, name + ": the other values stay");
        check(t.requirementLists(k == 2 ? 3 : k == 3 ? 2 : k, back, err), name + ": the other list of the file", err);
        check(mod.saveTable(t, err), name + ": saved", err);
        DatTable again;
        GameMod second;
        check(again.load(game, *DatSchema::find(t.schema().name), err) && second.open(folder, err) && second.loadTable(again, err) && again.requirementLists(k, back, err) && back == lists,
              name + ": opened again", err);
        t.setBytes(before);
        check(t.bytes() == before && mod.saveTable(t, err), name + ": undone", err);
        const RequirementList leveled = std::exchange(lists[1], {true, {{5}, {0xFFFF}, {0xFF20}, {6}}});
        check(!t.setRequirementLists(k, lists, err) && t.bytes() == before, name + ": an End that would cut the list is refused", err);
        lists[1] = leveled;
        {
            Requirements two;
            two.startMod();
            const size_t had = lists.size();
            auto with = lists;
            with.resize(std::max(had, size_t(300)), RequirementList{true, {{5}}}), two.setModLists(k, with);
            two.setModLists(k, lists);
            with.back() = {true, {{6}}}, two.setModLists(k, with);
            check(two.stock(k, int(with.size()) - 1) == with.back(), name + ": Default of an entry made again after Undo");
        }
        lists.pop_back();
        check(!t.setRequirementLists(k, lists, err), name + ": a list for each entry", err);
        std::vector<RequirementList> big(size_t(t.schema().entries), RequirementList{true, std::vector<RequirementOp>(2000, RequirementOp{5})});
        check(!t.setRequirementLists(k, big, err) && t.bytes() == before, name + ": too many steps are refused", err);
    }
    // A new unit has the list of the unit that it is a copy of, and its own when it changes.
    {
        DatTable& t = *of["units"];
        check(t.addEntry(0, err), "requirements: a new unit", err);
        std::vector<RequirementList> lists, back;
        t.requirementLists(0, lists, err);
        check(lists.size() == 262 && lists[261] == lists[0], "requirements: a new unit has the list of its original");
        lists[261].ops.push_back({111});
        check(t.setRequirementLists(0, lists, err) && t.requirementLists(0, back, err) && back == lists && !(back[261] == back[0]), "requirements: the new unit's own list", err);
    }
    // Button sets: a new one, its buttons, the functions that only Samase has, and undo.
    const int set = buttons.addSet(1);
    check(set == 99 && buttons.set(99) == buttons.set(1) && !buttons.changed(99), "buttons: a new set");
    std::vector<Button> bs = buttons.set(99);
    bs.push_back({9, 300, 70, ButtonSets::actions()[59].address, 60, 260, 1500, 1501});
    buttons.set(99, bs);
    check(buttons.changed(99) && mod.saveButtons(buttons, err), "buttons: saved", err);
    ButtonSets back;
    GameMod second;
    check(second.open(folder, err) && second.loadButtons(back, err) && back.count() == 100 && back.set(99) == bs && back.set(1) == buttons.set(1) && back.modFile() == read(file), "buttons: opened again", err);
    check(buttons.setModFile(made, err) && buttons.count() == 99 && !buttons.changedCount() && mod.saveButtons(buttons, err) && read(file) == made, "buttons: undone", err);
    // Another program changed the file; damaged files.
    write(file, back.modFile());
    bs = buttons.set(1), bs.pop_back(), buttons.set(1, bs);
    check(!mod.saveButtons(buttons, err) && read(file) == back.modFile(), "buttons: not over another program's file", err);
    for (size_t cut : {size_t(3), size_t(40), made.size() / 2, made.size() - 1}) {
        ButtonSets b;
        check(!b.setModFile(Bytes(made.begin(), made.begin() + long(cut)), err) && b.count() == ButtonSets::kSets && !b.mod(), "buttons: a file cut at " + std::to_string(cut), err);
    }
}

static void extendedTrip(const fs::path& scratch, const DatSchema& s, const Bytes& stock) {
    std::string err;
    const DatTable classic = table(s, stock);
    const int extra = s.name == "portdata" ? 0 : s.name == "units" ? 38 : 5;  // (units 228 to 260 are reserved)
    const uint32_t entries = s.name == "portdata" ? 110 : uint32_t(s.entries + extra);
    std::vector<Arr> arrays = arraysOf(classic, extra);
    if (s.name == "units") {  // extended fields, a list with its places and lengths, the requirements
        for (int id : {0x42, 0x44, 0x54}) arrays.push_back({id, 2, std::vector<uint32_t>(entries, uint32_t(id))});
        arrays.push_back({0x40, 2, {0, 7, 0xffff}});
        arrays.push_back({0x4e, 2, std::vector<uint32_t>(entries, 0)}), arrays.push_back({0x4f, 2, std::vector<uint32_t>(entries, 1)});
        arrays.push_back({0x50, 2, {1}}), arrays.push_back({0x51, 4, {60}}), arrays.push_back({0x52, 2, {4}});
        arrays[0].size = 2;  // Graphics with 16 bits: flingy entries above 255
    }
    if (s.name != "portdata") std::reverse(arrays.begin(), arrays.end());  // (the arrays can be in any order)
    const Bytes file = extendedFile(entries, 7, arrays);
    const fs::path folder = scratch / ("ext-" + s.name), path = folder / "arr" / (s.name + ".dat");
    write(path, file);
    GameMod mod;
    DatTable t = table(s, stock);
    check(mod.open(folder, err) && mod.loadTable(t, err) && t.extended() && t.schema().entries == s.entries + extra, s.name + " extended: opened", err);
    int wrong = 0, values = 0;
    for (const DatField& f : t.schema().fields) {
        const DatField* c = nullptr;
        for (const DatField& x : s.fields)
            if (x.index == f.index) c = &x;
        for (int e = f.first; e <= f.last; ++e, ++values)
            wrong += c ? t.value(f, e) != (c->covers(e) ? classic.value(*c, e) : e < s.entries ? 0u : 99u) : t.value(f, e) != uint32_t(f.index - 1000);
    }
    check(!wrong, s.name + " extended: " + std::to_string(values) + " values, " + std::to_string(wrong) + " wrong");
    // (0 where the classic file has no value; the bytes of the lists' places are not a classic field's)
    check(!t.changedCount() && mod.saveTable(t, err) && read(path) == file, s.name + " extended: a save with no change keeps the bytes", err);
    // One value changes only its own bytes; undone, the file is as it was. A new value of each field, read back.
    const DatField& first = t.schema().fields[0];
    const uint32_t was = t.value(first, 1);
    t.set(first, 1, was ^ 1);
    check(mod.saveTable(t, err) && differs(read(path), file) == 1 && t.changedCount() == 1, s.name + " extended: an edit changes its bytes only");
    t.setBytes(file);
    check(mod.saveTable(t, err) && read(path) == file && !t.changedCount(), s.name + " extended: undone");
    for (const DatField& f : t.schema().fields)
        for (int e = f.first; e <= f.last; ++e) t.set(f, e, (t.stock(f, e) ^ uint32_t(e * 7 + f.index + 1)) & f.maxValue());
    GameMod again;
    DatTable back = table(s, stock);
    check(mod.saveTable(t, err) && again.open(folder, err) && again.loadTable(back, err), s.name + " extended: all values changed and opened again", err);
    wrong = 0;
    for (const DatField& f : back.schema().fields)
        for (int e = f.first; e <= f.last; ++e) wrong += back.value(f, e) != ((t.stock(f, e) ^ uint32_t(e * 7 + f.index + 1)) & f.maxValue());
    check(!wrong && back.bytes() == t.bytes(), s.name + " extended: " + std::to_string(wrong) + " wrong");
    t.setBytes(file);
    const Bytes c = t.classicBytes();
    wrong = 0;
    DatTable down = table(s, stock);
    down.setBytes(c);
    for (const DatField& f : t.schema().fields)
        for (const DatField& x : s.fields)
            if (x.index == f.index)
                for (int e = x.first; e <= x.last; ++e) wrong += down.value(x, e) != classic.value(x, e);
    check(!wrong, s.name + " extended: the classic layout of it has the same values");

    // A new entry: the values of the one it is a copy of, with the other entries and the lists as they were.
    std::string why;
    if (s.name == "portdata") return check(!t.canAddEntry(why), s.name + " extended: no new entry", why);
    check(t.addEntry(1, err) && t.schema().entries == s.entries + extra + 1, s.name + " extended: a new entry", err);
    wrong = 0;
    DatTable old = table(s, stock);
    old.setExtended(file, err);
    for (const DatField& f : old.schema().fields) {
        const DatField* n = t.field(f.name);
        for (int e = f.first; e <= f.last; ++e) wrong += t.value(*n, e) != old.value(f, e);
        wrong += t.value(*n, n->last) != old.value(f, 1) || n->last != f.last + 1;
    }
    check(!wrong, s.name + " extended: a copy at the end, " + std::to_string(wrong) + " wrong");
    std::vector<Arr> want = arrays;
    for (Arr& a : want) {
        const size_t per = a.values.size() / entries;
        if (a.values.size() < entries) continue;  // (a list's data)
        for (size_t k = 0; k < per; ++k) a.values.push_back(a.values[per + k]);
    }
    check(t.bytes() == extendedFile(entries + 1, 7, want), s.name + " extended: the file is as the format says, with its version");
    // The new entry removed: the file as it was. The game's entries and the reserved ones stay.
    check(t.canRemoveLast() && t.removeLast(err) && t.bytes() == file && t.schema().entries == s.entries + extra, s.name + " extended: the new entry removed", err);
    while (t.canRemoveLast() && t.removeLast(err)) {}
    check(t.schema().entries == std::max(s.entries, t.reserved().first + t.reserved().second) && !t.removeLast(why), s.name + " extended: the game's and the reserved entries stay", why);
    t.setBytes(file);
    check(t.bytes() == file && t.schema().entries == s.entries + extra, s.name + " extended: the removed entries undone");

    // A file with no more entries than the game's: a new one never takes the place of a reserved one.
    DatTable few = table(s, stock);
    check(few.setExtended(extendedFile(uint32_t(s.entries), 7, arraysOf(classic, 0)), err), s.name + " extended: the game's entries only", err);
    if (s.name == "units" || s.name == "upgrades" || s.name == "techdata") return check(!few.addEntry(1, why), s.name + " extended: no new entry in a reserved place", why);
    const int at = s.entries + (s.name == "weapons" ? 1 : 0);
    check(few.addEntry(1, err) && few.schema().entries == at + 1 && few.value(few.schema().fields[0], at) == classic.value(s.fields[0], 1), s.name + " extended: the new entry after the reserved one", err);
    if (s.name == "weapons") check(few.value(*few.field("Damage Upgrade"), 130) == 60, "weapons extended: weapon 130 has no upgrade");
}

// A map's data with a mod on top (stardraft/mod_data.h): names, sizes, new units, graphics, lighting.
void mapData(const fs::path& scratch, const GameData& game) {
    std::string err;
    UnitTypes stockTypes;
    UnitSprites stockSprites;
    check(stockTypes.load(game, err) && stockSprites.load(game, err), "map data: the game's units load", err);
    const fs::path folder = scratch / "map-data";
    GameMod mod;
    check(GameMod::create(folder, mod, err), "map data: a new mod", err);
    std::vector<std::unique_ptr<DatTable>> tables;
    std::vector<DatTable*> list;
    std::map<std::string, DatTable*> by;
    for (const DatSchema& s : DatSchema::all()) {
        auto t = std::make_unique<DatTable>();
        check(t->load(game, s, err) && mod.loadTable(*t, err), "map data: " + s.name, err);
        by[s.name] = t.get(), list.push_back(t.get()), tables.push_back(std::move(t));
    }
    const auto get = [&](const char* dat, const char* field, int entry) { return int(by[dat]->value(*by[dat]->field(field), entry)); };
    const int marine[4] = {0, get("units", "Graphics", 0), get("flingy", "Sprite", get("units", "Graphics", 0)), stockSprites.imageFor(0)};  // (units, flingy, sprites, images)
    const int ghostFlingy = get("units", "Graphics", 1);
    const auto set = [&](const char* dat, const char* field, int entry, uint32_t v) { by[dat]->set(*by[dat]->field(field), entry, v); };
    set("units", "Hit Points", 0, 99 * 256), set("units", "Unit Size Left", 0, 31), set("units", "Graphics", 0, uint32_t(ghostFlingy));
    check(mod.saveTable(*by["units"], err), "map data: a classic file", err);
    GameData data;
    check(mod_data::open(data, game, folder, err) && mod_data::folderOf(data) == folder && !data.isClassic(), "map data: opens", err);
    check(mod_data::folderOf(game).empty() && !mod_data::table(game, "units"), "map data: the game's own data is no mod's");
    UnitTypes types;
    UnitSprites sprites;
    check(types.load(data, err) && types.size() == 228 && types[0].hitPoints == 99 * 256 && types[0].sizeLeft == 31, "map data: a changed unit", err);
    check(types[0].name == stockTypes[0].name && types[1].hitPoints == stockTypes[1].hitPoints, "map data: the rest is the game's");
    check(sprites.load(data, err) && sprites.imageFor(0) == stockSprites.imageForSprite(uint16_t(by["flingy"]->value(*by["flingy"]->field("Sprite"), ghostFlingy))) &&
              sprites.imageFor(0) != stockSprites.imageFor(0) && sprites.imageFor(1) == stockSprites.imageFor(1),
          "map data: a changed unit's graphics", err);

    {
        // Files for languages: English, the plain one, the only other one (languagePlace).
        const fs::path many = scratch / "map-languages";
        const auto put = [&](const char* name, const std::string& t) { fs::create_directories((many / name).parent_path()), std::ofstream(many / name, std::ios::binary) << t; };
        const auto unit = [](const char* name) { return std::string("[{\"id\":\"FIRST_UNIT_STRING\",\"Key\":\"FIRST_UNIT_STRING\",\"Value\":\"") + name + "\"}]"; };
        put("locales/deDE/Assets/a.txt", "de"), put("locales/koKR/Assets/b.txt", "ko"), put("locales/deDE/Assets/b.txt", "de"), put("locales/koKR/Assets/c.txt", "ko"), put("c.txt", "plain"), put("d.txt", "plain"), put("locales/enUS/Assets/d.txt", "en");
        put("arr/units.dat", "x"), put("locales/koKR/Assets/rez/stat_txt.json", unit("Hangul")), put("rez/stat_txt.json", unit("Plain"));
        GameData l;
        UnitTypes t;
        const auto text = [&](const char* n) {
            Bytes b;
            std::string no;
            return l.readFile(n, b, no) ? std::string(b.begin(), b.end()) : "(none)";
        };
        check(mod_data::open(l, game, many, err) && text("a.txt") == "de" && text("b.txt") == "(none)" && text("c.txt") == "plain" && text("d.txt") == "en", "map data: the order of the languages", err);
        check(t.load(l, err) && t[0].name == "Plain", "map data: the names for all languages", err);
        put("rez/stat_txt.json", "[\n]\n");
        check(mod_data::open(l, game, many, err) && t.load(l, err) && t[0].name == stockTypes[0].name, "map data: an empty list keeps the names of another language away", err);
    }

    // The extended set, with a new unit whose graphics are new entries all the way.
    check(mod.extend(list, err), "map data: the extended set", err);
    const int none = by["units"]->schema().entries;
    const char* const chain[4] = {"units", "flingy", "sprites", "images"};
    for (int k = 0; k < 4; ++k) check(by[chain[k]]->addEntry(marine[k], err), std::string("map data: a new entry in ") + chain[k], err);
    const int unit = by["units"]->schema().entries - 1, flingy = by["flingy"]->schema().entries - 1, sprite = by["sprites"]->schema().entries - 1,
              image = by["images"]->schema().entries - 1;
    std::printf("     new unit %d (from %d), flingy %d, sprite %d, image %d\n", unit, none, flingy, sprite, image);
    set("units", "Graphics", unit, uint32_t(flingy)), set("flingy", "Sprite", flingy, uint32_t(sprite)), set("sprites", "Image File", sprite, uint32_t(image));
    set("units", "Hit Points", unit, 12345);
    set("units", "Graphics", 2, uint32_t(flingy)), set("units", "Ground Weapon", 2, 131);  // (new entries: the classic files, which the simulation reads, have none)
    for (DatTable* t : list) check(mod.saveTable(*t, err), "map data: saves " + t->schema().name, err);
    write(folder / "rez" / "stat_txt.json", [&] {
        const std::string j = "[{\"id\":\"1\",\"Key\":\"FIRST_UNIT_STRING\",\"Value\":\"Space Marine\\u0000*\\u0000Ground Units\"},"
                              "{\"id\":\"2\",\"Key\":\"FIRST_UNIT_STRING-" + std::to_string(unit) + "\",\"Value\":\"Vulture Rider\\\\u0000New\\\\u0000Ground Units\"}]";
        return Bytes(j.begin(), j.end());
    }());
    write(folder / "samase" / "plugins", [] { const std::string s = "samase/mtl.dll\n"; return Bytes(s.begin(), s.end()); }());
    write(folder / "samase" / "mtl.ini", [] { const std::string s = "[lighting]\r\nstart = (1.0, 0.25, 0.5)\r\nend = (0.5, 0.75, 1.5)\r\ncycle = 100\r\n"; return Bytes(s.begin(), s.end()); }());
    const uint64_t before = data.generation();
    check(mod_data::open(data, game, folder, err) && data.generation() != before, "map data: opens again", err);
    check(types.load(data, err) && int(types.size()) == unit + 1 && types[uint16_t(unit)].hitPoints == 12345, "map data: the new unit", err);
    check(types[0].name == "Space Marine" && types[0].subtitle.empty() && types[uint16_t(unit)].name == "Vulture Rider" && types[uint16_t(unit)].subtitle == "New" &&
              types[230].name.empty() && types.findByName("Space Marine") == 0,
          "map data: names of stat_txt.json");
    check(sprites.load(data, err) && sprites.imageFor(uint16_t(unit)) == image && sprites.grp(image) != nullptr && sprites.scriptId(image) == stockSprites.scriptId(marine[3]),
          "map data: the new unit's graphics", err);
    {
        const DatSchema& s = *DatSchema::find("units");
        const auto valueOf = [&](const GameData& from, const char* field) {
            DatTable t;
            Bytes b;
            if (!t.load(game, s, err) || !from.readFile("arr\\units.dat", b, err)) return -1;
            t.setBytes(b);
            return int(t.value(*t.field(field), 2));
        };
        check(valueOf(data, "Graphics") == valueOf(game, "Graphics") && valueOf(data, "Ground Weapon") == 130, "map data: no new flingy or weapon in the classic units.dat", err);
        check(types[uint16_t(unit + 1)].name.empty() && stockTypes[uint16_t(unit)].hitPoints == 0, "map data: a unit past the last one is a blank type");
    }
    SettingDefaults settings;
    check(settings.load(data, err) && settings.units.units[0].hitPoints == 99 * 256, "map data: the settings pages", err);
    AnimImage art, same;
    const int shown = 0;
    check(loadAnimImage(data, shown, GraphicsQuality::HD2, art, err) && art.texScale == 0.5f, "map data: the game's HD art", err);
    // The mod's HD art of one image, for the game's and the new image, in both qualities.
    Bytes hd;
    char name[32];
    const int ghost = stockSprites.imageFor(1);  // (as many frames as the Marine's: a picture that the Marine's script can show)
    std::snprintf(name, sizeof name, "anim\\main_%03d.anim", ghost);
    check(game.readFile(name, hd, err), "map data: an .anim of the game", err);
    std::snprintf(name, sizeof name, "main_%03d.anim", image);
    write(folder / "anim" / "main_000.anim", hd), write(folder / "ANIM" / name, hd);
    check(mod_data::open(data, game, folder, err), "map data: opens with art", err);
    for (const GraphicsQuality q : {GraphicsQuality::HD, GraphicsQuality::HD2})
        for (const int i : {0, image})
            check(loadAnimImage(data, i, q, art, err) && loadAnimImage(game, ghost, GraphicsQuality::HD, same, err) && art.texScale == 1 && art.diffuse.data == same.diffuse.data,
                  "map data: the mod's art of image " + std::to_string(i) + " in " + qualityName(q), err);
    check(loadAnimImage(data, 1, GraphicsQuality::HD2, art, err) && art.texScale == 0.5f, "map data: other art is the game's", err);
    // The SD file: the same boxes and frames as the game's .grp.
    Bytes sd;
    check(game.readFile("SD\\mainSD.anim", sd, err), "map data: the SD art", err);
    std::printf("     SD\\mainSD.anim: %zu bytes, scale %d, %d images\n", sd.size(), int(sd[4]), int(sd[10] | sd[11] << 8));
    int looked = 0, alike = 0;
    for (int i = 0; i < 999; ++i) {
        AnimImage a;
        const Grp* g = stockSprites.grp(i);
        if (!g || !readAnimImage(sd, "mainSD", i, a, err)) continue;
        ++looked, alike += a.boxWidth == g->width * 4 && a.boxHeight == g->height * 4 && a.frames.size() == g->frames.size() && !a.frames.empty() &&
                           a.frames[0].width == g->frames[0].width * 4 && a.frames[0].xOff == g->frames[0].x * 4;
        if (i < 3) std::printf("     image %d: box %dx%d (grp %dx%d), frame %dx%d at %d,%d (grp %dx%d at %d,%d), texture %dx%d, mask %dx%d\n", i, a.boxWidth / 4, a.boxHeight / 4, g->width, g->height,
                               a.frames[0].width / 4, a.frames[0].height / 4, a.frames[0].xOff / 4, a.frames[0].yOff / 4, g->frames[0].width, g->frames[0].height, g->frames[0].x, g->frames[0].y,
                               a.diffuse.width, a.diffuse.height, a.teamColor.width, a.teamColor.height);
    }
    std::printf("     SD art: %d images, %d like their .grp\n", looked, alike);
    check(readAnimImage(sd, "mainSD", 0, art, err) && art.teamColor.width == 260 && art.teamColor.data.size() == 65 * 39 * 8, "map data: the SD art's team colors", err);
    check(looked > 700, "map data: the SD art reads");
    check(!readAnimImage(std::span(sd).first(400), "mainSD", 0, art, err) && !readAnimImage(std::span(sd).first(sd.size() / 50), "mainSD", 500, art, err), "map data: a cut file is refused");
    // Lighting.
    const auto light = mod_data::lighting(data);
    check(light && light->at(0) == std::array<float, 3>{0.5f, 0.75f, 1.5f} && std::abs(light->at(50)[0] - 1.0f) < 0.01f && std::abs(light->at(50)[1] - 0.25f) < 0.01f, "map data: lighting");
    check(!mod_plugins::lighting("[orders]\n") && mod_plugins::lighting("[lighting]\n") && !mod_plugins::lighting("[lighting]\nstart = 5\n"), "lighting: none, white, damaged");
    check(mod_data::hasLighting(data) && !mod_data::hasLighting(game), "map data: the mod has mtl");
    write(folder / "samase" / "mtl.ini", [] { const std::string s = "[lighting]\nend = (2.0, 1.0, 1.0)\n"; return Bytes(s.begin(), s.end()); }());
    const uint64_t kept = data.generation();
    mod_data::readLighting(data);
    check(mod_data::lighting(data) && mod_data::lighting(data)->at(0) == std::array<float, 3>{2.0f, 1.0f, 1.0f} && data.generation() == kept, "map data: the lighting alone is read again");
    // A damaged file: the game's units and a note.
    const fs::path bad = scratch / "map-data-bad";  // (map-data stays good: a mod to look at in the program)
    fs::copy(folder, bad, fs::copy_options::recursive);
    write(bad / "arr" / "units.dat", Bytes(100, 7));
    check(mod_data::open(data, game, bad, err) && types.load(data, err) && types.size() == 228 && types[0].hitPoints == stockTypes[0].hitPoints && mod_data::notes(data).size() == 1,
          "map data: a damaged file gives the game's units and a note", err);
}

// The files of a map that count before the mod's: beside a mission's map, and in a map's archive.
void missionData(const fs::path& scratch, const GameData& game) {
    std::string err;
    const auto text = [](const std::string& s) { return Bytes(s.begin(), s.end()); };
    const DatSchema &u = *DatSchema::find("units"), &w = *DatSchema::find("weapons"), &im = *DatSchema::find("images");
    const auto fileWith = [&](const DatSchema& s, const char* field, int entry, uint32_t v) {
        DatTable t;
        check(t.load(game, s, err), "mission: " + s.name, err);
        t.set(*t.field(field), entry, v);
        return t.bytes();
    };
    const fs::path folder = scratch / "mission-mod", mission = folder / "campaign" / "terran" / "terran01", map = mission / "staredit" / "scenario.chk";
    GameMod mod;
    check(GameMod::create(folder, mod, err), "mission: a new mod", err);
    std::vector<std::unique_ptr<DatTable>> tables;
    std::vector<DatTable*> list;
    for (const DatSchema& s : DatSchema::all()) {
        auto t = std::make_unique<DatTable>();
        check(t->load(game, s, err) && mod.loadTable(*t, err), "mission: " + s.name, err);
        list.push_back(t.get()), tables.push_back(std::move(t));
    }
    check(mod.extend(list, err), "mission: the mod's extended set", err);
    DatTable& units = *list[0];
    check(units.schema().name == "units" && units.addEntry(0, err), "mission: a new unit", err);
    units.set(*units.field("Hit Points"), 0, 50 * 256), units.set(*units.field("Hit Points"), 1, 51 * 256), units.set(*units.field("Hit Points"), 261, 52 * 256);
    check(mod.saveTable(units, err), "mission: the mod's units", err);
    write(folder / "samase" / "plugins", text("samase/mtl.dll\n"));
    const std::string light = "[lighting]\nstart = (0.5, 0.5, 0.5)\nend = (0.25, 0.5, 0.75)\ncycle = 100\n";
    write(folder / "samase" / "mtl.ini", text(light));
    write(mission / "ARR" / "Units.dat", fileWith(u, "Hit Points", 0, 99 * 256));
    write(mission / "arr" / "images.dat", fileWith(im, "Draw Function", 0, 5));  // (mtl does not take it from a map)
    write(mission / "samase" / "mtl_map.ini", text("[timers]\nlockdown = 400\n[lighting]\nend = (1.5, 1.0, 0.5)\n"));
    write(map, text("x"));
    GameData data;
    UnitTypes types;
    const auto hp = [&](int unit) { return types.load(data, err) && unit < int(types.size()) ? int(types[uint16_t(unit)].hitPoints / 256) : -1; };
    using Color = std::array<float, 3>;
    check(mod_data::mapHasData(folder, map) && mod_data::open(data, game, folder, err, map) && hp(0) != 99 && hp(0) == 50, "mission: its .dat files need the setting of mtl", err);
    write(folder / "samase" / "mtl.ini", text("[map]\nenable_map_dat_files = true\n" + light));
    check(mod_data::open(data, game, folder, err, map) && hp(0) == 99, "mission: its unit", err);
    check(types.size() == 262 && hp(261) == 52, "mission: a file in the game's format leaves the mod's new units", err);
    check(hp(1) == int(units.stock(*units.field("Hit Points"), 1) / 256), "mission: and it is a whole file, without the mod's other values");
    const auto images = mod_data::table(data, "images");
    check(images && images->value(*images->field("Draw Function"), 0) != 5, "mission: its images.dat does not count");
    auto l = mod_data::lighting(data);
    check(l && l->end == Color{1.5f, 1.0f, 0.5f} && l->start == Color{1, 1, 1} && l->cycle == 0 && mod_data::lightingFile(data).filename() == "mtl_map.ini", "mission: its light takes the place of the mod's");
    write(mission / "samase" / "mtl_map.ini", text("[lighting]\nend = (0.5, 0.5, 0.5)\n"));
    mod_data::readLighting(data);
    check(mod_data::lighting(data)->end == Color{0.5f, 0.5f, 0.5f}, "mission: its light is read again");
    // Another map of the mod has none of it.
    const fs::path other = folder / "campaign" / "terran" / "terran02" / "staredit" / "scenario.chk";
    check(!mod_data::mapHasData(folder, other) && mod_data::open(data, game, folder, err, other) && hp(0) == 50 && mod_data::lighting(data)->end == Color{0.25f, 0.5f, 0.75f} && mod_data::lightingFile(data).empty(), "mission: the others have the mod's data", err);
    // A mission in the folder of a language finds the files at the plain place.
    const fs::path english = folder / "locales" / "enUS" / "Assets" / "campaign" / "terran" / "terran01" / "staredit" / "scenario.chk";
    check(mod_data::open(data, game, folder, err, english) && hp(0) == 99, "mission: a map in the folder of a language", err);
    // A damaged file: the mod's, and a note.
    write(mission / "arr" / "weapons.dat", Bytes(20, 1));
    check(mod_data::open(data, game, folder, err, map) && hp(0) == 99 && mod_data::table(data, "weapons") && mod_data::notes(data).size() == 1, "mission: a damaged file gives the mod's values and a note");
    // In a map's archive.
    const fs::path scx = scratch / "own-data.scx";
    check(writeMap(scx, Bytes(100, 0), {{"arr\\units.dat", fileWith(u, "Hit Points", 0, 77 * 256)}, {"arr\\weapons.dat", fileWith(w, "Damage Amount", 0, 88)}, {"samase\\mtl_map.ini", text("[lighting]\nstart = (2.0, 1.0, 1.0)\ncycle = 0\nend = (2.0, 1.0, 1.0)\n")}}, err), "mission: a map with files", err);
    check(mod_data::mapHasData(folder, scx) && mod_data::open(data, game, folder, err, scx) && hp(0) == 77 && mod_data::table(data, "weapons")->value(*mod_data::table(data, "weapons")->field("Damage Amount"), 0) == 88 &&
              mod_data::lighting(data)->at(0) == Color{2.0f, 1.0f, 1.0f} && mod_data::lightingInMap(data), "mission: the files in the map's archive", err);
}

// The settings of one mission on top of the mod's (SCR-300 to SCR-305), as texts.
static void missionSettings() {
    using namespace mod_plugins;
    const std::string mod = "[timers]\nstim = 500\n[orders]\nzerg_training = true\n[lighting]\nstart = (0.5, 0.5, 0.5)\nend = (0.25, 0.5, 0.75)\ncycle = 100\ndeath = (3, 5)\n"
                            "[upgrade.7.level.1]\nunits = 32\n[upgrade.7.level.2]\nunits = 32\nhp_regen = 4\n[aura]\nsource_unit = 9\nradius = 64\naffected_players = 13\n"
                            "[status_screen.armor]\nunits = 0, 1\ntext = Mod\n[sound_remaps]\n10 = 11\n12 = 13 if burrowed\n";
    check(checkSettings(mod).empty(), "mission settings: the mod's file");
    check(missionSettingsName("campaign\\terran\\terran01\\staredit\\scenario.chk") == "campaign\\terran\\terran01\\samase\\mtl_map.ini", "mission settings: the file's place");
    // A value: the mod's until the mission has its own. The rest of the file stays.
    const std::string rest = "; my note\n[later]\nx = 1\n\n[timers]\n  stim=700\nplague = 9 \n";
    check(!missionValue(mod, "", "timers", "stim").own && missionValue(mod, "", "timers", "stim").value == "500", "mission settings: an inherited value");
    check(missionValue(mod, rest, "timers", "stim").own && missionValue(mod, rest, "timers", "stim").value == "700", "mission settings: an own value");
    const std::string set = withMissionValue(mod, "", "timers", "stim", "24");
    check(set == "[timers]\nstim = 24\n" && withMissionValue(mod, set, "timers", "stim", std::nullopt).empty(), "mission settings: set and reset");
    check(withMissionValue(mod, rest, "timers", "stim", std::nullopt) == "; my note\n[later]\nx = 1\n\n[timers]\nplague = 9 \n", "mission settings: a reset keeps the other lines");
    check(withMissionValue(mod, "[timers]\n; note\nstim = 1\n", "timers", "stim", std::nullopt) == "[timers]\n; note\n", "mission settings: a section with a comment stays");
    check(withMissionValue(mod, "[orders]\nzerg_training = true\n", "orders", "zerg_training", "false") == "[orders]\nzerg_training = false\n", "mission settings: off, where the mod has it on");
    // The light: the section takes the place of the mod's whole one.
    const std::string lit = withMissionValue(mod, "", "lighting", "end", "(2.0, 1.0, 1.0)");
    check(missionValue(mod, lit, "lighting", "start").value == "(0.5, 0.5, 0.5)" && !missionValue(mod, lit, "lighting", "start").own && missionValue(mod, lit, "lighting", "death").value == "(3, 5)" && missionValue(mod, lit, "lighting", "end").own, "mission settings: the first color takes the mod's others");
    check(withMissionValue(mod, lit, "lighting", "end", std::nullopt).empty(), "mission settings: the mod's light again");
    check(missionValue(mod, "[lighting]\nend = (2.0, 1.0, 1.0)\n", "lighting", "start").own && !missionValue(mod, "[lighting]\nend = (2.0, 1.0, 1.0)\n", "lighting", "start").value, "mission settings: a color that is not there is white");
    check(withMissionValue(mod, "[lighting]\nend = (2.0, 1.0, 1.0)\n", "lighting", "start", std::nullopt) == "[lighting]\nend = (2.0, 1.0, 1.0)\nstart = (0.5, 0.5, 0.5)\n", "mission settings: one color as in the mod");
    // Which ones count in a mission.
    check(!missionTakes(mod, "menu", "always_bw") && !missionTakes(mod, "rally", "can_rally") && missionTakes("[rally]\ncan_rally = 1\n", "rally", "default_order") && missionTakes(mod, "status_screen.armor", "text") &&
              missionTakes(mod, "buttons", "enabled_color") && !missionTakes("", "buttons", "tooltip_half_supply"), "mission settings: the ones that count");
    // The mod's upgrades, tooltips and sounds, to change them for the mission.
    for (const std::string& own : {std::string(), rest.substr(rest.find("[timers]")), std::string("[timers]\nstim = 1"), std::string("[timers]\r\nstim = 1\r\n")}) {
        const MissionText t = missionText(mod, own);
        check(t.blocks.size() == 4 && checkSettings(t.text).empty() && missionOf(t, t.text) == own, "mission settings: the mod's stay the mod's");
        for (const SettingSection& s : sections(t.text)) {
            if (s.name != "upgrade.7.level.2") continue;
            const std::string now = missionOf(t, withLineValue(t.text, s.lines[1].line, "8"));
            const auto all = sections(now);
            check(now.starts_with(own) && now.find('\x01') == now.npos && checkSettings(now).empty() && now.find("sound_remaps") == now.npos && now.find("status_screen") == now.npos && all.size() == (own.empty() ? 2 : 3) && value(now, "upgrade.7.level.2", "hp_regen") == "8",
                  "mission settings: a changed upgrade has all its levels", now);
            check(missionText(mod, now).blocks.size() == 3 && missionChanges(mod, now).back().was.has_value(), "mission settings: and takes the place of the mod's");
            const std::string more = missionOf(t, withNewLine(t.text, s, "energy_regen", "1")), level = missionOf(t, withNewSection(t.text, "upgrade.7.level.3", {{"units", "32"}}, s.line));
            check(value(more, "upgrade.7.level.2", "energy_regen") == "1" && value(more, "upgrade.7.level.1", "units") == "32" && value(level, "upgrade.7.level.3", "units") == "32" && value(level, "upgrade.7.level.1", "units") == "32", "mission settings: a new line and a new level");
        }
        const std::string timed = missionOf(t, withMissionValue(mod, t.text, "supplies", "zerg_max", "20"));
        check(timed.starts_with(own) && value(timed, "supplies", "zerg_max") == "20" && missionText(mod, timed).blocks.size() == 4 && !timed.starts_with('\n'), "mission settings: another value beside them", timed);
        // A section of the mission goes: the mod's stay the mod's.
        if (!own.empty()) check(missionOf(t, withoutSection(t.text, sections(t.text)[0])).empty(), "mission settings: its last section");
    }
    check(missionText(mod, "[status_screen.armor]\nunits = 0, 1, 2\ntext = Own\n[sound_remaps]\n0xa = 0\n").blocks.size() == 2, "mission settings: what the mission replaces does not show");
    check(missionText(mod, "[what]\n").blocks.empty() && missionText(mod, std::string("\0[", 2)).blocks.empty(), "mission settings: a file with a problem has only its own");
    // The rows stay in the mod's order, also when the mission has them (SCR-304), and a row that no longer counts is not there.
    const std::string rows = "[sound_remaps]\n10 = 11\n20 = 21 if burrowed\n30 = 31\n[upgrade.5.level.1]\nunits = 1\n[upgrade.6.level.1]\nunits = 1\n";
    const auto order = [&](const std::string& own) {
        const MissionText t = missionText(rows, own);
        std::vector<std::pair<int, std::string>> all;
        for (const SettingSection& s : sections(t.text)) {
            if (s.name.starts_with("upgrade")) all.push_back({t.place.at(s.line), s.name.substr(8, 1)});
            for (const SettingLine& l : s.name == "sound_remaps" ? s.lines : std::vector<SettingLine>{}) all.push_back({t.place.at(l.line), l.key + (l.line < t.own ? "o" : "")});
        }
        std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::string out;
        for (const auto& [at, what] : all) out += what + " ";
        return out;
    };
    check(order("") == "10 20 30 5 6 " && order("[sound_remaps]\n30 = 1\n5 = 1\n10 = 11 if burrowed\n[upgrade.6.level.1]\nunits = 2\n") == "10o 20 30o 5 6 5o ", "mission settings: the order of the rows", order("[sound_remaps]\n30 = 1\n5 = 1\n10 = 11 if burrowed\n[upgrade.6.level.1]\nunits = 2\n"));
    check(order("[sound_remaps]\n20 = 21 if hitpoints < 50\n") == "10 20o 20 30 5 6 ", "mission settings: another condition is one more row", order("[sound_remaps]\n20 = 21 if hitpoints < 50\n"));
    check(missionText(rows, "[sound_remaps]\n20 = 1\n").blocks.size() == 4 && missionText(rows, "[sound_remaps]\n20 = 1\n20 = 2 if hitpoints < 50\n").blocks.size() == 5, "mission settings: a later condition brings the mod's back");
    const std::string tips = "[status_screen.armor]\nunits = 1\ntext = A\ncondition = hitpoints > 10\n[status_screen.armor]\nunits = 2\ntext = B\n";
    const MissionText tip = missionText(tips, "[status_screen.armor]\nunits = 1\ntext = A\ncondition = hitpoints > 11\n");
    check(tip.blocks.size() == 2 && tip.place.at(0) == 0, "mission settings: a changed tooltip with a condition stays where it is");
    check(withoutLineAndEmpty("[timers]\nstim = 1\n[sound_remaps]\n1 = 2\n", 3) == "[timers]\nstim = 1\n" && withoutLineAndEmpty("[sound_remaps]\n; mine\n1 = 2\n", 2) == "[sound_remaps]\n; mine\n", "mission settings: no empty section stays");
    if (const char* from = std::getenv("MTL_MAPS"))  // (a folder with mods: each mission's file is written back as it is)
        for (const auto& e : fs::recursive_directory_iterator(from)) {
            std::string low = e.path().filename().string(), own, theirs;
            for (char& ch : low) ch = char(std::tolower(uint8_t(ch)));
            if (low != "mtl_map.ini" || !readText(e.path(), own)) continue;
            for (fs::path up = e.path().parent_path(); up != fs::path(from) && theirs.empty(); up = up.parent_path()) readText(up / "samase" / "mtl.ini", theirs);
            const MissionText t = missionText(theirs, own);
            const std::string set = missionOf(t, withMissionValue(theirs, t.text, "supplies", "zerg_max", "20")), back = missionOf(missionText(theirs, set), withMissionValue(theirs, missionText(theirs, set).text, "supplies", "zerg_max", std::nullopt));
            const auto problems = checkSettings(own);
            const bool same = missionOf(t, t.text) == own, kept = set.starts_with(own) && back.starts_with(own) && back.find_first_not_of("\r\n", own.size()) == back.npos;  // (an empty line can stay)
            check(same && kept && problems.empty(), "a mission's file stays: " + std::to_string(own.size()) + " bytes, " + std::to_string(missionChanges(theirs, own).size()) + " changes", problems.empty() ? same && kept ? "" : "it has other bytes after a change and its Reset" : std::to_string(problems[0].line) + ": " + problems[0].text);
        }
    // The list of changes.
    const auto c = missionChanges(mod, "[timers]\nstim = 24\nunit_deaths = 1: 2\n[aura]\nsource_unit = 3\nradius = 1\naffected_players = 1\n[sound_remaps]\n10 = 0\n[upgrade.1.level.1]\nunits = 0\n[upgrade.1.level.2]\nunits = 0\n");
    check(c.size() == 5 && c[0].key == "stim" && c[0].was == "500" && c[0].now == "24" && c[0].line == 1 && c[1].key == "unit_deaths" && !c[1].was && c[2].section == "aura" && c[3].was == "11" && c[4].section == "upgrade.1.level.1" && !c[4].was, "mission settings: the changes");
}

// More missions than the game has (SCR-280 to SCR-282): new entries in arr\mapdata.dat, for a mod with each form of it; and cinematics (SCR-283).
static void moreMissions(const fs::path& scratch, const GameData& game) {
    using K = CampaignMission::Kind;
    std::string err, problem;
    CampaignListLine added;
    Bytes stock, tbl;
    check(game.readFile("arr\\mapdata.dat", stock, err) && game.readFile("arr\\mapdata.tbl", tbl, err) && stock.size() == 260, "missions: the game's files", err);
    const auto extend = [&](const fs::path& f) {
        GameMod mod;
        std::vector<DatTable> own;
        std::vector<DatTable*> all;
        if (!mod.open(f, err)) return false;
        for (const std::string& name : GameMod::extendedSet())
            if (const DatSchema* s = DatSchema::find(name)) {
                Bytes b;
                if (!game.readFile("arr\\" + name + ".dat", b, err)) return false;
                own.push_back(table(*s, b));
            }
        for (DatTable& t : own) all.push_back(&t);
        for (DatTable& t : own)
            if (!mod.loadTable(t, err)) return false;
        return mod.extend(all, err) && mod.canStart(err);
    };
    const auto u32 = [](const Bytes& b, size_t at) { return size_t(b[at]) | size_t(b[at + 1]) << 8 | size_t(b[at + 2]) << 16; };
    const auto head = [&](size_t entries, int width, int id = 0) {
        Bytes b{'D', 'a', 't', '+'};
        le(b, 1, 2), le(b, 10, 2), le(b, uint32_t(entries), 4), le(b, 1, 4), le(b, uint32_t(id), 2), le(b, width == 2 ? 1 : 2, 2), le(b, 28, 4), le(b, uint32_t(entries) * uint32_t(width), 4);
        return b;
    };
    // (none; classic; classic with three more; extended; extended with 2 bytes a value)
    for (int kind = 0; kind < 5; ++kind) {
        const std::string what = "missions " + std::to_string(kind) + ": ";
        const fs::path f = scratch / ("missions" + std::to_string(kind));
        GameMod made;
        check(GameMod::create(f, made, err), what + "a new mod", err);
        const ModFolderFiles m(game, f);
        const size_t before = kind == 2 ? 68 : 65;
        Bytes own = stock;
        if (kind == 2) le(own, 2, 4), le(own, 3, 4), le(own, 4, 4);  // (folders that the game has too)
        if (kind >= 1 && kind < 4) write(f / "arr" / "mapdata.dat", own);
        if (kind == 1) write(f / "arr" / "mapdata.tbl", tbl);
        check(campaignListCreate(m, err), what + "a list", err);
        auto l = campaignMissions(game, m, &problem);
        if (kind == 2) {
            // (the three missions that nobody uses are free numbers: they go first)
            for (int k = 0; k < 3; ++k) check(campaignRoom(l) && campaignAddMission(game, m, l, 0, "Free", {}, added, err), what + "a free number", err), l = campaignMissions(game, m, &problem);
        }
        check(problem.empty() && !campaignRoom(l) && !campaignAddMission(game, m, l, 0, "New", {}, added, err), what + "all numbers are in use", problem);
        // What Add mission can say before the files get the extended format.
        const auto untried = files(f);
        check(campaignAddMission(game, m, l, 0, "The \"Big\" One", {}, added, err, true) && !campaignAddMission(game, m, l, 0, "  ", {}, added, err, true) && !campaignAddMission(game, m, l, 0, "New", {3, "map = 1, 1, zerg"}, added, err, true) && files(f) == untried, what + "tried only", err);
        if (kind == 1) {
            Bytes broken = tbl;
            broken.back() = 'x', write(f / "arr" / "mapdata.tbl", broken);
            check(!campaignAddMission(game, m, l, 0, "New", {}, added, err, true), what + "a damaged mapdata.tbl", err);
            write(f / "arr" / "mapdata.tbl", tbl);
        }
        check(extend(f), what + "the extended files", err);
        if (kind == 4) {
            Bytes two = head(65, 2);
            for (size_t k = 0; k < stock.size(); k += 4) two.push_back(stock[k]), two.push_back(stock[k + 1]);
            write(f / "arr" / "mapdata.dat", two);
        }
        l = campaignMissions(game, m, &problem);
        const std::vector<CampaignMission> was = l;
        const auto line = std::find_if(l.begin(), l.end(), [](const auto& c) { return c.campaign == 0 && c.at.line >= 0; })->at;
        // A list that cannot be written: no part of the mission is there.
        const auto none = files(f);
        const Bytes maps = read(f / "arr" / "mapdata.dat");
        check(!campaignAddMission(game, m, l, 0, "None", {3, "map = 1, 1, zerg"}, added, err) && files(f) == none && read(f / "arr" / "mapdata.dat") == maps, what + "no part of a mission after a line that is gone", err);
        for (int k = 0; k < 3; ++k) {
            const std::string name = k == 1 ? "The \"Big\" </One>" : "More " + std::to_string(k);
            check(campaignAddMission(game, m, l, 0, name, k ? added : line, added, err), what + name, err);
            l = campaignMissions(game, m, &problem);
            const auto now = std::find_if(l.begin(), l.end(), [&](const auto& c) { return c.at.line == added.line; });
            check(problem.empty() && now != l.end() && now->id == int(before) + k && now->name == name && now->modMap && !now->gameMap && now->pages.size() == 1 && now->map.find("campaign\\custom\\mission") == 0 && campaignMenuText(game, m, now->menuText) == name,
                  what + "with a number of its own", problem + (now != l.end() ? now->map + " " + std::to_string(now->id) : ""));
        }
        const Bytes after = read(f / "arr" / "mapdata.dat");
        const size_t width = kind == 4 ? 2 : 4;
        check(after.size() == 28 + (before + 3) * width && u32(after, 8) == before + 3 && u32(after, 24) == (before + 3) * width && std::equal(maps.begin() + 28, maps.end(), after.begin() + 28), what + "all entries stay");
        check(l.size() == was.size() + 3 && std::all_of(was.begin(), was.end(), [&](const auto& c) { return std::any_of(l.begin(), l.end(), [&](const auto& n) { return n.at.text == c.at.text && n.map == c.map && n.id == c.id && n.campaign == c.campaign; }); }), what + "no mission left the list");
        GameMod again;
        check(again.open(f, err) && again.canStart(err), what + "the mod starts", err);
        // It leaves the list as another mission does, and comes back.
        const auto last = std::find_if(l.begin(), l.end(), [&](const auto& c) { return c.at.line == added.line; });
        const std::string text = last->at.text;
        // Its only text cannot be reset, and with no file it has an empty page to write on.
        check(last->modTexts && !last->canReset, what + "no text of the game to go back to");
        const Bytes story = last->stories[0].bytes;
        const std::string storyName = last->texts;
        check(m.reset(storyName, err), what + "its text goes", err);
        auto bare = campaignMissions(game, m, &problem);
        auto mine = std::find_if(bare.begin(), bare.end(), [&](const auto& c) { return c.at.line == added.line; });
        check(mine->stories.size() == 1 && mine->stories[0].none && !mine->modTexts && mine->texts == storyName && mine->name == "Mission " + std::to_string(before + 2) && campaignSetStory(m, mine->stories[0], story, err) && read(m.file(storyName)) == story, what + "and can be written again", err + mine->name);
        check(campaignListRemove(m, last->at, err) && (l = campaignMissions(game, m, &problem), !campaignRoom(l)), what + "its number stays its own", err);
        const auto out = std::find_if(l.begin(), l.end(), [&](const auto& c) { return c.id == int(before) + 2; });
        check(out->at.line < 0 && out->name == "More 2" && campaignListAgain(m, l, *out, 0, {}, added, err) && added.text == text, what + "and it comes back", err);
        if (kind == 2) continue;
        // Until the names in the menu end: then nothing changes.
        int more = 0;
        for (l = campaignMissions(game, m, &problem); more < 20 && campaignAddMission(game, m, l, 5, "N" + std::to_string(more), {}, added, err); ++more) l = campaignMissions(game, m, &problem);
        std::set<int> names;
        size_t named = 0;
        for (const auto& c : l)
            if (c.at.line >= 0 && c.menuText) names.insert(c.menuText), ++named;
        check(names.size() == kCampaignMenuTexts && named == names.size() && *names.rbegin() == kCampaignMenuTexts && err.find("87 menu names") != std::string::npos, what + std::to_string(more) + " more, each with a name of its own", err);
        if (kind == 3) {  // A field that StarDraft does not know: no new entry.
            std::string none2;
            Bytes odd{'D', 'a', 't', '+'};
            le(odd, 1, 2), le(odd, 10, 2), le(odd, 65, 4), le(odd, 2, 4);
            le(odd, 0, 2), le(odd, 2, 2), le(odd, 40, 4), le(odd, 260, 4), le(odd, 9, 2), le(odd, 0, 2), le(odd, 300, 4), le(odd, 65, 4);
            odd.insert(odd.end(), stock.begin(), stock.end()), odd.insert(odd.end(), 65, uint8_t(1));
            const fs::path g = scratch / "missions-odd";
            check(GameMod::create(g, made, err), what + "another mod", err);
            write(g / "arr" / "mapdata.dat", odd);
            const ModFolderFiles o(game, g);
            check(campaignListCreate(o, err) && (l = campaignMissions(game, o, &problem), problem.empty()) && !campaignAddMission(game, o, l, 0, "No", {}, added, none2) && none2.find("field") != std::string::npos && read(g / "arr" / "mapdata.dat") == odd,
                  what + "a field that is not known", none2);
        }
    }
    // Cinematics: each video has a name, and one is added, changed and removed.
    const std::vector<std::string> names = campaignFilmNames(game);
    check(campaignFilms().size() == 15 && names.size() == 15 && std::set<std::string>(names.begin(), names.end()).size() == 15 && names[0] == "Wasteland Patrol" && std::none_of(names.begin(), names.end(), [](const auto& n) { return n.empty(); }), "cinematics: the game's 15 videos have names",
          names.empty() ? "" : names[0]);
    const fs::path f = scratch / "cinematics";
    GameMod made;
    check(GameMod::create(f, made, err), "cinematics: a new mod", err);
    const ModFolderFiles m(game, f);
    const auto listed = [&] { const Bytes b = read(f / "samase" / "mtl_campaign.ini"); return std::string(b.begin(), b.end()); };
    const auto put = [&](const std::string& t) { write(f / "samase" / "mtl_campaign.ini", Bytes(t.begin(), t.end())); };
    put("[terran]\r\nmap = 2, 2, terran\r\nmap = 3, 9, terran\r\n[zerg]\r\n");
    auto l = campaignMissions(game, m, &problem);
    check(campaignAddFilm(game, m, l, 0, 6, l[0].at, added, err) && listed() == "[terran]\r\nmap = 2, 2, terran\r\ncinematic = 12, 9, 6\r\nmap = 3, 9, terran\r\n[zerg]\r\n" && !m.has("rez\\gluHist.json"), "cinematics: between two missions, with the game's own name", err + listed());
    l = campaignMissions(game, m, &problem);
    check(l[1].kind == K::Cinematic && l[1].cinematic == 6 && l[1].name == "Cinematic: Wasteland Patrol" && l[1].at.line == added.line, "cinematics: its name shows", l[1].name);
    check(campaignAddFilm(game, m, l, 0, 6, {}, added, err) && added.line == 4 && added.text.ends_with(", 10, 6") && (l = campaignMissions(game, m, &problem), l[3].menuText != 12 && l[3].name == "Cinematic: Wasteland Patrol"), "cinematics: the same video at the end has a name of its own", err + listed());
    check(campaignAddFilm(game, m, l, 1, 13, {}, added, err) && added.text == "cinematic = 42, 1, 13", "cinematics: in an empty campaign", err + added.text);
    l = campaignMissions(game, m, &problem);
    CampaignListLine at = l[3].at;
    check(campaignSetFilm(game, m, l, at, 20, err) && at.text.ends_with(", 10, 20") && (l = campaignMissions(game, m, &problem), l[3].cinematic == 20 && l[3].name == "Cinematic: The Fall of Fenix" && l[1].name == "Cinematic: Wasteland Patrol"), "cinematics: another video, and its name", err + l[3].name);
    check(campaignSetMenuText(m, l[3].menuText, "My Film", err) && (l = campaignMissions(game, m, &problem), campaignSetFilm(game, m, l, at, 21, err)) && (l = campaignMissions(game, m, &problem), l[3].name == "My Film" && l[3].cinematic == 21), "cinematics: a name of the user's stays", err + l[3].name);
    const std::string was = listed();
    check(!campaignSetFilm(game, m, l, at, 99, err) && !campaignAddFilm(game, m, l, 0, 0, {}, added, err) && !campaignSetFilm(game, m, l, l[0].at, 6, err) && listed() == was, "cinematics: no such video, and a mission has none", err);
    check(campaignListRemove(m, l[1].at, err) && (l = campaignMissions(game, m, &problem), l[1].kind != K::Cinematic) && listed().find("12, 9, 6") == std::string::npos, "cinematics: removed", err + listed());
    check(campaignAddFilm(game, m, l, 0, 6, l[0].at, added, err) && added.text == "cinematic = 12, 9, 6", "cinematics: and added again", err + added.text);
}

// A mission's map for its campaign (SCR-288, SCR-289, SCR-297, SCR-298).
static void missionMaps(const fs::path& scratch, const GameData& game) {
    std::string err, problem, what;
    const fs::path f = scratch / "mission-maps";
    GameMod made;
    check(GameMod::create(f, made, err), "mission maps: a new mod", err);
    const ModFolderFiles m(game, f);
    auto l = campaignMissions(game, m, &problem);
    const auto chkOf = [&](const std::string& map) {
        Bytes b;
        bool mod = false;
        campaignRead(game, m, map, b, mod, err);
        return Chk::parse(b);
    };
    const auto version = [](const Chk& c) { const Section* s = c.find("VER "); return s ? int(s->data[0]) : -1; };
    std::map<std::string, int> kinds;
    int fits = 0;
    for (const auto& c : l)
        if (c.id && c.id <= 64) {
            const Chk chk = chkOf(c.map);
            const auto fit = missionMapFit(game, chk, &what);
            if (c.id <= 31) fits += fit == MissionMapFit::Fits;
            else if (fit == MissionMapFit::Converts) std::printf("      converts: %d\n", c.id);
            ++kinds[(c.id <= 31 ? "StarCraft, VER " : "Brood War, VER ") + std::to_string(version(chk)) + (fit == MissionMapFit::Fits ? " fits" : fit == MissionMapFit::Converts ? " converts" : " has content")];
        }
    for (const auto& [k, n] : kinds) std::printf("      %s: %d\n", k.c_str(), n);
    check(fits == 31, "mission maps: the game's own fit", std::to_string(fits));
    // A new mission in each campaign: its version, its sections and its players.
    check(campaignListCreate(m, err), "mission maps: a list", err);
    l = campaignMissions(game, m, &problem);
    for (int c = 0; c < 6; ++c) {
        const auto old = std::find_if(l.begin(), l.end(), [&](const auto& x) { return x.campaign == c && x.id && x.kind == CampaignMission::Kind::Mission && x.at.line >= 0; });
        check(campaignListRemove(m, old->at, err), "mission maps: a free number", err);
        l = campaignMissions(game, m, &problem);
    }
    std::string mine[6];
    for (int c = 0; c < 6; ++c) {
        CampaignListLine added;
        const std::string name = "Map " + std::to_string(c);
        check(campaignAddMission(game, m, l, c, name, {}, added, err), "mission maps: " + name, err);
        l = campaignMissions(game, m, &problem);
        const auto now = std::find_if(l.begin(), l.end(), [&](const auto& x) { return x.name == name; });
        mine[c] = now->map;
        const Chk chk = chkOf(now->map);
        const Bytes owner = chk.effective("OWNR"), side = chk.effective("SIDE");
        const auto units = readUnits(chk);
        const int race = c == 0 || c == 4 ? 1 : c == 1 || c == 5 ? 0 : 2;
        check(now->fit == MissionMapFit::Fits && version(chk) == (c < 3 ? 63 : 206) && chk.has("UNIS") == (c < 3) && (c > 2 || missionMapFit(game, chk) == MissionMapFit::Fits), name + ": the version", std::to_string(version(chk)));
        check(owner == Bytes{6, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7} && chk.effective("IOWN") == owner && side == Bytes{uint8_t(race), 1, 7, 7, 7, 7, 7, 7, 7, 7, 7, 4} && units.size() == 3 && units[1].type == 214 && units[1].owner == 1 && units[2].type == 109 && units[2].owner == 1 && !missionMapAlone(chk) && chk.effective("FORC")[0] == 0 && chk.effective("FORC")[1] == 1 && !now->alone && units[0].type == 214 && units[0].owner == 0 && units[0].x == 2048 && units[0].y == 2048,
              name + ": its players");
    }
    {
        const Chk chk = chkOf(mine[0]);
        const auto size = [&](const char (&n)[5]) { const Section* s = chk.find(SectionName(n)); return s ? s->data.size() : 0; };
        check(size("IVER") == 2 && size("UNIS") == 4048 && size("UPGS") == 598 && size("TECS") == 216 && size("UPGR") == 1748 && size("PTEC") == 912 && size("UNIx") == 4168 && size("PUPx") == 2318, "mission maps: the sections of both games");
        // The same values for a game that reads the original ones (VER 59).
        SettingDefaults d;
        check(d.load(game, err), "mission maps: the default values", err);
        Chk old = chk;
        old.set("VER ", Bytes{59, 0});
        const auto ua = readUnitSettings(chk, d), ub = readUnitSettings(old, d);
        const auto ga = readUpgradeSettings(chk, d), gb = readUpgradeSettings(old, d);
        const auto ta = readTechSettings(chk, d), tb = readTechSettings(old, d);
        check(ua.units == ub.units && std::equal(ub.weapons.begin(), ub.weapons.begin() + kOriginalWeapons, ua.weapons.begin()), "mission maps: the units' values");
        check(std::equal(ga.upgrades.begin(), ga.upgrades.begin() + kOriginalUpgrades, gb.upgrades.begin()) && std::equal(ga.levels.begin(), ga.levels.begin() + kOriginalUpgrades, gb.levels.begin()), "mission maps: the upgrades' values");
        check(std::equal(ta.techs.begin(), ta.techs.begin() + kOriginalTechs, tb.techs.begin()) && std::equal(ta.players.begin(), ta.players.begin() + kOriginalTechs, tb.players.begin()), "mission maps: the technologies' values");
        // A save in the editor keeps the version and the sections, and a changed value is in both.
        const fs::path file = m.file(mine[0]);
        Editor ed(game);
        check(ed.open(file, err), "mission maps: opens in the editor", err);
        auto to = ua;
        to.units[0].useDefault = false, to.units[0].hitPoints = 99 * 256;
        ed.setUnitSettings(to);
        check(ed.save(file, err), "mission maps: is saved", err);
        const Chk now = chkOf(mine[0]);
        Chk now59 = now;
        now59.set("VER ", Bytes{59, 0});
        check(version(now) == 63 && missionMapFit(game, now) == MissionMapFit::Fits && readUnitSettings(now, d).units[0].hitPoints == 99 * 256 && readUnitSettings(now59, d).units[0].hitPoints == 99 * 256, "mission maps: a save keeps the version and both sections");
    }
    // Another map in a StarCraft campaign: converted, or said to have Brood War content.
    Chk plain = chkOf(mine[3]);
    write(scratch / "plain.chk", plain.serialize());
    int sounds = 0, left = 0;
    check(missionMapFit(game, plain) == MissionMapFit::Converts && campaignReplaceMap(m, mine[1], scratch / "plain.chk", sounds, left, err, kEnglishFirst, 1) && version(chkOf(mine[1])) == 63 && missionMapFit(game, chkOf(mine[1])) == MissionMapFit::Fits, "mission maps: Replace map converts", err);
    check(campaignReplaceMap(m, mine[4], scratch / "plain.chk", sounds, left, err, kEnglishFirst, 4) && version(chkOf(mine[4])) == 206, "mission maps: not in a Brood War campaign", err);
    Chk lurker = plain;
    auto units = readUnits(lurker);
    units.push_back(units[0]), units.back().type = 103, units.back().serial = 1;
    writeUnits(lurker, units);
    write(scratch / "lurker.chk", lurker.serialize());
    check(campaignReplaceMap(m, mine[1], scratch / "lurker.chk", sounds, left, err, kEnglishFirst, 1) && version(chkOf(mine[1])) == 63 && readUnits(chkOf(mine[1])).size() == units.size(), "mission maps: one with a Lurker converts, and keeps it", err);
    l = campaignMissions(game, m, &problem);
    const auto at = [&](const std::string& map) { return std::find_if(l.begin(), l.end(), [&](const auto& x) { return x.map == map; }); };
    check(at(mine[1])->fit == MissionMapFit::LeavesOut && at(mine[1])->misfit == "Zerg Lurker", "mission maps: and the mission says so", at(mine[1])->misfit + err);
    Chk desert = chkOf(mine[1]), lonely = plain, eud = plain;
    desert.set("ERA ", Bytes{5, 0});
    check(missionMapFit(game, desert, &what) == MissionMapFit::BroodWar && what == "Desert", "mission maps: VER 63 with a Brood War tileset", what);
    StringTable texts = StringTable::read(plain);
    texts.setExtended(true), texts.write(eud);
    check(missionMapFit(game, eud) == MissionMapFit::Converts, "mission maps: texts in STRx convert");
    Bytes& strx = eud.find("STRx")->data;
    strx.insert(strx.end(), {0, 0, 1, 2, 3, 0});
    const Bytes eudWas = eud.serialize();
    write(scratch / "eud.chk", eudWas);
    check(missionMapFit(game, eud) == MissionMapFit::Eud && !missionMapConvert(eud, err) && err.find("EUD") != std::string::npos && eud.serialize() == eudWas, "mission maps: data beside the texts is not lost", err);
    check(campaignReplaceMap(m, mine[1], scratch / "eud.chk", sounds, left, err, kEnglishFirst, 1) && chkOf(mine[1]).serialize() == eudWas && !campaignConvertMap(m, mine[1], err), "mission maps: and it goes in as it is", err);
    lonely.set("OWNR", Bytes{6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7});
    m.write(mine[4], lonely.serialize(), err), l = campaignMissions(game, m, &problem);
    check(at(mine[4])->alone, "mission maps: a human with no opponent");
    m.write(mine[4], plain.serialize(), err);
    m.write(mine[1], plain.serialize(), err);
    l = campaignMissions(game, m, &problem);
    check(at(mine[1])->fit == MissionMapFit::Converts && campaignConvertMap(m, mine[1], err) && (l = campaignMissions(game, m, &problem), at(mine[1])->fit == MissionMapFit::Fits), "mission maps: Convert map", err);
    // Add to list: into a StarCraft campaign, and the map of a mission of the game's Brood War campaigns.
    CampaignListLine added;
    check(campaignListRemove(m, at(mine[4])->at, err) && (l = campaignMissions(game, m, &problem), campaignListAgain(m, l, *at(mine[4]), 0, {}, added, err)) && version(chkOf(mine[4])) == 63, "mission maps: Add to list converts", err);
    l = campaignMissions(game, m, &problem);
    const std::string english = languageFile("enUS", mine[4]);
    m.write(mine[4], plain.serialize(), err), m.write(english, plain.serialize(), err);
    check(campaignListRemove(m, at(mine[4])->at, err) && (l = campaignMissions(game, m, &problem), campaignListAgain(m, l, *at(mine[4]), 0, {}, added, err)) && version(chkOf(mine[4])) == 63 && version(chkOf(english)) == 63, "mission maps: Add to list converts the maps of all languages", err);
    l = campaignMissions(game, m, &problem);
    check(at(mine[4])->fit == MissionMapFit::Fits && at(mine[4])->campaign == (at(mine[4])->at.line == added.line ? at(mine[4])->campaign : -1), "mission maps: and it fits");
    // The game's Brood War map with no file in the mod, which has files for a language: one file, for all.
    {
        const fs::path g = scratch / "mission-maps-game";
        check(GameMod::create(g, made, err), "mission maps: another mod", err);
        const ModFolderFiles o(game, g);
        check(campaignListCreate(o, err) && o.write(languageFile("koKR", "rez\\other.txt"), Bytes{'a'}, err) && !modLanguages(o).empty(), "mission maps: with a file for a language", err);
        const auto of = [](std::vector<CampaignMission>& all) { return std::find_if(all.begin(), all.end(), [](const auto& c) { return c.id == 49; }); };
        auto all = campaignMissions(game, o, &problem);
        const std::string map = of(all)->map;
        check(campaignListRemove(o, of(all)->at, err) && (all = campaignMissions(game, o, &problem), campaignListAgain(o, all, *of(all), 0, {}, added, err)) && o.has(map) && !o.has(languageFile("koKR", map)) && !o.has(languageFile("enUS", map)), "mission maps: Add to list converts the game's map for all languages", err);
    }
    // What cannot be converted, and an odd file.
    Chk bare = plain;
    bare.remove("UNIx");
    const Bytes was = bare.serialize();
    check(!missionMapConvert(bare, err) && bare.serialize() == was, "mission maps: no unit settings", err);
    Chk cut = plain;
    cut.find("PUPx")->data.resize(100);
    Chk none;
    check(!missionMapConvert(cut, err) && !missionMapConvert(none, err), "mission maps: a damaged map", err);
}

int main(int argc, char** argv) {
    missionSettings();
    if (argc < 2) return std::fprintf(stderr, "usage: game_mod_test <scratch dir> [install dir]\n"), 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // A new folder for each run: nothing is deleted.
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path scratch = fs::path(argv[1]) / ("game-mod-" + std::to_string(static_cast<long long>(stamp)));
    fs::create_directories(scratch);
    std::string err;

    GameData data;
    const bool game = argc > 2 && data.open(argv[2], err);
    if (argc > 2) check(game, "the game's files open", err);
    err.clear();
    for (const DatSchema& s : DatSchema::all()) {
        roundTrip(scratch, s, pattern(s.fileSize, 5));
        if (s.name != "sfxdata") extendedTrip(scratch, s, pattern(s.fileSize, 5));
        if (!game) continue;
        Bytes b;
        check(data.readFile("arr\\" + s.name + ".dat", b, err) && GameMod::datKind(b, s) == GameMod::DatKind::Classic, s.name + ": the game's file is in the classic format");
        roundTrip(scratch / "game", s, b);
    }

    if (game) moreMissions(scratch, data), missionMaps(scratch, data), modTexts(scratch, data), mapData(scratch, data), missionData(scratch, data), requirementsAndButtons(scratch, data);

    const DatSchema& units = *DatSchema::find("units");
    const Bytes stock = pattern(units.fileSize, 5);
    const DatField& hp = units.fields[8];
    {  // A file made by an edit goes when its last edit goes.
        GameMod mod;
        DatTable t = table(units, stock);
        const fs::path f = scratch / "undo";
        check(GameMod::create(f, mod, err) && mod.loadTable(t, err), "undo: a new mod");
        t.set(hp, 0, 1);
        check(mod.saveTable(t, err) && fs::exists(f / "arr" / "units.dat"), "undo: the edit makes the file");
        t.setBytes(stock);
        check(mod.saveTable(t, err) && !fs::exists(f / "arr" / "units.dat"), "undo: with no edits left it goes");
        t.set(hp, 0, 2);
        check(mod.saveTable(t, err) && fs::exists(f / "arr" / "units.dat"), "undo: and comes back");
        // Another program saves the file: a later edit does not write over it.
        Bytes other = stock;
        other[0] ^= 1;
        write(f / "arr" / "units.dat", other);
        t.set(hp, 0, 3);
        check(!mod.saveTable(t, err) && read(f / "arr" / "units.dat") == other, "a file that changed on the disk is not written over", err);
        check(mod.loadTable(t, err) && t.bytes() == other, "and a load reads it");
        t.set(hp, 0, 3);
        check(mod.saveTable(t, err) && read(f / "arr" / "units.dat") == t.bytes(), "then the edit is saved");
    }
    {  // A mod from other tools: its files in any case of letters, the extended format, a cut file, and files of other kinds.
        const fs::path f = scratch / "Other Mod";
        Bytes ext = pattern(400, 9);  // (damaged: its version is not 1)
        ext[0] = 'D', ext[1] = 'a', ext[2] = 't', ext[3] = '+';
        const Bytes cut = pattern(100, 3), text = {'a', '\r', '\n'};
        write(f / "ARR" / "Units.DAT", stock);
        write(f / "ARR" / "weapons.dat", ext);
        write(f / "ARR" / "orders.dat", cut);
        write(f / "samase" / "plugins", text);
        write(f / "rez" / "stat_txt.json", text);
        write(f / ".git" / "config", text);
        write(f / ".gitignore", text);
        GameMod mod;
        check(GameMod::isMod(f) && mod.open(f / "", err) && mod.name() == "Other Mod", "a mod from other tools opens, also with a separator at the end");
        GameMod named;
        check(mod.setName("My \"best\" mod", err) == false && mod.name() == "Other Mod" && !fs::exists(f / ".stardraft"), "a name that a file cannot have is refused");
        check(mod.setName("Iron Dawn", err) && named.open(f, err) && named.name() == "Iron Dawn" && GameMod::nameOf(f) == "Iron Dawn", "a mod has a name of its own", err);
        write(f / ".stardraft" / "mod.json", Bytes{'{', 'x'});
        check(named.open(f, err) && named.name() == "Other Mod", "a damaged name file: the folder's name", err);
        check(mod.setName("", err) && mod.name() == "Other Mod" && !fs::exists(f / ".stardraft" / "mod.json"), "no name: the folder's again", err);
        fs::remove(f / ".stardraft");
        DatTable u = table(units, pattern(units.fileSize, 77));
        check(mod.loadTable(u, err) && u.bytes() == stock, "ARR/Units.DAT is its units.dat");
        u.set(hp, 5, 1234);
        check(mod.saveTable(u, err) && read(f / "ARR" / "Units.DAT") == u.bytes() && files(f).size() == 7, "saved to the same file: no second one");
        for (const auto& [dat, bytes] : {std::pair<std::string, Bytes>{"weapons", ext}, {"orders", cut}}) {
            const DatSchema& s = *DatSchema::find(dat);
            DatTable t = table(s, pattern(s.fileSize, 5));
            err.clear();
            check(!mod.loadTable(t, err) && !err.empty(), dat + ".dat is not opened", err);
            t.set(s.fields[0], 0, 1);
            check(!mod.saveTable(t, err) && read(f / "ARR" / (dat + ".dat")) == bytes, dat + ".dat is not written over");
        }
        check(GameMod::datKind(ext, units) == GameMod::DatKind::Extended && GameMod::datKind(cut, units) == GameMod::DatKind::Unknown, "the kinds of the files");
        Bytes sized = stock;
        std::copy(ext.begin(), ext.begin() + 4, sized.begin());
        check(GameMod::datKind(sized, units) == GameMod::DatKind::Extended, "an extended file of the classic size is an extended file");

        // The export: the mod's files, byte for byte at their paths; no files with a dot in front.
        const fs::path out = scratch / "export" / "Other Mod";
        GameMod::ExportReport r;
        check(mod.exportTo(out, r, err), "export", err);
        const std::set<std::string> want = {"ARR/Units.DAT", "ARR/weapons.dat", "ARR/orders.dat", "samase/plugins", "rez/stat_txt.json"};
        check(files(out) == want && r.files == 5, "the export has the mod's 5 files at their paths");
        bool same = true;
        for (const std::string& n : want) same &= read(out / n) == read(f / n);
        check(same, "byte for byte");
        check(r.notes.size() == 2 && r.notes[0].find("orders.dat is") != std::string::npos && r.notes[1].find("buttons.dat") != std::string::npos, "a note for the cut orders.dat, and one for the extended set that is not whole");
        check(!mod.exportTo(out, r, err) && !err.empty(), "no export into a folder with files", err);
        check(!mod.exportTo(f / "copy", r, err) && !fs::exists(f / "copy"), "no export into the mod itself", err);
        check(!mod.exportTo(f, r, err), "nor onto it", err);
        GameMod copy;
        DatTable c = table(units, stock);
        check(copy.open(out, err) && copy.loadTable(c, err) && c.bytes() == u.bytes(), "the export opens as a mod with the same values");
    }
    {  // A classic mod gets the whole extended set: its values, new entries, saved and opened.
        const fs::path f = scratch / "extend";
        GameMod mod;
        check(GameMod::create(f, mod, err), "extend: a new mod", err);
        std::vector<DatTable> own;
        for (const std::string& name : GameMod::extendedSet())
            if (const DatSchema* s = DatSchema::find(name)) own.push_back(table(*s, pattern(s->fileSize, 5)));
        std::vector<DatTable*> all;
        for (DatTable& t : own) all.push_back(&t), check(mod.loadTable(t, err), "extend: " + t.schema().name, err);
        DatTable& u = own[0];
        const std::vector<DatTable> before = own;
        const int marineSight = int(u.value(*u.field("Sight Range"), 1));
        fs::create_directories(f / "firegraft");
        write(f / "firegraft" / "x.fgp", Bytes{1});
        check(!mod.extend(all, err) && !u.extended() && files(f).size() == 1, "extend: a damaged .fgp file stops it", err);
        fs::remove(f / "firegraft" / "x.fgp");
        {  // A right one: its button set and requirement go into the new files, and it stays.
            const fs::path g = scratch / "extend-fgp";
            GameMod with;
            check(GameMod::create(g, with, err), "extend: a mod with a .fgp file", err);
            std::vector<DatTable> t = before;
            std::vector<DatTable*> to;
            for (DatTable& x : t) to.push_back(&x), check(with.loadTable(x, err), "extend: " + x.schema().name, err);
            Bytes b;
            const auto part = [&](const char* name, const Bytes& body) {
                b.insert(b.end(), name, name + 4), b.push_back(uint8_t(body.size())), b.insert(b.end(), 3, uint8_t(0)), b.insert(b.end(), body.begin(), body.end());
            };
            part("FgPa", {'1', '.', '1', '6', '.', '1', 0}), part("Unit", {0, 0}), part("Buts", {0, 0});
            part("UntR", {1, 0, 7, 2, 0x05, 0xFF, 0xFF, 0xFF, 1});
            for (const char* name : {"UpgR", "TecR", "TecU", "OrdR"}) part(name, {0, 0});
            fs::create_directories(g / "samase"), write(g / "samase" / "firegraft.fgp", b);
            ButtonSets sets;
            check(with.firegraftCounts() && with.extend(to, err) && with.canStart(err) && !with.firegraftCounts() && fs::exists(g / "samase" / "firegraft.fgp"), "extend: with a .fgp file", err);
            std::vector<RequirementList> lists;
            check(t[0].requirementLists(0, lists, err) && lists[7].ops == std::vector<RequirementOp>{{0xFF05}} && !lists[0].used && with.loadButtons(sets, err), "extend: the requirements of the .fgp file", err);
        }
        std::string why;
        for (DatTable& t : own) check(!t.canAddEntry(why), t.schema().name + ": no new entry in a classic file", why);
        // orders.dat, the last one, cannot be written (a folder is in its place): no other file stays. Then changed by another program.
        const auto oldFiles = files(f);
        fs::create_directories(f / "arr" / "orders.dat.tmp" / "x");
        fs::create_directories(f / "arr" / "orders.dat" / "x");
        check(!mod.extend(all, err) && !u.extended() && files(f) == oldFiles, "extend: a file that cannot be written: all as before", err);
        fs::rename(f / "arr" / "orders.dat", scratch / "moved-orders");
        fs::rename(f / "arr" / "orders.dat.tmp", scratch / "moved-orders-tmp");
        write(f / "arr" / "orders.dat", Bytes{1, 2});
        check(!mod.extend(all, err) && !u.extended() && files(f).size() == oldFiles.size() + 1, "extend: a file that another program made: none written", err);
        fs::remove(f / "arr" / "orders.dat");
        check(mod.extend(all, err) && mod.canStart(err) && files(f).size() == 11, "extend: the 11 files", err);
        for (size_t i = 0; i < own.size(); ++i) {
            DatTable& t = own[i];
            const DatTable& c = before[i];
            int wrong = 0;
            for (const DatField& x : c.schema().fields)
                if (const DatField* n = t.field(x.name))
                    for (int e = x.first; e <= x.last; ++e) wrong += t.value(*n, e) != c.value(x, e);
                else
                    ++wrong;
            const std::string name = t.schema().name;
            // (the places of the requirement lists are no values: they are the new lists')
            const int places = name == "units" || name == "upgrades" || name == "techdata" || name == "orders" ? 1 : 0;
            check(wrong <= places, name + ": its own values, " + std::to_string(wrong) + " wrong");
            const int at = t.schema().entries;
            if (name != "portdata") check(t.addEntry(3, err) && t.schema().entries == at + 1 && t.value(t.schema().fields[0], at) == t.value(t.schema().fields[0], 3), name + ": a new entry", err);
            DatTable back = c;
            check(mod.saveTable(t, err) && GameMod(mod).loadTable(back, err) && back.bytes() == t.bytes(), name + ": saved and opened", err);
        }
        check(u.value(*u.field("Infestation"), 0) == 228 && u.value(*u.field("Ground Weapon"), 240) == 130, "extend: the entries for none");
        check(u.value(*u.field("Button Set"), 0) > 0 && u.value(*u.field("Max Energy"), 0) == 200 * 256, "extend: the default values");
        const Bytes up = read(f / "arr" / "upgrades.dat");  // (field 0x1a: the values of the effects; the first sight one is the Ghost's)
        auto at = [&](int id) {
            size_t p = 16;
            while (up[p] != id) p += 12;
            return size_t(up[p + 4]) | size_t(up[p + 5]) << 8 | size_t(up[p + 6]) << 16;
        };
        size_t k = 0;
        while (up[at(0x16) + k] != 3) ++k;
        check(int32_t(uint32_t(up[at(0x1a) + 4 * k]) | uint32_t(up[at(0x1a) + 4 * k + 3]) << 24) == ((11 - marineSight) & int(0xff0000ff)) && up[at(0x19) + 2 * k] == 1,
              "extend: a sight upgrade gives 11 in all");
    }
#ifdef _WIN32  // (a read-only file: its save fails, the last one of the set. Elsewhere a rename goes over it)
    {
        const fs::path f = scratch / "extend-back";
        GameMod mod;
        check(GameMod::create(f, mod, err), "roll-back: a new mod", err);
        const Bytes orders = pattern(DatSchema::find("orders")->fileSize, 9);
        write(f / "arr" / "orders.dat", orders);
        std::vector<DatTable> own;
        for (const std::string& name : GameMod::extendedSet())
            if (const DatSchema* s = DatSchema::find(name)) own.push_back(table(*s, pattern(s->fileSize, 5)));
        std::vector<DatTable*> all;
        for (DatTable& t : own) all.push_back(&t), check(mod.loadTable(t, err), "roll-back: " + t.schema().name, err);
        fs::permissions(f / "arr" / "orders.dat", fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
        err.clear();
        const bool made = mod.extend(all, err);
        fs::permissions(f / "arr" / "orders.dat", fs::perms::owner_write, fs::perm_options::add);
        check(!made && !own[0].extended() && files(f) == std::set<std::string>{"arr/orders.dat"} && read(f / "arr" / "orders.dat") == orders, "roll-back: only the mod's own file is there", err);
        check(mod.extend(all, err) && files(f).size() == 11, "roll-back: then it works", err);
    }
#endif
    {  // The maps of a mod: in its folder and in its list.
        const fs::path f = scratch / "with-maps" / "The Mod";
        GameMod mod;
        check(GameMod::create(f, mod, err) && mod.maps().empty(), "maps: a new mod has none", err);
        const fs::path own = f / "maps" / "b.scx", other = scratch / "with-maps" / "Other" / "A.SCM", away = scratch / "with-maps" / "gone.scx";
        write(own, pattern(10, 1)), write(other, pattern(10, 2)), write(f / ".git" / "c.scx", pattern(10, 3));
        check(mod.addMap(own, err) && !fs::exists(f / ".stardraft"), "maps: one in the folder is there without the list", err);
        check(mod.addMap(other, err) && mod.addMap(other, err) && mod.addMap(away, err), "maps: two added", err);
        const Bytes listed = read(f / ".stardraft" / "maps.json");
        const std::string text(listed.begin(), listed.end());
        check(text.find("\"../Other/A.SCM\"") != std::string::npos && text.find("with-maps") == std::string::npos, "maps: their paths are from the mod's folder", text);
        const auto maps = mod.maps();
        check(maps.size() == 3 && fs::equivalent(maps[0].path, other) && !maps[0].inFolder && maps[0].there && fs::equivalent(maps[1].path, own) && maps[1].inFolder && !maps[2].there,
              "maps: by name, with the one that is not there");
        fs::rename(scratch / "with-maps", scratch / "with-maps-moved");
        GameMod moved;
        check(moved.open(scratch / "with-maps-moved" / "The Mod", err) && moved.maps().size() == 3 && moved.maps()[0].there, "maps: the folders at another place", err);
        check(moved.removeMap(scratch / "with-maps-moved" / "Other" / "A.SCM", err) && moved.maps().size() == 2 && fs::exists(scratch / "with-maps-moved" / "Other" / "A.SCM"),
              "maps: one off the list, its file stays", err);
        write(scratch / "with-maps-moved" / "The Mod" / ".stardraft" / "maps.json", Bytes{'{', 'x'});
        check(!moved.addMap(away, err) && moved.maps().size() == 1 && read(scratch / "with-maps-moved" / "The Mod" / ".stardraft" / "maps.json").size() == 2, "maps: a damaged list is not written", err);
        const std::string ansi = "{\"version\": 1, \"maps\": [\"K\xf6nig.scx\"]}";
        write(scratch / "with-maps-moved" / "The Mod" / ".stardraft" / "maps.json", Bytes(ansi.begin(), ansi.end()));
        check(!moved.addMap(away, err) && moved.maps().size() == 1, "maps: a list that is not UTF-8", err);
        GameMod::ExportReport r;
        check(moved.exportTo(scratch / "with-maps-export", r, err) && !fs::exists(scratch / "with-maps-export" / ".stardraft"), "maps: the list is not in the export", err);
    }
    {  // Damaged extended files: none opens, none is changed.
        const DatSchema& s = *DatSchema::find("flingy");
        const Bytes game = pattern(s.fileSize, 5);
        const Bytes good = extendedFile(uint32_t(s.entries), 1, arraysOf(table(s, game), 0));
        auto changed = [&](size_t at, uint8_t v) {
            Bytes b = good;
            b[at] = v;
            return b;
        };
        const std::vector<std::pair<std::string, Bytes>> bad = {
            {"a cut header", Bytes(good.begin(), good.begin() + 10)}, {"a cut file", Bytes(good.begin(), good.end() - 5)},
            {"version 2", changed(4, 2)},      {"too many fields", changed(14, 9)},       {"an offset past the end", changed(23, 0x7f)},
            {"a field two times", changed(28, 0)}, {"an array on another", changed(32, good[20])}, {"no field 6", changed(16 + 6 * 12, 99)}};
        int opened = 0;
        for (const auto& [what, b] : bad) {
            DatTable t = table(s, game);
            err.clear();
            const bool ok = t.setExtended(b, err);
            opened += ok;
            check(!ok && t.bytes() == game && !t.extended(), "damaged: " + what, err);
        }
        for (size_t n = 4; n < good.size(); n += 7) {  // (each length: no crash)
            DatTable t = table(s, game);
            t.setExtended(Bytes(good.begin(), good.begin() + std::ptrdiff_t(n)), err);
        }
    }
    {  // The loader (mod_loader.h): its command lines, and what is taken from GitHub's answer.
        namespace ml = mod_loader;
        check(ml::startArgs("s.exe", "My mod") == std::vector<std::string>{"s.exe", "My mod"}, "loader: the start");
        check(ml::startArgs("s.exe", "My mod", "a map.scx") == std::vector<std::string>{"s.exe", "My mod", "--map", "a map.scx"}, "loader: the start with a map");
        check(ml::packArgs("s.exe", "My mod", "out.exe", "My mod") == std::vector<std::string>{"s.exe", "My mod", "--pack", "out.exe", "--pack-name", "My mod"}, "loader: the program");
        const std::string sha(40, 'a'), at = "https://raw.githubusercontent.com/BoneHorror/sezam/main/bin/samase64.exe";
        auto json = [&](const std::string& url) { return "{\"sha\": \"" + sha + "\", \"size\": 2765312, \"download_url\": \"" + url + "\"}"; };
        uint64_t size = 0;
        std::string url, version;
        check(ml::parseListing(json(at), size, url, version) && size == 2765312 && url == at && version == sha, "loader: the download's address and size");
        check(!ml::parseListing(json("https://example.com/samase64.exe"), size, url, version) && !ml::parseListing("{\"message\": \"rate limit\"}", size, url, version),
              "loader: no other address");
        // The user's own file takes the place of StarDraft's copy; when it is gone there is none (the program asks again).
        const fs::path own = scratch / "own samase.exe";
        std::ofstream(own, std::ios::binary) << "MZ and more";
        std::ofstream(scratch / "notes.exe", std::ios::binary) << "text";
        check(ml::isProgram(own) && !ml::isProgram(scratch / "notes.exe") && !ml::isProgram(scratch / "none.exe"), "loader: a Windows program");
        ml::use(own);
        check(ml::find() == own, "loader: the user's own file");
        fs::remove(own);
        check(ml::find().empty(), "loader: the user's own file is gone");
        ml::use({});
#ifdef _WIN32
        // Make program with a stand-in for the loader: it writes the program from the copy it was given.
        const fs::path at2 = scratch / "pack test";
        fs::create_directories(at2 / "My mod" / "arr");
        std::ofstream(at2 / "My mod" / "arr" / "x.txt") << "x";
        std::ofstream(at2 / "My mod" / ".hidden") << "h";
        std::ofstream(at2 / "loader.cmd") << "@echo off\r\nif exist \"%~1\\.hidden\" exit /b 3\r\nif not exist \"%~1\\arr\\x.txt\" exit /b 4\r\nif not \"%~2\"==\"--pack\" exit /b 5\r\necho %~5>\"%~3\"\r\n";
        std::ofstream(at2 / "broken.cmd") << "@echo off\r\necho no luck\r\nexit /b 1\r\n";
        GameMod mod;
        std::string err;
        check(mod.open(at2 / "My mod", err), "loader: the mod opens");
        check(mod.pack(at2 / "loader.cmd", at2 / "out.exe", err) && fs::is_regular_file(at2 / "out.exe"), "loader: packs a clean copy " + err);
        check(!mod.pack(at2 / "broken.cmd", at2 / "out2.exe", err) && err == "no luck" && !fs::exists(at2 / "out2.exe"), "loader: its error is the message");
        check(!mod.pack(at2 / "loader.cmd", at2 / "My mod" / "out.exe", err), "loader: no program in the mod's folder");
#endif
        // Samase takes extended files only as a whole set.
        const fs::path f = scratch / "set";
        for (const std::string& name : GameMod::extendedSet()) write(f / "arr" / (name + ".dat"), Bytes{'D', 'a', 't', '+'});
        GameMod set;
        std::string why;
        bool any = false;
        check(set.open(f, why) && set.extendedGaps(&any).empty() && any && set.canStart(why), "loader: a whole set of extended files starts", why);
        write(f / "arr" / "orders.dat", Bytes{0, 0, 0, 0});
        fs::remove(f / "arr" / "buttons.dat");
        check(set.extendedGaps() == std::vector<std::string>{"orders", "buttons"} && !set.canStart(why), "loader: a part of the set does not start", why);
        for (const std::string& name : GameMod::extendedSet()) write(f / "arr" / (name + ".dat"), Bytes{0, 0, 0, 0});
        check(set.extendedGaps(&any).empty() && !any && set.canStart(why), "loader: classic files need no set");
    }
    {  // What is not a mod.
        GameMod mod;
        const fs::path f = scratch / "not-a-mod";
        write(f / "notes" / "a.txt", {'a'});
        check(!GameMod::isMod(f) && !mod.open(f, err), "a folder of other files is not a mod", err);
        check(!GameMod::create(f, mod, err) && files(f).size() == 1, "and no new mod is made in it", err);
        check(!mod.open(scratch / "missing", err), "nor is a folder that is not there", err);
        write(scratch / "eud" / "sound" / "a.wav", {'a'});
        check(GameMod::isMod(scratch / "eud"), "a folder with sound files is a mod");
        write(scratch / "eud" / "Map.eds", {'a'});
        check(!GameMod::isMod(scratch / "eud") && !mod.open(scratch / "eud", err), "an EUD project with sound files is not", err);
        GameMod::ExportReport r;
        check(GameMod::create(scratch / "empty", mod, err) && !mod.exportTo(scratch / "empty-out", r, err), "a mod with no files has no export", err);
    }
    {  // The plugins of a mod (stardraft/mod_plugins.h).
        namespace mp = stardraft::mod_plugins;
        GameMod mod;
        const fs::path f = scratch / "plugins";
        const Bytes dll{'M', 'Z'}, licence{'L'};
        check(GameMod::create(f, mod, err) && mp::list(mod).empty() && !mp::has(mod, "aise"), "plugins: none in a new mod", err);
        write(f / "samase" / "plugins", Bytes{'s', 'a', 'm', 'a', 's', 'e', '/', 'O', 't', 'h', 'e', 'r'});
        check(mp::add(mod, "aise", dll, licence, {}, err) && mp::list(mod) == std::vector<std::string>{"samase/Other", "samase/aise.dll"} && fs::exists(f / "samase" / "aise.dll"), "plugins: a new line after the ones that are there", err);
        check(mp::add(mod, "aise", dll, licence, {}, err) && mp::list(mod).size() == 2, "plugins: one line for each", err);
        check(mp::add(mod, "mtl", dll, licence, {}, err) && fs::exists(mp::settingsFile(mod)) && mp::problems(mod).empty(), "plugins: mtl gets its settings", err);
        check(!mp::add(mod, "aice", dll, licence, {}, err) && !mp::has(mod, "aice"), "plugins: aice needs an iscript.bin", err);
        check(!mp::add(mod, "mtl", {}, {}, {}, err), "plugins: no file, no plugin", err);
        {  // plugins64: the list of the 64-bit loader
            const fs::path l = scratch / "plugins64";
            GameMod m;
            check(GameMod::create(l, m, err), "plugins64: a mod", err);
            fs::create_directories(l / "samase");
            const std::string text = "samase/mtl64.dll\nsamase/aise64.dll\n";
            write(l / "samase" / "plugins64", Bytes(text.begin(), text.end())), write(l / "samase" / "mtl64.dll", dll), write(l / "samase" / "mtl.ini", Bytes{'\n'});
            check(mp::has(m, "mtl") && mp::has(m, "aise") && mp::problems(m).size() == 1 && mp::problems(m)[0].find("aise64.dll") != std::string::npos, "plugins64: read, with the names in it");
            check(mp::add(m, "aise", dll, licence, {}, err) && mp::list(m).size() == 2 && mp::problems(m).empty() && !fs::exists(l / "samase" / "plugins"), "plugins64: a new plugin goes in it", err);
        }
        fs::remove(f / "samase" / "mtl.dll");
        check(mp::problems(mod).size() == 1, "plugins: a missing file is a problem");
        {  // (the loader's own name of a plugin file)
            const fs::path q = scratch / "plugins-qdp";
            GameMod m;
            fs::create_directories(q);
            const bool made = GameMod::create(q, m, err);
            const std::string text = "samase/mtl.qdp\nsamase/Other.qdp\n";
            write(q / "samase" / "plugins", Bytes(text.begin(), text.end())), write(q / "samase" / "mtl.qdp", dll), write(q / "samase" / "mtl.ini", Bytes{'\n'});
            check(made && mp::has(m, "mtl") && !mp::has(m, "aise") && mp::problems(m).empty(), "plugins: a .qdp line is the plugin", err);
            check(mp::add(m, "mtl", dll, licence, {}, err) && mp::list(m).size() == 2 && !fs::exists(q / "samase" / "mtl.dll"), "plugins: on again makes no second line", err);
            check(mp::remove(m, "mtl", err) && mp::list(m) == std::vector<std::string>{"samase/Other.qdp"} && !fs::exists(q / "samase" / "mtl.qdp"), "plugins: a .qdp plugin goes, with its file", err);
        }
        check(mp::remove(mod, "mtl", err) && mp::remove(mod, "aise", err) && mp::list(mod) == std::vector<std::string>{"samase/Other"} && fs::exists(mp::settingsFile(mod)) && !fs::exists(f / "samase" / "aise.dll"), "plugins: removed, the settings stay", err);

        std::string ini = "; mine\r\n[timers]\r\nstim = 5\r\n\r\n[aura]\r\n; none\r\n";
        ini = mp::withValue(ini, "timers", "plague", "0x10"), ini = mp::withValue(ini, "timers", "stim", "7"), ini = mp::withValue(ini, "menu", "always_bw", "true");
        check(ini == "; mine\r\n[timers]\r\nstim = 7\r\nplague = 0x10\r\n\r\n[aura]\r\n; none\r\n\r\n[menu]\r\nalways_bw = true\r\n", "mtl: a value goes in its section, the rest stays", ini);
        check(mp::withValue(ini, "timers", "stim", std::nullopt).find("stim") == std::string::npos && mp::value(ini, "timers", "plague") == "0x10" && !mp::value(ini, "timers", "matrix"), "mtl: a value is read and taken out");
        {  // Sections, and changes of their lines alone
            const std::string t = "; a\r\n[aura]\r\nradius = 5\r\n; b\r\nsource_unit=1, 2\r\n\r\n[aura]\r\nradius = 6\r\n";
            const auto s = mp::sections(t);
            check(s.size() == 2 && s[0].lines.size() == 2 && s[0].lines[1].value == "1, 2" && s[1].lines[0].line == 7, "sections: read");
            check(mp::withLineValue(t, s[0].lines[1].line, "3") == "; a\r\n[aura]\r\nradius = 5\r\n; b\r\nsource_unit= 3\r\n\r\n[aura]\r\nradius = 6\r\n", "sections: a value");
            check(mp::withNewLine(t, s[0], "overlay", "4").find("source_unit=1, 2\r\noverlay = 4\r\n\r\n[aura]") != std::string::npos, "sections: a new value");
            check(mp::withoutSection(t, s[0]) == "; a\r\n; b\r\n\r\n[aura]\r\nradius = 6\r\n", "sections: one away, its comments stay", mp::withoutSection(t, s[0]));
            check(mp::withNewSection(t, "aura", {{"radius", "7"}}, s[0].line).find("source_unit=1, 2\r\n\r\n[aura]\r\nradius = 7\r\n\r\n[aura]\r\nradius = 6") != std::string::npos, "sections: a new one after another");
            check(mp::withNewSection("", "upgrade.1.level.0", {{"units", "0"}}) == "[upgrade.1.level.0]\nunits = 0\n" || mp::withNewSection("", "upgrade.1.level.0", {{"units", "0"}}) == "[upgrade.1.level.0]\r\nunits = 0\r\n", "sections: the first one");
            check(mp::withoutLine(t, s[1].lines[0].line).ends_with("[aura]\r\n") && mp::withSectionName(t, s[1], "timers").ends_with("[timers]\r\nradius = 6\r\n"), "sections: a line away, another name");
        }
        {  // Unit effects: the sections that are one effect, and the levels at which each counts
            const std::string t = "[upgrade.4.level.2]\nunits = 1, 0\ncooldown = 8\nhp_regen = 2\n[upgrade.9.level.0]\nunits = 3\nhp_regen = 5\n[upgrade.4.level.1]\nunits = 0,1\ncooldown = 9\n"
                                  "[upgrade.4.level.1]\nunits = 0, 1\ncooldown = 7\ncondition = burrowed\n[upgrade.9.level.0]\nunits = 3\nhp_regen = 5\n[upgrade.9.level.3]\nunits = 3\nstate = burrowed\nhp_regen = 5\n"
                                  "[upgrade.5.level.1]\nunits = 2\nshow_energy = 1\n[upgrade.5.level.2]\nunits = 2\nhp_regen = 1\n[upgrade.5.level.4]\nunits = 229\nhp_regen = 1\n[aura]\nsource_unit = 1\n";
            const auto s = mp::sections(t);
            std::string cards, levels;
            for (const mp::EffectCard& c : mp::effectCards(s)) {
                cards += std::to_string(c.upgrade) + ":";
                for (const size_t k : c.at) cards += std::to_string(k);
                cards += " ";
            }
            for (size_t k = 0; k < 9; ++k) {
                const auto l = mp::effectLevels(s, k);
                levels += (l.always ? "a" : std::to_string(l.from)) + "-" + std::to_string(l.to) + " ";
            }
            check(cards == "4:20 9:1 4:3 9:4 9:5 5:6 5:7 5:8 ", "unit effects: the levels of one effect are one card, others stay apart", cards);
            check(levels == "2--1 a--1 1-1 1-1 a--1 3--1 1-1 2-3 4--1 ", "unit effects: the levels at which a section counts", levels);
            // A copy of an effect with levels is a second card; states are the same by meaning.
            const std::string one = "[upgrade.7.level.1]\r\nunits = 1\r\nstate = order(10), burrowed\r\nhp_regen = 1 ; own words\r\n[upgrade.7.level.2]\r\nunits = 1\r\nstate=order( 0xa ),burrowed\r\nhp_regen = 2\r\n";
            const auto two = mp::effectCards(mp::sections(one + one));
            check(two.size() == 2 && two[0].at == std::vector<size_t>{0, 1} && two[1].at == std::vector<size_t>{2, 3}, "unit effects: a copy of one with levels is a card of its own");
            {   // A copy whose levels are not those of the first one any more: after Add level, a deleted level or another level.
                const auto cardsOf = [](const std::vector<int>& levels, bool more) {
                    std::string t, out;
                    for (const int l : levels) t += "[upgrade.7.level." + std::to_string(l) + "]\nunits = 1\nhp_regen = 2\n" + (more && l == 3 ? "cooldown = 4\n" : "");
                    for (const mp::EffectCard& c : mp::effectCards(mp::sections(t))) {
                        for (const size_t k : c.at) out += std::to_string(k);
                        out += " ";
                    }
                    return out;
                };
                check(cardsOf({1, 2, 3, 1, 2}, false) == "012 34 " && cardsOf({1, 3, 1, 2}, false) == "01 23 " && cardsOf({1, 2, 3, 1, 2, 3, 4}, true) == "012 3456 ", "unit effects: copies with other levels stay two cards", cardsOf({1, 2, 3, 1, 2, 3, 4}, true));
                check(cardsOf({1, 1, 1}, false) == "0 1 2 " && cardsOf({3, 1, 2}, false) == "120 ", "unit effects: the same level each time, and levels in another order", cardsOf({3, 1, 2}, false));
                check(cardsOf({1, 1, 2, 2}, false) == "0 1 2 3 " && cardsOf({1, 1, 2}, false) == "0 12 ", "unit effects: two effects that take turns stay apart", cardsOf({1, 1, 2, 2}, false));
            }
            {
                const auto read = mp::sections("[upgrade.7.level.1]\nunits = 1\nhp_regen = 5 + upgrade(player, 0x10) * 2\n[status_screen.1]\nunits = 1\ntext = Level {expr(upgrade ( (player + 1) , 17))}\n[sound_remaps]\n1 = 2 if upgrade(3, 18) >= 1 && my_upgrade(1, 19)\n[aura]\nsource_condition = upgrade(player, 20) == 0\n");
                check(mp::upgradesIn(read) == std::set<int>{16, 17, 18, 20}, "unit effects: the upgrades that formulas, tooltips, sounds and conditions read");
                const auto change = mp::sections("[upgrade.7.level.1]\nunits = 1, 2, 229\nset_unit_id = 3\n[upgrade.7.level.1]\nunits = 1\nset_unit_id = 3 + 1\n[upgrade.7.level.1]\nunits = 1\nhp_regen = 1\n");
                const auto fits = [](int unit, int) { return unit == 1; };
                check(mp::wrongUnitChanges(change[0], fits) == std::vector<std::pair<int, int>>{{2, 3}, {229, 3}} && mp::wrongUnitChanges(change[1], fits).empty() && mp::wrongUnitChanges(change[2], fits).empty(), "unit effects: units that cannot change into a unit of another size");
                const auto never = mp::sections("[upgrade.7.level.0]\nunits = 2\nset_unit_id = 3\n[upgrade.7.level.1]\nunits = 229\ncondition = unit_id == 1\nset_unit_id = 3\n");
                check(mp::wrongUnitChanges(never[0], fits).empty() && mp::wrongUnitChanges(never[1], fits).empty(), "unit effects: changes that mtl never does, or only for units of a condition");
                const std::string mod = "[upgrade.7.level.1]\nunits = 1\nhp_regen = 1\n[upgrade.8.level.1]\nunits = 2\nhp_regen = 2\n[upgrade.7.level.2]\nunits = 1\nhp_regen = 3\n", broken = "[timers]\nnonsense = 1\n";
                const auto with = mp::sections(mp::withUpgradeOf(mod, broken, 7));
                check(with.size() == 3 && with[1].name == "upgrade.7.level.1" && with[2].name == "upgrade.7.level.2" && with[2].lines.size() == 2, "unit effects: a mission gets all levels of the mod's upgrade");
                check(mp::withUpgradeOf(mod, "[upgrade.7.level.5]\nunits = 1\n", 7) == "[upgrade.7.level.5]\nunits = 1\n" && mp::withUpgradeOf(mod, broken, 9) == broken, "unit effects: levels that a mission has, and an upgrade that the mod does not have");
            }
            check(mp::effectLevels(mp::sections(one), 0).to == 1, "unit effects: a level ends the one below it with the same states");
            const auto own = mp::sections(one);
            const std::string renamed = mp::withSectionName(one, own[1], "upgrade.7.level.3"), valued = mp::withLineValue(one, own[1].lines[2].line, "9");
            std::string wantName = one, wantValue = one;
            wantName.replace(one.find("[upgrade.7.level.2]"), 19, "[upgrade.7.level.3]"), wantValue.replace(one.rfind('2'), 1, "9");
            check(renamed == wantName && valued == wantValue, "unit effects: a change writes only its own line", renamed + valued);
            int u = 0, l = 0;
            check(mp::effectName("upgrade.0x10.level.3", u, l) && u == 16 && l == 3 && !mp::effectName("aura", u, l) && !mp::effectName("upgrade.300.level.1", u, l) && !mp::effectName("upgrade.1", u, l), "unit effects: the name of a section");
        }
        const char* good =
            "[timers]\nensnare= 0x48\nunit_deaths = 2: 3000, 65: 250\n[orders]\nzerg_training = true\nbunker_unit = 1, 2, 16\n[rally]\ncan_rally = 1, 2\ndefault_order = ground:6, unit:rclick\nunit.5 = ground: 6, unit: 0x7\n"
            "[lighting]\nstart = (1.0, .5, 0.3)\nend=(1,1,1)\ncycle = 100\ndeath = (0, 5)\n[map]\nenable_map_dat_files = true\nunits_dat = 0, 1\n"
            "[upgrade.1.level.0]\nunits = 0, 0x41\nstate = burrowed, order(1, 2)\ncondition = (hitpoints < 40 && !under_storm) || upgrade(player, 3) >= 1\nhp_regen = -10\nplayer_color = (frame_count % 255, min(3, 4), 0)\n"
            "[aura]\nradius = bw_circle 96\nsource_unit = 3\naffected_players = 0, 13\nenergy_regen = 5 + energy / 2\ntarget_condition = dat(0, 5, unit_id) == 3\n[status_screen.weapon.x]\ntext = Hits {damage*2@5} {{x}} {expr(hitpoints), 1 = one, * = many {cooldown} }\nweapons = 1\n[sound_remaps]\n5 = 6 if unit_id == 5\n";
        const auto okList = mp::checkSettings(good);
        check(okList.empty(), "mtl: right settings", okList.empty() ? "" : std::to_string(okList[0].line) + ": " + okList[0].text);
        for (const char* bad : {"[timer]\n", "[timers]\nstimm = 5\n", "[timers]\nstim = -1\n", "[timers]\nstim\n", "stim = 5\n", "[lighting]\nstart = 1.0,0.3,0.3\n", "[lighting]\nstart = {1.0,0.3,0.3}\n", "[orders]\nzerg_training = yes\n",
                                "[aura]\nradius = 5\nsource_unit = 1\n", "[upgrade.1.level.0]\nhp_regen = 5\n", "[upgrade.1]\nunits = 1\n", "[upgrade.1.level.0]\nunits = 1\nhp_regen = 5 +\n",
                                "[upgrade.1.level.0]\nunits = 1\ncondition = hitpoints\n", "[upgrade.1.level.0]\nunits = 1\ncondition = blind && parasited || disabled\n", "[upgrade.1.level.0]\nunits = 1\nhp_regen = foo\n", "[upgrade.1.level.0]\nunits = 1\nhp_regen = dat(units, 5, unit_id)\n",
                                "[status_screen.weapon.x]\ntext = Hits {hitpoints}\nweapons = 1\n", "[status_screen.weapon.x]\ntext = a } b\nweapons = 1\n"})
            check(mp::checkSettings(bad).size() == 1, std::string("mtl: refused: ") + bad);
        static const struct { bool taken; const char* text; } kRead[] = {
#include "mtl_settings_cases.inc"
        };
        for (const auto& c : kRead) {
            std::string ini;
            for (const char* p = c.text; *p; ++p) {
                if (*p == '\\' && p[1] == 'n') ini += '\n', ++p;
                else if (*p == '\\' && p[1] == 'x') ini += char(std::stoi(std::string(p + 2, 2), nullptr, 16)), p += 3;
                else ini += *p;
            }
            const auto l = mp::checkSettings(ini);
            check(l.empty() == c.taken, std::string("mtl reads the same: ") + c.text, l.empty() ? "" : l[0].text);
        }
        mod_expr::run();
        for (const mp::Setting& s : mp::settings()) {
            const std::string v = s.type == mp::SettingType::Switch ? "true" : s.type == mp::SettingType::Color ? "(1.0, 0.5, 0.5)" : s.type == mp::SettingType::Number ? "5" : std::string(s.key) == "can_rally" ? "1, 2" : std::string(s.key) == "default_order" ? "ground:6, unit:rclick" : std::string(s.key) == "death" ? "(6, 127)" : std::string(s.key) == "config_death" ? "101" : "1: 5";
            check(mp::valueProblem(s, v).empty() && !mp::valueProblem(s, "x").empty(), std::string("mtl: a setting of the list: ") + s.key);
        }
        Bytes isc;
        std::string text;
        if (!game) {  // (needs the game's files)
        } else if (data.readFile("scripts\\iscript.bin", isc, err)) {
            check(mp::iscriptText(isc, text, err), "aice: the game's scripts as text", err);
            if (const char* to = std::getenv("ISCRIPT_OUT")) write(to, Bytes(text.begin(), text.end()));
        } else check(false, "aice: the game's iscript.bin", err);
    }
    std::printf("%s\n", failures ? "FAILED" : "all ok");
    return failures ? 1 : 0;
}
