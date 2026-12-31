// The Campaign page of a game mod's tab (portable view, the SDL program shows it: sdl_mod_files.inc): the missions of the game's
// campaigns, which the mod can have a list of its own for, and the selected one with its tabs: the story before it (views_mod_story.inc), its
// map, the choices in it (views_mod_rows.inc) and its settings of the plugin mtl (views_mod_page.inc).
// The model is stardraft/mod_campaign.h. A worker reads the list; the changes are small files and run at once.

#include "stardraft/mod_campaign.h"
#include "stardraft/mod_languages.h"

void modFilesChanged(const std::string& name);  // (views_mod_files.inc: the mod's file `name` changed)

struct ModCampaignState {
    fs::path folder;
    std::string language;  // `missions` have the stories and maps of its players (views_mod_language.inc)
    std::vector<stardraft::CampaignMission> missions;
    std::string problem;  // why the mod's own mission list cannot be read
    std::string stamp;
    std::chrono::steady_clock::time_point looked;
    bool listed = false, listing = false;
    // What a page of a story text can have, the font colors by their pictures, and where the text goes. `seen` counts the lists that were read.
    stardraft::StoryChoices choices;
    std::map<std::string, uint32_t> colors;
    std::map<std::string, stardraft::UiRect> places;
    std::vector<std::string> films;  // the names of the videos that a cinematic can have (campaignFilms)
    int seen = 0;
    int rev = 0;       // counts the changes made here: a list that was read before one is not taken
    int selected = 0;
    bool own = false, plugin = false;  // the mod has a mission list of its own; the plugin that reads it is on
    bool aise = false;                 // the plugin that saves values is on
    bool waits = false;                // the list changed: its lines are not the ones of `missions` until it was read again
    stardraft::CampaignListLine wanted;  // the new mission's line: selected when it is there
    bool reveal = false;               // the selected one scrolls into view
    bool looking = false, stale = false;  // (modStampLook)
    std::future<void> lister, looker;
};
ModCampaignState gModCampaign;
bool modNeedsPlugin(const char* id) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || (!stardraft::mod_plugins::has(*mod, id) && !modSetPlugin(id, true))) return false;
    (std::string(id) == "aise" ? gModCampaign.aise : gModCampaign.plugin) = true;  // (the page shows it before it reads the mod again)
    return true;
}
struct ModMapPicture {  // the selected mission's map
    std::string key, place;  // the map and the list that it is of; the map alone
    draw::Bitmap bitmap;
    int tilesW = 0, tilesH = 0;
    bool working = false;
    std::future<void> worker;
};
ModMapPicture gModMapPicture;
void modStoryWait();  // (views_mod_story.inc)
void modLensWait();   // (views_mod_lens.inc)
bool sdlModCampaignCommit();  // (sdl_mod_files.inc)
void modCampaignWait() {
    if (gModCampaign.lister.valid()) gModCampaign.lister.wait();
    if (gModCampaign.looker.valid()) gModCampaign.looker.wait();
    if (gModMapPicture.worker.valid()) gModMapPicture.worker.wait();
    modStoryWait();
    modLensWait();
}

// The mod's files that the list is made of, as they are now (modFilesStamp leaves the maps out).
std::string modCampaignStamp(const fs::path& folder) {
    std::string out = "files\n";  // (never empty: an empty stamp is a list to read again)
    std::error_code ec;
    const stardraft::ModFolderFiles files(shellState().data, folder);  // (in any case of letters)
    for (const char* top : {"campaign", "rez", "arr", "locales", "samase", "glue", "interstitials"})
        for (fs::recursive_directory_iterator it(files.file(top), fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e;
            if (it->is_regular_file(e)) out += narrow(it->path().wstring()) + "|" + std::to_string(static_cast<long long>(it->last_write_time(e).time_since_epoch().count())) + "|" + std::to_string(it->file_size(e)) + "\n";
        }
    return out;
}
bool modCampaignList() {
    ModCampaignState& s = gModCampaign;
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !shellState().data.isOpen()) return false;
    if (s.folder != mod->folder()) s.folder = mod->folder(), s.missions.clear(), s.problem.clear(), s.stamp.clear(), s.listed = false, s.looked = {}, s.selected = 0, s.own = s.plugin = s.waits = false, s.wanted = {}, s.language = modLanguageOf(s.folder), ++s.rev;
    const std::string language = modLanguageOf(s.folder);
    if (language != s.language) s.looked = {}, s.stamp.clear();
    const auto t = std::chrono::steady_clock::now();
    if (s.listing || t - s.looked < std::chrono::seconds(2)) return s.listed;
    s.looked = t;
    if (s.listed && !s.stamp.empty() && !s.stale) return modStampLook(s, modCampaignStamp), true;
    s.stale = false, s.listing = true;
    s.lister = std::async(std::launch::async, [folder = s.folder, language, rev = s.rev, data = &shellState().data] {
        std::string stamp;
        std::vector<stardraft::CampaignMission> l;
        std::string problem;
        stardraft::StoryChoices choices;
        std::map<std::string, uint32_t> colors;
        std::map<std::string, stardraft::UiRect> places;
        std::vector<std::string> films;
        bool own = false;
        try {
            stamp = modCampaignStamp(folder);  // (before the read: a change while it reads is seen at the next look)
            const stardraft::ModFolderFiles files(*data, folder);
            own = files.has(stardraft::campaignListFile);
            l = stardraft::campaignMissions(*data, files, &problem, language);
            films = stardraft::campaignFilmNames(*data, language);
            choices = stardraft::storyChoices(files, data->listFiles(), l);
            choices.fonts.push_back({stardraft::MissionStory::kFont, false});  // (the program's own, last: its color is another one's too)
            for (const auto& f : choices.fonts) {
                Bytes b;
                bool mod = false;
                std::string error;
                uint32_t rgb = 0;
                if (stardraft::campaignRead(*data, files, f.value, b, mod, error, language) && stardraft::storyFontColor(b, rgb)) colors[modFileLower(f.value)] = rgb;
            }
            std::erase_if(choices.fonts, [&](const auto& f) { return !colors.count(modFileLower(f.value)); });
            for (const char* place : {"SCREENLEFT", "SCREENRIGHT", "SCREENTOP", "SCREENBOTTOM", "SCREENCENTER", "SCREENLOWERLEFT", "TEXTBOX"}) stardraft::storyPlace(*data, files, place, places[place], language);
        } catch (const std::exception&) {  // (a damaged file; the page then has no missions)
            l.clear();
        }
        shellPost([folder, language, stamp, rev, own, l = std::move(l), problem, choices = std::move(choices), colors = std::move(colors), places = std::move(places), films = std::move(films)]() mutable {
            ModCampaignState& s = gModCampaign;
            s.listing = false;
            if (s.folder == folder && language != s.language) sdlModCampaignCommit();  // (a text being typed is for the language before)
            if (s.folder != folder || modLanguageOf(folder) != language) return s.looked = {}, modFilesRepaint();
            // The selected mission stays selected when its place in the list changes. When it is gone, a text being typed goes into its file first.
            if (s.folder == folder && s.rev == rev && (s.selected < 0 || s.selected < int(s.missions.size())) && !s.missions.empty()) {
                const bool whole = s.selected < 0;  // (a campaign's heading: it stays)
                using Kind = stardraft::CampaignMission::Kind;  // (a bonus mission is one with a number in a list of the mod)
                const auto same = [now = s.missions[size_t(std::max(s.selected, 0))]](const auto& m) { return m.map == now.map && m.texts == now.texts && (m.kind == Kind::Cinematic) == (now.kind == Kind::Cinematic) && m.cinematic == now.cinematic; };
                auto it = std::find_if(l.begin(), l.end(), same);
                if (s.wanted.line >= 0) {  // (a mission that was added: a text being typed for the one before it goes into its file first)
                    const auto added = std::find_if(l.begin(), l.end(), [want = s.wanted](const auto& m) { return m.at.line == want.line && m.at.text == want.text; });
                    const bool typed = added != l.end() && added != it && !sdlModCampaignCommit();
                    if (s.rev == rev) {  // (else the text was written: the next list shows the new mission)
                        s.wanted = {};
                        if (added != l.end() && !typed) it = added, s.selected = int(added - l.begin()), s.reveal = true;
                    }
                }
                if (whole) {}
                else if (it == l.end()) sdlModCampaignCommit();
                else if (!s.reveal && (s.selected >= int(l.size()) || !same(l[size_t(s.selected)]))) s.selected = int(it - l.begin());
            }
            if (s.folder == folder && s.rev == rev) s.language = language, s.own = own, s.plugin = activeGameMod() && mp::has(*activeGameMod(), "mtl"), s.aise = activeGameMod() && mp::has(*activeGameMod(), "aise"), s.waits = false, s.missions = std::move(l), s.problem = problem, s.stamp = stamp, s.listed = true, s.choices = std::move(choices), s.colors = std::move(colors), s.places = std::move(places), s.films = std::move(films), ++s.seen;
            else s.looked = {};
            modFilesRepaint();
        });
    });
    return s.listed;
}
std::wstring modMissionLabel(const stardraft::CampaignMission& m) {
    using K = stardraft::CampaignMission::Kind;
    return m.kind == K::Epilogue ? tr(L"Epilogue") : m.kind == K::Bonus ? tr(L"Bonus") : m.kind == K::Tutorial ? tr(L"Tutorial") : m.kind == K::Cinematic ? tr(L"Cinematic ") + std::to_wstring(m.cinematic) : widen(m.number);
}
// The missions read again: `name` is the file that changed.
void modCampaignChanged(const std::string& name) {
    ModCampaignState& s = gModCampaign;
    s.looked = {}, s.stamp.clear(), ++s.rev;
    modFilesChanged(name);
    modFilesRepaint();
}

