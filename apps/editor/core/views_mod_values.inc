// The saved values of a mod's campaign on the Campaign page (docs/spec/game-mods.md SCR-320; the model: stardraft/campaign_values.h): the list
// that the page of a whole campaign shows, and what each change does: the values' file, the mod's AI script, and the start of that script in a
// mission's map when a choice of the mission sets a value. The rows in the triggers are core/saved_values.inc.

bool aiValuesSave(const stardraft::GameMod& mod, std::string& err);                        // (views_ai_scripts.inc: the mod's aiscript.bin again)
void aiValuesUsed(const stardraft::GameMod& mod, std::set<int>& units, std::set<std::string>& ids);  // the counts and the IDs of its other scripts
bool modChoiceAsk(draw::View& v, draw::Rect at, const std::wstring& title, std::string& text);
bool modSettingPick(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, const std::string& now, std::string& out);
void modFilesMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick);
void modCampaignChanged(const std::string& name);
std::vector<stardraft::CampaignMission> modValuesMissions(const stardraft::ModFolderFiles& files);  // (below)
bool modValuesMapStart(const std::string& map, std::string& error);

struct ModValuesState {
    struct History {
        std::vector<std::pair<std::string, std::wstring>> steps;  // the file after a change, and what the change was
        size_t at = 0;
        std::string turned;  // what the wheel changed last, and when: more of it is the same step
        std::chrono::steady_clock::time_point when;
    };
    fs::path folder;
    std::string file, problem;
    stardraft::SavedValues list;
    std::chrono::steady_clock::time_point looked;
    std::map<std::string, History> histories;  // by the mod's folder
    bool shows = false;                        // the page has the list (Undo is of it)
    int selected = -1;
    History& history() { return histories[narrow(folder.wstring())]; }

    void bind(const fs::path& mod, bool now = false) {
        const auto t = std::chrono::steady_clock::now();
        if (folder == mod && !now && t - looked < std::chrono::milliseconds(500)) return;
        const bool other = folder != mod;
        looked = t, folder = mod;
        std::string text;
        stardraft::mod_plugins::readText(savedValuesFile(mod), text);
        if (other || text != file || !problem.empty()) take(text);
        if (auto& h = history(); h.steps.empty() || (h.steps[h.at].first != file)) h.steps = {{file, L""}}, h.at = 0;
    }
    void take(const std::string& text) {
        file = text, problem.clear();
        if (!list.fromText(text, problem)) list = {};
    }
};
ModValuesState gModValues;

// The mod's values as they are in its file.
const stardraft::SavedValues& modSavedValues() {
    static const stardraft::SavedValues none;
    const auto* mod = activeGameMod();
    if (!mod) return none;
    return gModValues.bind(mod->folder()), gModValues.list;
}

// The file and the mod's script. False: `error`, and the mod is as it was.
bool modValuesWrite(const std::string& text, std::string& error) {
    ModValuesState& s = gModValues;
    const auto* mod = activeGameMod();
    if (!mod || !samePath(mod->folder(), s.folder)) return error = "The mod is closed", false;
    const fs::path file = savedValuesFile(s.folder);
    const auto put = [&](const std::string& t, std::string& e) {
        std::error_code ec;
        if (t.empty()) return fs::remove(file, ec), !ec || (e = ec.message(), false);
        fs::create_directories(file.parent_path(), ec);
        return stardraft::mod_plugins::writeText(file, t, e);
    };
    std::string now;
    stardraft::mod_plugins::readText(file, now);
    if (now != s.file) return s.bind(s.folder, true), error = "Another program changed the file. Try again when the page shows it.", false;
    if (!put(text, error)) return false;
    if (!aiValuesSave(*mod, error)) {
        std::string e;
        put(s.file, e);
        return false;
    }
    s.take(text), savedValuesForget();
    modCampaignChanged(stardraft::SavedValues::kFile);
    return true;
}
// `turned`: the value that the wheel changes.
bool modValuesChange(const std::wstring& what, const std::function<bool(stardraft::SavedValues&, std::string&)>& f, const std::string& turned = "") {
    ModValuesState& s = gModValues;
    stardraft::SavedValues next = s.list;
    std::string error = s.problem;
    if (error.empty() && f(next, error) && next.text() == s.list.text()) return true;
    if (!error.empty() || !modValuesWrite(next.text(), error)) return shellErrorBox(trMessage(error), tr(L"Could not change the saved values")), false;
    auto& h = s.history();
    const auto now = std::chrono::steady_clock::now();
    if (!turned.empty() && turned == h.turned && now - h.when < std::chrono::seconds(1) && h.at > 0 && h.at + 1 == h.steps.size()) h.steps.pop_back(), --h.at;
    h.turned = turned, h.when = now;
    h.steps.resize(h.at + 1), h.steps.push_back({s.file, what});
    if (h.steps.size() > 100) h.steps.erase(h.steps.begin());
    h.at = h.steps.size() - 1;
    return setMessage(what), true;
}

