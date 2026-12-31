#pragma once

// .dat editing for EUD projects: the field layout of each .dat (generated data,
// src/data/dat_schema.inc), a table of values (the game's stock file plus the project's edits),
// and the code that puts edits into a map at build time (masked memory writes in epScript).

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;

struct DatField {
    int index = 0;            // position in the .dat's field list
    std::string name;
    int size = 1;             // bytes per value: 1, 2 or 4
    int first = 0, last = 0;  // entries the field covers
    int group = 1, groupIndex = 1;  // interleaved fields: group members stored side by side per entry
    uint32_t fileOffset = 0;  // of entry `first`
    uint32_t memory = 0;      // address of entry `first` in StarCraft's memory (1.16.1 layout, which
                              // euddraft maps onto Remastered)
    // A field in more than one array in memory (portdata.dat: idle portraits, then talking portraits): from
    // entry `first` of a run on, the values are at its address.
    struct MemoryRun {
        int first = 0;
        uint32_t address = 0;
    };
    std::vector<MemoryRun> moreMemory;
    std::string ref;          // the .dat this value is an index into ("" if none)
    std::vector<std::string> flags;      // bit names, when the value is a set of flags
    std::vector<std::string> valueNames; // names of the values, when it is a choice
    int section = 0, order = 0;          // where the editor shows it
    bool isSigned = false;               // an extended field that can be below 0 (its bytes are two's complement)

    bool covers(int entry) const { return entry >= first && entry <= last; }
    uint32_t stride() const { return uint32_t(size * group); }
    uint32_t maxValue() const { return size == 4 ? 0xFFFFFFFFu : (1u << (8 * size)) - 1; }
    // Where an entry's value is in the game's memory (0: unknown).
    uint32_t address(int entry) const {
        if (!memory) return 0;
        int from = first;
        uint32_t at = memory;
        for (const MemoryRun& r : moreMemory)
            if (entry >= r.first) from = r.first, at = r.address;
        return at + uint32_t(entry - from) * stride();
    }
    // The memory ranges [begin, end) the field's values take.
    std::vector<std::pair<uint32_t, uint32_t>> memoryRanges() const;
};

struct DatSchema {
    std::string name;  // "units"
    int entries = 0;
    uint32_t fileSize = 0;
    std::vector<std::string> sections;  // section names, in order
    std::vector<DatField> fields;       // in file order
    // StarCraft: Remastered does not give a map this memory: a read or a write stops the map with the EUD error (measured
    // in 1.23.10.13515: all of sfxdata.dat, and portdata.dat but Portrait File).
    bool stopsMap(const DatField& f) const { return name == "sfxdata" || (name == "portdata" && f.name != "Portrait File"); }
    // A value that crashes the game when it is used, or with which the game cannot make the unit (tried in the game test tool):
    // Explosion Type 19, 20, 23 and above 24, Sight Range above 11, an Iscript ID that iscript.bin does not have, and a
    // Graphics (units.dat), Sprite (flingy.dat) or Image File past the end of its table.
    // `counts`: the entries of other tables, for a mod with extended ones ("iscript": any script, the mod has its own).
    bool badValue(const DatField& f, uint32_t v, const std::map<std::string, int>* counts = nullptr) const;
    // A Cosmonarchy table (mods/cmbw_table_edit.h): badValue has that game's rules. A value that points past the end of
    // its table (`counts`), a Sight Range above 20, and a number that table_edit cannot read are bad.
    bool cosmonarchy = false;
    // nullptr if unknown.
    static const DatSchema* find(const std::string& name);
    static const std::vector<DatSchema>& all();
    // A readable name for each entry ("Gauss Rifle (Normal)", "Die", "Scourge Shadow"); empty for units,
    // which take theirs from stat_txt.tbl. "icons" names the command icons (cmdicons.grp frames).
    static const std::vector<std::string>& entryNames(const std::string& dat);
};

struct RequirementList;  // (dat_extras.h)

class DatTable {
public:
    // The stock file from the game (arr\<name>.dat).
    bool load(const GameData& data, const DatSchema& schema, std::string& error);
    const DatSchema& schema() const { return *schema_; }
    // A table of a schema with no fields and no values (the editor's Strings tab in its Table view: a row for each
    // string, its text the one column).
    void setSchemaOnly(const DatSchema& schema) { schema_ = &schema, stock_.clear(), data_.clear(); }
    // A table of values that are not a .dat file's (a classic map's unit, upgrade and tech settings in the Table view):
    // `stock` the game's values, `data` the values now, both laid out as the schema's fields say.
    void setValues(const DatSchema& schema, Bytes stock, Bytes data) { schema_ = &schema, stock_ = std::move(stock), data_ = std::move(data); }

    uint32_t value(const DatField& f, int entry) const { return read(data_, f, entry); }
    uint32_t stock(const DatField& f, int entry) const { return read(stock_, f, entry); }
    void set(const DatField& f, int entry, uint32_t v);
    bool changed(const DatField& f, int entry) const { return value(f, entry) != stock(f, entry); }
    bool entryChanged(int entry) const;
    int changedCount() const;  // values that differ from stock
    void reset(const DatField& f, int entry) { set(f, entry, stock(f, entry)); }
    // The whole table, for undo: read it, and put an earlier copy back.
    const Bytes& bytes() const { return data_; }
    const Bytes& stockBytes() const { return stock_; }  // the game's file
    void setBytes(const Bytes& b);  // (an extended table: also one with another number of entries, or the classic file it was made from)