// A map file of the game or the mod, `from`, in a tab with the mod: a game map gets a copy in the mod first, as `to`.
void modMapEdit(const std::string& to, const std::string& from) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const fs::path folder = mod->folder();
    const GameData& data = shellState().data;
    const stardraft::ModFolderFiles files(data, folder);
    if (!files.has(to)) {
        Bytes b;
        bool own = false;
        std::string error;
        const bool read = from.empty() ? stardraft::campaignRead(data, files, to, b, own, error) : files.read(from, b, own, error);
        if (!read || !files.write(to, b, error)) return shellErrorBox(trMessage(error), tr(L"Could not open the map"));
        modCampaignChanged(to), modMapsChanged();
    }
    openMapWithMod(files.file(to), folder);
}
void modMissionEdit(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const fs::path folder = mod->folder();
    const stardraft::ModFolderFiles files(shellState().data, folder);
    const std::string language = gModCampaign.language, to = stardraft::campaignPlace(files, m.map, language);
    if (!files.has(to)) {
        Bytes b;
        bool own = false;
        std::string error;
        if (!stardraft::campaignRead(shellState().data, files, m.map, b, own, error, language) || !stardraft::languageWrite(files, {{m.map, b}}, language, error))
            return shellErrorBox(trMessage(error), tr(L"Could not open the map"));
        modCampaignChanged(to), modMapsChanged();
    }
    openMapWithMod(files.file(to), folder);
}
// The map with its Briefing workspace.
void modMissionBriefing(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    modMissionEdit(m);
    const auto& ed = shellState().ed;
    if (!activeGameMod() && !activePage() && ed && samePath(ed->path(), files.file(stardraft::campaignPlace(files, m.map, gModCampaign.language)))) setWorkspace(Workspace::Briefing);
}
// The map with its page of the units, upgrades and technologies.
void modMissionData(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    modMissionEdit(m);
    const auto& ed = shellState().ed;
    if (!activeGameMod() && !activePage() && ed && samePath(ed->path(), files.file(stardraft::campaignPlace(files, m.map, gModCampaign.language)))) setWorkspace(Workspace::ClassicSettings);
}
// The map is open with changes that are not saved: the file does not change under it.
bool modMissionBusy(const fs::path& file) {
    const int open = findOpenMap(file);
    if (open < 0 || !docEditor(open) || !docEditor(open)->modified()) return false;
    shellErrorBox(tr(L"The map is open with unsaved changes. Save or close it first."), tr(L"Could not change the map"));
    return true;
}
// The file goes: an open tab would keep its map, and a save there would bring it back.
bool modMissionOpen(const fs::path& file) {
    if (modMissionBusy(file)) return true;
    if (findOpenMap(file) < 0) return false;
    shellErrorBox(tr(L"The map is open. Close it first."), tr(L"Could not change the map"));
    return true;
}
void modValuesMapAgain(const std::string& map);  // (views_mod_values.inc: a choice sets a saved value)
void modMissionReplace(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    if (modMissionBusy(files.file(stardraft::campaignPlace(files, m.map, gModCampaign.language)))) return;
    const std::string language = gModCampaign.language;
    ShellFilePick d;
    d.title = shellTr(L"Select map for ") + widen(m.name);
    d.filters = {{shellTr(L"Maps (*.scx;*.scm;*.chk)"), L"*.scx;*.scm;*.chk"}};
    const fs::path from = shellPickFile(d);
    if (from.empty()) return;
    int sounds = 0, left = 0;
    std::string error;
    const bool ok = stardraft::campaignReplaceMap(files, m.map, from, sounds, left, error, language, m.campaign);
    modCampaignChanged(m.map), modMapsChanged();
    if (!ok) return shellErrorBox(trMessage(error), tr(L"Could not replace the map"));
    modValuesMapAgain(m.map);
    setMessage(tr(L"Replaced the map of ") + widen(m.name) + (sounds ? L" (" + std::to_wstring(sounds) + tr(sounds == 1 ? L" sound)" : L" sounds)") : L"") + (left ? std::wstring(L". ") + tr(L"Sounds not copied: ") + std::to_wstring(left) : std::wstring()));
}
void modMissionConvert(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    if (modMissionBusy(files.file(stardraft::campaignPlace(files, m.map, gModCampaign.language)))) return;
    std::string error;
    const bool ok = stardraft::campaignConvertMap(files, m.map, error, gModCampaign.language);
    modCampaignChanged(m.map), modMapsChanged();
    if (!ok) return shellErrorBox(trMessage(error), tr(L"Could not convert the map"));
    setMessage(tr(L"Converted the map of ") + widen(m.name));
}
void modMissionReset(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    if (modMissionOpen(files.file(stardraft::campaignPlace(files, m.map, gModCampaign.language)))) return;
    std::string error;
    const bool ok = stardraft::campaignResetMap(files, m.map, error, gModCampaign.language);
    modCampaignChanged(m.map), modMapsChanged();
    if (!ok) return shellErrorBox(trMessage(error), tr(L"Could not reset the map"));
    modValuesMapAgain(m.map);
    setMessage(tr(L"Reset the map of ") + widen(m.name));
}

stardraft::CampaignMission* modCampaignSelected() {
    ModCampaignState& s = gModCampaign;
    return s.selected >= 0 && s.selected < int(s.missions.size()) ? &s.missions[size_t(s.selected)] : nullptr;
}

// Undo of Replace maps for a campaign (SCR-360): all files of the mod that it changed, by the mod's folder.
struct ModCampaignSteps {
    struct Step {
        std::wstring name;
        std::vector<stardraft::ModFileChange> files;
        std::vector<std::string> maps;  // of the missions, by the game's names
    };
    std::vector<Step> steps;
    size_t at = 0;  // so many are done
};
std::map<std::string, ModCampaignSteps> gModCampaignSteps;
constexpr size_t kModCampaignSteps = 10;  // (each has whole maps)
void modCampaignStep(const fs::path& folder, const std::wstring& name, const stardraft::ModFileRecord& record, const std::vector<std::string>& maps = {}) {
    std::vector<stardraft::ModFileChange> files = record.changes();
    if (files.empty()) return;
    ModCampaignSteps& s = gModCampaignSteps[narrow(folder.wstring())];
    s.steps.resize(s.at), s.steps.push_back({name, std::move(files), maps});
    if (s.steps.size() > kModCampaignSteps) s.steps.erase(s.steps.begin());
    s.at = s.steps.size();
}
bool modCampaignCanUndo(bool redo) {
    const auto it = gModCampaignSteps.find(narrow(gModCampaign.folder.wstring()));
    return it != gModCampaignSteps.end() && (redo ? it->second.at < it->second.steps.size() : it->second.at > 0);
}
UndoHistory modCampaignHistory() {
    UndoHistory out;
    const auto it = gModCampaignSteps.find(narrow(gModCampaign.folder.wstring()));
    if (it == gModCampaignSteps.end()) return out;
    const ModCampaignSteps& s = it->second;
    for (size_t i = s.at; i > 0; --i) out.done.push_back(s.steps[i - 1].name);
    for (size_t i = s.at; i < s.steps.size(); ++i) out.redo.push_back(s.steps[i].name);
    return out;
}
// False also when it stopped before the last of the steps: a box said why.
bool modCampaignUndo(bool redo, size_t count) {
    if (gModCampaign.waits || !sdlModCampaignCommit()) return false;
    const stardraft::ModFolderFiles files(shellState().data, gModCampaign.folder);
    for (; count && modCampaignCanUndo(redo); --count) {
        ModCampaignSteps& s = gModCampaignSteps[narrow(gModCampaign.folder.wstring())];
        const size_t at = redo ? s.at : s.at - 1;
        const auto& step = s.steps[at];
        for (const auto& f : step.files)
            if (const fs::path p = files.file(f.name); stardraft::campaignMapPath(p) && ((redo ? f.now : f.was).empty() ? modMissionOpen(p) : modMissionBusy(p))) return false;
        std::string error;
        if (!files.undo(step.files, redo, error)) return shellErrorBox(trMessage(error), tr(L"Could not undo the change")), false;
        redo ? ++s.at : --s.at;
        for (const auto& f : step.files) {
            if (modFileLower(f.name) == modFileLower(stardraft::campaignListFile)) gModCampaign.waits = true;
            modCampaignChanged(f.name);
        }
        modMapsChanged();
        // The maps start the script of the saved values when something asks for one by now. The files that this changes are a part of the step, and
        // of the next one that has them.
        for (const std::string& map : step.maps) modValuesMapAgain(map);
        for (size_t i = 0; i < step.files.size(); ++i) {
            auto& f = s.steps[at].files[i];
            Bytes is;
            bool mod = false;
            if (files.has(f.name) && !files.read(f.name, is, mod, error)) continue;
            Bytes& side = redo ? f.now : f.was;
            if (side == is) continue;
            side = is;
            for (size_t k = redo ? at + 1 : at - 1; k < s.steps.size(); redo ? ++k : --k) {
                auto& l = s.steps[k].files;
                const auto it = std::find_if(l.begin(), l.end(), [&](const auto& o) { return modFileLower(o.name) == modFileLower(f.name); });
                if (it == l.end()) continue;
                (redo ? it->was : it->now) = is;
                break;
            }
        }
    }
    return true;
}

