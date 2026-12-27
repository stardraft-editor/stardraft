// Firegraft projects (include/stardraft/firegraft.h; docs/spec/game-mods.md): a made-up .fgp read, its requirements and
// buttons moved into extended .dat tables, and damaged files refused.
//
// usage: firegraft_test [a .fgp file]   (also reads that file and prints what it has)

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/firegraft.h"

using namespace stardraft;

static int failures = 0;
static void check(bool ok, const std::string& what, const std::string& err = {}) {
    std::printf("%s  %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), err.empty() ? "" : ": ", err.c_str());
    if (!ok) ++failures;
}

// --- The format, written here from its description and not with the library's code ---
static void le(Bytes& b, uint32_t v, int size) {
    for (int k = 0; k < size; ++k) b.push_back(uint8_t(v >> (8 * k)));
}
struct Part {
    std::string name;
    Bytes body;
};
static Bytes joined(const std::vector<Part>& parts) {
    Bytes b;
    for (const Part& p : parts) {
        b.insert(b.end(), p.name.begin(), p.name.end());
        le(b, uint32_t(p.body.size()), 4);
        b.insert(b.end(), p.body.begin(), p.body.end());
    }
    return b;
}
struct Need {
    int entry;
    std::vector<uint16_t> words;
    int on;
};
static Bytes needs(const std::vector<Need>& all) {
    Bytes b;
    le(b, uint32_t(all.size()), 2);
    for (const Need& n : all) {
        le(b, uint32_t(n.entry), 1), le(b, uint32_t(n.words.size()), 1);
        for (uint16_t w : n.words) le(b, w, 2);
        le(b, uint32_t(n.on), 1);
    }
    return b;
}
static void button(Bytes& b, int pos, uint32_t condition, uint32_t action, int name) {
    le(b, uint32_t(pos), 2), le(b, 228, 2), le(b, condition, 4), le(b, action, 4), le(b, 5, 2), le(b, 6, 2), le(b, uint32_t(name), 2), le(b, uint32_t(name + 1), 2);
}
// Unit 0 and unit 32 (both have the Marine's set in the game) with a new set; the Goliath with the Marine's own set; the
// SCV with another status panel; state 238 with no panel.
static std::vector<Part> sample() {
    Bytes unit, buts, edits;
    le(unit, 4, 2);
    for (int v : {0, 2, 120}) le(unit, uint32_t(v), 1);
    le(unit, 7, 2), le(unit, 1, 1), le(unit, 0, 1), le(unit, 1, 1), le(unit, 0, 1);  // linked to unit 7
    for (int v : {32, 2, 120}) le(unit, uint32_t(v), 1);
    le(unit, 0xFFFF, 2), le(unit, 1, 1), le(unit, 32, 1), le(unit, 1, 1), le(unit, 0, 1);
    for (int v : {3, 6, 69}) le(unit, uint32_t(v), 1);
    le(unit, 0xFFFF, 2), le(unit, 1, 1), le(unit, 3, 1), le(unit, 2, 1), le(unit, 1, 1);  // a building's panel
    for (int v : {238, 1, 121}) le(unit, uint32_t(v), 1);
    le(unit, 0xFFFF, 2), le(unit, 0, 1);
    le(buts, 2, 2);
    le(buts, 119, 1), le(buts, 2, 1), button(buts, 1, 3, 9, 664), button(buts, 9, 0xABCD0003, 10, 700);
    le(buts, 120, 1), le(buts, 1, 1), button(buts, 4, 3, 11, 666);
    le(edits, 1, 2), le(edits, 5, 4), le(edits, 1, 4);
    return {{"FgPa", {'1', '.', '1', '6', '.', '1', 0}},
            {"Unit", unit},
            {"Buts", buts},
            {"UntR", needs({{7, {0xFF02, 106, 0xFF08, 0xFFFF}, 1}, {0, {111, 0xFFFF}, 44}, {1, {0xFF02, 111, 0xFFFF}, 0}})},
            {"UpgR", needs({{0, {0xFF1F, 122, 0xFFFF, 0xFF20, 116, 0xFFFF}, 1}})},
            {"TecR", needs({{5, {0xFF05}, 1}})},  // (no end)
            {"TecU", needs({})},
            {"OrdR", needs({{0x24, {0xFF05, 0xFFFF}, 1}})},
            {"ExEd", edits},
            {"SUni", {1, 2, 3}}};
}

// A table of zeros in the extended format.
static bool extendedTable(DatTable& t, const DatTable* units, const char* name, std::string& err) {
    const DatSchema& s = *DatSchema::find(name);
    t = DatTable();
    t.setValues(s, Bytes(s.fileSize), Bytes(s.fileSize));
    return t.makeExtended(units ? *units : t, err);
}

static bool intoTables(const Firegraft& f, DatTable (&t)[4], ButtonSets& sets, std::string& err) {
    const char* names[] = {"units", "upgrades", "techdata", "orders"};
    for (int i = 0; i < 4; ++i)
        if (!extendedTable(t[i], i ? &t[0] : nullptr, names[i], err)) return false;
    return f.into(t[0], t[1], t[2], t[3], sets, err);
}

static void reads() {
    std::string err;
    Firegraft f;
    check(f.load(joined(sample()), err) && f.version() == "1.16.1" && f.exeEdits() == 1, "read", err);
    check(f.units().size() == 4 && f.units()[0].linked == 7 && f.units()[0].buttonSet == 120 && !f.units()[3].panel, "units");
    const UnitLooks looks;
    check(f.units()[2].status == looks.stockStatus(106) && f.units()[2].display == looks.stockDisplay(106) && f.panelUnits() == std::vector<int>{3}, "status panels");
    check(f.sets().size() == 2 && f.sets().count(120) && f.sets().count(121), "button sets: their numbers are the units'");
    const std::vector<Button>& b = f.sets().at(120);
    check(b.size() == 2 && b[0].pos == 1 && b[0].icon == 228 && b[0].condition == ButtonSets::conditions()[3].address && b[0].action == ButtonSets::actions()[9].address &&
              b[0].conditionArg == 5 && b[0].actionArg == 6 && b[0].enabledString == 664 && b[0].disabledString == 665,
          "a button");
    check(b[1].condition == b[0].condition, "a button: the high half of a function's number does not count");
    const auto& units = f.requirements(0);
    check(units.size() == 3 && units.at(7).ops == std::vector<RequirementOp>{{0xFF02, 106}, {0xFF08}} && units.at(0).used && !units.at(1).used, "requirements");
    check(f.requirements(1).at(0).ops == std::vector<RequirementOp>{{0xFF1F}, {122}, {0xFFFF}, {0xFF20}, {116}}, "requirements: levels");
    std::vector<RequirementList> lists;
    check(f.requirementLists(0, 228, lists, err) && lists.size() == 228 && lists[0].used && !lists[1].used && !lists[2].used, "requirements: a list off, and none", err);
    check(!f.requirementLists(0, 7, lists, err), "requirements: an entry that is not in the table", err);
}

static void moves() {
    std::string err;
    Firegraft f;
    DatTable t[4];
    ButtonSets sets;
    check(f.load(joined(sample()), err) && intoTables(f, t, sets, err), "into the .dat tables", err);
    if (failures) return;
    const DatField *set = t[0].field("Button Set"), *link = t[0].field("Linked Button Unit");
    auto card = [&](int u) { return sets.set(int(t[0].value(*set, u))); };
    ButtonSets game;
    const std::vector<uint32_t> own = DatTable::extendedDefault("units", 0x44);
    game.setModFile(DatTable::extendedFile("buttons"), err);
    check(card(0) == f.sets().at(120) && card(32) == card(0) && card(238) == f.sets().at(121), "buttons: the changed units have the new sets");
    check(card(3) == game.set(int(own[0])) && !card(3).empty(), "buttons: a unit with another unit's own set");
    int wrong = 0;
    for (int u = 0; u < 261; ++u)
        if (u != 0 && u != 32 && u != 3 && u != 238) wrong += card(u) != game.set(int(own[size_t(u)]));
    check(!wrong, "buttons: the other units keep the game's", std::to_string(wrong));
    check(t[0].value(*link, 0) == 7 && t[0].value(*link, 32) == 0xFFFF && t[0].value(*link, 1) == DatTable::extendedDefault("units", 0x45)[1], "buttons: linked units");
    ButtonSets back;
    check(back.setModFile(sets.modFile(), err) && back.count() == sets.count() && back.set(int(t[0].value(*set, 0))) == card(0), "buttons: the file", err);
    for (int k = 0; k < Requirements::kKinds; ++k) {
        std::vector<RequirementList> want, have;
        const DatTable& table = k == 0 ? t[0] : k == 1 ? t[1] : k == 4 ? t[3] : t[2];
        check(f.requirementLists(k, table.schema().entries, want, err) && table.requirementLists(k, have, err) && have == want, std::string("requirements: ") + Requirements::kind(k).name, err);
    }
    std::vector<RequirementList> orders;
    t[3].requirementLists(4, orders, err);
    check(orders[0x24].ops == std::vector<RequirementOp>{{0xFF05}, {0xFF0C}} && orders[0x66].ops == std::vector<RequirementOp>{{0xFF13}}, "requirements: Samase's two lists of orders");

    // A changed set that all its units have takes the place of theirs; no unit has a set: a new one.
    const size_t was = size_t(game.count());
    check(size_t(sets.count()) > was, "buttons: a set that other units have stays");
    std::vector<Part> p = sample();
    p[1].body = {1, 0, 7, 1, 71, 0xFF, 0xFF, 0};  // the SCV: number 71, its own
    p[2].body = {2, 0, 70, 0, 200, 0};
    check(f.load(joined(p), err) && intoTables(f, t, sets, err) && size_t(sets.count()) == was + 1 && t[0].value(*t[0].field("Button Set"), 7) == own[7] && card(7).empty(), "buttons: a set in its own place", err);
}

static void refuses() {
    std::string err;
    Firegraft f;
    DatTable t[4];
    ButtonSets sets;
    const Bytes good = joined(sample());
    auto with = [&](size_t part, Bytes body) {
        std::vector<Part> p = sample();
        p[part].body = std::move(body);
        return joined(p);
    };
    check(!f.load({}, err) && !f.load({'D', 'a', 't', '+', 0, 0, 0, 0}, err), "another file is refused", err);
    check(!f.load(with(1, {2, 0, 7, 1, 71, 0xFF, 0xFF, 0, 7, 1, 71, 0xFF, 0xFF, 0}), err), "a unit twice is refused", err);
    check(!f.load(with(1, {1, 0, 7, 1, 71, 0xFF, 0xFF, 0, 0}), err), "bytes after the last unit are refused", err);
    check(!f.load(with(2, {1, 0, 70, 255}), err), "a count past the end is refused", err);
    check(!f.load(with(3, needs({{0, {0xFF02}, 1}})), err), "a step with no value is refused", err);
    std::vector<Part> p = sample();
    p.erase(p.begin() + 4);
    check(!f.load(joined(p), err), "a missing part is refused", err);
    p = sample(), p.push_back(p[1]);
    check(!f.load(joined(p), err), "a part twice is refused", err);
    check(f.load(good, err) && !f.load({}, err) && f.units().size() == 4, "a refused file changes nothing");

    check(f.load(with(1, {1, 0, 7, 1, 150, 0xFF, 0xFF, 0}), err) && !intoTables(f, t, sets, err) && !sets.mod(), "a button set that is not there is refused", err);
    check(f.load(with(4, needs({{200, {0xFFFF}, 1}})), err) && !intoTables(f, t, sets, err), "requirements of an entry that is not there are refused", err);
    check(f.load(with(0, {'1', '.', '1', '5', '.', '1', 0}), err) && !intoTables(f, t, sets, err), "another version of the game is refused", err);

    // Each length, and each byte with other values: read or refused, never a read past the end.
    int read = 0;
    for (size_t n = 0; n < good.size(); ++n) read += f.load(Bytes(good.begin(), good.begin() + std::ptrdiff_t(n)), err);
    for (size_t i = 0; i < good.size(); ++i)
        for (int v : {0, 1, 0x7F, 0x80, 0xFF}) {
            Bytes b = good;
            b[i] = uint8_t(v);
            if (!f.load(b, err)) continue;
            ++read;
            std::vector<int> a, c;
            f.buttonSets(sets, a, c, err), f.panelUnits();
        }
    check(read > 0, "damaged files: " + std::to_string(read) + " read, the others refused");
}

static void real(const char* path) {
    std::ifstream in(path, std::ios::binary);
    const Bytes b((std::istreambuf_iterator<char>(in)), {});
    std::string err;
    Firegraft f;
    check(f.load(b, err), "the file", err);
    std::printf("  version %s, %zu units, %zu button sets, %zu units with another status panel, %d program edits\n", f.version().c_str(), f.units().size(), f.sets().size(), f.panelUnits().size(), f.exeEdits());
    for (int k = 0; k < Requirements::kKinds; ++k) {
        size_t off = 0;
        for (const auto& [entry, l] : f.requirements(k)) off += !l.used;
        std::printf("  requirements, %s: %zu lists, %zu off\n", Requirements::kind(k).name, f.requirements(k).size(), off);
    }
    DatTable t[4];
    ButtonSets sets;
    check(intoTables(f, t, sets, err), "the file into the .dat tables", err);
    std::printf("  buttons.dat: %d sets; units with another status panel:", sets.count());
    for (int u : f.panelUnits()) std::printf(" %d", u);
    std::printf("\n");
}

int main(int argc, char** argv) {
    reads();
    moves();
    refuses();
    if (argc > 1) real(argv[1]);
    std::printf("%s\n", failures ? "FAILED" : "all ok");
    return failures ? 1 : 0;
}
