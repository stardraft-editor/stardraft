// The Mod page of a game mod's tab (File > Mod; portable view, the SDL program shows it: sdl_project.inc): the plugins
// of Samase in the mod, each on or off, and what they add: mtl's settings (samase\mtl.ini) as values, the file as text
// for the settings with more than one value, the .dat files for a map, and aice's iscript.txt.
// The model is stardraft::mod_plugins (include/stardraft/mod_plugins.h). The settings' changes have Undo and Redo.

#include "stardraft/mod_campaign.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_plugins.h"

namespace mp = stardraft::mod_plugins;

// The program's: a plugin's file and the licences (built into the program); empty: this system has none.
stardraft::Bytes modPluginFile(const std::string& name);
void modPutDatInMap();     // (sdl_project.inc: asks for a map and puts the mod's .dat files in it)
void aiModPluginsChanged();  // (the AI scripts read the mod's plugins again)
std::vector<std::string> aiModProblems();  // (sdl_ai_scripts.inc)
const stardraft::SavedValues& modSavedValues();  // (views_mod_values.inc: the mod's saved campaign values)
bool modValuesShow();  // (the page has the saved values: Undo is of them)
bool modValuesCanUndo(bool redo);
bool modValuesUndo(bool redo, size_t steps);
std::wstring modValuesStepName(bool redo);
UndoHistory modValuesHistory();
bool modSetPlugin(const std::string& id, bool on);
void modValuesSettingsAgain(const std::string& before, const std::string& now, const std::string& map);  // (the maps start the values' script when the settings ask for one)

// The text of a settings file of mtl that a page shows, with its steps for Undo: the mod's, or the one of a mission.
struct ModSettingsDoc {
    std::string ini;
    std::string broken;  // why it cannot be changed (a mission's file that is no text)
    std::vector<mp::Problem> problems;
    std::vector<std::pair<std::string, std::wstring>> steps;  // the file's text after each step, and the step's name
    size_t at = 0;
    size_t wheelStep = 0;  // the undo step that the wheel made last (0: none), and when
    std::chrono::steady_clock::time_point wheelTime;
    int wheelOn = -1, wheelOf = -1;  // the control that a step is on now, and the one of that undo step

    virtual ~ModSettingsDoc() = default;
    virtual void look() = 0;     // at each paint: the file again when it changed
    virtual void refresh() = 0;  // before a change
    virtual bool write(const std::string& text) = 0;
    virtual const std::string* below() const { return nullptr; }  // of a mission: the mod's settings, which count where it sets none
    virtual std::string file() const = 0;

    // `wheel`: a step of the wheel; the ones that follow it at once, of the same setting, are the same undo step.
    void edit(const std::wstring& name, std::string text, bool wheel = false) {
        if (below() && text.find_first_not_of(" \t\r\n") == text.npos) text.clear();  // (nothing left: a mission needs no file)
        if (text == ini || !write(text)) return;
        const auto now = std::chrono::steady_clock::now();
        const bool more = wheel && wheelStep == at && at > 0 && at + 1 == steps.size() && wheelOn == wheelOf && steps[at].second == name && now - wheelTime < std::chrono::seconds(1);
        if (more) steps[at].first = text;
        else {
            steps.resize(at + 1);
            steps.push_back({text, name});
            ++at;
        }
        wheelStep = wheel ? at : 0, wheelOf = wheelOn, wheelTime = now;
    }
    bool canUndo(bool redo) const { return redo ? at + 1 < steps.size() : at > 0; }
    std::wstring stepName(bool redo) const { return canUndo(redo) ? steps[at + (redo ? 1 : 0)].second : std::wstring(); }
    bool undo(bool redo, size_t count) {
        refresh();
        size_t to = at;
        while (count-- && (redo ? to + 1 < steps.size() : to > 0)) to += redo ? 1 : size_t(-1);
        if (to == at || !write(std::string(steps[to].first))) return false;
        at = to;
        return true;
    }
    UndoHistory history() const {
        UndoHistory h;
        for (size_t i = at; i > 0 && h.done.size() < kHistoryShown; --i) h.done.push_back(steps[i].second);
        for (size_t i = at + 1; i < steps.size() && h.redo.size() < kHistoryShown; ++i) h.redo.push_back(steps[i].second);
        return h;
    }
};
struct ModPageState final : ModSettingsDoc {
    const stardraft::GameMod* mod = nullptr;
    std::filesystem::file_time_type time{};  // (the file's: another program can save it)
    std::set<std::string> on;  // the plugins that the mod has
    std::vector<std::string> other;  // the other lines of its list
    std::vector<stardraft::GameMod::Map> maps;
    bool mapsRead = false;
    std::chrono::steady_clock::time_point mapsTime;

    void look() override;
    void refresh() override { look(); }
    bool write(const std::string& text) override;
    std::string file() const override { return "mtl.ini"; }
};
inline ModPageState gModPage;
void modMapsChanged() { gModPage.mapsRead = false; }
void modStartWithMap(const std::filesystem::path& map);  // (sdl_project.inc)
std::wstring shellMapDetails(const std::filesystem::path& path);          // (sdl_recent_previews.inc, with shellMapPicture)
void shellMapPictureCome(std::function<void()> then);  // a picture is ready: `then`
void modFilesShow(const std::string& name);  // (sdl_mod_files.inc: a file of the mod in the Files workspace)

