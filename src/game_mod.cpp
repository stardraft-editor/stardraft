#include "stardraft/game_mod.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <iterator>

#include "file_write.h"
#include "json.h"
#include "utf8.h"
#include "stardraft/dat_edit.h"
#include "stardraft/firegraft.h"
#include "stardraft/dat_extras.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_data.h"
#include "stardraft/mod_languages.h"
#include "stardraft/mod_loader.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/process.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// `name` in `folder`, spelled as it is there: the loader takes any case of letters, and a save keeps the file's name.
fs::path findIn(const fs::path& folder, const std::string& name) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (lower(utf8(it->path().filename())) == name) return it->path();
    return folder / name;
}

// The whole file; none when it is not there. False: it is there and cannot be read.
bool readWhole(const fs::path& file, std::optional<Bytes>& out, std::string& error) {
    out.reset();
    std::error_code ec;
    const bool there = fs::exists(file, ec);
    if (ec) return error = "cannot read " + utf8(file) + " (" + ec.message() + ")", false;
    if (!there) return true;
    if (fs::is_directory(file, ec)) return error = "cannot read " + utf8(file), false;  // (Linux opens a folder too, and its read throws)
    std::ifstream in(file, std::ios::binary);
    Bytes b((std::istreambuf_iterator<char>(in)), {});
    if (!in.is_open() || in.bad()) return error = "cannot read " + utf8(file), false;
    out = std::move(b);
    return true;
}

bool emptyOrNew(const fs::path& folder, std::string& error) {
    std::error_code ec;
    if (!fs::exists(folder, ec)) {
        if (!ec) return true;
    } else if (fs::is_directory(folder, ec) && fs::is_empty(folder, ec) && !ec) {
        return true;
    }
    return error = "the folder " + utf8(folder) + " is not empty", false;
}

// Whether `inner` is `outer` or in it.
bool isInside(const fs::path& inner, const fs::path& outer) {
    std::error_code ec;
    const fs::path top = fs::weakly_canonical(outer, ec);
    for (fs::path p = fs::weakly_canonical(inner, ec); !p.empty(); p = p.parent_path()) {
        if (p == top || fs::equivalent(p, top, ec)) return true;
        if (p == p.parent_path()) break;
    }
    return false;
}

}  // namespace

namespace {
fs::path nameFile(const fs::path& folder) { return folder / ".stardraft" / "mod.json"; }
}  // namespace
std::string GameMod::nameProblem(const std::string& name) {
    if (!validUtf8(name)) return "the name is not valid";
    if (name.size() > 100) return "the name is too long";
    if (std::any_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32 || std::string_view("<>:\"/\\|?*").find(char(ch)) != std::string_view::npos; }))
        return "a name cannot have < > : \" / \\ | ? *";
    return !name.empty() && (name.front() == ' ' || name.back() == ' ' || name.front() == '.' || name.back() == '.') ? "a name cannot start or end with a space or a dot" : "";
}
std::string GameMod::nameOf(const fs::path& folder) {
    std::optional<Bytes> b;
    std::string ignored;
    if (readWhole(nameFile(folder), b, ignored) && b) {
        const std::string text(b->begin(), b->end());
        JsonParser p{text};
        const Json j = p.value();
        if (const Json* n = p.ok ? j.get("name") : nullptr; n && !n->s.empty() && nameProblem(n->s).empty()) return n->s;
    }
    return folder.has_filename() ? utf8(folder.filename()) : folder.has_parent_path() && folder.parent_path().has_filename() ? utf8(folder.parent_path().filename()) : "Mod";
}
bool GameMod::setName(const std::string& name, std::string& error) {
    if (error = nameProblem(name); !error.empty()) return false;
    std::error_code ec;
    if (name.empty() || name == utf8(folder_.filename())) {  // (the folder's name: no file)
        if (fs::remove(nameFile(folder_), ec); ec) return error = "cannot write " + utf8(nameFile(folder_)) + " (" + ec.message() + ")", false;
    } else {
        fs::create_directories(nameFile(folder_).parent_path(), ec);
        if (!writeFile(nameFile(folder_), "{\"version\": 1, \"name\": " + quote(name) + "}\n", error)) return false;
    }
    name_ = nameOf(folder_);
    return true;
}

