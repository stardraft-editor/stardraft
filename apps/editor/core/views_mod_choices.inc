// The choices of a mission in its briefing room (stardraft/mission_choices.h), a part of the Campaign page (views_mod_campaign.inc):
// the choices beside each other, and what the selected one gives, a row each. Each change goes into the mod's file at once.

#include "stardraft/mission_choices.h"
#include "stardraft/ui_screen.h"

struct ModChoicesState {
    fs::path folder;
    std::string map, stamp, name, problem;  // the mission's map, the mod's files when it was read, and the file's name in the mod
    int rev = -1;
    bool there = false;
    Bytes file;
    stardraft::MissionChoices list;
    int selected = 0;  // in list.choices()
};
ModChoicesState gModChoices;
void modCampaignChanged(const std::string& name);

std::string modChoicesFile(const stardraft::ModFolderFiles& files, const std::string& map) {
    const size_t at = map.find_last_of('\\');
    return stardraft::campaignPlace(files, map.substr(0, at == std::string::npos ? 0 : at + 1) + "briefing.ini");
}
void modChoicesRead(const fs::path& folder, const std::string& map, const std::string& stamp, int rev) {
    ModChoicesState& s = gModChoices;
    if (s.folder == folder && s.map == map && s.stamp == stamp && s.rev == rev) return;
    if (s.folder != folder || s.map != map) s.selected = 0;
    s.folder = folder, s.map = map, s.stamp = stamp, s.rev = rev;
    const stardraft::ModFolderFiles files(shellState().data, folder);
    s.name = modChoicesFile(files, map), s.problem.clear(), s.file.clear(), s.list = {};
    s.there = files.has(s.name);
    bool mod = false;
    std::string error;
    if (s.there && (!files.read(s.name, s.file, mod, error) || !s.list.read(s.file, error))) s.problem = error;
    const auto& c = s.list.choices();
    if (s.selected >= int(c.size()) || (s.selected >= 0 && !c[size_t(s.selected)].choice)) {
        const auto first = std::find_if(c.begin(), c.end(), [](const auto& x) { return x.choice != 0; });
        s.selected = first == c.end() ? -1 : int(first - c.begin());
    }
}
// The briefing rooms of the mod get the two controls that show the choices, where they are not there yet.
bool modChoicesControls(const stardraft::ModFolderFiles& files, std::string& error) {
    using namespace stardraft;
    for (const char* name : {"rez\\glurdyt.ui.json", "rez\\glurdyp.ui.json", "rez\\glurdyz.ui.json"}) {
        Bytes b, made;
        bool mod = false;
        UiScreen screen;
        UiScreenFile file;
        if (!campaignRead(shellState().data, files, name, b, mod, error) || !file.read(b, screen, error)) return false;
        const UiScreen was = screen;
        const auto has = [&](int id) { return std::any_of(screen.controls.begin(), screen.controls.end(), [&](const UiControl& c) { return c.id == id; }); };
        const auto put = [&](UiKind kind, UiRect r, int id) {
            const int key = uiAdd(screen, kind, r, error);
            return key && uiSetId(screen, key, id, error) && uiSetFlag(screen, key, "RC_SMALLTEXT", true, error);
        };
        if (!has(MissionChoices::kLabel)) {
            if (!put(UiKind::TextLeft, {468, 216, 152, 16}, MissionChoices::kLabel) || !uiSetVisible(screen, screen.lastKey, false, error)) return false;
        }
        if (!has(MissionChoices::kChoice) && !put(UiKind::DropDown, {468, 232, 152, 20}, MissionChoices::kChoice)) return false;
        if (screen == was) continue;
        if (!file.write(screen, made, error) || !files.write(campaignPlace(files, name), made, error)) return false;
    }
    return true;
}
// `f` changes the choices; then the file is written. A file that another program changed since stays as it is.
bool modChoicesChange(const std::function<bool(stardraft::MissionChoices&, std::string&)>& f) {
    ModChoicesState& s = gModChoices;
    const stardraft::ModFolderFiles files(shellState().data, s.folder);
    std::string error;
    stardraft::MissionChoices next = s.list;
    Bytes now;
    bool mod = false, ok = f(next, error);
    if (ok && s.there && (!files.read(s.name, now, mod, error) || now != s.file)) ok = false, error = error.empty() ? "Another program changed the file." : error;
    ok = ok && files.write(s.name, next.bytes(), error);
    if (ok) s.list = std::move(next), s.file = s.list.bytes(), s.there = true;
    modCampaignChanged(s.name);
    if (!ok) shellErrorBox(widen(error), tr(L"Could not change the choices"));
    else setMessage(tr(L"Changed the choices of the mission"));
    return ok;
}
bool modChoicesStart() {
    ModChoicesState& s = gModChoices;
    const stardraft::ModFolderFiles files(shellState().data, s.folder);
    std::string error;
    if (!modChoicesControls(files, error)) return shellErrorBox(widen(error), tr(L"Could not add the choices")), false;
    // (a file without choices can have comments and other sections: they stay before the new ones)
    Bytes b = s.file;
    if (!b.empty() && b.back() != '\n') b.push_back('\r'), b.push_back('\n');
    const Bytes add = stardraft::MissionChoices::start("Difficulty:", {"Easy", "Normal", "Hard"}, 214, 6);
    b.insert(b.end(), add.begin(), add.end());
    return modChoicesChange([b](stardraft::MissionChoices& c, std::string& e) { return c.read(b, e); });
}

