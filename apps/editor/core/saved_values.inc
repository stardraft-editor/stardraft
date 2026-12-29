// The saved values of a mod's campaign (stardraft/campaign_values.h; docs/spec/game-mods.md SCR-320) in the triggers of one of its missions: the
// rows "Set <value> to 5" and "<value> is at least 5" of the Classic triggers page. The Campaign page has
// the list of the values (views_mod_values.inc).

#include "stardraft/campaign_values.h"
#include "stardraft/mod_campaign.h"
#include "stardraft/mod_plugins.h"

fs::path savedValuesFile(const fs::path& mod) { return mod / ".stardraft" / stardraft::SavedValues::kFile; }

// The open map's values, when it is a mission of a mod that has some (else none). The file is looked at twice a second.
struct SavedValuesRead {
    fs::path folder;
    std::string text;
    stardraft::SavedValues list;
    std::chrono::steady_clock::time_point looked;
};
SavedValuesRead gSavedRead;
void savedValuesForget() { gSavedRead.looked = {}; }
const stardraft::SavedValues* mapSavedValues() {
    const AppState& s = shellState();
    if (!s.ed || !s.ed->isOpen() || !stardraft::campaignMapPath(s.ed->path())) return nullptr;
    const fs::path folder = tabMod();
    if (folder.empty()) return nullptr;
    SavedValuesRead& r = gSavedRead;
    const auto now = std::chrono::steady_clock::now();
    if (r.folder != folder || r.looked == decltype(r.looked){} || now - r.looked > std::chrono::milliseconds(500)) {
        r.looked = now;
        std::string text, error;
        stardraft::mod_plugins::readText(savedValuesFile(folder), text);
        if (r.folder != folder || r.text != text) {
            r.folder = folder, r.text = text;
            if (!r.list.fromText(text, error)) r.list = {};  // (the Campaign page says why)
        }
    }
    return r.list.made() ? &r.list : nullptr;
}

// The name of a mission's map in the game: the part of its path from the folder "campaign" on (the mod can have it in the folder of a language).
std::string savedMissionName(const fs::path& path) {
    fs::path name;
    for (const fs::path& part : path) {
        std::string s = narrow(part.wstring());
        for (char& c : s) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
        if (s == "campaign") name = part;
        else if (!name.empty()) name /= part;
    }
    std::string out = narrow(name.wstring());
    std::replace(out.begin(), out.end(), '/', '\\');  // (as the lists of the missions have it)
    return out;
}
// A text file of the mod beside the map of a mission: in the folder of a language too, as the pages read it.
bool savedMissionFile(const fs::path& mod, const std::string& name, std::string& text) {
    const stardraft::ModFolderFiles files(shellState().data, mod);
    const std::string place = stardraft::campaignPlace(files, name);
    Bytes b;
    bool own = false;
    std::string error;
    if (!files.has(place) || !files.read(place, b, own, error)) return false;
    return text.assign(b.begin(), b.end()), true;
}
// A choice of the mission sets a saved value: the map must start their script.
bool savedChoiceSets(const fs::path& mod, const std::string& map, const stardraft::SavedValues& v) {
    std::string text, error;
    stardraft::MissionChoices c;
    if (map.empty() || !savedMissionFile(mod, map.substr(0, map.find_last_of('\\') + 1) + "briefing.ini", text) || !c.read(Bytes(text.begin(), text.end()), error)) return false;
    return std::any_of(c.choices().begin(), c.choices().end(), [&](const auto& x) { return std::any_of(x.effects.begin(), x.effects.end(), [&](const auto& e) { return stardraft::savedValueOf(v, e) >= 0; }); });
}
// The settings of mtl ask for a value, in a condition of a unit effect for example: those of the mission, or those of the mod, which count in each one.
bool savedMissionAsks(const fs::path& mod, const std::string& map, const stardraft::SavedValues& v) {
    std::string text;
    return !map.empty() && savedMissionFile(mod, stardraft::mod_plugins::missionSettingsName(map), text) && !stardraft::savedMtlValues(v, text).empty();
}
bool savedModAsks(const fs::path& mod, const stardraft::SavedValues& v) {
    const stardraft::ModFolderFiles files(shellState().data, mod);
    Bytes b;
    bool own = false;
    std::string error;
    return files.has("samase\\mtl.ini") && files.read("samase\\mtl.ini", b, own, error) && !stardraft::savedMtlValues(v, std::string(b.begin(), b.end())).empty();
}
// Something other than a trigger needs the values in this mission: its map must start their script.
bool savedAlways(const fs::path& mod, const std::string& map, const stardraft::SavedValues& v) { return savedChoiceSets(mod, map, v) || savedMissionAsks(mod, map, v) || savedModAsks(mod, v); }
// A map's triggers as they must be for the values: 0 they are, 1 `to` (and its strings), -1 `error`.
int savedTriggersFresh(const ClassicTriggers& now, StringTable& strings, const stardraft::SavedValues& v, const std::vector<int>& computers, bool always, ClassicTriggers& to, std::string& error) {
    const ClassicTriggers rows = classicCollapseBatches(now, strings);
    ClassicTriggers out;
    if (!stardraft::savedExpand(rows, v, computers, always || stardraft::savedStarts(rows, v), out, error)) return -1;
    if (out.triggers == rows.triggers) return 0;
    if (!classicCanExpand(out)) return error = "A long trigger needs a switch that no trigger uses.", -1;
    return to = classicExpandBatches(out, strings), 1;
}

