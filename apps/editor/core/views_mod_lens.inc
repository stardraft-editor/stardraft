// The changes of a mod as its missions show them (docs/spec/game-mods.md SCR-263 to SCR-268): the tab Changes of a mission on the Campaign page
// (views_mod_campaign.inc), the same for a whole campaign, the dot of a mission in the list, and the missions in the References of Data. The data
// is one for the whole mod; stardraft/mod_changes.h says what the mod changed, and what a map uses. A worker reads the files.

#include "stardraft/mod_changes.h"

std::wstring modScreenTitle(const std::string& file);  // (views_mod_screens.inc)
// A file that a plugin needs to start: it is there from the start, and is no change of the user's.
inline bool modPluginFileName(const std::string& file) {
    const std::string f = modFileLower(file);
    return (f.starts_with("samase\\") && (f.ends_with(".dll") || f == "samase\\plugins" || f == "samase\\plugins-licence.txt")) || (f == "scripts\\iscript.txt" && activeGameMod() && mp::has(*activeGameMod(), "aice"));
}

// What the mod's settings set, with each unit effect (missionChanges has one for all of an upgrade, because a mission replaces them together):
// more than one effect can have the same upgrade and level. `now` of an effect has its units. Levels that do the same for the same units are one, but not with `each`.
std::vector<mp::MissionChange> modSettingChanges(const std::string& ini, bool each = false) {
    std::vector<mp::MissionChange> out;
    const auto all = mp::sections(ini);
    for (mp::MissionChange& ch : mp::missionChanges("", ini)) {
        int upgrade = 0, level = 0, of = 0;
        if (!ch.key.empty() || !mp::effectName(ch.section, upgrade, level)) {
            out.push_back(std::move(ch));
            continue;
        }
        std::set<std::pair<std::string, std::wstring>> seen;
        for (const mp::SettingSection& s : all) {
            if (!mp::effectName(s.name, of, level) || of != upgrade) continue;
            std::string units;
            for (const mp::SettingLine& l : s.lines)
                if (l.key == "units") units = l.value;
            if (each || seen.insert({units, modset::effectText(ini, s.line)}).second) out.push_back({s.name, "", std::nullopt, units, s.line});
        }
    }
    return out;
}

struct ModLens {  // (as a worker made it: it does not change)
    struct Of {   // a map
        std::string key;  // its files, with their times
        stardraft::MapUnits units;
        std::set<stardraft::DataEntry> uses;
        std::vector<int> changes;  // of `mod`, that it uses
        std::set<int> counts[3];   // the units whose counts can be a saved value: of its triggers, its choices and its settings
    };
    std::string stamp;  // the mod's files, of its maps only which ones there are
    std::shared_ptr<const stardraft::ModChanges> mod;
    std::map<std::string, std::shared_ptr<const Of>> maps;  // by the game's name of the map, in lower case
    std::map<std::string, std::vector<int>> own;            // the files of a mission (ownKey), as places in the changes
    std::set<int> owned;                                    // the files of all of them
    static std::string ownKey(const stardraft::CampaignMission& m) { return modFileLower(m.map + "|" + m.texts); }
    const Of* of(const std::string& map) const {
        const auto it = maps.find(modFileLower(map));
        return it == maps.end() ? nullptr : it->second.get();
    }
};
struct ModLensState {
    fs::path folder;
    std::string language;
    std::array<int, 4> at{-1, -1, -1, -1};  // the program's changes when it was read last
    std::chrono::steady_clock::time_point looked;
    bool working = false;
    int seen = 0;  // counts what `now` was
    std::shared_ptr<const ModLens> now;
    std::string error;  // why there is none
    std::string files;  // the game's data and the files of the mod, as they were before the last read
    std::future<void> worker;
};
ModLensState gModLens;
void modLensWait() {
    if (gModLens.worker.valid()) gModLens.worker.wait();
}