// Reads what the page shows; the settings again when the file changed.
inline void modPageRefresh(bool again = false) {
    const stardraft::GameMod* mod = activeGameMod();
    if (mod != gModPage.mod) gModPage = {}, gModPage.mod = mod, again = true;
    if (!mod) return;
    // (the maps on the disk can change: read again, but not at each paint)
    if (const auto now = std::chrono::steady_clock::now(); !std::exchange(gModPage.mapsRead, true) || now - gModPage.mapsTime > std::chrono::seconds(2))
        gModPage.maps = mod->maps(), gModPage.mapsTime = std::chrono::steady_clock::now();
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(mp::settingsFile(*mod), ec);
    if (!again && time == gModPage.time) return;
    gModPage.time = time;
    gModPage.on.clear();
    for (const mp::Plugin& p : mp::known())
        if (mp::has(*mod, p.id)) gModPage.on.insert(p.id);
    std::string ini;
    mp::readText(mp::settingsFile(*mod), ini);
    if (gModPage.steps.empty() || ini != gModPage.ini) gModPage.steps = {{ini, L""}}, gModPage.at = 0;
    gModPage.ini = ini;
    gModPage.problems = mp::checkSettings(ini);
}
inline void modPageForget(const stardraft::GameMod* mod) {
    if (mod && gModPage.mod == mod) gModPage = {};
}
// The plugin is on, and else it is turned on: a change asks for it. False: a box said why it cannot be.
bool modNeedsPlugin(const char* id);
inline bool modPageWrite(const std::string& ini) {
    std::string err;
    const std::string before = gModPage.ini;
    if (!modNeedsPlugin("mtl")) return false;
    if (!mp::writeText(mp::settingsFile(*gModPage.mod), ini, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not save the settings")), false;
    std::error_code ec;
    gModPage.ini = ini, gModPage.problems = mp::checkSettings(ini);
    gModPage.time = std::filesystem::last_write_time(mp::settingsFile(*gModPage.mod), ec);
    modValuesSettingsAgain(before, ini, "");
    return true;
}
inline void ModPageState::look() { modPageRefresh(); }
inline bool ModPageState::write(const std::string& text) { return mod && modPageWrite(text); }
inline void modPageEdit(const std::wstring& name, const std::string& ini) { gModPage.edit(name, ini); }
bool modPageShows() { return gWorkspace == Workspace::Project && activeGameMod(); }
bool modPageCanUndo(bool redo) { return modValuesShow() ? modValuesCanUndo(redo) : gModPage.canUndo(redo); }
std::wstring modPageStepName(bool redo) { return modValuesShow() ? modValuesStepName(redo) : gModPage.stepName(redo); }
bool modPageUndo(bool redo, size_t count) { return modValuesShow() ? modValuesUndo(redo, count) : gModPage.undo(redo, count); }
UndoHistory modPageHistory() { return modValuesShow() ? modValuesHistory() : gModPage.history(); }

// The settings of one mission (samase\mtl_map.ini in the folder of its map), which the Campaign page shows on top of the mod's. Each file has its own steps.
void modCampaignChanged(const std::string& name);  // (views_mod_campaign.inc)
struct ModMissionDoc final : ModSettingsDoc {
    struct History {
        std::vector<std::pair<std::string, std::wstring>> steps;
        size_t at = 0;
    };
    std::filesystem::path folder;
    std::string map, name;  // the mission's map, and the file's name in the mod
    std::string stamp;      // the mod's files when it was read
    int rev = -1;
    bool there = false, shows = false;  // (shows: the page has it now)
    std::map<std::string, History> histories;

    std::string key() const { return narrow(folder.wstring()) + "|" + map; }
    // The mission that the page shows; the file again when the mod's files changed.
    void bind(const std::filesystem::path& f, const std::string& m, const std::string& now, int r) {
        modPageRefresh();
        if (folder != f || map != m) {
            if (!map.empty()) histories[key()] = {std::move(steps), at};
            folder = f, map = m, wheelStep = 0;
            const auto it = histories.find(key());
            steps = it == histories.end() ? decltype(steps){} : it->second.steps, at = it == histories.end() ? 0 : it->second.at;
        } else if (stamp == now && rev == r) {
            return;
        }
        stamp = now, rev = r;
        refresh();
    }
    void forget(const std::filesystem::path& f) {
        std::erase_if(histories, [&](const auto& h) { return h.first.starts_with(narrow(f.wstring()) + "|"); });
        if (samePath(folder, f)) *this = {};
    }
    void look() override {}
    void refresh() override {
        if (map.empty()) return;
        const stardraft::ModFolderFiles files(shellState().data, folder);
        name = stardraft::campaignPlace(files, mp::missionSettingsName(map));
        there = files.has(name), broken.clear();
        std::string text;
        if (!get(files, text, broken)) return ini.clear(), problems.clear();
        if (text.find('\0') != text.npos) broken = "The file is not text";
        if (steps.empty() || text != steps[at].first) steps = {{text, L""}}, at = 0;
        ini = std::move(text), problems = mp::checkSettings(ini);
    }
    bool write(const std::string& text) override {
        const stardraft::ModFolderFiles files(shellState().data, folder);
        std::string now, err = broken;
        const bool same = err.empty() && files.has(name) == there && get(files, now, err) && now == ini;
        if (!same && err.empty()) err = "Another program changed the file. Try again.";
        const std::string before = ini;
        if (same && !text.empty() && !modNeedsPlugin("mtl")) return false;
        const bool ok = same && (text.empty() ? !there || files.reset(name, err) : files.write(name, {text.begin(), text.end()}, err));
        if (ok) ini = text, there = !text.empty(), problems = mp::checkSettings(ini);
        modCampaignChanged(name);
        if (!ok) shellErrorBox(trMessage(err), shellTr(L"Could not save the settings"));
        else modValuesSettingsAgain(before, text, map);
        return ok;
    }
    const std::string* below() const override { return &gModPage.ini; }
    std::string file() const override { return "mtl_map.ini"; }

private:
    bool get(const stardraft::ModFolderFiles& files, std::string& text, std::string& err) const {
        stardraft::Bytes b;
        bool own = false;
        text.clear();
        if (!files.has(name)) return true;
        if (!files.read(name, b, own, err)) return err = err.empty() ? "The file cannot be read" : err, false;
        return text.assign(b.begin(), b.end()), true;
    }
};
inline ModMissionDoc gModMission;

// Turns a plugin of the mod on or off.
bool modSetPlugin(const std::string& id, bool on) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return false;
    std::string err;
    stardraft::Bytes iscript;
    if (on && id == "aice") {  // (the mod's own scripts, else the game's)
        std::string own;
        if (mp::readText(mp::scriptFile(*mod, "iscript.bin"), own)) iscript.assign(own.begin(), own.end());
        else shellState().data.readFile("scripts\\iscript.bin", iscript, err);
    }
    err.clear();
    const bool ok = on ? mp::add(*mod, id, modPluginFile(id + ".dll"), modPluginFile("licence.txt"), iscript, err) : mp::remove(*mod, id, err);
    if (!ok) shellErrorBox(trMessage(err), on ? shellTr(L"Could not add the plugin") : shellTr(L"Could not remove the plugin"));
    modPageRefresh(true);
    aiModPluginsChanged();
    if (id == "aice") dataModPluginsChanged();
    return ok;
}

// --- The colors of a light -------------------------------------------------------------------------------------------
// mtl's colors are factors: 1 is no change, 0 none of that color, above 1 brighter.
constexpr float kTintMax = 2;
inline float tintStep(float v) { return std::round(v * 20) / 20; }  // (a slider's steps)
inline std::wstring tintNumber(float v, int decimals = 2) {
    wchar_t b[32];
    std::swprintf(b, 32, L"%.*f", decimals, double(v));
    return b;
}
inline std::string tintPart(float v) {  // (as few digits as it needs: 0.5, 1.0, 0.333)
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", double(v));
    std::string s = b;
    while (s.back() == '0' && s[s.size() - 2] != '.') s.pop_back();
    return s;
}
inline std::string tintText(const std::array<float, 3>& rgb) { return "(" + tintPart(rgb[0]) + ", " + tintPart(rgb[1]) + ", " + tintPart(rgb[2]) + ")"; }
inline std::array<float, 3> tintOf(const std::string& text) {
    std::array<float, 3> v{1, 1, 1};
    const char* p = text.c_str();
    for (size_t k = 0; k < 3; ++k) {
        while (*p && !std::isdigit(static_cast<unsigned char>(*p)) && *p != '.' && *p != '-') ++p;
        char* end = nullptr;
        const float x = std::strtof(p, &end);
        if (end == p) break;
        v[k] = x, p = end;
    }
    return v;
}
// The color's text with the parts of `rgb` that are other ones; the rest of the text stays.
inline std::string tintInto(std::string text, const std::array<float, 3>& rgb) {
    const std::array<float, 3> was = tintOf(text);
    for (size_t k = 0; k < 3; ++k)
        if (rgb[k] != was[k]) text = mp::withTuplePart(text, k, tintPart(rgb[k]));
    return text;
}
// The text of a color of the settings: the file's (`now`), else what the game has.
inline std::string tintNow(const mp::Setting& s, const std::optional<std::string>& now) {
    return now && mp::valueProblem(s, *now).empty() ? *now : s.hint;
}
// The color as it is on a light gray.
inline void tintSwatch(draw::Canvas& c, draw::Rect r, const std::array<float, 3>& rgb) {
    const auto b = [](float v) { return uint8_t(std::clamp(v * 160.0f, 0.0f, 255.0f)); };
    c.roundBox(r, draw::rgb(b(rgb[0]), b(rgb[1]), b(rgb[2])), kBorderStrong, float(scale(3)));
}
inline std::string lightingInto(std::string ini, const mp::Lighting& l) {
    const mp::Lighting was = mp::lighting(ini).value_or(mp::Lighting{});
    const std::array<float, 3> white{1, 1, 1};
    // (a value that does not change keeps its text, and so do its parts; white and no cycle are the defaults)
    const auto into = [&](const char* key, const std::array<float, 3>& before, const std::array<float, 3>& now) {
        const std::string text = mp::value(ini, "lighting", key).value_or("");
        ini = mp::withValue(ini, "lighting", key, now == white ? std::nullopt : std::optional<std::string>(!text.empty() && tintOf(text) == before ? tintInto(text, now) : tintText(now)));
    };
    if (l.start != was.start) into("start", was.start, l.start);
    if (l.end != was.end) into("end", was.end, l.end);
    if (l.cycle != was.cycle) ini = mp::withValue(ini, "lighting", "cycle", l.cycle ? std::optional<std::string>(std::to_string(l.cycle)) : std::nullopt);
    return ini;
}
// Changes the settings file of the mod in `folder` (a map's tab: the Mod lighting card), and its open maps have the light at once.
// The mod must have the plugin mtl. `was`, `now`: the file's text before and after. `own`: a mission's mtl_map.ini, in place of the mod's file.
inline bool modLightWrite(const std::filesystem::path& folder, const std::function<std::string(const std::string&)>& change, std::string& was, std::string& now, std::string& err, const std::filesystem::path& own = {}) {
    stardraft::GameMod mod;
    if (!mod.open(folder, err)) return false;
    std::vector<std::pair<ModMapData*, bool>> maps;  // (a map with data of its own has its own; true: no other change of the mod waits to be read)
    const std::string stamp = modFilesStamp(folder);
    for (const auto& m : gModMapData)
        if (samePath(m->folder, folder)) maps.push_back({m.get(), m->stamp == stamp});
    if (!mp::has(mod, "mtl")) return err = "The mod needs the mtl plugin", false;
    was.clear();
    const std::filesystem::path file = own.empty() ? mp::settingsFile(mod) : own;
    mp::readText(file, was);
    if (!mp::checkSettings(was).empty()) return err = own.empty() ? "samase/mtl.ini has a problem. Correct it on the Mod page first." : "samase/mtl_map.ini of the map has a problem.", false;
    now = change(was);
    if (now != was && !mp::writeText(file, now, err)) return false;
    // The mod's own page: a step of it, when it shows this file.
    if (own.empty() && gModPage.mod && samePath(gModPage.mod->folder(), folder) && gModPage.ini == was && now != was) {
        gModPage.steps.resize(gModPage.at + 1);
        gModPage.steps.push_back({now, tr(L"Lighting")}), ++gModPage.at;
        gModPage.ini = now;
    }
    const std::string after = modFilesStamp(folder);
    for (const auto& [m, same] : maps) {
        mdat::readLighting(*m->data);
        if (same) m->stamp = m->seen = after;
    }
    return true;
}

#include "views_mod_settings.inc"

// The unit effects that stop the game (SCR-349), for Start mod and Build program: in the mod's settings and those of each mission.
std::vector<stardraft::CampaignMission> modValuesMissions(const stardraft::ModFolderFiles& files);  // (views_mod_values.inc)
std::vector<std::string> modEffectProblems() {
    std::vector<std::string> out;
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !mp::has(*mod, "mtl")) return out;
    dataLoadForProject();  // (the sizes of the units)
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    std::vector<std::string> names{"samase\\mtl.ini"};
    for (const auto& m : modValuesMissions(files))
        if (m.modSettings && !m.map.empty()) names.push_back(stardraft::campaignPlace(files, mp::missionSettingsName(m.map)));
    for (const std::string& name : names) {
        stardraft::Bytes b;
        bool own = false;
        std::string error;
        if (!files.has(name) || !files.read(name, b, own, error)) continue;
        for (const auto& s : mp::sections(std::string(b.begin(), b.end())))
            if (int u = 0, l = 0; mp::effectName(s.name, u, l))
                if (const std::wstring why = ModSettingsPart::changeProblem(s); !why.empty()) out.push_back(name + " line " + std::to_string(s.line + 1) + ": " + narrow(why));
    }
    return out;
}

