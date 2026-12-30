#include "stardraft/mod_data.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <string_view>

#include "byteio.h"
#include "json.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/game_mod.h"
#include "stardraft/hd_assets.h"
#include "stardraft/iscript.h"
#include "stardraft/map_file.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/sprites.h"
#include "stardraft/units.h"
#include "tbl.h"

namespace stardraft::mod_data {

namespace fs = std::filesystem;

namespace {

std::string lowerName(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool starts(const std::string& s, std::string_view with) { return s.compare(0, with.size(), with) == 0; }
bool ends(const std::string& s, std::string_view with) { return s.size() >= with.size() && s.compare(s.size() - with.size(), with.size(), with) == 0; }

bool readDisk(const fs::path& p, Bytes& out) {
    std::error_code ec;
    if (fs::is_directory(p, ec)) return false;  // (Linux opens a folder too, and its read throws)
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), {});
    return !in.bad();
}

// The .dat files that mtl takes from a map (its enable_map_dat_files).
constexpr const char* kMapDats[] = {"units", "weapons", "flingy", "upgrades", "techdata", "sprites", "orders", "portdata"};
constexpr const char* kMapIni = "samase\\mtl_map.ini";

bool textOf(const fs::path& p, std::string& out) {
    Bytes b;
    if (!readDisk(p, b)) return false;
    out.assign(b.begin(), b.end());
    return true;
}
// What a map has of its own: the files by their names in the game, and the place on the disk when they are beside the map.
struct MapFiles {
    std::map<std::string, Bytes> files;
    fs::path ini;
};
MapFiles mapFiles(const fs::path& folder, const fs::path& map) {
    MapFiles out;
    if (map.empty()) return out;
    const GameData none;
    const ModFolderFiles mod(none, folder);
    std::string settings;
    textOf(mod.file("samase\\mtl.ini"), settings);
    std::string on = lowerName(mod_plugins::value(settings, "map", "enable_map_dat_files").value_or(""));
    std::vector<std::string> names = {kMapIni};
    if (on == "true" || on == "1")
        for (const char* dat : kMapDats) names.push_back(std::string("arr\\") + dat + ".dat");
    if (!campaignMapPath(map)) {
        std::string err;
        const std::u8string ext = map.extension().u8string();
        const std::string e = lowerName(std::string(ext.begin(), ext.end()));
        if (e != ".scx" && e != ".scm") return out;
        for (const std::string& n : names)
            if (Bytes b; readMapFile(map, b, err, n.c_str())) out.files[n] = std::move(b);
        return out;
    }
    // Beside the mission's map; a mission in a language's folder can have them at the plain place, and the other way round.
    const fs::path mission = map.parent_path().parent_path();
    std::vector<fs::path> places = {mission};
    const std::u8string rel8 = fs::absolute(mission).lexically_normal().lexically_relative(fs::absolute(folder).lexically_normal()).generic_u8string();
    std::string rel = std::string(rel8.begin(), rel8.end());
    if (const size_t at = lowerName(rel).find("campaign\\"); at != std::string::npos && !starts(rel, ".."))
        for (const char* first : {"locales\\enUS\\Assets\\", ""}) places.push_back(mod.file(first + lowerName(rel).substr(at)));
    for (const std::string& n : names)
        for (const fs::path& place : places) {
            if (place.empty()) continue;
            const fs::path p = ModFolderFiles(none, place).file(n);
            Bytes b;
            if (p.empty() || !readDisk(p, b)) continue;
            if (n == kMapIni) out.ini = p;
            out.files[n] = std::move(b);
            break;
        }
    return out;
}

// The game's data with the mod's folder on top. Nothing changes after the constructor but the .dat tables, which load at
// their first use under a lock, so more than one thread can read.
class ModFiles final : public FileSource {
public:
    ModFiles(const GameData& base, fs::path folder, fs::path map) : base_(base), folder_(std::move(folder)), map_(std::move(map)), own_(mapFiles(folder_, map_)) {
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(folder_, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator();
             it.increment(ec)) {
            const std::u8string own = it->path().filename().u8string();
            if (!own.empty() && own[0] == u8'.') {  // (.git, .stardraft)
                it.disable_recursion_pending();
                continue;
            }
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            const std::u8string rel = it->path().lexically_relative(folder_).generic_u8string();
            files_.emplace(lowerName(std::string(rel.begin(), rel.end())), it->path());
        }
        readLight();
        // (a language's own files, "locales\enUS\Assets\rez\...")
        for (const auto& [name, path] : files_) {
            if (!starts(name, "locales\\")) continue;
            const size_t lang = name.find('\\', 8), rest = lang == std::string::npos ? lang : name.find('\\', lang + 1);
            if (rest == std::string::npos || name.substr(lang + 1, rest - lang - 1) != "assets") continue;
            if (name.substr(8, lang - 8) == "enus") english_.emplace(name.substr(rest + 1), path);
            else if (const auto [it, first] = other_.emplace(name.substr(rest + 1), path); !first) it->second.clear();
        }
    }