void modPlayMap(const fs::path& folder, const std::string& map, const std::string& language);  // (sdl_project.inc)
void modStoryRepaint();  // (views_mod_story.inc)
// The picture of the mission's map: a worker makes it again when the list was read again.
draw::Bitmap& modMapPicture(const stardraft::CampaignMission& m) {
    ModMapPicture& p = gModMapPicture;
    const fs::path folder = gModCampaign.folder;
    const std::string place = narrow(folder.wstring()) + "|" + gModCampaign.language + "|" + m.map, key = place + "|" + std::to_string(gModCampaign.seen);
    if (p.place != place) p.place = place, p.key.clear(), p.bitmap.resize(0, 0);
    if (p.key == key || p.working) return p.bitmap;
    p.key = key, p.working = true;
    p.worker = std::async(std::launch::async, [folder, map = m.map, language = gModCampaign.language, key, data = &shellState().data] {
        stardraft::Image img;
        int w = 0, h = 0;
        try {
            Bytes b;
            bool mod = false;
            std::string error;
            if (stardraft::campaignRead(*data, stardraft::ModFolderFiles(*data, folder), map, b, mod, error, language)) {
                const Chk chk = Chk::parse(b);
                const auto info = stardraft::preview::readInfo(chk);
                Tileset ts;
                std::vector<uint32_t> colors;
                if (ts.load(*data, info.era, error)) colors = stardraft::preview::tileColors(ts);
                w = info.width, h = info.height;
                if (info.width > 0 && info.height > 0 && info.width <= 256 && info.height <= 256) img = stardraft::preview::render(chk, colors.empty() ? nullptr : &colors, 512);
            }
        } catch (const std::exception&) {  // (a damaged map has no picture)
            img = {};
        }
        shellPost([key, w, h, img = std::move(img)] {
            ModMapPicture& p = gModMapPicture;
            p.working = false;
            if (p.key == key) {
                p.tilesW = w, p.tilesH = h;
                p.bitmap.resize(img.width, img.height), p.bitmap.opaque = true;
                std::memcpy(p.bitmap.pixels(), img.rgba.data(), std::min(img.rgba.size(), size_t(img.width) * size_t(img.height) * 4));
                p.bitmap.changed();
            }
            modStoryRepaint();
        });
    });
    return p.bitmap;
}

void modMissionToData(const std::string& dat, int entry, const std::string& field);  // (sdl_mod_files.inc)
void modMissionToFile(const std::string& name);
void modMissionToSettings(int line);
void modMissionToScreen(const std::string& file);
void dataRefsRepaint();
#include "views_mod_values.inc"
#include "views_mod_rows.inc"
#include "views_mod_story.inc"
#include "views_mod_lens.inc"

void modFilesShowFile(const std::string& name);  // (sdl_mod_files.inc)
void modCampaignPart(int part);                  // (the tab of the selected mission: 0 Intro, 1 Map, 2 Choices, 3 Settings)

class ModCampaignView final : public draw::View {
    using Mission = stardraft::CampaignMission;
    using Files = stardraft::ModFolderFiles;
    using ListLine = stardraft::CampaignListLine;

public:
    ModCampaignView() {
        bar_.onScroll = [this](int p) { at_ = p, invalidate(); };
        add(bar_, {0, 0, 0, 0});
        search_.setPlaceholder(L"Search missions");
        search_.onChange = [this] { at_ = 0, invalidate(); };
        add(search_, {0, 0, 0, 0});
        add(story_, {0, 0, 0, 0}), story_.setVisible(false);
        add(choices_, {0, 0, 0, 0}), choices_.setVisible(false);
        add(settings_, {0, 0, 0, 0}), settings_.setVisible(false);
        add(changes_, {0, 0, 0, 0}), changes_.setVisible(false);
        changes_.onMission = [this](int m) { select(m), gModCampaign.reveal = true, invalidate(); };
        changes_.onPart = [this](int part) { tab_ = part == 0 ? Intro : part == 1 ? Map : part == 2 ? Choices : Settings, invalidate(); };
        changes_.onSetting = [this](int line) { tab_ = Settings, settings_.show(line), invalidate(); };
    }
    bool focusable() const override { return true; }

    // A mission's story text, from another page (`story` -1: the mission, with the tab that shows).
    void open(int mission, int story) {
        select(mission);
        if (gModCampaign.selected == mission) gModCampaign.reveal = true, invalidate();
        if (gModCampaign.selected == mission && story >= 0) tab_ = Intro, story_.pick(story);
    }
    void replaceCampaign(int campaign) { modCampaignList(), select(-1 - campaign), invalidate(), replaceMaps(campaign); }  // (from the Overview)
    void part(int p) { changes_.onPart(p); }  // (0: Intro, 1: Map, 2: Choices, 3: Settings)
    bool commit() { return story_.commit(); }  // (the text that was typed goes into the mod)
    bool addFile(const fs::path& from) { return host() && shown() && story_.visible() && story_.addFile(from); }  // a file of the user's for the page of the story text
    void command(int id) {                     // Edit > Copy and the others: of the rows that show
        if (id == ID_EDIT_RENAME) return rename(title_.empty() ? list_ : title_);
        if (choices_.visible()) choices_.command(id);
        else if (story_.visible()) story_.command(id);
    }

