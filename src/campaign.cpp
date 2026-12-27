#include "stardraft/campaign.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "json.h"

namespace fs = std::filesystem;

namespace stardraft {

namespace {
std::string readAll(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}
std::string utf8(const fs::path& p) {
    const auto u8 = p.generic_u8string();
    return std::string(u8.begin(), u8.end());
}
// A path relative to `folder` when it is inside it, else as it is.
fs::path inside(const fs::path& folder, const fs::path& p) {
    if (!p.is_absolute()) return p;
    std::error_code ec;
    const fs::path rel = fs::relative(p, folder, ec);
    return !ec && !rel.empty() && rel.native()[0] != '.' ? rel : p;
}
}  // namespace

namespace {
// The name and the outcomes of a decision at place `self` (past the end: a new one).
bool namesOk(const Campaign& c, size_t self, const std::string& name, const std::vector<std::string>& outcomes, std::string& error) {
    if (name.empty()) return error = "A scenario outcome needs a name", false;
    for (size_t k = 0; k < c.decisions.size(); ++k)
        if (k != self && c.decisions[k].name == name) return error = "The campaign already has a scenario outcome \"" + name + "\"", false;
    if (outcomes.size() < 2 || outcomes.size() > size_t(Campaign::kMaxOutcomes))
        return error = "A scenario outcome has 2 to " + std::to_string(Campaign::kMaxOutcomes) + " values", false;
    return true;
}
}  // namespace

const char* campaignTargetKey(CampaignTarget t) { return t == CampaignTarget::Classic ? "classic" : "remastered"; }

const std::vector<uint16_t>& campaignCounterUnits() {
    static const std::vector<uint16_t> units = {181, 91, 119, 121, 145, 153, 158, 161};  // Cantina, then the Unused types
    return units;
}

bool Campaign::create(const fs::path& dir, const std::string& campaignName, std::string& error, const fs::path& sourceDir,
                      const fs::path& outputDir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (fs::exists(dir / kFileName, ec)) return error = (dir / kFileName).string() + " already exists", false;
    folder = dir, name = campaignName, maps.clear(), decisions.clear(), target = CampaignTarget::Remastered;
    source = inside(dir, sourceDir.empty() ? fs::path("source") : sourceDir);
    output = inside(dir, outputDir.empty() ? fs::path("output") : outputDir);
    fs::create_directories(sourceFolder(), ec);
    fs::create_directories(outputFolder(), ec);
    return save(error);
}

bool Campaign::load(const fs::path& folderOrFile, std::string& error) {
    std::error_code ec;
    const fs::path file = fs::is_directory(folderOrFile, ec) ? folderOrFile / kFileName : folderOrFile;
    if (!fs::exists(file, ec)) return error = file.string() + " does not exist", false;
    const std::string text = readAll(file);
    JsonParser p{text};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Object) return error = file.string() + " is not a campaign", false;
    if (j.integer("version", 1) > kVersion) return error = file.string() + " is from a newer version", false;
    folder = file.parent_path(), name = j.str("name"), maps.clear(), decisions.clear();
    target = j.str("target") == campaignTargetKey(CampaignTarget::Classic) ? CampaignTarget::Classic : CampaignTarget::Remastered;
    source = fs::u8path(j.str("source", "source")), output = fs::u8path(j.str("output", "output"));
    if (const Json* m = j.get("maps"); m && m->type == Json::Type::Array)
        for (const Json& item : m->items)
            if (item.type == Json::Type::String && !item.s.empty()) maps.push_back(fs::u8path(item.s));
    if (const Json* d = j.get("decisions"); d && d->type == Json::Type::Array)
        for (const Json& item : d->items) {
            if (item.type != Json::Type::Object) continue;
            CampaignDecision dec;
            dec.name = item.str("name"), dec.map = fs::u8path(item.str("map"));
            if (const Json* o = item.get("outcomes"); o && o->type == Json::Type::Array)
                for (const Json& s : o->items)
                    if (s.type == Json::Type::String) dec.outcomes.push_back(s.s);
            if (const Json* c = item.get("counter"); c && c->type == Json::Type::Object) {
                dec.unit = uint16_t(c->integer("unit", 181));
                dec.player = uint8_t(std::clamp(c->integer("player", 8), 1, 12) - 1);
            }
            if (!dec.name.empty()) decisions.push_back(std::move(dec));
        }
    return true;
}

bool Campaign::save(std::string& error) const {
    std::string text = "{\n  \"version\": " + std::to_string(kVersion) + ",\n  \"name\": " + quote(name) + ",\n  \"target\": " +
                       quote(campaignTargetKey(target)) + ",\n  \"source\": " + quote(utf8(source)) +
                       ",\n  \"output\": " + quote(utf8(output)) + ",\n  \"maps\": [";
    for (size_t i = 0; i < maps.size(); ++i) text += std::string(i ? ",\n" : "\n") + "    " + quote(utf8(maps[i]));
    text += maps.empty() ? "],\n" : "\n  ],\n";
    text += "  \"decisions\": [";
    for (size_t i = 0; i < decisions.size(); ++i) {
        const CampaignDecision& d = decisions[i];
        text += std::string(i ? ",\n" : "\n") + "    {\"name\": " + quote(d.name) + ", \"map\": " + quote(utf8(d.map)) + ", \"outcomes\": [";
        for (size_t k = 0; k < d.outcomes.size(); ++k) text += (k ? ", " : "") + quote(d.outcomes[k]);
        text += "], \"counter\": {\"unit\": " + std::to_string(d.unit) + ", \"player\": " + std::to_string(d.player + 1) + "}}";
    }
    text += decisions.empty() ? "]\n}\n" : "\n  ]\n}\n";
    std::ofstream out(folder / kFileName, std::ios::binary);
    out << text;
    out.close();
    if (!out) return error = "Could not write " + (folder / kFileName).string(), false;
    return true;
}