    const std::optional<mod_plugins::Lighting>& light() const { return light_; }
    bool hasMtl() const { return mtl_; }
    void readLight() const {
        GameMod mod;
        std::string err, ini;
        light_.reset(), lightFile_.clear(), lightInMap_ = false;
        mtl_ = mod.open(folder_, err) && mod_plugins::has(mod, "mtl");
        if (!mtl_) return;
        if (mod_plugins::readText(mod_plugins::settingsFile(mod), ini)) light_ = mod_plugins::lighting(ini);
        // The map's settings come after the mod's: its section takes the place of the mod's, and a key that it does not have is mtl's own default.
        std::string own;
        if (!own_.ini.empty()) textOf(own_.ini, own);
        else if (const auto it = own_.files.find(kMapIni); it != own_.files.end()) own.assign(it->second.begin(), it->second.end());
        if (own.empty()) return;
        if (const auto l = mod_plugins::lighting(own)) light_ = l, lightFile_ = own_.ini, lightInMap_ = own_.ini.empty();
    }
    const fs::path& lightFile() const { return lightFile_; }
    bool lightInMap() const { return lightInMap_; }
    const GameData& base() const { return base_; }
    const fs::path& folder() const { return folder_; }

    // The mod's own file of this name (nullptr: none), as an English player gets it (languagePlace): English as StarDraft shows the game's
    // names, the plain one, and with none of them the one of the only other language that has it.
    const fs::path* own(const std::string& name) const {
        const std::string n = lowerName(name);
        if (const auto it = english_.find(n); it != english_.end()) return &it->second;
        if (const auto it = files_.find(n); it != files_.end()) return &it->second;
        const auto it = other_.find(n);
        return it != other_.end() && !it->second.empty() ? &it->second : nullptr;
    }

    bool readFile(const std::string& name, Bytes& out, std::string& error) const override { return read(name, out, error, false); }
    bool readFileOffThread(const std::string& name, Bytes& out, std::string& error) const override { return read(name, out, error, true); }
    bool threadSafe() const override { return true; }
    bool hasFile(const std::string& name, uint64_t* size) const override {
        if (isDat(lowerName(name))) return base_.hasFile(name, size);  // (the game's own format, the same size)
        const fs::path* p = shown(name);
        if (!p) return base_.hasFile(name, size);
        std::error_code ec;
        if (size) *size = fs::file_size(*p, ec);
        return true;
    }
    std::vector<std::string> listFiles() const override {
        std::vector<std::string> out = base_.listFiles();
        std::set<std::string> there;
        for (const std::string& n : out) there.insert(lowerName(n));
        for (const auto& [name, path] : files_)
            if (!there.count(name)) out.push_back(name);
        return out;
    }

