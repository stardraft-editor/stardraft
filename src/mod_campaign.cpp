#include "stardraft/mod_campaign.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string_view>

#include "byteio.h"
#include "stardraft/game_data.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/new_map.h"
#include "stardraft/strings.h"
#include "stardraft/terrain.h"
#include "tbl.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

constexpr const char* kScenario = "\\staredit\\scenario.chk";
constexpr const char* kEnglish = "locales\\enUS\\Assets\\";
constexpr const char* kGameFolders[] = {kEnglish, "SD\\", ""};  // (where the game has a file, the first one that is there)

std::string lowerName(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool anySound(const std::string& name) { return lowerName(name).ends_with(".wav") || lowerName(name).ends_with(".ogg"); }
bool isSound(const std::string& name) { return lowerName(name).rfind("staredit\\wav\\", 0) == 0; }
std::string hdName(const std::string& texts) {
    const size_t dot = texts.rfind('.');
    return texts.substr(0, dot) + "_hd" + texts.substr(dot);
}

// The missions of mapdata.dat, by its entries: 0 is none.
struct Slot {
    int campaign;
    const char* folder;  // the game's own
    const char* texts;   // rez\est<this>.txt
    const char* number;
};
constexpr Slot kSlots[] = {
    {0, "terran\\tutorial", "t0t", ""},     {0, "terran\\terran01", "t01", "1"},    {0, "terran\\terran02", "t02", "2"},   {0, "terran\\terran03", "t03", "3"},
    {0, "terran\\terran04", "t04", "4"},    {0, "terran\\terran05", "t05", "5"},    {0, "terran\\terran06", "t06", "6"},   {0, "terran\\terran08", "t08", "7"},
    {0, "terran\\terran09", "t09", "8"},    {0, "terran\\terran11", "t11", "9"},    {0, "terran\\terran12", "t12", "10"},  {1, "zerg\\zerg01", "z01", "1"},
    {1, "zerg\\zerg02", "z02", "2"},        {1, "zerg\\zerg03", "z03", "3"},        {1, "zerg\\zerg04", "z04", "4"},       {1, "zerg\\zerg05", "z05", "5"},
    {1, "zerg\\zerg06", "z06", "6"},        {1, "zerg\\zerg07", "z07", "7"},        {1, "zerg\\zerg08", "z08", "8"},       {1, "zerg\\zerg09", "z09", "9"},
    {1, "zerg\\zerg10", "z10", "10"},       {2, "protoss\\protoss01", "p01", "1"},  {2, "protoss\\protoss02", "p02", "2"}, {2, "protoss\\protoss03", "p03", "3"},
    {2, "protoss\\protoss04", "p04", "4"},  {2, "protoss\\protoss05", "p05", "5"},  {2, "protoss\\protoss06", "p06", "6"}, {2, "protoss\\protoss07", "p07", "7"},
    {2, "protoss\\protoss08", "p08", "8"},  {2, "protoss\\protoss09", "p09", "9"},  {2, "protoss\\protoss10", "p10", "10"},
    {3, "expprotoss\\protoss01", "p01x", "1"}, {3, "expprotoss\\protoss02", "p02x", "2"}, {3, "expprotoss\\protoss03", "p03x", "3"}, {3, "expprotoss\\protoss04", "p04x", "4"},
    {3, "expprotoss\\protoss05", "p05x", "5"}, {3, "expprotoss\\protoss06", "p06x", "6"}, {3, "expprotoss\\protoss07", "p07x", "7"}, {3, "expprotoss\\protoss08", "p08x", "8"},
    {4, "expterran\\terran01", "t01x", "1"},   {4, "expterran\\terran02", "t02x", "2"},   {4, "expterran\\terran03", "t03x", "3"},   {4, "expterran\\terran04", "t04x", "4"},
    {4, "expterran\\terran05a", "t05ax", "5a"}, {4, "expterran\\terran05b", "t05bx", "5b"}, {4, "expterran\\terran06", "t06x", "6"},  {4, "expterran\\terran07", "t07x", "7"},
    {4, "expterran\\terran08", "t08x", "8"},   {5, "expzerg\\zerg01", "z01x", "1"},       {5, "expzerg\\zerg02", "z02x", "2"},       {5, "expzerg\\zerg03", "z03x", "3"},
    {5, "expzerg\\zerg04a", "z04x", "4a"},     {5, "expzerg\\zerg04b", "z04x", "4b"},     {5, "expzerg\\zerg04c", "z04x", "4c"},     {5, "expzerg\\zerg04d", "z04x", "4d"},
    {5, "expzerg\\zerg04e", "z04x", "4e"},     {5, "expzerg\\zerg04f", "z04x", "4f"},     {5, "expzerg\\zerg05", "z05x", "5"},       {5, "expzerg\\zerg06", "z06x", "6"},
    {5, "expzerg\\zerg07", "z07x", "7"},       {5, "expzerg\\zerg08", "z08x", "8"},       {5, "expzerg\\zerg09", "z09x", "9"},       {5, "expzerg\\bonus", "z09bx", ""},
    {5, "expzerg\\zerg10", "z10x", "10"},
};
constexpr size_t kMapdataSize = (std::size(kSlots) + 1) * 4;
static_assert(kMapdataSize == 260);
// Where the values of a mapdata.dat are: the game's file has 65 of 4 bytes each, and the extended format (src/dat_extended.cpp: a head of 16
// bytes, then 12 for each field; field 0 has the folders) can have more. entries 0: another format.
struct MapdataPlace {
    size_t at = 0, entries = 0, width = 4;
};
MapdataPlace mapdataPlace(const Bytes& b) {
    constexpr uint8_t kHead[] = {'D', 'a', 't', '+'};
    if (b.size() < 16 || !std::equal(std::begin(kHead), std::end(kHead), b.begin()))
        return b.size() >= kMapdataSize && b.size() % 4 == 0 && b.size() <= 65536 * 4 ? MapdataPlace{0, b.size() / 4, 4} : MapdataPlace{};
    const size_t entries = readU32(b, 8), fields = readU32(b, 12);
    if (readU16(b, 4) != 1 || entries < kMapdataSize / 4 || entries > 65536 || fields > 1024 || 16 + fields * 12 > b.size()) return {};
    for (size_t f = 16; f < 16 + fields * 12; f += 12) {
        const size_t width = size_t(1) << (readU16(b, f + 2) & 3), at = readU32(b, f + 4), length = readU32(b, f + 8);
        if (readU16(b, f)) continue;
        if (width == 1 || width == 8 || length < entries * width || at > b.size() || length > b.size() - at) return {};
        return {at, entries, width};
    }
    return {};
}
size_t mapdataFolder(const Bytes& b, const MapdataPlace& p, size_t id) {  // the string of arr\mapdata.tbl with the folder, from 1 (0: none)
    return id >= p.entries ? 0 : p.width == 2 ? readU16(b, p.at + id * 2) : readU32(b, p.at + id * 4);
}

// The game's own list, as its program has it: {name in the menu, mission, race, or a cinematic's number after 100}. A name below 0: hidden.
struct GameListLine {
    int name, map, value;
};
constexpr int kNoName = -1000;  // hidden, and no name
constexpr int kZ = 0, kT = 1, kP = 2, kCine = 100;
const std::vector<GameListLine>& gameList(int campaign) {
    static const std::vector<GameListLine> kLists[] = {
        {{1, 1, kT}, {2, 2, kT}, {3, 3, kT}, {12, 4, kCine + 6}, {4, 4, kT}, {5, 5, kT}, {6, 6, kT}, {13, 7, kCine + 7}, {7, 7, kT}, {8, 8, kT}, {9, 9, kT}, {14, 10, kCine + 8}, {10, 10, kT}, {11, 11, kT}, {15, 12, kCine + 9}},
        {{32, 12, kZ}, {33, 13, kZ}, {34, 14, kZ}, {42, 15, kCine + 13}, {35, 15, kZ}, {36, 16, kZ}, {43, 17, kCine + 14}, {37, 17, kZ}, {38, 18, kZ}, {39, 19, kZ}, {44, 20, kCine + 15}, {40, 20, kZ}, {41, 21, kZ}, {45, 22, kCine + 16}},
        {{17, 22, kP}, {18, 23, kP}, {19, 24, kP}, {27, 25, kCine + 20}, {20, 25, kP}, {21, 26, kP}, {28, 27, kCine + 21}, {22, 27, kP}, {23, 28, kP}, {29, 29, kCine + 22}, {24, 29, kP}, {25, 30, kP}, {26, 31, kP}, {30, 32, kCine + 23}},
        {{57, 32, kP}, {58, 33, kP}, {59, 34, kP}, {60, 35, kP}, {61, 36, kP}, {62, 37, kP}, {63, 38, kP}, {64, 39, kP}, {86, 40, kCine + 25}},
        {{65, 40, kT}, {66, 41, kT}, {67, 42, kT}, {68, 43, kT}, {69, 44, kT}, {-70, 45, kT}, {71, 46, kT}, {72, 47, kT}, {73, 48, kT}, {87, 49, kCine + 26}},
        {{74, 49, kZ}, {75, 50, kZ}, {76, 51, kZ}, {77, 52, kZ}, {kNoName, 53, kZ}, {kNoName, 54, kZ}, {kNoName, 55, kZ}, {kNoName, 56, kZ}, {kNoName, 57, kZ}, {78, 58, kZ}, {79, 59, kZ}, {80, 60, kZ}, {81, 61, kZ}, {82, 62, kZ}, {kNoName, 63, kZ}, {84, 64, kZ}, {85, 65, kCine + 27}},
    };
    return kLists[size_t(campaign)];
}
constexpr const char* kSections[] = {"terran", "zerg", "protoss", "expprotoss", "expterran", "expzerg"};
constexpr int kCampaigns = int(std::size(kSections));

// rez\gluHist.json's names, in the order of the file: the game's number of a name is its place, from 1.
const std::vector<std::string>& menuKeys() {
    static const std::vector<std::string> kKeys = [] {
        std::vector<std::string> k;
        const auto many = [&](const std::string& stem, int from, int to) {
            for (int i = from; i <= to; ++i) k.push_back(stem + std::to_string(i));
        };
        many("histTERRAN_", 0, 10), many("histTFLIC_", 1, 5), many("histPROTOSS_", 1, 10), many("histPFLIC_", 1, 5), many("histZERG_", 1, 10), many("histZFLIC_", 1, 5);
        many("histTERRAN_ED", 0, 3), many("histTERRAN_SW", 0, 5), many("histEXPPROTOSS_", 1, 8), many("histEXPTERRAN_", 1, 4);
        k.insert(k.end(), {"histEXPTERRAN_5a", "histEXPTERRAN_5b"});
        many("histEXPTERRAN_", 6, 8), many("histEXPZERG_", 1, 9);
        k.insert(k.end(), {"histEXPZERG_B", "histEXPZERG_10", "histEXPZFLIC_1", "histEXPPFLIC_1", "histEXPTFLIC_1"});
        return k;
    }();
    return kKeys;
}
constexpr const char* kMenuFile = "rez\\gluHist.json";
constexpr const char* kNoNameFree = "The game has 87 menu names, and the mission list uses all of them. Remove a mission or a cinematic first.";

// Which page of the SD file has page `k` of the HD one: by where its middle is in the text, which is the same in both. The last ones with a
// text belong together, and a page that is a video alone goes with the one before.
std::vector<size_t> sdPages(const std::vector<std::string>& hd, const std::vector<std::string>& sd) {
    std::vector<size_t> out(hd.size());
    if (hd.empty() || sd.empty()) return out;
    size_t last = hd.size() - 1;
    while (last && hd[last].empty()) --last;
    double hdAll = 0, sdAll = 0, at = 0;
    for (const std::string& t : hd) hdAll += double(t.size());
    for (const std::string& t : sd) sdAll += double(t.size());
    for (size_t k = 0; k < last; ++k) {
        const double mid = hdAll > 0 ? (at + double(hd[k].size()) / 2) / hdAll * sdAll : 0;
        double end = 0;
        while (out[k] + 1 < sd.size() && mid >= (end += double(sd[out[k]].size()))) ++out[k];
        at += double(hd[k].size());
    }
    for (size_t k = last; k < hd.size(); ++k) out[k] = sd.size() - 1;
    return out;
}

// The mod's files in a mission's staredit\wav but the ones in `keep` (lower case).
bool dropSounds(const ModFolderFiles& files, const std::string& folder, const std::vector<std::string>& keep, std::string& error) {
    const fs::path at = files.file(folder + "\\staredit\\wav");
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(at, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (!it->is_regular_file(e)) continue;
        const std::u8string n = it->path().lexically_relative(at).generic_u8string();
        names.push_back(folder + "\\staredit\\wav\\" + std::string(n.begin(), n.end()));
    }
    for (const std::string& n : names)
        if (std::find(keep.begin(), keep.end(), lowerName(n)) == keep.end() && !files.reset(n, error)) return false;
    return true;
}

// The mod has files in this folder, at the plain place or in the folder of a language. (Undo and Reset leave empty folders.)
bool folderThere(const ModFolderFiles& files, const std::string& folder) {
    const auto full = [&](const std::string& name) {
        std::error_code ec, one;
        for (fs::recursive_directory_iterator it(files.file(name), ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(one)) return true;
        return false;
    };
    const auto all = modLanguages(files);
    return full(folder) || std::any_of(all.begin(), all.end(), [&](const std::string& l) { return full(languageFile(l, folder)); });
}

// For all languages: a language has a map of its own, which can use the sounds beside the plain one.
bool mapOfLanguage(const ModFolderFiles& files, const std::string& map, const std::string& place, const std::string& language) {
    if (language != kAllLanguages) return false;
    const auto all = modLanguages(files);
    return std::any_of(all.begin(), all.end(), [&](const std::string& l) { return languageFile(l, map) != place && files.has(languageFile(l, map)); });
}

// --- The mod's own list ---
struct ListLine {
    int campaign = -1, map = 0, value = 0, name = 0;  // value: the race, or the cinematic's number
    bool cinematic = false, hidden = false;
    int line = 0;
};
constexpr const char* kRaces[] = {"zerg", "terran", "protoss"};
std::string trimmed(const std::string& s) {
    const size_t from = s.find_first_not_of(" \t\r"), to = s.find_last_not_of(" \t\r");
    return from == std::string::npos ? std::string() : s.substr(from, to - from + 1);
}
// (as the plugin reads a number: decimal, or 0x and hex digits)
bool listNumber(const std::string& s, int most, int& out) {
    const bool hex = s.rfind("0x", 0) == 0;
    const std::string digits = hex ? s.substr(2) : s;
    if (digits.empty() || digits.size() > 5 || digits.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") != std::string::npos) return false;
    return (out = int(std::stol(digits, nullptr, hex ? 16 : 10))) <= most;
}
std::vector<std::string> textLines(const Bytes& b) {
    std::vector<std::string> out(1);
    for (const uint8_t c : b)
        if (c == '\n') out.emplace_back();
        else out.back() += char(c);
    return out;
}
// The list's lines in the order of the file. False: the plugin stops the game for this file, and `error` says at which line.
bool readList(const std::vector<std::string>& lines, std::vector<ListLine>& out, std::string& error) {
    int section = -1;
    bool ended[kCampaigns] = {};
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string l = trimmed(lines[i]);
        const auto bad = [&](const std::string& why) { return error = "Line " + std::to_string(i + 1) + ": " + why, false; };
        if (l.empty()) continue;
        if (l.front() == '[' && l.back() == ']') {
            const std::string name = trimmed(l.substr(1, l.size() - 2));
            const auto at = std::find(std::begin(kSections), std::end(kSections), name);
            if (at == std::end(kSections)) return bad("there is no campaign \"" + name + "\"");
            section = int(at - std::begin(kSections));
            std::erase_if(out, [&](const ListLine& o) { return o.campaign == section; });  // (the last section of a name counts)
            ended[section] = false;
            continue;
        }
        if (l[0] == ';' || l[0] == '#' || l.rfind("//", 0) == 0) continue;
        const size_t eq = l.find('=');
        if (eq == std::string::npos || section < 0) return bad("this is not a setting of a campaign");
        const std::string key = trimmed(l.substr(0, eq));
        ListLine one;
        one.campaign = section, one.line = int(i), one.hidden = key.rfind("hidden", 0) == 0, one.cinematic = key == "cinematic" || key == "hidden_cinematic";
        if (!one.cinematic && key != "map" && key != "hidden") return bad("there is no setting \"" + key + "\"");
        std::vector<std::string> v(1);
        for (const char c : l.substr(eq + 1))
            if (c == ',') v.emplace_back();
            else v.back() += c;
        for (std::string& s : v) s = trimmed(s);
        if (v.size() < 3 || !listNumber(v[0], 65535, one.name) || !listNumber(v[1], 65535, one.map)) return bad("it needs a text number, a mission number and a third value");
        const auto race = std::find(std::begin(kRaces), std::end(kRaces), v[2]);
        if (!one.cinematic && race != std::end(kRaces)) one.value = int(race - std::begin(kRaces));
        else if (!listNumber(v[2], one.cinematic ? 65535 : 255, one.value)) return bad(one.cinematic ? "it needs the number of a cinematic" : "it needs a race: zerg, terran or protoss");
        ended[section] |= !one.map;  // (the mission 0 ends the campaign's list for the game)
        if (!ended[section]) out.push_back(one);
    }
    return true;
}
// The missions that left the list: their lines, as comments ("# map = 60, 2, terran").
constexpr const char* kLeft = "# ";
std::vector<ListLine> leftLines(const std::vector<std::string>& lines) {
    std::vector<std::string> as(lines.size());
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string l = trimmed(lines[i]);
        std::vector<ListLine> one;
        std::string none;
        if (!l.empty() && l.front() == '[') as[i] = l;
        else if (l.rfind(kLeft, 0) == 0 && readList({"[terran]", l.substr(2)}, one, none) && one.size() == 1 && !one[0].cinematic) as[i] = l.substr(2);
    }
    std::vector<ListLine> out;
    std::string none;
    return readList(as, out, none) ? out : std::vector<ListLine>{};
}
// A change of the list's lines, which must read after it. `at`: a line that must be there as it was read (nullptr: none). `into`: the file goes
// there, and nothing is written.
bool changeLines(const ModFolderFiles& files, const CampaignListLine* at, const std::function<bool(std::vector<std::string>&, std::vector<ListLine>&, std::string&)>& f, std::string& error, Bytes* into = nullptr) {
    Bytes b;
    bool mod = false;
    std::vector<ListLine> list, after;
    if (!files.has(campaignListFile) || !files.read(campaignListFile, b, mod, error)) return error = error.empty() ? "The mod has no mission list" : error, false;
    std::vector<std::string> lines = textLines(b);
    if (at && (at->line < 0 || at->line >= int(lines.size()) || trimmed(lines[size_t(at->line)]) != at->text)) return error = "Another program changed the mission list. Try again when the page shows it.", false;
    if (!readList(lines, list, error) || !f(lines, list, error) || !readList(lines, after, error)) return false;
    Bytes out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out.push_back('\n');
        out.insert(out.end(), lines[i].begin(), lines[i].end());
    }
    if (into) return *into = std::move(out), true;
    return files.write(campaignListFile, out, error);
}
bool changeList(const ModFolderFiles& files, CampaignListLine& at, const std::function<bool(std::vector<std::string>&, std::vector<ListLine>&, std::string&)>& f, std::string& error) {
    std::string now;
    const auto change = [&](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string& e) { return f(lines, list, e) && (now = trimmed(lines[size_t(at.line)]), true); };
    if (const CampaignListLine was = at; !changeLines(files, &was, change, error)) return at = was, false;
    return at.text = now, true;
}
int listAt(const std::vector<ListLine>& list, int line) {
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].line == line) return int(i);
    return -1;
}