// A row of the selected choice: words, and values that a click changes.
struct ModChoicePart {
    std::wstring text;
    std::function<void(draw::Rect)> click;  // none: a word
};
std::wstring modChoicePlayers(const std::vector<int>& p) {
    std::vector<int> v = p;
    std::sort(v.begin(), v.end());
    std::wstring t;
    for (size_t i = 0; i < v.size();) {  // 1-4, 6
        size_t e = i;
        while (e + 1 < v.size() && v[e + 1] == v[e] + 1) ++e;
        t += (i ? L", " : L"") + std::to_wstring(v[i]) + (e > i ? L"-" + std::to_wstring(v[e]) : std::wstring());
        i = e + 1;
    }
    return (v.size() == 1 ? tr(L"Player ") : tr(L"Players ")) + t;
}
// "1-4, 6" as players; false: not valid.
bool modChoicePlayersOf(const std::string& t, std::vector<int>& out) {
    out.clear();
    int from = -1, n = -1;
    bool ended = false;  // a space after the number
    const auto end = [&] {
        if (n < 1 || n > 12 || from > n) return false;
        for (int p = from > 0 ? from : n; p <= n; ++p)
            if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
        return from = n = -1, ended = false, true;
    };
    for (char c : t) {
        if (c >= '0' && c <= '9' && ended) return false;
        if (c >= '0' && c <= '9') n = std::max(n, 0) * 10 + (c - '0');
        else if (c == '-' && from < 0 && n > 0) from = n, n = -1, ended = false;
        else if (c == ',') { if (!end()) return false; }
        else if (c != ' ' && c != '\n') return false;
        else ended = n >= 0;
        if (n > 99) return false;
    }
    std::sort(out.begin(), out.end());
    return end();
}
bool modChoiceAsk(draw::View& v, draw::Rect at, const std::wstring& title, std::string& text) {
    ValuePopSpec spec;
    spec.type = "Text", spec.title = title, spec.initial = text;
    const Bytes before = gModChoices.file;
    if (!shellEditValue(v, at, spec, text) || gModChoices.file != before) return false;  // (the file can change while the box is open)
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.pop_back();
    while (!text.empty() && text.front() == ' ') text.erase(0, 1);
    return true;
}
std::vector<ModChoicePart> modChoiceParts(draw::View& v, size_t choice, size_t effect) {
    using E = stardraft::ChoiceEffect;
    using K = E::Kind;
    const E& e = gModChoices.list.choices()[choice].effects[effect];
    std::vector<ModChoicePart> out;
    const auto put = [choice, effect](const E& to) { modChoicesChange([&](stardraft::MissionChoices& c, std::string& err) { return c.setEffect(choice, effect, to, err); }); };
    const auto word = [&](const std::wstring& t) { out.push_back({t, nullptr}); };
    const auto entry = [&](const char* dat) {
        out.push_back({argName(dat, e.id), [&v, e, put, dat](draw::Rect r) {
            std::string picked;
            ListPickView list(tr(dat == std::string("units") ? L"Unit" : dat == std::string("upgrades") ? L"Upgrade" : L"Technology"), entryItems(dat), std::to_string(e.id));
            const draw::Point o = v.origin();
            const Bytes before = gModChoices.file;
            if (!runListPick(list, {o.x + r.left, o.y + r.bottom + scale(2)}) || gModChoices.file != before) return;
            E to = e;
            to.id = std::stoi(list.result());
            put(to);
        }});
    };
    const auto number = [&](int E::*field, const std::wstring& title, int most) {
        out.push_back({std::to_wstring(e.*field), [&v, e, put, field, title, most](draw::Rect r) {
            std::string t = std::to_string(e.*field);
            if (!modChoiceAsk(v, r, title, t)) return;
            if (t.empty() || t.size() > 6 || t.find_first_not_of("0123456789") != std::string::npos || std::stoi(t) > most) return setMessage(tr(L"Type a number from 0 to ") + std::to_wstring(most));
            E to = e;
            to.*field = std::stoi(t);
            put(to);
        }});
    };
    const auto players = [&] {
        const bool one = e.kind == K::Deaths || e.kind == K::Spawn;
        out.push_back({modChoicePlayers(e.players), [&v, e, put, one](draw::Rect r) {
            std::string t;
            for (int p : e.players) t += (t.empty() ? "" : ", ") + std::to_string(p);
            if (!modChoiceAsk(v, r, one ? tr(L"Player") : tr(L"Players"), t)) return;
            E to = e;
            if (!modChoicePlayersOf(t, to.players) || (one && to.players.size() != 1)) return setMessage(one ? tr(L"Type one player, 1 to 12") : tr(L"Type players, for example 1, 3, 5"));
            put(to);
        }});
    };
    const auto flip = [&](int E::*field, const std::wstring& yes, const std::wstring& no) {
        out.push_back({e.*field ? yes : no, [e, put, field](draw::Rect) {
            E to = e;
            to.*field = !(e.*field);
            put(to);
        }});
    };
    switch (e.kind) {
    case K::Deaths: word(tr(L"Deaths of")), entry("units"), word(tr(L"of")), players(), word(L"="), number(&E::value, tr(L"Deaths"), 999999); break;
    case K::Spawn: word(tr(L"Create")), entry("units"), word(tr(L"at")), number(&E::x, L"X", 8191), word(L","), number(&E::y, L"Y", 8191), word(tr(L"for")), players(); break;
    case K::Upgrade: entry("upgrades"), word(tr(L"at level")), number(&E::value, tr(L"Level at start"), 255), word(tr(L"of")), number(&E::most, tr(L"Highest level"), 255), word(tr(L"for")), players(); break;
    case K::Tech: entry("techdata"), flip(&E::value, tr(L"researched"), tr(L"not researched")), flip(&E::most, tr(L"available"), tr(L"not available")), word(tr(L"for")), players(); break;
    case K::Unit: entry("units"), flip(&E::value, tr(L"available"), tr(L"not available")), word(tr(L"for")), players(); break;
    default: word(widen(e.text));
    }
    return out;
}
void modFilesMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick);
void modChoiceAddMenu(draw::View& v, draw::Point at, size_t choice) {
    static const wchar_t* const kNames[] = {L"Create unit", L"Upgrade level", L"Technology", L"Unit availability", L"Death count"};
    MenuModel m;
    for (int i = 0; i < 5; ++i) {
        MenuItem it;
        it.id = i + 1, it.label = kNames[i];
        m.push_back(std::move(it));
    }
    modFilesMenu(v, at, m, [choice](int pick) {
        using K = stardraft::ChoiceEffect::Kind;
        static const K kKinds[] = {K::Spawn, K::Upgrade, K::Tech, K::Unit, K::Deaths};
        if (pick < 1 || pick > 5) return;
        stardraft::ChoiceEffect e;
        e.kind = kKinds[pick - 1], e.players = {1};
        if (e.kind == K::Upgrade) e.most = 1;
        if (e.kind == K::Deaths) e.id = 214, e.players = {6}, e.value = 1;
        modChoicesChange([&](stardraft::MissionChoices& c, std::string& err) { return c.addEffect(choice, e, err); });
    });
}