// Why a map with these triggers cannot start the script (empty: it can, or it has none).
std::string savedNoComputer(const ClassicTriggers& map, const stardraft::SavedValues& v, const std::vector<int>& computers) {
    return computers.empty() && !v.values.empty() && stardraft::savedStarts(map, v) ? "Saved values need a computer player with a unit on the map" : "";
}

ClassicTriggers savedMapCollapse(ClassicTriggers in) {
    if (const auto* v = mapSavedValues()) return stardraft::savedCollapse(in, *v);
    return in;
}
bool savedMapExpand(ClassicTriggers in, const Editor& ed, ClassicTriggers& out, std::string& error) {
    const auto* v = mapSavedValues();
    if (!v) return out = std::move(in), true;
    Chk slots;  // (as the save writes them)
    slots.set("OWNR", ed.gameSlots());
    return stardraft::savedExpand(in, *v, stardraft::savedComputers(slots), stardraft::savedStarts(ed.classicTriggers(), *v) || savedAlways(tabMod(), savedMissionName(ed.path()), *v), out, error);
}
// Before a mission is saved: the start of the script is for the computer players of now, and rows of a text or of another map get their parts.
void savedMapFresh(Editor& ed) {
    const auto* v = mapSavedValues();
    if (!v) return;
    Chk slots;
    slots.set("OWNR", ed.gameSlots());
    StringTable strings = ed.strings();
    ClassicTriggers to;
    std::string error;
    const int r = savedTriggersFresh(ed.classicTriggers(), strings, *v, stardraft::savedComputers(slots), savedAlways(tabMod(), savedMissionName(ed.path()), *v), to, error);
    if (r > 0) ed.setClassicTriggers(to, &strings);
    if (r < 0) shellErrorBox(trMessage(error), tr(L"The saved values do not work in this map"));
}
// What a trigger of the map does with a count of the saved values, a line for each.
std::wstring savedClashText(const std::vector<ClassicTrigger>& t, const stardraft::SavedValues& v) {
    std::wstring s;
    for (const auto& c : stardraft::savedClashes(t, v))
        s += std::wstring(L"\r\n") + tr(L"Trigger ") + std::to_wstring(c.trigger + 1) + L": " + (c.value < 0 ? tr(L"Saved values") : widen(v.values[size_t(c.value)].name));
    return s;
}
// The animation scripts of the mod that set a count of the values: "scripts\\iscript.txt line 12, MarineInit: Easy mode".
std::vector<std::wstring> savedIscriptClashes(const fs::path& mod, const stardraft::SavedValues& v) {
    const stardraft::ModFolderFiles files(shellState().data, mod);
    std::vector<std::wstring> out;
    Bytes b;
    bool own = false;
    std::string error;
    if (!files.has("scripts\\iscript.txt") || !files.read("scripts\\iscript.txt", b, own, error)) return out;
    for (const auto& c : stardraft::savedClashes(stardraft::iscriptCounts(std::string(b.begin(), b.end())), v)) {
        const int k = v.byUnit(c.unit);
        out.push_back(L"scripts\\iscript.txt" + std::wstring(tr(L" line ")) + std::to_wstring(c.line) + (c.script.empty() ? L"" : L", " + widen(c.script)) + L": " + (k < 0 ? tr(L"Saved values") : widen(v.values[size_t(k)].name)));
    }
    return out;
}
std::wstring savedMapClashes() {
    const auto* v = mapSavedValues();
    if (!v) return {};
    std::wstring s = savedClashText(savedMapCollapse(shellState().ed->classicTriggers()).triggers, *v);
    for (const std::wstring& t : savedIscriptClashes(tabMod(), *v)) s += L"\r\n" + t;
    return s;
}
// Why the values cannot work in the open map, for Check map (empty: they do, or the next save puts in what they need).
std::wstring savedMapProblem() {
    const auto* v = mapSavedValues();
    if (!v) return {};
    const Editor& ed = *shellState().ed;
    Chk slots;
    slots.set("OWNR", ed.gameSlots());
    StringTable strings = ed.strings();
    ClassicTriggers to;
    std::string error;
    const auto computers = stardraft::savedComputers(slots);
    const int r = savedTriggersFresh(ed.classicTriggers(), strings, *v, computers, savedAlways(tabMod(), savedMissionName(ed.path()), *v), to, error);
    if (r >= 0) error = savedNoComputer(r ? to : ed.classicTriggers(), *v, computers);
    return error.empty() ? std::wstring() : trMessage(error);
}