// --- Undo (views_mod_rows.inc asks) ---
bool modValuesShow() { return gModValues.shows && gWorkspace == Workspace::Briefing && activeGameMod() && samePath(activeGameMod()->folder(), gModValues.folder); }
bool modValuesTakes(int id) { return id == ID_EDIT_DELETE && modValuesShow() && gModValues.selected >= 0; }
bool modValuesCanUndo(bool redo) {
    const auto& h = gModValues.history();
    return redo ? h.at + 1 < h.steps.size() : h.at > 0;
}
std::wstring modValuesStepName(bool redo) {
    const auto& h = gModValues.history();
    return modValuesCanUndo(redo) ? h.steps[redo ? h.at + 1 : h.at].second : std::wstring();
}
UndoHistory modValuesHistory() {
    UndoHistory out;
    const auto& h = gModValues.history();
    for (size_t i = h.at; i > 0; --i) out.done.push_back(h.steps[i].second);
    for (size_t i = h.at + 1; i < h.steps.size(); ++i) out.redo.push_back(h.steps[i].second);
    return out;
}
bool modValuesUndo(bool redo, size_t steps) {
    if (!modValuesCanUndo(redo) || !steps) return false;
    auto& h = gModValues.history();
    const size_t to = redo ? std::min(h.at + steps, h.steps.size() - 1) : h.at - std::min(h.at, steps);
    std::string error;
    // Before the first value: the names of the bank and the script stay, so that a map with the start of the script still finds it. And a key that
    // a value had is never the key of another one.
    const stardraft::SavedValues before = gModValues.list;
    stardraft::SavedValues next;
    if (!next.fromText(h.steps[to].first, error)) return false;
    if (!next.made()) next = before, next.values.clear();
    next.next = std::max(next.next, before.next);
    const std::string text = next.made() ? next.text() : std::string();
    if (!modValuesWrite(text, error)) return shellErrorBox(trMessage(error), tr(L"Could not undo the change")), false;
    h.steps[to].first = text, h.at = to, h.turned.clear();
    // A value that is back: the maps that were saved without it.
    if (const auto* mod = activeGameMod(); mod && std::any_of(next.values.begin(), next.values.end(), [&](const auto& s) { return before.byKey(s.key) < 0; })) {
        const stardraft::ModFolderFiles files(shellState().data, mod->folder());
        for (const auto& m : modValuesMissions(files))
            if (std::string why; m.modMap && !m.map.empty() && !modValuesMapStart(m.map, why)) return shellErrorBox(trMessage(why), tr(L"Could not change the map")), true;
    }
    return true;
}
void modValuesForget(const fs::path& folder) {
    gModValues.histories.erase(narrow(folder.wstring()));
    if (samePath(gModValues.folder, folder)) gModValues.folder.clear(), gModValues.shows = false;
}