std::shared_ptr<const ModLens> modLensRead(const GameData& game, const fs::path& folder, const std::string& language, const std::vector<stardraft::CampaignMission>& missions, const std::shared_ptr<const ModLens>& was) {
    using namespace stardraft;
    const ModFolderFiles files(game, folder);
    auto now = std::make_shared<ModLens>();
    now->stamp = modFilesStamp(folder);
    std::map<std::string, std::string> maps;  // a map, and the mod's file of it
    for (const CampaignMission& m : missions)
        if (!m.map.empty()) maps[m.map] = languagePlace(files, m.map, language).name;
    for (const auto& [map, own] : maps) now->stamp += "|" + own;
    if (was && was->stamp == now->stamp) now->mod = was->mod;
    else {
        auto mod = std::make_shared<ModChanges>();
        mod->load(game, folder, language);
        now->mod = std::move(mod);
    }
    const auto& all = now->mod->changes();
    for (const CampaignMission& m : missions)
        if (m.kind != CampaignMission::Kind::Cinematic && !now->own.count(ModLens::ownKey(m))) {
            std::vector<int>& own = now->own[ModLens::ownKey(m)];
            for (int i = 0; i < int(all.size()); ++i)
                if (!all[size_t(i)].file.empty() && missionOwns(m, all[size_t(i)].file)) own.push_back(i), now->owned.insert(i);
        }
    const auto stampOf = [&](const std::string& name) {
        std::error_code a, b;
        const fs::path p = files.file(name);
        return name + "|" + std::to_string(static_cast<long long>(fs::last_write_time(p, a).time_since_epoch().count())) + "|" + std::to_string(fs::file_size(p, b)) + "\n";
    };
    const std::vector<std::string> languages = modLanguages(files);
    bool same = was && was->mod == now->mod && was->maps.size() == maps.size() && was->own == now->own;
    for (const auto& [map, own] : maps) {
        const std::string dir = map.substr(0, map.find_last_of('\\') + 1);
        const std::string beside = campaignPlace(files, dir + "briefing.ini");
        const std::string set = campaignPlace(files, mp::missionSettingsName(map));
        std::vector<std::string> copies;  // (the maps of the other languages, which can use other saved values)
        std::string others;
        if (files.has(map) && map != own) copies.push_back(map);
        for (const std::string& l : languages)
            if (const std::string f = languageFile(l, map); f != own && files.has(f)) copies.push_back(f);
        for (const std::string& f : copies) others += stampOf(f);
        const std::string key = (own.empty() ? "game\n" : stampOf(own)) + (files.has(beside) ? stampOf(beside) : "\n") + (files.has(set) ? stampOf(set) : "\n") + others;
        const auto before = was ? was->maps.find(modFileLower(map)) : std::map<std::string, std::shared_ptr<const ModLens::Of>>::const_iterator{};
        const bool known = was && before != was->maps.end() && before->second->key == key;
        if (known && was->mod == now->mod) {
            now->maps[modFileLower(map)] = before->second;
            continue;
        }
        same = false;
        auto of = std::make_shared<ModLens::Of>();
        of->key = key;
        if (known) of->units = before->second->units, std::copy(std::begin(before->second->counts), std::end(before->second->counts), of->counts);
        else {
            Bytes b;
            bool mod = false;
            std::string error;
            MissionChoices rows;
            const bool there = files.has(beside) && files.read(beside, b, mod, error) && rows.read(b, error);
            if (campaignRead(game, files, map, b, mod, error, language)) {
                const Chk chk = Chk::parse(b);
                of->units = mapUnits(game, chk, there ? &rows : nullptr);
                if (!own.empty()) savedUnitsUsed(readClassicTriggers(chk).triggers, of->counts[0]);
            }
            for (const std::string& f : copies)
                if (files.read(f, b, mod, error)) savedUnitsUsed(readClassicTriggers(Chk::parse(b)).triggers, of->counts[0]);
            if (there) savedUnitsUsed(rows, of->counts[1]);
            if (files.has(set) && files.read(set, b, mod, error)) savedUnitsUsed(std::string(b.begin(), b.end()), of->counts[2]);
        }
        of->uses = now->mod->uses(of->units);
        for (size_t i = 0; i < all.size(); ++i)
            if (of->uses.count(all[i].at)) of->changes.push_back(int(i));
        now->maps[modFileLower(map)] = std::move(of);
    }
    return same ? was : now;
}
// What the active mod's missions show, as it was read last (null: not yet). A worker reads it again after a change, and looks for other programs'.
const ModLens* modLens() {
    ModLensState& s = gModLens;
    if (!modCampaignList()) return nullptr;
    const ModCampaignState& c = gModCampaign;
    if (s.folder != c.folder || s.language != c.language) s.folder = c.folder, s.language = c.language, s.now.reset(), s.error.clear(), s.at = {-1, -1, -1, -1}, ++s.seen;
    const std::array<int, 4> at{dataState().edits, gModFiles.rev, c.rev, c.seen};
    const auto t = std::chrono::steady_clock::now();
    if (s.working || (at == s.at && t - s.looked < std::chrono::seconds(2))) return s.now.get();
    // (a look for other programs' changes: when the files are the ones of the last read, nothing is read again)
    const std::string seenFiles = at == s.at && s.now ? s.files : std::string();
    const std::string game = std::to_string(shellState().data.generation());
    s.at = at, s.looked = t, s.working = true;
    s.worker = std::async(std::launch::async, [folder = s.folder, language = s.language, missions = c.missions, was = s.now, seenFiles, game, data = &shellState().data] {
        std::shared_ptr<const ModLens> now;
        std::string error, files;
        try {
            files = game + "\n" + modFilesStamp(folder, true);  // (before the read: a change while it reads is read at the next look)
            now = files == seenFiles ? was : modLensRead(*data, folder, language, missions, was);
        } catch (const std::exception& e) {
            error = *e.what() ? e.what() : "unknown error";
        }
        shellPost([folder, language, was, now, error, files = std::move(files)] {
            ModLensState& s = gModLens;
            s.working = false;
            if (s.folder != folder || s.language != language) return modFilesRepaint();
            s.files = error.empty() ? files : std::string();
            if (now != was || error != s.error) s.now = now, s.error = error, ++s.seen, modFilesRepaint(), dataRefsRepaint();
        });
    });
    return s.now.get();
}
bool modLensChanged(const stardraft::CampaignMission& m) {
    const ModLens::Of* of = gModLens.now && gModLens.folder == gModCampaign.folder ? gModLens.now->of(m.map) : nullptr;
    return of && !of->changes.empty();
}