// --- The rows -----------------------------------------------------------------------------------------------------------
// The chips: the value, what is done or compared, the number, and on or off.

// A translated sentence with its chips: {1} is kSavedChip, and so on.
std::vector<SavedPart> savedSentence(const std::wstring& text, const std::vector<std::wstring>& chips) {
    std::vector<SavedPart> out;
    size_t from = 0;
    for (size_t at; (at = text.find(L'{', from)) != std::wstring::npos && at + 2 < text.size(); from = at + 3) {
        const size_t k = size_t(text[at + 1] - L'1');
        if (at > from) out.push_back({text.substr(from, at - from), -1});
        if (k < chips.size()) out.push_back({chips[k], kSavedChip + int(k)});
    }
    if (from < text.size()) out.push_back({text.substr(from), -1});
    return out;
}
std::wstring savedCompareText(uint8_t comparison) { return comparison == 0 ? tr(L"at least") : comparison == 1 ? tr(L"at most") : tr(L"exactly"); }
// An on/off value: 1 on, 0 off, -1 a row that another program wrote.
int savedOn(const ClassicCondition& c) { return c.comparison != 1 && c.amount == 1 ? 1 : c.comparison != 0 && c.amount == 0 ? 0 : -1; }
int savedOn(const ClassicAction& a) { return a.modifier == 7 && a.number <= 1 ? int(a.number) : -1; }

std::vector<SavedPart> savedRowParts(const ClassicCondition& c) {
    const auto* v = mapSavedValues();
    const int k = v ? stardraft::savedValueOf(*v, c) : -1;
    if (k < 0) return {};
    const auto& s = v->values[size_t(k)];
    if (const int on = savedOn(c); s.onOff && on >= 0) return savedSentence(tr(L"{1} is {4}."), {widen(s.name), L"", L"", on ? tr(L"on") : tr(L"off")});
    return savedSentence(tr(L"{1} is {2} {3}."), {widen(s.name), savedCompareText(c.comparison), std::to_wstring(c.amount)});
}
// An amount (SCR-390). The player, the unit and the location are the values of Create unit, in whose fields the row is: their chips have the numbers
// of its parameters and no text yet (the caller has the names).
std::vector<SavedPart> savedAmountParts(const stardraft::SavedValues& v, const ClassicAction& a) {
    using K = stardraft::SavedAmount;
    const int k = stardraft::savedAmountValue(v, a);
    if (k < 0) return {};
    const K kind = stardraft::savedAmountOf(a);
    const wchar_t* text = kind == K::TakeOre || kind == K::TakeGas ? tr(L"Set {1} to the {5} of {6}.")
                          : kind == K::TakeUnits                    ? tr(L"Set {1} to the number of {7} of {6} at {8}, up to 100.")
                          : kind == K::CreateUnits                  ? tr(L"Create {1} {7} at {8} for {6}, up to 255.")
                                                                    : tr(L"Add {1} to the {5} of {6}.");
    std::vector<SavedPart> out = savedSentence(text, {widen(v.values[size_t(k)].name), L"", L"", L"", kind == K::TakeGas || kind == K::GiveGas ? tr(L"gas") : tr(L"minerals"), L"", L"", L""});
    const ClassicDef* def = classicActionDef(a.type);
    for (SavedPart& p : out) {
        const ClassicField f = p.chip == kSavedChip + 5 ? ClassicField::Player : p.chip == kSavedChip + 6 ? ClassicField::Unit : ClassicField::Location;
        if (p.chip < kSavedChip + 5) continue;
        p.chip = -1;
        for (size_t i = 0; def && i < def->params.size(); ++i)
            if (def->params[i].field == f) p.chip = int(i);
    }
    return out;
}
std::vector<SavedPart> savedRowParts(const ClassicAction& a) {
    const auto* v = mapSavedValues();
    if (v && stardraft::savedAmountOf(a) != stardraft::SavedAmount::None) return savedAmountParts(*v, a);
    const int k = v ? stardraft::savedValueOf(*v, a) : -1;
    if (k < 0) return {};
    const auto& s = v->values[size_t(k)];
    if (const int on = savedOn(a); s.onOff && on >= 0) return savedSentence(tr(L"Set {1} to {4}."), {widen(s.name), L"", L"", on ? tr(L"on") : tr(L"off")});
    return savedSentence(a.modifier == 7 ? tr(L"{2} {1} to {3}.") : a.modifier == 8 ? tr(L"{2} {3} to {1}.") : tr(L"{2} {3} from {1}."),
                         {widen(s.name), a.modifier == 7 ? tr(L"Set") : a.modifier == 8 ? tr(L"Add") : tr(L"Subtract"), std::to_wstring(a.number)});
}
// The selected row is a saved value's (the page's editor has no fields for it: its sentence has them).
bool savedRow(const CtModel& m, const ClassicCondition* c, const ClassicAction* a) {
    const auto* v = mapSavedValues();
    return v && (c ? stardraft::savedValueOf(*v, *c) : a ? std::max(stardraft::savedValueOf(*v, *a), stardraft::savedAmountValue(*v, *a)) : -1) >= 0;
}

