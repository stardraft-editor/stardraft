#include "stardraft/dat_edit.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>

#include "file_write.h"
#include "tbl.h"
#include "stardraft/game_data.h"

namespace stardraft {

namespace {

struct DatFieldDef {
    const char* dat;
    int index;
    const char* name;
    int size, first, last, group, groupIndex;
    uint32_t fileOffset, memory;
    const char* ref;
    const char* flags;   // '|'-separated
    const char* values;  // '|'-separated
    int section, order;
};
struct DatFileDef {
    const char* name;
    int entries;
    uint32_t size;
    const char* sections;  // '|'-separated
};
struct DatMemoryRunDef {
    const char* dat;
    int index, first;
    uint32_t address;
};
#include "data/dat_schema.inc"

std::vector<std::string> split(const char* s) {
    std::vector<std::string> out;
    std::string cur;
    for (; s && *s; ++s) {
        if (*s == '|') out.push_back(cur), cur.clear();
        else cur += *s;
    }
    if (!cur.empty() || !out.empty()) out.push_back(cur);
    return out;
}

// Names that the generated schema does not have (website/help/units-dat.html says the same): the values of a choice, or the flags.
struct MoreNames {
    const char *dat, *field, *flags, *values;
};
constexpr MoreNames kMoreNames[] = {
    {"units", "Right-click Action", "", "No commands, auto attack|Move, attack|Move, no attack|No move, attack|Harvest|Harvest, repair|Nothing"},
    {"units", "AI Internal", "Not in army counts|No guard post", ""},
};
// A unit's direction: 32 from up, clockwise, then a random one.
std::vector<std::string> directionNames() {
    std::vector<std::string> out;
    for (int i = 0; i < 32; ++i) {
        std::string s = std::to_string(i * 45 / 4);
        if (i % 4) s += i % 4 == 1 ? ".25" : i % 4 == 2 ? ".5" : ".75";
        out.push_back(s + "\xC2\xB0" + (i == 0 ? " (up)" : i == 8 ? " (right)" : i == 16 ? " (down)" : i == 24 ? " (left)" : ""));
    }
    out.push_back("Random");
    return out;
}

std::vector<DatSchema> buildSchemas() {
    std::vector<DatSchema> out;
    for (const auto& f : kDatFiles) {
        DatSchema s;
        s.name = f.name, s.entries = f.entries, s.fileSize = f.size, s.sections = split(f.sections);
        for (const auto& d : kDatFields) {
            if (s.name != d.dat) continue;
            DatField x;
            x.index = d.index, x.name = d.name, x.size = d.size, x.first = d.first, x.last = d.last;
            x.group = d.group, x.groupIndex = d.groupIndex, x.fileOffset = d.fileOffset, x.memory = d.memory;
            x.ref = d.ref, x.flags = split(d.flags), x.valueNames = split(d.values), x.section = d.section, x.order = d.order;
            for (const MoreNames& n : kMoreNames)
                if (s.name == n.dat && x.name == n.field) x.flags = split(n.flags), x.valueNames = split(n.values);
            if (s.name == "units" && x.name == "Unit Direction") x.valueNames = directionNames();
            for (const auto& r : kDatMemoryRuns)
                if (s.name == r.dat && x.index == r.index) x.moreMemory.push_back({r.first, r.address});
            s.fields.push_back(std::move(x));
        }
        out.push_back(std::move(s));
    }
    return out;
}

}  // namespace

#include "data/dat_names.inc"

const std::vector<std::string>& DatSchema::entryNames(const std::string& dat) {
    static const std::map<std::string, std::vector<std::string>> names = [] {
        std::map<std::string, std::vector<std::string>> m;
        for (const auto& d : kDatNames) m[d.dat].assign(d.names, d.names + d.count);
        return m;
    }();
    static const std::vector<std::string> none;
    auto it = names.find(dat);
    return it != names.end() ? it->second : none;
}

const std::vector<DatSchema>& DatSchema::all() {
    static const std::vector<DatSchema> schemas = buildSchemas();
    return schemas;
}

const DatSchema* DatSchema::find(const std::string& name) {
    for (const auto& s : all())
        if (s.name == name) return &s;
    return nullptr;
}

// The Iscript IDs of the game's iscript.bin: 0 to kLastIscript without these.
static constexpr uint32_t kLastIscript = 411;
static constexpr uint32_t kNoIscript[] = {1, 35, 85, 110, 132, 150, 194, 195, 196, 197, 263, 355, 363, 364};

uint32_t DatTable::read(const Bytes& b, const DatField& f, int entry) {
    if (!f.covers(entry)) return 0;
    const size_t o = f.fileOffset + size_t(entry - f.first) * f.stride();
    uint32_t v = 0;
    for (int k = 0; k < f.size && o + size_t(k) < b.size(); ++k) v |= uint32_t(b[o + size_t(k)]) << (8 * k);
    return v;
}

bool DatTable::load(const GameData& data, const DatSchema& schema, std::string& error) {
    schema_ = &schema;
    own_.reset(), classic_ = nullptr, classicStock_.clear(), opened_.clear();
    if (!data.readFile("arr\\" + schema.name + ".dat", stock_, error)) return false;
    if (stock_.size() != schema.fileSize) {
        error = "arr\\" + schema.name + ".dat is " + std::to_string(stock_.size()) + " bytes; expected " + std::to_string(schema.fileSize);
        return false;
    }
    data_ = stock_;
    return true;
}

const DatField* DatTable::field(const std::string& name) const {
    for (const auto& f : schema_->fields)
        if (f.name == name) return &f;
    return nullptr;
}

void DatTable::set(const DatField& f, int entry, uint32_t v) {
    if (!f.covers(entry)) return;
    const size_t o = f.fileOffset + size_t(entry - f.first) * f.stride();
    for (int k = 0; k < f.size && o + size_t(k) < data_.size(); ++k) data_[o + size_t(k)] = uint8_t(v >> (8 * k));
}

bool DatTable::entryChanged(int entry) const {
    for (const auto& f : schema_->fields)
        if (f.covers(entry) && changed(f, entry)) return true;
    return false;
}

int DatTable::changedCount() const {
    int n = 0;
    for (const auto& f : schema_->fields)
        for (int e = f.first; e <= f.last; ++e) n += changed(f, e);
    return n;
}

bool DatTable::loadEdits(const std::filesystem::path& file, std::string& error) {
    std::error_code ec;
    editsFailed_ = false;
    if (!std::filesystem::exists(file, ec)) {
        data_ = stock_;
        return true;
    }
    std::ifstream in(file, std::ios::binary);
    Bytes b((std::istreambuf_iterator<char>(in)), {});
    if (b.size() != stock_.size()) {
        error = file.string() + " is " + std::to_string(b.size()) + " bytes; a " + schema_->name + ".dat is " + std::to_string(stock_.size());
        editsFailed_ = true;
        return false;
    }
    data_ = std::move(b);
    return true;
}

bool DatTable::saveEdits(const std::filesystem::path& file, std::string& error) const {
    if (editsFailed_) return error = file.string() + " did not load: not saved, so nothing in it is lost", false;
    std::error_code ec;
    if (data_ == stock_) {
        std::filesystem::remove(file, ec);  // no edits: no file
        return true;
    }
    std::filesystem::create_directories(file.parent_path(), ec);
    return writeFile(file, std::string_view(reinterpret_cast<const char*>(data_.data()), data_.size()), error);
}

std::vector<std::pair<uint32_t, uint32_t>> DatField::memoryRanges() const {
    std::vector<std::pair<uint32_t, uint32_t>> r;
    if (!memory) return r;
    int from = first;
    uint32_t at = memory;
    for (const MemoryRun& run : moreMemory) {
        r.push_back({at, at + uint32_t(run.first - from) * stride()});
        from = run.first, at = run.address;
    }
    r.push_back({at, at + uint32_t(last - from + 1) * stride()});
    return r;
}

int DatTable::writtenCount() const {
    int n = 0;
    for (const auto& f : schema_->fields)
        if (f.memory && !stopsMap(f))
            for (int e = f.first; e <= f.last; ++e) n += changed(f, e);
    return n;
}

std::string DatTable::editsScript() const {
    // Changed bytes by memory address, then one write per dword: SetMemoryX with a mask touches only
    // the changed bytes, so neighboring values (other entries, other fields) are left alone.
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> dwords;  // address -> (value, mask)
    for (const auto& f : schema_->fields) {
        if (!f.memory || stopsMap(f)) continue;
        for (int e = f.first; e <= f.last; ++e) {
            if (!changed(f, e)) continue;
            const uint32_t addr = f.address(e), v = value(f, e);
            for (int k = 0; k < f.size; ++k) {
                const uint32_t a = addr + uint32_t(k), shift = 8 * (a & 3);
                auto& [val, mask] = dwords[a & ~3u];
                val |= ((v >> (8 * k)) & 0xFF) << shift;
                mask |= 0xFFu << shift;
            }
        }
    }
    std::ostringstream o;
    o << "// Generated by StarDraft from the project's " << schema_->name << ".dat edits. Do not edit: it is rewritten on\n"
         "// every compile.\n\n";
    char line[128];
    o << "function onPluginStart() {\n";
    for (const auto& [addr, vm] : dwords) {
        if (vm.second == 0xFFFFFFFFu) std::snprintf(line, sizeof line, "    SetMemory(0x%06X, SetTo, 0x%08X);\n", addr, vm.first);
        else std::snprintf(line, sizeof line, "    SetMemoryX(0x%06X, SetTo, 0x%08X, 0x%08X);\n", addr, vm.first, vm.second);
        o << line;
    }
    o << "}\n";
    return o.str();
}

bool DatSchema::badValue(const DatField& f, uint32_t v, const std::map<std::string, int>* counts) const {
    if (cosmonarchy) {
        if (f.flags.empty() && v > 0x7FFFFFFFu) return true;
        if (name == "units" && f.name == "Sight Range") return v > 20;
        if (f.ref.empty() || !counts || (f.ref == "weapons" && v == 130)) return false;  // (weapon 130: none)
        if (f.ref == "portdata" && v == 0xFFFF) return false;  // (none)
        const auto it = counts->find(f.ref);
        return it != counts->end() && v >= uint32_t(it->second);
    }
    if (name == "weapons" && f.name == "Explosion Type") return v == 19 || v == 20 || v == 23 || v > 24;
    if (name == "units" && f.name == "Sight Range") return v > 11;
    if ((name == "units" && f.name == "Graphics") || (name == "flingy" && f.name == "Sprite") || (name == "sprites" && f.name == "Image File")) {
        if (counts)
            if (const auto it = counts->find(f.ref); it != counts->end()) return v >= uint32_t(it->second);
        const DatSchema* target = find(f.ref);
        return target && v >= uint32_t(target->entries);
    }
    if (name == "images" && f.name == "Iscript ID") return !(counts && counts->count("iscript")) &&
                                                               (v > kLastIscript || std::binary_search(std::begin(kNoIscript), std::end(kNoIscript), v));
    return false;
}

std::vector<std::string> DatTable::editNotes() const {
    std::vector<std::string> out;
    for (const auto& f : schema_->fields) {
        const bool stops = stopsMap(f);
        int n = 0;
        std::string entries;
        for (int e = f.first; e <= f.last; ++e) {
            if (!changed(f, e) || (!stops && !badValue(f, e, value(f, e)))) continue;
            if (++n <= 5) entries += (n > 1 ? ", " : "") + std::to_string(e);
        }
        if (!n) continue;
        if (n > 5) entries += " and " + std::to_string(n - 5) + " more";
        const std::string where = schema_->name + ".dat " + f.name;
        if (stops)
            out.push_back(where + ": the changes are not in the map (entry " + entries +
                          "). A change to this value stops the map in StarCraft: Remastered.");
        else
            out.push_back(where + ": the value can crash the game or break the unit (entry " + entries + "). Set another value.");
    }
    return out;
}

}  // namespace stardraft