bool GameMod::isMod(const fs::path& folder) {
    // The folders at the top of the game's own paths, and the loader's.
    static const char* const kFolders[] = {"arr", "anim", "campaign", "firegraft", "game", "glue", "hd2", "locales", "music", "portrait",
                                           "rez", "samase", "scripts", "sd", "smk", "sound", "tileset", "triggers", "unit"};
    bool found = false;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code dirError;
        const std::string n = lower(utf8(it->path().filename()));
        if (!it->is_directory(dirError)) {
            if (n == EudProject::kFileName || n.ends_with(".eds")) return false;  // (an EUD project can have such a folder too)
        } else if (std::find(std::begin(kFolders), std::end(kFolders), n) != std::end(kFolders)) {
            found = true;
        }
    }
    return found;
}

bool GameMod::create(const fs::path& folder, GameMod& out, std::string& error) {
    if (!emptyOrNew(folder, error)) return false;
    std::error_code ec;
    fs::create_directories(folder / "arr", ec);
    if (ec) return error = "cannot make the folder " + utf8(folder / "arr") + " (" + ec.message() + ")", false;
    return out.open(folder, error);
}

bool GameMod::open(const fs::path& folder, std::string& error) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) return error = utf8(folder) + " is not a folder", false;
    if (!isMod(folder)) return error = "the folder " + utf8(folder) + " is not a mod: it is an EUD project, or it has no mod files (for example arr/units.dat)", false;
    fs::path f = fs::absolute(folder, ec).lexically_normal();
    if (!f.has_filename()) f = f.parent_path();  // (a separator at the end)
    folder_ = std::move(f);
    name_ = nameOf(folder_);
    seen_.clear(), texts_.reset();
    return true;
}

fs::path GameMod::datFile(const std::string& dat) const { return findIn(findIn(folder_, "arr"), dat + ".dat"); }

bool GameMod::has(const std::string& folder, const std::string& name) const {
    std::error_code ec;
    return fs::is_regular_file(findIn(findIn(folder_, folder), name), ec);
}

const std::vector<std::string>& GameMod::extendedSet() {
    static const std::vector<std::string> set = {"units", "weapons", "flingy", "sprites", "images", "upgrades", "techdata", "portdata", "mapdata", "orders", "buttons"};
    return set;
}

std::vector<std::string> GameMod::extendedGaps(bool* any) const {
    std::vector<std::string> gaps;
    for (const std::string& name : extendedSet()) {
        char head[4] = {};
        std::ifstream in(datFile(name), std::ios::binary);
        if (!in.read(head, 4) || std::string_view(head, 4) != "Dat+") gaps.push_back(name);
    }
    const bool some = gaps.size() < extendedSet().size();
    if (any) *any = some;
    return some ? gaps : std::vector<std::string>{};
}

fs::path GameMod::firegraftFile() const {
    std::error_code ec;
    if (const fs::path f = findIn(findIn(folder_, "samase"), "firegraft.fgp"); fs::is_regular_file(f, ec)) return f.lexically_relative(folder_);
    std::vector<fs::path> all;
    for (fs::directory_iterator it(findIn(folder_, "firegraft"), ec), end; !ec && it != end; it.increment(ec))
        if (lower(utf8(it->path().extension())) == ".fgp") all.push_back(it->path().lexically_relative(folder_));
    return all.empty() ? fs::path() : *std::min_element(all.begin(), all.end());
}
bool GameMod::firegraftCounts() const {
    const std::vector<std::string> gaps = extendedGaps();
    const auto gap = [&](const char* name) { return std::find(gaps.begin(), gaps.end(), name) != gaps.end(); };
    bool any = false;
    extendedGaps(&any);
    return !firegraftFile().empty() && (!any || gap("units") || gap("upgrades") || gap("techdata") || gap("orders") || gap("buttons"));
}
bool GameMod::loadFiregraft(Firegraft& out, std::string& error) const {
    std::optional<Bytes> b;
    const fs::path file = firegraftFile();
    if (file.empty()) return error = "The mod has no .fgp file.", false;
    return readWhole(folder_ / file, b, error) && b && out.load(*b, error);
}