// A chip was clicked (`dir` 0), or the wheel turned over it (1: the next value, -1: the one before).
void savedChip(CtPageHost& h, int chip, int dir, const draw::View* from, draw::Rect r) {
    CtModel& m = h.model();
    ClassicCondition* c = ctModelCondition(m);
    ClassicAction* a = ctModelAction(m);
    const auto* list = mapSavedValues();
    const stardraft::SavedValues all = list ? *list : stardraft::SavedValues{}, *v = list ? &all : nullptr;  // (a copy: the file can change while a list is open)
    using K = stardraft::SavedAmount;
    const K amount = a ? stardraft::savedAmountOf(*a) : K::None;
    const int now = !v ? -1 : amount != K::None ? stardraft::savedAmountValue(*v, *a) : c ? stardraft::savedValueOf(*v, *c) : a ? stardraft::savedValueOf(*v, *a) : -1;
    if (now < 0) return;
    const auto choose = [&](const std::wstring& title, const std::vector<std::wstring>& names, int current) {  // (-1: no change)
        if (dir) return std::clamp(current + dir, 0, int(names.size()) - 1);
        std::vector<ListPickItem> items;
        for (size_t k = 0; k < names.size(); ++k) items.push_back({names[k], L"", std::to_string(k)});
        std::string picked;
        return from && h.pickOne(title, std::move(items), std::to_string(current), *from, {r.left, r.bottom + scale(2)}, picked) && !picked.empty() ? std::atoi(picked.c_str()) : -1;
    };
    if (amount != K::None && chip == kSavedChip) {
        std::vector<std::wstring> names;  // (an amount is of a number, not of an on/off value)
        std::vector<int> units;
        int at = -1;
        for (const auto& s : v->values)
            if (!s.onOff || s.unit == a->modifier) at = s.unit == a->modifier ? int(names.size()) : at, names.push_back(widen(s.name)), units.push_back(s.unit);
        const int k = choose(tr(L"Search saved values"), names, at);
        if (k < 0 || k == at) return;
        a->modifier = uint8_t(units[size_t(k)]);
    } else if (amount != K::None) {
        if (chip != kSavedChip + 4) return;
        const bool gas = amount == K::TakeGas || amount == K::GiveGas;
        const int k = choose(tr(L"Resource"), {tr(L"minerals"), tr(L"gas")}, gas);
        if (k < 0 || (k == 1) == gas) return;
        stardraft::savedSetAmount(*a, stardraft::savedTakes(amount) ? (k ? K::TakeGas : K::TakeOre) : (k ? K::GiveGas : K::GiveOre));
    } else if (chip == kSavedChip) {
        std::vector<std::wstring> names;
        for (const auto& s : v->values) names.push_back(widen(s.name));
        const int k = choose(tr(L"Search saved values"), names, now);
        if (k < 0 || k == now) return;
        const auto& to = v->values[size_t(k)];
        const bool other = to.onOff != v->values[size_t(now)].onOff;
        if (c) c->unit = uint16_t(to.unit);
        else a->unit = uint16_t(to.unit);
        if (other && c) c->comparison = 0, c->amount = 1;
        if (other && a) a->modifier = 7, a->number = 1;
    } else if (chip == kSavedChip + 1 && c) {
        static const uint8_t kAll[] = {0, 1, 10};
        const int k = choose(tr(L"Comparison"), {tr(L"at least"), tr(L"at most"), tr(L"exactly")}, c->comparison == 10 ? 2 : c->comparison);
        if (k < 0 || kAll[k] == c->comparison) return;
        c->comparison = kAll[k];
    } else if (chip == kSavedChip + 1) {
        const int k = choose(tr(L"Change"), {tr(L"Set"), tr(L"Add"), tr(L"Subtract")}, a->modifier - 7);
        if (k < 0 || k + 7 == a->modifier) return;
        a->modifier = uint8_t(k + 7);
    } else if (chip == kSavedChip + 2) {
        const uint32_t was = c ? c->amount : a->number;
        long long to = (long long)was - dir;  // (up: one more)
        std::wstring text;
        if (!dir && !h.editNumber(widen(v->values[size_t(now)].name), tr(L"Number"), std::to_wstring(was), text)) return;
        if (!dir) to = (long long)std::min<unsigned long long>(std::wcstoull(text.c_str(), nullptr, 10), stardraft::SavedValues::kMost);
        to = std::clamp<long long>(to, 0, stardraft::SavedValues::kMost);
        if (uint32_t(to) == was) return;
        (c ? c->amount : a->number) = uint32_t(to);
    } else if (chip == kSavedChip + 3) {
        const int was = c ? savedOn(*c) : savedOn(*a), k = choose(widen(v->values[size_t(now)].name), {tr(L"on"), tr(L"off")}, was == 1 ? 0 : 1);
        if (k < 0 || (k == 0) == (was == 1)) return;
        if (c) c->comparison = k == 0 ? 0 : 10, c->amount = k == 0;
        else a->modifier = 7, a->number = k == 0;
    } else {
        return;
    }
    h.changed();
    h.buildEditor();
}
void savedChipClick(CtPageHost& h, int chip, const draw::View& from, draw::Rect r) { savedChip(h, chip, 0, &from, r); }
void savedChipStep(CtPageHost& h, int chip, int dir) { savedChip(h, chip, dir, nullptr, {}); }