bool inMod(const ModFolderFiles& files, const std::string& name, const std::string& language) { return !languagePlace(files, name, language).name.empty(); }
// The mod has its own text for SD and none for HD (a mod that was made for 1.16.1): that one is the mission's text.
bool onlySd(const ModFolderFiles& files, const std::string& texts, const std::string& language) { return inMod(files, texts, language) && !inMod(files, hdName(texts), language); }

}  // namespace

const char* const campaignListFile = "samase\\mtl_campaign.ini";

bool campaignListMove(const ModFolderFiles& files, CampaignListLine& at, int by, std::string& error) {
    return changeList(files, at, [&, line = at.line](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string& e) {
        const int a = listAt(list, line), b = a + (by < 0 ? -1 : 1);
        if (a < 0 || b < 0 || b >= int(list.size()) || list[size_t(a)].campaign != list[size_t(b)].campaign) return e = "There is no place to move it to", false;
        std::string &one = lines[size_t(list[size_t(a)].line)], &two = lines[size_t(list[size_t(b)].line)];
        const bool r1 = one.ends_with('\r'), r2 = two.ends_with('\r');  // (the last line of a file can have no line end)
        if (r1) one.pop_back();
        if (r2) two.pop_back();
        std::swap(one, two);
        if (r1) one += '\r';
        if (r2) two += '\r';
        at.line = list[size_t(b)].line;
        return true;
    }, error);
}
bool campaignListHide(const ModFolderFiles& files, CampaignListLine& at, bool hidden, std::string& error) {
    return changeList(files, at, [&, line = at.line](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string& e) {
        const int a = listAt(list, line);
        if (a < 0) return e = "This mission is not in the list", false;
        const std::string was = lines[size_t(line)];
        const char* const key = list[size_t(a)].cinematic ? (hidden ? "hidden_cinematic" : "cinematic") : hidden ? "hidden" : "map";
        lines[size_t(line)] = was.substr(0, was.find_first_not_of(" \t")) + key + " " + was.substr(was.find('='));
        return true;
    }, error);
}
namespace {
// The third value of a list's line: the race, or the video.
void setThird(std::string& l, const std::string& value) {
    const size_t third = l.find(',', l.find(',') + 1) + 1, more = l.find(',', third);
    const std::string rest = more != std::string::npos ? l.substr(more) : l.ends_with('\r') ? "\r" : "";
    l = l.substr(0, third) + " " + value + rest;
}
}  // namespace
bool campaignListRace(const ModFolderFiles& files, CampaignListLine& at, int race, std::string& error) {
    return changeList(files, at, [&, line = at.line](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string& e) {
        const int a = listAt(list, line);
        if (a < 0 || list[size_t(a)].cinematic || race < 0 || race > 2) return e = "This mission is not in the list", false;
        return setThird(lines[size_t(line)], kRaces[race]), true;
    }, error);
}

