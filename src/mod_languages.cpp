#include "stardraft/mod_languages.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string_view>

#include "file_write.h"
#include "stardraft/game_data.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

constexpr const char* kEnglish = "enUS";
constexpr const char* kEmptyList = "[\n]\n";
const GameLanguage kNames[] = {
    {"enUS", "English"},
    {"deDE", "Deutsch"},
    {"esES", "Espa\xC3\xB1ol (Espa\xC3\xB1" "a)"},
    {"esMX", "Espa\xC3\xB1ol (Latinoam\xC3\xA9rica)"},
    {"frFR", "Fran\xC3\xA7" "ais"},
    {"itIT", "Italiano"},
    {"jaJP", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"},
    {"koKR", "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4"},
    {"plPL", "Polski"},
    {"ptBR", "Portugu\xC3\xAAs (Brasil)"},
    {"ruRU", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9"},
    {"zhCN", "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87"},
    {"zhTW", "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87"},
};

std::string lowerName(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// "kokr" as "koKR". Empty: not a language (the game has locales\NOLA too).
std::string codeOf(const std::string& folder, bool exact) {
    if (folder.size() != 4 || !std::all_of(folder.begin(), folder.end(), [](unsigned char c) { return c < 128 && std::isalpha(c); })) return {};
    std::string s = lowerName(folder);
    s[2] = char(std::toupper(static_cast<unsigned char>(s[2]))), s[3] = char(std::toupper(static_cast<unsigned char>(s[3])));
    const bool known = std::any_of(std::begin(kNames), std::end(kNames), [&](const GameLanguage& l) { return l.code == s; });
    return known || (exact && s == folder) ? s : std::string();
}
bool oneLanguage(const std::string& language) { return language != kAllLanguages && language != kEnglishFirst; }

std::optional<Bytes> ownBytes(const ModFolderFiles& files, const std::string& name, bool& ok, std::string& error) {
    Bytes b;
    bool mod = false;
    if (name.empty() || !files.has(name)) return std::nullopt;
    if (!files.read(name, b, mod, error)) return ok = false, std::nullopt;
    return b;
}
// All files, or none: what is written already goes back.
}  // namespace

bool putTogether(const ModFolderFiles& files, const std::vector<LanguageChange>& changes, bool keepOld, std::string& error) {
    std::vector<LanguageChange> was;
    for (const LanguageChange& c : changes) {
        bool ok = true;
        was.push_back({c.name, ownBytes(files, c.name, ok, error)});
        if (!ok) return false;
    }
    const auto put = [&](const LanguageChange& c, std::string& e) { return c.bytes ? files.write(c.name, *c.bytes, e, keepOld) : files.reset(c.name, e, keepOld); };
    for (size_t i = 0; i < changes.size(); ++i) {
        if (put(changes[i], error)) continue;
        std::string none;
        for (size_t k = i + 1; k-- > 0;) put(was[k], none);
        return false;
    }
    return true;
}

namespace {

bool plainThere(const ModFolderFiles& files, const std::string& name, std::string& error) {
    return files.has(name) || (error = "First set this file for all languages: " + name, false);
}
// The languages' own files for `name`, but the one at `base`.
std::vector<std::string> languageFiles(const ModFolderFiles& files, const std::string& name, const std::string& base) {
    std::vector<std::string> out;
    for (const std::string& l : modLanguages(files))
        if (const std::string f = languageFile(l, name); lowerName(f) != lowerName(base) && files.has(f)) out.push_back(f);
    return out;
}
// What the changes for all languages left as it was in the languages' own files, for each mod while the program runs. (A mod's texts are read
// again when a language is selected or its data is: what one reading knows is not enough.)
struct KeptText {
    std::optional<std::string> text;   // the translation (none: the list did not have the text)
    std::optional<std::string> plain;  // with none: the text for all languages then
    bool operator==(const KeptText&) const = default;
};
using KeptTexts = std::map<std::pair<std::string, std::string>, KeptText>;  // by file and key
struct Kept {
    KeptTexts texts;
    std::map<std::string, std::pair<size_t, size_t>> files;  // a whole file: its size and hash
};
std::mutex gKeptLock;  // (story texts and maps are written on a worker)
Kept& keptOf(const ModFolderFiles& files) {
    static std::map<fs::path, Kept> all;
    std::error_code ec;
    const fs::path at = fs::weakly_canonical(files.folder(), ec);
    return all[ec ? files.folder() : at];
}
std::pair<size_t, size_t> stampOf(const Bytes& b) { return {b.size(), std::hash<std::string_view>{}({reinterpret_cast<const char*>(b.data()), b.size()})}; }
bool isKept(const ModFolderFiles& files, const std::string& place, const Bytes& b) {
    const std::lock_guard lock(gKeptLock);
    const auto& all = keptOf(files).files;
    const auto it = all.find(lowerName(place));
    return it != all.end() && it->second == stampOf(b);
}
void keep(const ModFolderFiles& files, const std::string& place, const Bytes* b) {
    const std::lock_guard lock(gKeptLock);
    auto& all = keptOf(files).files;
    if (b) all[lowerName(place)] = stampOf(*b);
    else all.erase(lowerName(place));
}

// The files of the languages that are copies of the one at `base`. The others that are the same as it is (or as `next`, what it becomes) are no copies.
bool copiesOf(const ModFolderFiles& files, const std::string& name, const std::string& base, const std::optional<Bytes>& next, std::vector<std::string>& out, bool& others, std::string& error) {
    bool ok = true;
    const auto was = ownBytes(files, base, ok, error);
    others = false;
    for (const std::string& f : languageFiles(files, name, base)) {
        const auto b = ownBytes(files, f, ok, error);
        if (!ok) return false;
        if (was && b == was && !isKept(files, f, *b)) {
            out.push_back(f);
            continue;
        }
        others = true;
        if (b && b == next) keep(files, f, &*b);
    }
    return ok;
}

bool readTexts(const std::optional<Bytes>& b, UiTexts& out, std::string& error) { return !b || out.read(*b, error); }
UiTexts gameTexts(const GameData& game, const std::string& name, const std::string& language) {
    UiTexts t;
    Bytes b;
    std::string none;
    if (game.readFileOffThread(languageFile(language, name), b, none)) t.read(b, none);
    return t;
}

}  // namespace

std::string languageName(const std::string& code) {
    for (const GameLanguage& l : kNames)
        if (l.code == code) return l.name;
    return code;
}
std::vector<GameLanguage> gameLanguages(const std::vector<std::string>& gameNames) {
    std::set<std::string> codes;
    for (const std::string& n : gameNames) {
        if (n.size() < 20 || lowerName(n.substr(0, 8)) != "locales\\" || lowerName(n.substr(12, 8)) != "\\assets\\") continue;
        if (const std::string c = codeOf(n.substr(8, 4), true); !c.empty()) codes.insert(c);
    }
    std::vector<GameLanguage> out;
    if (codes.erase(kEnglish)) out.push_back({kEnglish, languageName(kEnglish)});
    for (const std::string& c : codes) out.push_back({c, languageName(c)});
    return out;
}
std::string languageFile(const std::string& language, const std::string& name) { return "locales\\" + language + "\\Assets\\" + name; }

std::vector<std::string> modLanguages(const ModFolderFiles& files) {
    std::set<std::string> out;
    std::error_code ec;
    const fs::path at = files.file("locales");
    for (fs::directory_iterator it(at, ec), end; !at.empty() && !ec && it != end; it.increment(ec)) {
        const std::u8string n = it->path().filename().u8string();
        const std::string code = codeOf(std::string(n.begin(), n.end()), true);
        if (code.empty()) continue;
        std::error_code e;
        for (fs::recursive_directory_iterator f(files.file("locales\\" + code + "\\Assets"), fs::directory_options::skip_permission_denied, e), last; !e && f != last; f.increment(e))
            if (std::error_code e2; f->is_regular_file(e2)) {
                out.insert(code);
                break;
            }
    }
    return {out.begin(), out.end()};
}

LanguagePlace languagePlace(const ModFolderFiles& files, const std::string& name, const std::string& language) {
    using Who = LanguagePlace::Who;
    const std::string english = languageFile(kEnglish, name);
    if (language == kEnglishFirst) return files.has(english) ? LanguagePlace{Who::Own, english} : files.has(name) ? LanguagePlace{Who::All, name} : LanguagePlace{};
    if (oneLanguage(language))
        if (const std::string own = languageFile(language, name); files.has(own)) return {Who::Own, own};
    if (files.has(name)) return {Who::All, name};
    // (English for what is not known: which one of several the loader takes)
    if (files.has(english)) return {language == kAllLanguages ? Who::All : Who::Other, english};
    if (oneLanguage(language)) {
        if (const auto others = languageFiles(files, name, ""); others.size() == 1) return {Who::Other, others[0]};
        const std::string l = lowerName(name.substr(0, 4));
        if (l == "hd2\\" || l.starts_with("sd\\")) return languagePlace(files, name.substr(l == "hd2\\" ? 4 : 3), language);
    }
    return {};
}
std::string languageTarget(const ModFolderFiles& files, const std::string& name, const std::string& language) {
    if (oneLanguage(language)) return languageFile(language, name);
    const std::string english = languageFile(kEnglish, name);
    return files.has(english) && (language == kEnglishFirst || !files.has(name)) ? english : name;
}
bool languageReadGame(const GameData& game, const std::string& name, const std::string& language, Bytes& out, std::string& error) {
    if (oneLanguage(language) && game.readFileOffThread(languageFile(language, name), out, error)) return true;
    for (const std::string& from : {languageFile(kEnglish, name), "SD\\" + name, name})
        if (game.readFileOffThread(from, out, error)) return true;
    return false;
}

bool languageChanges(const ModFolderFiles& files, const std::vector<LanguageChange>& changes, const std::string& language, std::vector<LanguageChange>& all, std::string& error) {
    all.clear();
    for (const LanguageChange& c : changes) {
        const std::string to = languageTarget(files, c.name, language);
        if (!c.bytes && !files.has(to)) continue;
        // (the mod has the English file only, which all players get: it is the plain one too from now on, so that the others keep it)
        if (const std::string english = languageFile(kEnglish, c.name); oneLanguage(language) && c.bytes && !files.has(c.name) && files.has(english)) {
            bool ok = true;
            auto now = ownBytes(files, english, ok, error);
            if (!ok) return false;
            all.push_back({c.name, std::move(now)});
        } else if (oneLanguage(language) && !plainThere(files, c.name, error)) {
            return false;
        }
        all.push_back({to, c.bytes});
        if (oneLanguage(language)) keep(files, to, nullptr);  // (the user's own now)
        if (language != kAllLanguages) continue;
        std::vector<std::string> copies;
        bool others = false;
        if (!copiesOf(files, c.name, to, c.bytes, copies, others, error)) return false;
        if (!c.bytes && others) return error = "First reset this file for each language: " + c.name, false;
        for (std::string& f : copies) all.push_back({std::move(f), c.bytes});
    }
    return true;
}
bool languageWrite(const ModFolderFiles& files, const std::vector<LanguageChange>& changes, const std::string& language, std::string& error) {
    std::vector<LanguageChange> all;
    return languageChanges(files, changes, language, all, error) && putTogether(files, all, true, error);
}
bool languageRestore(const ModFolderFiles& files, const std::string& name, const std::string& language, std::string& error) {
    const std::string at = languageTarget(files, name, language);
    if (oneLanguage(language) && !plainThere(files, name, error)) return false;
    std::vector<std::string> copies;
    bool others = false, ok = true;
    if (language == kAllLanguages && !copiesOf(files, name, at, std::nullopt, copies, others, error)) return false;
    if (!files.restore(at, error)) return false;
    const auto now = ownBytes(files, at, ok, error);
    if (language == kAllLanguages && now && ok)
        for (const std::string& f : languageFiles(files, name, at))
            if (std::find(copies.begin(), copies.end(), f) == copies.end() && ownBytes(files, f, ok, error) == now) keep(files, f, &*now);
    std::vector<LanguageChange> all;
    for (std::string& f : copies) all.push_back({std::move(f), now});
    if (ok && putTogether(files, all, true, error)) return true;
    std::string none;
    files.restore(at, none);
    return false;
}

bool languageListRead(const GameData& game, const ModFolderFiles& files, const std::string& name, const std::string& language, LanguageList& out, std::string& error) {
    LanguageList l;
    bool ok = true;
    l.name = name, l.language = language, l.place = languageTarget(files, name, language);
    l.file = l.start = ownBytes(files, l.place, ok, error);
    if (!ok) return false;
    if (oneLanguage(language)) {
        if (l.all = ownBytes(files, languagePlace(files, name, kAllLanguages).name, ok, error); !ok) return false;
        if (!l.file) {
            // What this player sees now: the game's list with the mod's texts on top. (Whether the game adds its own texts to a
            // language's file as it does for the plain one is not known: so the new file has all of them, when they are installed.)
            const auto now = ownBytes(files, languagePlace(files, name, language).name, ok, error);
            if (!ok) return false;
            Bytes own;
            std::string none;
            const bool installed = game.readFileOffThread(languageFile(language, name), own, none);
            l.start = now ? now : installed ? own : Bytes(kEmptyList, kEmptyList + 4);
            UiTexts base, top;
            if (now && installed && base.read(own, none) && top.read(*now, none)) {
                for (const std::string& k : top.keys()) base.set(k, *top.find(k));
                Bytes b;
                if (base.write(b, none)) l.start = std::move(b);
            }
        }
    }
    return out = std::move(l), true;
}
std::set<std::string> languageListKeys(const ModFolderFiles& files, const std::string& name) {
    std::set<std::string> out;
    std::vector<std::string> all = languageFiles(files, name, "");
    all.push_back(name);
    for (const std::string& f : all) {
        bool ok = true;
        std::string none;
        UiTexts t;
        if (const auto b = ownBytes(files, f, ok, none); b && t.read(*b, none)) out.insert(t.keys().begin(), t.keys().end());
    }
    return out;
}
bool languageListIsNow(const ModFolderFiles& files, const LanguageList& list) {
    bool ok = true;
    std::string none;
    if (languageTarget(files, list.name, list.language) != list.place || ownBytes(files, list.place, ok, none) != list.file || !ok) return false;
    return !oneLanguage(list.language) || (ownBytes(files, languagePlace(files, list.name, kAllLanguages).name, ok, none) == list.all && ok);
}
void languageListBack(const GameData& game, const LanguageList& list, std::optional<Bytes>& want) {
    if (!want || !oneLanguage(list.language) || list.language == kEnglish) return;
    Bytes b;
    std::string none;
    if (game.readFileOffThread(languageFile(list.language, list.name), b, none)) return;
    UiTexts now, was, all;
    if (!now.read(*want, none) || !readTexts(list.file, was, none) || !readTexts(list.all, all, none)) return;
    const UiTexts english = gameTexts(game, list.name, kEnglish);
    std::vector<std::string> back;
    for (const std::string& k : now.keys()) {
        const std::string *e = english.find(k), *before = was.find(k);
        if (e && *now.find(k) == *e && !all.find(k) && !(before && *before == *e)) back.push_back(k);
    }
    if (back.empty()) return;
    for (const std::string& k : back) now.erase(k);
    if (now.keys().empty()) want.reset();
    else if (now.write(b, none)) want = std::move(b);
}
bool languageListWrite(const GameData& game, const ModFolderFiles& files, LanguageList& list, const std::optional<Bytes>& want, bool keepOld, std::string& error, const std::set<std::string>& created) {
    if (!languageListIsNow(files, list)) return error = "Another program changed the file", false;
    if (want == list.file) return true;
    const Bytes empty(kEmptyList, kEmptyList + 4);
    std::vector<LanguageChange> all;
    std::optional<Bytes> now = want;
    KeptTexts kept;  // (what this change adds to the mod's, when it is written)
    std::set<std::pair<std::string, std::string>> gone;
    if (oneLanguage(list.language)) {
        const auto others = languageFiles(files, list.name, list.place);
        // A text that nobody had before (a new unit's name, a new control's text) is for all languages.
        std::vector<std::string> fresh;
        UiTexts after, before, shared;
        std::string none;
        if (want && after.read(*want, none) && readTexts(list.start, before, none) && readTexts(list.all, shared, none)) {
            for (const std::string& k : after.keys())
                if (!before.find(k) && (created.contains(k) || !shared.find(k))) fresh.push_back(k);
            for (const std::string& k : after.keys())  // (what the user sets here is no longer what a change left)
                if (const std::string* b = before.find(k); !b || *b != *after.find(k)) gone.insert({lowerName(list.place), k});
            if (!fresh.empty()) {
                const UiTexts english = gameTexts(game, list.name, kEnglish);
                std::erase_if(fresh, [&](const std::string& k) { return english.find(k) != nullptr; });
            }
        }
        const auto withFresh = [&](UiTexts texts, Bytes& out) {
            for (const std::string& k : fresh)
                if (created.contains(k) || !texts.find(k)) texts.set(k, *after.find(k));
            return texts.write(out, error);
        };
        if (!fresh.empty()) {
            Bytes b;
            if (!withFresh(shared, b)) return false;
            all.push_back({list.name, b});
            for (const std::string& f : others) {
                bool mod = false;
                UiTexts texts;
                if (!files.read(f, b, mod, error) || !texts.read(b, error) || !withFresh(texts, b)) return error = f + ": " + error, false;
                all.push_back({f, b});
            }
        } else if (want && !files.has(list.name)) {
            all.push_back({list.name, list.all ? *list.all : empty});
        } else if (!want && others.empty() && files.has(list.name) && list.all == empty) {
            all.push_back({list.name, std::nullopt});
        }
    } else if (list.language == kAllLanguages) {
        const std::vector<std::string> own = languageFiles(files, list.name, list.place);
        if (!want && !own.empty()) now = empty;  // (without it, a language's own list would show in the others)
        if (!own.empty()) {
            UiTexts before, after;
            if (!readTexts(list.file, before, error) || !readTexts(now, after, error)) return false;
            const UiTexts english = gameTexts(game, list.name, kEnglish);
            KeptTexts known;
            {
                const std::lock_guard lock(gKeptLock);
                known = keptOf(files).texts;
            }
            const auto either = [](const std::string* a, const std::string* b) { return a ? a : b; };
            std::set<std::string> keys;
            for (const UiTexts* t : {&before, &after}) keys.insert(t->keys().begin(), t->keys().end());
            for (const std::string& f : own) {
                Bytes b;
                bool mod = false;
                UiTexts texts;
                if (!files.read(f, b, mod, error) || !texts.read(b, error)) return error = f + ": " + error, false;
                const UiTexts local = gameTexts(game, list.name, f.substr(8, 4));
                // The list is in the game's own words of this language, not in the English ones: then these are what a text goes back to.
                int inLocal = 0, inEnglish = 0;
                for (const std::string& k : texts.keys())
                    if (const std::string *l = local.find(k), *e = english.find(k); l && e && *l != *e) inLocal += *texts.find(k) == *l, inEnglish += *texts.find(k) == *e;
                const bool localized = inLocal >= inEnglish;
                const bool part = local.keys().empty() && texts.keys().size() < english.keys().size();  // (the game's texts are not installed: it has the mod's only)
                bool changed = false;
                for (const std::string& k : keys) {
                    const std::string *e = english.find(k), *was = either(before.find(k), e), *to = either(after.find(k), e), *v = texts.find(k), *l = localized && e ? local.find(k) : nullptr;
                    if ((was && to && *was == *to) || (!was && !to)) continue;
                    const std::pair at(lowerName(f), k);
                    if (created.contains(k) && !was && to) {
                        if (!v || *v != *to) texts.set(k, *to), changed = true;
                        gone.insert(at);
                        continue;
                    }
                    const auto own = known.find(at);
                    if (v && own != known.end() && own->second.text == *v) continue;
                    const bool follows = v && ((was && *v == *was) || (l && was && *was == *e && *v == *l));
                    if (v && !follows) kept[at] = {*v, std::nullopt};
                    if (v ? !follows : !to || (e && *to == *e)) continue;  // (a text of its own, or no text to set)
                    changed = true;
                    if (!v) kept[at] = {std::nullopt, was ? std::optional(*was) : std::nullopt};
                    const bool none = v && to && own != known.end() && !own->second.text && own->second.plain == *to;  // (as it was before a change gave it one)
                    if (none) gone.insert(at);
                    if (none || !to || (part && e && *to == *e)) texts.erase(k);
                    else texts.set(k, l && *to == *e ? *l : *to);
                }
                if (!changed) continue;
                if (!texts.write(b, error)) return error = f + ": " + error, false;
                all.push_back({f, std::move(b)});
            }
        }
    }
    if (now != list.file) all.push_back({list.place, now});
    if (!putTogether(files, all, keepOld, error)) return false;
    if (!kept.empty() || !gone.empty()) {
        const std::lock_guard lock(gKeptLock);
        KeptTexts& to = keptOf(files).texts;
        for (const auto& at : gone) to.erase(at);
        for (auto& [at, k] : kept) to[at] = std::move(k);
    }
    return languageListRead(game, files, list.name, list.language, list, error);
}

std::vector<std::string> screenProblems(const ModFolderFiles& files) {
    std::vector<std::string> out;
    for (const auto& e : files.list({})) {
        std::string low = e.name, error;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        const size_t at = low.find_last_of('\\');
        if (!low.ends_with(".ui.json") || at == std::string::npos || !("\\" + low.substr(0, at)).ends_with("\\rez")) continue;
        Bytes mod, game;
        bool own = false;
        UiScreen now, was;
        if (!files.read(e.name, mod, own, error) || !languageReadGame(files.game(), "rez" + e.name.substr(at), kAllLanguages, game, error)) continue;
        if (!UiScreenFile().read(mod, now, error) || !UiScreenFile().read(game, was, error)) continue;
        if (const size_t n = uiMissing(now, was).size()) out.push_back(e.name + ": " + std::to_string(n) + (n == 1 ? " control of the game is missing. This can crash the game." : " controls of the game are missing. This can crash the game."));
    }
    return out;
}

namespace {
fs::path standInsFile(const fs::path& mod) { return mod / ".stardraft" / "screens.json"; }
std::string standInsText(const fs::path& mod) {
    std::ifstream in(standInsFile(mod), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
}  // namespace
void screenStandInsRead(const ModFolderFiles& files, const std::string& place, const Bytes& file, const UiScreen& game, UiScreen& screen) { uiStandInsRead(standInsText(files.folder()), place, uiFileMark(file), game, screen); }
bool screenStandInsWrite(const ModFolderFiles& files, const std::string& place, const std::vector<ScreenVersion>& versions, std::string& error) {
    const fs::path& mod = files.folder();
    const std::string was = standInsText(mod);
    if (was.empty() && std::all_of(versions.begin(), versions.end(), [](const ScreenVersion& v) { return v.screen->standIns.empty(); })) return true;
    std::vector<UiVersion> all;
    for (const ScreenVersion& v : versions) all.push_back({v.file ? uiFileMark(*v.file) : "", v.screen});
    const std::string now = uiStandInsWrite(was, place, all);
    if (now == was) return true;
    std::error_code ec;
    if (now.empty()) return fs::remove(standInsFile(mod), ec), !ec || (error = ec.message(), false);
    fs::create_directories(standInsFile(mod).parent_path(), ec);
    return writeFile(standInsFile(mod), now, error);
}

}  // namespace stardraft