// --- The mod's missions ---
// All missions, also before the Campaign page has shown.
std::vector<stardraft::CampaignMission> modValuesMissions(const stardraft::ModFolderFiles& files) {
    try {
        return stardraft::campaignMissions(shellState().data, files);
    } catch (const std::exception&) {  // (a damaged file)
        return {};
    }
}
// The death counts of players 6 to 8 that a mission uses: its triggers, its choices and its settings.
void modMissionCounts(const stardraft::ModFolderFiles& files, const stardraft::CampaignMission& m, std::set<int>& units, bool settings = true) {
    if (m.map.empty()) return;
    const auto read = [&](const std::string& name, Bytes& b) {
        bool mod = false;
        std::string error;
        return !name.empty() && stardraft::campaignRead(shellState().data, files, name, b, mod, error);
    };
    std::vector<std::string> maps{m.map};
    for (const std::string& l : stardraft::modLanguages(files)) maps.push_back(stardraft::languageFile(l, m.map));
    Bytes b;
    std::string error;
    for (const std::string& map : maps)
        if (const int open = findOpenMap(files.file(map)); open >= 0 && gDocs[size_t(open)].ed) stardraft::savedUnitsUsed(gDocs[size_t(open)].ed->classicTriggers().triggers, units);  // (with what is not saved yet)
        else if ((map == m.map || files.has(map)) && read(map, b)) stardraft::savedUnitsUsed(stardraft::readClassicTriggers(Chk::parse(b)).triggers, units);
    if (stardraft::MissionChoices c; m.modChoices && read(m.map.substr(0, m.map.find_last_of('\\') + 1) + "briefing.ini", b) && c.read(b, error)) stardraft::savedUnitsUsed(c, units);
    if (settings && m.modSettings && read(stardraft::mod_plugins::missionSettingsName(m.map), b)) stardraft::savedUnitsUsed(std::string(b.begin(), b.end()), units);
}
// The unit effects, auras and other settings in a text of mtl that ask for a value: "Marine, Aura of Medic".
std::wstring modValuesEffects(const stardraft::SavedValues& v, int value, const std::string& settings) {
    std::vector<std::wstring> out;
    for (const auto& s : mp::sections(settings)) {
        if (!stardraft::savedMtlValues(v, s.lines).count(value)) continue;
        int upgrade = 0, level = 0;
        const bool aura = s.name == "aura", effect = mp::effectName(s.name, upgrade, level);
        std::wstring name = tr(s.name.starts_with("status_screen") ? L"Tooltips" : s.name.find("sound") != s.name.npos ? L"Sounds" : aura || effect ? L"Unit effects" : L"Messages");
        for (const auto& l : s.lines)
            if ((aura && l.key == "source_unit") || (effect && l.key == "units"))
                if (const auto units = modset::parts(l.value); !units.empty()) name = (aura ? std::wstring(tr(L"Aura of ")) : std::wstring()) + ModSettingsPart::unitText(modset::numberOf(units[0]));
        if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    }
    std::wstring text;
    for (const auto& t : out) text += (text.empty() ? L"" : L", ") + t;
    return text;
}
// What a new value cannot take.
void modCountsUsed(std::set<int>& units, std::set<std::string>& scripts) {
    const auto* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    for (const auto& m : modValuesMissions(files)) modMissionCounts(files, m, units);
    for (const char* name : {"samase\\mtl.ini", "samase\\mtl_map.ini"}) {
        Bytes b;
        bool own = false;
        std::string error;
        if (files.has(name) && files.read(name, b, own, error)) stardraft::savedUnitsUsed(std::string(b.begin(), b.end()), units);
    }
    Bytes b;
    bool own = false;
    std::string error;
    if (files.has("scripts\\iscript.txt") && files.read("scripts\\iscript.txt", b, own, error)) stardraft::savedUnitsUsed(stardraft::iscriptCounts(std::string(b.begin(), b.end())), units);
    aiValuesUsed(*mod, units, scripts);
}
// The mission's map again after a change of its choices or its settings, or when the map is another one. (For the mod's settings a mission with
// the game's own map gets no copy of it.)
void modValuesMapAgain(const std::string& map) {
    const auto* mod = activeGameMod();
    std::string error;
    if (!mod) return;
    const stardraft::SavedValues& v = modSavedValues();
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    const bool own = savedChoiceSets(mod->folder(), map, v) || savedMissionAsks(mod->folder(), map, v);
    if ((own || (files.has(stardraft::campaignPlace(files, map)) && savedModAsks(mod->folder(), v))) && !modValuesMapStart(map, error)) shellErrorBox(trMessage(error), tr(L"Could not change the map"));
}
// The mod's settings, or those of the mission `map`, are other ones: the maps start the script when they ask for a value now.
void modValuesSettingsAgain(const std::string& before, const std::string& now, const std::string& map) {
    const stardraft::SavedValues& v = modSavedValues();
    if (before == now || v.values.empty() || stardraft::savedMtlValues(v, now).empty() || !stardraft::savedMtlValues(v, before).empty()) return;
    if (!map.empty()) return modValuesMapAgain(map);
    const auto* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    for (const auto& m : modValuesMissions(files))
        if (std::string error; m.modMap && !m.map.empty() && !modValuesMapStart(m.map, error)) return shellErrorBox(widen(m.map) + L"\r\n" + trMessage(error), tr(L"Could not change the map"));
}
// The mission's map starts the script of the values: when a choice of the mission sets one, or a unit effect of it asks for one, its triggers may have
// none. The map gets the start in all languages that the mod has it for. An open map gets it as a step of its own, with no save.
bool modValuesMapStart(const std::string& map, std::string& error) {
    const auto* mod = activeGameMod();
    const stardraft::SavedValues& v = modSavedValues();
    if (!mod || !v.made() || v.values.empty()) return true;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    std::vector<std::string> places{stardraft::campaignPlace(files, map)};
    for (const std::string& l : stardraft::modLanguages(files))
        if (const std::string p = stardraft::languageFile(l, map); files.has(p) && p != places[0]) places.push_back(p);
    for (const std::string& p : places) {
        ClassicTriggers to;
        StringTable strings;
        const bool always = savedAlways(mod->folder(), map, v);
        const auto start = [&](const Chk& chk, const Chk& slots) {
            strings = StringTable::read(chk);
            return savedTriggersFresh(stardraft::readClassicTriggers(chk), strings, v, stardraft::savedComputers(slots), always, to, error);
        };
        if (const int open = findOpenMap(files.file(p)); open >= 0 && gDocs[size_t(open)].ed) {
            Editor& ed = *gDocs[size_t(open)].ed;
            Chk slots;
            slots.set("OWNR", ed.gameSlots());
            const int r = start(ed.chk(), slots);
            if (r < 0) return false;
            if (r) ed.setClassicTriggers(to, &strings), setMessage(tr(L"Changed the open map. Save it for the game."));
            continue;
        }
        Bytes b;
        bool own = false;
        if (!stardraft::campaignRead(shellState().data, files, files.has(p) ? p : map, b, own, error)) return false;
        Chk chk = Chk::parse(b);
        const int r = start(chk, chk);
        if (r < 0) return false;
        if (!r) continue;
        const StringTable before = StringTable::read(chk);
        bool same = before.size() == strings.size();
        for (uint32_t i = 1; same && i <= before.size(); ++i) same = before.get(i) == strings.get(i);
        if (!same) strings.write(chk);  // (the names of the parts of a long trigger)
        stardraft::writeClassicTriggers(chk, to);
        if (!files.write(p, chk.serialize(), error)) return false;
        modCampaignChanged(p), modMapsChanged();
    }
    return true;
}
// What is wrong with the values, for Start mod: a mission's triggers that use a count of theirs for something else.
std::vector<std::string> modValuesProblems() {
    std::vector<std::string> out;
    const auto* mod = activeGameMod();
    const stardraft::SavedValues& v = modSavedValues();
    if (!mod || v.values.empty()) return out;
    if (!stardraft::mod_plugins::has(*mod, "aise")) out.push_back("Saved values need the aise plugin");
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    for (const std::wstring& t : savedIscriptClashes(mod->folder(), v)) out.push_back(narrow(t) + " (the script sets the death count of a saved value)");
    const bool all = savedModAsks(mod->folder(), v);  // (the mod's settings ask for a value in each mission)
    for (const auto& m : modValuesMissions(files)) {
        Bytes b;
        bool own = false;
        std::string error;
        const bool asks = savedChoiceSets(mod->folder(), m.map, v) || savedMissionAsks(mod->folder(), m.map, v);
        if ((!m.modMap && !asks) || m.map.empty() || !stardraft::campaignRead(shellState().data, files, m.map, b, own, error)) continue;
        const Chk chk = Chk::parse(b);
        StringTable strings = StringTable::read(chk);
        ClassicTriggers to;
        const auto now = stardraft::readClassicTriggers(chk);
        const auto computers = stardraft::savedComputers(chk);
        const int r = savedTriggersFresh(now, strings, v, computers, asks || all, to, error);
        if (r >= 0) error = savedNoComputer(r ? to : now, v, computers);
        if (r || !error.empty()) out.push_back(m.map + ": " + (error.empty() ? "the saved values do not work until you open the map and save it" : error));
        const auto t = stardraft::savedCollapse(now, v);
        for (const auto& c : stardraft::savedClashes(t.triggers, v))
            out.push_back(m.map + ": trigger " + std::to_string(c.trigger + 1) + " uses the death count of " + (c.value < 0 ? "the saved values" : "the saved value " + v.values[size_t(c.value)].name));
    }
    return out;
}