bool campaignListCreate(const ModFolderFiles& files, std::string& error) {
    if (files.has(campaignListFile)) return error = "The mod has a mission list", false;
    std::string t;
    for (int c = 0; c < kCampaigns; ++c) {
        t += (c ? "\r\n[" : "[") + std::string(kSections[c]) + "]\r\n";
        for (const GameListLine& l : gameList(c)) {
            const bool film = l.value >= kCine;
            t += film ? "cinematic" : l.name < 0 ? "hidden" : "map";
            t += " = " + std::to_string(l.name == kNoName ? 0 : std::abs(l.name)) + ", " + std::to_string(l.map) + ", " + (film ? std::to_string(l.value - kCine) : kRaces[l.value]) + "\r\n";
        }
    }
    return files.write(campaignListFile, Bytes(t.begin(), t.end()), error);
}
bool campaignListRemove(const ModFolderFiles& files, const CampaignListLine& at, std::string& error) {
    return changeLines(files, &at, [&](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string& e) {
        const int i = listAt(list, at.line);
        if (i < 0) return e = "This mission is not in the list", false;
        if (list[size_t(i)].cinematic) lines.erase(lines.begin() + at.line);
        else lines[size_t(at.line)] = kLeft + lines[size_t(at.line)];
        return true;
    }, error);
}
bool campaignListClear(const ModFolderFiles& files, int campaign, std::string& error) {
    return changeLines(files, nullptr, [&](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string&) {
        for (auto l = list.rbegin(); l != list.rend(); ++l) {
            if (l->campaign != campaign) continue;
            if (l->cinematic) lines.erase(lines.begin() + l->line);
            else lines[size_t(l->line)] = kLeft + lines[size_t(l->line)];
        }
        return true;
    }, error);
}
namespace {
// (campaignListInsert. `into`: the file, which is not written then.)
bool insertLine(const ModFolderFiles& files, const CampaignListEntry& entry, const CampaignListLine& after, CampaignListLine& added, std::string& error, Bytes* into) {
    if (entry.campaign < 0 || entry.campaign >= kCampaigns || entry.race < 0 || entry.race > 2 || entry.id < 1 || entry.id > 65535 || entry.film < 0 || entry.film > 65535) return error = "This mission cannot be in the list", false;
    CampaignListLine now;
    const bool ok = changeLines(files, after.line >= 0 ? &after : nullptr, [&](std::vector<std::string>& lines, std::vector<ListLine>& list, std::string& e) {
        int at = -1;  // the line before the new one
        if (after.line >= 0) {
            const int i = listAt(list, after.line);
            if (i < 0 || list[size_t(i)].campaign != entry.campaign) return e = "This mission is not in the list", false;
            at = after.line;
        } else {
            for (const ListLine& l : list)
                if (l.campaign == entry.campaign) at = std::max(at, l.line);
            for (size_t i = 0; at < 0 && i < lines.size(); ++i)  // (a campaign with no missions; the last section of a name counts)
                if (const std::string l = trimmed(lines[lines.size() - 1 - i]); l.size() > 2 && l.front() == '[' && l.back() == ']' && trimmed(l.substr(1, l.size() - 2)) == kSections[entry.campaign]) at = int(lines.size() - 1 - i);
        }
        // (a cinematic has the number of the mission after it, and the last one of a campaign the number after the last mission: as the game's own)
        int id = entry.id;
        for (const ListLine& l : list)
            if (entry.film && l.campaign == entry.campaign && !l.cinematic && l.line <= at) id = std::min(l.map + 1, 65535);
        for (auto l = list.rbegin(); l != list.rend(); ++l)
            if (entry.film && l->campaign == entry.campaign && !l->cinematic && l->line > at) id = l->map;
        const std::string end = lines.size() > 1 && !lines[0].ends_with('\r') ? "" : "\r";
        if (at < 0) {
            if (trimmed(lines.back()).empty()) lines.pop_back();
            else if (!lines.back().ends_with('\r')) lines.back() += end;
            lines.push_back("[" + std::string(kSections[entry.campaign]) + "]" + end), at = int(lines.size()) - 1;
            lines.push_back("");  // (the file ends with a line end)
        }
        if (at + 1 == int(lines.size())) lines[size_t(at)] = trimmed(lines[size_t(at)]).empty() ? lines[size_t(at)] : lines[size_t(at)] + (lines[size_t(at)].ends_with('\r') ? "" : end), lines.push_back("");
        lines.insert(lines.begin() + at + 1, (entry.film ? "cinematic = " : "map = ") + std::to_string(entry.menuText) + ", " + std::to_string(id) + ", " + (entry.film ? std::to_string(entry.film) : kRaces[entry.race]) + end);
        now = {at + 1, trimmed(lines[size_t(at) + 1])};
        // (what is left of the mission that had the number)
        std::set<int> out;
        for (const ListLine& l : leftLines(lines))
            if (!entry.film && l.map == entry.id) out.insert(l.line);
        for (auto l = out.rbegin(); l != out.rend(); ++l) lines.erase(lines.begin() + *l), now.line -= *l < now.line;
        return true;
    }, error, into);
    if (ok) added = now;
    return ok;
}
bool menuTextFile(const ModFolderFiles& files, int number, const std::string& text, LanguageChange& out, std::string& error) {
    if (number < 1 || number > int(menuKeys().size())) return error = "The game has no name with this number", false;
    if (trimmed(text).empty()) return error = "Type a name", false;
    out.name = campaignPlace(files, kMenuFile);
    Bytes b;
    bool mod = false;
    UiTexts texts;
    if (files.has(out.name) && (!files.read(out.name, b, mod, error) || !texts.read(b, error))) return false;
    texts.set(menuKeys()[size_t(number) - 1], text);
    if (!texts.write(b, error)) return false;
    return out.bytes = std::move(b), true;
}
}  // namespace
bool campaignListInsert(const ModFolderFiles& files, const CampaignListEntry& entry, const CampaignListLine& after, CampaignListLine& added, std::string& error) {
    return insertLine(files, entry, after, added, error, nullptr);
}

namespace {
// The names in the menu, read once: the mod's, and the game's own.
class MenuNames {
public:
    MenuNames(const GameData& game, const ModFolderFiles& files) {
        Bytes b;
        bool mod = false;
        std::string error;
        if (const std::string place = campaignPlace(files, kMenuFile); files.has(place) && files.read(place, b, mod, error)) own_.read(b, error);
        if (campaignReadGame(game, kMenuFile, b, error)) game_.read(b, error);
    }
    std::string ofGame(int number) const { return find(game_, number); }
    std::string operator()(int number) const {
        const std::string t = find(own_, number);
        return t.empty() ? ofGame(number) : t;
    }

private:
    UiTexts own_, game_;
    static std::string find(const UiTexts& t, int number) {
        const std::string* s = number < 1 || number > int(menuKeys().size()) ? nullptr : t.find(menuKeys()[size_t(number) - 1]);
        return s ? *s : std::string();
    }
};
const CampaignFilm* filmOf(int number) {
    const auto& all = campaignFilms();
    const auto it = std::find_if(all.begin(), all.end(), [&](const CampaignFilm& f) { return f.number == number; });
    return it == all.end() ? nullptr : &*it;
}
}  // namespace
std::string campaignMenuText(const GameData& game, const ModFolderFiles& files, int number) { return MenuNames(game, files)(number); }

const std::vector<CampaignFilm>& campaignFilms() {
    static const std::vector<CampaignFilm> kFilms = [] {
        std::vector<CampaignFilm> out;
        for (int c = 0; c < kCampaigns; ++c)
            for (const GameListLine& l : gameList(c))
                if (l.value >= kCine) out.push_back({l.value - kCine, l.name, c});
        return out;
    }();
    return kFilms;
}
std::vector<std::string> campaignFilmNames(const GameData& game, const std::string& language) {
    Bytes b;
    std::string error;
    UiTexts texts;
    if (campaignReadGame(game, kMenuFile, b, error, language)) texts.read(b, error);
    std::vector<std::string> out;
    for (const CampaignFilm& f : campaignFilms()) {
        const std::string* t = texts.find(menuKeys()[size_t(f.menuText) - 1]);
        std::string name = t ? *t : std::string();
        // ("Cinematic: The Dream": the list has cinematics only)
        for (const std::string_view mark : {std::string_view(": "), std::string_view("\xEF\xBC\x9A")})
            if (const size_t at = name.find(mark); at != std::string::npos && at + mark.size() < name.size()) {
                name.erase(0, at + mark.size());
                break;
            }
        out.push_back(std::move(name));
    }
    return out;
}
bool campaignAddFilm(const GameData& game, const ModFolderFiles& files, const std::vector<CampaignMission>& missions, int campaign, int film, const CampaignListLine& after,
                     CampaignListLine& added, std::string& error) {
    const CampaignFilm* f = filmOf(film);
    if (!f) return error = "The game has no such video", false;
    // (the game's own name of the video, else a free one with the same words)
    const bool taken = std::any_of(missions.begin(), missions.end(), [&](const auto& m) { return m.at.line >= 0 && m.menuText == f->menuText; });
    const int menu = taken ? campaignFreeMenuText(missions) : f->menuText;
    if (!menu) return error = kNoNameFree, false;
    const MenuNames names(game, files);
    std::vector<LanguageChange> to;
    if (const std::string want = names.ofGame(f->menuText); !want.empty() && names(menu) != want) {
        to.emplace_back();
        if (!menuTextFile(files, menu, want, to.back(), error)) return false;
    }
    Bytes list;
    CampaignListLine line;
    if (!insertLine(files, {campaign, 1, menu, 1, film}, after, line, error, &list)) return false;
    to.push_back({campaignListFile, std::move(list)});
    return putTogether(files, to, true, error) && (added = line, true);
}
bool campaignSetFilm(const GameData& game, const ModFolderFiles& files, const std::vector<CampaignMission>& missions, CampaignListLine& at, int film, std::string& error) {
    const CampaignFilm* f = filmOf(film);
    if (!f) return error = "The game has no such video", false;
    ListLine was;
    std::string now;
    Bytes list;
    const CampaignListLine where = at;
    if (!changeLines(files, &where, [&](std::vector<std::string>& lines, std::vector<ListLine>& l, std::string& e) {
            const int i = listAt(l, where.line);
            if (i < 0 || !l[size_t(i)].cinematic) return e = "This cinematic is not in the list", false;
            was = l[size_t(i)];
            setThird(lines[size_t(where.line)], std::to_string(film));
            return now = trimmed(lines[size_t(where.line)]), true;
        }, error, &list)) return false;
    // Its name follows, when it is the one of the video before.
    std::vector<LanguageChange> to;
    const MenuNames names(game, files);
    const CampaignFilm* before = filmOf(was.value);
    const bool shared = std::count_if(missions.begin(), missions.end(), [&](const auto& m) { return m.at.line >= 0 && m.menuText == was.name; }) > 1;
    if (const std::string want = names.ofGame(f->menuText); before && !shared && was.name && !want.empty() && names(was.name) != want && names(was.name) == names.ofGame(before->menuText)) {
        to.emplace_back();
        if (!menuTextFile(files, was.name, want, to.back(), error)) return false;
    }
    to.push_back({campaignListFile, std::move(list)});
    return putTogether(files, to, true, error) && (at.text = now, true);
}
bool campaignSetMenuText(const ModFolderFiles& files, int number, const std::string& text, std::string& error) {
    LanguageChange to;
    return menuTextFile(files, number, text, to, error) && files.write(to.name, *to.bytes, error);
}
int campaignFreeMenuTexts(const std::vector<CampaignMission>& missions) {
    std::set<int> used;
    for (const CampaignMission& m : missions)
        if (m.at.line >= 0 && m.menuText > 0) used.insert(m.menuText);
    return kCampaignMenuTexts - int(used.size());
}
int campaignFreeMenuText(const std::vector<CampaignMission>& missions) {
    static_assert(kCampaignMenuTexts == 87);
    std::set<int> used, game;
    for (const CampaignMission& m : missions)
        if (m.at.line >= 0) used.insert(m.menuText);
    // (a mission that left the list keeps its name, as long as another one is free)
    std::set<int> kept = used;
    for (const CampaignMission& m : missions) kept.insert(m.menuText);
    if (kept.size() < menuKeys().size()) used = std::move(kept);
    for (int c = 0; c < kCampaigns; ++c)
        for (const GameListLine& l : gameList(c)) game.insert(std::abs(l.name));
    for (const bool spare : {true, false})  // (first the names that the game's own list has not: a mission taken out keeps its name)
        for (int n = 1; n <= int(menuKeys().size()); ++n)
            if (!used.count(n) && spare == !game.count(n)) return n;
    return 0;
}

