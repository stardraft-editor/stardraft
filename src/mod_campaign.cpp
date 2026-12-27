#include "stardraft/mod_campaign.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

#include "byteio.h"
#include "stardraft/game_data.h"
#include "stardraft/terrain.h"
#include "tbl.h"
#include "utf8.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

constexpr const char* kEnglish = "locales\\enUS\\Assets\\";
constexpr const char* kScenario = "\\staredit\\scenario.chk";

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

// Where the pages' texts are in a file: the lines between a page's last tag and its </PAGE>, with no empty lines around them.
struct Span {
    size_t from, to;
};
std::vector<Span> pageSpans(const Bytes& b) {
    std::vector<Span> out;
    size_t after = 0;  // the end of the last tag's line
    for (size_t p = 0; p < b.size();) {
        const size_t e = size_t(std::find(b.begin() + long(p), b.end(), '\n') - b.begin()), next = std::min(b.size(), e + 1);
        size_t q = p;
        while (q < e && (b[q] == ' ' || b[q] == '\t')) ++q;
        if (q + 1 < e && b[q] == '<' && b[q + 1] == '/') {
            if (lowerName(std::string(b.begin() + long(q + 2), b.begin() + long(std::min(e, q + 6)))) == "page") {
                Span s{after, p};
                const auto blank = [&](size_t at) { return b[at] == '\r' || b[at] == '\n' || b[at] == ' ' || b[at] == '\t'; };
                while (s.to > s.from && blank(s.to - 1)) --s.to;
                while (s.from < s.to && blank(s.from)) ++s.from;
                out.push_back(s);
            }
            after = next;
        }
        p = next;
    }
    return out;
}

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

// The mod has its own text for SD and none for HD (a mod that was made for 1.16.1): that one is the mission's text.
bool onlySd(const ModFolderFiles& files, const std::string& texts) { return files.has(campaignPlace(files, texts)) && !files.has(campaignPlace(files, hdName(texts))); }

}  // namespace

const char* campaignTitle(int campaign) {
    static const char* const kTitles[] = {"Terran", "Zerg", "Protoss", "Brood War: Protoss", "Brood War: Terran", "Brood War: Zerg"};
    return campaign >= 0 && campaign < int(std::size(kTitles)) ? kTitles[campaign] : "";
}

std::string campaignPlace(const ModFolderFiles& files, const std::string& name) {
    const std::string own = kEnglish + name;
    return files.has(own) ? own : name;
}

bool campaignRead(const GameData& game, const ModFolderFiles& files, const std::string& name, Bytes& out, bool& mod, std::string& error) {
    const std::string place = campaignPlace(files, name);
    if (files.has(place)) return files.read(place, out, mod, error);
    mod = false;
    return campaignReadGame(game, name, out, error);
}
bool campaignReadGame(const GameData& game, const std::string& name, Bytes& out, std::string& error) {
    for (const char* from : {kEnglish, "SD\\", ""})
        if (game.readFileOffThread(from + name, out, error)) return true;
    return false;
}

std::vector<CampaignMission> campaignMissions(const GameData& game, const ModFolderFiles& files) {
    std::vector<CampaignMission> out;
    Bytes dat, tbl;
    bool mod = false;
    std::string error;
    // (the mod's own order and folders, but for a mapdata.dat in the extended format: then the game's order)
    if (!files.read("arr\\mapdata.dat", dat, mod, error) || dat.size() != kMapdataSize)
        if (!game.readFileOffThread("arr\\mapdata.dat", dat, error)) dat.clear();
    const std::vector<std::string> folders = files.strings("arr\\mapdata.tbl");
    std::string last;
    const auto texts = [&](CampaignMission& m) {
        const bool sdOnly = onlySd(files, m.texts);
        for (const std::string& n : {hdName(m.texts), m.texts}) {
            if (sdOnly && n != m.texts) continue;
            Bytes b;
            if (!campaignRead(game, files, n, b, mod, error)) continue;
            m.modTexts |= mod;
            if (!m.pages.empty()) continue;
            m.pages = storyPages(b);
            if (mod && !campaignReadGame(game, n, b, error)) continue;
            const std::vector<std::string> own = storyPages(b);
            for (size_t k = 0; own.size() == m.pages.size() && k < own.size(); ++k)
                if (own[k].empty()) m.silent.push_back(int(k));
        }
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
        m.campaign = s.campaign, m.number = s.number;
        if (m.number.empty()) m.kind = i ? CampaignMission::Kind::Bonus : CampaignMission::Kind::Tutorial;
        const size_t n = dat.size() == kMapdataSize ? readU32(dat, (i + 1) * 4) : 0;
        m.map = (n && n <= folders.size() && !folders[n - 1].empty() ? folders[n - 1] : std::string("campaign\\") + s.folder) + kScenario;
        m.modMap = files.has(campaignPlace(files, m.map));
        m.texts = std::string("rez\\est") + s.texts + ".txt";
        texts(m);
        out.push_back(std::move(m));
    }
    epilogue(5, "rez\\epilogx.txt");
    return out;
}