bool GameMod::loadButtons(ButtonSets& sets, std::string& error) {
    Seen& s = seen_["buttons"];
    s.loaded = false;
    std::optional<Bytes> b;
    if (!readWhole(datFile("buttons"), b, error)) return false;
    if (!sets.setModFile(b ? *b : DatTable::extendedFile("buttons"), error)) return error += ". The file stays as it is.", false;
    s.loaded = true, s.bytes = std::move(b);
    return true;
}

bool GameMod::saveButtons(const ButtonSets& sets, std::string& error) {
    const fs::path file = datFile("buttons");
    const auto it = seen_.find("buttons");
    if (it == seen_.end() || !it->second.loaded) return error = utf8(file) + " did not load: not saved, so nothing in it is lost", false;
    Seen& s = it->second;
    const Bytes b = sets.modFile();
    if (s.bytes && *s.bytes == b) return true;
    std::optional<Bytes> now;
    if (!readWhole(file, now, error)) return false;
    if (now != s.bytes) return error = utf8(file) + " was changed by another program: not saved. Close the mod and open it again.", false;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (!writeFile(file, std::string_view(reinterpret_cast<const char*>(b.data()), b.size()), error)) return false;
    s.bytes = b;
    return true;
}

constexpr const char *kJsonTexts = "rez\\stat_txt.json", *kXmlTexts = "rez\\stat_txt.xml";

fs::path GameMod::textFile() const {
    const GameData none;
    const ModFolderFiles files(none, folder_);
    return files.file(languageTarget(files, "rez\\stat_txt.json", kAllLanguages));
}

// The mod loader takes a stat_txt.xml before the .json beside it. False: the mod has one for these players, and a .json does not show.
static bool textsInJson(const ModFolderFiles& files, const std::string& language, std::string& error) {
    for (const std::string& f : {languageFile(language.empty() ? "enUS" : language, kXmlTexts), std::string(kXmlTexts)})
        if (files.has(f)) return error = "The mod has its texts in " + utf8(files.file(f)) + ". To change them here, convert the file to stat_txt.json.", false;
    return true;
}

bool GameMod::textsInXml(const std::string& language) const {
    const GameData none;
    std::string why;
    return !textsInJson(ModFolderFiles(none, folder_), language, why);
}

bool GameMod::textsFromXml(const GameData& data, const ModFolderFiles& files, std::string& error) {
    std::vector<std::string> languages = modLanguages(files);
    languages.push_back(kAllLanguages);
    std::vector<LanguageChange> all;
    for (const std::string& l : languages) {
        const auto place = [&](const char* name) { return l.empty() ? std::string(name) : languageFile(l, name); };
        const std::string from = place(kXmlTexts);
        if (!files.has(from)) continue;
        Bytes xml, game, json;
        bool own = false;
        if (!files.read(from, xml, own, error) || !languageReadGame(data, kJsonTexts, l.empty() ? "enUS" : l, game, error) || !StatTxt::fromXml(xml, game, json, error)) return false;
        all.push_back({place(kJsonTexts), std::move(json)}), all.push_back({from, std::nullopt});
    }
    return putTogether(files, all, true, error);
}

bool GameMod::loadTexts(StatTxt& texts, const GameData& data, std::string& error, const std::string& language, StatTxt* all) {
    texts_.reset();
    if (!textsInJson(ModFolderFiles(data, folder_), language, error)) return false;
    auto l = std::make_shared<LanguageList>();
    const std::string stock = language.empty() ? "enUS" : language;
    if (!languageListRead(data, ModFolderFiles(data, folder_), "rez\\stat_txt.json", language, *l, error) || !texts.loadMod(data, l->start, error, stock)) return false;
    if (all && !all->loadMod(data, language.empty() ? l->file : l->all, error, stock)) return false;
    texts.setTaken(languageListKeys(ModFolderFiles(data, folder_), "rez\\stat_txt.json"));
    texts_ = std::move(l), textsOwn_ = texts_->file.has_value();
    return true;
}