const char* campaignTitle(int campaign) {
    static const char* const kTitles[] = {"Terran", "Zerg", "Protoss", "Brood War: Protoss", "Brood War: Terran", "Brood War: Zerg", "Not in the mission list"};
    return campaign >= 0 && campaign < int(std::size(kTitles)) ? kTitles[campaign] : "";
}

std::string campaignPlace(const ModFolderFiles& files, const std::string& name, const std::string& language) { return languageTarget(files, name, language); }

bool campaignRead(const GameData& game, const ModFolderFiles& files, const std::string& name, Bytes& out, bool& mod, std::string& error, const std::string& language) {
    if (const std::string place = languagePlace(files, name, language).name; !place.empty()) return files.read(place, out, mod, error);
    mod = false;
    return campaignReadGame(game, name, out, error, language);
}
bool campaignReadGame(const GameData& game, const std::string& name, Bytes& out, std::string& error, const std::string& language) { return languageReadGame(game, name, language, out, error); }

namespace {
bool resetLast(const ModFolderFiles& files, const std::string& own, const std::string& texts, const std::string& language);
}
namespace {
// The maps that a StarCraft campaign cannot start: of the mod, or of the game's Brood War campaigns.
void checkMaps(const ModFolderFiles& files, std::vector<CampaignMission>& missions, const std::string& language) {
    constexpr int kStarCraft = 31;  // (the game's missions up to this one are of StarCraft)
    for (CampaignMission& m : missions) {
        Bytes b;
        bool mod = false;
        std::string error;
        if (m.modMap && m.campaign < kCampaigns && campaignRead(files.game(), files, m.map, b, mod, error, language)) m.alone = missionMapAlone(Chk::parse(b));
        if (m.map.empty() || campaignIsBroodWar(m.campaign) || (!m.modMap && m.id <= kStarCraft)) continue;
        if (campaignRead(files.game(), files, m.map, b, mod, error, language)) m.fit = missionMapFit(files.game(), Chk::parse(b), &m.misfit);
    }
}
bool convertedMap(const ModFolderFiles& files, const std::string& map, const std::string& language, LanguageChange& to, std::string& error) {
    Bytes b;
    bool mod = false;
    if (!campaignRead(files.game(), files, map, b, mod, error, language)) return false;
    Chk chk = Chk::parse(b);
    std::string what;
    if (missionMapFit(files.game(), chk, &what) == MissionMapFit::BroodWar) return error = "The map has a Brood War tileset: " + what, false;
    if (!missionMapConvert(chk, error)) return false;
    return to = {campaignPlace(files, map, language), chk.serialize()}, true;
}
}  // namespace

std::vector<CampaignMission> campaignMissions(const GameData& game, const ModFolderFiles& files, std::string* problem, const std::string& language) {
    std::vector<CampaignMission> out;
    if (problem) problem->clear();
    Bytes dat, tbl;
    bool mod = false;
    std::string error;
    // The mod's own order and folders.
    const bool read = files.read("arr\\mapdata.dat", dat, mod, error);
    if (!read || !mapdataPlace(dat).entries) {
        if (problem && files.has("arr\\mapdata.dat")) *problem = read ? "arr\\mapdata.dat has another format" : error;
        if (!game.readFileOffThread("arr\\mapdata.dat", dat, error)) dat.clear();
    }
    const MapdataPlace place = mapdataPlace(dat);
    const std::vector<std::string> folders = files.strings("arr\\mapdata.tbl");
    const std::vector<std::string> languages = modLanguages(files);
    const auto texts = [&](CampaignMission& m) {
        // (a mission can have a text of its own beside its map: a released mod has one where missions share a text)
        const std::string own = m.map.empty() ? "" : m.map.substr(0, m.map.size() - std::string(kScenario).size()) + "\\rez\\pre_mission.txt";
        const std::string other = m.texts;
        if (!own.empty() && (m.texts.empty() || inMod(files, own, language))) m.texts = own;
        m.stories = campaignStories(game, files, m.texts, language);
        if (!own.empty() && m.texts != own && resetLast(files, own, m.texts, language))
            for (CampaignStory& s : m.stories) s.before = own, s.old = true;
        for (const CampaignStory& s : m.stories) m.modTexts |= s.mod;
        // (without another text, only the one for this language alone can go)
        const bool one = std::any_of(m.stories.begin(), m.stories.end(), [](const CampaignStory& s) { return s.own; });
        if (language == kAllLanguages || language == kEnglishFirst ? m.modTexts : one) {
            Bytes text;
            std::string none;
            m.canReset = !other.empty() && campaignReadGame(game, other, text, none, language);
            if (one && language != kAllLanguages && language != kEnglishFirst) m.canReset |= files.has(m.texts) || files.has(languageFile("enUS", m.texts));
        }
        if (!m.stories.empty() && !m.stories[0].none) m.pages = storyPages(m.stories[0].bytes);
        const std::string folder = m.map.empty() ? m.map : m.map.substr(0, m.map.size() - std::string(kScenario).size());
        m.modFiles = m.modTexts || (!folder.empty() && folderThere(files, folder)) ||
                     std::any_of(m.stories.begin(), m.stories.end(), [&](const CampaignStory& s) { return std::any_of(languages.begin(), languages.end(), [&](const std::string& l) { return files.has(languageFile(l, s.name)); }); });
        if (m.pages.empty() || m.kind == CampaignMission::Kind::Epilogue) return;
        m.name = m.pages.back().substr(0, m.pages.back().find('\n'));
        if (m.name.size() > 1 && m.name.front() == '"' && m.name.back() == '"') m.name = m.name.substr(1, m.name.size() - 2);
    };
    const auto epilogue = [&](int campaign, const char* name) {
        CampaignMission m;
        m.campaign = campaign, m.kind = CampaignMission::Kind::Epilogue, m.texts = name;
        texts(m);
        if (!m.pages.empty()) out.push_back(std::move(m));
    };
    for (size_t i = 0; i < std::size(kSlots); ++i) {
        const Slot& s = kSlots[i];
        if (s.campaign == 3 && kSlots[i - 1].campaign == 2) epilogue(2, "rez\\epilog.txt");
        CampaignMission m;
        m.campaign = s.campaign, m.number = s.number, m.id = int(i) + 1;
        if (m.number.empty()) m.kind = i ? CampaignMission::Kind::Bonus : CampaignMission::Kind::Tutorial;
        const size_t n = mapdataFolder(dat, place, i + 1);
        m.map = (n && n <= folders.size() && !folders[n - 1].empty() ? folders[n - 1] : std::string("campaign\\") + s.folder) + kScenario;
        m.modMap = inMod(files, m.map, language), m.ownMap = languagePlace(files, m.map, language).who == LanguagePlace::Who::Own;
        m.gameMap = std::any_of(std::begin(kGameFolders), std::end(kGameFolders), [&](const char* from) { return game.hasFile(from + m.map); });
        m.modChoices = files.has(campaignPlace(files, m.map.substr(0, m.map.find_last_of('\\') + 1) + "briefing.ini"));
        m.modSettings = files.has(campaignPlace(files, mod_plugins::missionSettingsName(m.map)));
        m.texts = std::string("rez\\est") + s.texts + ".txt";
        texts(m);
        out.push_back(std::move(m));
        if (i + 1 < std::size(kSlots) && kSlots[i].texts == std::string("z09bx")) epilogue(5, "rez\\finz09bx.txt");  // (after the bonus mission)
    }
    epilogue(5, "rez\\epilogx.txt");
    // The missions that only the mod's file has. The game has no text of them: it is beside the map.
    for (size_t id = std::size(kSlots) + 1; id < place.entries; ++id) {
        const size_t n = mapdataFolder(dat, place, id);
        if (!n || n > folders.size() || folders[n - 1].empty()) continue;
        CampaignMission m;
        m.campaign = kCampaigns, m.id = int(id), m.map = folders[n - 1] + kScenario, m.name = "Mission " + std::to_string(id);
        for (const Slot& s : kSlots)  // (its campaign: of the game's missions in such a folder)
            if (const std::string_view f = s.folder; lowerName(m.map).rfind("campaign\\" + std::string(f.substr(0, f.find('\\') + 1)), 0) == 0) m.home = s.campaign;
        m.modMap = inMod(files, m.map, language), m.ownMap = languagePlace(files, m.map, language).who == LanguagePlace::Who::Own;
        m.modChoices = files.has(campaignPlace(files, folders[n - 1] + "\\staredit\\briefing.ini"));
        m.modSettings = files.has(campaignPlace(files, mod_plugins::missionSettingsName(m.map)));
        texts(m);
        out.push_back(std::move(m));
    }
    Bytes own;
    std::vector<ListLine> list;
    if (!files.has(campaignListFile)) {
        for (CampaignMission& m : out)
            for (const GameListLine& l : gameList(m.id && m.campaign < kCampaigns ? m.campaign : 0))
                if (m.id && m.campaign < kCampaigns && l.value < kCine && l.map == m.id) m.menuText = l.name == kNoName ? 0 : std::abs(l.name), m.race = l.value;
        return checkMaps(files, out, language), out;
    }
    std::vector<std::string> lines;
    if (!files.read(campaignListFile, own, mod, error) || !readList(lines = textLines(own), list, error)) {
        if (problem && problem->empty()) *problem = error;
        return checkMaps(files, out, language), out;
    }
    const MenuNames names(game, files);
    // The mod's own order. A mission can be there more than once, and in another campaign than the game's.
    std::stable_sort(list.begin(), list.end(), [](const ListLine& a, const ListLine& b) { return a.campaign < b.campaign; });
    std::map<int, const CampaignMission*> byId;  // (mapdata.dat's entries)
    for (const CampaignMission& m : out)
        if (m.id) byId[m.id] = &m;
    std::vector<CampaignMission> ordered;
    std::set<const CampaignMission*> used;
    for (const ListLine& l : list) {
        CampaignMission m;
        const auto found = byId.find(l.map);
        const CampaignMission* const game1 = found == byId.end() ? nullptr : found->second;
        if (l.cinematic) {
            m.kind = CampaignMission::Kind::Cinematic, m.cinematic = l.value, m.name = names(l.name);
            if (const CampaignFilm* f = filmOf(l.value); m.name.empty() && f) m.name = names.ofGame(f->menuText);
        }
        else if (game1) m = *game1, used.insert(game1);
        else m.name = "Mission " + std::to_string(l.map);
        m.number.clear(), m.menuText = l.name;
        m.campaign = l.campaign, m.at = {l.line, trimmed(lines[size_t(l.line)])}, m.hidden = l.hidden, m.race = l.cinematic ? -1 : l.value;
        ordered.push_back(std::move(m));
    }
    int campaign = -1, number = 0;
    for (CampaignMission& m : ordered) {
        if (m.campaign != campaign) campaign = m.campaign, number = 0;
        if (m.kind != CampaignMission::Kind::Cinematic) m.kind = CampaignMission::Kind::Mission, m.number = std::to_string(++number);
    }
    checkMaps(files, ordered, language);
    const std::vector<ListLine> left = leftLines(lines);
    for (const CampaignMission& m : out)
        if (!used.count(&m)) {
            ordered.push_back(m);
            CampaignMission& to = ordered.back();
            if (m.campaign < kCampaigns) to.home = m.campaign, to.campaign = kCampaigns;
            for (const ListLine& l : left)
                if (m.id && l.map == m.id) to.home = l.campaign, to.menuText = l.name;
        }
    return ordered;
}