fs::path Campaign::mapFile(size_t i) const {
    if (i >= maps.size()) return {};
    return maps[i].is_absolute() ? maps[i] : folder / maps[i];
}

bool Campaign::add(const fs::path& file) {
    std::error_code ec;
    fs::path rel = fs::relative(file, folder, ec);
    const bool inside = !ec && !rel.empty() && rel.native()[0] != '.';
    const fs::path keep = inside ? rel : file;
    const fs::path wanted = fs::weakly_canonical(file, ec);
    for (size_t i = 0; i < maps.size(); ++i) {
        std::error_code e2;
        if (fs::weakly_canonical(mapFile(i), e2) == wanted || fs::equivalent(mapFile(i), file, e2)) return false;  // (a file not made yet: its path)
    }
    maps.push_back(keep);
    return true;
}

int Campaign::mapIndex(const fs::path& file) const {
    std::error_code ec;
    const fs::path f = fs::weakly_canonical(file.is_absolute() ? file : folder / file, ec);
    for (size_t i = 0; i < maps.size(); ++i) {
        std::error_code e2;
        if (maps[i] == file || fs::weakly_canonical(mapFile(i), e2) == f || fs::equivalent(mapFile(i), f, e2)) return int(i);
    }
    return -1;
}

bool Campaign::addDecision(const std::string& decisionName, const fs::path& map, const std::vector<std::string>& outcomes,
                           std::string& error, const std::set<uint16_t>& avoid) {
    if (!namesOk(*this, decisions.size(), decisionName, outcomes, error)) return false;
    const int m = mapIndex(map);
    if (m < 0) return error = "The map is not in the campaign", false;
    CampaignDecision d;
    d.name = decisionName, d.map = maps[size_t(m)], d.outcomes = outcomes;
    bool found = false;
    for (uint16_t u : campaignCounterUnits()) {
        if (decisionOf(u, d.player) || avoid.count(u)) continue;
        d.unit = u, found = true;
        break;
    }
    if (!found) return error = "All default counter units are in use", false;
    decisions.push_back(std::move(d));
    return true;
}

bool Campaign::editDecision(size_t i, const CampaignDecision& to, std::string& error) {
    if (i >= decisions.size()) return error = "The campaign does not have this scenario outcome", false;
    if (!namesOk(*this, i, to.name, to.outcomes, error)) return false;
    if (to.unit >= 228 || to.player > 11) return error = "The counter is a unit of 0 to 227 and a player of 1 to 12", false;
    for (size_t k = 0; k < decisions.size(); ++k)
        if (k != i && decisions[k].unit == to.unit && decisions[k].player == to.player)
            return error = "The scenario outcome \"" + decisions[k].name + "\" already uses this counter", false;
    CampaignDecision& d = decisions[i];
    d.name = to.name, d.outcomes = to.outcomes, d.unit = to.unit, d.player = to.player;
    return true;
}

std::string Campaign::nextMapText(int to, const std::vector<int>& outcomes) const {
    if (to < 0 || size_t(to) >= maps.size()) return {};
    const fs::path file = mapFile(size_t(to));
    std::string text = utf8(file.stem());
    for (int o : outcomes) text += std::string("_") + campaignOutcomeLetter(o);
    return text + utf8(file.extension());
}

int Campaign::nextMap(const std::string& text, std::string& letters) const {
    const auto lower = [](std::string s) {
        for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    std::string name = text;
    letters.clear();
    const std::string l = lower(name);
    if (l.size() > 4 && (l.ends_with(".scx") || l.ends_with(".scm"))) name.resize(name.size() - 4);
    for (;;) {
        for (size_t j = 0; j < maps.size(); ++j) {
            const auto u8 = mapFile(j).stem().u8string();
            if (lower(std::string(u8.begin(), u8.end())) == lower(name)) return int(j);
        }
        const size_t n = name.size();
        if (n < 3) return -1;  // (an empty text, or no "_X" at the end)
        const char letter = char(std::toupper(static_cast<unsigned char>(name[n - 1])));  // (the game's file names: any case)
        if (n < 3 || name[n - 2] != '_' || letter < 'A' || letter > 'Z') return -1;
        letters.insert(letters.begin(), letter);
        name.resize(n - 2);
    }
}

std::vector<int> Campaign::decisionsSetIn(int map) const {
    std::vector<int> out;
    for (size_t d = 0; d < decisions.size(); ++d)
        if (mapIndex(decisions[d].map) == map) out.push_back(int(d));
    return out;
}

const CampaignDecision* Campaign::decisionOf(uint32_t unit, uint32_t player) const {
    for (const CampaignDecision& d : decisions)
        if (d.unit == unit && d.player == player) return &d;
    return nullptr;
}

}  // namespace stardraft