bool GameMod::saveTexts(const StatTxt& texts, std::string& error, const GameData* data) {
    if (!texts_ || !texts.mod()) return error = utf8(textFile()) + " did not load: not saved, so nothing in it is lost", false;
    const GameData none;
    const ModFolderFiles files(data ? *data : none, folder_);
    std::optional<Bytes> want;  // (none: the file that an edit made goes with its last edit)
    if (textsOwn_ || !texts.asLoaded()) want = texts.modFile();
    languageListBack(files.game(), *texts_, want);
    if (want == texts_->file) return true;
    if (!textsInJson(files, texts_->language, error)) return false;
    if (!languageListIsNow(files, *texts_)) return error = utf8(files.file(texts_->place)) + " was changed by another program: not saved. Close the mod and open it again.", false;
    // (with an empty list the plugins would have no entry to count)
    if (!texts_->language.empty() && !texts_->all && (mod_plugins::has(*this, "aice") || mod_plugins::has(*this, "mtl")))
        return error = "First set a text for all languages: the plugins aice and mtl need all entries in rez\\stat_txt.json", false;
    return languageListWrite(files.game(), files, *texts_, want, false, error, texts.added());
}

bool GameMod::extend(const std::vector<DatTable*>& tables, std::string& error) {
    std::error_code ec;
    Firegraft fire;
    const bool useFire = firegraftCounts();
    if (useFire) {
        if (!loadFiregraft(fire, error)) return false;
        const auto gaps = extendedGaps();
        for (const char* name : {"units", "upgrades", "techdata", "orders", "buttons"})
            if (!gaps.empty() && std::find(gaps.begin(), gaps.end(), name) == gaps.end())
                return error = std::string(name) + ".dat has requirements or buttons, and so has " + utf8(firegraftFile()) + ". Remove one of them.", false;
    }
    const DatTable* units = nullptr;
    std::vector<std::pair<DatTable*, DatTable>> made;
    for (const std::string& name : extendedSet()) {
        if (name == "mapdata" || name == "buttons") continue;
        const auto it = std::find_if(tables.begin(), tables.end(), [&](const DatTable* t) { return t && t->schema().name == name; });
        if (it == tables.end() || !seen_[name].loaded) return error = name + ".dat did not open.", false;
        if (!units) units = *it;  // (the first of the set)
        made.push_back({*it, **it});
        if (!made.back().second.makeExtended(*units, error)) return false;
    }
    ButtonSets sets;
    if (useFire) {
        if (!sets.setModFile(DatTable::extendedFile("buttons"), error)) return false;
        const auto table = [&](const char* name) -> DatTable& {
            return std::find_if(made.begin(), made.end(), [&](const auto& m) { return m.first->schema().name == name; })->second;
        };
        if (!fire.into(table("units"), table("upgrades"), table("techdata"), table("orders"), sets, error)) return false;
    }
    // The two files that StarDraft has no table for.
    std::vector<std::pair<fs::path, Bytes>> others;
    for (const char* name : {"mapdata", "buttons"}) {
        std::optional<Bytes> b;
        if (!readWhole(datFile(name), b, error)) return false;
        if (b && DatTable::isExtended(*b)) continue;
        others.push_back({datFile(name), useFire && std::string(name) == "buttons" ? sets.modFile() : DatTable::extendedFile(name, b.value_or(Bytes{}))});
        if (b && (std::string(name) == "buttons" || b->size() < 260 || b->size() % 4 || b->size() > 65536 * 4)) return error = std::string(name) + ".dat is in a format that StarDraft 2 does not know.", false;
    }
    // Each file as the mod last had it, before the first write: another program can have changed one.
    std::vector<std::pair<fs::path, std::optional<Bytes>>> before;
    for (const auto& [table, extended] : made) {
        const std::string& name = table->schema().name;
        std::optional<Bytes> now;
        if (!readWhole(datFile(name), now, error)) return false;
        if (now != seen_[name].bytes) return error = utf8(datFile(name)) + " was changed by another program. Close the mod and open it again.", false;
        before.push_back({datFile(name), std::move(now)});
    }
    for (const auto& [file, b] : others) {
        std::optional<Bytes> now;
        if (!readWhole(file, now, error)) return false;
        before.push_back({file, std::move(now)});
    }
    const std::map<std::string, Seen> seen = seen_;
    auto write = [&](const fs::path& file, const Bytes& b, std::string& err) {
        return writeFile(file, std::string_view(reinterpret_cast<const char*>(b.data()), b.size()), err);
    };
    fs::create_directories(datFile("units").parent_path(), ec);
    bool ok = true;
    for (const auto& [file, b] : others) ok = ok && write(file, b, error);
    for (const auto& [table, extended] : made) ok = ok && saveTable(extended, error);
    if (!ok) {  // a part of a set does not start: the files go back
        std::string ignored;
        for (const auto& [file, old] : before) {
            std::optional<Bytes> now;
            if (!readWhole(file, now, ignored) || now == old) continue;
            if (old) write(file, *old, ignored);
            else fs::remove(file, ec);
        }
        seen_ = seen;
        return false;
    }
    for (auto& [table, extended] : made) *table = std::move(extended);
    for (auto& [file, b] : others)
        if (file == datFile("buttons")) seen_["buttons"].bytes = std::move(b);
    return true;
}