namespace {
// A mapdata.dat with one more mission, in the extended format, which is the one that can have more than the game's (`place`: of `dat`).
bool addMapdataEntry(Bytes& dat, MapdataPlace& place, std::string& error) {
    if (dat.size() < 4 || dat[0] != 'D') return error = "arr\\mapdata.dat must be in the Samase extended format for more missions", false;
    if (readU32(dat, 12) != 1 || readU32(dat, 24) != place.entries * place.width) return error = "arr\\mapdata.dat has a field that StarDraft 2 does not know", false;
    if (place.entries >= 65535) return error = "arr\\mapdata.dat is full", false;
    Bytes out(dat.begin(), dat.begin() + 28);
    const auto put = [&](size_t at, size_t v) {
        for (size_t k = 0; k < 4; ++k) out[at + k] = uint8_t(v >> (8 * k));
    };
    put(8, place.entries + 1), put(20, 28), put(24, (place.entries + 1) * place.width);
    out.insert(out.end(), dat.begin() + long(place.at), dat.begin() + long(place.at + place.entries * place.width));
    out.resize(out.size() + place.width);
    return dat = std::move(out), place.at = 28, ++place.entries, true;
}
// (`grow`: `id` can be the one after the last, which makes a new entry. `tryOnly`: a classic file is no error, because it gets the extended format first)
bool folderFiles(const ModFolderFiles& files, int id, bool grow, const std::string& folder, std::vector<LanguageChange>& to, std::string& error, bool tryOnly = false) {
    Bytes dat, tbl;
    bool mod = false;
    if (!files.read("arr\\mapdata.dat", dat, mod, error) || !files.read("arr\\mapdata.tbl", tbl, mod, error)) return false;
    MapdataPlace place = mapdataPlace(dat);
    const bool newEntry = grow && place.entries && size_t(id) == place.entries, later = newEntry && tryOnly && dat[0] != 'D';
    if (newEntry && !later && !addMapdataEntry(dat, place, error)) return false;
    if (id < 1 || (size_t(id) >= place.entries && !later)) return error = "arr\\mapdata.dat has another format", false;
    const TblStrings all = parseTbl(tbl);
    if (all.bad) return error = tblDamaged("arr\\mapdata.tbl", all.bad), false;
    // The new string at the end. (The others keep their bytes; their places move on by the two of the new entry.)
    const size_t n = all.strings.size(), head = 2 + 2 * n, end = tbl.size() + 2 + folder.size() + 1;
    if (tbl.size() < head || end > 65535) return error = "arr\\mapdata.tbl is full", false;
    Bytes out;
    appendU16(out, uint16_t(n + 1));
    for (size_t i = 0; i < n; ++i) appendU16(out, uint16_t(readU16(tbl, 2 + 2 * i) + 2));
    if (tbl.back()) return error = "arr\\mapdata.tbl is damaged", false;
    appendU16(out, uint16_t(tbl.size() + 2));
    out.insert(out.end(), tbl.begin() + long(head), tbl.end());
    out.insert(out.end(), folder.begin(), folder.end()), out.push_back(0);
    if (place.width == 2 && n + 1 > 65535) return error = "arr\\mapdata.tbl is full", false;
    if (parseTbl(out).strings.back() != folder) return error = "arr\\mapdata.tbl is damaged", false;
    if (later) return true;
    for (size_t k = 0; k < place.width; ++k) dat[place.at + size_t(id) * place.width + k] = uint8_t((n + 1) >> (8 * k));
    to.push_back({"arr\\mapdata.tbl", std::move(out)}), to.push_back({"arr\\mapdata.dat", std::move(dat)});
    return true;
}
}  // namespace
bool campaignSetFolder(const ModFolderFiles& files, int id, const std::string& folder, std::string& error) {
    std::vector<LanguageChange> to;
    return folderFiles(files, id, false, folder, to, error) && putTogether(files, to, true, error);
}

namespace {

constexpr int kRaceOf[] = {1, 0, 2, 2, 1, 0};  // (of the campaigns)
bool freeMission(const CampaignMission& m) { return m.campaign == kCampaigns && m.id > 0; }
// The first story of a new mission: one page with the look of the first mission of its campaign in the game, and the name.
Bytes firstStory(const GameData& game, int campaign, const std::string& name) {
    Bytes b;
    std::string error;
    for (const Slot& s : kSlots)
        if (s.campaign == campaign && *s.number) {
            campaignReadGame(game, std::string("rez\\est") + s.texts + ".txt", b, error);
            break;
        }
    MissionStory story(b);
    while (story.pages() > 1 && story.remove(0, error)) {}
    if (!story.pages()) b = Bytes{}, story = MissionStory([] { const std::string t = "</SCREENLOWERLEFT>\r\nNAME\r\n</PAGE>\r\n"; return Bytes(t.begin(), t.end()); }());
    if (story.setting(0, StoryPart::Picture).name.rfind("VIDEO", 0) == 0) story.set(0, StoryPart::Picture, "BACKGROUND", MissionStory::kBlack, error);
    story.clearSound(0, error);
    story.setText(0, "\"" + name + "\"", error);
    return story.bytes();
}

}  // namespace

bool campaignRoom(const std::vector<CampaignMission>& missions, int count) {
    return std::count_if(missions.begin(), missions.end(), [](const auto& m) { return freeMission(m) && !m.modFiles; }) >= count;
}
bool campaignAddMission(const GameData& game, const ModFolderFiles& files, const std::vector<CampaignMission>& missions, int campaign, const std::string& name,
                        const CampaignListLine& after, CampaignListLine& added, std::string& error, bool tryOnly) {
    if (campaign < 0 || campaign >= kCampaigns) return error = "There is no such campaign", false;
    if (trimmed(name).empty() || name.find_first_of("\r\n") != std::string::npos) return error = "Type a name", false;
    if (!MissionStory::textFits("\"" + name + "\"", error)) return false;
    // A mission that nobody uses, and that the mod has nothing of: the lowest number above the mission before the new one, else the lowest. (The game's
    // menu shows the missions up to the highest number that the player got to.)
    const auto shared = [&](const CampaignMission& m) { return std::count_if(missions.begin(), missions.end(), [&](const auto& o) { return o.id && o.id != m.id && lowerName(o.texts) == lowerName(m.texts); }) > 0; };
    const auto folderOf = [](const std::string& map) { return map.substr(0, map.size() - std::string(kScenario).size()); };
    const auto folderFree = [&](const CampaignMission& m) {
        return m.gameMap && !folderThere(files, folderOf(m.map)) &&
               std::none_of(missions.begin(), missions.end(), [&](const auto& o) { return o.id && o.id != m.id && lowerName(o.map) == lowerName(m.map); });
    };
    int before = 0;
    for (const CampaignMission& m : missions)
        if (m.campaign == campaign && m.at.line >= 0 && m.id && (after.line < 0 || m.at.line <= after.line)) before = m.id;
    const CampaignMission* best = nullptr;
    for (const CampaignMission& m : missions) {
        if (!freeMission(m) || m.modFiles) continue;
        if (!best || std::pair(m.id < before, m.id) < std::pair(best->id < before, best->id)) best = &m;
    }
    const int menu = campaignFreeMenuText(missions);
    if (!menu) return error = kNoNameFree, false;
    int id = best ? best->id : 0;
    if (!best) {  // (all numbers are in use: a new one, after the last)
        Bytes dat;
        bool mod = false;
        if (!files.read("arr\\mapdata.dat", dat, mod, error)) return false;
        id = int(mapdataPlace(dat).entries);
    }
    const bool ownText = best && !shared(*best) && !best->stories.empty() && !best->stories[0].none;
    std::string folder = best ? folderOf(best->map) : std::string();
    const bool moved = !ownText || !folderFree(*best);  // (a text beside the map needs a folder that no other mission has)
    if (moved) {
        const auto used = [&](const std::string& f) { return folderThere(files, f) || std::any_of(missions.begin(), missions.end(), [&](const auto& m) { return lowerName(m.map) == lowerName(f + kScenario); }); };
        for (int k = 1; k == 1 || used(folder); ++k)
            folder = std::string("campaign\\custom\\mission") + (k < 10 ? "0" : "") + std::to_string(k);
    }
    // All files together, the list last.
    std::vector<LanguageChange> to;
    Chk chk;
    const Bytes text = firstStory(game, campaign, name);
    if (!createNewScenario(chk, game, 128, 128, 0, 2 /* Badlands dirt */, error) || !missionMapStart(chk, game, kRaceOf[campaign], error)) return false;
    if (!campaignIsBroodWar(campaign) && !missionMapConvert(chk, error)) return false;
    to.push_back({folder + kScenario, chk.serialize()});
    if (ownText)
        for (const CampaignStory& s : best->stories) to.push_back({campaignPlace(files, s.name), text});
    else to.push_back({folder + "\\rez\\pre_mission.txt", text});
    if (moved && !folderFiles(files, id, !best, folder, to, error, tryOnly)) return false;
    LanguageChange names;
    Bytes list;
    CampaignListLine line;
    if (!menuTextFile(files, menu, name, names, error) || !insertLine(files, {campaign, id, menu, kRaceOf[campaign]}, after, line, error, &list)) return false;
    if (tryOnly) return true;
    to.push_back(std::move(names)), to.push_back({campaignListFile, std::move(list)});
    return putTogether(files, to, true, error) && (added = line, true);
}
bool campaignListAgain(const ModFolderFiles& files, const std::vector<CampaignMission>& missions, const CampaignMission& m, int campaign, const CampaignListLine& after,
                       CampaignListLine& added, std::string& error) {
    if (!freeMission(m) || campaign < 0 || campaign >= kCampaigns) return error = "This mission is in the list", false;
    const auto taken = [&](int number) { return std::any_of(missions.begin(), missions.end(), [&](const auto& o) { return o.at.line >= 0 && o.menuText == number; }); };
    std::vector<LanguageChange> to;
    if (!campaignIsBroodWar(campaign)) {
        // (the game's map, or each one of the mod: for all languages, and for one)
        std::vector<std::string> languages = modLanguages(files);
        languages.push_back(kAllLanguages);
        std::set<std::string> done;
        for (const std::string& language : languages) {
            std::vector<CampaignMission> one{m};
            one[0].campaign = campaign, checkMaps(files, one, language);
            const std::string from = languagePlace(files, m.map, language).name;
            if (from.empty() && language != kAllLanguages) continue;  // (the game's map: one for all languages)
            if (one[0].fit != MissionMapFit::Converts || !done.insert(lowerName(from)).second) continue;
            to.emplace_back();
            if (!convertedMap(files, m.map, language, to.back(), error)) return false;
            if (!from.empty()) to.back().name = from;
        }
    }
    // Where it was, when its line is there as a comment.
    if (m.menuText && !taken(m.menuText)) {
        CampaignListLine line;
        bool there = false;
        Bytes list;
        const bool ok = changeLines(files, nullptr, [&](std::vector<std::string>& lines, std::vector<ListLine>&, std::string&) {
            for (const ListLine& l : leftLines(lines)) {
                if (l.map != m.id) continue;
                std::string& t = lines[size_t(l.line)];
                const size_t mark = t.find(kLeft);
                t.erase(mark, 2), line = {l.line, trimmed(t)}, there = true;
                break;
            }
            return there;
        }, error, &list);
        if (ok) return to.push_back({campaignListFile, std::move(list)}), putTogether(files, to, true, error) && (added = line, true);
        if (there) return false;
        error.clear();
    }
    // (the name that the game has for it, when no other mission took it)
    int menu = 0;
    for (int c = 0; c < kCampaigns; ++c)
        for (const GameListLine& l : gameList(c))
            if (l.value < kCine && l.map == m.id && l.name != kNoName) menu = std::abs(l.name);
    if (!menu || taken(menu)) {
        if (!(menu = campaignFreeMenuText(missions))) return error = kNoNameFree, false;
        to.emplace_back();
        if (!menuTextFile(files, menu, m.name.empty() ? "Mission " + std::to_string(m.id) : m.name, to.back(), error)) return false;
    }
    Bytes list;
    CampaignListLine line;
    if (!insertLine(files, {campaign, m.id, menu, kRaceOf[campaign]}, after, line, error, &list)) return false;
    to.push_back({campaignListFile, std::move(list)});
    return putTogether(files, to, true, error) && (added = line, true);
}