    std::shared_ptr<const DatTable> table(const std::string& name) const {
        std::lock_guard<std::mutex> lock(lock_);
        if (const auto it = tables_.find(name); it != tables_.end()) return it->second;
        std::shared_ptr<const DatTable> out;
        if (const DatSchema* schema = DatSchema::find(name)) {
            auto t = std::make_shared<DatTable>();
            std::string err;
            if (!t->load(base_, *schema, err)) {
                notes_.push_back(err);
            } else {
                Bytes b;
                if (const fs::path* p = own("arr\\" + name + ".dat")) {
                    const auto kind = readDisk(*p, b) ? GameMod::datKind(b, *schema) : GameMod::DatKind::Unknown;
                    if (kind == GameMod::DatKind::Classic) t->setBytes(b);
                    else if (kind == GameMod::DatKind::Unknown || !t->setExtended(b, err))
                        notes_.push_back(name + ".dat of the mod did not load. The map uses the game values" + (err.empty() ? "" : ": " + err));
                }
                if (const auto it = own_.files.find("arr\\" + name + ".dat"); it != own_.files.end()) {
                    err.clear();
                    const auto kind = GameMod::datKind(it->second, *schema);
                    if (kind == GameMod::DatKind::Classic) classicInto(*t, *schema, it->second);
                    else if (kind == GameMod::DatKind::Unknown || !t->setExtended(it->second, err))
                        notes_.push_back(name + ".dat of the map did not load. The map uses the mod values" + (err.empty() ? "" : ": " + err));
                }
                out = std::move(t);
            }
        }
        return tables_[name] = std::move(out);
    }
    // The game's image with the same GRP File as a new image that has no art of its own (a copy of an entry).
    int sameGrp(int image) const {
        const auto t = table("images");
        const DatField* f = t ? t->field("GRP File") : nullptr;
        if (!f || !f->covers(image)) return image;
        for (int i = 0; i < 999; ++i)
            if (t->value(*f, i) == t->value(*f, image)) return i;
        return image;
    }
    // A file in the game's format over the mod's table: it has the game's entries, and the mod's new ones stay.
    void classicInto(DatTable& t, const DatSchema& schema, const Bytes& file) const {
        if (!t.extended()) return t.setBytes(file);
        DatTable classic;
        std::string err;
        if (!classic.load(base_, schema, err)) return;
        classic.setBytes(file);
        const int half = schema.entries / 2;
        for (const DatField& c : schema.fields) {
            const DatField* f = t.field(c.name);
            for (int e = c.first; f && e <= c.last; ++e) {
                const int at = schema.name == "portdata" && e >= half ? t.schema().entries / 2 + e - half : e;  // (the talking portraits are the second half)
                t.set(*f, at, classic.value(c, e));
            }
        }
    }
    // With the plugin aice the game reads the scripts from a text (nullptr: the mod has none).
    std::shared_ptr<const iscript::Preview> scripts() const {
        GameMod mod;
        std::string err, text;
        Bytes game;
        if (!mod.open(folder_, err) || !mod_plugins::has(mod, "aice") || !mod_plugins::readText(mod_plugins::iscriptFile(mod), text)) return nullptr;
        base_.readFileOffThread("scripts\\iscript.bin", game, err);
        return iscript::preview(text, true, game);
    }
    std::vector<std::string> notes() const {
        std::lock_guard<std::mutex> lock(lock_);
        return notes_;
    }

private:
    static bool isDat(const std::string& lower) { return starts(lower, "arr\\") && ends(lower, ".dat") && DatSchema::find(lower.substr(4, lower.size() - 8)); }
    // The file that the game would show (a unit's .grp of the mod: Remastered does not draw it).
    const fs::path* shown(const std::string& name) const {
        const std::string n = lowerName(name);
        if (starts(n, "unit\\") && ends(n, ".grp") && !starts(n, "unit\\cmd")) return nullptr;
        return own(n);
    }
    bool read(const std::string& name, Bytes& out, std::string& error, bool offThread) const {
        const std::string n = lowerName(name);
        if (isDat(n)) {
            const std::string dat = n.substr(4, n.size() - 8);
            const auto t = table(dat);
            if (!t) return base_.readFile(name, out, error);
            out = t->classicBytes();
            noNewEntries(dat, *t, out);
            return true;
        }
        if (n == "scripts\\iscript.bin")  // (the scripts of aice's text, when one file has room for them: else `scripts` has them)
            if (const auto s = scripts(); s && s->files.size() == 1 && s->gameScripts.empty()) return out = s->files[0], true;
        if (const fs::path* p = shown(n)) {
            if (readDisk(*p, out)) return true;
            return error = "cannot read " + name + " of the mod", false;
        }
        return offThread ? base_.readFileOffThread(name, out, error) : base_.readFile(name, out, error);
    }
    // The classic files hold the game's entries only, and what reads them (the simulation) has no others. A value that is a
    // new entry of another .dat (a new flingy, a new sound) is the game's own value there; a new weapon is none, 130.
    void noNewEntries(const std::string& dat, const DatTable& t, Bytes& classic) const {
        const DatSchema* schema = DatSchema::find(dat);
        if (!schema || dat == "portdata") return;
        Bytes stock;
        std::string err;
        for (const DatField& c : schema->fields) {
            const DatSchema* to = c.ref.empty() ? nullptr : DatSchema::find(c.ref);
            const DatField* f = to ? t.field(c.name) : nullptr;
            if (!f) continue;
            const bool graphics = c.ref == "flingy" || c.ref == "sprites" || c.ref == "images";  // (the others: "none" is the number after the last)
            for (int e = c.first; e <= c.last; ++e) {
                const uint64_t v = f->covers(e) ? t.value(*f, e) : 0;
                if (v < uint64_t(to->entries) || (!graphics && (v == uint64_t(to->entries) || v == c.maxValue()))) continue;
                const size_t at = c.fileOffset + size_t(e - c.first) * c.stride();
                if (at + size_t(c.size) > classic.size()) continue;
                if (c.ref == "weapons") {
                    for (int k = 0; k < c.size; ++k) classic[at + size_t(k)] = k ? 0 : 130;
                    continue;
                }
                if (stock.empty() && !base_.readFile("arr\\" + dat + ".dat", stock, err)) return;
                if (at + size_t(c.size) <= stock.size()) std::copy_n(stock.begin() + std::ptrdiff_t(at), c.size, classic.begin() + std::ptrdiff_t(at));
            }
        }
    }