bool campaignSoundFits(const std::string& name) {
    const GameData none;
    return isSound(name) && !ModFolderFiles(none, ".").file(name).empty();
}

bool campaignReplaceMap(const ModFolderFiles& files, const std::string& map, const fs::path& from, int& sounds, int& left, std::string& error) {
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
    const std::string place = campaignPlace(files, map), folder = place.substr(0, place.size() - std::string(kScenario).size());
    std::vector<std::string> keep;
    for (const ArchiveFile& f : others) {
        if (!campaignSoundFits(f.name)) {
            left += isSound(f.name) || anySound(f.name);
            continue;
        }
        if (!files.write(folder + "\\" + f.name, f.data, error)) return false;
        keep.push_back(lowerName(folder + "\\" + f.name)), ++sounds;
    }
    return files.write(place, chk, error) && dropSounds(files, folder, keep, error);
}

bool campaignResetMap(const ModFolderFiles& files, const std::string& map, std::string& error) {
    const std::string place = campaignPlace(files, map), folder = place.substr(0, place.size() - std::string(kScenario).size());
    return files.reset(place, error) && dropSounds(files, folder, {}, error);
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
    std::vector<std::string> out;
    for (const Span& s : pageSpans(file)) {
        std::string t(file.begin() + long(s.from), file.begin() + long(s.to));
        std::erase(t, '\r');
        out.push_back(std::move(t));
    }
    return out;
}

bool storySetPage(Bytes& file, size_t page, const std::string& text) {
    const std::vector<Span> spans = pageSpans(file);
    if (page >= spans.size()) return false;
    const auto [from, to] = spans[page];
    const bool crlf = std::find(file.begin(), file.end(), '\r') != file.end();
    std::string t;
    for (char c : text) {
        if (c == '\r') continue;
        if (c == '\n' && crlf) t += '\r';
        t += c;
    }
    if (from == to && !t.empty()) t += crlf ? "\r\n" : "\n";  // (an empty page: </PAGE> stays on a line of its own)
    file.erase(file.begin() + long(from), file.begin() + long(to));
    file.insert(file.begin() + long(from), t.begin(), t.end());
    return true;
}

bool campaignSetPage(const GameData& game, const ModFolderFiles& files, const std::string& texts, size_t page, const std::string& text, std::string& error) {
    if (!validUtf8(text)) return error = "The text is not UTF-8", false;
    for (size_t p = 0; p != std::string::npos; p = text.find('\n', p)) {
        p = text.find_first_not_of(" \t\r\n", p);
        if (p == std::string::npos) break;
        if (text.compare(p, 2, "</") == 0) return error = "A line cannot start with </", false;
    }
    Bytes hd, sd;
    bool mod = false;
    std::string none;
    const bool hasHd = campaignRead(game, files, hdName(texts), hd, mod, none), sdOnly = onlySd(files, texts);
    if (!campaignRead(game, files, texts, sd, mod, error)) return false;
    if (sdOnly && hasHd)  // (the game's HD text would show in its place: the file for HD becomes the mod's too)
        return storySetPage(sd, page, text) ? files.write(campaignPlace(files, hdName(texts)), sd, error) && files.write(campaignPlace(files, texts), sd, error) : (error = "The text has no such page", false);
    if (!hasHd) return storySetPage(sd, page, text) ? files.write(campaignPlace(files, texts), sd, error) : (error = "The text has no such page", false);
    // (by the game's own texts: one that the user made much longer or shorter would move the pages after it)
    std::vector<std::string> hdText = storyPages(hd), sdText = storyPages(sd);
    if (Bytes h, s; campaignReadGame(game, hdName(texts), h, none) && campaignReadGame(game, texts, s, none))
        if (auto a = storyPages(h), b = storyPages(s); a.size() == hdText.size() && b.size() == sdText.size()) hdText = std::move(a), sdText = std::move(b);
    const std::vector<size_t> of = sdPages(hdText, sdText);
    if (!storySetPage(hd, page, text)) return error = "The text has no such page", false;
    // The page of the SD file: the text of all HD pages that it holds.
    const std::vector<std::string> now = storyPages(hd);
    std::string joined;
    for (size_t k = 0; k < now.size() && k < of.size(); ++k) {
        if (of[k] != of[page] || now[k].empty()) continue;
        if (!joined.empty()) joined += std::string_view(".!?\"").find(joined.back()) != std::string_view::npos ? "\n\n" : " ";  // (a page can end in a sentence)
        joined += now[k];
    }
    return storySetPage(sd, of[page], joined) && files.write(campaignPlace(files, hdName(texts)), hd, error) && files.write(campaignPlace(files, texts), sd, error);
}

bool campaignResetTexts(const ModFolderFiles& files, const std::string& texts, std::string& error) {
    return files.reset(campaignPlace(files, hdName(texts)), error) && files.reset(campaignPlace(files, texts), error);
}

}  // namespace stardraft