// --- References: the missions that use an entry (core/data_model.inc) ---
int modLensSeen() { return modLens() ? gModLens.seen * 1000 + gModCampaign.seen % 1000 : -1; }
std::vector<int> modMissionsUsing(const std::string& dat, int entry) {
    std::vector<int> out;
    if (const ModLens* l = modLens())
        for (int i = 0; i < int(gModCampaign.missions.size()); ++i)
            if (const auto& m = gModCampaign.missions[size_t(i)]; !m.map.empty() && m.kind != stardraft::CampaignMission::Kind::Cinematic)
                if (const ModLens::Of* of = l->of(m.map); of && of->uses.count({dat, entry})) out.push_back(i);
    return out;
}
std::string modMissionCampaign(int mission) {
    const auto& v = gModCampaign.missions;
    return mission >= 0 && mission < int(v.size()) ? stardraft::campaignTitle(v[size_t(mission)].campaign) : "";
}
std::wstring modMissionName(int mission) {
    const auto& v = gModCampaign.missions;
    if (mission < 0 || mission >= int(v.size())) return {};
    const auto& m = v[size_t(mission)];
    const std::wstring label = modMissionLabel(m);
    return m.name.empty() ? label : m.kind == stardraft::CampaignMission::Kind::Mission ? label + L"  " + widen(m.name) : widen(m.name);
}