    const GameData& base_;
    fs::path folder_, map_;
    MapFiles own_;
    mutable fs::path lightFile_;
    mutable bool lightInMap_ = false;
    mutable std::optional<mod_plugins::Lighting> light_;
    mutable bool mtl_ = false;
    std::map<std::string, fs::path> files_, english_, other_;  // (by the name in lower case, with backslashes; other_: empty when more than one language has it)
    mutable std::mutex lock_;
    mutable std::map<std::string, std::shared_ptr<const DatTable>> tables_;
    mutable std::vector<std::string> notes_;
};

std::shared_ptr<const ModFiles> filesOf(const GameData& data) { return std::dynamic_pointer_cast<const ModFiles>(data.source()); }

template <class T>
std::vector<T> column(const DatTable& t, const char* name, T none = 0) {
    std::vector<T> out(size_t(t.schema().entries), none);
    if (const DatField* f = t.field(name))
        for (int e = f->first; e <= f->last && e < int(out.size()); ++e) out[size_t(e)] = T(std::min<uint64_t>(t.value(*f, e), uint64_t(std::numeric_limits<T>::max())));
    return out;
}

// The unit names of the mod's rez\stat_txt.json (or .xml, read as one): a list of {"id", "Key", "Value"}. The keys are FIRST_UNIT_STRING, then
// FIRST_UNIT_STRING-1 and so on; a value is the name, the subtitle and the editor's group with NULs between.
std::map<int, std::vector<std::string>> unitTexts(const ModFiles& files) {
    std::map<int, std::vector<std::string>> out;
    const fs::path *p = files.own("rez\\stat_txt.json"), *xml = files.own("rez\\stat_txt.xml");
    Bytes b;
    if (xml && (!p || p->parent_path() == xml->parent_path())) {  // (the loader takes it before the .json beside it)
        Bytes game, was;
        std::string error;
        if (!readDisk(*xml, was) || !files.base().readFileOffThread("locales\\enUS\\Assets\\rez\\stat_txt.json", game, error) || !StatTxt::fromXml(was, game, b, error)) return out;
    } else if (!p || !readDisk(*p, b)) return out;
    size_t from = b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF ? 3 : 0;
    const std::string text(b.begin() + long(from), b.end());
    JsonParser parser{text};
    const Json root = parser.value();
    if (!parser.ok) return out;
    for (const Json& item : root.items) {
        const std::string key = item.str("Key");
        constexpr std::string_view first = "FIRST_UNIT_STRING";
        const bool last = key == "LAST_UNIT_STRING";
        if (!last && !starts(key, first)) continue;
        int id = last ? 227 : 0;
        if (!last && key.size() > first.size()) {
            const std::string n = key.substr(first.size() + 1);
            if (key[first.size()] != '-' || n.empty() || n.size() > 5 || !std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
            id = std::stoi(n);
        }
        std::vector<std::string> parts(1);
        for (const char ch : StatTxt::jsonText(item.str("Value"))) {
            if (ch == 0) parts.emplace_back();
            else if (static_cast<unsigned char>(ch) >= 0x20) parts.back() += ch;  // (a color of the name is not for the lists)
        }
        out[id] = std::move(parts);
    }
    return out;
}

bool loadTypes(const GameData& data, UnitTypes& out, std::string& error) {
    const auto files = filesOf(data);
    const auto t = files ? files->table("units") : nullptr;
    UnitTypes game;
    if (!t || !game.load(files->base(), error)) return false;
    Bytes stat;
    if (!data.readFile("rez\\stat_txt.tbl", stat, error)) return false;
    std::vector<std::string> strings = parseTbl(stat).strings;
    const auto texts = unitTexts(*files);
    const auto field = [&](const char* name) { return t->field(name); };
    const DatField *shieldOn = field("Shield Enable"), *shields = field("Shield Amount"), *hp = field("Hit Points"), *elevation = field("Elevation Level"),
                   *flags = field("Special Ability Flags"), *boxW = field("StarEdit Placement Box Width"), *boxH = field("StarEdit Placement Box Height"),
                   *left = field("Unit Size Left"), *up = field("Unit Size Up"), *right = field("Unit Size Right"), *down = field("Unit Size Down"),
                   *group = field("Staredit Group Flags"), *avail = field("Staredit Availability Flags"), *attack = field("Attack Unit"),
                   *portrait = field("Portrait"), *addonX = field("Addon Horizontal (X) Position"), *addonY = field("Addon Vertical (Y) Position");
    if (!shieldOn || !shields || !hp || !elevation || !flags || !boxW || !boxH || !left || !up || !right || !down || !group || !avail || !attack || !portrait ||
        !addonX || !addonY)
        return error = "units.dat: a field is not there", false;
    const int count = std::min(t->schema().entries, 0xFFFF);
    const auto [reservedFirst, reservedCount] = t->reserved();
    std::vector<UnitType> types(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        UnitType& u = types[size_t(i)];
        if (size_t(i) < game.size()) u = game[uint16_t(i)];
        u.id = uint16_t(i);
        if (reservedCount && i >= reservedFirst && i < reservedFirst + reservedCount) {  // (no unit: the palette has it not)
            u.name.clear();
            continue;
        }
        const auto v = [&](const DatField* f) { return t->value(*f, i); };
        if (const auto it = texts.find(i); it != texts.end()) {
            const auto part = [&](size_t k) { return k < it->second.size() && it->second[k] != "*" ? it->second[k] : std::string(); };
            u.name = part(0), u.subtitle = part(1);
            if (it->second.size() > 2) u.editorGroup = part(2);
            if (size_t(i) < strings.size() && i < UnitTypes::kCount) strings[size_t(i)] = u.name;
        }
        u.hasShields = v(shieldOn) != 0, u.shields = uint16_t(std::min<uint32_t>(v(shields), 0xFFFF)), u.hitPoints = v(hp);
        u.elevation = uint8_t(v(elevation)), u.flags = v(flags);
        u.placementWidth = uint16_t(v(boxW)), u.placementHeight = uint16_t(v(boxH));
        u.sizeLeft = uint16_t(v(left)), u.sizeUp = uint16_t(v(up)), u.sizeRight = uint16_t(v(right)), u.sizeDown = uint16_t(v(down));
        u.groupFlags = uint8_t(v(group)), u.availability = uint16_t(v(avail)), u.attackUnitOrder = uint8_t(std::min<uint32_t>(v(attack), 0xFF));
        u.portrait = uint16_t(v(portrait));
        if (addonX->covers(i)) u.addonX = int16_t(v(addonX)), u.addonY = int16_t(v(addonY));
        if (i >= UnitTypes::kCount) {
            if (u.name.empty()) u.name = "Extra unit #" + std::to_string(i);
            u.paletteSection = "Extra units", u.paletteOrder = i;  // (a section of its own: easy to find, whatever the mod's flags say)
        }
    }
    out.assign(std::move(types), std::move(strings));
    return true;
}

bool loadSprites(const GameData& data, UnitSprites& out, std::string& error) {
    const auto files = filesOf(data);
    const auto units = files ? files->table("units") : nullptr, flingy = files ? files->table("flingy") : nullptr;
    const auto sprites = files ? files->table("sprites") : nullptr, images = files ? files->table("images") : nullptr;
    if (!units || !flingy || !sprites || !images) return error = "the .dat files do not load", false;
    UnitSprites::Tables t;
    t.unitFlingy = column<uint16_t>(*units, "Graphics");
    t.unitSubunit = column<uint16_t>(*units, "Subunit 1", uint16_t(228));
    t.unitDirection = column<uint8_t>(*units, "Unit Direction", uint8_t(32));
    t.flingySprite = column<uint16_t>(*flingy, "Sprite");
    t.spriteImage = column<uint16_t>(*sprites, "Image File");
    t.spriteSelCircle = column<uint8_t>(*sprites, "Sel.Circle Image");
    t.spriteSelOffset = column<uint8_t>(*sprites, "Sel.Circle Offset");
    t.imageGrp = column<uint32_t>(*images, "GRP File");
    t.imageTurns = column<uint8_t>(*images, "Gfx Turns");
    t.imageDrawFn = column<uint8_t>(*images, "Draw Function");
    t.imageRemap = column<uint8_t>(*images, "Remapping");
    t.imageScriptId = column<int>(*images, "Iscript ID", -1);
    const char* const lo[6] = {"Attack Overlay", "Damage Overlay", "Special Overlay", "Landing Dust Overlay", "Lift-Off Overlay", "Shield Overlay"};
    for (int k = 0; k < 6; ++k) t.imageOverlays[k] = column<uint32_t>(*images, lo[k]);
    if (const auto s = files->scripts()) t.iscripts = s->files;
    return out.loadTables(data, std::move(t), error);
}

constexpr int kImages = 999;  // the game's

// The mod's own art of an image (UnitDataLoader::ownArt).
int ownArt(const GameData& data, int& image, int quality, bool carbot, std::string& name) {
    const auto files = filesOf(data);
    if (!files || image < 0) return 0;
    if (quality == int(GraphicsQuality::SD)) {
        if (image < kImages) return files->own("SD\\mainSD.anim") ? (name = "SD\\mainSD.anim", 1) : 0;
        quality = int(GraphicsQuality::HD2);  // (that file has no place for a new image: its HD art, else the game's .grp)
    }
    char n[32];
    std::snprintf(n, sizeof n, "main_%03d.anim", image);
    const bool half = quality == int(GraphicsQuality::HD2);
    for (const char* skin : {"anim\\Carbot\\", "anim\\"}) {
        if (!carbot && std::strchr(skin, 'C')) continue;
        for (const char* folder : {half ? "HD2\\" : "", half ? "" : "HD2\\"})
            if (std::string at = std::string(folder) + skin + n; files->own(at)) return name = std::move(at), 1;
    }
    if (image >= kImages) image = files->sameGrp(image);
    return 0;
}

const UnitDataLoader kLoader = [] {
    UnitDataLoader l;
    l.types = &loadTypes, l.sprites = &loadSprites, l.ownArt = &ownArt;  // (settings: the classic .dat files that ModFiles gives)
    return l;
}();

}  // namespace

bool open(GameData& out, const GameData& base, const fs::path& folder, std::string& error, const fs::path& map) {
    std::error_code ec;
    if (!base.isOpen()) return error = "The game files are not open", false;
    if (base.isClassic() || base.unitDataLoader()) return error = "Mod units need the StarCraft: Remastered files", false;
    if (!fs::is_directory(folder, ec)) return error = "Could not find the mod folder", false;
    out.open(std::make_unique<ModFiles>(base, folder, map), &kLoader);
    return true;
}
bool mapHasData(const fs::path& folder, const fs::path& map) { return !mapFiles(folder, map).files.empty(); }

fs::path folderOf(const GameData& data) {
    const auto f = filesOf(data);
    return f ? f->folder() : fs::path();
}
std::vector<std::string> notes(const GameData& data) {
    const auto f = filesOf(data);
    return f ? f->notes() : std::vector<std::string>{};
}
std::shared_ptr<const DatTable> table(const GameData& data, const std::string& name) {
    const auto f = filesOf(data);
    return f ? f->table(name) : nullptr;
}

std::optional<mod_plugins::Lighting> lighting(const GameData& data) {
    const auto f = filesOf(data);
    return f ? f->light() : std::nullopt;
}
fs::path lightingFile(const GameData& data) {
    const auto f = filesOf(data);
    return f ? f->lightFile() : fs::path();
}
bool lightingInMap(const GameData& data) {
    const auto f = filesOf(data);
    return f && f->lightInMap();
}
bool hasLighting(const GameData& data) {
    const auto f = filesOf(data);
    return f && f->hasMtl();
}
void readLighting(const GameData& data) {
    if (const auto f = filesOf(data)) f->readLight();
}

}  // namespace stardraft::mod_data