    void paint(draw::Canvas& c) override {
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        ModCampaignState& s = gModCampaign;
        const bool there = modCampaignList();
        gDataReturn = {};  // (the mission shows: Back in Data has its own places again)
        modLens();
        if (then_ && !s.waits && !s.listing && s.listed) {
            auto then = std::exchange(then_, nullptr);
            if (s.own && s.problem.empty() && s.folder == thenOf_) shellPost([this, then = std::move(then)] { then(), invalidate(); });
        }
        if (std::exchange(seen_, s.seen) != s.seen && drag_.armed()) drag_.cancel(*this), dropAt_ = -1;  // (another list: the dragged row is another mission)
        const int pad = scale(12), rowH = scale(26), barW = scale(stardraft::kit::kScrollBarW), left = std::clamp(width() / 3, scale(260), scale(420));
        const int foot = there && !s.missions.empty() ? scale(44) : 0, bottom = height() - foot;
        search_.setFrame({pad, pad, left - pad, pad + scale(28)}), search_.setVisible(there && !s.missions.empty());
        const std::wstring want = lower(search_.text());
        if (s.reveal) {  // (a mission from elsewhere: nothing hides it)
            if (const Mission* m = modCampaignSelected()) {
                closed_.erase(m->campaign);
                if (!want.empty() && !matches(*m, want)) return search_.setText(L""), paint(c);
            }
        }
        // The rows: a campaign's name, then its missions. The mod's own list shows a campaign without missions too.
        rows_.clear();
        for (int k = 0; k < 7; ++k) {
            const size_t was = rows_.size();
            if (s.own && k < 6 && s.problem.empty() && want.empty()) rows_.push_back(-1 - k);
            for (int i = 0; i < int(s.missions.size()); ++i) {
                if (s.missions[size_t(i)].campaign != k || (!want.empty() && !matches(s.missions[size_t(i)], want))) continue;
                if (rows_.size() == was) rows_.push_back(-1 - k);
                if (!want.empty() || !closed_.count(k)) rows_.push_back(i);
            }
        }
        const int top = pad + scale(36), page = std::max(1, (bottom - top) / rowH);
        if (std::exchange(s.reveal, false)) {
            const int r = int(std::find(rows_.begin(), rows_.end(), s.selected) - rows_.begin());
            if (r < at_) at_ = r <= 1 ? 0 : r;
            if (r >= at_ + page) at_ = r - page + 1;
        }
        at_ = std::clamp(at_, 0, std::max(0, int(rows_.size()) - page));
        bar_.setFrame({left - barW, top, left, bottom}), bar_.setRange(int(rows_.size()), page), bar_.setPos(at_);
        list_ = {scale(6), top, left - barW - scale(2), bottom};
        c.pushClip(list_);
        for (int i = at_; i < int(rows_.size()) && i <= at_ + page; ++i) {
            const draw::Rect r{list_.left, top + (i - at_) * rowH, list_.right, top + (i - at_ + 1) * rowH};
            const int m = rows_[size_t(i)];
            if (m < 0) {
                const bool adds = -1 - m < 6 && s.problem.empty();
                const draw::Rect chevron = kitpaint::drawListHeading(c, r, tr(widen(stardraft::campaignTitle(-1 - m))), !want.empty() || !closed_.count(-1 - m), m == s.selected, r.contains(mouse_), adds ? rowH * 2 : 0);
                hits_.push_back({r, [this, m](draw::Rect) { select(m); }, L""});
                hits_.push_back({chevron, [this, m](draw::Rect) { fold(-1 - m, !closed_.count(-1 - m)); }, L""});
                if (adds) {
                    icon(c, kitpaint::square({r.right - rowH * 2, r.top, r.right - rowH, r.bottom}), UiIcon::Map, true, [this, k = -1 - m](draw::Rect) { replaceMaps(k); }, tr(L"Replace maps\x2026"));
                    icon(c, kitpaint::square({r.right - rowH, r.top, r.right, r.bottom}), UiIcon::Add, true, [this, k = -1 - m](draw::Rect at) {
                        modFilesMenu(*this, {at.left, at.bottom}, {menuItem(1, tr(L"Add mission\x2026")), menuItem(2, tr(L"Add cinematic\x2026"))},
                                     [this, k, at](int pick) { pick == 1 ? addMission(k, {}, at) : addFilm(k, {}, at), invalidate(); });
                    }, tr(L"Add mission or cinematic"));
                }
                continue;
            }
            const auto& mission = s.missions[size_t(m)];
            kitpaint::drawListRow(c, r, m == s.selected, r.contains(mouse_));
            const std::wstring label = modMissionLabel(mission);
            const int nameX = r.left + scale(44);
            const bool numbered = mission.kind == Mission::Kind::Mission;
            if (numbered) c.text({r.left + scale(8), r.top, nameX, r.bottom}, label, kDim, draw::kMiddle);
            int nameR = r.right - scale(20);
            if (mission.campaign > 5) {  // (the numbers start again at each campaign of the game)
                const std::wstring home = tr(widen(stardraft::campaignTitle(mission.home)));
                c.text({nameX, r.top, nameR, r.bottom}, home, kFaint, draw::kMiddle | draw::kRight);
                nameR -= c.measure(home) + scale(8);
            }
            c.text({nameX, r.top, nameR, r.bottom}, mission.name.empty() ? label : widen(mission.name), m != s.selected && (mission.hidden || mission.campaign > 5) ? kDim : kitpaint::rowText(m == s.selected), draw::kMiddle | draw::kEllipsis);
            const bool own = mission.modMap || mission.modTexts || mission.modChoices || mission.modSettings;  // (its own files; a dim dot: only data that it uses with others)
            if (own || modLensChanged(mission)) kitpaint::drawChangedDot(c, r.right - scale(10), (r.top + r.bottom) / 2, own ? kGood : kFaint);
            if (const auto [why, starts] = mapProblem(mission); !why.empty()) kitpaint::drawChangedDot(c, r.right - scale(10), (r.top + r.bottom) / 2, starts ? kWarn : kBad);
            hits_.push_back({r, [this, m](draw::Rect) {
                select(m);
                if (gModCampaign.selected == m && gModCampaign.missions[size_t(m)].campaign < 6 && inList(gModCampaign.missions[size_t(m)]) && search_.text().empty()) drag_.press(*this, m, mouse_);
            }, L""});
            if (drag_.dragging() && m == dropAt_) kitpaint::drawDropLine(c, r.left, r.right, r.top);
            else if (drag_.dragging() && m + 1 == dropAt_ && !listedBeside(m, 1)) kitpaint::drawDropLine(c, r.left, r.right, r.bottom - 1);
        }
        c.popClip();
        if (rows_.empty()) c.text({pad, top, left, top + rowH}, !there ? tr(L"Loading\x2026") : tr(L"None"), kDim, draw::kMiddle);
        if (foot) paintFoot(c, {scale(6), bottom, left, height()});
        c.fill({left, 0, left + 1, height()}, kBorder);
        paintMission(c, {left + 1, 0, width(), height()});
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            for (const Hit& h : hits_)
                if (h.step && h.r.contains(e.pt) && draw::wheelStep(e)) {  // (as a drop-down: away from the user, the one before)
                    turn_ += e.wheel;
                    const auto step = h.step;
                    if (const int by = -int(turn_)) turn_ += float(by), step(by);
                    return invalidate(), true;
                }
            turn_ = 0;
            if (e.pt.x < list_.right + scale(20)) at_ -= int(std::lround(e.wheel * 3));
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move) {
            if (drag_.move(*this, e.pt)) dropTarget(e.pt.y);
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Up && drag_.armed()) {
            const int to = std::exchange(dropAt_, -1), m = drag_.release(*this, e.pt);
            if (m >= 0 && m == gModCampaign.selected && to >= 0) dropMission(m, to);
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Leave) return invalidate(), true;
        const bool down = e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick;
        if (down && (e.button == 0 || e.button == 1)) {
            if (!hasFocus()) focus();  // (a text being typed goes in: onFocusLost)
            if (story_.typed()) return invalidate(), true;  // (it was refused, and a box said why)
            if (e.button == 1) return menu(e.pt), true;
            for (auto h = hits_.rbegin(); h != hits_.rend(); ++h)
                if (h->r.contains(e.pt)) {
                    const Hit hit = *h;
                    return hit.click(hit.r), invalidate(), true;
                }
            return true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || gModCampaign.missions.empty()) return false;
        if (e.key == draw::Key::Up || e.key == draw::Key::Down)
            if (e.mods & draw::kAlt) return moveMission(e.key == draw::Key::Up ? -1 : 1), true;
        const int page = std::max(1, list_.height() / scale(26)), by = e.key == draw::Key::Up ? -1 : e.key == draw::Key::Down ? 1 : e.key == draw::Key::PageUp ? -page : e.key == draw::Key::PageDown ? page : 0;
        if ((e.key == draw::Key::Left || e.key == draw::Key::Right) && gModCampaign.selected < 0) return fold(-1 - gModCampaign.selected, e.key == draw::Key::Left), true;
        if (!by) return false;
        const std::vector<int>& order = rows_;
        if (order.empty()) return true;
        const int at = int(std::find(order.begin(), order.end(), gModCampaign.selected) - order.begin());
        select(order[size_t(std::clamp(at + by, 0, int(order.size()) - 1))]);
        return gModCampaign.reveal = true, invalidate(), true;
    }
    void captureLost() override {
        if (drag_.armed()) drag_.cancel(*this), dropAt_ = -1, invalidate();
    }
    draw::Rect wheelTarget(draw::Point pt) override {  // (a value: draw::WheelGesture)
        for (const Hit& h : hits_)
            if (h.step && h.r.contains(pt)) return h.r;
        return {};
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (drag_.dragging()) return draw::Cursor::SizeAll;
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (auto h = hits_.rbegin(); h != hits_.rend(); ++h)
            if (h->r.contains(pt)) return h->tip;
        return {};
    }
    std::string state() const {
        const ModCampaignState& s = gModCampaign;
        size_t maps = 0, texts = 0, listed = 0;
        for (const auto& m : s.missions) maps += m.modMap, texts += m.modTexts, listed += m.at.line >= 0;
        std::string t = "campaign: " + std::to_string(s.missions.size()) + " missions, " + std::to_string(maps) + " maps and " + std::to_string(texts) + " texts of the mod";
        if (s.own) t += "; own list of " + std::to_string(listed) + (s.plugin ? "" : ", plugin off");
        if (!s.problem.empty()) t += "; list problem: " + s.problem;
        if (!s.language.empty()) t += "; language " + s.language;
        if (const Mission* m = modCampaignSelected()) {
            if (m->at.line >= 0) t += "; list line " + std::to_string(m->at.line + 1) + (m->hidden ? " hidden" : "") + " race " + std::to_string(m->race);
            if (m->kind == Mission::Kind::Cinematic) t += "; video " + std::to_string(m->cinematic) + " name " + std::to_string(m->menuText);
            t += "; selected \"" + m->name + "\" " + m->map + (m->modMap ? " (mod)" : " (game)") + ", " + std::to_string(m->pages.size()) + " pages in " + m->texts + (m->modTexts ? " (mod)" : " (game)") + ", number " + std::to_string(m->id);
            if (const std::wstring why = mapProblem(*m).first; !why.empty()) t += "; map problem: " + narrow(why);
            if (shows_ == Map) t += "; map picture " + std::to_string(gModMapPicture.bitmap.width()) + " x " + std::to_string(gModMapPicture.bitmap.height());
            if (story_.visible()) t += story_.state();
            if (choices_.visible()) t += choices_.state();
            if (settings_.visible()) t += settings_.state();
        }
        if (s.selected < 0) t += "; campaign " + std::to_string(-1 - s.selected);
        if (changes_.visible()) t += changes_.state();
        if (!search_.text().empty()) t += "; missions found by \"" + narrow(search_.text()) + "\"";
        if (!closed_.empty()) t += "; closed: ";
        for (const int k : closed_) t += std::to_string(k) + ",";
        return t;
    }

