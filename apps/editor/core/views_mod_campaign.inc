// The Campaign page of a game mod's tab (portable view, the SDL program shows it: sdl_mod_files.inc): the missions of the game's
// campaigns, the selected one's map (open it, the user's own in its place, the game's again) and its story text.
// The model is stardraft/mod_campaign.h. A worker reads the list; the changes are small files and run at once.

#include "stardraft/mod_campaign.h"

void modFilesChanged(const std::string& name);  // (views_mod_files.inc: the mod's file `name` changed)

struct ModCampaignState {
    fs::path folder;
    std::vector<stardraft::CampaignMission> missions;
    std::string problem;  // why the mod's own mission list cannot be read
    std::string stamp;
    std::chrono::steady_clock::time_point looked;
    bool listed = false, listing = false;
    int rev = 0;       // counts the changes made here: a list that was read before one is not taken
    int selected = 0;
    std::future<void> lister;
};
ModCampaignState gModCampaign;
void modCampaignWait() {
    if (gModCampaign.lister.valid()) gModCampaign.lister.wait();
}

// The mod's files that the list is made of, as they are now (modFilesStamp leaves the maps out).
std::string modCampaignStamp(const fs::path& folder) {
    std::string out = "files\n";  // (never empty: an empty stamp is a list to read again)
    std::error_code ec;
    const stardraft::ModFolderFiles files(shellState().data, folder);  // (in any case of letters)
    for (const char* top : {"campaign", "rez", "arr", "locales", "samase"})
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
    if (s.folder != mod->folder()) s.folder = mod->folder(), s.missions.clear(), s.problem.clear(), s.stamp.clear(), s.listed = false, s.looked = {}, s.selected = 0, ++s.rev;
    const auto t = std::chrono::steady_clock::now();
    if (s.listing || t - s.looked < std::chrono::seconds(2)) return s.listed;
    s.looked = t;
    const std::string stamp = modCampaignStamp(s.folder);
    if (s.listed && stamp == s.stamp) return true;
    s.listing = true;
    s.lister = std::async(std::launch::async, [folder = s.folder, stamp, rev = s.rev, data = &shellState().data] {
        std::vector<stardraft::CampaignMission> l;
        std::string problem;
        try {
            l = stardraft::campaignMissions(*data, stardraft::ModFolderFiles(*data, folder), &problem);
        } catch (const std::exception&) {  // (a damaged file; the page then has no missions)
            l.clear();
        }
        shellPost([folder, stamp, rev, l = std::move(l), problem]() mutable {
            ModCampaignState& s = gModCampaign;
            s.listing = false;
            if (s.folder == folder && s.rev == rev) s.missions = std::move(l), s.problem = problem, s.stamp = stamp, s.listed = true;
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
        if (!read || !files.write(to, b, error)) return shellErrorBox(widen(error), tr(L"Could not open the map"));
        modCampaignChanged(to), modMapsChanged();
    }
    openMapWithMod(files.file(to), folder);
}
void modMissionEdit(const stardraft::CampaignMission& m) {
    if (const stardraft::GameMod* mod = activeGameMod()) modMapEdit(stardraft::campaignPlace(stardraft::ModFolderFiles(shellState().data, mod->folder()), m.map), "");
}
// The map is open with changes that are not saved: the file does not change under it.
bool modMissionBusy(const fs::path& file) {
    const int open = findOpenMap(file);
    if (open < 0 || !docEditor(open) || !docEditor(open)->modified()) return false;
    shellErrorBox(tr(L"The map is open with unsaved changes. Save or close it first."), tr(L"Could not change the map"));
    return true;
}
void modMissionReplace(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    if (modMissionBusy(files.file(stardraft::campaignPlace(files, m.map)))) return;
    ShellFilePick d;
    d.title = shellTr(L"Select map for ") + widen(m.name);
    d.filters = {{shellTr(L"Maps (*.scx;*.scm;*.chk)"), L"*.scx;*.scm;*.chk"}};
    const fs::path from = shellPickFile(d);
    if (from.empty()) return;
    int sounds = 0, left = 0;
    std::string error;
    const bool ok = stardraft::campaignReplaceMap(files, m.map, from, sounds, left, error);
    modCampaignChanged(m.map), modMapsChanged();
    if (!ok) return shellErrorBox(widen(error), tr(L"Could not replace the map"));
    setMessage(tr(L"Replaced the map of ") + widen(m.name) + (sounds ? L" (" + std::to_wstring(sounds) + tr(sounds == 1 ? L" sound)" : L" sounds)") : L"") + (left ? std::wstring(L". ") + tr(L"Sounds not copied: ") + std::to_wstring(left) : std::wstring()));
}
void modMissionReset(const stardraft::CampaignMission& m) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const stardraft::ModFolderFiles files(shellState().data, mod->folder());
    if (modMissionBusy(files.file(stardraft::campaignPlace(files, m.map)))) return;
    std::string error;
    const bool ok = stardraft::campaignResetMap(files, m.map, error);
    modCampaignChanged(m.map), modMapsChanged();
    if (!ok) return shellErrorBox(widen(error), tr(L"Could not reset the map"));
    setMessage(tr(L"Reset the map of ") + widen(m.name));
}

#include "views_mod_choices.inc"

class ModCampaignView final : public draw::View {
public:
    static constexpr size_t kPages = 8;  // (the game's longest text has 6)

    ModCampaignView() {
        bar_.onScroll = [this](int p) { at_ = p, invalidate(); };
        add(bar_, {0, 0, 0, 0});
        choiceBar_.onScroll = [this](int p) { choiceAt_ = p, invalidate(); };
        add(choiceBar_, {0, 0, 0, 0}), choiceBar_.setVisible(false);
        for (size_t k = 0; k < kPages; ++k) {
            fields_[k].setMultiline(true), fields_[k].setWrap(true), fields_[k].setVisible(false);
            fields_[k].onChange = [this, k] { typed_[k] = true; };
            fields_[k].onFocusLost = [this] { commit(); };
            add(fields_[k], {0, 0, 0, 0});
        }
    }
    bool focusable() const override { return true; }

    // The text that was typed goes into the mod.
    bool commit() {
        if (committing_ || std::none_of(typed_.begin(), typed_.end(), [](bool t) { return t; })) return true;
        committing_ = true;
        const auto typed = typed_;
        const GameData& data = shellState().data;
        const stardraft::ModFolderFiles files(data, of_);
        std::string error;
        bool ok = true;
        for (size_t k = 0; ok && k < kPages; ++k) {
            if (!typed[k]) continue;
            typed_[k] = false;
            if (k >= pages_.size()) continue;
            std::string text = narrow(fields_[k].text());
            std::erase(text, '\r');
            if (text == pages_[k]) continue;
            ok = stardraft::campaignSetPage(data, files, texts_, k, text, error);
            if (!ok) typed_[k] = true;  // (the text stays in its field, to be corrected)
            if (!ok) break;
            pages_[k] = text;
            for (auto& m : gModCampaign.missions)
                if (m.texts == texts_ && k < m.pages.size()) m.pages[k] = text;
            modCampaignChanged(texts_);
            setMessage(tr(L"Changed the story text"));
        }
        if (!ok) shellErrorBox(widen(error), tr(L"Could not change the story text"));
        committing_ = false;
        return ok;
    }

    void paint(draw::Canvas& c) override {
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        ModCampaignState& s = gModCampaign;
        const bool there = modCampaignList();
        const int pad = scale(12), rowH = scale(26), barW = scale(stardraft::kit::kScrollBarW), left = std::clamp(width() / 3, scale(260), scale(420));
        // The rows: a campaign's name, then its missions.
        rows_.clear();
        for (int i = 0; i < int(s.missions.size()); ++i) {
            if (!i || s.missions[size_t(i)].campaign != s.missions[size_t(i) - 1].campaign) rows_.push_back(-1 - s.missions[size_t(i)].campaign);
            rows_.push_back(i);
        }
        const int page = std::max(1, (height() - pad) / rowH);
        if (std::exchange(reveal_, false)) {
            const int r = int(std::find(rows_.begin(), rows_.end(), s.selected) - rows_.begin());
            if (r < at_) at_ = r <= 1 ? 0 : r;
            if (r >= at_ + page) at_ = r - page + 1;
        }
        at_ = std::clamp(at_, 0, std::max(0, int(rows_.size()) - page));
        bar_.setFrame({left - barW, 0, left, height()}), bar_.setRange(int(rows_.size()), page), bar_.setPos(at_);
        list_ = {scale(6), pad, left - barW - scale(2), height()};
        c.pushClip(list_);
        for (int i = at_; i < int(rows_.size()) && i <= at_ + page; ++i) {
            const draw::Rect r{list_.left, pad + (i - at_) * rowH, list_.right, pad + (i - at_ + 1) * rowH};
            const int m = rows_[size_t(i)];
            if (m < 0) {
                draw::FontDesc fd;
                fd.bold = true;
                const draw::Font of = c.setFont(c.font(fd));
                c.text({r.left + scale(8), r.top, r.right, r.bottom}, tr(widen(stardraft::campaignTitle(-1 - m))), kDim, draw::kMiddle | draw::kEllipsis);
                c.setFont(of);
                continue;
            }
            const auto& mission = s.missions[size_t(m)];
            kitpaint::drawTableRow(c, r, m == s.selected, r.contains(mouse_));
            const std::wstring label = modMissionLabel(mission);
            const int nameX = r.left + scale(44);
            const bool numbered = mission.kind == stardraft::CampaignMission::Kind::Mission;
            if (numbered) c.text({r.left + scale(8), r.top, nameX, r.bottom}, label, kDim, draw::kMiddle);
            int nameR = r.right - scale(20);
            if (mission.campaign > 5) {  // (the numbers start again at each campaign of the game)
                const std::wstring home = tr(widen(stardraft::campaignTitle(mission.home)));
                c.text({nameX, r.top, nameR, r.bottom}, home, kFaint, draw::kMiddle | draw::kRight);
                nameR -= c.measure(home) + scale(8);
            }
            c.text({nameX, r.top, nameR, r.bottom}, mission.name.empty() ? label : widen(mission.name), mission.hidden || mission.campaign > 5 ? kDim : kText, draw::kMiddle | draw::kEllipsis);
            if (mission.modMap || mission.modTexts || mission.modChoices) kitpaint::drawChangedDot(c, r.right - scale(10), (r.top + r.bottom) / 2);
            hits_.push_back({r, [this, m] { select(m); }, L""});
        }
        c.popClip();
        if (rows_.empty()) c.text({pad, pad, left, pad + rowH}, !there ? tr(L"Loading\x2026") : tr(L"No missions"), kDim, draw::kMiddle);
        c.fill({left, 0, left + 1, height()}, kBorder);
        paintMission(c, {left + 1, 0, width(), height()});
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            if (e.pt.x < list_.right + scale(20)) at_ -= int(std::lround(e.wheel * 3));
            else choiceAt_ -= int(std::lround(e.wheel * 3));
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();  // (a text being typed goes in: onFocusLost)
            if (std::any_of(typed_.begin(), typed_.end(), [](bool t) { return t; })) return invalidate(), true;  // (it was refused, and a box said why)
            for (const Hit& h : hits_)
                if (h.r.contains(e.pt)) {
                    auto f = h.click;
                    return f(), invalidate(), true;
                }
            return true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || gModCampaign.missions.empty()) return false;
        const int page = std::max(1, list_.height() / scale(26)), by = e.key == draw::Key::Up ? -1 : e.key == draw::Key::Down ? 1 : e.key == draw::Key::PageUp ? -page : e.key == draw::Key::PageDown ? page : 0;
        if (!by) return false;
        select(std::clamp(gModCampaign.selected + by, 0, int(gModCampaign.missions.size()) - 1));
        return reveal_ = true, invalidate(), true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    std::string state() const {
        const ModCampaignState& s = gModCampaign;
        size_t maps = 0, texts = 0;
        for (const auto& m : s.missions) maps += m.modMap, texts += m.modTexts;
        std::string t = "campaign: " + std::to_string(s.missions.size()) + " missions, " + std::to_string(maps) + " maps and " + std::to_string(texts) + " texts of the mod";
        if (!s.problem.empty()) t += "; list problem: " + s.problem;
        if (s.selected >= 0 && s.selected < int(s.missions.size())) {
            if (const auto& l = s.missions[size_t(s.selected)]; l.at.line >= 0) t += "; list line " + std::to_string(l.at.line + 1) + (l.hidden ? " hidden" : "") + " race " + std::to_string(l.race);
            const auto& m = s.missions[size_t(s.selected)];
            t += "; selected \"" + m.name + "\" " + m.map + (m.modMap ? " (mod)" : " (game)") + ", " + std::to_string(m.pages.size()) + " pages in " + m.texts + (m.modTexts ? " (mod)" : " (game)");
        }
        if (listed_) {
            t += "; choices in " + gModChoices.name + (gModChoices.there ? "" : " (none)") + ":";
            for (const auto& x : gModChoices.list.choices()) t += " " + std::to_string(x.control) + "/" + std::to_string(x.choice) + " \"" + x.name + "\" " + std::to_string(x.effects.size());
            if (const auto& l = gModChoices.list.choices(); gModChoices.selected >= 0 && gModChoices.selected < int(l.size()))
                for (const auto& e : l[size_t(gModChoices.selected)].effects) t += " | " + stardraft::MissionChoices::lineOf(e);
        }
        return t;
    }

private:
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
    };
    stardraft::kit::ScrollBar bar_, choiceBar_;
    bool choices_ = false;  // the user selected Choices
    bool listed_ = false;   // the panel shows them (a mission without a map has none)
    int choiceAt_ = 0;
    std::array<stardraft::kit::TextField, kPages> fields_;
    std::array<bool, kPages> typed_{};  // the user typed in it, and it is not in the mod yet
    std::vector<std::string> pages_;    // what the fields showed at first
    std::vector<int> silent_;
    std::string texts_;                 // whose pages: the file, and the mod
    fs::path of_;
    std::vector<int> rows_;             // a mission, or -1 - a campaign
    std::vector<Hit> hits_;
    draw::Rect list_{};
    draw::Point mouse_{-1, -1};
    int at_ = 0;
    bool reveal_ = false, committing_ = false;

    void select(int m) {
        if (!commit()) return;
        gModCampaign.selected = m, choiceAt_ = 0;
    }
    // The fields show the mission's pages; a text being typed stays.
    void show(const stardraft::CampaignMission* m) {
        const bool other = !m || texts_ != m->texts || of_ != gModCampaign.folder;
        if (other) typed_ = {};
        const bool typing = std::any_of(typed_.begin(), typed_.end(), [](bool t) { return t; });
        if (m && (other || (!typing && pages_ != m->pages))) {
            texts_ = m->texts, of_ = gModCampaign.folder, pages_ = m->pages, silent_ = m->silent;
            for (size_t k = 0; k < std::min(kPages, pages_.size()); ++k) fields_[k].setText(widen(pages_[k]));
        }
        if (!m) texts_.clear(), pages_.clear();
        for (size_t k = 0; k < kPages; ++k) fields_[k].setVisible(shows(k));
    }
    // (a page that is a video alone shows when the mod gave it a text)
    bool shows(size_t k) const { return !listed_ && k < std::min(kPages, pages_.size()) && (!pages_[k].empty() || std::find(silent_.begin(), silent_.end(), int(k)) == silent_.end()); }
    void paintMission(draw::Canvas& c, draw::Rect a) {
        const ModCampaignState& s = gModCampaign;
        const auto* m = s.selected >= 0 && s.selected < int(s.missions.size()) ? &s.missions[size_t(s.selected)] : nullptr;
        const bool list = listed_ = choices_ && m && !m->map.empty();
        show(m);
        if (!list) choiceBar_.setVisible(false);
        if (!m) return;
        const int x = a.left + scale(20), right = std::min(a.right - scale(20), x + scale(760));
        int y = scale(12);
        if (!s.problem.empty()) c.text({x, y, right, y + scale(24)}, tr(L"Could not read mtl_campaign.ini. ") + widen(s.problem), kBad, draw::kMiddle | draw::kEllipsis), y += scale(32);
        const auto button = [&](int& bx, const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
            const draw::Rect r{bx, y, bx + c.measure(text) + scale(24), y + scale(28)};
            kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hits_.push_back({r, std::move(click), tip});
            bx = r.right + scale(8);
        };
        const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
        c.text({x, y, right, y + scale(32)}, m->name.empty() ? modMissionLabel(*m) : widen(m->name), kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        if (!m->map.empty()) {  // the two parts of the panel
            const std::wstring names[] = {tr(L"Mission"), tr(L"Choices")};
            int sx = right - c.measure(names[0]) - c.measure(names[1]) - scale(48);
            for (int k = 0; k < 2; ++k) {
                const draw::Rect r{sx, y + scale(2), sx + c.measure(names[k]) + scale(24), y + scale(30)};
                c.text(r, names[k], kitpaint::drawSegmentFace(c, r, !k, k == 1, list == (k == 1), r.contains(mouse_)), draw::kMiddle | draw::kCenter);
                hits_.push_back({r, [this, k] { if (commit()) choices_ = k == 1; }, k ? tr(L"Choices in the briefing room, such as the difficulty") : L""});
                sx = r.right;
            }
        }
        y += scale(36);
        if (list) return paintChoices(c, *m, x, y + scale(8), right);
        draw::FontDesc bold;
        bold.bold = true;
        const auto heading = [&](const std::wstring& text, bool mod) {
            const draw::Font was = c.setFont(c.font(bold));
            const int w = c.measure(text);
            c.text({x, y, right, y + scale(28)}, text, kText, draw::kMiddle);
            c.setFont(was);
            c.text({x + w + scale(12), y, right, y + scale(28)}, mod ? tr(L"Mod file") : tr(L"Game file"), mod ? kGood : kDim, draw::kMiddle);
            y += scale(32);
        };
        if (m->at.line >= 0) {  // its place in the mod's own list
            const auto place = [&](int by) {
                const int at = s.selected + by;
                return at >= 0 && at < int(s.missions.size()) && s.missions[size_t(at)].at.line >= 0 && s.missions[size_t(at)].campaign == m->campaign;
            };
            int bx = x;
            // (the changed line shows at once: the list reads the file again a moment later)
            const auto change = [this, where = m->at, at = s.selected](const std::function<bool(const stardraft::ModFolderFiles&, stardraft::CampaignListLine&, std::string&)>& f, int by) {
                auto& v = gModCampaign.missions;
                stardraft::CampaignListLine now = where;
                if (!changeList([&](const stardraft::ModFolderFiles& files, std::string& e) { return f(files, now, e); })) return;
                if (at + by < 0 || std::max(at, at + by) >= int(v.size()) || v[size_t(at)].at.line != where.line) return;
                if (by) std::swap(v[size_t(at)], v[size_t(at + by)]), v[size_t(at)].at.line = where.line;
                v[size_t(at + by)].at = now, gModCampaign.selected = at + by;
            };
            const auto move = [change](int by) { change([by](const stardraft::ModFolderFiles& f, stardraft::CampaignListLine& at, std::string& e) { return stardraft::campaignListMove(f, at, by, e); }, by); };
            if (place(-1)) button(bx, tr(L"Move up"), [move] { move(-1); }, L"");
            if (place(1)) button(bx, tr(L"Move down"), [move] { move(1); }, L"");
            button(bx, m->hidden ? tr(L"Show in menu") : tr(L"Hide in menu"), [change, hide = !m->hidden] {
                change([hide](const stardraft::ModFolderFiles& f, stardraft::CampaignListLine& at, std::string& e) { return stardraft::campaignListHide(f, at, hide, e); }, 0);
            }, m->hidden ? tr(L"List this entry from the start") : tr(L"List this entry only after the player reaches it"));
            for (int race = 0; m->race >= 0 && race < 3; ++race) {
                static const wchar_t* const kNames[] = {L"Zerg", L"Terran", L"Protoss"};
                const std::wstring name = tr(kNames[race]);
                const draw::Rect r{bx + (race ? 0 : scale(16)), y, bx + (race ? 0 : scale(16)) + c.measure(name) + scale(24), y + scale(28)};
                c.text(r, name, kitpaint::drawSegmentFace(c, r, race == 0, race == 2, m->race == race, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
                hits_.push_back({r, [change, race] { change([race](const stardraft::ModFolderFiles& f, stardraft::CampaignListLine& at, std::string& e) { return stardraft::campaignListRace(f, at, race, e); }, 0); }, tr(L"Briefing room race")});
                bx = r.right;
            }
            y += scale(44);
        }
        if (!m->map.empty()) {
            heading(tr(L"Map"), m->modMap);
            int bx = x;
            button(bx, tr(L"Edit map"), [mission = *m] { modMissionEdit(mission); }, m->modMap ? tr(L"Open the map in a tab") : tr(L"Copy the game map to the mod and open it"));
            button(bx, tr(L"Replace map\x2026"), [mission = *m] { modMissionReplace(mission); }, tr(L"Use your own map for this mission"));
            if (m->modMap) button(bx, tr(L"Reset map"), [mission = *m] { modMissionReset(mission); }, tr(L"Reset to the game map"));
            y += scale(44);
        }
        if (m->pages.empty()) return;
        const int top = y;
        heading(tr(L"Story text"), m->modTexts);
        if (m->modTexts) {
            const std::wstring text = tr(L"Reset text");
            const int after = y;
            y = top;
            int bx = right - c.measure(text) - scale(24);
            button(bx, text, [this, texts = m->texts] { resetText(texts); }, tr(L"Reset to the game text"));
            y = after;
        }
        // The pages, one below the other: a long text gets more of the height.
        const size_t n = std::min(kPages, m->pages.size());
        int shown = 0;
        for (size_t k = 0; k < n; ++k) shown += shows(k);
        if (!shown) return;
        const int gap = scale(8), room = std::min(height() - scale(16) - y - gap * (shown - 1), scale(190) * shown);
        size_t all = 0;
        for (size_t k = 0; k < n; ++k) all += shows(k) ? m->pages[k].size() + 200 : 0;
        for (size_t k = 0; k < n; ++k) {
            if (!shows(k)) continue;
            const int h = std::max(scale(28), int(double(room) * double(m->pages[k].size() + 200) / double(all)));
            fields_[k].setFrame({x, y, right, y + h});
            y += h + gap;
        }
    }
    void paintChoices(draw::Canvas& c, const stardraft::CampaignMission& m, int x, int y, int right) {
        modChoicesRead(gModCampaign.folder, m.map, gModCampaign.stamp, gModCampaign.rev);
        ModChoicesState& s = gModChoices;
        const auto& all = s.list.choices();
        choiceBar_.setVisible(false);
        int bx = x;
        const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
            const draw::Rect r{bx, y, bx + c.measure(text) + scale(24), y + scale(28)};
            kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hits_.push_back({r, std::move(click), tip});
            bx = r.right + scale(8);
            return r;
        };
        const auto chip = [&](draw::Rect r, const std::wstring& text, std::function<void(draw::Rect)> click, const std::wstring& tip) {
            kitpaint::drawChipFace(c, r, r.contains(mouse_));
            c.text(r, text, kTrigBlue, draw::kCenter | draw::kMiddle | draw::kEllipsis);
            hits_.push_back({r, [click = std::move(click), r] { click(r); }, tip});
        };
        const auto rename = [this](size_t k) {
            return [this, k](draw::Rect r) {
                const std::string was = gModChoices.list.choices()[k].name;
                std::string t = was;
                if (modChoiceAsk(*this, r, tr(L"Name"), t) && t != was)
                    modChoicesChange([&](stardraft::MissionChoices& l, std::string& e) { return l.setName(k, t, e); });
            };
        };
        if (!s.problem.empty()) return c.text({x, y, right, y + scale(28)}, tr(L"Could not read briefing.ini. ") + widen(s.problem), kBad, draw::kMiddle | draw::kEllipsis);
        if (all.empty()) return button(tr(L"Add choices"), [this] { modChoicesStart(), choiceAt_ = 0; }, tr(L"Let the player select a difficulty in the briefing room")), void();
        // The labels, and the choices of each control.
        for (size_t k = 0; k < all.size(); ++k) {
            if (all[k].choice) continue;
            const std::wstring text = widen(all[k].name);
            chip({x, y, std::min(right, x + std::max(scale(60), c.measure(text) + scale(20))), y + scale(24)}, text, rename(k), tr(L"Label in the briefing room"));
            y += scale(32);
        }
        int control = 0;
        for (size_t k = 0; k < all.size(); ++k) {
            if (!all[k].choice) continue;
            const std::wstring text = widen(all[k].name);
            const int w = c.measure(text) + scale(24);
            if (bx > x && (bx + w > right || (control && control != all[k].control))) bx = x, y += scale(34);
            control = all[k].control;
            const draw::Rect r{bx, y, bx + w, y + scale(28)};
            c.text(r, text, kitpaint::drawSegmentFace(c, r, true, true, int(k) == s.selected, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
            hits_.push_back({r, [this, k] { gModChoices.selected = int(k), choiceAt_ = 0; }, L""});
            bx = r.right + scale(4);
        }
        y += scale(44), bx = x;
        if (s.selected < 0 || s.selected >= int(all.size())) return;
        const size_t at = size_t(s.selected);
        button(tr(L"Rename"), [this, rename, at, r = draw::Rect{bx, y, bx + scale(80), y + scale(28)}] { rename(at)(r); }, L"");
        button(tr(L"Duplicate"), [this, at] {
            const auto was = gModChoices.list.choices()[at];
            if (!modChoicesChange([&](stardraft::MissionChoices& l, std::string& e) { return l.add(was.control, was.name + " 2", int(at), e); })) return;
            const auto& now = gModChoices.list.choices();
            for (size_t k = 0; k < now.size(); ++k)
                if (now[k].control == was.control && now[k].choice) gModChoices.selected = int(k);
            choiceAt_ = 0;
        }, tr(L"Add a choice with the same rows"));
        button(tr(L"Delete"), [this, at] { if (modChoicesChange([&](stardraft::MissionChoices& l, std::string& e) { return l.remove(at, e); })) gModChoices.selected = 0, gModChoices.rev = -1, choiceAt_ = 0; }, L"");
        const draw::Rect addAt = {bx, y, bx, y + scale(28)};
        button(tr(L"Add row\x2026"), [this, at, addAt] { modChoiceAddMenu(*this, {addAt.left, addAt.bottom + scale(2)}, at); }, tr(L"Add what this choice gives"));
        y += scale(42);
        // What the choice gives.
        const int rowH = scale(30), n = int(all[at].effects.size()), page = std::max(1, (height() - y - scale(8)) / rowH), barW = scale(stardraft::kit::kScrollBarW);
        choiceAt_ = std::clamp(choiceAt_, 0, std::max(0, n - page));
        if (n > page) choiceBar_.setVisible(true), choiceBar_.setFrame({right - barW, y, right, y + page * rowH}), choiceBar_.setRange(n, page), choiceBar_.setPos(choiceAt_);
        for (int k = choiceAt_; k < std::min(n, choiceAt_ + page); ++k) {
            const draw::Rect row{x, y + (k - choiceAt_) * rowH, right - (n > page ? barW + scale(4) : 0), y + (k - choiceAt_ + 1) * rowH};
            const bool over = row.contains(mouse_);
            kitpaint::drawListRow(c, row, false, over);
            c.fill({row.left, row.bottom - 1, row.right, row.bottom}, kBorder);
            int px = row.left + scale(6);
            for (ModChoicePart& p : modChoiceParts(*this, at, size_t(k))) {
                const int w = c.measure(p.text) + (p.click ? scale(16) : 0), end = std::min(px + w, row.right - scale(34));
                if (end <= px) break;
                if (p.click) chip({px, row.top + scale(3), end, row.bottom - scale(4)}, p.text, std::move(p.click), L"");
                else c.text({px, row.top, end, row.bottom}, p.text, kDim, draw::kMiddle | draw::kEllipsis);
                px = end + scale(6);
            }
            if (!over) continue;
            const draw::Rect b = kitpaint::square({row.right - scale(28), row.top + scale(2), row.right - scale(2), row.bottom - scale(2)});
            kitpaint::drawIconFace(c, b, UiIcon::Close, kitpaint::Tone::Danger, false, b.contains(mouse_));
            hits_.push_back({b, [at, k] { modChoicesChange([&](stardraft::MissionChoices& l, std::string& e) { return l.removeEffect(at, size_t(k), e); }); }, tr(L"Delete row")});
        }
    }
    bool changeList(const std::function<bool(const stardraft::ModFolderFiles&, std::string&)>& f) {
        std::string error;
        const bool ok = f(stardraft::ModFolderFiles(shellState().data, gModCampaign.folder), error);
        modCampaignChanged(stardraft::campaignListFile);
        if (!ok) shellErrorBox(widen(error), tr(L"Could not change the mission list"));
        else setMessage(tr(L"Changed the mission list"));
        return ok;
    }
    void resetText(const std::string& texts) {
        std::string error;
        const bool ok = stardraft::campaignResetTexts(stardraft::ModFolderFiles(shellState().data, gModCampaign.folder), texts, error);
        modCampaignChanged(texts);
        if (!ok) return shellErrorBox(widen(error), tr(L"Could not reset the story text"));
        setMessage(tr(L"Reset the story text"));
    }
};