// The Mod page, or (with a mission's settings) the same settings on the Campaign page.
void modDataTab(const char* dat);  // (sdl_mod_files.inc: the Data page with a tab, and the Campaign page with Replace maps)
void modReplaceMaps(int campaign);
class ModPageView final : public draw::View {
public:
    explicit ModPageView(ModSettingsDoc& d = gModPage) : d_(d), part_(d) {}
    // Goes to the setting of a line of the file (from 0).
    void show(int line) { goTo_ = line, invalidate(); }  // (at the next paint: the file can be another one until then)
    bool showsMaps() const { return part_.showsMaps(); }
    int goPage_ = -1;
    void page(int tab) { goPage_ = tab, invalidate(); }  // (at the next paint: another mod's tab starts on its Overview)
    // The mod's own page: the views of the tabs Overview and Saved values, which come after this file (views_mod_home.inc).
    std::function<void(int tab, draw::Rect room)> body;
    std::function<std::set<std::string>()> changed;  // what the mod changes, as the keys of the Overview's boxes and buttons (areas)
    void hold(draw::View& v) { add(v, {0, 0, 0, 0}), v.setVisible(false); }
    bool focusable() const override { return true; }

    void paint(draw::Canvas& c) override {
        d_.look();
        hits_.clear(), slides_.clear();
        painted_ = d_.ini;
        part_.begin(*this, c, mouse_, hits_);
        c.fill({0, 0, width(), height()}, kBg);
        const stardraft::GameMod* mod = gModPage.mod;
        if (!mod) return;
        if (std::exchange(shown_, mod->folder()) != mod->folder()) part_.forget(), scroll_ = 0;  // (another mod's tab)
        if (const int tab = std::exchange(goPage_, -1); tab >= 0) part_.page(tab), scroll_ = 0;
        const bool mission = d_.below() != nullptr;
        if (mission && std::exchange(shownMap_, gModMission.map) != gModMission.map) part_.close(), scroll_ = 0;
        if (const int line = std::exchange(goTo_, -1); line >= 0 && part_.show(line)) showLine_ = true;
        const int x0 = mission ? 0 : scale(24), w = std::min(width() - 2 * x0, scale(760));
        int y = (mission ? 0 : scale(16)) - scroll_;
        if (!mission) {
            title(c, x0, y, width() - x0);
            const std::wstring path = mod->folder().wstring();
            const draw::Rect at{x0, y, std::min(x0 + w, x0 + c.measure(path)), y + scale(22)};
            c.text(at, path, at.contains(mouse_) ? kText : kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
            hits_.push_back({at, [] { command(ID_GAMEMOD_FOLDER); }, tr(L"Open mod folder")});
            y += scale(36);
        } else if (!d_.broken.empty()) {
            return c.text({x0, y, width(), y + scale(28)}, tr(L"Could not read the settings. ") + widen(d_.broken), kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        }
        const ModSettingsPart::Tab tab = part_.tabs(x0, mission ? x0 + w : width() - x0, y);
        if (std::exchange(part_.turned, false)) scroll_ = 0;
        const int wide = std::min(width() - 2 * x0, scale(1200));
        if (tab == ModSettingsPart::Overview) y = overview(c, x0, y, wide);
        const int least = y + scale(220), bottom = std::max(tab == ModSettingsPart::Overview ? least : y, height());  // (a low window: the page scrolls to the list)
        if (body) body(tab, {x0, y, std::min(width() - scale(4), x0 + scale(1200)), bottom});
        if (tab == ModSettingsPart::Values) return void(contentH_ = scroll_ = 0);
        if (tab == ModSettingsPart::Overview) return void(finish(c, std::max(least, height() - scroll_)));
        // (settings that are there, of a plugin that somebody turned off: a change turns it on)
        if (ModSettingsPart::isSettings(tab) && !gModPage.on.count("mtl") && !mp::sections(d_.ini).empty())
            button(c, x0, y, tr(L"Turn on mtl"), [] { modSetPlugin("mtl", true), modCampaignChanged(gModMission.name); }, tr(L"The game reads these settings only with this plugin")), y += scale(38);
        if (tab == ModSettingsPart::Maps) {
            const auto folder = gModPage.mod->folder();
            std::vector<std::filesystem::path> closed;
            for (const stardraft::GameMod::Map& m : gModPage.maps)
                if (m.there && findOpenMap(m.path) < 0) closed.push_back(m.path);
            int bx = button(c, x0, y, tr(L"New map"), [] { command(ID_GAMEMOD_NEWMAP); });
            bx = button(c, bx, y, tr(L"Add maps\x2026"), [this, folder] { addModMaps(pickModMaps(), folder), invalidate(); });
            if (closed.size() > 1) bx = button(c, bx, y, tr(L"Open all maps"), [closed, folder] { openMapsWithMod(closed, folder); });
            if (gModPage.on.count("mtl")) button(c, bx, y, tr(L"Add .dat files to map\x2026"), [] { modPutDatInMap(); });
            y += scale(38);
            shellMapPictureCome([this] { invalidate(); });
            const int cw = scale(kitpaint::kMapCardW), ch = scale(kitpaint::kMapCardH), gap = scale(kitpaint::kMapCardGap), across = std::max(1, (w + gap) / (cw + gap));
            const int n = int(gModPage.maps.size());
            for (int k = 0; k < n; ++k) {
                const int left = x0 + k % across * (cw + gap), at = y + k / across * (ch + gap);
                mapCard(c, {left, at, left + cw, at + ch}, gModPage.maps[size_t(k)]);
            }
            y += (n + across - 1) / across * (ch + gap);
        }
        if (tab == ModSettingsPart::Plugins) {
            for (const mp::Plugin& p : mp::known()) {
                const bool on = gModPage.on.count(p.id) > 0;
                const draw::Rect r{x0, y, x0 + w, y + scale(30)}, check{r.left, r.top, std::min(r.right, r.left + scale(40) + c.measure(tr(widen(p.title)))), r.bottom};
                c.fill({r.left, r.bottom - 1, r.right, r.bottom}, kBorder);
                kitpaint::drawCheck(c, check, tr(widen(p.title)), on, check.contains(mouse_));
                hits_.push_back({check, [this, id = std::string(p.id), on] { modSetPlugin(id, !on), invalidate(); }, widen(p.source)});
                y = r.bottom;
            }
            if (gModPage.on.count("aice")) {
                y += scale(10);
                button(c, x0, y, tr(L"Open iscript.txt"), [] {
                    const auto file = mp::iscriptFile(*activeGameMod()).lexically_relative(activeGameMod()->folder());
                    std::string name = narrow(file.wstring());
                    std::replace(name.begin(), name.end(), '/', '\\');
                    modFilesShow(name);
                });
                y += scale(30);
            }
        }
        if (ModSettingsPart::isSettings(tab)) {
            for (const mp::Problem& p : d_.problems) {
                const draw::Rect line{x0, y, x0 + w, y + scale(24)};
                if (line.contains(mouse_)) c.fill(line, kRowHot);
                hits_.push_back({line, [this, at = p.line - 1] {
                    if (!part_.show(at)) return editText();
                    showLine_ = true, invalidate();
                }, tr(L"Go to setting")});
                c.icon({x0, y, x0 + scale(18), y + scale(22)}, int(UiIcon::Error), kTrigRed, scale(16));
                c.text({x0 + scale(24), y, x0 + w, y + scale(22)}, tr(L"Line ") + std::to_wstring(p.line) + L": " + widen(p.text), kTrigRed, draw::kLeft | draw::kMiddle | draw::kEllipsis);
                y += scale(24);
            }
            y += scale(d_.problems.empty() ? 0 : 10);
            if (tab == ModSettingsPart::Effects) y = part_.unitEffects(x0, y, w);
            if (tab == ModSettingsPart::Auras) y = part_.auras(x0, y, w);
            if (tab == ModSettingsPart::Tooltips) y = part_.tooltips(x0, y, w);
            if (tab == ModSettingsPart::Sounds) y = part_.remaps(x0, y, w, true);
            if (tab == ModSettingsPart::Messages) y = part_.remaps(x0, y, w, false);
            const char* group = tab == ModSettingsPart::General ? "" : nullptr;
            for (size_t k = 0; group && k < mp::settings().size(); ++k) {
                const mp::Setting& s = mp::settings()[k];
                if (!part_.takes(s)) continue;
                if (std::string_view(group) != s.group) {
                    y = part_.perUnit(x0, y, w, group);
                    y += scale(8);
                    kitpaint::drawSectionHeader(c, x0, x0 + w, y, scale(24), tr(widen(s.group)));
                    y += scale(28);
                    group = s.group;
                }
                if (s.type != mp::SettingType::Color) {
                    y = part_.setting(x0, y, w, s);
                    continue;
                }
                part_.seen(part_.lineOf(s), y);
                const mp::MissionValue has = part_.valueOf(s);
                const auto& now = has.value;
                const bool from = mission && !has.own;  // (the mod's)
                const draw::Rect whole{x0, y, x0 + w, y + scale(30)}, r{x0, y, whole.right - (mission ? scale(30) : 0), whole.bottom};
                part_.name(whole, s.key, tr(widen(s.name)), mission && has.own);
                std::wstring text = now ? widen(*now) : tr(L"Default");
                if (s.type == mp::SettingType::Color) {
                    std::array<float, 3> rgb = tintOf(tintNow(s, now));
                    if (drag_ == int(k)) rgb = dragRgb_, text = widen(tintInto(tintNow(s, now), rgb));
                    const int right = r.right - scale(6) - scale(150), left = ModSettingsPart::controlLeft(r.left);
                    tintSwatch(c, {right - scale(34), r.top + scale(6), right - scale(8), r.bottom - scale(6)}, rgb);
                    const int each = (right - scale(42) - left) / 3;
                    if (each >= scale(70))
                        for (int part = 0; part < 3; ++part) {
                            const draw::Rect cell{left + part * each, r.top, left + (part + 1) * each - scale(8), r.bottom};
                            static const wchar_t* const letters[3] = {L"R", L"G", L"B"};
                            c.text({cell.left, cell.top, cell.left + scale(16), cell.bottom}, letters[part], kDim, draw::kLeft | draw::kMiddle);
                            const Slide slide{{cell.left + scale(20), cell.top, cell.right - scale(8), cell.bottom}, int(k), part, rgb};
                            const bool over = drag_ == int(k) ? dragPart_ == part : drag_ < 0 && cell.contains(mouse_);
                            kitpaint::drawSliderFace(c, slide.r.left, slide.r.right, (cell.top + cell.bottom) / 2, rgb[size_t(part)] / kTintMax, over);
                            slides_.push_back(slide);
                        }
                }
                const int vw = std::min(c.measure(text) + scale(14), scale(360));
                value(c, {r.right - scale(6) - vw, r.top + scale(3), r.right - scale(6), r.bottom - scale(3)}, text, !now || from, now && !from && !mp::valueProblem(s, *now).empty(),
                      [this, k](draw::Rect at) { edit(k, at); }, widen(std::string("[") + s.section + "] " + s.key));
                const std::function<void(const std::string&)> clear = has.own ? [this, k](const std::string& was) { write(k, was, std::nullopt); } : std::function<void(const std::string&)>();
                if (mission && clear) part_.resetButton(whole, [this, clear] { clear(part_.ini()); });
                part_.rowMenu(whole, s.section, s.key, now, tr(widen(s.name)), clear, [this, k](const std::string& was, const std::string& v) { write(k, was, v); }, tr(mission ? L"Reset" : L"Use default"));
                y = r.bottom;
            }
            y += scale(12);
            button(c, x0, y, tr(L"Edit as text"), [this] { editText(); });
            y += scale(28);
        }
        finish(c, y + scale(24));
    }
    void toEnd() { scroll_ = std::max(0, contentH_ - height()), invalidate(); }
    // The end of a paint: the page's height is known.
    void finish(draw::Canvas& c, int end) {
        contentH_ = end + scroll_;
        if (std::exchange(showLine_, false) && part_.lineY >= 0) scroll_ += part_.lineY - height() / 3, invalidate();  // (the problem's setting)
        if (const int to = std::clamp(scroll_, 0, std::max(0, contentH_ - height())); to != scroll_) scroll_ = to, invalidate();
        if (focusAt_ >= 0 && hasFocus()) {
            std::vector<size_t> stops = focusStops();
            if (stops.empty()) return;
            focusAt_ = std::min(focusAt_, int(stops.size()) - 1);
            paintFocusOutline(c, hits_[stops[size_t(focusAt_)]].r);
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (drag_ >= 0 && (dragMod_ != gModPage.mod || dragMod_ != activeGameMod())) {  // (another tab came with the slider held)
            drag_ = -1;
            if (draw::Host* h = host()) h->capture(*this, false);
            return invalidate(), true;
        }
        if (drag_ >= 0) {  // (a color's slider: the value is written when the mouse button goes up)
            dragRgb_[size_t(dragPart_)] = tintStep(std::clamp(float(e.pt.x - dragTrack_.left) / float(std::max(1, dragTrack_.width())), 0.0f, 1.0f) * kTintMax);
            if (e.kind == draw::MouseKind::Up) {
                const mp::Setting& s = mp::settings()[size_t(std::exchange(drag_, -1))];
                if (draw::Host* h = host()) h->capture(*this, false);
                if (dragRgb_ != dragFrom_) d_.edit(tr(widen(s.name)), part_.with(d_.ini, s, tintInto(tintNow(s, part_.valueOf(s).value), dragRgb_)));
            }
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Wheel) {
            if (painted_ != d_.ini) return invalidate(), true;  // (the click areas are of the text before)
            stepsOn(e.pt);
            if (const Slide* s = slideAt(e.pt); s && draw::wheelStep(e)) return stepSlide(*s, e.wheel > 0 ? 1 : -1), true;
            if (const Hit* h = stepAt(e.pt); h && draw::wheelStep(e)) {  // (a part of a notch waits)
                wheelAcc_ += e.wheel;
                const int n = int(wheelAcc_);
                wheelAcc_ -= float(n);
                if (n) {
                    const auto step = h->step;
                    step(n);
                }
                return invalidate(), true;
            }
            wheelAcc_ = 0;
            scroll_ = std::clamp(scroll_ - int(e.wheel * float(scale(60))), 0, std::max(0, contentH_ - height()));
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();
            focusAt_ = -1;
            if (painted_ != d_.ini) return invalidate(), true;  // (the click areas are of the text before)
            for (const Slide& s : slides_)
                if (draw::Rect{s.r.left - scale(8), s.r.top, s.r.right + scale(8), s.r.bottom}.contains(e.pt)) {
                    dragMod_ = gModPage.mod, drag_ = s.setting, dragPart_ = s.part, dragRgb_ = dragFrom_ = s.rgb, dragTrack_ = s.r;
                    dragRgb_[size_t(s.part)] = tintStep(std::clamp(float(e.pt.x - s.r.left) / float(std::max(1, s.r.width())), 0.0f, 1.0f) * kTintMax);
                    if (draw::Host* h = host()) h->capture(*this, true);
                    return invalidate(), true;
                }
            stepsOn(e.pt);
            for (const Hit& h : hits_)
                if (h.click && h.r.contains(e.pt)) {
                    auto f = h.click;
                    return f(), true;
                }
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) {
            if (!hasFocus()) focus();
            if (painted_ != d_.ini) return invalidate(), true;
            for (const Hit& h : hits_)
                if (h.menu && h.r.contains(e.pt)) {
                    auto f = h.menu;
                    return f(e.pt), true;
                }
            return true;
        }
        return false;
    }
    draw::Rect wheelTarget(draw::Point pt) override {  // (a value: draw::WheelGesture)
        if (const Slide* s = slideAt(pt)) return s->r;
        const Hit* h = stepAt(pt);
        return h ? h->r : draw::Rect{};
    }
    int wheelScrolls(draw::Point) override { return contentH_ > height(); }
    // The keys: Tab goes through the controls, Enter or Space selects, Up and Down step a value (else they scroll), the menu
    // key or Shift+F10 opens the menu.
    bool tabWithin(bool back) override {
        const int n = int(focusStops().size()), next = focusAt_ < 0 ? (back ? n - 1 : 0) : focusAt_ + (back ? -1 : 1);
        if (next < 0 || next >= n) return focusAt_ = -1, invalidate(), false;
        focusAt_ = next;
        const draw::Rect& r = hits_[focusStops()[size_t(next)]].r;
        if (r.top < 0) scroll_ += r.top - scale(8);
        if (r.bottom > height()) scroll_ += r.bottom - height() + scale(8);
        return invalidate(), true;
    }
    void tabbedTo(bool back) override { focusAt_ = -1, tabWithin(back); }
    void focusChanged(bool has) override {
        if (!has) invalidate();
    }
    bool key(const draw::KeyEvent& e) override {
        using draw::Key;
        if (!e.down || (e.mods & (draw::kCtrl | draw::kAlt | draw::kSuper))) return false;
        const auto stops = focusStops();
        if (focusAt_ >= 0 && focusAt_ < int(stops.size())) {
            if (painted_ != d_.ini) return invalidate(), true;
            const Hit h = hits_[stops[size_t(focusAt_)]];
            if (e.key == Key::Enter || e.key == Key::Space) return h.click(), true;
            stepsOn({(h.r.left + h.r.right) / 2, (h.r.top + h.r.bottom) / 2});
            if (h.step && (e.key == Key::Up || e.key == Key::Down)) return h.step(e.key == Key::Up ? 1 : -1), true;
            if (e.key == Key::F10 && (e.mods & draw::kShift)) {
                for (const Hit& m : hits_)
                    if (m.menu && m.r.contains({h.r.left + 1, (h.r.top + h.r.bottom) / 2})) {
                        const auto f = m.menu;
                        return f({h.r.left, h.r.bottom}), true;
                    }
                return true;
            }
        }
        const int most = std::max(0, contentH_ - height());
        int to = scroll_;
        switch (e.key) {
        case Key::PageUp: to -= height() * 3 / 4; break;
        case Key::PageDown: to += height() * 3 / 4; break;
        case Key::Up: to -= scale(32); break;
        case Key::Down: to += scale(32); break;
        case Key::Home: to = 0; break;
        case Key::End: to = most; break;
        default: return false;
        }
        scroll_ = std::clamp(to, 0, most);
        return invalidate(), true;
    }
    void captureLost() override {  // (another window came to the front with a slider held: its value is not kept)
        if (std::exchange(drag_, -1) >= 0) invalidate();
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (drag_ >= 0) return draw::Cursor::Hand;
        for (const Slide& s : slides_)
            if (s.r.contains(pt)) return draw::Cursor::Hand;
        for (const Hit& h : hits_)
            if (h.click && h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.click && h.r.contains(pt)) return h.tip;
        return {};
    }
    std::string state() const {
        std::string s = d_.below() ? "; settings:" : "mod plugins=";
        if (!d_.below())
            for (const std::string& p : gModPage.on) s += p + ",";
        if (d_.below() && (!d_.broken.empty() || !gModPage.on.count("mtl"))) s += d_.broken.empty() ? " plugin off" : " broken";
        s += " problems=" + std::to_string(d_.problems.size()) + " steps=" + std::to_string(d_.at) + part_.state();
        if (d_.below())  // (what the mission sets)
            for (const mp::MissionChange& ch : mp::missionChanges(*d_.below(), d_.ini)) s += " {" + ch.section + (ch.key.empty() ? "" : ".") + ch.key + "=" + ch.now.value_or("") + "}";
        return s;
    }

private:
    using Hit = ModSettingsPart::Hit;
    ModSettingsDoc& d_;
    ModSettingsPart part_;
    std::filesystem::path shown_;  // the mod of the last paint
    std::string shownMap_;         // and the mission
    // The settings changed in another program while a box was open: nothing is written.
    bool changedSince(const std::string& was) {
        d_.refresh();
        if (part_.ini() == was) return false;
        return setMessage(tr(L"Another program changed the settings. Try again.")), true;
    }
    struct Slide {  // one of the three sliders of a color
        draw::Rect r;
        int setting, part;
        std::array<float, 3> rgb;
    };
    std::vector<Hit> hits_;
    std::vector<Slide> slides_;
    int drag_ = -1, dragPart_ = 0;  // the setting whose slider is dragged (-1: none)
    const stardraft::GameMod* dragMod_ = nullptr;
    std::array<float, 3> dragRgb_{}, dragFrom_{};
    draw::Rect dragTrack_{};
    draw::Point mouse_{-1, -1};
    int scroll_ = 0, contentH_ = 0;
    std::string painted_;  // the text that the click areas are of
    int focusAt_ = -1;  // the control with the keyboard (of focusStops; -1: none)
    float wheelAcc_ = 0;
    bool showLine_ = false;  // the next paint scrolls to the setting of a problem
    int goTo_ = -1;  // the line that show() goes to

    std::vector<size_t> focusStops() const {
        std::vector<size_t> out;
        for (size_t k = 0; k < hits_.size(); ++k)
            if (hits_[k].click && !hits_[k].hover) out.push_back(k);
        return out;
    }
    // The steps that come now are of the control at `pt`: only steps of one control are one undo step.
    void stepsOn(draw::Point pt) {
        d_.wheelOn = -1;
        for (size_t k = 0; k < slides_.size(); ++k)
            if (slides_[k].r.contains(pt)) d_.wheelOn = 1000000 + int(k);
        int n = 0;
        for (const Hit& h : hits_) {
            if (!h.step) continue;
            if (h.r.contains(pt)) return void(d_.wheelOn = n);
            ++n;
        }
    }
    const Hit* stepAt(draw::Point pt) const {
        for (const Hit& h : hits_)
            if (h.step && h.r.contains(pt)) return &h;
        return nullptr;
    }
    const Slide* slideAt(draw::Point pt) const {
        for (const Slide& s : slides_)
            if (s.r.contains(pt)) return &s;
        return nullptr;
    }
    // A color's value that is read as the text `was` was: nothing when another program changed the file.
    void write(size_t k, std::string was, const std::optional<std::string>& v, bool wheel = false) {
        const mp::Setting& s = mp::settings()[k];
        if (changedSince(was)) return;
        d_.edit(tr(widen(s.name)), part_.with(d_.ini, s, v), wheel);
        invalidate();
    }
    void stepSlide(const Slide& s, int by) {
        auto rgb = s.rgb;
        float& v = rgb[size_t(s.part)];
        v = std::clamp(tintStep(v + float(by) * 0.05f), std::min(0.0f, v), std::max(kTintMax, v));  // (a value past the slider's end does not jump to it)
        if (rgb != s.rgb) write(size_t(s.setting), std::string(part_.ini()), tintInto(tintNow(mp::settings()[size_t(s.setting)], part_.valueOf(mp::settings()[size_t(s.setting)]).value), rgb), true);
    }

    // The mod's name: a click on it or its pencil changes it.
    void title(draw::Canvas& c, int x, int& y, int right) {
        const std::wstring text = widen(gModPage.mod->name());
        const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
        const draw::Rect r{x, y, std::min(right - scale(32), x + c.measure(text)), y + scale(30)};
        c.text(r, text, kText, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        const draw::Rect all{r.left, r.top, r.right + scale(32), r.bottom};
        c.icon({r.right + scale(8), r.top, r.right + scale(24), r.bottom}, int(UiIcon::Rename), all.contains(mouse_) ? kText : kDim, scale(16));
        hits_.push_back({all, [this, r] { rename(r); }, tr(L"Rename mod")});
        y += scale(32);
    }
    void rename(draw::Rect at) {
        stardraft::GameMod* mod = activeGameMod();
        if (!mod) return;
        std::string v, err;
        ValuePopSpec spec;
        spec.type = "Text", spec.title = tr(L"Mod name"), spec.initial = mod->name();
        spec.problem = [](const std::string& t) {
            const std::string why = stardraft::GameMod::nameProblem(modset::trimmed(t));
            return why.empty() ? std::wstring() : trMessage(why);
        };
        if (!shellEditValue(*this, at, spec, v) || mod != activeGameMod()) return;
        if (!mod->setName(modset::trimmed(v), err)) return shellErrorBox(trMessage(err), tr(L"Could not rename the mod"));
        modNamesChanged();
        updateTitle();
        if (gRoot) gRoot->invalidate();
    }
    // The start of a mod (SCR-358): what to do with it now, its maps, what to edit, and what it changes.
    int overview(draw::Canvas& c, int x0, int y, int w) {
        const auto folder = gModPage.mod->folder();
        int x = x0;
        const auto action = [&](UiIcon icon, const std::wstring& text, std::function<void()> click, const std::wstring& tip, bool on = true, bool primary = false) {
            const int bw = c.measure(text) + scale(48);
            if (x > x0 && x + bw > x0 + w) x = x0, y += scale(40);
            const draw::Rect r{x, y, x + bw, y + scale(32)};
            kitpaint::drawButtonFace(c, r, L"", primary ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, !on ? kitpaint::ButtonState::Disabled : r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            const draw::Color ink = !on ? kFaint : primary ? kAccent : kText;
            c.icon({r.left + scale(12), r.top, r.left + scale(28), r.bottom}, int(icon), ink, scale(16));
            c.text({r.left + scale(36), r.top, r.right, r.bottom}, text, ink, draw::kMiddle);
            if (on) hits_.push_back({r, std::move(click), tip});
            x = r.right + scale(8);
        };
        const auto run = [](int id) { return [id] { command(id); }; };
        for (const TopModButton& m : topBarModButtons()) action(m.icon, tr(m.text), run(m.cmd), tr(m.tip), commandEnabled(m.cmd), m.cmd == ID_GAMEMOD_START);
        x += scale(12);
        action(UiIcon::Open, tr(L"Open map\x2026"), [folder] { openMapsWithMod(pickModMaps(), folder); }, tr(L"Open maps with this mod"));
        action(UiIcon::New, tr(L"New map"), run(ID_GAMEMOD_NEWMAP), tr(L"Make a map with this mod"));
        x += scale(12);
        action(UiIcon::Folder, tr(L"Open mod folder"), run(ID_GAMEMOD_FOLDER), L"");
        action(UiIcon::OpenExternal, tr(L"Export mod\x2026"), run(ID_GAMEMOD_EXPORT), tr(L"Copy the mod's files to a folder"));
        y += scale(48);
        const auto section = [&](const wchar_t* name) {
            const int top = y;
            y = kitpaint::drawSectionHeader(c, x0, x0 + w, y, scale(26), tr(name)) + scale(4);
            return top;
        };
        if (!gModPage.maps.empty()) {  // one row: the open ones first
            const int top = section(L"Maps");
            const std::wstring all = tr(L"All maps");
            const draw::Rect link{x0 + w - c.measure(all), top, x0 + w, top + scale(24)};
            c.text(link, all, link.contains(mouse_) ? kText : kAccent, draw::kMiddle);
            hits_.push_back({link, [this] { page(ModSettingsPart::Maps); }, L""});
            shellMapPictureCome([this] { invalidate(); });
            std::vector<const stardraft::GameMod::Map*> maps;
            for (const auto& m : gModPage.maps) maps.push_back(&m);
            std::stable_partition(maps.begin(), maps.end(), [](const auto* m) { return findOpenMap(m->path) >= 0; });
            const int gap = scale(12), across = std::clamp((w + gap) / (scale(230) + gap), 1, 4), each = (w - gap * (across - 1)) / across;
            for (int k = 0; k < std::min(across, int(maps.size())); ++k) mapCard(c, {x0 + k * (each + gap), y, x0 + k * (each + gap) + each, y + scale(kitpaint::kMapTileH)}, *maps[size_t(k)], true);
            y += scale(kitpaint::kMapTileH) + scale(16);
        }
        section(L"Edit");
        y = areas(c, x0, y, w);
        section(L"Changes");
        return y;
    }
    draw::Rect maps_;  // the button Replace maps
    void replaceMaps() {  // (which campaign: a menu)
        std::vector<stardraft::kit::MenuItem> items;
        for (int k = 0; k < 6; ++k) items.push_back(ModSettingsPart::menuItem(tr(widen(stardraft::campaignTitle(k))), UiIcon::Campaign, [k] { modReplaceMaps(k); }));
        shellPopupMenuAt(*this, {maps_.left, maps_.bottom}, std::move(items), tr(L"Replace maps"), {});
    }
    // What a modder comes to do (SCR-358): a box for each kind of work, with a button for each place where it is done and, in the
    // accent's color, for what starts at once. A dot: the mod changes something there (at a box's title: with no button of its own).
    int areas(draw::Canvas& c, int x0, int y, int w) {
        struct Place {
            UiIcon icon;
            std::wstring name;
            std::string key;  // of `changed`
            std::function<void()> go;
            bool starts = false;
        };
        struct Area {
            UiIcon icon;
            const wchar_t* name;
            const char* key;
            std::vector<Place> places;
        };
        const auto data = [](const char* dat) { return Place{::tabIcon(datTabOf(dat)), ::tabTitle(datTabOf(dat)), dat, [dat] { modDataTab(dat); }}; };
        const auto part = [this](UiIcon icon, const wchar_t* name, const char* key, int tab) { return Place{icon, tr(name), key, [this, tab] { page(tab); }}; };
        const auto to = [](UiIcon icon, const wchar_t* name, const char* key, Workspace ws) { return Place{icon, tr(name), key, [ws] { setWorkspace(ws); }}; };
        const Area all[] = {{UiIcon::Campaign, L"Campaign", "campaign", {to(UiIcon::Map, L"Missions", "missions", Workspace::Briefing), part(UiIcon::SavedValue, L"Saved values", "values", ModSettingsPart::Values),
                                                                        {UiIcon::Replace, tr(L"Replace maps\x2026"), "", [this] { replaceMaps(); }, true}}},
                            {UiIcon::DatUnits, L"Units", "unit", {data("units"), data("weapons"), data("upgrades"), {UiIcon::Add, tr(L"New unit\x2026"), "", [] { command(ID_GAMEMOD_NEWUNIT); }, true}}},
                            {UiIcon::Effect, L"Abilities", "abilities", {part(UiIcon::Effect, L"Unit effects", "effects", ModSettingsPart::Effects), part(UiIcon::ShapeCircle, L"Auras", "auras", ModSettingsPart::Auras), data("techdata"), data("buttons")}},
                            {UiIcon::DatImages, L"Look", "look", {to(UiIcon::Screens, L"Screens", "screens", Workspace::Screens), data("images"), data("icons"), data("colors")}},
                            {UiIcon::DatSfx, L"Sounds and texts", "sounds", {data("sfxdata"), data("portdata"), data("strings"), to(UiIcon::Folder, L"Files", "files", Workspace::Files)}},
                            {UiIcon::Flow, L"Computer players", "computer", {to(UiIcon::Flow, L"AI Scripts", "aiscripts", Workspace::AiScripts)}}};
        const std::set<std::string> dots = changed ? changed() : std::set<std::string>();
        const int across = w >= scale(900) ? 3 : w >= scale(560) ? 2 : 1, gap = scale(12), each = (w - gap * (across - 1)) / across, n = int(std::size(all));
        const int pad = scale(12), head = scale(40), rowH = scale(30), between = scale(6), half = (each - 2 * pad - between) / 2, h = head + 2 * rowH + between + pad;
        for (int k = 0; k < n; ++k) {
            const Area& a = all[k];
            const int left = x0 + k % across * (each + gap), top = y + k / across * (h + gap);
            kitpaint::drawBox(c, {left, top, left + each, top + h}, kPanel, kBorder);
            c.icon({left + pad, top, left + pad + scale(20), top + head}, int(a.icon), kDim, scale(20));
            const std::wstring name = tr(a.name);
            const int nx = left + pad + scale(30), end = std::min(left + each - scale(24), nx + c.measure(name));
            c.text({nx, top, end, top + head}, name, kText, draw::kMiddle | draw::kEllipsis);
            if (dots.count(a.key)) kitpaint::drawChangedDot(c, end + scale(12), top + head / 2, kGood);
            for (int i = 0; i < int(a.places.size()); ++i) {
                const Place& p = a.places[size_t(i)];
                const int px = left + pad + i % 2 * (half + between), py = top + head + i / 2 * (rowH + between);
                const draw::Rect r{px, py, px + half, py + rowH};
                const bool over = r.contains(mouse_), dot = dots.count(p.key) > 0;
                kitpaint::drawBox(c, r, over ? kCtlHot : kCtl, over ? kBorderHot : draw::kNone);
                const draw::Color ink = p.starts ? kAccent : kText;
                c.icon({r.left + scale(10), r.top, r.left + scale(26), r.bottom}, int(p.icon), p.starts ? kAccent : over ? kText : kDim, scale(16));
                c.text({r.left + scale(34), r.top, r.right - scale(dot ? 22 : 6), r.bottom}, p.name, ink, draw::kMiddle | draw::kEllipsis);
                if (dot) kitpaint::drawChangedDot(c, r.right - scale(12), (r.top + r.bottom) / 2, kGood);
                if (p.icon == UiIcon::Replace) maps_ = r;
                hits_.push_back({r, p.go, c.measure(p.name) > r.width() - scale(dot ? 56 : 40) ? p.name : L""});  // (a name that is cut off)
            }
        }
        return y + (n + across - 1) / across * (h + gap) + scale(4);
    }
    // A map of the mod: a click opens it with the mod. Under the mouse: start the game with it, and off the list. An open one has
    // the accent's border.
    void mapCard(draw::Canvas& c, draw::Rect r, const stardraft::GameMod::Map& m, bool tile = false) {
        const bool over = r.contains(mouse_), open = findOpenMap(m.path) >= 0;
        const std::wstring name = m.path.filename().wstring();
        draw::Bitmap* const image = m.there ? shellMapPicture(m.path) : nullptr;
        const std::wstring sub = m.there ? shellMapDetails(m.path) : tr(L"Not found");
        const draw::Rect pic = tile ? kitpaint::drawMapTile(c, r, image, m.path.stem().wstring(), sub, over, open, int(!m.inFolder) + int(m.there), !m.there)
                                    : kitpaint::drawMapCard(c, r, image, m.path.stem().wstring(), sub, over, open, false, !m.there);
        const auto icon = [&](int k, UiIcon g, bool danger, std::function<void()> click, const std::wstring& tip) {
            hits_.push_back({kitpaint::drawCardButton(c, pic, k, g, mouse_, danger), std::move(click), tip});
            hits_.back().hover = true;
        };
        const auto off = [this, path = m.path] {
            std::string err;
            if (!gModPage.mod->removeMap(path, err)) shellErrorBox(trMessage(err), tr(L"Could not change the list"));
            else if (const auto with = modMapKnown(path); with && samePath(*with, gModPage.mod->folder())) modMapRemember(path, {});  // (it opens without the mod now)
            modMapsChanged(), invalidate();
        };
        if (over && !m.inFolder) icon(0, UiIcon::Close, true, off, tr(L"Remove from list"));
        if (over && m.there) icon(m.inFolder ? 0 : 1, UiIcon::Play, false, [path = m.path] { modStartWithMap(path); }, tr(L"Start the game with this map"));
        const auto go = [path = m.path, folder = gModPage.mod->folder()] { openMapWithMod(path, folder); };
        hits_.push_back({r, m.there ? std::function<void()>(go) : nullptr, m.path.wstring()});
        hits_.back().menu = [this, go, name, path = m.path, there = m.there, inFolder = m.inFolder, off](draw::Point at) {
            using P = ModSettingsPart;
            std::vector<stardraft::kit::MenuItem> items{P::menuItem(tr(L"Open map"), UiIcon::Open, go, there), P::menuItem(tr(L"Start the game with this map"), UiIcon::Play, [path] { modStartWithMap(path); }, there),
                                                        P::menuItem(tr(L"Show in folder"), UiIcon::Folder, [path] { shellRevealFile(path); }, there)};
            if (!inFolder) items.push_back(P::menuLine()), items.push_back(P::menuItem(tr(L"Remove from list"), UiIcon::Remove, off));
            shellPopupMenuAt(*this, at, std::move(items), name, {});
        };
    }
    void value(draw::Canvas& c, draw::Rect r, const std::wstring& text, bool dim, bool bad, std::function<void(draw::Rect)> click, const std::wstring& tip) {
        kitpaint::drawFieldBox(c, r, r.contains(mouse_) ? kitpaint::Field::Hot : kitpaint::Field::Normal);
        if (bad) kitpaint::drawBox(c, r, draw::kNone, kBad);
        c.text(r, text, bad ? kTrigRed : dim ? kDim : kText, draw::kCenter | draw::kMiddle | draw::kEllipsis);
        hits_.push_back({r, [click = std::move(click), r] { click(r); }, tip});
    }
    int button(draw::Canvas& c, int x, int y, const std::wstring& text, std::function<void()> click, const std::wstring& tip = L"") {
        const draw::Rect r{x, y, x + c.measure(text) + scale(24), y + scale(28)};
        kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hits_.push_back({r, std::move(click), tip});
        return r.right + scale(8);
    }
    void edit(size_t k, draw::Rect at) {
        const mp::Setting& s = mp::settings()[k];
        const auto now = part_.valueOf(s).value;
        const std::string was = part_.ini();
        std::string v;
        ValuePopSpec spec;
        spec.type = "Text", spec.title = tr(widen(s.name)), spec.initial = now ? *now : s.hint;
        spec.problem = [&s](const std::string& t) {
            const std::string one = modset::trimmed(t);
            return one.empty() ? std::wstring() : widen(mp::valueProblem(s, one));
        };
        if (!shellEditValue(*this, at, spec, v)) return;
        v = modset::trimmed(v);
        if (v != (now ? *now : s.hint)) write(k, was, v.empty() ? std::nullopt : std::optional<std::string>(v));
    }
    void editText() {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = widen(d_.file()), spec.code = true, spec.initial = d_.ini;
        spec.initial.erase(std::remove(spec.initial.begin(), spec.initial.end(), '\r'), spec.initial.end());
        const std::string shown = spec.initial, was = part_.ini();
        std::string text, out;
        if (!shellEditValue(*this, {scale(24), scale(120), scale(760), scale(150)}, spec, text)) return;
        if (text == shown || changedSince(was)) return;
        const bool lf = d_.ini.find('\n') != std::string::npos && d_.ini.find('\r') == std::string::npos;  // (the file's own line ends)
        for (char ch : text) out += ch == '\n' && !lf ? "\r\n" : std::string(1, ch);
        d_.edit(tr(L"Edit settings as text"), out);
        invalidate();
    }
};
