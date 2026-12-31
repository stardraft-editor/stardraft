// The language that the pages of a mod's tab show and change (docs/spec/game-mods.md SCR-243): one choice for each open mod, and the
// picker that the pages share: modLanguageFace paints it and modLanguageAsk is its click. A code ("koKR"), or kAllLanguages.
// The model is stardraft/mod_languages.h.

#include "stardraft/mod_languages.h"

bool modSettingPick(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, const std::string& now, std::string& out);
void sdlStepPick(const std::function<void(draw::Rect)>& click, draw::Rect r, int by);  // (sdl_data_extras.inc)
bool modLanguageCommit();  // (the program: what is being typed goes into the mod first. False: it cannot, and a box said why)
void modFilesRepaint();

struct ModLanguageState {
    std::map<fs::path, std::string> chosen;  // by the mod's folder
    std::vector<stardraft::GameLanguage> game;
    uint64_t gameOf = 0;
};
ModLanguageState gModLanguage;

std::string modLanguageOf(const fs::path& folder) {
    const auto it = gModLanguage.chosen.find(folder);
    return it == gModLanguage.chosen.end() ? std::string(stardraft::kAllLanguages) : it->second;
}
std::string modLanguage() {
    const stardraft::GameMod* mod = activeGameMod();
    return mod ? modLanguageOf(mod->folder()) : std::string(stardraft::kAllLanguages);
}
void modLanguageForget(const fs::path& folder) { gModLanguage.chosen.erase(folder); }
std::wstring modLanguageLabel(const std::string& language) { return language.empty() ? tr(L"All languages") : widen(stardraft::languageName(language)); }

// All languages, the game's, then others that the mod has files for.
std::vector<ListPickItem> modLanguageItems() {
    std::vector<ListPickItem> out{{tr(L"All languages"), L"", stardraft::kAllLanguages}};
    const GameData& data = shellState().data;
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !data.isOpen()) return out;
    if (gModLanguage.game.empty() || gModLanguage.gameOf != data.generation()) gModLanguage.game = stardraft::gameLanguages(data.listFiles()), gModLanguage.gameOf = data.generation();
    for (const auto& l : gModLanguage.game) out.push_back({widen(l.name), L"", l.code});
    for (const std::string& l : stardraft::modLanguages(stardraft::ModFolderFiles(data, mod->folder())))
        if (std::none_of(out.begin(), out.end(), [&](const ListPickItem& i) { return i.value == l; })) out.push_back({modLanguageLabel(l), L"", l});
    return out;
}
// The pages show `language`. It writes nothing but what was being typed, which goes to the language before.
bool modLanguageSet(const std::string& language) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return false;
    const std::string was = modLanguageOf(mod->folder());
    if (was == language) return true;
    if (!modLanguageCommit()) return false;
    // (a text that the mod did not take: a box said why)
    if (dataState().mod == mod && dataExtras().unsaved[kExtraStrings] &&
        !shellAskYesNo(tr(L"The changed text is not in the mod. Discard it?"), tr(L"Change language"), tr(L"Discard text"), tr(L"Cancel")))
        return false;
    if (dataState().mod == mod && modSoundsOn() && gModSounds.unsaved &&
        !shellAskYesNo(tr(L"The changed sound list is not in the mod. Discard the changes?"), tr(L"Change language"), tr(L"Discard changes"), tr(L"Cancel")))
        return false;
    gModLanguage.chosen[mod->folder()] = language;
    std::string why;
    const bool noTexts = dataState().mod == mod && !dataExtras().textWhy.empty();  // (the Strings tab says why; the Screens page has its own texts)
    if (!dataModLanguageChanged(why) && !noTexts) {
        std::string none;
        gModLanguage.chosen[mod->folder()] = was, dataModLanguageChanged(none);
        shellErrorBox(trMessage(why), tr(L"Could not read the texts of the language"));
    }
    modFilesRepaint();
    return modLanguageOf(mod->folder()) == language;
}
void modLanguageFace(draw::Canvas& c, draw::Rect r, bool over) { kitpaint::drawPickFace(c, r, modLanguageLabel(modLanguage()), false, over); }
void modLanguageAsk(const draw::View& from, draw::Rect r) {
    std::string to = modLanguage();
    if (modSettingPick(from, r, tr(L"Language"), modLanguageItems(), to, to)) modLanguageSet(to);
}
// The wheel over the picker: the language `by` places before the one in use in its list.
void modLanguageStep(const draw::View& from, int by) {
    sdlStepPick([&from](draw::Rect r) { modLanguageAsk(from, r); }, {}, by);
}