// What Samase misses, for an error: "Samase needs ... units.dat, orders.dat".
static std::string gapsText(const std::vector<std::string>& gaps) {
    std::string s = "Samase takes files in its extended format only when all of them are. Missing or not extended: ";
    for (size_t i = 0; i < gaps.size(); ++i) s += (i ? ", " : "") + gaps[i] + ".dat";
    return s;
}

GameMod::DatKind GameMod::datKind(const Bytes& file, const DatSchema& schema) {
    if (DatTable::isExtended(file)) return DatKind::Extended;
    return file.size() == schema.fileSize ? DatKind::Classic : DatKind::Unknown;
}

bool GameMod::loadTable(DatTable& table, std::string& error) {
    const std::string& dat = table.schema().name;
    Seen& s = seen_[dat];
    s.loaded = false;
    const fs::path file = datFile(dat);
    std::optional<Bytes> b;
    if (!readWhole(file, b, error)) return false;
    if (b) {
        const DatKind kind = datKind(*b, table.schema());
        if (kind == DatKind::Extended && !table.setExtended(*b, error)) return error += ". The file stays as it is.", false;
        if (kind == DatKind::Unknown)
            return error = dat + ".dat is " + std::to_string(b->size()) + " bytes, not " + std::to_string(table.schema().fileSize) +
                           ". The file stays as it is.", false;
        if (kind == DatKind::Classic) table.setBytes(*b);
    } else {
        table.setBytes(table.stockBytes());
    }
    s.own |= b && (!s.bytes || *s.bytes != *b);  // (a file that a save made is not the mod's own, also when it loads again)
    s.loaded = true, s.bytes = std::move(b);
    return true;
}

bool GameMod::saveTable(const DatTable& table, std::string& error) {
    const std::string& dat = table.schema().name;
    const fs::path file = datFile(dat);
    const auto it = seen_.find(dat);
    if (it == seen_.end() || !it->second.loaded) return error = utf8(file) + " did not load: not saved, so nothing in it is lost", false;
    Seen& s = it->second;
    const bool keep = s.own || table.extended() || table.bytes() != table.stockBytes();  // (the file that the table should have)
    if (keep ? s.bytes && *s.bytes == table.bytes() : !s.bytes) return true;
    std::optional<Bytes> now;
    if (!readWhole(file, now, error)) return false;
    if (now != s.bytes) return error = utf8(file) + " was changed by another program: not saved. Close the mod and open it again.", false;
    std::error_code ec;
    if (!keep) {
        fs::remove(file, ec);
        if (ec) return error = "cannot remove " + utf8(file) + " (" + ec.message() + ")", false;
        s.bytes.reset();
        return true;
    }
    fs::create_directories(file.parent_path(), ec);
    if (!writeFile(file, std::string_view(reinterpret_cast<const char*>(table.bytes().data()), table.bytes().size()), error)) return false;
    s.bytes = table.bytes();
    return true;
}