private:
    enum Tab { Map, Intro, Choices, Settings, Changes, None };  // the parts of a mission
    struct Hit {
        draw::Rect r;
        std::function<void(draw::Rect)> click;
        std::wstring tip;
        std::function<void(int)> step = nullptr;  // the wheel: so many values on
    };
    stardraft::kit::ScrollBar bar_;
    SearchBox search_;
    std::set<int> closed_;  // the campaigns whose missions do not show
    Tab tab_ = Map, shows_ = None;  // the one that the user selected (it stays for the next mission), and the one that shows
    ModStoryView story_;
    ModRowsView choices_{gModChoices};
    ModPageView settings_{gModMission};
    ModChangesView changes_;
    draw::Rect title_{};                // the mission's name: a click renames it
    std::function<void()> then_;        // when the mod's own list was made and read: the change that asked for it
    fs::path thenOf_;                   // of this mod
    int seen_ = 0;                      // the list that the last paint had
    std::vector<int> rows_;             // a mission, or -1 - a campaign
    std::vector<Hit> hits_;
    draw::Rect list_{};
    draw::Point mouse_{-1, -1};
    int at_ = 0;
    kitui::ItemDrag drag_;  // of a mission in the mod's list
    int dropAt_ = -1;       // before this mission
    float turn_ = 0;        // the part of a notch of the wheel that is left

    static std::wstring lower(std::wstring t) {
        for (wchar_t& ch : t) ch = wchar_t(std::towlower(ch));
        return t;
    }
    static bool matches(const Mission& m, const std::wstring& want) { return lower(modMissionLabel(m) + L" " + widen(m.name) + L" " + tr(widen(stardraft::campaignTitle(m.campaign)))).find(want) != std::wstring::npos; }
    void fold(int campaign, bool close) {
        if (close) closed_.insert(campaign);
        else closed_.erase(campaign);
        invalidate();
    }
    void select(int m) {
        if (commit()) gModCampaign.selected = m, story_.sync();
    }
    void icon(draw::Canvas& c, draw::Rect r, UiIcon g, bool on, std::function<void(draw::Rect)> click, const std::wstring& tip) {
        kitpaint::drawIconFace(c, r, g, kitpaint::Tone::Normal, false, on && r.contains(mouse_), on);
        hits_.push_back({r, on ? std::move(click) : [](draw::Rect) {}, tip});
    }
    int button(draw::Canvas& c, int x, int y, const std::wstring& text, std::function<void()> click, const std::wstring& tip) {  // returns the place of the next one
        const draw::Rect r{x, y, x + c.measure(text) + scale(24), y + scale(28)};
        kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hits_.push_back({r, [click = std::move(click)](draw::Rect) { click(); }, tip});
        return r.right + scale(8);
    }

    // --- The mod's own list ---
    // The mission `by` places after `m` is in the same campaign of the list.
    static bool listedBeside(int m, int by) {
        const auto& v = gModCampaign.missions;
        const int at = m + by;
        return at >= 0 && at < int(v.size()) && inList(v[size_t(at)]) && v[size_t(at)].campaign == v[size_t(m)].campaign;
    }
    // The game's list has the mission, or the mod's own when it has one.
    static bool inList(const Mission& m) { return gModCampaign.own ? m.at.line >= 0 : m.id > 0 && m.campaign < 6 && m.kind != Mission::Kind::Tutorial; }
    // A change of the list: a mod without its own gets a copy of the game's first, and the change follows when that one was read.
    void withList(std::function<void()> change, stardraft::ModFileRecord* record = nullptr) {
        if (gModCampaign.own) return change();
        if (gModCampaign.waits || !gModCampaign.problem.empty()) return;
        if (!changeLines([record](const Files& f, std::string& e) {
                std::optional<stardraft::ModFileRecord::Scope> scope;
                if (record) scope.emplace(*record);
                return stardraft::campaignListCreate(f, e);
            })) return;
        thenOf_ = gModCampaign.folder, then_ = std::move(change);
    }
    // The place of the mission in the list that shows now (-1: none).
    static int missionAt(int id) {
        const auto& v = gModCampaign.missions;
        const auto it = std::find_if(v.begin(), v.end(), [&](const Mission& m) { return m.id == id && m.at.line >= 0 && m.kind != Mission::Kind::Cinematic; });
        return it == v.end() ? -1 : int(it - v.begin());
    }
    // A change of the selected mission's line. With no list yet, it is still for the mission that is selected now, whatever is by then.
    void withSelected(std::function<void()> change) {
        if (gModCampaign.own) return change();
        const Mission* m = modCampaignSelected();
        if (!m || !inList(*m)) return;
        withList([this, id = m->id, change = std::move(change)] {
            const int at = missionAt(id);
            if (at < 0) return;
            select(at);
            if (gModCampaign.selected == at) change();
        });
    }
    void dropMission(int m, int to) {
        if (gModCampaign.own) return moveMission((to > m ? to - 1 : to) - m);
        const auto& v = gModCampaign.missions;
        const bool under = to > m;  // (under the one before the place, or over the one at it)
        const int id = v[size_t(m)].id, beside = v[size_t(under ? to - 1 : to)].id;
        if (id == beside) return;
        withList([this, id, beside, under] {
            const int from = missionAt(id), at = missionAt(beside);
            if (from < 0 || at < 0) return;
            select(from), moveMission(under == (at > from) ? at - from : under ? at + 1 - from : at - 1 - from);
        });
    }
    // The selected mission can go up (-1) or down (1) in its campaign.
    bool canMove(int by) const {
        const Mission* m = modCampaignSelected();
        return m && inList(*m) && listedBeside(gModCampaign.selected, by);
    }
    void dropTarget(int y) {
        dropAt_ = -1;
        const int from = gModCampaign.selected, row = at_ + (y - list_.top + scale(13)) / scale(26);
        if (row < 1 || row > int(rows_.size())) return;
        const int over = row < int(rows_.size()) ? rows_[size_t(row)] : -1, above = rows_[size_t(row) - 1];
        if (over >= 0 && listedBeside(from, over - from)) dropAt_ = over;
        else if (above >= 0 && listedBeside(from, above - from)) dropAt_ = above + 1;
    }
    void paintFoot(draw::Canvas& c, draw::Rect r) {
        ModCampaignState& s = gModCampaign;
        c.fill({0, r.top, r.right, r.top + 1}, kBorder);
        const int y = r.top + scale(8);
        if (!s.problem.empty()) return;
        int x = r.left + scale(4);
        const Mission* m = modCampaignSelected();
        const auto put = [&](UiIcon g, bool on, std::function<void()> click, const std::wstring& tip) {
            icon(c, {x, y, x + scale(28), y + scale(28)}, g, on, [click = std::move(click)](draw::Rect) { click(); }, tip), x += scale(32);
        };
        if (m && inList(*m)) {
            put(UiIcon::MoveUp, canMove(-1), [this] { moveMission(-1); }, tr(L"Move up (Alt+Up)"));
            put(UiIcon::MoveDown, canMove(1), [this] { moveMission(1); }, tr(L"Move down (Alt+Down)"));
            put(m->hidden ? UiIcon::ShowOff : UiIcon::Show, true, [this] { withSelected([this] { hideMission(); }); }, m->hidden ? tr(L"List this entry from the start") : tr(L"List this entry only after the player reaches it"));
            put(UiIcon::Close, true, [this] { withSelected([this] { removeMission(); }); }, tr(L"Remove from the list"));
        } else if (s.own && m && !m->map.empty()) {
            put(UiIcon::Add, true, [this] { listMission(); }, tr(L"Add to the list"));
        }
        if (s.own && !s.plugin) button(c, x + scale(4), y, tr(L"Turn on mtl"), [] { modSetPlugin("mtl", true), modCampaignChanged(stardraft::campaignListFile); }, tr(L"The game reads the mission list only with this plugin"));
    }
    bool changeList(const std::function<bool(const Files&, std::string&)>& f) {
        if (!commit()) return false;
        std::string error;
        if (!modNeedsPlugin("mtl")) return false;
        const bool ok = f(Files(shellState().data, gModCampaign.folder), error);
        modCampaignChanged(stardraft::campaignListFile);
        if (!ok) shellErrorBox(trMessage(error), tr(L"Could not change the mission list"));
        else setMessage(tr(L"Changed the mission list"));
        return ok;
    }
    // The selected line changes, and moves by `by`. It shows at once: the list reads the file again a moment later.
    void changeLine(const std::function<bool(const Files&, ListLine&, std::string&)>& f, int by) {
        const Mission* m = modCampaignSelected();
        if (!m || m->at.line < 0 || gModCampaign.waits) return;
        auto& v = gModCampaign.missions;
        const ListLine where = m->at;
        const int at = gModCampaign.selected;
        ListLine now = where;
        if (!changeList([&](const Files& files, std::string& e) { return f(files, now, e); })) return;
        if (at + by < 0 || std::max(at, at + by) >= int(v.size()) || v[size_t(at)].at.line != where.line) return;
        if (by) std::swap(v[size_t(at)], v[size_t(at + by)]), v[size_t(at)].at.line = where.line;
        v[size_t(at + by)].at = now, gModCampaign.selected = at + by, gModCampaign.reveal = by != 0;
    }
    void moveMission(int by) {
        if (!by || !canMove(by)) return;
        if (!gModCampaign.own) return withSelected([this, by] { moveMission(by); });
        if (std::abs(by) == 1) return changeLine([by](const Files& f, ListLine& at, std::string& e) { return stardraft::campaignListMove(f, at, by, e); }, by);
        ListLine at = modCampaignSelected()->at;
        if (changeLines([&](const Files& f, std::string& e) {
                for (int k = 0; k < std::abs(by); ++k)
                    if (!stardraft::campaignListMove(f, at, by < 0 ? -1 : 1, e)) return false;
                return true;
            }))
            gModCampaign.wanted = at;
    }
    void hideMission() {
        if (const Mission* m = modCampaignSelected()) changeLine([hide = !m->hidden](const Files& f, ListLine& at, std::string& e) { return stardraft::campaignListHide(f, at, hide, e); }, 0);
    }
    // Other lines than the selected one change: nothing more until the list was read again.
    bool changeLines(const std::function<bool(const Files&, std::string&)>& f) {
        if (gModCampaign.waits) return false;
        const bool ok = changeList(f);
        if (ok) gModCampaign.waits = true, gModCampaign.wanted = {};
        return ok;
    }
    // `beside`: the mission before the new one, when the mod has no list with lines yet (0: the end of the campaign).
    void addMission(int campaign, const ListLine& after, draw::Rect at, int beside = 0) {
        std::string name;
        const fs::path folder = gModCampaign.folder;
        if (gModCampaign.waits || !commit()) return;
        if (!modChoiceAsk(*this, at, tr(L"Mission name"), name) || name.empty() || gModCampaign.folder != folder) return;
        withList([this, campaign, after, beside, name] {
            const int k = after.line < 0 && beside ? missionAt(beside) : -1;
            if (!hasRoom(campaign, name)) return;
            const ListLine under = k >= 0 ? gModCampaign.missions[size_t(k)].at : after;
            ListLine added;
            if (changeLines([&](const Files& f, std::string& e) { return stardraft::campaignAddMission(shellState().data, f, gModCampaign.missions, campaign, name, under, added, e); })) {
                gModCampaign.wanted = added;
                modPageRefresh();
                modValuesSettingsAgain("", gModPage.ini, "");  // (its map starts the values' script when the mod's settings ask for one)
            }
        });
    }
    // More missions than the game has numbers for need the extended .dat files.
    bool hasRoom(int campaign, const std::string& name, int need = 1) {
        const fs::path folder = gModCampaign.folder;
        ListLine added;
        std::string error;
        if (need > 1 && stardraft::campaignFreeMenuTexts(gModCampaign.missions) < need) return shellErrorBox(tr(L"The game has no names for so many missions"), tr(L"Could not change the mission list")), false;
        if (!stardraft::campaignRoom(gModCampaign.missions, need)) {
            if (!stardraft::campaignAddMission(shellState().data, Files(shellState().data, folder), gModCampaign.missions, campaign, name, {}, added, error, true)) return shellErrorBox(trMessage(error), tr(L"Could not change the mission list")), false;  // (a new number: mapdata.dat gets one more entry, which only the extended files can have)
            sdlDataLoad();
            if (!dataState().mod || dataState().mod != activeGameMod() || !modExtend(tr(L"More missions need all mod .dat files in the Samase extended format. You cannot undo this change."))) return false;
        }
        return true;
    }
    // Maps of the user's for a whole campaign: the first for its first mission, by name; more maps than missions become new missions.
    void replaceMaps(int campaign) {
        if (gModCampaign.waits || !commit()) return;
        const fs::path folder = gModCampaign.folder;
        ShellFilePick d;
        d.title = tr(L"Select maps for ") + tr(widen(stardraft::campaignTitle(campaign)));
        d.filters = {{shellTr(L"Maps (*.scx;*.scm;*.chk)"), L"*.scx;*.scm;*.chk"}};
        std::vector<fs::path> maps = shellPickFiles(d);
        if (maps.empty() || gModCampaign.folder != folder || gModCampaign.waits) return;
        std::stable_sort(maps.begin(), maps.end(), [](const fs::path& a, const fs::path& b) { return namesInOrder(a.stem().wstring(), b.stem().wstring()); });
        for (const fs::path& map : maps) {  // (all can be read, before the first one is replaced)
            Bytes b;
            std::string error;
            if (!stardraft::readMapChk(map, b, error)) return shellErrorBox(map.filename().wstring() + L": " + trMessage(error), tr(L"Could not replace the map"));
        }
        std::vector<Mission> to;
        for (const Mission& m : gModCampaign.missions)
            if (m.campaign == campaign && m.kind == Mission::Kind::Mission && !m.map.empty() && to.size() < maps.size() && std::none_of(to.begin(), to.end(), [&](const Mission& o) { return o.map == m.map; })) to.push_back(m);
        std::wstring text;
        const size_t most = 16;
        for (size_t k = 0; k < maps.size() && k < most; ++k) text += (k < to.size() ? modMissionLabel(to[k]) + L" " + widen(to[k].name) : tr(L"New mission")) + L":  " + maps[k].filename().wstring() + L"\r\n";
        if (maps.size() > most) text += L"\x2026";
        if (!shellAskYesNo(text, tr(L"Replace these maps?"), tr(L"Replace maps"), tr(L"Cancel")) || gModCampaign.folder != folder || gModCampaign.waits) return;
        const Files files(shellState().data, folder);
        for (const Mission& m : to)
            if (modMissionBusy(files.file(stardraft::campaignPlace(files, m.map, gModCampaign.language)))) return;
        const auto record = std::make_shared<stardraft::ModFileRecord>(folder);  // (for Undo)
        const auto put = [this, campaign, record](const std::vector<fs::path>& from, const std::vector<std::string>& places) {
            const Files f(shellState().data, gModCampaign.folder);
            for (const std::string& p : places)
                if (modMissionBusy(f.file(stardraft::campaignPlace(f, p, gModCampaign.language)))) return modCampaignStep(gModCampaign.folder, tr(L"Replace maps"), *record);
            std::string error;
            int left = 0;
            size_t k = 0;
            std::optional<stardraft::ModFileRecord::Scope> scope(std::in_place, *record);
            for (; k < places.size() && error.empty(); ++k) {
                int sounds = 0, not1 = 0;
                if (!stardraft::campaignReplaceMap(f, places[k], from[k], sounds, not1, error, gModCampaign.language, campaign)) error = narrow(from[k].filename().wstring()) + ": " + (error.empty() ? "Could not read the file" : error);
                left += not1;
            }
            modCampaignChanged(stardraft::campaignListFile), modMapsChanged();
            // (a mission whose intro the user did not change gets the name of its map)
            std::string problem;
            for (const Mission& m : stardraft::campaignMissions(shellState().data, f, &problem, gModCampaign.language)) {
                const auto at = std::find(places.begin(), places.begin() + std::ptrdiff_t(k), m.map);
                if (at == places.begin() + std::ptrdiff_t(k) || m.modTexts || !canRename(m) || !error.empty() || gModCampaign.language != stardraft::kAllLanguages) continue;
                if (std::any_of(gModCampaign.missions.begin(), gModCampaign.missions.end(), [&](const Mission& o) { return o.id != m.id && o.texts == m.texts; })) continue;  // (missions with one intro together keep it)
                if (const std::string name = mapTitle(from[size_t(at - places.begin())]); name != m.name) stardraft::campaignRename(shellState().data, f, m, name, error, gModCampaign.language), modCampaignChanged(m.texts);
            }
            modFilesChanged("rez\\gluHist.json");
            for (size_t i = 0; i < k; ++i) modValuesMapAgain(places[i]);
            scope.reset(), modCampaignStep(gModCampaign.folder, tr(L"Replace maps"), *record, places);
            if (!error.empty()) return shellErrorBox(trMessage(error), tr(L"Could not replace the map"));
            if (gModCampaign.selected >= 0 && !places.empty())  // (a mission shows: the first one with a new map)
                for (size_t i = 0; i < gModCampaign.missions.size(); ++i)
                    if (gModCampaign.missions[i].map == places[0]) {
                        select(int(i));
                        break;
                    }
            setMessage(tr(L"Replaced maps: ") + std::to_wstring(places.size()) + (left ? std::wstring(L". ") + tr(L"Sounds not copied: ") + std::to_wstring(left) : std::wstring()));
        };
        std::vector<std::string> places;
        for (const Mission& m : to) places.push_back(m.map);
        if (to.size() == maps.size()) return put(maps, places);
        withList([this, campaign, maps, places, put, record]() mutable {
            if (!hasRoom(campaign, mapTitle(maps.back()), int(maps.size() - places.size()))) return modCampaignStep(gModCampaign.folder, tr(L"Replace maps"), *record);  // (a list that it made)
            const bool ok = changeLines([&](const Files& f, std::string& e) {
                const stardraft::ModFileRecord::Scope scope(*record);
                for (size_t k = places.size(); k < maps.size(); ++k) {
                    std::string problem;
                    const auto now = stardraft::campaignMissions(shellState().data, f, &problem, gModCampaign.language);
                    ListLine added;
                    if (!stardraft::campaignAddMission(shellState().data, f, now, campaign, mapTitle(maps[k]), {}, added, e)) return false;
                    const auto all = stardraft::campaignMissions(shellState().data, f, &problem, gModCampaign.language);
                    const auto it = std::find_if(all.begin(), all.end(), [&](const Mission& m) { return m.at.line == added.line; });
                    if (it == all.end()) return e = "Could not add the mission", false;
                    places.push_back(it->map);
                }
                return true;
            });
            if (ok) put(maps, places);
            else modCampaignStep(gModCampaign.folder, tr(L"Replace maps"), *record);
        }, record.get());
    }
    // The mission's name from the file of its map: "03 - Arrival.scm" is Arrival.
    static std::string mapTitle(const fs::path& map) {
        const std::wstring s = map.stem().wstring();
        const size_t digits = s.find_first_not_of(L"0123456789");
        if (digits == 0 || digits == s.npos || digits > 2 || !std::wcschr(L" ._-)", s[digits])) return narrow(s);
        const size_t from = s.find_first_not_of(L" ._-)", digits);
        return narrow(from == s.npos ? s : s.substr(from));
    }
    // The order of names with numbers in them: "map 2" is before "map 10".
    static bool namesInOrder(const std::wstring& a, const std::wstring& b) {
        size_t i = 0, k = 0;
        const auto digit = [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; };
        const auto number = [&](const std::wstring& t, size_t& at) {
            while (at < t.size() && t[at] == L'0') ++at;
            const size_t from = at;
            while (at < t.size() && digit(t[at])) ++at;
            return t.substr(from, at - from);
        };
        while (i < a.size() && k < b.size()) {
            if (digit(a[i]) && digit(b[k])) {
                const std::wstring x = number(a, i), y = number(b, k);
                if (x != y) return x.size() != y.size() ? x.size() < y.size() : x < y;
            } else if (const auto x = std::towlower(a[i++]), y = std::towlower(b[k++]); x != y) return x < y;
        }
        return a.size() - i < b.size() - k;
    }
    // Another name for the mission: in its intro, which the list shows it by, and in the game's menu.
    bool canRename(const Mission& m) const { return m.kind != Mission::Kind::Cinematic && m.kind != Mission::Kind::Epilogue && !m.stories.empty(); }
    void rename(draw::Rect at) {
        const Mission* m = modCampaignSelected();
        if (!m || !commit() || !(m = modCampaignSelected())) return;
        if (!canRename(*m)) return menuName(at);
        const Mission was = *m;
        const fs::path folder = gModCampaign.folder;
        std::string t = was.name, error;
        if (!modChoiceAsk(*this, at, tr(L"Mission name"), t) || t == was.name || t.empty() || gModCampaign.folder != folder) return;
        const bool ok = stardraft::campaignRename(shellState().data, Files(shellState().data, folder), was, t, error, gModCampaign.language);
        modCampaignChanged(was.texts), modFilesChanged("rez\\gluHist.json");
        if (!ok) return shellErrorBox(trMessage(error), tr(L"Could not rename the mission"));
        if (Mission* now = modCampaignSelected(); now && now->id == was.id) now->name = t;  // (at once: the list reads the files a moment later)
        setMessage(tr(L"Renamed the mission"));
    }
    // The videos of the game, by their names.
    static std::wstring filmName(size_t k) {
        const auto& names = gModCampaign.films;
        return k < names.size() && !names[k].empty() ? widen(names[k]) : tr(L"Cinematic ") + std::to_wstring(stardraft::campaignFilms()[k].number);
    }
    static int filmAt(int number) {  // (-1: another number)
        const auto& all = stardraft::campaignFilms();
        const auto it = std::find_if(all.begin(), all.end(), [&](const auto& f) { return f.number == number; });
        return it == all.end() ? -1 : int(it - all.begin());
    }
    bool pickFilm(draw::Rect at, int& number) {
        const auto& all = stardraft::campaignFilms();
        std::vector<ListPickItem> items;
        for (size_t k = 0; k < all.size(); ++k) items.push_back({filmName(k), tr(widen(stardraft::campaignTitle(all[k].campaign))), std::to_string(all[k].number)});
        std::string to = number ? std::to_string(number) : "";
        const fs::path folder = gModCampaign.folder;
        if (!modSettingPick(*this, at, tr(L"Search videos"), items, to, to) || to.empty() || gModCampaign.folder != folder) return false;
        return number = std::atoi(to.c_str()), true;
    }
    void addFilm(int campaign, const ListLine& after, draw::Rect at, int beside = 0) {
        int film = 0;
        if (gModCampaign.waits || !commit() || !pickFilm(at, film)) return;
        withList([this, campaign, after, beside, film] {
            const int k = after.line < 0 && beside ? missionAt(beside) : -1;
            const ListLine under = k >= 0 ? gModCampaign.missions[size_t(k)].at : after;
            ListLine added;
            if (changeLines([&](const Files& f, std::string& e) { return stardraft::campaignAddFilm(shellState().data, f, gModCampaign.missions, campaign, film, under, added, e); })) gModCampaign.wanted = added;
        });
    }
    void setFilm(int film) {
        const Mission* m = modCampaignSelected();
        if (!m || m->kind != Mission::Kind::Cinematic || m->cinematic == film) return;
        const int at = gModCampaign.selected, line = m->at.line;
        changeLine([film](const Files& f, ListLine& where, std::string& e) { return stardraft::campaignSetFilm(shellState().data, f, gModCampaign.missions, where, film, e); }, 0);
        const Files files(shellState().data, gModCampaign.folder);
        if (Mission* now = modCampaignSelected(); now && gModCampaign.selected == at && now->at.line == line && now->at.text.ends_with(std::to_string(film)))
            now->cinematic = film, now->name = now->menuText ? stardraft::campaignMenuText(shellState().data, files, now->menuText) : narrow(filmName(size_t(std::max(0, filmAt(film)))));
    }
    void listMission() {
        const Mission* m = modCampaignSelected();
        if (!m || m->at.line >= 0 || m->map.empty()) return;
        const Files files(shellState().data, gModCampaign.folder);
        if (!stardraft::campaignIsBroodWar(m->home)) {  // (its map can be converted, in all languages)
            std::vector<std::string> places{m->map};
            for (const std::string& l : stardraft::modLanguages(files)) places.push_back(stardraft::languageFile(l, m->map));
            if (std::any_of(places.begin(), places.end(), [&](const std::string& p) { return modMissionBusy(files.file(p)); })) return;
        }
        ListLine added;
        if (changeLines([&, mission = *m](const Files& f, std::string& e) { return stardraft::campaignListAgain(f, gModCampaign.missions, mission, mission.home, {}, added, e); })) gModCampaign.wanted = added;
    }
    void removeMission() {
        const Mission* m = modCampaignSelected();
        if (!m || m->at.line < 0 || gModCampaign.waits) return;
        const ListLine at = m->at;
        // (a mission stays under "Not in the list", with its map and texts; a cinematic has only its video, and Add cinematic has that one again)
        changeLines([at](const Files& f, std::string& e) { return stardraft::campaignListRemove(f, at, e); });
    }
    void clearCampaign(int campaign) {
        if (gModCampaign.waits || !shellAskYesNo(tr(L"Remove all missions of this campaign from the list? Their maps and texts stay in the mod."), tr(widen(stardraft::campaignTitle(campaign))), tr(L"Remove"), tr(L"Cancel"))) return;
        changeLines([campaign](const Files& f, std::string& e) { return stardraft::campaignListClear(f, campaign, e); });
    }
    void menuName(draw::Rect at) {
        const Mission* m = modCampaignSelected();
        if (!m || !m->menuText) return;
        const Files files(shellState().data, gModCampaign.folder);
        const int number = m->menuText;
        const std::string was = stardraft::campaignMenuText(shellState().data, files, number);
        std::string t = was, error;
        if (!modChoiceAsk(*this, at, tr(L"Name in the game menu"), t) || t == was || t.empty()) return;
        const bool ok = stardraft::campaignSetMenuText(files, number, t, error);
        modCampaignChanged("rez\\gluHist.json");
        if (!ok) return shellErrorBox(trMessage(error), tr(L"Could not change the menu name"));
        setMessage(tr(L"Changed the menu name"));
    }
    void menuScreen(int campaign) {
        if (commit()) setWorkspace(Workspace::Screens), modScreenShow(campaign < 3 ? "rez\\gluCmpgn.ui.json" : "rez\\gluExpCmpgn.ui.json");
    }
    void menu(draw::Point pt) {
        const ModCampaignState& s = gModCampaign;
        if (!list_.contains(pt) || !s.problem.empty()) return;
        const int row = at_ + (pt.y - list_.top) / scale(26);
        if (row < 0 || row >= int(rows_.size())) return;
        const int m = rows_[size_t(row)];
        const draw::Rect at{pt.x, pt.y, pt.x, pt.y};
        MenuModel l;
        if (m < 0) {
            const int campaign = -1 - m;
            if (campaign > 5) return;
            l = {menuItem(1, tr(L"Add mission\x2026")), menuItem(3, tr(L"Add cinematic\x2026")), menuItem(5, tr(L"Replace maps\x2026")), menuSeparator()};
            if (s.own) l.insert(l.end() - 1, menuItem(2, tr(L"Remove all missions\x2026")));
            l.push_back(menuItem(4, tr(L"Edit menu screen")));  // (the name of the campaign is a text of it)
            return modFilesMenu(*this, pt, l, [this, campaign, at](int pick) {
                if (pick == 1) addMission(campaign, {}, at);
                if (pick == 2) clearCampaign(campaign);
                if (pick == 3) addFilm(campaign, {}, at);
                if (pick == 4) menuScreen(campaign);
                if (pick == 5) replaceMaps(campaign);
                invalidate();
            });
        }
        select(m), invalidate();
        const Mission* now = modCampaignSelected();
        if (!now || s.selected != m) return;
        if (!now->map.empty()) l.push_back(menuItem(3, tr(L"Edit map"))), l.push_back(menuItem(4, tr(L"Edit briefing")));
        if (!now->map.empty()) l.push_back(menuItem(14, tr(L"Play map"), L"", !modLoaderReady()));
        if (canRename(*now)) l.push_back(menuItem(15, tr(L"Rename\x2026"), L"F2"));
        if (!now->map.empty() || !now->texts.empty()) l.push_back(menuItem(12, tr(L"Show file")));
        if (s.own || inList(*now)) {
            if (!l.empty()) l.push_back(menuSeparator());
            if (inList(*now)) {
                l.push_back(menuItem(5, tr(L"Add mission\x2026"))), l.push_back(menuItem(13, tr(L"Add cinematic\x2026")));
                if (now->menuText) l.push_back(menuItem(6, tr(L"Menu name\x2026")));
                l.push_back(menuItem(7, now->hidden ? tr(L"Show in menu") : tr(L"Hide in menu")));
                l.push_back(menuItem(8, tr(L"Move up"), L"Alt+Up", !canMove(-1))), l.push_back(menuItem(9, tr(L"Move down"), L"Alt+Down", !canMove(1)));
                l.push_back(menuSeparator()), l.push_back(menuItem(10, tr(L"Remove from list")));
            } else if (!now->map.empty()) {
                l.push_back(menuItem(11, tr(L"Add to list")));
            }
        }
        if (l.empty()) return;
        modFilesMenu(*this, pt, l, [this, at, mission = *now](int pick) {
            if (pick == 3) modMissionEdit(mission);
            if (pick == 4) modMissionBriefing(mission);
            if (pick == 5) addMission(mission.campaign, mission.at, at, mission.id);
            if (pick == 13) addFilm(mission.campaign, mission.at, at, mission.id);
            if (pick == 6) menuName(at);
            if (pick == 14) play(mission);
            if (pick == 15) rename(at);
            if (pick == 7) withSelected([this] { hideMission(); });
            if (pick == 8 || pick == 9) moveMission(pick == 8 ? -1 : 1);
            if (pick == 10) withSelected([this] { removeMission(); });
            if (pick == 11) listMission();
            if (pick == 12) modFilesShowFile(stardraft::campaignPlace(Files(shellState().data, gModCampaign.folder), tab_ == Intro && !mission.texts.empty() && !(!mission.stories.empty() && mission.stories[0].none) || mission.map.empty() ? mission.texts : mission.map));
            invalidate();
        });
    }

    // --- The selected mission ---
    void play(const Mission& m) {
        if (commit()) modPlayMap(gModCampaign.folder, m.map, gModCampaign.language);
    }
    void paintMission(draw::Canvas& c, draw::Rect a) {
        const ModCampaignState& s = gModCampaign;
        const Mission* m = modCampaignSelected();
        // Its tabs: an epilogue has its story only, and a cinematic has nothing to edit.
        std::vector<std::pair<Tab, const wchar_t*>> tabs;
        if (m && !m->map.empty()) tabs.push_back({Map, L"Map"});
        if (m && !m->stories.empty()) tabs.push_back({Intro, L"Intro"});
        if (m && !m->map.empty()) tabs.push_back({Choices, L"Choices"}), tabs.push_back({Settings, L"Settings"});
        if (m && !m->map.empty()) tabs.push_back({Changes, L"Changes"});
        shows_ = tabs.empty() ? None : tabs[0].first;
        for (const auto& [t, name] : tabs)
            if (t == tab_) shows_ = t;
        story_.setVisible(shows_ == Intro), choices_.setVisible(shows_ == Choices), settings_.setVisible(shows_ == Settings);
        const bool whole = !m && s.selected < 0 && !s.missions.empty();
        changes_.setVisible(shows_ == Changes || whole), title_ = {};
        gModRows = shows_ == Choices ? &gModChoices : nullptr, gModMission.shows = shows_ == Settings;
        const int x = a.left + scale(20), right = std::min(a.right - scale(20), x + scale(1200));
        int y = scale(12);
        if (!s.problem.empty()) c.text({x, y, right, y + scale(24)}, tr(L"Could not read mtl_campaign.ini. ") + trMessage(s.problem), kBad, draw::kMiddle | draw::kEllipsis), y += scale(32);
        if (whole) {  // (a campaign: what the mod changes in it)
            const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
            c.text({x, y, right, y + scale(32)}, tr(widen(stardraft::campaignTitle(-1 - s.selected))), kText, draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
            int top = y + scale(44);
            if (const int campaign = -1 - s.selected; campaign < 6 && s.problem.empty()) {
                const int next = button(c, x, top, tr(L"Replace maps\x2026"), [this, campaign] { replaceMaps(campaign); }, tr(L"Use your own maps for the missions of this campaign"));
                button(c, next, top, tr(L"Edit menu screen"), [this, campaign] { menuScreen(campaign); }, tr(L"The game menu with this campaign"));
                top += scale(44);
            }
            return changes_.bind(-1, -1 - s.selected), changes_.setFrame({x, top, right, height()});
        }
        if (!m) return;
        int titleR = right;
        if (inList(*m) && m->race >= 0) {
            static const wchar_t* const kNames[] = {L"Zerg", L"Terran", L"Protoss"};
            for (int race = 2; race >= 0; --race) {
                const std::wstring name = tr(kNames[race]);
                const draw::Rect r{titleR - c.measure(name) - scale(24), y + scale(2), titleR, y + scale(30)};
                c.text(r, name, kitpaint::drawSegmentFace(c, r, race == 0, race == 2, m->race == race, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
                hits_.push_back({r, [this, race](draw::Rect) { withSelected([this, race] { changeLine([race](const Files& f, ListLine& at, std::string& e) { return stardraft::campaignListRace(f, at, race, e); }, 0); }); }, tr(L"Briefing room race")});
                titleR = r.left;
            }
            const std::wstring label = tr(L"Briefing room");
            titleR -= scale(8);
            c.text({titleR - c.measure(label), y + scale(2), titleR, y + scale(30)}, label, kDim, draw::kMiddle);
            titleR -= c.measure(label) + scale(16);
        }
        if (!m->map.empty() && modLoaderReady()) {
            const std::wstring name = tr(L"Play map");
            titleR -= c.measure(name) + scale(24);
            button(c, titleR, y + scale(2), name, [this, mission = *m] { play(mission); }, tr(L"Start the game with this map, without its intro and choices"));
            titleR -= scale(12);
        }
        const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
        const std::wstring title = m->name.empty() ? modMissionLabel(*m) : widen(m->name);
        const bool renames = canRename(*m);
        title_ = {x, y, std::min(titleR - (renames ? scale(32) : 0), x + c.measure(title)), y + scale(32)};
        c.text(title_, title, kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        if (renames) {
            const auto click = [this](draw::Rect) { rename(title_); };
            hits_.push_back({title_, click, tr(L"Rename (F2)")});
            icon(c, {title_.right + scale(4), y + scale(2), title_.right + scale(32), y + scale(30)}, UiIcon::Rename, true, click, tr(L"Rename (F2)"));
        }
        y += scale(36);
        if (tabs.size() > 1) kitpaint::drawPageTabsLine(c, x, right, y + scale(28));
        for (size_t k = 0, tx = size_t(x); tabs.size() > 1 && k < tabs.size(); ++k) {
            const std::wstring name = tr(tabs[k].second);
            const draw::Rect r{int(tx), y, int(tx) + c.measure(name) + scale(28), y + scale(28)};
            kitpaint::drawPageTab(c, r, name, shows_ == tabs[k].first, r.contains(mouse_));
            hits_.push_back({r, [this, t = tabs[k].first](draw::Rect) { if (commit()) tab_ = t; }, L""});
            tx = size_t(r.right);
        }
        if (shows_ == Intro || shows_ == Map) {  // (the choices and the settings are the same for all languages)
            const draw::Rect r{right - scale(200), y - scale(tabs.size() > 1 ? 2 : 0), right, y + scale(tabs.size() > 1 ? 24 : 28)};
            modLanguageFace(c, r, r.contains(mouse_));
            hits_.push_back({r, [this](draw::Rect at) { if (commit()) modLanguageAsk(*this, at); }, tr(L"Language"),
                             [this](int by) { if (commit()) modLanguageStep(*this, -by); }});
            if (tabs.size() == 1) y += scale(40);
        }
        if (tabs.size() > 1) y += scale(40);
        if (m->kind == Mission::Kind::Cinematic) {
            const int k = filmAt(m->cinematic), named = scale(80);
            const draw::Rect r{x + named, y + scale(4), std::min(right, x + named + scale(320)), y + scale(32)};
            c.text({x, r.top, r.left, r.bottom}, tr(L"Video"), kDim, draw::kMiddle);
            kitpaint::drawPickFace(c, r, k < 0 ? tr(L"Cinematic ") + std::to_wstring(m->cinematic) : filmName(size_t(k)), false, r.contains(mouse_));
            hits_.push_back({r, [this, now = m->cinematic](draw::Rect at) {
                int film = now;
                if (pickFilm(at, film)) setFilm(film);
            }, L"", [this, k](int by) {
                const auto& all = stardraft::campaignFilms();
                setFilm(all[size_t(std::clamp(k < 0 ? 0 : k + by, 0, int(all.size()) - 1))].number);
            }});
        }
        const draw::Rect room{x, y, right, std::max(y, height() - scale(16))};
        if (shows_ == Intro) story_.setFrame(room);
        if (shows_ == Map) paintMap(c, *m, room);
        if (shows_ == Changes) changes_.bind(s.selected, m->campaign), changes_.setFrame({x, y, right, height()});
        if (shows_ == Settings) gModMission.bind(s.folder, m->map, s.stamp, s.rev), settings_.setFrame({x, y, right, height()});
        if (shows_ == Choices) choices_.bind(s.folder, m->map, s.stamp, s.rev), choices_.setFrame({x, y, std::min(right, x + scale(900)), height()});
    }
    // What is wrong with the mission's map for the game, and whether it starts.
    static std::pair<std::wstring, bool> mapProblem(const Mission& m) {
        using Fit = stardraft::MissionMapFit;
        if (m.fit == Fit::Converts) return {tr(L"StarCraft campaigns cannot start this map."), false};
        if (m.fit == Fit::BroodWar) return {tr(L"StarCraft campaigns cannot start a map with a Brood War tileset."), false};
        if (m.fit == Fit::Eud) return {tr(L"StarCraft campaigns cannot start this EUD map."), false};
        if (m.fit == Fit::LeavesOut) return {tr(L"The game leaves out Brood War content: ") + widen(m.misfit), true};
        if (m.alone) return {tr(L"The game needs an opponent to count a victory."), true};
        return {{}, true};
    }
    void paintMap(draw::Canvas& c, const Mission& m, draw::Rect a) {
        const bool one = !gModCampaign.language.empty();
        const std::wstring whose = !m.modMap ? tr(L"Game file") : one && !m.ownMap ? tr(L"All languages") : tr(L"Mod file");
        c.text({a.left, a.top, a.right, a.top + scale(28)}, whose, m.modMap ? kGood : kDim, draw::kMiddle);
        int x = a.left + c.measure(whose) + scale(20);
        x = button(c, x, a.top, tr(L"Replace map\x2026"), [mission = m] { modMissionReplace(mission); }, tr(L"Use your own map for this mission"));
        x = button(c, x, a.top, tr(L"Edit map"), [mission = m] { modMissionEdit(mission); }, m.modMap ? tr(L"Open the map in a tab") : tr(L"Copy the game map to the mod and open it"));
        x = button(c, x, a.top, tr(L"Edit briefing"), [mission = m] { modMissionBriefing(mission); }, m.modMap ? tr(L"Open the map in the Briefing workspace") : tr(L"Copy the game map to the mod and open its briefing"));
        x = button(c, x, a.top, tr(L"Edit map data"), [mission = m] { modMissionData(mission); }, tr(L"Set which units, upgrades and technologies players can use"));
        if (one ? m.ownMap : m.modMap && m.gameMap) button(c, x, a.top, tr(L"Reset map"), [mission = m] { modMissionReset(mission); }, one ? tr(L"Use the map for all languages") : tr(L"Reset to the game map"));
        int top = a.top + scale(44);
        if (const auto [why, starts] = mapProblem(m); !why.empty()) {
            const bool converts = m.fit == stardraft::MissionMapFit::Converts;
            const draw::Rect r{a.left, top - scale(4), a.right, top + scale(24)};
            c.text(r, why, starts ? kWarn : kBad, draw::kMiddle | draw::kEllipsis);
            if (converts) button(c, a.left + c.measure(why) + scale(16), r.top, tr(L"Convert map"), [mission = m] { modMissionConvert(mission); }, tr(L"Make the map work in this campaign"));
            top += scale(36);
        }
        draw::Bitmap& b = modMapPicture(m);
        if (b.width() <= 0 || b.height() <= 0) return;
        const int w = std::min(a.width(), scale(640)), h = std::min(a.bottom - top, scale(640));
        const double k = std::min(double(w) / b.width(), double(h) / b.height());
        if (k <= 0) return;
        const draw::Rect r{a.left, top, a.left + int(b.width() * k), top + int(b.height() * k)};
        c.bitmap(b, {0, 0, b.width(), b.height()}, r, true);
        c.frame(r, kBorder);
    }
};
bool modCampaignOf(const std::string& file, int& mission, int& story) {
    if (!modCampaignList()) return false;
    const ModCampaignState& s = gModCampaign;
    const auto has = [&](int m) {
        const auto& all = s.missions[size_t(m)].stories;
        for (size_t k = 0; k < all.size(); ++k)
            if (modFileIsUsed(file, all[k].name)) return mission = m, story = int(k), true;
        return false;
    };
    if (s.selected >= 0 && s.selected < int(s.missions.size()) && has(s.selected)) return true;  // (more than one mission can have the text)
    for (int m = 0; m < int(s.missions.size()); ++m)
        if (has(m)) return true;
    return false;
}