// The rows that Add condition and Add action offer first in a mission.
std::vector<ListPickItem> savedAddItems(int kind) {
    std::vector<ListPickItem> items;
    const auto* v = mapSavedValues();
    const auto item = [&](std::wstring label, size_t k, const char* add) {
        if (const size_t at = label.find(L"{1}"); at != std::wstring::npos) label.replace(at, 3, widen(v->values[k].name));
        items.push_back({label, tr(L"Saved values"), "saved:" + std::to_string(k) + add});
    };
    for (size_t k = 0; v && k < v->values.size(); ++k) {
        item(kind ? tr(L"Set {1}") : L"{1}", k, "");
        if (!kind || v->values[k].onOff) continue;
        item(tr(L"Add to {1}"), k, "+");
        item(tr(L"Set {1} to resources"), k, "r"), item(tr(L"Set {1} to unit count"), k, "u");
        item(tr(L"Add {1} to resources"), k, "g"), item(tr(L"Create {1} units"), k, "c");
    }
    return items;
}
void savedAdd(CtPageHost& h, int kind, const std::string& picked) {
    const auto* v = mapSavedValues();
    const size_t k = size_t(std::atoi(picked.c_str()));
    if (!v || k >= v->values.size()) return;
    const stardraft::SavedValue s = v->values[k];
    const ClassicCondition c = stardraft::savedCondition(s, 0, 1);
    using K = stardraft::SavedAmount;
    const char what = picked.empty() ? ' ' : picked.back();
    const K amount = what == 'r' ? K::TakeOre : what == 'u' ? K::TakeUnits : what == 'g' ? K::GiveOre : what == 'c' ? K::CreateUnits : K::None;
    const ClassicAction a = amount != K::None ? stardraft::savedAmountAction(s, amount) : stardraft::savedAction(s, what == '+' ? 8 : 7, 1);
    if (!ctAddEntry(h, kind, kind ? a.type : c.type)) return;
    if (ClassicCondition* to = ctModelCondition(h.model())) *to = c;
    else if (ClassicAction* at = ctModelAction(h.model())) at->player = a.player, at->unit = a.unit, at->modifier = a.modifier, at->number = a.number, at->location = a.location, at->time = a.time;
    h.changed();
    h.buildEditor();
}