bool campaignSoundFits(const std::string& name) {
    const GameData none;
    return isSound(name) && !ModFolderFiles(none, ".").file(name).empty();
}

bool campaignReplaceMap(const ModFolderFiles& files, const std::string& map, const fs::path& from, int& sounds, int& left, std::string& error, const std::string& language, int campaign) {
    sounds = left = 0;
    Bytes chk;
    std::vector<ArchiveFile> others;
    const std::u8string ext = from.extension().u8string();
    if (lowerName(std::string(ext.begin(), ext.end())) == ".chk") {
        std::ifstream in(from, std::ios::binary);
        chk.assign(std::istreambuf_iterator<char>(in), {});
        if (!in.is_open() || in.bad()) return error = "Could not read the file", false;
    } else if (!readMapChk(from, chk, error) || !readMapFiles(from, others, error)) {
        return false;
    }
    uint16_t w = 0, h = 0;
    if (!readDimensions(Chk::parse(chk), w, h) || !w || !h) return error = "This file is not a map", false;
    if (Chk to = Chk::parse(chk); campaign >= 0 && !campaignIsBroodWar(campaign) && missionMapFit(files.game(), to) == MissionMapFit::Converts) {
        if (!missionMapConvert(to, error)) return false;
        chk = to.serialize();
    }
    const std::string place = campaignPlace(files, map, language), folder = place.substr(0, place.size() - std::string(kScenario).size());
    const std::string plain = map.substr(0, map.size() - std::string(kScenario).size());
    const bool one = place != map && language != kEnglishFirst && language != kAllLanguages;
    std::vector<std::string> keep;
    if (one && !files.has(map) && !files.has(kEnglish + map)) return error = "First set this file for all languages: " + map, false;
    // (a sound with a name of the game's would play in the game's map of the other languages)
    for (const ArchiveFile& f : others)
        if (const std::string n = plain + "\\" + f.name; one && campaignSoundFits(f.name) && !files.has(n) && (files.game().hasFile(languageFile("enUS", n)) || files.game().hasFile(n)))
            return error = "First set this file for all languages: " + n, false;
    for (const ArchiveFile& f : others) {
        if (!campaignSoundFits(f.name)) {
            left += isSound(f.name) || anySound(f.name);
            continue;
        }
        if (!files.write(folder + "\\" + f.name, f.data, error)) return false;
        keep.push_back(lowerName(folder + "\\" + f.name)), ++sounds;
    }
    if (language == kEnglishFirst ? !files.write(place, chk, error) : !languageWrite(files, {{map, chk}}, language, error)) return false;
    return mapOfLanguage(files, map, place, language) || dropSounds(files, folder, keep, error);
}

bool campaignPackMap(const GameData& game, const ModFolderFiles& files, const std::string& map, const fs::path& folder, fs::path& out, std::string& error, const std::string& language) {
    Bytes b;
    bool mod = false;
    if (!campaignRead(game, files, map, b, mod, error, language)) return false;
    const Chk chk = Chk::parse(b);
    const std::string from = map.substr(0, map.size() - std::string(kScenario).size());
    const StringTable strings = StringTable::read(chk);
    std::vector<ArchiveFile> sounds;
    std::set<std::string> seen;
    for (uint32_t i = 1; i <= strings.size(); ++i) {
        const std::string name = strings.get(i);
        Bytes sound;
        std::string none;
        if (campaignSoundFits(name) && seen.insert(lowerName(name)).second && campaignRead(game, files, from + "\\" + name, sound, mod, none, language)) sounds.push_back({name, std::move(sound)});
    }
    const Section* ver = chk.find("VER ");
    std::error_code ec;
    fs::create_directories(folder, ec);
    out = folder / (lowerName(from).substr(lowerName(from).find_last_of('\\') + 1) + (ver && ver->data.size() >= 2 && readU16(ver->data, 0) > 63 ? ".scx" : ".scm"));
    return writeMap(out, b, sounds, error);
}

bool campaignConvertMap(const ModFolderFiles& files, const std::string& map, std::string& error, const std::string& language) {
    LanguageChange to;
    return convertedMap(files, map, language, to, error) && (language == kEnglishFirst ? files.write(to.name, *to.bytes, error) : languageWrite(files, {{map, to.bytes}}, language, error));
}

bool campaignResetMap(const ModFolderFiles& files, const std::string& map, std::string& error, const std::string& language) {
    const std::string place = campaignPlace(files, map, language), folder = place.substr(0, place.size() - std::string(kScenario).size());
    return languageWrite(files, {{map, std::nullopt}}, language, error) && dropSounds(files, folder, {}, error);
}

bool campaignMapPath(const fs::path& path) {
    const auto low = [](const fs::path& p) {
        const std::u8string s = p.filename().u8string();
        return lowerName(std::string(s.begin(), s.end()));
    };
    return low(path) == "scenario.chk" && low(path.parent_path()) == "staredit" && path.parent_path().parent_path().has_filename();
}

bool campaignSaveSounds(const fs::path& path, const std::vector<ArchiveFile>& files, std::string& error) {
    const GameData none;
    const ModFolderFiles folder(none, path.parent_path().parent_path());
    for (const ArchiveFile& f : files) {
        if (!campaignSoundFits(f.name)) continue;
        const fs::path to = folder.file(f.name);
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(f.data.data()), std::streamsize(f.data.size()));
        out.flush();
        if (!out) return error = "cannot write " + f.name, false;
    }
    return true;
}

std::vector<std::string> storyPages(const Bytes& file) {
    const MissionStory s(file);
    std::vector<std::string> out;
    for (size_t k = 0; k < s.pages(); ++k) out.push_back(s.text(k));
    return out;
}

bool storySetPage(Bytes& file, size_t page, const std::string& text, std::string* why) {
    MissionStory s(file);
    std::string error;
    const bool ok = s.setText(page, text, error) && (file = s.bytes(), true);
    if (why) *why = error;
    return ok;
}

namespace {

// The last change of a story text that was made here: .stardraft\old\story\<text>.txt has a line for each file that it wrote or took out,
// with what the file was before and after (a number of its bytes; "-": the mod had no such file). So Previous version takes back all of it.
struct StoryChange {
    std::string place, before, after;
};
std::string stampOf(const ModFolderFiles& files, const std::string& place) {
    Bytes b;
    bool mod = false;
    std::string error;
    if (!files.has(place)) return "-";
    if (!files.read(place, b, mod, error)) return "?";
    uint64_t h = 14695981039346656037u;
    for (const uint8_t c : b) h = (h ^ c) * 1099511628211u;
    return std::to_string(h) + "." + std::to_string(b.size());
}
fs::path changeFile(const ModFolderFiles& files, const std::string& name, const std::string& language) {
    std::string n = lowerName(name);
    if (n.ends_with(".txt")) n.resize(n.size() - 4);
    if (n.ends_with("_hd")) n.resize(n.size() - 3);
    for (char& c : n)
        if (c == '\\' || c == '/') c = '_';
    if (language != kEnglishFirst && language != kAllLanguages) n += "." + lowerName(language);
    n += ".txt";
    return files.folder() / ".stardraft" / "old" / "story" / fs::path(std::u8string(n.begin(), n.end()));
}
void saveChange(const ModFolderFiles& files, const std::string& name, const std::string& language, const std::vector<StoryChange>& change) {
    const fs::path p = changeFile(files, name, language);
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    for (const StoryChange& c : change) out << c.before << '\t' << c.after << '\t' << c.place << '\n';
}
// Empty when a file of it is not as the change left it.
std::vector<StoryChange> lastChange(const ModFolderFiles& files, const std::string& name, const std::string& language) {
    std::vector<StoryChange> out;
    std::ifstream in(changeFile(files, name, language), std::ios::binary);
    for (std::string l; std::getline(in, l);) {
        const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
        if (b == std::string::npos || out.size() > 64) return {};
        out.push_back({l.substr(b + 1), l.substr(0, a), l.substr(a + 1, b - a - 1)});
    }
    for (const StoryChange& c : out)
        if (c.after == "?" || c.before == c.after || stampOf(files, c.place) != c.after || (c.before != "-" && !files.hasOld(c.place))) return {};
    return out;
}
// The mod's file that shows for the text `name` is newer than the record of the last change (the Files page or another program changed it).
bool changedSince(const ModFolderFiles& files, const std::string& record, const std::string& name, const std::string& language) {
    std::error_code ec;
    const auto at = fs::last_write_time(changeFile(files, record, language), ec);
    if (ec) return false;
    for (const std::string& n : {name, hdName(name)}) {
        const std::string place = languagePlace(files, n, language).name;
        if (place.empty()) continue;
        if (const auto t = fs::last_write_time(files.file(place), ec); !ec && t > at) return true;
    }
    return false;
}
// `change` is one of the text `name`: of the file that a player of `language` has, or it took a file of the text out (another one shows since then),
// or all files of the text.
bool changedLast(const ModFolderFiles& files, const std::vector<StoryChange>& change, const std::string& name, const std::string& language) {
    const std::string n = lowerName(name), sd = n.ends_with("_hd.txt") ? n.substr(0, n.size() - 7) + ".txt" : n;
    const std::string now = lowerName(campaignPlace(files, name, language)), english = lowerName(languageFile("enUS", name));
    if (std::any_of(change.begin(), change.end(), [&](const StoryChange& c) { return lowerName(c.place) == now || (c.after == "-" && !changedSince(files, name, name, language) && (lowerName(c.place) == n || lowerName(c.place) == english)); })) return true;
    return !change.empty() && std::all_of(change.begin(), change.end(), [](const StoryChange& c) { return c.after == "-"; }) && !inMod(files, sd, language) && !inMod(files, hdName(sd), language);
}
// The last change took the mission's own text `own` out, and `texts`, which shows since then, has no later one.
bool resetLast(const ModFolderFiles& files, const std::string& own, const std::string& texts, const std::string& language) {
    std::error_code ec, none;
    const auto at = fs::last_write_time(changeFile(files, own, language), ec), later = fs::last_write_time(changeFile(files, texts, language), none);
    return !ec && (none || at > later) && !changedSince(files, own, texts, language) && changedLast(files, lastChange(files, own, language), own, language);
}
// The files as they were before `change`: all, or none.
bool takeBack(const ModFolderFiles& files, const std::vector<StoryChange>& change, std::string& error) {
    const auto to = [&](const std::string& place, const std::string& stamp, std::string& e) { return stamp == "-" ? files.reset(place, e) : files.restore(place, e); };
    for (size_t k = 0; k < change.size(); ++k) {
        if (to(change[k].place, change[k].before, error)) continue;
        std::string none;
        while (k-- > 0) to(change[k].place, change[k].after, none);
        return false;
    }
    return true;
}
// Writes all files or none, in the places for `language`.
bool writeStories(const ModFolderFiles& files, const std::string& name, const std::vector<LanguageChange>& changes, const std::string& language, std::string& error) {
    std::vector<StoryChange> done;
    std::vector<LanguageChange> writes;
    if (!languageChanges(files, changes, language, writes, error)) return false;
    for (const LanguageChange& w : writes) {
        const std::string before = stampOf(files, w.name);
        if (!(w.bytes ? files.write(w.name, *w.bytes, error) : files.reset(w.name, error))) {
            std::string none;
            std::reverse(done.begin(), done.end());
            return takeBack(files, done, none), false;
        }
        if (const std::string after = stampOf(files, w.name); after != before) done.push_back({w.name, before, after});
    }
    if (!done.empty()) saveChange(files, name, language, done);
    return true;
}
bool storyOld(const ModFolderFiles& files, const std::string& name, const std::string& language) {
    return files.hasOld(campaignPlace(files, name, language)) || changedLast(files, lastChange(files, name, language), name, language);
}

}  // namespace