namespace {
fs::path mapsFile(const fs::path& folder) { return folder / ".stardraft" / "maps.json"; }
bool isMapFile(const fs::path& f) {
    const std::string ext = lower(utf8(f.extension()));
    return ext == ".scx" || ext == ".scm";
}
bool sameFile(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return a == b || lower(utf8(a.lexically_normal())) == lower(utf8(b.lexically_normal())) || fs::equivalent(a, b, ec);
}
// The paths in maps.json as they are written there. No file: none. False: it cannot be read, and nothing writes it.
fs::path mapPath(const fs::path& folder, const std::string& written) {
    const fs::path p(std::u8string(written.begin(), written.end()));
    return (p.is_absolute() ? p : folder / p).lexically_normal();
}
bool readMaps(const fs::path& folder, std::vector<std::string>& out, std::string& error) {
    std::optional<Bytes> b;
    if (!readWhole(mapsFile(folder), b, error)) return false;
    if (!b) return true;
    const std::string text(b->begin(), b->end());
    JsonParser p{text};
    const Json j = p.value();
    const Json* list = p.ok ? j.get("maps") : nullptr;
    if (!list || j.integer("version", 1) > 1) return error = utf8(mapsFile(folder)) + " is not valid", false;
    if (std::any_of(list->items.begin(), list->items.end(), [](const Json& m) { return !validUtf8(m.s); }))
        return error = utf8(mapsFile(folder)) + " is not valid", false;
    for (const Json& m : list->items)
        if (!m.s.empty()) out.push_back(m.s);
    return true;
}
bool writeMaps(const fs::path& folder, const std::vector<std::string>& maps, std::string& error) {
    std::string o = "{\"version\": 1, \"maps\": [";
    for (size_t i = 0; i < maps.size(); ++i) o += (i ? ",\n  " : "\n  ") + quote(maps[i]);
    std::error_code ec;
    fs::create_directories(mapsFile(folder).parent_path(), ec);
    return writeFile(mapsFile(folder), o + "\n]}\n", error);
}
}  // namespace

std::vector<GameMod::Map> GameMod::maps() const {
    std::vector<Map> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder_, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (utf8(it->path().filename()).starts_with(".")) {
            if (it->is_directory(e)) it.disable_recursion_pending();
        } else if (isMapFile(it->path()) && it->is_regular_file(e)) {
            out.push_back({it->path(), true, true});
        }
    }
    std::vector<std::string> list;
    std::string ignored;
    readMaps(folder_, list, ignored);
    for (const std::string& s : list) {
        const fs::path p = mapPath(folder_, s);
        if (std::any_of(out.begin(), out.end(), [&](const Map& m) { return sameFile(m.path, p); })) continue;
        out.push_back({p, false, fs::is_regular_file(p, ec)});
    }
    std::stable_sort(out.begin(), out.end(), [](const Map& a, const Map& b) { return lower(utf8(a.path.filename())) < lower(utf8(b.path.filename())); });
    return out;
}

bool GameMod::addMap(const fs::path& map, std::string& error) const {
    std::error_code ec;
    const fs::path p = fs::absolute(map, ec).lexically_normal();
    for (const Map& m : maps())
        if (sameFile(m.path, p)) return true;
    std::vector<std::string> list;
    if (!readMaps(folder_, list, error)) return false;
    const fs::path from = p.lexically_relative(folder_);
    const std::u8string s = (from.empty() ? p : from).generic_u8string();
    list.push_back(std::string(s.begin(), s.end()));
    return writeMaps(folder_, list, error);
}