// --- The rows -------------------------------------------------------------------------------------------------------------------------
class ModChangesView final : public draw::View {
    using Change = stardraft::ModChange;
    using K = Change::Kind;

public:
    std::function<void(int)> onMission;     // a mission's row of a whole campaign
    std::function<void(int)> onPart;        // 0: Intro, 1: Map, 2: Choices, 3: Settings
    std::function<void(int)> onSetting;     // a line of the mission's settings
    ModChangesView() {
        bar_.onScroll = [this](int p) { scroll_ = p, invalidate(); };
        add(bar_, {0, 0, 0, 0});
    }
    bool focusable() const override { return true; }
    // The rows of a mission, or (`mission` below 0) of a campaign, or of the whole mod (`campaign` kAll).
    static constexpr int kAll = -1;
    void bind(int mission, int campaign) {
        sdlDataLoad();  // (the names and the values of the mod)
        filesListed_ = modFilesList();  // (which layout a screen uses)
        const ModLens* lens = modLens();
        const std::string what = narrow(gModCampaign.folder.wstring()) + "|" + std::to_string(mission) + "|" + std::to_string(campaign);
        const std::string now = what + "|" + std::to_string(gModLens.seen) + "|" + std::to_string(gModCampaign.seen) + "|" + std::to_string(dataState().edits) + "|" + std::to_string(filesListed_ ? gModFiles.rev : -1);
        loading_ = !lens, error_ = gModLens.error;
        if (now == built_) return;
        if (what != what_) scroll_ = 0;
        what_ = what, built_ = now, rows_.clear();
        if (lens) build(*lens, mission, campaign);
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        const int rowH = scale(26), right = width() - scale(stardraft::kit::kScrollBarW) - scale(4);
        if (!error_.empty()) return bar_.setVisible(false), c.text({0, 0, right, scale(28)}, tr(L"Could not read the mod. ") + trMessage(error_), kBad, draw::kMiddle | draw::kEllipsis);
        if (rows_.empty()) return bar_.setVisible(false), c.text({0, 0, right, scale(28)}, loading_ ? tr(L"Loading\x2026") : tr(L"No changes"), kDim, draw::kMiddle);
        int content = 0;
        for (const Row& r : rows_) content += heightOf(r);
        const int most = most_ = std::max(0, content - height());
        scroll_ = std::clamp(scroll_, 0, most);
        bar_.setVisible(most > 0), bar_.setFrame({width() - scale(stardraft::kit::kScrollBarW), 0, width(), height()}), bar_.setRange(content, height()), bar_.setPos(scroll_);
        // The columns: the entry, the field, and its value in the game and in the mod.
        const int name = scale(4), field = right * 30 / 100, was = right * 54 / 100, now = right * 77 / 100;
        int y = -scroll_;
        for (const Row& r : rows_) {
            const int h = heightOf(r);
            if (y + h > 0 && y < height()) {
                if (r.group) {
                    const int top = y + h - rowH - scale(4);
                    int x = 0;
                    if (r.icon) c.icon({0, top, scale(20), top + rowH}, int(*r.icon), kDim, scale(16)), x = scale(24);
                    c.text({x, top, was, top + rowH}, r.name, kText, draw::kMiddle | draw::kEllipsis);
                    if (r.values) c.text({was, top, now - scale(8), top + rowH}, r.was, kDim, draw::kMiddle), c.text({now, top, right, top + rowH}, r.now, kDim, draw::kMiddle);
                    c.fill({0, top + rowH - 1, right, top + rowH}, kBorder);
                } else {
                    const draw::Rect box{0, y, right, y + rowH};
                    kitpaint::drawListRow(c, box, false, box.contains(mouse_));
                    int x = name;
                    if (!r.name.empty()) {
                        if (const draw::Image img = r.dat.empty() ? draw::Image{} : modSettingPicture(r.dat, r.entry)) c.fitted(img, {x, y + scale(2), x + scale(22), y + rowH - scale(2)});
                        if (!r.dat.empty()) x += scale(28);
                        c.text({x, y, field - scale(8), y + rowH}, r.name, kText, draw::kMiddle | draw::kEllipsis);
                    }
                    c.text({field, y, (r.was.empty() ? now : was) - scale(8), y + rowH}, r.field, kDim, draw::kMiddle | draw::kEllipsis);
                    c.text({was, y, now - scale(8), y + rowH}, r.was, kDim, draw::kMiddle | draw::kEllipsis);
                    c.text({now, y, right, y + rowH}, r.now, kText, draw::kMiddle | draw::kEllipsis);
                }
            }
            y += h;
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            if (e.horizontal) return false;
            return scrollBy(-(e.exact ? int(e.panY) : int(std::lround(e.wheel * scale(78)))));
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) {
            focus();
            if (const Row* r = rowAt(e.pt)) {
                const auto go = r->go;
                if (go) go();
            }
        }
        return invalidate(), true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        const int row = scale(26), page = std::max(row, height() - row);
        const int by = e.key == draw::Key::Up ? -row : e.key == draw::Key::Down ? row : e.key == draw::Key::PageUp ? -page : e.key == draw::Key::PageDown ? page : 0;
        return by && scrollBy(by);
    }
    std::function<void()> onTab;  // Tab moved the focus here (the Overview scrolls to the list)
    void tabbedTo(bool) override {
        if (onTab) onTab();
    }
    draw::Cursor cursor(draw::Point pt) override {
        const Row* r = rowAt(pt);
        return r && r->go ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {  // (a long text)
        const Row* r = rowAt(pt);
        return !r || r->was.size() + r->now.size() < 40 ? std::wstring() : r->was.empty() ? r->now : r->was + L"\n" + r->now;
    }
    std::string state() const {
        std::string t = !error_.empty() ? "; changes: error" : loading_ ? "; changes: loading" : "; changes:";
        size_t n = 0;
        for (const Row& r : rows_)
            if (r.group || ++n <= 12) t += (r.group ? " [" : " {") + narrow(r.name) + (r.group ? "" : "|" + narrow(r.field) + "|" + narrow(r.was) + "|" + narrow(r.now)) + (r.group ? "]" : "}");
        return t + " " + std::to_string(n) + " rows";
    }

private:
    struct Row {
        bool group = false, values = false;
        std::optional<UiIcon> icon;
        std::string dat;  // the entry's picture
        int entry = 0;
        std::wstring name, field, was, now;
        std::function<void()> go;
    };
    stardraft::kit::ScrollBar bar_;
    std::vector<Row> rows_;
    std::string what_, built_, error_;
    bool loading_ = true, filesListed_ = false;
    int scroll_ = 0, most_ = 0;
    draw::Point mouse_{-1, -1};

    // False at the end that way, or when all rows show: the page around the list scrolls then.
    bool scrollBy(int by) {
        const int most = rows_.empty() ? 0 : most_, to = std::clamp(scroll_ + by, 0, most);
        return to != scroll_ && (scroll_ = to, invalidate(), true);
    }
    int heightOf(const Row& r) const { return !r.group ? scale(26) : &r == rows_.data() ? scale(30) : scale(44); }
    const Row* rowAt(draw::Point pt) const {
        int y = -scroll_;
        for (const Row& r : rows_) {
            const int h = heightOf(r);
            if (pt.y >= y && pt.y < y + h) return r.group || pt.x < 0 || pt.x > width() - scale(16) ? nullptr : &r;
            y += h;
        }
        return nullptr;
    }
    void group(const std::wstring& name, std::optional<UiIcon> icon, bool values, const std::wstring& was = tr(L"Game"), const std::wstring& now = tr(L"Mod")) {
        Row r;
        r.group = true, r.values = values, r.name = name, r.icon = icon, r.was = was, r.now = now;
        rows_.push_back(std::move(r));
    }
    static std::string plain(const std::string& file) {  // (the HD2 and SD files of a picture are one row with it)
        const std::string n = modFileLower(file);
        return n.rfind("hd2\\", 0) == 0 ? n.substr(4) : n.rfind("sd\\", 0) == 0 ? n.substr(3) : n;
    }
    static std::wstring oneLine(const std::string& t) {
        std::string out;
        for (const char c : t)
            if (static_cast<unsigned char>(c) >= 32) out += c;
            else if (!out.empty() && out.back() != ' ') out += ' ';
        return widen(out);
    }
    static std::wstring valueOf(const std::string& dat, const DatField& f, uint32_t v) {
        if (fieldIsBool(dat, f)) return v ? tr(L"Yes") : tr(L"No");
        if (!f.valueNames.empty() || !fieldRefDat(f).empty())
            if (const std::wstring name = fieldNote(f, v); !name.empty()) return name;
        return fieldValueText(f, v);
    }
    void entries(const std::vector<Change>& all, const std::vector<int>& which) {
        std::string dat;
        stardraft::DataEntry last;
        std::set<std::string> files;
        for (const int i : which) {
            const Change& ch = all[size_t(i)];
            if (ch.kind == K::File) continue;
            const int tab = datTabOf(ch.at.first);
            if (tab < 0) continue;
            if (ch.at != last) files.clear();
            if (ch.kind == K::EntryFile && !files.insert(plain(ch.file)).second) continue;
            if (ch.at.first != dat) dat = ch.at.first, group(tr(tabTitle(tab)), tabIcon(tab), true);
            Row r;
            if (ch.at != last) {
                last = ch.at, r.name = tabEntryName(tab, ch.at.second), r.dat = dat, r.entry = ch.at.second;
                if (r.name.empty()) r.name = L"#" + std::to_wstring(ch.at.second);
            }
            std::string field = ch.field;
            if (dat == "wireframes") {  // (a unit has three)
                r.field = tr(dataWireKindName(dataWireKindOf(field))), r.now = ch.kind == K::New ? tr(L"New") : tr(L"Changed");
            } else if (ch.kind == K::Value) {
                const DatTable* t = datTable(tab);
                const DatField* f = t ? t->field(ch.field) : nullptr;
                if (!f) continue;
                r.field = datLabel(f->name);
                if (!f->flags.empty()) {  // (the flags that differ)
                    const uint32_t named = dataNamedFlags(*f), off = ch.was & ~ch.now, on = ch.now & ~ch.was;
                    r.was = off & named ? dataFlagsText(*f, off & named) : dataFlagsHex(*f, ch.was), r.now = on & named ? dataFlagsText(*f, on & named) : dataFlagsHex(*f, ch.now);
                } else r.was = valueOf(dat, *f, ch.was), r.now = valueOf(dat, *f, ch.now);
            } else if (ch.kind == K::EntryFile) {
                r.field = tr(L"File"), r.now = widen(ch.file);
                r.go = [file = ch.file] { modMissionToFile(file); };
            } else if (ch.kind == K::New) {
                r.now = tr(L"New");
            } else {
                r.field = ch.field.empty() ? std::wstring() : datLabel(ch.field);
                r.was = oneLine(ch.wasText), r.now = oneLine(ch.nowText);
                if (ch.kind == K::Other) r.now = tr(L"Changed");
            }
            if (!r.go) r.go = [at = ch.at, field] { modMissionToData(at.first, at.second, field); };
            rows_.push_back(std::move(r));
        }
    }
    // The settings of the mod (samase\mtl.ini). `uses`: only the effects and auras of the entries that a mission uses.
    bool modSettings(const std::set<stardraft::DataEntry>* uses) {
        modPageRefresh();
        bool first = true;
        for (const mp::MissionChange& ch : modSettingChanges(gModPage.ini)) {
            const bool effect = ch.key.empty() && ch.section.starts_with("upgrade"), aura = ch.section == "aura";
            // (the units of an effect or an aura: 229 to 232 are groups, as Any unit)
            const std::string units = effect || aura ? ch.now.value_or("") : std::string();
            const auto used = [&] {
                const auto all = modset::parts(units);
                return std::any_of(all.begin(), all.end(), [&](const std::string& id) {
                    const int unit = modset::numberOf(id);
                    return (unit >= 229 && unit <= 232) || uses->count({"units", unit}) > 0;
                });
            };
            if (uses && !used()) continue;
            if (std::exchange(first, false)) group(tr(L"Mod settings"), UiIcon::Mod, false);
            Row r;
            std::tie(r.name, r.field) = modset::changeName(ch.section, ch.key);
            if (effect || aura)
                if (const std::wstring does = modset::effectText(gModPage.ini, ch.line); !does.empty()) r.field = does;
            r.now = effect ? modset::changeText("", "unit_deaths", units) : modset::changeText(ch.section, ch.key, ch.now.value_or(""));
            r.go = [line = ch.line] { modMissionToSettings(line); };
            rows_.push_back(std::move(r));
        }
        return !first;
    }
    // What the mission's own settings of mtl set, with the mod's values.
    void settings(const stardraft::CampaignMission& m) {
        modPageRefresh();
        const stardraft::ModFolderFiles files(shellState().data, gModCampaign.folder);
        stardraft::Bytes b;
        bool mod = false;
        std::string error;
        if (!files.read(stardraft::campaignPlace(files, mp::missionSettingsName(m.map)), b, mod, error)) return;
        const std::string ini(b.begin(), b.end());
        bool first = true;
        for (const mp::MissionChange& ch : mp::missionChanges(gModPage.ini, ini)) {
            if (std::exchange(first, false)) group(tr(L"Mission settings"), UiIcon::Settings, true, tr(L"Mod"), tr(L"Mission"));
            Row r;
            std::tie(r.name, r.field) = modset::changeName(ch.section, ch.key);
            r.was = ch.was ? modset::changeText(ch.section, ch.key, *ch.was) : L"", r.now = modset::changeText(ch.section, ch.key, ch.now.value_or(""));
            if (ch.key.empty() && ch.section.starts_with("upgrade")) r.now = tr(ch.was ? L"Changed" : L"New");
            r.go = [this, line = ch.line] { if (onSetting) onSetting(line); };
            rows_.push_back(std::move(r));
        }
    }
    void build(const ModLens& lens, int mission, int campaign) {
        const auto& missions = gModCampaign.missions;
        const auto& all = lens.mod->changes();
        if (mission >= 0) {
            if (mission >= int(missions.size())) return;
            // Its own files, then the data that it uses.
            const auto& m = missions[size_t(mission)];
            bool first = true;
            const auto own = lens.own.find(ModLens::ownKey(m));
            for (const int i : own == lens.own.end() ? std::vector<int>{} : own->second) {
                const Change& ch = all[size_t(i)];
                if (std::exchange(first, false)) group(tr(L"Mission files"), UiIcon::Campaign, false);
                const std::string name = modFileLower(ch.file);
                const bool story = std::any_of(m.stories.begin(), m.stories.end(), [&](const auto& s) { return name.ends_with(modFileLower(s.name)); });
                const int part = name.ends_with("\\staredit\\scenario.chk") ? 1 : name.ends_with("\\briefing.ini") ? 2 : name.ends_with("\\samase\\mtl_map.ini") ? 3 : story ? 0 : -1;
                static const wchar_t* const kNames[] = {L"Intro", L"Map", L"Choices", L"Settings"};
                Row r;
                r.name = part < 0 ? tr(L"File") : tr(kNames[part]), r.field = widen(ch.file);
                if (part < 0) r.go = [file = ch.file] { modMissionToFile(file); };
                else r.go = [this, part] { if (onPart) onPart(part); };
                rows_.push_back(std::move(r));
            }
            if (m.modSettings) settings(m);
            if (const ModLens::Of* of = lens.of(m.map)) modSettings(&of->uses), entries(all, of->changes);
            return;
        }
        // A campaign: its missions with files of their own, the data that they use, and at the end what no mission uses.
        std::set<int> used, usedAny;
        bool first = true;
        for (int i = 0; i < int(missions.size()); ++i) {
            const auto& m = missions[size_t(i)];
            if (m.kind == stardraft::CampaignMission::Kind::Cinematic) continue;
            const ModLens::Of* of = m.map.empty() ? nullptr : lens.of(m.map);
            if (of && m.campaign < 6) usedAny.insert(of->changes.begin(), of->changes.end());
            if (campaign != kAll && m.campaign != campaign) continue;
            if (of) used.insert(of->changes.begin(), of->changes.end());
            if (!m.modFiles) continue;
            if (std::exchange(first, false)) group(tr(L"Missions"), UiIcon::Campaign, false);
            Row r;
            r.name = modMissionName(i);
            for (const auto& [on, part] : {std::pair{m.modTexts, L"Intro"}, {m.modMap, L"Map"}, {m.modChoices, L"Choices"}, {m.modSettings, L"Settings"}})
                if (on) r.field += (r.field.empty() ? std::wstring() : std::wstring(L", ")) + tr(part);
            r.go = [this, i] { if (onMission) onMission(i); };
            rows_.push_back(std::move(r));
        }
        for (int i = 0; i < int(all.size()); ++i)  // (the pointer, the resource icons and the player colors: in each mission)
            if (all[size_t(i)].at.first == "interface" || all[size_t(i)].at.first == "colors") used.insert(i), usedAny.insert(i);
        modSettings(nullptr);
        entries(all, {used.begin(), used.end()});
        std::vector<int> rest, files;
        std::map<std::string, std::string> screens;  // a layout, and a file of it
        for (int i = 0; i < int(all.size()); ++i) {
            const Change& ch = all[size_t(i)];
            if (lens.owned.count(i) || (ch.kind == K::File && modPluginFileName(ch.file))) continue;
            if (modFileLower(ch.file) == "samase\\mtl.ini") continue;
            if (ch.kind == K::File && filesListed_ && modFileEditor(ch.file) == ModFileEdit::Screen) screens.try_emplace(plain(ch.file), ch.file);
            else if (ch.kind == K::File) files.push_back(i);
            else if (!usedAny.count(i)) rest.push_back(i);
        }
        if (!rest.empty()) group(tr(L"Not used in the missions"), std::nullopt, false), entries(all, rest);
        if (!screens.empty()) group(tr(L"Screens"), UiIcon::Screens, false);
        for (const auto& [name, file] : screens) {
            Row r;
            r.name = modScreenTitle("rez\\" + name.substr(name.find_last_of('\\') + 1)), r.field = widen(file), r.go = [file = file] { modMissionToScreen(file); };
            rows_.push_back(std::move(r));
        }
        if (!files.empty()) group(tr(L"Other files"), UiIcon::Folder, false);
        for (const int i : files) {
            Row r;
            const std::string low = modFileLower(all[size_t(i)].file);
            const wchar_t* const what = low == "rez\\gluhist.json" ? L"Mission names in the menu" : low == "samase\\mtl_campaign.ini" ? L"Mission list" : nullptr;
            r.name = what ? tr(what) : widen(all[size_t(i)].file), r.field = what ? widen(all[size_t(i)].file) : L"", r.go = [file = all[size_t(i)].file] { modMissionToFile(file); };
            rows_.push_back(std::move(r));
        }
    }
};

// The effects and auras of the mod's settings that a unit has: a click goes to them on the Mod page (SCR-364).
std::vector<DataRefRow> modSettingRefs(int unit) {
    modPageRefresh();
    std::vector<DataRefRow> out;
    for (const mp::MissionChange& ch : modSettingChanges(gModPage.ini)) {
        const bool effect = ch.key.empty() && ch.section.starts_with("upgrade"), aura = ch.section == "aura";
        if (!effect && !aura) continue;
        const auto units = modset::parts(ch.now.value_or(""));
        if (std::none_of(units.begin(), units.end(), [&](const std::string& id) { return modset::numberOf(id) == unit || modset::numberOf(id) == 229; })) continue;  // (229: Any unit)
        DataRefRow row;
        const auto [name, field] = modset::changeName(ch.section, ch.key);
        row.dat = "setting:", row.entry = ch.line, row.group = tr(L"Mod settings"), row.groupIcon = UiIcon::Mod, row.name = row.feedback = modset::effectText(gModPage.ini, ch.line);
        if (row.name.empty()) row.name = row.feedback = effect ? field : name;
        out.push_back(std::move(row));
    }
    return out;
}
// Where a saved value is in use: the missions, by campaign, and what the mod's settings have with it (SCR-365).
std::vector<DataRefRow> modValueRefs(const stardraft::SavedValues& v, int value) {
    std::vector<DataRefRow> out;
    const ModLens* l = modLens();
    if (!l || value < 0 || value >= int(v.values.size())) return out;
    const auto& missions = gModCampaign.missions;
    for (int i = 0; i < int(missions.size()); ++i) {
        const auto& m = missions[size_t(i)];
        const ModLens::Of* of = m.map.empty() || m.kind == stardraft::CampaignMission::Kind::Cinematic ? nullptr : l->of(m.map);
        if (!of || std::none_of(std::begin(of->counts), std::end(of->counts), [&](const auto& c) { return c.count(v.values[size_t(value)].unit) > 0; })) continue;
        DataRefRow row;
        const std::string campaign = modMissionCampaign(i);
        row.dat = "mission:" + campaign, row.entry = i, row.group = tr(widen(campaign)), row.groupIcon = UiIcon::Campaign, row.name = row.feedback = modMissionName(i);
        out.push_back(std::move(row));
    }
    modPageRefresh();
    const auto all = mp::sections(gModPage.ini);
    for (const mp::MissionChange& ch : modSettingChanges(gModPage.ini, true)) {
        const bool effect = ch.key.empty() && ch.section.starts_with("upgrade"), aura = ch.section == "aura", whole = effect || aura || ch.section.starts_with("status_screen");
        std::vector<mp::SettingLine> lines;
        for (const mp::SettingSection& s : all)
            if (s.line <= ch.line) {
                lines = s.lines;
                if (!whole) std::erase_if(lines, [&](const mp::SettingLine& one) { return one.line != ch.line; });
            }
        if (!stardraft::savedMtlValues(v, lines).count(value)) continue;
        DataRefRow row;
        const auto [name, field] = modset::changeName(ch.section, ch.key);
        const std::wstring does = effect || aura ? modset::effectText(gModPage.ini, ch.line) : field;
        const std::wstring who = effect ? modset::changeText("", "unit_deaths", ch.now.value_or("")) : aura ? modset::changeText(ch.section, ch.key, ch.now.value_or("")) : name;
        row.dat = "setting:", row.entry = ch.line, row.group = tr(L"Mod settings"), row.groupIcon = UiIcon::Mod;
        row.name = row.feedback = who + (who.empty() || does.empty() ? L"" : L": ") + does;
        out.push_back(std::move(row));
    }
    return out;
}
