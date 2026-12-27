#include "stardraft/firegraft.h"

#include <algorithm>
#include <set>
#include <span>
#include <string_view>

namespace stardraft {

namespace {

// The file is a row of parts, each a name of four characters, a 32-bit length and that many bytes. All numbers are little endian.
//   FgPa  the game's version, ended by a zero byte (the first part)
//   Unit  u16 count, then for each: u8 unit, u8 how many buttons its set has, u8 set, u16 linked unit, u8 has a panel; with a
//         panel also: u8 the unit whose data the panel shows, u8 status function, u8 display function
//   Buts  u16 count, then for each: u8 set, one less than the number that Unit has for it, u8 count, and 20 bytes a button
//   UntR UpgR TecR TecU OrdR  u16 count, then for each: u8 entry, u8 count of words, the words, u8 on (any value but 0)
//   ExEd  u16 count, and 8 bytes a change of the program
//   SUni SBut SUnD SUpg SRes SUse SOrd SExe  the trees of Firegraft's own windows: not needed
constexpr const char* kRequirementParts[Requirements::kKinds] = {"UntR", "UpgR", "TecR", "TecU", "OrdR"};

// Firegraft's number of each set of Samase's default buttons.dat (Tatti 3, with permission).
constexpr uint8_t kDefaultSetNumbers[] = {
    0,  69, 74, 76, 13, 77, 71, 78, 79, 15, 80, 75, 81, 70, 17, 18, 22, 23, 19, 24, 26, 27, 28, 29, 54, 49, 55, 45, 48, 52, 50, 53, 51,
    25, 30, 82, 83, 84, 86, 95, 87, 89, 90, 88, 92, 93, 96, 91, 94, 16, 85, 97, 31, 32, 33, 34, 39, 41, 36, 40, 42, 43, 35, 37, 38, 44,
    56, 67, 57, 59, 60, 61, 62, 58, 63, 64, 65, 66, 98, 3,  4,  5,  6,  7,  8,  9,  10, 11, 20, 72, 46, 21, 73, 47, 12, 14, 68, 1,  2};

// Firegraft's status and display functions by number: a unit that has each in the game.
constexpr int kStatusUnits[] = {4, 0, 106, 11, 72, 63, 36, 42, 13};
constexpr int kDisplayUnits[] = {0, 106, 11, 72, 63, 36, 42, 13, 4};

// Reads one part; past its end each number is 0 and ok is false.
struct Reader {
    std::span<const uint8_t> b;
    size_t at = 0;
    bool ok = true;
    uint32_t num(size_t n) {
        if (n > b.size() - at) return ok = false, at = b.size(), 0;
        uint32_t v = 0;
        for (size_t i = 0; i < n; ++i) v |= uint32_t(b[at + i]) << (8 * i);
        at += n;
        return v;
    }
    bool done() const { return ok && at == b.size(); }
};

int argsOf(uint16_t op) { return op == 0xFF40 ? 2 : op == 0xFF02 || op == 0xFF03 || op == 0xFF04 || op == 0xFF25 || op == 0xFF41 ? 1 : 0; }

// The steps of a list up to its end, as DatTable::requirementLists reads them. False: a step's value is missing.
bool readSteps(const std::vector<uint16_t>& words, std::vector<RequirementOp>& out) {
    bool levels = false;
    for (size_t i = 0; i < words.size();) {
        RequirementOp r{words[i++]};
        if (r.op == 0xFFFF && !(levels && i < words.size() && (words[i] == 0xFF20 || words[i] == 0xFF21))) return true;
        if (r.op == 0xFF1F || r.op == 0xFF20) levels = true;
        if (r.op == 0xFF21) levels = false;
        const int args = argsOf(r.op);
        if (size_t(args) > words.size() - i) return false;
        if (args > 0) r.arg = words[i++];
        if (args > 1) r.arg2 = words[i++];
        out.push_back(r);
    }
    return true;
}

}  // namespace

bool Firegraft::load(const Bytes& file, std::string& error) {
    std::map<std::string, std::span<const uint8_t>> parts;
    const std::span<const uint8_t> all(file);
    for (size_t at = 0; at < all.size();) {
        if (all.size() - at < 8) return error = "the file ends in the head of a part", false;
        const std::string name(reinterpret_cast<const char*>(all.data() + at), 4);
        Reader head{all.subspan(at + 4, 4)};
        const uint32_t size = head.num(4);
        at += 8;
        if (parts.empty() && name != "FgPa") break;
        if (size > all.size() - at) return error = "a part is longer than the file", false;
        if (!parts.emplace(name, all.subspan(at, size)).second) return error = "a part is in the file twice", false;
        at += size;
    }
    if (parts.empty()) return error = "it is not a Firegraft file", false;

    Firegraft f;
    for (uint8_t c : parts["FgPa"]) {
        if (!c) break;
        f.version_ += c >= ' ' && c < 127 ? char(c) : '?';
    }
    auto part = [&](const char* name, Reader& r) {
        const auto it = parts.find(name);
        if (it == parts.end()) return error = std::string("it has no part ") + name, false;
        r = Reader{it->second};
        return true;
    };
    auto damaged = [&](const char* name) { return error = std::string("its part ") + name + " is damaged", false; };

    const UnitLooks looks;
    std::set<int> seen;
    Reader r;
    if (!part("Unit", r)) return false;
    for (uint32_t i = 0, n = r.num(2); i < n && r.ok; ++i) {
        Unit u;
        u.unit = int(r.num(1));
        r.num(1);  // (the count of its buttons)
        u.buttonSet = int(r.num(1));
        u.linked = int(r.num(2));
        u.panel = r.num(1) != 0;
        if (u.panel) {
            r.num(1);
            const uint32_t status = r.num(1), display = r.num(1);
            if (status < std::size(kStatusUnits)) u.status = looks.stockStatus(kStatusUnits[status]);
            if (display < std::size(kDisplayUnits)) u.display = looks.stockDisplay(kDisplayUnits[display]);
        }
        if (!seen.insert(u.unit).second) return damaged("Unit");
        f.units_.push_back(u);
    }
    if (!r.done()) return damaged("Unit");

    if (!part("Buts", r)) return false;
    const auto conditions = ButtonSets::conditions(), actions = ButtonSets::actions();
    for (uint32_t i = 0, n = r.num(2); i < n && r.ok; ++i) {
        const int set = int(r.num(1)) + 1;
        const uint32_t count = r.num(1);
        std::vector<Button> buttons;
        for (uint32_t k = 0; k < count && r.ok; ++k) {
            Button b;
            b.pos = uint16_t(r.num(2) & 0xFF), b.icon = uint16_t(r.num(2));
            // (32 bits in the file, but the high 16 can be anything: the loader's own format has 16)
            const uint32_t condition = r.num(4) & 0xFFFF, action = r.num(4) & 0xFFFF;
            b.condition = condition < conditions.size() ? conditions[condition].address : condition;
            b.action = action < actions.size() ? actions[action].address : action;
            b.conditionArg = uint16_t(r.num(2)), b.actionArg = uint16_t(r.num(2));
            b.enabledString = uint16_t(r.num(2)), b.disabledString = uint16_t(r.num(2));
            buttons.push_back(b);
        }
        if (!f.sets_.emplace(set, std::move(buttons)).second) return damaged("Buts");
    }
    if (!r.done()) return damaged("Buts");

    for (int k = 0; k < Requirements::kKinds; ++k) {
        const char* name = kRequirementParts[k];
        if (!part(name, r)) return false;
        for (uint32_t i = 0, n = r.num(2); i < n && r.ok; ++i) {
            const int entry = int(r.num(1));
            std::vector<uint16_t> words(r.num(1));
            for (uint16_t& w : words) w = uint16_t(r.num(2));
            RequirementList l;
            l.used = r.num(1) != 0;
            if (r.ok && !readSteps(words, l.ops)) return damaged(name);
            if (!f.requirements_[size_t(k)].emplace(entry, std::move(l)).second) return damaged(name);
        }
        if (!r.done()) return damaged(name);
    }
    if (parts.count("ExEd")) {
        r = Reader{parts["ExEd"]};
        f.exeEdits_ = int(r.num(2));
    }
    *this = std::move(f);
    return true;
}

bool Firegraft::requirementLists(int k, int entries, std::vector<RequirementList>& lists, std::string& error) const {
    const std::map<int, RequirementList>& own = requirements_[size_t(k)];
    if (!own.empty() && own.rbegin()->first >= entries)
        return error = std::string("the Firegraft file has requirements for the entry ") + std::to_string(own.rbegin()->first) + " of " + Requirements::kind(k).dat + ".dat, which is not there", false;
    lists.assign(size_t(entries), {});
    for (const auto& [entry, l] : own)
        if (l.used) lists[size_t(entry)] = l;
    if (std::string_view(Requirements::kind(k).dat) == "orders")
        for (const auto& [entry, op] : {std::pair<int, uint16_t>{0x24, uint16_t(0xFF0C)}, {0x66, uint16_t(0xFF13)}})
            if (entry < entries) {
                RequirementList& l = lists[size_t(entry)];
                l.used = true;
                if (std::find(l.ops.begin(), l.ops.end(), RequirementOp{op}) == l.ops.end()) l.ops.push_back({op});
            }
    return true;
}

bool Firegraft::buttonSets(ButtonSets& sets, std::vector<int>& unitSets, std::vector<int>& linked, std::string& error) const {
    ButtonSets made;
    if (!made.setModFile(DatTable::extendedFile("buttons"), error)) return false;
    const std::vector<uint32_t> own = DatTable::extendedDefault("units", 0x44), links = DatTable::extendedDefault("units", 0x45);
    std::vector<int> now(own.begin(), own.end()), link(links.begin(), links.end());
    if (made.count() != int(std::size(kDefaultSetNumbers)) || link.size() != now.size()) return error = "the default button sets do not fit", false;
    std::map<int, int> place;  // Firegraft's number, and the set's place in buttons.dat
    for (int s = 0; s < made.count(); ++s)
        if (!sets_.count(kDefaultSetNumbers[s])) place[kDefaultSetNumbers[s]] = s;
    // A changed set takes the place of its first unit's set when nothing else has that one; else it is a new set.
    std::set<int> kept;
    for (size_t u = 0; u < now.size(); ++u)
        if (std::none_of(units_.begin(), units_.end(), [&](const Unit& x) { return size_t(x.unit) == u; })) kept.insert(now[u]);
    for (const Unit& u : units_)
        if (const auto it = place.find(u.buttonSet); it != place.end()) kept.insert(it->second);
    for (const auto& [number, buttons] : sets_) {
        const auto user = std::find_if(units_.begin(), units_.end(), [&, n = number](const Unit& u) { return u.buttonSet == n && size_t(u.unit) < now.size(); });
        int s = user == units_.end() ? 0 : now[size_t(user->unit)];
        if (user == units_.end() || !kept.insert(s).second) s = made.addSet(0);
        made.set(s, buttons), place[number] = s;
    }
    for (const Unit& u : units_) {
        const auto it = place.find(u.buttonSet);
        if (it == place.end() || size_t(u.unit) >= now.size())
            return error = "the Firegraft file gives unit " + std::to_string(u.unit) + " the button set " + std::to_string(u.buttonSet) + ", which is not there", false;
        now[size_t(u.unit)] = it->second, link[size_t(u.unit)] = u.linked;
    }
    sets = std::move(made), unitSets = std::move(now), linked = std::move(link);
    return true;
}

std::vector<int> Firegraft::panelUnits() const {
    const UnitLooks looks;
    std::vector<int> out;
    for (const Unit& u : units_)
        if (u.panel && u.unit < UnitLooks::kUnits && (u.status != looks.stockStatus(u.unit) || u.display != looks.stockDisplay(u.unit))) out.push_back(u.unit);
    return out;
}

bool Firegraft::into(DatTable& units, DatTable& upgrades, DatTable& techdata, DatTable& orders, ButtonSets& sets, std::string& error) const {
    // (another version of the game numbers the functions of the buttons in another way)
    if (version_ != "1.16.1") return error = "the Firegraft file is for version " + version_ + " of the game, not 1.16.1", false;
    DatTable made[] = {units, upgrades, techdata, orders};
    for (int k = 0; k < Requirements::kKinds; ++k) {
        const auto t = std::find_if(std::begin(made), std::end(made), [&](const DatTable& x) { return x.schema().name == Requirements::kind(k).dat; });
        std::vector<RequirementList> lists;
        if (t == std::end(made)) return error = std::string(Requirements::kind(k).dat) + ".dat did not open", false;
        if (!requirementLists(k, t->schema().entries, lists, error) || !t->setRequirementLists(k, lists, error)) return false;
    }
    ButtonSets own;
    std::vector<int> unitSets, linked;
    if (!buttonSets(own, unitSets, linked, error)) return false;
    const DatField *set = made[0].field("Button Set"), *link = made[0].field("Linked Button Unit");
    if (!set || !link) return error = "units.dat has no button sets", false;
    for (int u = 0; u < int(unitSets.size()) && u < made[0].schema().entries; ++u) made[0].set(*set, u, uint32_t(unitSets[size_t(u)])), made[0].set(*link, u, uint32_t(linked[size_t(u)]));
    units = std::move(made[0]), upgrades = std::move(made[1]), techdata = std::move(made[2]), orders = std::move(made[3]);
    sets = std::move(own);
    return true;
}

}  // namespace stardraft