std::vector<CampaignStory> campaignStories(const GameData& game, const ModFolderFiles& files, const std::string& texts, const std::string& language) {
    std::vector<CampaignStory> out;
    if (texts.empty()) return out;  // (a mission that only the mod has, with no text beside its map)
    const bool sdOnly = onlySd(files, texts, language);
    for (const std::string& n : {hdName(texts), texts}) {
        CampaignStory s;
        std::string error;
        if ((sdOnly && n != texts) || !campaignRead(game, files, n, s.bytes, s.mod, error, language)) continue;
        const LanguagePlace at = languagePlace(files, n, language);
        s.name = n, s.old = storyOld(files, n, language), s.language = language, s.place = at.name, s.own = at.who == LanguagePlace::Who::Own;
        if (Bytes hd; sdOnly && campaignReadGame(game, hdName(texts), hd, error, language)) s.alsoHd = hdName(texts);
        out.push_back(std::move(s));
    }
    // (a mission that only the mod has, with no text yet: an empty page to start with)
    if (out.empty() && lowerName(texts).ends_with("\\rez\\pre_mission.txt")) {
        const std::string page = "</FONTCOLOR glue\\palta\\tfont.pcx>\r\n</DISPLAYTIME 5000>\r\n</FADESPEED 100>\r\n</SCREENLOWERLEFT>\r\n\r\n</PAGE>\r\n";
        CampaignStory s;
        s.name = texts, s.language = language, s.bytes.assign(page.begin(), page.end()), s.none = true, s.old = storyOld(files, texts, language);
        out.push_back(std::move(s));
    }
    return out;
}
bool campaignStoryFresh(const ModFolderFiles& files, const CampaignStory& s, std::string& error) {
    Bytes b;
    bool mod = false;
    if (languagePlace(files, s.name, s.language).name == s.place && (s.place.empty() || (files.read(s.place, b, mod, error) && b == s.bytes))) return true;
    if (error.empty()) error = "Another program changed the file. Try again when the page shows it.";
    return false;
}
bool campaignSetStory(const ModFolderFiles& files, CampaignStory& s, const Bytes& bytes, std::string& error) {
    if (!campaignStoryFresh(files, s, error)) return false;
    // (the game's HD text would show in its place: the file for HD becomes the mod's too)
    std::vector<LanguageChange> all{{s.name, bytes}};
    if (!s.alsoHd.empty()) all.push_back({s.alsoHd, bytes});
    if (!writeStories(files, s.name, all, s.language, error)) return false;
    const LanguagePlace at = languagePlace(files, s.name, s.language);
    s.place = at.name, s.own = at.who == LanguagePlace::Who::Own, s.old = storyOld(files, s.name, s.language);
    s.before.clear();
    return s.bytes = bytes, s.none = false, s.mod = true;
}
bool campaignRename(const GameData& game, const ModFolderFiles& files, const CampaignMission& m, const std::string& typed, std::string& error, const std::string& language) {
    const std::string name = trimmed(typed);
    if (name.empty()) return error = "Type a name", false;
    if (m.kind == CampaignMission::Kind::Epilogue) return error = "An epilogue has no name", false;  // (its first line is its story)
    const auto split = [](const std::string& page) {  // the name in the first line, its quotation marks, and what comes after it
        std::string line = page.substr(0, page.find('\n')), mark;
        const std::string rest = page.substr(line.size());
        if (line.size() > 1 && line.front() == '"' && line.back() == '"') line = line.substr(1, line.size() - 2), mark = "\"";
        return std::array<std::string, 3>{line, mark, rest};
    };
    std::vector<LanguageChange> all;
    for (const CampaignStory& s : campaignStories(game, files, m.texts, language)) {
        const std::vector<std::string> pages = storyPages(s.bytes);
        // (the file for HD gives the mission its name; the one for SD can have other pages)
        size_t at = pages.size();
        while (at-- > 0)
            if (all.empty() || split(pages[at])[0] == m.name) break;
        if (!pages.empty() && at >= pages.size()) continue;
        if (pages.empty()) at = 0;
        const auto [was, mark, rest] = split(pages.empty() ? std::string() : pages[at]);
        Bytes bytes = s.bytes;
        if (!storySetPage(bytes, at, mark + name + mark + rest, &error)) return false;
        all.push_back({s.name, bytes});
        if (!s.alsoHd.empty()) all.push_back({s.alsoHd, bytes});
    }
    if (all.empty()) return error = "The mission has no text", false;
    if (!writeStories(files, m.texts, all, language, error)) return false;
    const int number = m.menuText;
    if (!number || m.kind == CampaignMission::Kind::Cinematic) return true;
    if (language != kEnglishFirst && language != kAllLanguages) return true;  // (the menu's names are the ones for all players)
    // (a name in the menu can have more than the mission's: "Mission 3: ...")
    std::string menu = campaignMenuText(game, files, number);
    const size_t part = m.name.empty() ? menu.npos : lowerName(menu).find(lowerName(m.name));
    if (part != menu.npos) return campaignSetMenuText(files, number, menu.replace(part, m.name.size(), name), error);
    const size_t mark = std::min(menu.find(". "), menu.find(": "));  // (another name than the intro's: what is before it stays)
    return campaignSetMenuText(files, number, mark < 12 ? menu.substr(0, mark + 2) + name : name, error);
}
bool campaignStoryBack(const ModFolderFiles& files, const CampaignStory& s, std::string& error) {
    if (!campaignStoryFresh(files, s, error)) return false;
    const std::string& name = s.before.empty() ? s.name : s.before;
    std::vector<StoryChange> change = lastChange(files, name, s.language);
    if (!changedLast(files, change, name, s.language)) return languageRestore(files, name, s.language, error);  // (a version from before, or from the Files page)
    // (no language's file without the plain one: players of the others would get it)
    for (const std::string& n : {name, hdName(name)}) {
        const auto of = [&](const std::string& place) { return std::find_if(change.begin(), change.end(), [&](const StoryChange& c) { return lowerName(c.place) == lowerName(place); }); };
        const auto after = [&](const std::string& place) { const auto it = of(place); return it == change.end() ? files.has(place) : it->before != "-"; };
        if (s.language == kEnglishFirst || after(n)) continue;
        // (with the English one alone it is right: that one is for all players)
        std::vector<std::string> owns;
        for (const std::string& l : modLanguages(files))
            if (after(languageFile(l, n))) owns.push_back(languageFile(l, n));
        if (owns.size() == 1 && owns[0] == kEnglish + n && s.language != kAllLanguages) continue;
        for (const std::string& own : owns)
            if (of(n) != change.end() || of(own) != change.end())
                return error = s.language == kAllLanguages ? "First reset this file for each language: " + n : "First set this file for all languages: " + n, false;
    }
    if (!takeBack(files, change, error)) return false;
    for (StoryChange& c : change) std::swap(c.before, c.after);  // (and the next call makes the change again)
    return saveChange(files, name, s.language, change), true;
}

namespace {

std::string ddsName(const std::string& value) {
    const std::string n = lowerName(value);
    return n.ends_with(".pcx") ? n.substr(0, n.size() - 4) + ".dds" : n;
}
// (a name that a folder on each system can have)
std::string safeStem(const std::string& stem) {
    std::string s;
    for (char c : lowerName(stem)) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (ok) s += c;
        else if (!s.empty() && s.back() != '_') s += '_';
        if (s.size() >= 32) break;
    }
    while (!s.empty() && s.back() == '_') s.pop_back();
    return s.empty() ? "page" : s;
}
std::string freeName(const GameData& game, const ModFolderFiles& files, const std::string& folder, const std::string& stem, const std::string& extension) {
    for (int k = 1;; ++k) {
        const std::string n = folder + safeStem(stem) + (k > 1 ? "_" + std::to_string(k) : "");
        const auto taken = [&](const std::string& name) {
            const auto all = modLanguages(files);
            return files.has(name) || game.hasFile(name) || std::any_of(all.begin(), all.end(), [&](const std::string& l) { return files.has(languageFile(l, name)); });
        };
        if (!taken(n + extension) && !taken("HD2\\" + n + extension) && !taken("SD\\" + n + extension)) return n;
    }
}

}  // namespace

