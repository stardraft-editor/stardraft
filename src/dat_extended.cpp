// Samase's extended .dat format ("Dat+") for DatTable. Little endian: u32 magic, u16 major version (1), u16 minor version,
// u32 entries, u32 fields, then for each field u16 id, u16 flags (the low 2 bits: 1, 2, 4 or 8 bytes a value), u32 offset
// and u32 length. The ids of the classic fields follow the order of their arrays in the classic file. Written from the
// description of the format (docs/dev/research-game-mods.md). The defaults of the other fields are Tatti 3's, by Neive.

#include <algorithm>
#include <array>

#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"

namespace stardraft {

namespace {

constexpr size_t kHeader = 16, kDirEntry = 12;
constexpr uint32_t kMostFields = 1024, kMostEntries = 65536;

uint32_t get(const Bytes& b, size_t at, int size) {
    uint32_t v = 0;
    for (int k = 0; k < size && at + size_t(k) < b.size(); ++k) v |= uint32_t(b[at + size_t(k)]) << (8 * k);
    return v;
}
void put(Bytes& b, size_t at, int size, uint32_t v) {
    for (int k = 0; k < size && at + size_t(k) < b.size(); ++k) b[at + size_t(k)] = uint8_t(v >> (8 * k));
}

struct FileField {
    int id = 0, flags = 0;
    uint32_t offset = 0, length = 0;
    int width() const { return 1 << (flags & 3); }
};
struct FileHead {
    uint32_t entries = 0;
    std::vector<FileField> fields;
    const FileField* find(int id) const {
        for (const FileField& f : fields)
            if (f.id == id) return &f;
        return nullptr;
    }
};

bool readHead(const Bytes& b, FileHead& h, std::string& error) {
    if (b.size() < kHeader) return error = "the file ends in its header", false;
    if (const uint32_t major = get(b, 4, 2); major != 1) return error = "its version is " + std::to_string(major) + ", not 1", false;
    h.entries = get(b, 8, 4);
    const uint32_t n = get(b, 12, 4);
    if (!h.entries || h.entries > kMostEntries) return error = "it has " + std::to_string(h.entries) + " entries", false;
    if (n > kMostFields || kHeader + n * kDirEntry > b.size()) return error = "its list of fields is damaged", false;
    for (uint32_t i = 0; i < n; ++i) {
        const size_t at = kHeader + i * kDirEntry;
        FileField f{int(get(b, at, 2)), int(get(b, at + 2, 2)), get(b, at + 4, 4), get(b, at + 8, 4)};
        if (uint64_t(f.offset) + f.length > b.size() || (f.length && f.offset < kHeader + n * kDirEntry))
            return error = "field " + std::to_string(f.id) + " is not in the file", false;
        if (h.find(f.id)) return error = "field " + std::to_string(f.id) + " is in the file twice", false;
        h.fields.push_back(f);
    }
    // Two fields on the same bytes: an edit of one would change the other.
    std::vector<FileField> sorted = h.fields;
    std::erase_if(sorted, [](const FileField& f) { return !f.length; });
    std::sort(sorted.begin(), sorted.end(), [](const FileField& a, const FileField& c) { return a.offset < c.offset; });
    for (size_t i = 1; i < sorted.size(); ++i)
        if (uint64_t(sorted[i - 1].offset) + sorted[i - 1].length > sorted[i].offset)
            return error = "fields " + std::to_string(sorted[i - 1].id) + " and " + std::to_string(sorted[i].id) + " overlap", false;
    return true;
}

// The classic file's arrays, in its order: the id of each is its place. A group (width and height side by side) is one.
struct ClassicArray {
    std::vector<const DatField*> members;
};
std::vector<ClassicArray> classicArrays(const DatSchema& s) {
    std::vector<ClassicArray> out;
    for (const DatField& f : s.fields) {
        if (f.groupIndex == 1) out.emplace_back();
        out.back().members.push_back(&f);
    }
    return out;
}

// The arrays that are not one value for each entry: the places of the requirement lists, whose lists are in another array.
bool isListPlace(const std::string& dat, int id) {
    return (dat == "units" && id == 0x2b) || (dat == "upgrades" && id == 6) || (dat == "techdata" && (id == 4 || id == 5)) || (dat == "orders" && id == 0x11);
}
// techdata.dat's field 4 is one 32-bit value in the schema and two 16-bit arrays in the format.
int classicId(const std::string& dat, int array) { return dat == "techdata" && array > 4 ? array + 1 : array; }

// The fields that only the extended format has, one value for each entry.
struct ExtField {
    const char* dat;
    int id;
    const char* name;
    const char* ref;
    const char* flags;   // '|'-separated
    const char* values;  // '|'-separated
    int section;         // 0 Extended, 1 AI
    bool isSigned;
};
const ExtField kExtFields[] = {
    {"units", 0x41, "Wireframe Mode", "", "", "Segmented|Gradual", 0, false},
    {"units", 0x42, "Wireframe", "", "", "", 0, false},
    {"units", 0x43, "Command Icon", "", "", "", 0, false},
    {"units", 0x44, "Button Set", "buttons", "", "", 0, false},
    {"units", 0x45, "Linked Button Unit", "units", "", "", 0, false},
    {"units", 0x46, "Speed Multiplier", "", "", "", 0, false},
    {"units", 0x47, "Extended Flags", "",
     "Attack speed upgrade|No attack on cloaked units|Other training text|Other rank text 1|Other rank text 2|Hide kills|Can rally|"
     "No AI town|AI town unit|No campaign AI region|Join AI region",
     "", 0, false},
    {"units", 0x48, "Turret Max Angle", "", "", "", 0, false},
    {"units", 0x49, "Bunker Range Bonus", "", "", "", 0, true},
    {"units", 0x4a, "Death Timer", "", "", "", 0, false},
    {"units", 0x4b, "Other Rank Text", "", "", "", 0, false},
    {"units", 0x4c, "Max Energy", "", "", "", 0, false},
    {"units", 0x4d, "Infestation Hit Points %", "", "", "", 0, false},
    {"units", 0x53, "Cloak Technology", "techdata", "", "", 0, false},
    {"units", 0x54, "Cloak Energy Change", "", "", "", 0, true},
    {"units", 0x55, "AI Flags", "",
     "Burrow when idle|Siege mode when idle|Defend nearby units|Build in any town|Bunker placement|Turret placement|Extra town hall placement|"
     "New town region|Small placement area|Choke defense|1 tile spacing|2 tile spacing|Same type spread|All types spread|"
     "No town center mask|Near unpowered buildings|Bunker chokes|Creep Colony chokes|Unsafe areas|No extra space|Near resource buildings|"
     "Near resources|Spread check|Prefer unpowered areas",
     "", 1, false},
};

std::vector<std::string> split(const char* s) {
    std::vector<std::string> out;
    std::string cur;
    for (; *s; ++s) {
        if (*s == '|') out.push_back(cur), cur.clear();
        else cur += *s;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Arrays that hold lists (their length is not the number of entries), and the places and lengths of the lists. Known
// ones only: a field that StarDraft does not know stays in the file and is not shown.
struct ListIds {
    const char* dat;
    std::vector<int> perEntry, data;
};
const std::vector<ListIds>& listIds() {
    static const std::vector<ListIds> ids = {{"units", {0x2b, 0x4e, 0x4f}, {0x40, 0x50, 0x51, 0x52}},
                                             {"upgrades", {6, 0x11, 0x12, 0x14, 0x15}, {0x10, 0x13, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b}},
                                             {"techdata", {4, 5, 0x12, 0x13}, {0x10, 0x11, 0x14}},
                                             {"orders", {0x11}, {0x20}}};
    return ids;
}

// The bytes for each entry of a field that has a value for each entry; 0: a list's data, -1: not known.
int entryBytes(const DatSchema& classic, const FileField& f) {
    for (const ListIds& l : listIds()) {
        if (classic.name != l.dat) continue;
        if (std::count(l.data.begin(), l.data.end(), f.id)) return 0;
        if (std::count(l.perEntry.begin(), l.perEntry.end(), f.id)) return f.width();
    }
    const std::vector<ClassicArray> arrays = classicArrays(classic);
    for (size_t i = 0; i < arrays.size(); ++i)
        if (classicId(classic.name, int(i)) == f.id) return f.width() * int(arrays[i].members.size());
    if (classic.name == "portdata" && f.id < 6) return f.width();
    for (const ExtField& x : kExtFields)
        if (classic.name == x.dat && x.id == f.id) return f.width();
    return -1;
}

// The entries that the game's own tables do not have and that stand for "none".
std::pair<int, int> reservedOf(const std::string& dat) {
    if (dat == "units") return {228, 33};
    if (dat == "weapons") return {130, 1};
    if (dat == "upgrades") return {61, 1};
    if (dat == "techdata") return {44, 1};
    return {0, 0};
}

struct SamaseDefault {
    const char* dat;
    int entries, id, width, offset, length;
};
#include "data/samase_defaults.inc"

// Tatti 3's version of the default values (its later ones only add to the values of files with an earlier one).
constexpr uint32_t kDefaultsMinor = 10;

int flagsOf(int width) { return width == 4 ? 2 : width - 1; }

Bytes writeFile(uint32_t minor, uint32_t entries, std::vector<std::pair<FileField, Bytes>> fields) {
    Bytes b(kHeader + fields.size() * kDirEntry, 0);
    b[0] = 'D', b[1] = 'a', b[2] = 't', b[3] = '+';
    put(b, 4, 2, 1), put(b, 6, 2, minor), put(b, 8, 4, entries), put(b, 12, 4, uint32_t(fields.size()));
    for (size_t i = 0; i < fields.size(); ++i) {
        const size_t at = kHeader + i * kDirEntry;
        put(b, at, 2, uint32_t(fields[i].first.id)), put(b, at + 2, 2, uint32_t(fields[i].first.flags));
        put(b, at + 4, 4, uint32_t(b.size())), put(b, at + 8, 4, uint32_t(fields[i].second.size()));
        b.insert(b.end(), fields[i].second.begin(), fields[i].second.end());
    }
    return b;
}

// portdata.dat's classic arrays are the idle portraits, then the talking ones; the format has each half as a field (the
// ids 2k and 2k + 1). One array of the schema when the halves follow each other in the file.
constexpr int kIdle = 110;

}  // namespace

bool DatTable::isExtended(const Bytes& f) { return f.size() >= 4 && f[0] == 'D' && f[1] == 'a' && f[2] == 't' && f[3] == '+'; }

std::pair<int, int> DatTable::reserved() const { return own_ ? reservedOf(own_->name) : std::pair<int, int>{0, 0}; }

bool DatTable::setExtended(const Bytes& file, std::string& error) {
    if (schema_->name == "sfxdata") return error = "sfxdata.dat does not open: this file has no extended format", false;
    return setFormat(file, error);
}

bool DatTable::setRows(const std::vector<std::vector<uint32_t>>& rows, const std::vector<std::string>& names, std::string& error) {
    const DatSchema& classic = classic_ ? *classic_ : *schema_;
    if (classic.name != "sfxdata") return error = classic.name + ".dat is not a list of sounds", false;
    if (rows.size() < size_t(classic.entries) || rows.size() > kMostEntries) return error = "the list has " + std::to_string(rows.size()) + " sounds", false;
    std::vector<std::pair<FileField, Bytes>> fields;
    for (size_t k = 0; k < classic.fields.size(); ++k) {
        const int size = classic.fields[k].size;
        Bytes b(rows.size() * size_t(size), 0);
        for (size_t e = 0; e < rows.size(); ++e) put(b, e * size_t(size), size, k < rows[e].size() ? rows[e][k] : 0);
        fields.push_back({FileField{int(k), flagsOf(size), 0, 0}, std::move(b)});
    }
    if (!setFormat(writeFile(kDefaultsMinor, uint32_t(rows.size()), std::move(fields)), error)) return false;
    auto s = std::make_shared<DatSchema>(*own_);
    s->fields[0].valueNames = names;
    own_ = std::move(s), schema_ = own_.get();
    return true;
}

bool DatTable::setFormat(const Bytes& file, std::string& error) {
    const DatSchema& classic = classic_ ? *classic_ : *schema_;
    const std::string what = classic.name + ".dat does not open: ";
    FileHead h;
    std::string why;
    if (!isExtended(file) || !readHead(file, h, why)) return error = what + why, false;
    const bool ports = classic.name == "portdata";
    const int entries = int(h.entries) * (ports ? 2 : 1);

    auto s = std::make_shared<DatSchema>();
    s->name = classic.name, s->entries = entries, s->fileSize = uint32_t(file.size()), s->sections = classic.sections;
    struct Source {  // where a field's game value is
        const DatField* classic = nullptr;
    };
    std::vector<Source> sources;
    auto place = [&](DatField x, const FileField& f, int members, const DatField* from) {
        if (f.width() > 4) return;  // (64 bits: it stays in the file and is not shown)
        x.size = f.width(), x.group = members, x.memory = 0, x.moreMemory.clear();
        const uint32_t have = f.length / uint32_t(x.size * members);
        if (!have) return;
        x.first = 0, x.last = int(std::min<uint32_t>(have, uint32_t(entries))) - 1;
        x.fileOffset = f.offset + uint32_t(x.size * (x.groupIndex - 1));
        s->fields.push_back(std::move(x));
        sources.push_back({from});
    };
    const std::vector<ClassicArray> arrays = classicArrays(classic);
    for (size_t i = 0; i < arrays.size(); ++i) {
        const int id = ports ? int(i) * 2 : classicId(classic.name, int(i));
        if (isListPlace(classic.name, id)) continue;
        const FileField* f = h.find(id);
        if (!f) return error = what + "it does not have the field " + arrays[i].members[0]->name, false;
        FileField both = *f;
        if (ports) {
            const FileField* talk = h.find(id + 1);
            if (!talk || talk->width() != f->width() || f->length != h.entries * uint32_t(f->width()) || talk->offset != f->offset + f->length ||
                talk->length != f->length)
                return error = what + "its idle and talking portraits are not side by side", false;
            both.length += talk->length;
        }
        for (const DatField* m : arrays[i].members) place(*m, both, int(arrays[i].members.size()), m);
    }
    const int sections = int(classic.sections.size());
    bool ai = false, any = false;
    for (const ExtField& x : kExtFields) {
        const FileField* f = classic.name == x.dat ? h.find(x.id) : nullptr;
        if (!f) continue;
        DatField d;
        d.index = 1000 + x.id, d.name = x.name, d.ref = x.ref, d.flags = split(x.flags), d.valueNames = split(x.values);
        d.section = sections + x.section, d.order = x.id, d.isSigned = x.isSigned;
        if (!d.flags.empty()) d.flags.resize(std::min(d.flags.size(), size_t(8 * f->width())));
        any = true, ai |= x.section == 1;
        place(std::move(d), *f, 1, nullptr);
    }
    if (own_ && classic.name == "sfxdata") s->fields[0].valueNames = own_->fields[0].valueNames;  // (setRows)
    if (any) s->sections.push_back("Extended");
    if (ai) s->sections.push_back("AI");

    // The game's values: its file's, and what the file had when it opened for the rest.
    const Bytes& game = classic_ ? classicStock_ : stock_;
    Bytes stock = file;
    std::map<int, std::vector<uint32_t>> opened = own_ ? opened_ : std::map<int, std::vector<uint32_t>>{};
    for (size_t i = 0; i < s->fields.size(); ++i) {
        const DatField& f = s->fields[i];
        const DatField* c = sources[i].classic;
        std::vector<uint32_t>& was = opened[f.index];
        for (int e = f.first; e <= f.last; ++e) {
            const uint32_t now = read(file, f, e);
            if (e == f.first && int(was.size()) > f.last + 1) was.resize(size_t(f.last + 1));  // (Undo of an added entry)
            if (int(was.size()) <= e) was.push_back(now);
            uint32_t v = was[size_t(e)];
            int ce = e;
            if (ports) ce = e < int(h.entries) ? (e < kIdle ? e : -1) : e - int(h.entries) < kIdle ? e - int(h.entries) + kIdle : -1;
            if (c && ce >= 0 && c->covers(ce)) v = read(game, *c, ce);
            if (size_t(e) < rowStock_.size() && i < rowStock_[size_t(e)].size()) v = rowStock_[size_t(e)][i];
            put(stock, f.fileOffset + size_t(e) * f.stride(), f.size, std::min(v, f.maxValue()));
        }
    }
    if (!classic_) classic_ = schema_, classicStock_ = stock_;
    opened_ = std::move(opened);
    own_ = std::move(s), schema_ = own_.get();
    stock_ = std::move(stock), data_ = file;
    return true;
}

void DatTable::setBytes(const Bytes& b) {
    // The same places: only the values are new, and the schema stays where it is.
    auto head = [](const Bytes& x) { return std::min(x.size(), kHeader + size_t(get(x, 12, 4)) * kDirEntry); };
    if (b.size() == data_.size() && (!own_ || (isExtended(b) && std::equal(b.begin(), b.begin() + std::ptrdiff_t(head(b)), data_.begin())))) {
        data_ = b;
        return;
    }
    if (classic_ && b.size() == classicStock_.size() && !isExtended(b)) {  // (Undo of the first added entry)
        schema_ = classic_, stock_ = classicStock_, data_ = b;
        own_.reset(), classic_ = nullptr, classicStock_.clear(), opened_.clear();
        return;
    }
    std::string error;
    if (isExtended(b)) setFormat(b, error);
}

// A file's default fields, in the order of the data.
static std::vector<std::pair<FileField, Bytes>> defaultFields(const std::string& dat, uint32_t* entries = nullptr) {
    std::vector<std::pair<FileField, Bytes>> out;
    for (const SamaseDefault& d : kSamaseDefaults) {
        if (dat != d.dat) continue;
        out.push_back({FileField{d.id, flagsOf(d.width), 0, 0}, Bytes(kSamaseData + d.offset, kSamaseData + d.offset + d.length)});
        if (entries) *entries = uint32_t(d.entries);
    }
    return out;
}

Bytes DatTable::extendedFile(const std::string& dat, const Bytes& classicMaps) {
    uint32_t entries = 0;
    auto fields = defaultFields(dat, &entries);
    // (a classic file with more missions than the game's keeps them)
    if (dat == "mapdata" && classicMaps.size() >= fields[0].second.size() && classicMaps.size() % 4 == 0) fields[0].second = classicMaps, entries = uint32_t(classicMaps.size() / 4);
    return writeFile(kDefaultsMinor, entries, std::move(fields));
}

bool DatTable::makeExtended(const DatTable& units, std::string& error) {
    if (own_) return true;
    const std::string dat = schema_->name;
    if (dat == "sfxdata") return error = "sfxdata.dat has no extended format", false;
    const bool ports = dat == "portdata";
    const int entries = schema_->entries + reservedOf(dat).second;
    // A value for an entry that the classic file has none for: the entry that stands for "none".
    auto none = [&](int id) -> uint32_t {
        if (dat == "weapons") return id == 6 ? 60 : 0;
        if (dat != "units") return 0;
        return id >= 1 && id <= 3 ? 228 : id >= 0x0c && id <= 0x10 ? 23 : id == 0x11 || id == 0x13 ? 130 : id == 0x18 ? 1 : id == 0x19 ? 60 : 0;
    };
    // The references that are one byte in the classic file: 4, for entries past 255.
    auto wide = [&](int id) {
        return dat == "units" ? id == 0 || id == 0x11 || id == 0x13 || id == 0x19 : dat == "weapons" ? id == 6 : dat == "orders" && (id == 0x0d || id == 0x0e);
    };
    std::vector<std::pair<FileField, Bytes>> fields;
    const std::vector<ClassicArray> arrays = classicArrays(*schema_);
    for (size_t i = 0; i < arrays.size(); ++i) {
        const int id = ports ? int(i) * 2 : classicId(dat, int(i));
        if (isListPlace(dat, id)) continue;  // (the defaults have it)
        const int members = int(arrays[i].members.size()), size = wide(id) ? 4 : arrays[i].members[0]->size, n = size * members;
        Bytes b(size_t(n) * size_t(entries), 0);
        for (int m = 0; m < members; ++m) {
            const DatField& f = *arrays[i].members[size_t(m)];
            for (int e = 0; e < entries; ++e) put(b, size_t(e * n + m * size), size, f.covers(e) ? value(f, e) : none(id));
        }
        const FileField head{id, flagsOf(size), 0, 0};
        if (ports) {
            const auto half = b.begin() + std::ptrdiff_t(b.size() / 2);
            fields.push_back({head, Bytes(b.begin(), half)});
            fields.push_back({FileField{id + 1, head.flags, 0, 0}, Bytes(half, b.end())});
        } else {
            fields.push_back({head, std::move(b)});
        }
    }
    for (auto& f : defaultFields(dat)) fields.push_back(std::move(f));
    std::stable_sort(fields.begin(), fields.end(), [](const auto& a, const auto& b) { return a.first.id < b.first.id; });
    auto bytesOf = [&](int id) -> Bytes& { return std::find_if(fields.begin(), fields.end(), [&](const auto& f) { return f.first.id == id; })->second; };
    if (dat == "units") {  // a unit that can burrow: the AI burrows it when it is idle (not the Drone)
        const Bytes flags = bytesOf(0x16);
        Bytes& ai = bytesOf(0x55);
        for (int e = 0; e < schema_->entries; ++e)
            if (get(flags, size_t(e) * 4, 4) & 0x100000 && e != 0x29) ai[size_t(e) * 4] |= 1;
    } else if (dat == "upgrades") {  // a sight upgrade gives the unit a sight of 11 in the game, and adds a number here
        const DatField* sight = units.field("Sight Range");
        const Bytes &types = bytesOf(0x16), &who = bytesOf(0x19);
        Bytes& values = bytesOf(0x1a);
        for (size_t k = 0; sight && k < types.size(); ++k)
            if (types[k] == 3) put(values, k * 4, 4, 11 - units.value(*sight, int(get(who, k * 2, 2))));
    }
    return setExtended(writeFile(kDefaultsMinor, uint32_t(ports ? entries / 2 : entries), std::move(fields)), error);
}

bool DatTable::canAddEntry(std::string& why) const {
    const std::string& dat = schema_->name;
    if (!own_) {
        if (dat == "sfxdata" || dat == "portdata") return why = dat + ".dat takes no more entries", false;
        return why = dat + ".dat must be in the Samase extended format to take a new entry", false;
    }
    if (dat == "portdata") return why = "portdata.dat takes no more entries", false;
    FileHead h;
    if (!readHead(data_, h, why)) return false;
    if (h.entries >= kMostEntries) return why = "the file is full", false;
    // (the entries that stand for "none" must be there first: else the new one is one of them. addEntry makes the weapon's; the
    // others have places of lists)
    if (const auto [first, count] = reservedOf(dat); dat != "weapons" && h.entries < uint32_t(first + count))
        return why = dat + ".dat must have the reserved entries up to " + std::to_string(first + count - 1) + " to take a new entry", false;
    for (const FileField& f : h.fields) {
        const int n = entryBytes(*classic_, f);
        if (n < 0) return why = "the file has a field that StarDraft 2 does not know (" + std::to_string(f.id) + ")", false;
        if (n > 0 && f.length != uint32_t(n) * h.entries) return why = "field " + std::to_string(f.id) + " does not have a value for each entry", false;
    }
    return true;
}

bool DatTable::addEntry(int from, std::string& error) {
    if (!canAddEntry(error)) return false;
    if (from < 0 || from >= schema_->entries) return error = "no such entry", false;
    std::vector<std::pair<FileField, Bytes>> fields;
    uint32_t entries = uint32_t(schema_->entries);
    FileHead h;
    if (!readHead(data_, h, error)) return false;
    const uint32_t minor = get(data_, 6, 2);
    const auto [none, count] = reservedOf(schema_->name);
    const bool spare = count == 1 && h.entries <= uint32_t(none);  // (weapon 130 is not there yet)
    for (const FileField& f : h.fields) {
        Bytes b(data_.begin() + f.offset, data_.begin() + f.offset + f.length);
        if (const int n = entryBytes(*classic_, f); n > 0) {
            const Bytes copy(b.begin() + from * n, b.begin() + (from + 1) * n);
            if (spare) {
                const size_t at = b.size();
                b.resize(at + size_t(n), 0);
                const std::vector<ClassicArray> arrays = classicArrays(*classic_);
                if (size_t(f.id) < arrays.size() && arrays[size_t(f.id)].members[0]->name == "Damage Upgrade") put(b, at, f.width(), 60);  // (no upgrade)
            }
            b.insert(b.end(), copy.begin(), copy.end());
        }
        fields.push_back({f, std::move(b)});
    }
    entries += spare;
    const Bytes made = writeFile(minor, entries + 1, std::move(fields));
    return setFormat(made, error);
}

bool DatTable::canRemoveLast() const {
    std::string why;
    if (!own_ || !canAddEntry(why)) return false;  // (the same files: a value for each entry in each field)
    const int last = schema_->entries - 1;
    const auto [none, count] = reservedOf(schema_->name);
    return last >= classic_->entries && last >= none + count;
}

bool DatTable::removeLast(std::string& error) {
    if (!canRemoveLast()) return error = "the last entry of " + schema_->name + ".dat cannot be removed", false;
    FileHead h;
    if (!readHead(data_, h, error)) return false;
    std::vector<std::pair<FileField, Bytes>> fields;
    for (const FileField& f : h.fields) {
        Bytes b(data_.begin() + f.offset, data_.begin() + f.offset + f.length);
        if (const int n = entryBytes(*classic_, f); n > 0) b.resize(b.size() - size_t(n));
        fields.push_back({f, std::move(b)});
    }
    const Bytes made = writeFile(get(data_, 6, 2), h.entries - 1, std::move(fields));
    return setFormat(made, error);
}

Bytes DatTable::classicBytes() const {
    if (!own_) return data_;
    Bytes out = classicStock_;
    for (const DatField& c : classic_->fields)
        for (const DatField& f : schema_->fields) {
            if (f.index != c.index) continue;
            for (int e = c.first; e <= c.last; ++e) {
                const int at = classic_->name == "portdata" && e >= kIdle ? schema_->entries / 2 + e - kIdle : e;
                if (f.covers(at) && (classic_->name != "portdata" || e >= kIdle || e < schema_->entries / 2))
                    put(out, c.fileOffset + size_t(e - c.first) * c.stride(), c.size, value(f, at));
            }
        }
    return out;
}

// --- Requirements ------------------------------------------------------------------------------------------------------
// Two fields for a kind: a place for each entry (in 16-bit words; 0: no list) and the words. A list ends with 0xFFFF, as do
// the lists of level 1 and level 2 in it.

namespace {
struct ListFields {
    int place, words;
};
constexpr ListFields kRequirementFields[Requirements::kKinds] = {{0x2b, 0x40}, {6, 0x10}, {4, 0x10}, {5, 0x11}, {0x11, 0x20}};
int argsOf(uint16_t op) { return op == 0xFF40 ? 2 : op == 0xFF02 || op == 0xFF03 || op == 0xFF04 || op == 0xFF25 || op == 0xFF41 ? 1 : 0; }

bool readLists(const Bytes& places, const Bytes& words, std::vector<RequirementList>& out) {
    out.clear();
    const size_t n = words.size() / 2;
    auto word = [&](size_t i) { return uint16_t(get(words, i * 2, 2)); };
    for (size_t e = 0; e * 2 + 1 < places.size(); ++e) {
        RequirementList l;
        size_t at = get(places, e * 2, 2);
        l.used = at != 0;
        for (bool levels = false; l.used;) {
            if (at >= n) return false;
            RequirementOp r{word(at++)};
            if (r.op == 0xFFFF && !(levels && at < n && (word(at) == 0xFF20 || word(at) == 0xFF21))) break;
            if (r.op == 0xFF1F || r.op == 0xFF20) levels = true;
            if (r.op == 0xFF21) levels = false;
            const int args = argsOf(r.op);
            if (at + size_t(args) > n) return false;
            if (args > 0) r.arg = word(at++);
            if (args > 1) r.arg2 = word(at++);
            l.ops.push_back(r);
        }
        out.push_back(std::move(l));
    }
    return true;
}
}  // namespace

std::vector<uint32_t> DatTable::extendedDefault(const std::string& dat, int id) {
    std::vector<uint32_t> out;
    for (const auto& [f, b] : defaultFields(dat))
        if (f.id == id)
            for (size_t i = 0; i + size_t(f.width()) <= b.size(); i += size_t(f.width())) out.push_back(get(b, i, f.width()));
    return out;
}

bool DatTable::requirementLists(int k, std::vector<RequirementList>& lists, std::string& error) const {
    const ListFields want = kRequirementFields[k];
    Bytes places, words;
    if (!own_) {
        for (auto& [f, b] : defaultFields(schema_->name)) {
            if (f.id == want.place) places = std::move(b);
            else if (f.id == want.words) words = std::move(b);
        }
    } else {
        FileHead h;
        if (!readHead(data_, h, error)) return false;
        const FileField *p = h.find(want.place), *w = h.find(want.words);
        if (!p || !w || p->width() != 2 || p->length != h.entries * 2) return error = schema_->name + ".dat has no requirements that StarDraft 2 can read", false;
        places.assign(data_.begin() + p->offset, data_.begin() + p->offset + p->length);
        words.assign(data_.begin() + w->offset, data_.begin() + w->offset + w->length);
    }
    std::vector<RequirementList> out;
    if (!readLists(places, words, out)) return error = "The requirements in " + schema_->name + ".dat are damaged", false;
    lists = std::move(out);
    return true;
}

bool DatTable::setRequirementLists(int k, const std::vector<RequirementList>& lists, std::string& error) {
    if (!own_) return error = schema_->name + ".dat must be in the Samase extended format", false;
    if (int(lists.size()) != schema_->entries) return error = schema_->name + ".dat has another number of entries", false;
    FileHead h;
    if (!readHead(data_, h, error)) return false;
    // A zero word, then each list after its entry's number, then 0xFFFF: as the game has them, and Tatti 3 writes them.
    std::vector<uint16_t> words{0};
    Bytes places;
    for (size_t e = 0; e < lists.size(); ++e) {
        size_t at = 0;
        if (lists[e].used) {
            words.push_back(uint16_t(e));
            at = words.size();
            for (const RequirementOp& r : lists[e].ops) {
                words.push_back(r.op);
                if (argsOf(r.op) > 0) words.push_back(r.arg);
                if (argsOf(r.op) > 1) words.push_back(r.arg2);
            }
            words.push_back(0xFFFF);
        }
        if (at > 0xFFFF) return error = "The requirements of all entries together are too long", false;
        places.push_back(uint8_t(at)), places.push_back(uint8_t(at >> 8));
    }
    words.push_back(0xFFFF);
    // The lists as the game reads them: an End with no Level 1 or Level 2 step before it would end its list there.
    Bytes bytes;
    for (uint16_t w : words) bytes.push_back(uint8_t(w)), bytes.push_back(uint8_t(w >> 8));
    std::vector<RequirementList> back;
    if (!readLists(places, bytes, back)) return error = "The requirements of all entries together are too long", false;
    for (size_t e = 0; e < lists.size(); ++e) {
        size_t n = lists[e].used ? lists[e].ops.size() : 0;
        while (n > 0 && lists[e].ops[n - 1].op == 0xFFFF) --n;  // (an End that is the last step: the same with and without it)
        if (back[e].ops.size() < n) return error = "Each End step before other steps needs a level step before it. Remove the End step first.", false;
    }
    const ListFields want = kRequirementFields[k];
    std::vector<std::pair<FileField, Bytes>> fields;
    for (const FileField& f : h.fields) {
        Bytes b(data_.begin() + f.offset, data_.begin() + f.offset + f.length);
        if (f.id == want.place) b = places;
        if (f.id == want.words) {
            b = bytes;
        }
        fields.push_back({f, std::move(b)});
    }
    return setExtended(writeFile(get(data_, 6, 2), h.entries, std::move(fields)), error);
}

void Requirements::startMod() {
    mod_ = true;
    for (int k = 0; k < kKinds; ++k) {
        Bytes places, words;
        for (auto& [f, b] : defaultFields(kind(k).dat)) {
            if (f.id == kRequirementFields[k].place) places = std::move(b);
            else if (f.id == kRequirementFields[k].words) words = std::move(b);
        }
        readLists(places, words, stock_[size_t(k)]);
        defaults_[size_t(k)] = stock_[size_t(k)].size();
        lists_[size_t(k)].clear();
    }
}

// --- Button sets: buttons.dat -------------------------------------------------------------------------------------------
// Fields 0 and 1: each set's first button and how many it has. Fields 2 to 9: one value for each button.

namespace {
constexpr int kButtonFields = 10;
constexpr int kButtonWidths[kButtonFields] = {4, 1, 1, 2, 2, 2, 2, 2, 2, 2};

uint32_t addressOf(uint32_t number, std::span<const ButtonFunctionDef> game) { return number < game.size() ? game[number].address : number; }
uint32_t numberOf(uint32_t address, std::span<const ButtonFunctionDef> game) {
    for (size_t i = 0; i < game.size(); ++i)
        if (game[i].address == address) return uint32_t(i);
    return address;
}
bool readSets(const Bytes& file, std::vector<std::vector<Button>>& out, std::string& why) {
    FileHead h;
    if (!DatTable::isExtended(file)) return why = "it is not in the Samase extended format", false;
    if (!readHead(file, h, why)) return false;
    const FileField* f[kButtonFields];
    for (int i = 0; i < kButtonFields; ++i) {
        f[i] = h.find(i);
        if (!f[i] || f[i]->width() > 4) return why = "it does not have the field " + std::to_string(i), false;
        if (i < 2 && f[i]->length != h.entries * uint32_t(f[i]->width())) return why = "field " + std::to_string(i) + " does not have a value for each set", false;
    }
    if (int(h.fields.size()) != kButtonFields) return why = "it has a field that StarDraft 2 does not know", false;
    auto value = [&](int i, size_t at, uint32_t& v) {
        const size_t w = size_t(f[i]->width());
        if ((at + 1) * w > f[i]->length) return false;
        v = get(file, f[i]->offset + at * w, int(w));
        return true;
    };
    out.clear();
    for (uint32_t s = 0; s < h.entries; ++s) {
        uint32_t first = 0, count = 0;
        value(0, s, first), value(1, s, count);
        if (count > uint32_t(ButtonSets::kMostButtons)) return why = "set " + std::to_string(s) + " has more than 255 buttons", false;
        std::vector<Button> bs;
        for (uint32_t b = 0; b < count; ++b) {
            uint32_t v[kButtonFields] = {};
            for (int i = 2; i < kButtonFields; ++i)
                if (!value(i, size_t(first) + b, v[i])) return why = "the buttons of set " + std::to_string(s) + " are not in the file", false;
                else if (v[i] > 0xFFFF) return why = "a value of set " + std::to_string(s) + " is too large", false;
            bs.push_back({uint16_t(v[2]), uint16_t(v[3]), addressOf(v[6], ButtonSets::conditions()), addressOf(v[8], ButtonSets::actions()),
                          uint16_t(v[7]), uint16_t(v[9]), uint16_t(v[5]), uint16_t(v[4])});
        }
        out.push_back(std::move(bs));
    }
    return true;
}
}  // namespace

bool ButtonSets::setModFile(const Bytes& file, std::string& error) {
    std::vector<std::vector<Button>> sets, stock;
    std::string why;
    if (!readSets(file, sets, why)) return error = "buttons.dat does not open: " + why, false;
    if (mod_) stock = stock_;
    else readSets(DatTable::extendedFile("buttons"), stock, why);
    for (size_t s = stock.size(); s < sets.size(); ++s) stock.push_back(sets[s]);
    sets_ = std::move(sets), stock_ = std::move(stock), mod_ = true;
    return true;
}

Bytes ButtonSets::modFile() const {
    std::vector<std::pair<FileField, Bytes>> fields;
    for (int i = 0; i < kButtonFields; ++i) fields.push_back({FileField{i, flagsOf(kButtonWidths[i]), 0, 0}, {}});
    uint32_t at = 0;
    for (const std::vector<Button>& set : sets_) {
        const size_t n = std::min(set.size(), size_t(kMostButtons));
        auto add = [&](int i, uint32_t v) {
            Bytes& b = fields[size_t(i)].second;
            b.resize(b.size() + size_t(kButtonWidths[i]));
            put(b, b.size() - size_t(kButtonWidths[i]), kButtonWidths[i], v);
        };
        add(0, at), add(1, uint32_t(n));
        for (size_t i = 0; i < n; ++i) {
            const Button& b = set[i];
            const uint32_t v[] = {b.pos, b.icon, b.disabledString, b.enabledString, numberOf(b.condition, conditions()), b.conditionArg, numberOf(b.action, actions()), b.actionArg};
            for (int k = 0; k < 8; ++k) add(k + 2, v[k]);
        }
        at += uint32_t(n);
    }
    return writeFile(kDefaultsMinor, uint32_t(sets_.size()), std::move(fields));
}

}  // namespace stardraft