bool GameMod::removeMap(const fs::path& map, std::string& error) const {
    std::vector<std::string> list;
    if (!readMaps(folder_, list, error)) return false;
    if (!std::erase_if(list, [&](const std::string& s) { return sameFile(mapPath(folder_, s), map); })) return true;
    return writeMaps(folder_, list, error);
}

bool GameMod::exportTo(const fs::path& to, ExportReport& report, std::string& error) const {
    report = {};
    if (isInside(to, folder_)) return error = "select a folder outside the mod folder", false;
    if (!emptyOrNew(to, error)) return false;
    // The list first: an error in the walk stops the export before it writes a file.
    std::vector<fs::path> files;
    std::error_code ec;
    fs::recursive_directory_iterator it(folder_, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code typeError;
        if (utf8(it->path().filename()).starts_with(".") || it->is_symlink(typeError)) {
            if (it->is_directory(typeError)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(typeError)) files.push_back(it->path().lexically_relative(folder_));
    }
    if (ec) return error = "cannot read the folder " + utf8(folder_) + " (" + ec.message() + ")", false;
    if (files.empty()) return error = "the mod has no files yet: change a value first", false;
    std::sort(files.begin(), files.end());
    for (const fs::path& f : files) {
        fs::create_directories((to / f).parent_path(), ec);
        if (!ec) fs::copy_file(folder_ / f, to / f, ec);
        if (ec) return error = "cannot copy " + utf8(f) + " (" + ec.message() + ")", false;
        ++report.files;
    }
    for (const DatSchema& schema : DatSchema::all()) {
        std::optional<Bytes> b;
        if (readWhole(datFile(schema.name), b, error) && b && datKind(*b, schema) == DatKind::Unknown)
            report.notes.push_back("arr/" + schema.name + ".dat is " + std::to_string(b->size()) + " bytes, not " + std::to_string(schema.fileSize) +
                                   ": the game cannot use it");
    }
    if (const auto gaps = startGaps(); !gaps.empty()) report.notes.push_back(gapsText(gaps));
    error.clear();
    return true;
}

// (A classic images.dat of the game's size is right beside extended files: a released mod has that.)
std::vector<std::string> GameMod::startGaps() const {
    auto gaps = extendedGaps();
    std::error_code ec;
    if (const DatSchema* s = DatSchema::find("images"); s && fs::file_size(datFile("images"), ec) == s->fileSize && !ec) std::erase(gaps, "images");
    return gaps;
}

bool GameMod::canStart(std::string& why) const {
    const auto gaps = startGaps();
    if (!gaps.empty()) why = gapsText(gaps);
    return gaps.empty();
}

bool GameMod::pack(const fs::path& loader, const fs::path& program, std::string& error, const std::function<void(const std::string&)>& onLine) const {
    if (!canStart(error)) return false;
    if (isInside(program, folder_)) return error = "select a folder outside the mod folder", false;
    std::error_code ec;
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    const fs::path temp = fs::temp_directory_path(ec) / ("stardraft-mod-" + std::to_string(static_cast<long long>(stamp)));
    if (ec || !fs::create_directory(temp, ec)) return error = "cannot make a temporary folder", false;
    const fs::path copy = temp / (folder_.has_filename() ? folder_.filename() : fs::path("Mod"));  // (a mod at the root of a drive has no name)
    ExportReport report;
    bool ok = exportTo(copy, report, error);
    if (ok) {
        const bool there = fs::exists(program, ec);
        const auto before = there ? fs::last_write_time(program, ec) : fs::file_time_type{};
        const int code = runProcess(mod_loader::packArgs(loader, copy, program, name()), loader.parent_path(), [&](const std::string& line) {
            if (!line.empty()) error = line;
            if (onLine) onLine(line);
        });
        ok = code == 0 && fs::is_regular_file(program, ec) && (!there || fs::last_write_time(program, ec) != before);
        if (ok) error.clear();
        else if (error.empty()) error = "Samase did not make the program (exit " + std::to_string(code) + ")";
    }
    fs::remove_all(temp, ec);  // (made above)
    return ok;
}

}  // namespace stardraft