bool storyFile(const GameData& game, const ModFolderFiles& files, const std::string& value, bool sd, StoryFile& out, const std::string& language) {
    const std::string n = ddsName(value);
    const std::vector<std::string> scales = sd ? std::vector<std::string>{"SD\\", "HD2\\", ""} : std::vector<std::string>{"HD2\\", "", "SD\\"};
    for (const std::string& s : scales)
        if (const std::string place = languagePlace(files, s + n, language).name; !place.empty()) return out = {place, true}, true;
    for (const std::string& s : scales)
        for (const std::string& from : {languageFile("enUS", s + n), s + n})
            if (game.hasFile(from)) return out = {from, false}, true;
    return false;
}
ArtPicture storyView(const ArtPicture& p, int width) {
    const int height = width * 3 / 4;
    ArtPicture out = ArtPicture::blank(width, height);
    for (size_t i = 3; i < out.rgba.size(); i += 4) out.rgba[i] = 255;
    if (p.empty()) return out;
    const int w = std::min(p.width, std::max(1, int(int64_t(p.height) * 4 / 3))), x0 = (p.width - w) / 2;
    ArtPicture part = ArtPicture::blank(w, p.height);
    for (int y = 0; y < p.height; ++y) std::copy_n(p.at(x0, y), size_t(w) * 4, part.at(0, y));
    const int to = std::min(width, std::max(1, int(int64_t(w) * height / p.height)));
    part = resizedPicture(part, to, height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < to; ++x)
            for (int c = 0; c < 3; ++c) out.at((width - to) / 2 + x, y)[c] = uint8_t(part.at(x, y)[c] * part.at(x, y)[3] / 255);
    return out;
}
bool storyFontColor(const Bytes& pcx, uint32_t& rgb) {
    if (pcx.size() < 128 + 769 || pcx[0] != 10 || pcx[pcx.size() - 769] != 12) return false;
    // (the first line is one byte of color for each pixel, in runs; the second pixel is the face)
    size_t at = 128, x = 0;
    uint8_t c = 0;
    while (x < 2 && at < pcx.size() - 769) {
        size_t n = 1;
        if (pcx[at] >= 0xC0) n = pcx[at++] & 0x3F;
        c = pcx[at++], x += n;
    }
    const size_t p = pcx.size() - 768 + size_t(c) * 3;
    return rgb = uint32_t(pcx[p]) << 16 | uint32_t(pcx[p + 1]) << 8 | pcx[p + 2], x >= 2;
}
bool storyPlace(const GameData& game, const ModFolderFiles& files, const std::string& command, UiRect& out, const std::string& language) {
    static const std::pair<const char*, UiRect> kPlaces[] = {
        {"SCREENLEFT", {60, 0, 520, 480}}, {"SCREENRIGHT", {60, 0, 520, 480}},      {"SCREENTOP", {0, 60, 640, 220}}, {"SCREENBOTTOM", {0, 200, 640, 220}},
        {"SCREENCENTER", {60, 60, 520, 360}}, {"SCREENLOWERLEFT", {10, 240, 520, 220}}, {"", {}}, {"TEXTBOX", {100, 400, 440, 75}}};
    int id = 0;
    for (const auto& [name, rect] : kPlaces) {
        ++id;
        if (command.empty() || command != name) continue;
        out = rect;  // (the game's own, for a file that cannot be read)
        Bytes b;
        bool mod = false;
        std::string error;
        UiScreen screen;
        if (!campaignRead(game, files, "rez\\credits.ui.json", b, mod, error, language) || !UiScreenFile().read(b, screen, error)) return true;
        for (const UiControl& c : screen.controls)
            if (c.id == id && c.rect.w > 0 && c.rect.h > 0) out = c.rect;
        return true;
    }
    return false;
}
StoryChoices storyChoices(const ModFolderFiles& files, const std::vector<std::string>& gameNames, const std::vector<CampaignMission>& missions) {
    StoryChoices out;
    const auto put = [](std::vector<StoryChoices::Item>& to, const std::string& value, bool mod) {
        for (StoryChoices::Item& i : to)
            if (lowerName(i.value) == lowerName(value)) return void(i.mod |= mod);
        to.push_back({value, mod});
    };
    // The game's: a picture's folder is glue\pal, a race's letter, a letter of the campaign, and x for Brood War.
    put(out.pictures, MissionStory::kBlack, false);
    std::vector<std::string> names;
    for (const std::string& n : gameNames)
        if (const std::string l = lowerName(n); l.starts_with("glue\\pal") || l.starts_with("interstitials\\")) names.push_back(l);
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        if (n.starts_with("interstitials\\")) {
            if (n.ends_with(".webm")) put(out.videos, n, false);
            if (n.ends_with(".wav")) put(out.sounds, n, false);
            continue;
        }
        const size_t end = n.find('\\', 8);
        if (end == std::string::npos || end < 10 || end > 11 || std::string_view("tzp").find(n[8]) == std::string_view::npos || std::string_view("abc").find(n[9]) == std::string_view::npos || (end == 11 && n[10] != 'x')) continue;
        if (n.substr(end) == "\\tfont.pcx") put(out.fonts, n, false);
        else if (n.ends_with(".dds") && n.substr(end) != "\\blank.dds") put(out.pictures, n.substr(0, n.size() - 4) + ".pcx", false);
    }
    // The mod's: what its story texts have, and all in the folders of these files.
    std::set<std::string> folders{"glue\\screens", "interstitials", "interstitials\\sounds"};
    for (const CampaignMission& m : missions)
        for (const CampaignStory& s : m.stories) {
            const MissionStory story(s.bytes);
            for (size_t p = 0; p < story.pages(); ++p)
                for (const StoryPart part : {StoryPart::Picture, StoryPart::Font, StoryPart::Sound}) {
                    const StorySetting v = story.setting(p, part);
                    if (!v.own || v.value.empty()) continue;
                    const std::string n = part == StoryPart::Picture ? ddsName(v.value) : lowerName(v.value);
                    StoryFile f;
                    if (n.find('\\') == std::string::npos || !(files.has(n) || files.has("SD\\" + n) || files.has("HD2\\" + n))) continue;
                    if (!n.starts_with("glue\\pal")) folders.insert(n.substr(0, n.find_last_of('\\')));
                    if (part == StoryPart::Font) put(out.fonts, v.value, true);
                    else put(part == StoryPart::Sound ? out.sounds : v.name == "BACKGROUND" ? out.pictures : out.videos, v.value, true);
                }
        }
    for (const std::string& folder : folders)
        for (const char* scale : {"", "HD2\\", "SD\\"}) {
            std::error_code ec;
            const fs::path at = files.file(scale + folder);
            std::vector<std::string> own;
            for (fs::directory_iterator it(at, ec), end; !at.empty() && !ec && it != end; it.increment(ec)) {
                std::error_code e;
                const std::u8string n = it->path().filename().u8string();
                if (it->is_regular_file(e)) own.push_back(folder + "\\" + std::string(n.begin(), n.end()));
            }
            std::sort(own.begin(), own.end());
            for (const std::string& n : own) {
                const std::string l = lowerName(n);
                if (n.find_first_of("<>") != std::string::npos || std::any_of(n.begin(), n.end(), [](unsigned char c) { return c < 32 || c > 126; })) continue;
                if (l.ends_with(".dds")) put(out.pictures, n.substr(0, n.size() - 4) + ".pcx", true);
                if (l.ends_with("tfont.pcx")) put(out.fonts, n, true);
                if (l.ends_with(".webm")) put(out.videos, n, true);
                if (l.ends_with(".wav")) put(out.sounds, n, true);
            }
        }
    return out;
}
bool storyAddPicture(const GameData& game, const ModFolderFiles& files, const std::string& stem, const ArtPicture& picture, std::string& value, std::string& error) {
    if (picture.empty()) return error = "StarDraft cannot show this file", false;
    // HD: 1920 high as the game's own of 4:3, which is also the least width; black at the sides of a narrower one. HD2: half of it. SD: 640 x 480.
    constexpr int kHigh = 1920;
    const int own = std::max(4, int(std::lround(double(picture.width) * kHigh / picture.height / 8)) * 8), width = std::clamp(own, kHigh * 4 / 3, kHigh * 3);
    if (own > width) return error = "The picture is too wide", false;
    ArtPicture hd = resizedPicture(picture, own, kHigh), wide = ArtPicture::blank(width, kHigh);
    for (size_t i = 3; i < wide.rgba.size(); i += 4) wide.rgba[i] = 255;
    for (int y = 0; y < kHigh; ++y)
        for (int x = 0; x < own; ++x)
            for (int c = 0; c < 3; ++c) wide.at((width - own) / 2 + x, y)[c] = uint8_t(hd.at(x, y)[c] * hd.at(x, y)[3] / 255);
    const ArtPicture sd = storyView(wide, 640);
    const std::string name = freeName(game, files, "glue\\screens\\", stem, ".dds");
    // (SD: the plain pixels of the game's own SD pictures)
    Bytes was, small;
    std::string none;
    game.readFileOffThread("SD\\glue\\palpa\\blank.dds", was, none);
    if (!pictureAsFile("a.dds", was, sd, small)) return error = "The picture cannot go into this file", false;
    if (!files.write(name + ".dds", encodeDds(wide, false, false, false), error) ||
        !files.write("HD2\\" + name + ".dds", encodeDds(resizedPicture(wide, width / 2, kHigh / 2), false, false, false), error) || !files.write("SD\\" + name + ".dds", small, error))
        return false;
    return value = name + ".pcx", true;
}
bool storyAddFile(const GameData& game, const ModFolderFiles& files, const std::string& stem, const std::string& extension, const Bytes& bytes, std::string& value, std::string& error) {
    const std::string name = freeName(game, files, extension == ".wav" ? "interstitials\\sounds\\" : "interstitials\\", stem, extension) + extension;
    return files.write(name, bytes, error) && (value = name, true);
}

bool campaignSetPage(const GameData& game, const ModFolderFiles& files, const std::string& texts, size_t page, const std::string& text, std::string& error, const std::string& language) {
    if (!MissionStory::textFits(text, error)) return false;
    Bytes hd, sd;
    bool mod = false;
    std::string none;
    const bool hasHd = campaignRead(game, files, hdName(texts), hd, mod, none, language), sdOnly = onlySd(files, texts, language);
    if (!campaignRead(game, files, texts, sd, mod, error, language)) return false;
    if (sdOnly && hasHd)  // (the game's HD text would show in its place: the file for HD becomes the mod's too)
        return storySetPage(sd, page, text, &error) && writeStories(files, texts, {{texts, sd}, {hdName(texts), sd}}, language, error);
    if (!hasHd) return storySetPage(sd, page, text, &error) && writeStories(files, texts, {{texts, sd}}, language, error);
    const std::vector<std::string> hdNow = storyPages(hd), sdNow = storyPages(sd);
    // (by the game's own texts: one that the user made much longer or shorter would move the pages after it)
    std::vector<std::string> hdText = storyPages(hd), sdText = storyPages(sd);
    if (Bytes h, s; campaignReadGame(game, hdName(texts), h, none, language) && campaignReadGame(game, texts, s, none, language))
        if (auto a = storyPages(h), b = storyPages(s); a.size() == hdText.size() && b.size() == sdText.size()) hdText = std::move(a), sdText = std::move(b);
    const std::vector<size_t> of = sdPages(hdText, sdText);
    if (!storySetPage(hd, page, text, &error)) return false;
    // The page of the SD file: the text of all HD pages that it holds.
    const auto join = [&](const std::vector<std::string>& pages) {
        std::string joined;
        for (size_t k = 0; k < pages.size() && k < of.size(); ++k) {
            if (of[k] != of[page] || pages[k].empty()) continue;
            if (!joined.empty()) joined += std::string_view(".!?\"").find(joined.back()) != std::string_view::npos ? "\n\n" : " ";  // (a page can end in a sentence)
            joined += pages[k];
        }
        return joined;
    };
    const auto words = [](const std::string& t) {
        std::string w;
        for (unsigned char c : t)
            if (std::isalnum(c) || c >= 0x80) w += char(c);
        return w;
    };
    // Only when it has their words now: the user can have given it a text of its own, and a new page for HD is in no page for SD.
    const bool both = page < of.size() && of[page] < sdNow.size() && words(join(hdNow)) == words(sdNow[of[page]]) && (!hdNow[page].empty() || sdNow[of[page]].empty());
    if (!both) return writeStories(files, texts, {{hdName(texts), hd}}, language, error);
    return storySetPage(sd, of[page], join(storyPages(hd)), &error) && writeStories(files, texts, {{texts, sd}, {hdName(texts), hd}}, language, error);
}

bool campaignResetTexts(const ModFolderFiles& files, const std::string& texts, std::string& error, const std::string& language) {
    return writeStories(files, texts, {{hdName(texts), std::nullopt}, {texts, std::nullopt}}, language, error);
}

}  // namespace stardraft
