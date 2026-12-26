// A StarCraft: Remastered mod's folder (include/stardraft/game_mod.h; docs/spec/game-mods.md): the .dat files opened,
// changed, saved and opened again with nothing lost, the files that stay as they are, and the export's layout.
//
// usage: game_mod_test <scratch dir> [install dir]   (the install: also with the game's own .dat files)

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "stardraft/dat_edit.h"
#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
// `err`: the message of the call that `ok` is from (a reference: read after the call).
static void check(bool ok, const std::string& what, const std::string& err = {}) {
    std::printf("%s  %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), err.empty() ? "" : ": ", err.c_str());
    if (!ok) ++failures;
}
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

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "usage: game_mod_test <scratch dir> [install dir]\n"), 2;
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
        if (!game) continue;
        Bytes b;
        check(data.readFile("arr\\" + s.name + ".dat", b, err) && GameMod::datKind(b, s) == GameMod::DatKind::Classic, s.name + ": the game's file is in the classic format");
        roundTrip(scratch / "game", s, b);
    }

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
        Bytes ext = pattern(400, 9);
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
        check(r.notes.size() == 1 && r.notes[0].find("orders.dat") != std::string::npos, "a note for the cut orders.dat only");
        check(!mod.exportTo(out, r, err) && !err.empty(), "no export into a folder with files", err);
        check(!mod.exportTo(f / "copy", r, err) && !fs::exists(f / "copy"), "no export into the mod itself", err);
        check(!mod.exportTo(f, r, err), "nor onto it", err);
        GameMod copy;
        DatTable c = table(units, stock);
        check(copy.open(out, err) && copy.loadTable(c, err) && c.bytes() == u.bytes(), "the export opens as a mod with the same values");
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
    std::printf("%s\n", failures ? "FAILED" : "all ok");
    return failures ? 1 : 0;
}