// --- The list -----------------------------------------------------------------------------------------------------------
// A row is a sentence with its values as chips: "Marines rescued, a number, starts at 0".
class ModValuesView final : public draw::View {
public:
    ModValuesView() {
        bar_.onScroll = [this](int p) { scroll_ = p, invalidate(); };
        add(bar_, {0, 0, 0, 0});
    }
    bool focusable() const override { return true; }
    static int rowH() { return scale(30); }
    static int headH() { return scale(34); }
    int wanted() const { return headH() + rowH() * int(modSavedValues().values.size()) + scale(6) + scale(28) + scale(12); }

    void paint(draw::Canvas& c) override {
        hits_.clear(), chips_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        const stardraft::SavedValues& v = modSavedValues();
        const int n = int(v.values.size()), right = width() - scale(stardraft::kit::kScrollBarW) - scale(4);
        sel_ = std::min(sel_, n - 1);
        c.text({0, 0, right, scale(30)}, tr(L"Saved values"), kText, draw::kMiddle | draw::kEllipsis);
        c.fill({0, scale(30) - 1, right, scale(30)}, kBorder);
        if (!gModValues.problem.empty()) return bar_.setVisible(false), c.text({0, headH(), right, headH() + rowH()}, tr(L"Could not read values.json. ") + trMessage(gModValues.problem), kBad, draw::kMiddle | draw::kEllipsis);
        if (n && !gModCampaign.aise) {
            const std::wstring text = tr(L"Turn on aise");
            const draw::Rect r{right - c.measure(text) - scale(24), 0, right, scale(28)};
            kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hits_.push_back({r, [](draw::Rect) { modSetPlugin("aise", true), modCampaignChanged(stardraft::SavedValues::kFile); }, tr(L"The game saves the values only with this plugin")});
        }
        const draw::Rect list{0, headH(), width(), height()};
        const int content = rowH() * n + scale(6) + scale(28) + scale(12), most = std::max(0, content - list.height());
        scroll_ = std::clamp(scroll_, 0, most);
        bar_.setVisible(most > 0), bar_.setFrame({width() - scale(stardraft::kit::kScrollBarW), list.top, width(), list.bottom}), bar_.setRange(content, list.height()), bar_.setPos(scroll_);
        c.pushClip(list);
        int y = list.top - scroll_;
        for (int k = 0; k < n; ++k, y += rowH()) row(c, k, {0, y, right, y + rowH()}, v.values[size_t(k)]);
        const draw::Rect add{0, y + scale(6), std::min(right, scale(320)), y + scale(34)};
        kitpaint::drawAddRowFace(c, add, tr(L"Add saved value"), add.contains(mouse_));
        hits_.push_back({add, [this](draw::Rect r) { addValue(r); }, L""});
        c.popClip();
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            if (e.horizontal) return false;
            for (const Chip& h : chips_)
                if (h.step && h.r.contains(e.pt) && draw::wheelStep(e)) {
                    const auto step = h.step;
                    turn_ += e.wheel;
                    const int by = int(turn_);
                    turn_ -= float(by);
                    if (by) step(by * (e.mods & draw::kShift ? 10 : 1));
                    return invalidate(), true;
                }
            if (!bar_.visible()) return false;
            return scroll_ -= e.exact ? int(e.panY) : int(std::lround(e.wheel * scale(60))), invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) {
            if (!hasFocus()) focus();
            if (const int k = rowAt(e.pt); k >= 0) sel_ = k;
            else if (e.button == 0) sel_ = -1;
            if (e.button == 0) {
                for (const Hit& h : hits_)
                    if (h.r.contains(e.pt)) {
                        const Hit hit = h;
                        return hit.click(hit.r), invalidate(), true;
                    }
                for (const Chip& h : chips_)
                    if (h.r.contains(e.pt)) {
                        const Chip hit = h;
                        return hit.edit(hit.r), invalidate(), true;
                    }
            }
        }
        if (e.kind == draw::MouseKind::Up && e.button == 1) menu(e.pt);
        return invalidate(), true;
    }
    draw::Rect wheelTarget(draw::Point pt) override {
        for (const Chip& h : chips_)
            if (h.step && h.r.contains(pt)) return h.r;
        return {};
    }
    int wheelScrolls(draw::Point) override { return bar_.visible(); }
    draw::Cursor cursor(draw::Point pt) override {
        const auto in = [&](const auto& l) { return std::any_of(l.begin(), l.end(), [&](const auto& h) { return h.r.contains(pt); }); };
        return in(hits_) || in(chips_) ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    bool key(const draw::KeyEvent& e) override {
        using draw::Key;
        const int n = int(modSavedValues().values.size());
        if (!e.down || !n) return false;
        if (e.key == Key::Up || e.key == Key::Down) {
            sel_ = std::clamp(sel_ + (e.key == Key::Up ? -1 : 1), 0, n - 1);
            const int top = headH() + sel_ * rowH() - scroll_;
            if (top < headH()) scroll_ += top - headH();
            if (top + rowH() > height()) scroll_ += top + rowH() - height();
            return invalidate(), true;
        }
        if (sel_ >= 0 && (e.key == Key::F2 || e.key == Key::Enter)) return rename(sel_, nameAt(sel_)), true;
        return false;
    }
    void command(int id) {
        if (id == ID_EDIT_DELETE) remove(sel_);
    }
    std::string state() const {
        std::string t = "; saved values:";
        for (const auto& s : modSavedValues().values)
            t += " \"" + s.name + "\" " + (s.onOff ? "on/off" : "number") + " " + std::to_string(s.start) + " " + s.key + " unit " + std::to_string(s.unit);
        if (!gModValues.problem.empty()) t += " problem " + gModValues.problem;
        const auto h = modValuesHistory();
        return t + "; aise " + (gModCampaign.aise ? "on" : "off") + ", " + std::to_string(h.done.size()) + " to undo, " + std::to_string(h.redo.size()) + " to redo";
    }

private:
    struct Hit {
        draw::Rect r;
        std::function<void(draw::Rect)> click;
        std::wstring tip;
    };
    struct Chip {
        draw::Rect r;
        std::function<void(draw::Rect)> edit;
        std::function<void(int)> step;
        int row = 0, part = 0;
    };
    stardraft::kit::ScrollBar bar_;
    std::vector<Hit> hits_;
    std::vector<Chip> chips_;
    draw::Point mouse_{-1, -1};
    int& sel_ = gModValues.selected;
    int scroll_ = 0;
    float turn_ = 0;

    int rowAt(draw::Point pt) const {
        const int y = pt.y - headH() + scroll_, k = y < 0 || pt.y < headH() ? -1 : y / rowH();
        return k < int(modSavedValues().values.size()) ? k : -1;
    }
    draw::Rect nameAt(int row) const {
        for (const Chip& h : chips_)
            if (h.row == row && h.part == 0) return h.r;
        return {};
    }
    void row(draw::Canvas& c, int k, draw::Rect r, const stardraft::SavedValue& s) {
        const bool over = r.contains(mouse_) && mouse_.y >= headH();
        kitpaint::drawListRow(c, r, k == sel_, over);
        int x = r.left + scale(6);
        const auto chip = [&](const std::wstring& text, int part, bool bold, std::function<void(draw::Rect)> edit, std::function<void(int)> step) {
            const draw::Font was = bold ? c.setFont(c.font([] { draw::FontDesc d; d.bold = true; return d; }())) : draw::Font{};
            const draw::Rect at{x, r.top + scale(4), std::min(x + c.measure(text) + scale(12), r.right - scale(40)), r.bottom - scale(4)};
            kitpaint::drawChipFace(c, at, at.contains(mouse_) && over);
            c.text({at.left + scale(6), at.top, at.right - scale(6), at.bottom}, text, kTrigBlue, draw::kMiddle | draw::kEllipsis);
            if (bold) c.setFont(was);
            if (r.top >= headH() - scale(4)) chips_.push_back({at, std::move(edit), std::move(step), k, part});
            x = at.right + scale(6);
        };
        chip(widen(s.name), 0, true, [this, k](draw::Rect at) { rename(k, at); }, nullptr);
        chip(s.onOff ? tr(L"on/off") : tr(L"number"), 1, false, [this, k](draw::Rect at) { kind(k, at); }, nullptr);
        const std::wstring word = tr(L"starts at");
        c.text({x, r.top, r.right, r.bottom}, word, kText, draw::kMiddle), x += c.measure(word) + scale(6);
        chip(s.onOff ? (s.start ? tr(L"on") : tr(L"off")) : std::to_wstring(s.start), 2, false, [this, k](draw::Rect at) { start(k, at); }, [k](int by) {
            const auto& all = modSavedValues();
            if (k >= int(all.values.size())) return;
            const long long to = std::clamp<long long>((long long)all.values[size_t(k)].start + by, 0, all.most(all.values[size_t(k)]));
            setStart(k, uint32_t(to), "start" + std::to_string(k));
        });
        if (!over && k != sel_) return;
        const draw::Rect del = kitpaint::rowActionRect(r, 0, 1);
        kitpaint::drawIconFace(c, del, UiIcon::Delete, kitpaint::Tone::Danger, false, del.contains(mouse_));
        hits_.push_back({del, [this, k](draw::Rect) { remove(k); }, tipKey(L"Delete", ID_EDIT_DELETE)});
    }
    static const stardraft::SavedValue* valueAt(int k) {  // (another program can have made the list shorter)
        const auto& all = modSavedValues().values;
        return k >= 0 && k < int(all.size()) ? &all[size_t(k)] : nullptr;
    }
    static bool same(const std::string& file) { return gModValues.file == file; }  // (nothing changed while a pop-out was open)
    static void setStart(int k, uint32_t to, const std::string& turned = "") {
        modValuesChange(tr(L"Change value at start"), [&](stardraft::SavedValues& v, std::string&) { return v.values[size_t(k)].start = to, true; }, turned);
    }
    void rename(int k, draw::Rect at) {
        const auto* s = valueAt(k);
        if (!s) return;
        const std::string file = gModValues.file, was = s->name;
        std::string t = was;
        if (modChoiceAsk(*this, at, tr(L"Name"), t) && same(file) && t != was) modValuesChange(tr(L"Rename saved value"), [&](stardraft::SavedValues& v, std::string& e) { return v.rename(size_t(k), t, e); });
    }
    void kind(int k, draw::Rect at) {
        const auto* now = valueAt(k);
        if (!now) return;
        const std::string file = gModValues.file;
        const bool was = now->onOff;
        std::string to;
        if (!modSettingPick(*this, at, tr(L"Kind"), {{tr(L"number"), L"", "0"}, {tr(L"on/off"), L"", "1"}}, was ? "1" : "0", to) || to.empty() || !same(file) || (to == "1") == was) return;
        modValuesChange(tr(L"Change kind"), [&](stardraft::SavedValues& v, std::string&) {
            auto& s = v.values[size_t(k)];
            return s.onOff = !was, s.start = std::min(s.start, v.most(s)), true;
        });
    }
    void start(int k, draw::Rect at) {
        const auto* now = valueAt(k);
        if (!now) return;
        const std::string file = gModValues.file;
        const stardraft::SavedValue s = *now;
        if (s.onOff) return setStart(k, !s.start);
        ValuePopSpec spec;
        spec.type = "Number", spec.title = tr(L"Value at start"), spec.initial = std::to_string(s.start), spec.min = 0, spec.max = stardraft::SavedValues::kMost, spec.constantOnly = true;
        std::string t;
        if (!shellEditValue(*this, at, spec, t) || !same(file)) return;
        if (t.empty() || t.size() > 6 || t.find_first_not_of("0123456789") != std::string::npos) return setMessage(tr(L"Type a number from 0 to ") + std::to_wstring(stardraft::SavedValues::kMost));
        setStart(k, uint32_t(std::atoi(t.c_str())));
    }
    void addValue(draw::Rect at) {
        const std::string file = gModValues.file;
        std::string name;
        if (!modChoiceAsk(*this, at, tr(L"Name"), name) || name.empty() || !same(file)) return;
        const bool ok = modValuesChange(tr(L"Add saved value"), [&](stardraft::SavedValues& v, std::string& e) {
            std::set<int> units;
            std::set<std::string> scripts;
            modCountsUsed(units, scripts);
            return v.add(name, false, 0, units, scripts, e);
        });
        if (ok) sel_ = int(modSavedValues().values.size()) - 1, scroll_ = 1 << 20;
    }
    void remove(int k) {
        const auto& all = modSavedValues();
        if (k < 0 || k >= int(all.values.size())) return;
        const stardraft::SavedValue s = all.values[size_t(k)];
        const std::string file = gModValues.file;
        std::wstring where;
        const stardraft::ModFolderFiles files(shellState().data, gModValues.folder);
        const auto effects = [&](const std::string& name) {
            Bytes b;
            bool own = false;
            std::string error;
            return files.has(name) && files.read(name, b, own, error) ? modValuesEffects(all, k, std::string(b.begin(), b.end())) : std::wstring();
        };
        for (const auto& m : modValuesMissions(files)) {
            std::set<int> units;
            modMissionCounts(files, m, units, false);
            const std::wstring asks = m.modSettings ? effects(stardraft::campaignPlace(files, stardraft::mod_plugins::missionSettingsName(m.map))) : std::wstring();
            if (units.count(s.unit) || !asks.empty()) where += L"\r\n" + (m.name.empty() ? modMissionLabel(m) : widen(m.name)) + (asks.empty() ? L"" : L" (" + asks + L")");
        }
        if (const std::wstring asks = effects("samase\\mtl.ini"); !asks.empty()) where += L"\r\n" + std::wstring(tr(L"Mod settings")) + L" (" + asks + L")";
        if (!where.empty() && (!shellAskYesNo(tr(L"This saved value is in use:") + where, widen(s.name), tr(L"Delete"), tr(L"Cancel")) || !same(file))) return;
        modValuesChange(tr(L"Delete saved value"), [&](stardraft::SavedValues& v, std::string&) { return v.values.erase(v.values.begin() + k), true; });
    }
    void menu(draw::Point pt) {
        if (sel_ < 0 || rowAt(pt) != sel_) return;
        const MenuModel m{menuItem(1, tr(L"Rename\x2026"), L"F2"), menuItem(2, tr(L"Delete"), keymapMenuText(ID_EDIT_DELETE))};
        modFilesMenu(*this, pt, m, [this](int pick) {
            if (pick == 1) rename(sel_, nameAt(sel_));
            if (pick == 2) remove(sel_);
            invalidate();
        });
    }
};