    // --- Samase's extended format ("Dat+", docs/dev/research-game-mods.md), for mods ---
    // sfxdata.dat has no such file: setExtended refuses it, and setRows makes its table.
    // The bytes stay the file's own, and the schema is the table's: each array that has a value for each entry is a
    // field, at the place and with the width that the file gives. The other arrays (requirements, lists) stay as they are.
    // The game's value of a field is the game's file's; for what that file does not have, the value when the file opened.
    static bool isExtended(const Bytes& file);
    bool setExtended(const Bytes& file, std::string& error);  // after load(); false: nothing changed
    bool extended() const { return own_ != nullptr; }
    // sfxdata.dat with more entries, in memory only (a mod's list of sounds is another file: stardraft/sfx_list.h). `rows`: for each entry
    // the values of the fields, in their order; `names`: what the values of the first field stand for. setBytes and addEntry keep the names.
    bool setRows(const std::vector<std::vector<uint32_t>>& rows, const std::vector<std::string>& names, std::string& error);
    // What the reset of these rows gives (none: the game's values), before setRows.
    void setRowStock(std::vector<std::vector<uint32_t>> rows) { rowStock_ = std::move(rows); }
    // The entries that the game keeps for "none" (weapon 130): [first, first + count). Extended tables only, else count 0.
    std::pair<int, int> reserved() const;
    // The classic table as an extended one, with every field that Samase's whole set has (its defaults: Tatti 3's, in
    // src/data/samase_defaults.inc). `units`: the mod's units, for the sight upgrades of upgrades.dat. See GameMod::extend.
    bool makeExtended(const DatTable& units, std::string& error);
    // The files of the set that have no classic table here: "mapdata" and "buttons". `classicMaps`: the mod's own mapdata.dat.
    static Bytes extendedFile(const std::string& dat, const Bytes& classicMaps = {});
    // The default values of one field of the set, one for each entry.
    static std::vector<uint32_t> extendedDefault(const std::string& dat, int id);
    // The requirement lists of kind `k` (Requirements::kind: its .dat must be this table), one for each entry; of a classic table,
    // Samase's default ones. False: the file's lists are damaged.
    bool requirementLists(int k, std::vector<RequirementList>& lists, std::string& error) const;
    // Into an extended table, which writes all lists of the kind again. False: they do not fit (65535 words).
    bool setRequirementLists(int k, const std::vector<RequirementList>& lists, std::string& error);
    // A copy of entry `from` as the last entry, in an extended table.
    bool canAddEntry(std::string& why) const;
    bool addEntry(int from, std::string& error);
    // Takes the last entry out: only one that the game does not have, and none of the reserved ones. The others keep their numbers.
    bool canRemoveLast() const;
    bool removeLast(std::string& error);
    // The values in the classic layout: the game's entries only, each value cut to its classic width.
    Bytes classicBytes() const;
    // The entries of the other tables (DatSchema::badValue).
    void setRefCounts(std::map<std::string, int> counts) { refCounts_ = std::move(counts); }

    // The project's edits: a complete .dat file (written only when something differs from stock;
    // removed when nothing does). Loading a missing file is fine: no edits. A file that does not load is not
    // saved over or removed: saveEdits refuses until a load succeeds.
    bool loadEdits(const std::filesystem::path& file, std::string& error);
    bool saveEdits(const std::filesystem::path& file, std::string& error) const;
    bool editsFailed() const { return editsFailed_; }  // the last loadEdits did not load the file

    // epScript: one masked SetMemoryX per dword holding changed bytes, run once at map start. Without the fields that
    // stop a map (stopsMap).
    std::string editsScript() const;
    int writtenCount() const;  // the changed values that editsScript writes
    // Build's notes: one message per field with changed values that editsScript leaves out, or with a bad value.
    std::vector<std::string> editNotes() const;
    // A bad value (DatSchema::badValue) that is not the game's own for the entry: the editor and the CLI do not set it.
    bool badValue(const DatField& f, int entry, uint32_t v) const { return badValue(f, v) && v != stock(f, entry); }
    bool badValue(const DatField& f, uint32_t v) const { return schema_->badValue(f, v, &refCounts_); }
    bool stopsMap(const DatField& f) const { return schema_->stopsMap(f); }

    const DatField* field(const std::string& name) const;

private:
    bool setFormat(const Bytes& file, std::string& error);  // (setExtended, for each table)
    static uint32_t read(const Bytes& b, const DatField& f, int entry);
    const DatSchema* schema_ = nullptr;
    Bytes stock_, data_;
    std::shared_ptr<const DatSchema> own_;      // an extended table's schema (schema_ is it)
    const DatSchema* classic_ = nullptr;        // the game's file, of an extended table
    Bytes classicStock_;
    std::vector<std::vector<uint32_t>> rowStock_;  // setRowStock
    std::map<int, std::vector<uint32_t>> opened_;  // an extended table's values when it opened, by the field's index
    std::map<std::string, int> refCounts_;
    bool editsFailed_ = false;  // the project's file did not load
};

}  // namespace stardraft
