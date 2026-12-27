#pragma once
// The languages of StarCraft: Remastered in a mod (docs/spec/game-mods.md SCR-240). A mod can have a file for one language, in
// `locales\<language>\Assets\<path>`, and a plain one, `<path>`, for all of them. The loader takes the language's own, the plain one, the one of
// another language, the same without HD2\ or SD\, then the game's. In which order it asks the other languages is not known.
// A `language` here is a code ("koKR"), or one of the two below. Each call reads the disk again, so a worker can do it.

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "stardraft/mod_files.h"
#include "stardraft/ui_screen.h"

namespace stardraft {

inline constexpr const char* kAllLanguages = "";
inline constexpr const char* kEnglishFirst = "*";  // the mod's English file, else the plain one: what an English player sees, and where a change goes

struct GameLanguage {
    std::string code, name;  // "koKR", and its name in its own language (UTF-8)
};
// The languages in the names of the game's files (GameData::listFiles), English first, then by code.
std::vector<GameLanguage> gameLanguages(const std::vector<std::string>& gameNames);
std::string languageName(const std::string& code);  // (a code that is not known: the code)
// The languages that the mod has files for, by code.
std::vector<std::string> modLanguages(const ModFolderFiles& files);
std::string languageFile(const std::string& language, const std::string& name);  // locales\<language>\Assets\<name>

// Which file of the mod a player of `language` gets for the game's file `name`.
struct LanguagePlace {
    enum class Who { Own, All, Other, Game } who = Who::Game;
    std::string name;  // the file in the mod (empty: the mod has none, the game's shows)
};
LanguagePlace languagePlace(const ModFolderFiles& files, const std::string& name, const std::string& language);
// Where a change goes: for all languages the plain file, or the English one when the mod has that one only.
std::string languageTarget(const ModFolderFiles& files, const std::string& name, const std::string& language);
// The game's own file for a player of `language`; English when it is not installed.
bool languageReadGame(const GameData& game, const std::string& name, const std::string& language, Bytes& out, std::string& error);

// --- Whole files (a story text, a map, a sound) ---
struct LanguageChange {
    std::string name;             // the game's name
    std::optional<Bytes> bytes;   // none: the mod's file goes
};
// These files as they are named, all or none.
bool putTogether(const ModFolderFiles& files, const std::vector<LanguageChange>& changes, bool keepOld, std::string& error);
// All changes, or none and `error`. For all languages, a language's file that is a copy of the plain one changes too, but not one that a change of the
// plain file made the same (it stays as it is while StarDraft runs, so Undo leaves it too). For one language, the mod must have the plain files: else
// players of the other languages would get this one.
bool languageWrite(const ModFolderFiles& files, const std::vector<LanguageChange>& changes, const std::string& language, std::string& error);
// What languageWrite writes, by place in the mod; it writes nothing.
bool languageChanges(const ModFolderFiles& files, const std::vector<LanguageChange>& changes, const std::string& language, std::vector<LanguageChange>& all, std::string& error);
// The version before the last change (ModFolderFiles::restore), with the same rules.
bool languageRestore(const ModFolderFiles& files, const std::string& name, const std::string& language, std::string& error);

// --- Lists of texts (rez\stat_txt.json, rez\RC3.json) ---
struct LanguageList {
    std::string name, language;
    std::string place;           // where a change goes
    std::optional<Bytes> file;   // what the disk has there
    std::optional<Bytes> start;  // the list to show and to change: `file`, or what a new one starts with (none: the game's texts alone)
    std::optional<Bytes> all;    // one language: the list for all languages (none: the mod has none)
};
bool languageListRead(const GameData& game, const ModFolderFiles& files, const std::string& name, const std::string& language, LanguageList& out, std::string& error);
// The keys in all lists `name` of the mod: a new text needs another one.
std::set<std::string> languageListKeys(const ModFolderFiles& files, const std::string& name);
// The disk still has what `list` was read from.
bool languageListIsNow(const ModFolderFiles& files, const LanguageList& list);
// Takes the texts out of `want` that are the game's in English now, when the language's own are not installed and the mod has no text for all
// languages: the game has them in the language. (No text is left: no file.)
void languageListBack(const GameData& game, const LanguageList& list, std::optional<Bytes>& want);
// `want` in the place of the list (none: the file goes), and `list` is the new one. All files change, or none and `error`.
// For all languages, the texts in the languages' own lists that were the same change too: a translation stays. For one language, a mod with
// no plain list gets one: a copy of the English one, or an empty list, with which the other languages keep their texts;
// and a key that is in no list and not in the game's goes into all of them. What a change left as it was, and which lists had no text, is
// known for each mod while StarDraft runs: a translation that was the same for a while stays, and Undo leaves no text where there was none.
// `created`: the keys of new entries, whose texts go into all lists, also in the place of one that is left there from another entry.
bool languageListWrite(const GameData& game, const ModFolderFiles& files, LanguageList& list, const std::optional<Bytes>& want, bool keepOld, std::string& error, const std::set<std::string>& created = {});

// The screens of the mod (rez\*.ui.json, each language's too) in which a control of the game is missing (uiMissing): a sentence for each file.
std::vector<std::string> screenProblems(const ModFolderFiles& files);
// Which controls of the mod's screen `place` stand for one of the game's (UiScreen::standIns): .stardraft\screens.json. `file`: the screen's
// file as it is (null: the mod has none).
void screenStandInsRead(const ModFolderFiles& files, const std::string& place, const Bytes& file, const UiScreen& game, UiScreen& screen);
// After a change of the screen: the version before it, and the one of now. No version has any: no file.
struct ScreenVersion {
    const Bytes* file;
    const UiScreen* screen;
};
bool screenStandInsWrite(const ModFolderFiles& files, const std::string& place, const std::vector<ScreenVersion>& versions, std::string& error);

}  // namespace stardraft
