// The commands of the plugin aice as steps of the IScript tab (docs/spec/game-mods.md, SCR-310 to SCR-318): each value of the
// line in a cell of its own. A change replaces the characters of its value alone (stardraft/iscript.h: withPluginPart).
// Included by sdl_data_scripts.inc, before the table.

namespace scriptsview {

namespace mp = stardraft::mod_plugins;
namespace is = stardraft::iscript;
using modset::Is;
using Expression = mp::ExprPart;
using ExprKind = mp::ExprPart::Kind;

// --- Names ---

// The values of a unit, a bullet and the game that modset's words (views_mod_words.inc) do not have, or have with another name.
struct Place {
    const char* id;  // after "unit.", or whole
    const wchar_t *name, *section;
    Is is = Is::Number;
    std::vector<Is> args{};
};
const std::vector<Place>& places() {
    static const std::vector<Place> all = {
        {"flingy.position_x", L"X position", L"Position and movement"},
        {"flingy.position_y", L"Y position", L"Position and movement"},
        {"flingy.speed", L"Current speed", L"Position and movement"},
        {"flingy.top_speed", L"Top speed", L"Position and movement"},
        {"flingy.acceleration", L"Acceleration", L"Position and movement"},
        {"flingy.turn_speed", L"Turn speed", L"Position and movement"},
        {"flingy.facing_direction_deg", L"Direction", L"Position and movement"},
        {"flingy.movement_direction_deg", L"Movement direction", L"Position and movement"},
        {"flingy.target_direction_deg", L"Target direction", L"Position and movement"},
        {"flingy.move_target_x", L"X of move target", L"Position and movement"},
        {"flingy.move_target_y", L"Y of move target", L"Position and movement"},
        {"flingy.movement_flags", L"Movement flags", L"Position and movement"},
        {"flingy.player", L"Owner", L"Position and movement", Is::Player},
        {"max_hitpoints", L"Maximum hit points", L"Health", Is::Points},
        {"max_shields", L"Maximum shields", L"Health", Is::Points},
        {"max_energy", L"Maximum energy", L"Health", Is::Points},
        {"mineral_cost", L"Mineral cost", L"Production and resources"},
        {"gas_cost", L"Gas cost", L"Production and resources"},
        {"supply_cost", L"Supply cost", L"Production and resources"},
        {"resources", L"Resources", L"Unit values"},
        {"mine_amount", L"Spider Mines", L"Unit values"},
        {"rank_increase", L"Rank", L"Unit values"},
        {"loaded_count", L"Loaded units", L"Production and resources"},
        {"hangar_count_inside", L"Fighters inside", L"Unit values"},
        {"hangar_count_outside", L"Fighters outside", L"Unit values"},
        {"parasite_players", L"Parasite flags", L"Unit values"},
        {"cloak_count", L"Cloak count", L"Spell effects"},
        {"last_attacking_player", L"Last attacking player", L"Unit values", Is::Player},
        {"order_state", L"Order state", L"Orders"},
        {"order_target_x", L"X of order target", L"Unit values"},
        {"order_target_y", L"Y of order target", L"Unit values"},
        {"secondary_order", L"Secondary order", L"Unit values", Is::Order},
        {"rally_x", L"X of rally point", L"Unit values"},
        {"rally_y", L"Y of rally point", L"Unit values"},
        {"buttons", L"Button set", L"Unit values"},
        {"flags", L"Unit flags", L"State"},
        {"pathing_flags", L"Pathing flags", L"State"},
        {"current_upgrade", L"Upgrade in progress", L"Production and resources", Is::Upgrade},
        {"current_tech", L"Technology in progress", L"Production and resources", Is::Tech},
        {"order_timer", L"Order timer", L"Orders"},
        {"plague_timer", L"Plague timer", L"Timers"},
        {"spell_update_timer", L"Spell effects timer", L"Spell effects"},
        {"remaining_build_time", L"Remaining build time", L"Timers"},
        {"remaining_research_time", L"Remaining research time", L"Production and resources"},
        {"image.frame", L"Main frame", L"Image"},
        {"image.displayed_frame", L"Displayed frame", L"Image"},
        {"image.drawfunc", L"Draw function", L"Image"},
        {"image.drawfunc_param", L"Draw function value", L"Image"},
        {"image.flags", L"Image flags", L"Image"},
        {"bullet.weapon_id", L"Weapon of bullet", L"Bullet", Is::Weapon},
        {"bullet.death_timer", L"Death timer of bullet", L"Bullet"},
        {"bullet.state", L"State of bullet", L"Bullet"},
        {"bullet.bounces_remaining", L"Remaining bounces", L"Bullet"},
        {"bullet.order_target_x", L"X of bullet target", L"Bullet"},
        {"bullet.order_target_y", L"Y of bullet target", L"Bullet"},
        {"bullet.flags", L"Bullet flags", L"Bullet"},
        {"game.minerals", L"Minerals of player", L"Player", Is::Number, {Is::Player}},
        {"game.gas", L"Gas of player", L"Player", Is::Number, {Is::Player}},
        {"game.deaths", L"Deaths", L"Player", Is::Number, {Is::Player, Is::Unit}},
        {"game.kills", L"Kills of player", L"Player", Is::Number, {Is::Player, Is::Unit}},
        {"game.upgrade_level", L"Upgrade level", L"Player", Is::Number, {Is::Player, Is::Upgrade}},
        {"game.upgrade_limit", L"Maximum upgrade level", L"Player", Is::Number, {Is::Player, Is::Upgrade}},
        {"game.tech_level", L"Technology", L"Player", Is::Number, {Is::Player, Is::Tech}},
        {"game.tech_availability", L"Technology availability", L"Player", Is::Number, {Is::Player, Is::Tech}},
        {"game.unit_availability", L"Unit availability", L"Player", Is::Number, {Is::Player, Is::Unit}},
        {"game.alliance", L"Alliance", L"Player", Is::Number, {Is::Player, Is::Player}},
        {"game.shared_vision", L"Shared vision", L"Player", Is::Number, {Is::Player, Is::Player}},
        {"game.player_type", L"Player type", L"Player", Is::Number, {Is::Player}},
        {"game.player_race", L"Player race", L"Player", Is::Number, {Is::Player}},
        {"game.player_color_choice", L"Player color", L"Player", Is::Number, {Is::Player}},
        {"game.custom_score", L"Custom score", L"Player", Is::Number, {Is::Player}},
    };
    return all;
}
// The field of a unit in the triggers that is the same value: it has its name and its group.
struct Field {
    std::wstring name, section;
};
const std::map<std::string, std::string>& unitProperties() {
    static const std::map<std::string, std::string> all = {
        {"hitpoints", "hp"}, {"shields", "shield"}, {"energy", "energy"}, {"kills", "killCount"}, {"unit_id", "unitType"}, {"order", "order"}, {"player", "owner"}, {"flingy.player", "owner"},
        {"ground_cooldown", "groundWeaponCooldown"}, {"air_cooldown", "airWeaponCooldown"}, {"spell_cooldown", "spellCooldown"}, {"matrix_hitpoints", "defensiveMatrixHp"}, {"matrix_timer", "defensiveMatrixTimer"},
        {"stim_timer", "stimTimer"}, {"ensnare_timer", "ensnareTimer"}, {"lockdown_timer", "lockdownTimer"}, {"irradiate_timer", "irradiateTimer"}, {"stasis_timer", "stasisTimer"}, {"plague_timer", "plagueTimer"},
        {"maelstrom_timer", "maelstromTimer"}, {"death_timer", "removeTimer"}, {"acid_spore_count", "acidSporeCount"}, {"mines", "spiderMineCount"}, {"mine_amount", "spiderMineCount"}, {"hangar_count_inside", "inHangarCount"},
        {"hangar_count_outside", "outHangarCount"}, {"carried_resource_amount", "resourceCarryAmount"}, {"resources", "resourceAmount"}, {"rank_increase", "rankIncrease"}, {"last_attacking_player", "lastAttackingPlayer"},
        {"buttons", "currentButtonSet"}, {"order_target_x", "orderTargetX"}, {"order_target_y", "orderTargetY"}, {"secondary_order", "secondaryOrder"}, {"rally_x", "rallyX"}, {"rally_y", "rallyY"},
        {"remaining_build_time", "remainingBuildTime"}, {"parasite_players", "parasiteFlags"}, {"flingy.position_x", "posX"}, {"flingy.position_y", "posY"}, {"flingy.top_speed", "topSpeed"},
        {"flingy.acceleration", "acceleration"}, {"flingy.turn_speed", "turnSpeed"}};
    return all;
}
std::optional<Field> triggerField(const std::string& id) {
    const auto it = unitProperties().find(id);
    const stardraft::TriggerProperty* f = it != unitProperties().end() ? stardraft::triggerProperty("CUnit", it->second) : nullptr;
    if (!f) return std::nullopt;
    std::wstring name = trigLabelText(f->label);
    if (const size_t note = name.find(L" ("); note != name.npos) name.resize(note);  // (its unit)
    if (!name.empty()) name[0] = wchar_t(towupper(name[0]));
    return Field{name, tr(widen(f->group))};
}
// Units that a unit or a bullet knows.
const std::vector<std::pair<const char*, const wchar_t*>>& unitNames() {
    static const std::vector<std::pair<const char*, const wchar_t*>> all = {
        {"unit", L"Own unit"}, {"unit.target", L"Target"}, {"unit.parent", L"Parent"}, {"unit.transport", L"Transport"}, {"unit.addon", L"Add-on"}, {"unit.subunit", L"Turret"},
        {"unit.currently_building", L"Unit in training"}, {"unit.rally_target", L"Rally target"}, {"unit.powerup", L"Powerup"}, {"unit.nuke", L"Nuclear Missile"},
        {"unit.linked_nydus", L"Nydus Canal exit"}, {"unit.irradiated_by", L"Irradiated by"}, {"bullet.target", L"Bullet target"}, {"bullet.parent", L"Bullet source"},
        {"bullet.previous_bounce_target", L"Previous bounce target"}};
    return all;
}
// A name as the core has it ("unit.target.hitpoints"): its value, and the unit that has it.
struct Named {
    std::wstring name;
    Is is = Is::Number;
    std::vector<Is> args;
    const wchar_t* no = nullptr;  // a yes or no word: its other form
    bool flag = false;
};
std::wstring unitName(std::string id) {
    for (const auto& [u, name] : unitNames())
        if (id == u) return tr(name);
    const size_t dot = id.rfind('.');
    if (dot == id.npos) return widen(id);
    const std::string last = id.substr(dot + 1);
    std::wstring name = widen(last);
    for (const auto& [u, n] : unitNames())
        if (u == "unit." + last) name = tr(n);
    return unitName(id.substr(0, dot)) + L" \x00B7 " + name;
}
Named nameOf(const std::string& id) {
    const auto place = [](const std::string& p) -> const Place* {
        for (const Place& x : places())
            if (p == x.id) return &x;
        return nullptr;
    };
    const auto named = [](const std::string& field, const wchar_t* name) {
        const auto f = triggerField(field);
        return f ? f->name : std::wstring(tr(name));
    };
    const auto of = [&](const Place& p) { return Named{named(p.id, p.name), p.is, p.args}; };
    const size_t dot = id.rfind('.');
    if (dot == id.npos) {
        if (const modset::Word* w = modset::wordOf(id)) return {named(id, w->name), w->is, w->args, w->no, w->no != nullptr};
        return {widen(id)};
    }
    if (const Place* p = place(id)) return of(*p);
    const std::string unit = id.substr(0, dot), last = id.substr(dot + 1);
    if (unit == "sprite" || unit == "game" || unit == "image" || unit == "bullet" || unit == "flingy") return {widen(id)};
    Named out;
    if (const modset::Word* w = modset::wordOf(last); w && !w->no) out = {named(last, w->name), w->is, w->args};
    else if (const Place* p2 = place(last)) out = of(*p2);
    else if (const Place* p3 = place("flingy." + last)) out = of(*p3);
    else out.name = widen(last);
    if (unit != "unit") out.name = unitName(unit) + L" \x00B7 " + out.name;
    return out;
}
bool onlyMtl(const std::string& word) { return word == "max_energy" || word == "sight_range" || word == "sight_range_ignore_blind" || word == "weapon_id" || word == "attack_range"; }
std::string withArgs(const std::string& id, const std::vector<Is>& args) {
    std::string out = id;
    for (size_t k = 0; k < args.size(); ++k) out += (k ? ", " : "(") + std::string(args[k] == Is::Player ? "player" : "0");
    return args.empty() ? out : out + ")";
}
// The units that a step can name: also the variables that are units.
std::vector<ListPickItem> unitItems() {
    std::vector<ListPickItem> out;
    for (const auto& [id, name] : unitNames()) out.push_back({tr(name), L"", id, {}, -1, widen(id)});
    for (const auto& [name, v] : g.vars)
        if (v.unit) out.push_back({widen(name), tr(L"Variables"), name});
    return out;
}
// The variables, those that the open script names first.
void variableItems(std::vector<ListPickItem>& out, bool units, bool numbers) {
    std::set<std::string> here;
    const std::string& t = g.steps.text();
    for (size_t at = 0; at < t.size();) {
        if (t[at] == '#') at = std::min(t.find('\n', at), t.size());
        size_t to = at;
        while (to < t.size() && (std::isalnum(static_cast<unsigned char>(t[to])) || t[to] == '_')) ++to;
        if (to > at) here.insert(t.substr(at, to - at));
        at = std::max(to, at + 1);
    }
    for (const bool mine : {true, false})
        for (const auto& [name, v] : g.vars)
            if ((v.unit ? units : numbers) && mine == (here.count(name) != 0)) out.push_back({widen(name), tr(mine ? L"Variables" : L"Variables of other scripts"), name});
}
// The values that a step can read, or change (`write`): of the user's variables, of the own unit and of the units that it knows.
enum class For { Read, Write, Flags };
std::vector<ListPickItem> placeItems(For what) {
    std::vector<ListPickItem> out;
    const auto add = [&](const std::string& id, const std::wstring& section) {
        const Named n = nameOf(id);
        if (what == For::Write && !is::pluginWritable(id)) return;
        if (what == For::Flags && !id.ends_with("flags")) return;
        out.push_back({n.name, section, withArgs(id, n.args), {}, -1, widen(id)});
    };
    if (what != For::Flags) variableItems(out, what == For::Write, true);
    if (what == For::Write) out.push_back({tr(L"New variable"), tr(L"Variables"), "="});
    // The own unit's: modset's words that are fields of a unit, then the others.
    std::vector<std::pair<std::string, std::wstring>> fields;
    const auto field = [&](const std::string& id, const wchar_t* section) {
        const auto f = triggerField(id);
        fields.push_back({id, f ? f->section : std::wstring(tr(section))});
    };
    for (const modset::Word& w : modset::words())
        if (!w.no && w.args.empty() && is::pluginUnitFields().count(w.id)) field(w.id, w.section);
    for (const Place& p : places())
        if (std::string_view(p.id).find('.') == std::string_view::npos && !std::any_of(fields.begin(), fields.end(), [&](const auto& f) { return f.first == p.id; })) field(p.id, p.section);
    for (const auto& [id, section] : fields) add("unit." + id, section);
    for (const Place& p : places())
        if (std::string_view(p.id).find('.') != std::string_view::npos) add(p.id, tr(p.section));
    std::vector<std::string> units{"unit.target", "unit.parent", "unit.transport", "unit.addon", "unit.subunit", "bullet.target", "bullet.parent"};
    for (const auto& [name, v] : g.vars)
        if (v.unit) units.push_back(name);
    for (const std::string& u : units) {
        for (const auto& f : fields) add(u + "." + f.first, unitName(u));
        for (const char* f : {"position_x", "position_y", "speed", "player"}) add(u + "." + f, unitName(u));
        for (const auto& [name, v] : g.vars)
            if (!v.global && (!v.unit || what == For::Write) && what != For::Flags) add(u + "." + name, unitName(u));
    }
    // (the sections in one piece each: the first place of each keeps the order)
    std::map<std::wstring, size_t> first;
    for (const ListPickItem& i : out) first.emplace(i.section, first.size());
    std::stable_sort(out.begin(), out.end(), [&](const ListPickItem& x, const ListPickItem& y) { return first[x.section] < first[y.section]; });
    return out;
}
// modset's items with the triggers' names.
std::vector<ListPickItem> named(std::vector<ListPickItem> items) {
    std::erase_if(items, [](const ListPickItem& it) { return onlyMtl(it.value.substr(0, it.value.find('('))); });
    for (ListPickItem& it : items)
        if (const auto f = triggerField(it.value)) it.label = f->name, it.section = f->section;
    std::map<std::wstring, size_t> first;
    for (const ListPickItem& i : items) first.emplace(i.section, first.size());
    std::stable_sort(items.begin(), items.end(), [&](const ListPickItem& x, const ListPickItem& y) { return first[x.section] < first[y.section]; });
    return items;
}
// The values that a formula can take, for Insert value.
std::vector<ListPickItem> formulaItems(bool conditions) {
    std::vector<ListPickItem> out = named(modset::formulaItems(conditions));
    for (ListPickItem& it : placeItems(For::Read)) {
        if (it.value.starts_with("unit.") && it.value.find('.', 5) == std::string::npos && modset::wordOf(it.value.substr(5))) continue;  // (the word is there)
        if (is::pluginOptional(it.value, g.vars)) it.value = "(" + it.value + " default 0)";
        out.push_back(std::move(it));
    }
    return out;
}
std::vector<ListPickItem> conditionItems() {
    std::vector<ListPickItem> out, words = named(modset::conditionItems());
    variableItems(out, false, true);
    std::move(words.begin(), words.end(), std::back_inserter(out));
    out.push_back({tr(L"Unit exists"), tr(L"Unit"), "has"});
    out.push_back({tr(L"Unit does not exist"), tr(L"Unit"), "!has"});
    for (ListPickItem& it : placeItems(For::Read))
        if (g.vars.count(it.value)) continue;
        else if (!it.value.starts_with("unit.") || it.value.find('.', 5) != std::string::npos || !modset::wordOf(it.value.substr(5))) out.push_back(std::move(it));
    return out;
}
// A condition of the list as text. One of another unit counts as no when that unit is gone.
std::string newCondition(const std::string& item) {
    if (item == "has" || item == "!has") return item + "(unit.target)";
    if (const std::string t = modset::newCondition(item); !t.empty()) return t;
    const Named n = nameOf(item.substr(0, item.find('(')));
    const std::string t = item + (n.is == Is::Points ? " < 10240" : modset::isEntry(n.is) || n.is == Is::Player ? " == 0" : " >= 1");
    return is::pluginOptional(item, g.vars) ? "(" + t + " default false)" : t;
}
std::string pickCondition(draw::Rect box) {
    std::string v;
    return sdlChoose(tr(L"Condition"), conditionItems(), "", v, box) ? newCondition(v) : "";
}
// Place names stay in the text; a new variable asks what it is and for its name. False: canceled. `storage`: what goes before it.
bool pickPlace(For what, const std::string& now, std::string& storage, std::string& place, draw::Rect box) {
    std::string v;
    if (!sdlChoose(tr(what == For::Flags ? L"Flags" : L"Value"), placeItems(what), now, v, box)) return false;
    storage.clear(), place = v;
    if (v != "=") return true;
    if (!sdlChoose(tr(L"New variable"), {{tr(L"Number for each sprite"), L"", "spritelocal"}, {tr(L"Number for the game"), L"", "global"}, {tr(L"Unit for each sprite"), L"", "spritelocal unit"}, {tr(L"Unit for the game"), L"", "global unit"}}, "", storage, box)) return false;
    place.clear();
    return askLine(tr(L"New variable"), place, box, [&](const std::string& t) -> std::string {
        return g.vars.count(t) ? narrow(tr(L"Another variable has this name")) : is::pluginNameProblem(t);
    });
}

// --- The lines ---

// A value of a line of step `step`: `sub` is -1 for its command, else the line of its "with { }". `text`: as the table shows it.
struct At {
    int step, sub;
    size_t part;
    std::string text;
    std::function<std::string(const std::string&)> sum = {};  // add and subtract name the place again: their value for another place
};
is::PluginLine readLine(const std::string& line, int sub) { return sub < 0 ? is::pluginLine(line, g.vars) : is::pluginWithLine(line, g.vars); }
// The line with other values. Empty: `bad`.
std::string changed(const At& a, const std::vector<std::pair<size_t, std::string>>& now, std::string& bad) {
    if (!there(a.step)) return {};
    std::string line = g.steps.lineText(g.flow[size_t(a.step)].line + 1 + a.sub);
    const is::PluginLine was = readLine(line, a.sub);
    if (a.part >= was.parts.size() || was.parts[a.part].of(line) != a.text) return {};  // (a click can come after another change)
    for (const auto& [part, value] : now) {
        line = is::withPluginPart(line, part, value, g.vars, bad, a.sub >= 0);
        if (!line.empty() && a.sum && part == a.part) line = is::withPluginPart(line, part + 1, a.sum(value), g.vars, bad, a.sub >= 0);
        if (line.empty()) return {};
    }
    return line;
}
void putLine(const At& a, const std::string& line, const std::string& bad) {
    if (line.empty()) return bad.empty() ? void() : setMessage(widen(bad));
    change([&](Steps& s) { s.setLines(g.flow[size_t(a.step)].line + 1 + a.sub, 1, {line}); }, a.step);
}
void put(const At& a, const std::string& now) {
    refresh();
    std::string bad;
    if (now != a.text) putLine(a, changed(a, {{a.part, now}}, bad), bad);
}

// --- The sentence of a step ---

// A value in a pop-out. Tab applies it and goes on to the step's next value.
bool popValue(draw::Rect box, const ValuePopSpec& spec, std::string& out) {
    int advance = 0;
    const bool ok = shellEditValue(gSdlDataForm, box, spec, out, &advance);
    if (advance) g.next = advance;
    return ok;
}

using Put = std::function<void(const std::string&)>;
struct Builder {
    Block& b;
    int step;
    bool line = false;  // the next part begins a line

    Part& part(const std::wstring& text) {
        b.parts.emplace_back();
        b.parts.back().text = text, b.parts.back().line = std::exchange(line, false);
        return b.parts.back();
    }
    void word(const std::wstring& text) { part(text); }
    Part& chip(const std::wstring& text, std::function<void(draw::Rect)> edit) {
        Part& p = part(text.empty() ? L" " : text);
        return p.edit = std::move(edit), p;
    }
    // One of a list: the wheel goes through it.
    Part& choice(const std::wstring& text, std::function<void(draw::Rect)> pick) {
        Part& p = chip(text, pick);
        return p.step = [pick](int by) { sdlStepPick(pick, {}, by); }, p;
    }
    // A number or a formula in a pop-out, with Insert value.
    static bool wrapped(const std::string& t) {  // one pair of ( ) around all of it
        int depth = 0;
        for (size_t k = 0; k < t.size(); ++k)
            if ((depth += (t[k] == '(') - (t[k] == ')')) == 0 && k + 1 < t.size()) return false;
        return t.starts_with('(') && !depth;
    }
    // `t` in the place of `e`: in ( ) where the text beside it would take a part of it.
    static std::string fit(const std::string& text, const Expression& e, const std::string& t) {
        if ((!e.from && e.to >= text.size()) || wrapped(t) || t.find_first_of(" \t+-*/%&|<>^") == t.npos) return t;
        const size_t before = e.from ? text.find_last_not_of(" \t", e.from - 1) : text.npos, after = text.find_first_not_of(" \t", e.to);
        const char l = before == text.npos ? ' ' : text[before], r = after == text.npos ? ' ' : text[after];
        if (l == '(' && r == ')') return t;
        const auto sign = [](char c) { return std::string_view("+-*/%!^").find(c) != std::string_view::npos; };
        const auto shift = [&](size_t at) { return at < text.size() && (text.compare(at, 2, "<<") == 0 || text.compare(at, 2, ">>") == 0); };
        return sign(l) || sign(r) || (before != text.npos && before && shift(before - 1)) || shift(after) || t.find("default") != t.npos || t.find_first_of("&|") != t.npos ? "(" + t + ")" : t;
    }
    static std::function<void(draw::Rect)> formulaBox(const At& a, const Expression& e, bool condition, modset::Shown shown = {}) {
        return [a, e, condition, shown](draw::Rect box) {
            refresh();
            const auto now = [&](const std::string& t) {
                const auto n = condition ? std::nullopt : shown.read(t);
                // (the numbers of a formula are typed as the one that shows: 40 + 5 points)
                return mp::withPart(a.text, e, n ? pointsAs(e.of(a.text), std::to_string(*n)) : fit(a.text, e, condition || shown.each == 1 ? t : is::pluginScaled(t, [&](const std::string& one) { return shown.read(one); })));
            };
            ValuePopSpec spec;
            spec.type = "Text", spec.title = tr(condition ? L"Condition" : L"Value"), spec.inserts = formulaItems(condition);
            spec.initial = !condition && e.kind == ExprKind::Number ? narrow(shown.text(e.number)) : e.of(a.text);
            spec.problem = [&](const std::string& t) {
                std::string bad;
                if (t.empty() || t == spec.initial || !changed(a, {{a.part, now(t)}}, bad).empty()) return std::wstring();
                return widen(bad);
            };
            std::string typed;
            if (popValue(box, spec, typed) && !typed.empty() && typed != spec.initial) put(a, now(typed));
        };
    }
    void formula(const At& a, const Expression& e, bool condition) {
        const std::string text = e.of(a.text);
        const bool plain = e.kind == ExprKind::Word && e.parts.empty() && !condition;
        chip(plain ? nameOf(e.word).name : widen(text), formulaBox(a, e, condition)).mono = !plain;
    }
    static modset::Shown shownAs(Is is) { return is == Is::Points ? modset::pointsNumber() : is == Is::Percent ? modset::percentNumber() : is == Is::Frames ? modset::secondsNumber() : modset::plainNumber(); }
    // Points that are written as "40*256" stay so.
    static std::string pointsAs(const std::string& was, const std::string& now) {
        const size_t star = was.find('*'), first = was.find_first_not_of("-0123456789");
        const auto n = modset::plainNumber().read(now);
        if (star == was.npos || first == was.npos || was.find_first_not_of(" \t", first) != star || was.substr(was.find_last_of(" \t*") + 1) != "256" || was.find('*', star + 1) != was.npos || !n || *n % 256) return now;
        return std::to_string(*n / 256) + was.substr(first);
    }
    void number(const At& a, const Expression& e, Is is) {
        const modset::Shown shown = shownAs(is);
        Part& p = chip(shown.text(e.number), formulaBox(a, e, false, shown));
        p.step = [a, e, shown](int by) { put(a, mp::withPart(a.text, e, pointsAs(e.of(a.text), std::to_string(std::clamp<long long>(e.number + by * shown.by, INT32_MIN, INT32_MAX))))); };
        if (*shown.unit) word(tr(shown.unit));
    }
    // The draw functions by their names.
    void drawFunction(const At& a, const Expression& e) {
        std::vector<ListPickItem> items;
        for (const DatField& f : DatSchema::find("images")->fields)
            if (f.name == "Draw Function")
                for (const std::string& n : f.valueNames) items.push_back({widen(n), L"", std::to_string(items.size())});
        if (e.kind != ExprKind::Number || e.number < 0 || e.number >= int(items.size())) return value(a, e, Is::Number);
        const std::wstring name = items[size_t(e.number)].label;
        choice(name, [a, e, items = std::move(items)](draw::Rect box) {
            std::string v;
            if (sdlChoose(tr(L"Draw function"), items, std::to_string(e.number), v, box)) put(a, mp::withPart(a.text, e, v));
        });
    }
    // A number of a text: an entry, a player or a number in its own control; else the formula.
    void value(const At& a, const Expression& e, Is is) {
        const Put set = [a, e](const std::string& v) { put(a, mp::withPart(a.text, e, v)); };
        if (is == Is::Player && ((e.kind == ExprKind::Word && e.word == "player") || (e.kind == ExprKind::Number && e.number >= 0 && e.number < 12))) {
            const std::string now = e.kind == ExprKind::Word ? "player" : std::to_string(e.number);
            choice(e.kind == ExprKind::Word ? std::wstring(tr(L"its owner")) : modset::playerName(int(e.number)), [now, set](draw::Rect box) {
                std::vector<ListPickItem> items{{tr(L"its owner"), L"", "player"}};
                for (int p = 0; p < 12; ++p) items.push_back({modset::playerName(p), L"", std::to_string(p)});
                std::string v;
                if (sdlChoose(tr(L"Player"), items, now, v, box)) set(v);
            });
            return;
        }
        if (e.kind != ExprKind::Number) return formula(a, e, false);
        if (modset::isEntry(is)) return entry(modset::datOf(is), int(e.number), set);
        number(a, e, is);
    }
    void entry(const std::string& dat, int id, Put set) {
        const std::wstring name = id >= 0 && id < datEntries(dat) ? datEntryName(dat, id) : L"";
        Part& p = choice(name.empty() ? L"#" + std::to_wstring(id) : name, [dat, id, set](draw::Rect box) {
            std::string v;
            if (sdlChoose(tr(titleOf(dat)), entryItems(dat), std::to_string(id), v, box)) set(v);
        });
        p.dat = dat, p.id = id, p.room = datHasIcons(dat) && id >= 0 && id < datEntries(dat);
    }
    static const wchar_t* titleOf(const std::string& dat) {
        return dat == "units" ? L"Unit" : dat == "weapons" ? L"Weapon" : dat == "sprites" ? L"Sprite" : dat == "images" ? L"Image" : dat == "orders" ? L"Order" : dat == "upgrades" ? L"Upgrade" : L"Technology";
    }
    void arguments(const At& a, const Expression& w) {
        const std::vector<Is> kinds = nameOf(w.word).args;
        for (size_t k = 0; k < w.parts.size(); ++k) {
            word(k ? L"," : std::wstring(tr(L"of")));
            value(a, w.parts[k], k < kinds.size() ? kinds[k] : !k && w.word.starts_with("game.") && w.word != "game.dat" ? Is::Player : Is::Number);
        }
    }
    void object(const At& a, bool none = false) {
        choice(a.text == "null" ? std::wstring(tr(L"No unit")) : unitName(a.text), [a, none](draw::Rect box) {
            refresh();
            std::vector<ListPickItem> items = unitItems();
            if (none) items.push_back({tr(L"No unit"), L"", "null"});
            std::string v;
            if (sdlChoose(tr(L"Unit"), items, a.text, v, box)) put(a, v);
        });
    }
    // One condition of an if.
    void term(const At& a, const Expression& whole) {
        const auto literal = [](const Expression& x) { return x.kind == ExprKind::Flag && !x.negated && (x.word == "false" || x.word == "true"); };
        const bool gone = whole.kind == ExprKind::Default && whole.parts.size() == 2 && literal(whole.parts[1]);
        const Expression& e = gone ? whole.parts[0] : whole;
        if (e.kind == ExprKind::Group && !e.negated) {  // (some in brackets)
            word(L"(");
            for (size_t k = 0; k < e.parts.size(); ++k) {
                if (k) join(a, e);
                term(a, e.parts[k]);
            }
            word(L")");
        } else {
            termOf(a, whole, e);
        }
        if (gone && whole.parts[1].word == "true")  // (as no is what all others are, it does not show)
            choice(tr(L"or no unit"), [a, last = whole.parts[1]](draw::Rect box) {
                std::string v;
                if (sdlChoose(tr(L"Condition"), {{tr(L"or no unit"), L"", "true"}, {tr(L"and unit exists"), L"", "false"}}, "true", v, box)) put(a, mp::withPart(a.text, last, v));
            });
    }
    void join(const At& a, const Expression& group) {
        choice(tr(group.word == "&&" ? L"and" : L"or"), [a, group](draw::Rect box) {
            std::string v;
            if (sdlChoose(tr(L"Conditions"), {{tr(L"and"), L"", "&&"}, {tr(L"or"), L"", "||"}}, group.word, v, box)) put(a, mp::withJoin(a.text, group, v == "&&"));
        });
    }
    void termOf(const At& a, const Expression& whole, const Expression& e) {
        const Put replace = [a, whole](const std::string& v) { put(a, mp::withPart(a.text, whole, v)); };
        const auto field = [&](const std::wstring& name, const std::string& now, Put set) {
            chip(name, [now, set](draw::Rect box) {
                refresh();
                std::string v;
                if (sdlChoose(tr(L"Condition"), conditionItems(), now, v, box) && v != now) set(v);
            });
        };
        if (e.kind == ExprKind::Flag && e.word.starts_with("has(")) {
            const std::string unit = e.word.substr(4, e.word.size() - 5);
            choice(unitName(unit), [unit, replace, no = e.negated](draw::Rect box) {
                refresh();
                std::string v;
                if (sdlChoose(tr(L"Unit"), unitItems(), unit, v, box)) replace((no ? "!has(" : "has(") + v + ")");
            });
            return field(tr(e.negated ? L"does not exist" : L"exists"), e.negated ? "!has" : "has", [replace](const std::string& v) { replace(newCondition(v)); });
        }
        const Named n = nameOf(e.kind == ExprKind::Compare ? e.parts[0].word : e.word);
        if (e.kind == ExprKind::Flag && n.flag) {
            field(e.negated && n.no ? std::wstring(tr(n.no)) : n.name, (e.negated ? "!" : "") + e.word, [replace](const std::string& v) { replace(newCondition(v)); });
            return arguments(a, e);
        }
        if (e.kind != ExprKind::Compare || e.negated) return formula(a, whole, true);
        const Expression &left = e.parts[0], &right = e.parts[1];
        if (left.kind == ExprKind::Word) {
            field(n.name, withArgs(left.word, n.args), [=](const std::string& v) {
                const std::string to = v.substr(0, v.find('('));
                const Named other = nameOf(to);
                const bool same = !v.starts_with("!") && v != "has" && !other.flag && other.is == n.is && is::pluginOptional(v, g.vars) == is::pluginOptional(left.of(a.text), g.vars);
                same ? put(a, mp::withPart(a.text, left, withArgs(to, other.args))) : replace(newCondition(v));  // (the same kind of number: what it is compared with stays)
            });
            arguments(a, left);
        } else formula(a, left, false);
        std::wstring sign = widen(e.word);
        for (const auto& [op, name] : modset::comparisons())
            if (e.word == op) sign = tr(name);
        choice(sign, [a, e](draw::Rect box) {
            std::vector<ListPickItem> items;
            for (const auto& [op, name] : modset::comparisons()) items.push_back({tr(name), L"", op});
            std::string v;
            if (sdlChoose(tr(L"Comparison"), items, e.word, v, box)) put(a, mp::withPartWord(a.text, e, v));
        });
        if (left.kind == ExprKind::Word && left.word == "image.drawfunc") drawFunction(a, right);
        else value(a, right, left.kind == ExprKind::Word ? n.is : Is::Number);
    }
    // The conditions of an if, each on a line of its own.
    void condition(const At& a) {
        const auto root = is::pluginCondition(a.text, g.vars);
        if (!root) return;
        const bool group = root->kind == ExprKind::Group && !root->negated;
        if (group && !b.parts.empty()) b.parts.front().remove = [a, root = *root] { put(a, mp::withoutTerm(a.text, root, 0)); }, b.parts.front().removeTip = L"Remove condition";  // (with the step's buttons)
        if (!group) term(a, *root);
        for (size_t k = 0; group && k < root->parts.size(); ++k) {
            if (k) {
                line = true, join(a, *root);
                b.parts.back().remove = [a, root = *root, k] { put(a, mp::withoutTerm(a.text, root, k)); }, b.parts.back().removeTip = L"Remove condition";
            }
            term(a, root->parts[k]);
        }
        b.addTip = L"Add condition";
        b.add = [a, root = *root, group](draw::Rect box) {
            refresh();
            const std::string t = pickCondition(box);
            if (t.empty()) return;
            if (group) return put(a, mp::withTerm(a.text, root, t));
            const bool bare = root.kind == ExprKind::Default && !wrapped(a.text);  // (default takes all that is after it)
            put(a, (bare ? "(" + a.text + ")" : a.text) + " && " + t);
        };
    }
    // set: what it changes, how, and the value ("Change shots: add 1", as the triggers' Change a variable).
    void set(const is::PluginLine& p, const std::string& text) {
        const At storage{step, -1, 0, p.parts[0].of(text)}, place{step, -1, 1, p.parts[1].of(text)}, now{step, -1, 2, p.parts[2].of(text)};
        const auto where = is::pluginNumber(place.text, g.vars);  // (none: a variable that is a unit)
        const std::string id = where && where->kind == ExprKind::Word ? where->word : place.text;
        const Named n = nameOf(id);
        word(tr(L"Change"));
        chip(n.name, [place, n, id, value = now.text](draw::Rect box) {
            refresh();
            std::string storage, to, bad;
            if (!pickPlace(For::Write, withArgs(id, n.args), storage, to, box) || to == place.text || to == withArgs(id, n.args) || !there(place.step)) return;
            const std::string line = newSet(g.steps.lineText(g.flow[size_t(place.step)].line), storage, to, value, bad);
            putLine(place, line, bad);
        });
        const auto e = where ? is::pluginNumber(now.text, g.vars) : std::nullopt;
        const auto same = [&](const Expression& x) {  // the value that is changed, as it is now
            const Expression& w = x.kind == ExprKind::Default ? x.parts[0] : x;
            return w.kind == ExprKind::Word && nameOf(w.word).name == n.name && squeezed(w.of(now.text)).substr(w.word.size()) == squeezed(place.text).substr(std::min(place.text.size(), id.size()));
        };
        const bool sum = e && e->kind == ExprKind::Sum && same(e->parts[0]), first = storage.text.starts_with("if_uninit");
        if (where && where->kind == ExprKind::Word) {
            At to = place;
            if (sum) to.sum = [w = e->parts[0].kind == ExprKind::Default ? e->parts[0].parts[0] : e->parts[0], was = now.text](const std::string& other) { return was.substr(0, w.wordFrom) + other + was.substr(w.wordTo); };
            arguments(to, *where);
        }
        const auto v = g.vars.find(place.text);
        const bool own = v != g.vars.end() && !v->second.global;  // (a variable that each sprite has)
        const std::string how = sum ? e->word : first ? "first" : "=";
        const auto hows = [own] {
            std::vector<ListPickItem> items{{tr(L"set to"), L"", "="}, {tr(L"add"), L"", "+"}, {tr(L"subtract"), L"", "-"}};
            if (own) items.push_back({tr(L"set at start to"), L"", "first"});
            return items;
        };
        word(L":");
        if (where) {
            std::wstring name;
            for (const ListPickItem& it : hows())
                if (it.value == how) name = it.label;
            // (a formula goes along, and comes back without its ( ))
            std::string amount = sum ? e->parts[1].of(now.text) : e && (e->kind != ExprKind::Number || e->number) ? now.text : n.is == Is::Points ? "256" : "1";
            if (sum && e->parts[1].kind != ExprKind::Number && wrapped(amount)) amount = amount.substr(1, amount.size() - 2);
            choice(name, [=](draw::Rect box) {
                refresh();
                std::string to, bad;
                if (!sdlChoose(tr(L"Change"), hows(), how, to, box) || to == how) return;
                std::string before = storage.text;
                if (first) before = before.size() > 9 ? before.substr(before.find_first_not_of(" \t", 9)) : "";
                if (to == "first") before = before.empty() ? "if_uninit" : "if_uninit " + before;
                const bool counts = to == "+" || to == "-";
                std::string value = how == "=" || how == "first" ? now.text : amount;
                if (counts) value = (is::pluginOptional(place.text, g.vars) ? "(" + place.text + " default 0)" : place.text) + " " + to + " " + (wrapped(amount) || is::pluginNumber(amount, g.vars)->kind == ExprKind::Word || is::pluginNumber(amount, g.vars)->kind == ExprKind::Number ? amount : "(" + amount + ")");
                putLine(now, changed(now, {{2, value}, {0, before}}, bad), bad);
            });
        }
        if (!where) {
            word(tr(L"set to"));
            if (is::pluginNumber(now.text, g.vars) || now.text.find("default") != now.text.npos) word(widen(now.text));
            else object(now, true);
        } else if (sum) value(now, e->parts[1], modset::isEntry(n.is) ? Is::Number : n.is);
        else if (e && id == "image.drawfunc") drawFunction(now, *e);
        else if (e) value(now, *e, n.is);
        else word(widen(now.text));  // (variables with default between them)
    }
    static std::string squeezed(std::string s) {
        std::erase_if(s, [](char ch) { return ch == ' ' || ch == '\t'; });
        while (s.size() > 1 && s[0] == '(' && s.back() == ')') {
            int depth = 0;
            for (size_t k = 0; k + 1 < s.size(); ++k)
                if (!(depth += (s[k] == '(') - (s[k] == ')'))) return s;
            s = s.substr(1, s.size() - 2);
        }
        return s;
    }
    // A set of another value: with a value that fits it.
    static std::string newSet(const std::string& line, const std::string& storage, const std::string& to, const std::string& was, std::string& bad) {
        const Named n = nameOf(to.substr(0, to.find('(')));
        const auto v = g.vars.find(to.substr(to.rfind('.') + 1));  // (also one of another unit)
        const bool unit = storage.ends_with("unit") || (v != g.vars.end() && v->second.unit && (v->first == to || !is::pluginNumber(to, g.vars)));
        const std::string first = unit ? "unit" : n.is == Is::Points ? (is::pluginOptional(to, g.vars) ? "(" + to + " default 0)" : to) + " + 256" : modset::isEntry(n.is) || !is::pluginNumber(was, g.vars) || was.find_first_not_of("0123456789") != was.npos ? "0" : was;
        // (the value goes with its place: the line without them, then with both)
        is::Variables own = g.vars;
        is::readVariables(line, own);
        const is::PluginLine p = is::pluginLine(line, own);
        if (p.parts.size() < 3) return {};
        std::string rest = line.substr(0, p.parts[2].from) + first + line.substr(p.parts[2].to);
        return is::withPluginPlace(rest, storage, to, g.vars, bad);
    }

    // The two parts of a position: from where, and how far.
    struct Position {
        const wchar_t* name;
        const char *x, *y;
    };
    static const std::vector<Position>& positions() {
        static const std::vector<Position> all = {
            {L"unit's position", "flingy.position_x", "flingy.position_y"},
            {L"target's position", "(unit.target.position_x default flingy.position_x)", "(unit.target.position_y default flingy.position_y)"},
            {L"order target", "unit.order_target_x", "unit.order_target_y"},
            {L"bullet target's position", "(bullet.target.position_x default flingy.position_x)", "(bullet.target.position_y default flingy.position_y)"},
            {L"position on map", "", ""}};
        return all;
    }
    static std::string offsetText(const std::string& base, long long by) { return base.empty() ? std::to_string(by) : !by ? base : base + (by < 0 ? " - " : " + ") + std::to_string(std::abs(by)); }
    void position(const At& x, const At& y) {
        struct Axis {
            std::string base;
            long long by = 0;
        } of[2];
        const At at[2] = {x, y};
        int from = -1;
        for (int k = 0; k < 2; ++k) {
            const auto e = is::pluginNumber(at[k].text, g.vars);
            if (!e) return;
            if (e->kind == ExprKind::Number) of[k].by = e->number;
            else if (e->kind == ExprKind::Sum && e->parts[1].kind == ExprKind::Number) of[k] = {e->parts[0].of(at[k].text), e->word == "-" ? -e->parts[1].number : e->parts[1].number};
            else of[k].base = at[k].text;
        }
        for (int i = 0; i < int(positions().size()); ++i)
            if (squeezed(of[0].base) == squeezed(positions()[size_t(i)].x) && squeezed(of[1].base) == squeezed(positions()[size_t(i)].y)) from = i;
        word(tr(L"at"));
        choice(from < 0 ? std::wstring(tr(L"formula")) : std::wstring(tr(positions()[size_t(from)].name)), [x, y, from, bx = of[0].by, by = of[1].by](draw::Rect box) {
            refresh();
            std::vector<ListPickItem> items;
            for (const Position& p : positions()) items.push_back({tr(p.name), L"", std::to_string(items.size())});
            std::string v, bad;
            if (!sdlChoose(tr(L"Position"), items, std::to_string(from), v, box)) return;
            const Position& p = positions()[size_t(std::stoi(v))];
            const bool keep = from >= 0;  // (a distance stays; a place on the map is none, but it is a start)
            putLine(x, changed(x, {{x.part, offsetText(p.x, keep ? bx : 0)}, {y.part, offsetText(p.y, keep ? by : 0)}}, bad), bad);
        });
        if (from >= 0 && *positions()[size_t(from)].x) word(L", " + std::wstring(tr(L"offset")));
        for (int k = 0; k < 2; ++k) {
            if (k) word(L",");
            if (from < 0) {
                Expression all;
                all.to = at[k].text.size();
                formula(at[k], all, false);
                continue;
            }
            const std::string base = k ? positions()[size_t(from)].y : positions()[size_t(from)].x;
            const auto set = [a = at[k], base](long long by) { put(a, offsetText(base, by)); };
            chip(std::to_wstring(of[k].by), [a = at[k], by = of[k].by, set, base](draw::Rect box) {
                refresh();
                const auto fromBase = [&](const std::string& t) { return base.empty() ? t : base + " + " + (wrapped(t) ? t : "(" + t + ")"); };
                ValuePopSpec spec;
                spec.type = "Text", spec.title = tr(L"Value"), spec.initial = std::to_string(by), spec.inserts = formulaItems(false);
                spec.problem = [&](const std::string& t) {
                    std::string bad;
                    return t.empty() || modset::plainNumber().read(t) || !changed(a, {{a.part, fromBase(t)}}, bad).empty() ? std::wstring() : widen(bad);
                };
                std::string typed;
                if (!popValue(box, spec, typed) || typed.empty() || typed == spec.initial) return;
                const auto n = modset::plainNumber().read(typed);
                n ? set(*n) : put(a, fromBase(typed));
            }).step = [set, by = of[k].by](int step) { set(by + step); };
        }
    }
    void whole(const At& a, Is is) {
        if (const auto e = is::pluginNumber(a.text, g.vars)) value(a, *e, is);
    }
    void wholeEntry(const At& a, const char* dat) {
        const auto e = is::pluginNumber(a.text, g.vars);
        if (!e) return;
        if (e->kind != ExprKind::Number) return formula(a, *e, false);
        entry(dat, int(e->number), [a](const std::string& v) { put(a, v); });
    }
    // Words; `values`: a value in { } among them.
    void text(const At& a, const wchar_t* title, bool values) {
        chip(widen(a.text), [a, title, values](draw::Rect box) {
            refresh();
            ValuePopSpec spec;
            spec.type = "Text", spec.title = tr(title), spec.initial = a.text;
            if (values) spec.inserts = formulaItems(true);
            for (ListPickItem& it : spec.inserts) it.value = "{" + it.value + "}";
            spec.problem = [&](const std::string& t) {
                std::string bad;
                return t == a.text || !changed(a, {{a.part, t}}, bad).empty() ? std::wstring() : widen(bad);
            };
            std::string typed;
            if (popValue(box, spec, typed)) put(a, typed);
        });
    }
    // The variables that the new object starts with, each on a line of its own.
    void variables(const is::PluginLine& p, const Step& s) {
        b.addTip = L"Add variable of the new object";
        b.add = [step = step, with = p.with](draw::Rect box) {
            refresh();
            std::string name;
            if (!there(step) || !askLine(tr(L"Variable"), name, box, [](const std::string& t) {
                    const is::PluginLine l = is::pluginWithLine(t + " = 0", withName(t));
                    if (const auto v = g.vars.find(t); v != g.vars.end() && !(v->second == is::Variable{})) return narrow(tr(L"Select a number variable for each sprite"));
                    if (!g.vars.count(t))
                        if (std::string bad = is::pluginNameProblem(t); !bad.empty()) return bad;
                    return l.problem.empty() ? std::string() : narrow(tr(L"Use letters, digits and _"));
                })) return;
            refresh();
            if (!there(step)) return;
            const Step& s = g.flow[size_t(step)];
            const std::string line = g.steps.lineText(s.line), tab = line.substr(0, line.find_first_not_of(" \t"));
            const std::string one = tab + "\t" + name + " = 0";
            change([&](Steps& t) {
                if (with) return t.setLines(s.line + s.lines - 1, 0, {one});
                size_t end = line.find('#');
                if (end == line.npos) end = line.size();
                while (end && (line[end - 1] == ' ' || line[end - 1] == '\t')) --end;
                t.setLines(s.line, 1, {line.substr(0, end) + " with {" + line.substr(end), one, tab + "}"});
            }, step);
        };
        for (int k = 0; p.with && k + 2 < s.lines; ++k) {
            const std::string text = g.steps.lineText(s.line + 1 + k);
            if (text.find_first_not_of(" \t") == text.npos || text[text.find_first_not_of(" \t")] == '#') continue;
            const is::PluginLine one = is::pluginWithLine(text, g.vars);
            const At name{step, k, 0, one.parts[0].of(text)}, now{step, k, 1, one.parts[1].of(text)};
            line = true, word(tr(L"with") + (L" " + widen(name.text)) + L" " + tr(L"set to"));
            Part& first = b.parts.back();
            first.removeTip = L"Remove variable", first.remove = [step = step, k, text] {
                refresh();
                if (!there(step) || g.steps.lineText(g.flow[size_t(step)].line + 1 + k) != text) return;
                change([&](Steps& t) { removeVariable(t, g.flow[size_t(step)], k); }, step);
            };
            whole(now, Is::Number);
        }
    }
    static is::Variables withName(const std::string& name) {
        is::Variables v = g.vars;
        v.emplace(name, is::Variable{});
        return v;
    }
    // The last one takes the empty "with { }" with it.
    static void removeVariable(Steps& t, const Step& s, int k) {
        bool others = false;
        for (int l = 0; l + 2 < s.lines; ++l) others |= l != k && t.lineText(s.line + 1 + l).find_first_not_of(" \t") != std::string::npos;
        if (others) return t.setLines(s.line + 1 + k, 1, {});
        std::string line = t.lineText(s.line);
        const size_t open = line.rfind('{', line.find('#')), with = open == line.npos ? open : line.rfind("with", open);
        if (with == line.npos) return;
        size_t from = with;
        while (from && (line[from - 1] == ' ' || line[from - 1] == '\t')) --from;
        t.setLines(s.line, s.lines, {line.substr(0, from) + line.substr(open + 1)});
    }
    // Where a step goes to: a click goes there.
    void target(const std::string& label, std::function<void(draw::Rect)> pick) {
        Part& p = chip(labelText(label), std::move(pick));
        p.label = label;
    }
};

// The word of a command in kWords.
std::string wordKey(const std::string& op, const is::PluginLine& p, const std::string& line) {
    return op == "if" && p.parts.size() > 1 && p.parts[1].of(line) == "call" ? "if call" : op;
}
// Where the if of a step goes to.
void pickJump(int step, draw::Rect box) {
    refresh();
    if (!there(step) || g.flow[size_t(step)].op != "if") return;
    const std::string line = g.steps.lineText(g.flow[size_t(step)].line);
    const is::PluginLine p = is::pluginLine(line, g.vars);
    if (p.parts.size() != 3) return;
    pickLabel(step, p.parts[2].of(line), box, [](Steps& s, int at, const std::string& label) {
        std::string bad;
        const std::string now = is::withPluginPart(s.lineText(at), 2, label, g.vars, bad);
        if (!now.empty()) s.setLines(at, 1, {now});
    });
}
// Step `i` as a sentence. False: it is one of the game's commands, or aice would not read it (then it is a row of text).
bool pluginBlock(int i, Block& out) {
    const Step& s = g.flow[size_t(i)];
    if (!dataExtras().scripts.plugin() || s.line < 0 || (s.kind != Step::Raw && !(s.kind == Step::Command && s.op == "playfram" && !(s.args.size() == 1 && numberOf(s.args[0]))))) return false;
    const std::string line = g.steps.lineText(s.line);
    const is::PluginLine p = is::pluginLine(line, g.vars);
    if (p.op.empty() || !p.problem.empty() || p.with != (s.lines > 1) || !wordsOf(wordKey(p.op, p, line))) return false;
    for (int k = 0; k + 2 < s.lines; ++k) {
        const std::string t = g.steps.lineText(s.line + 1 + k);
        const size_t from = t.find_first_not_of(" \t");
        if (from != t.npos && t[from] != '#' && !is::pluginWithLine(t, g.vars).problem.empty()) return false;
    }
    Builder b{out, i};
    const auto at = [&](size_t k) { return At{i, -1, k, p.parts[k].of(line)}; };
    const auto word = [&](const wchar_t* t) { b.word(tr(t)); };
    const std::string& op = p.op;
    if (op == "if") {
        const bool call = at(1).text == "call";
        word(L"If"), b.condition(at(0)), b.word(L","), word(call ? L"run" : L"go to");
        b.target(at(2).text, [i](draw::Rect box) { pickJump(i, box); });
        if (call) word(L"and return");
    } else if (op == "set") {
        b.set(p, line);
    } else if (op == "set_flag" || op == "clear_flag") {
        word(op == "set_flag" ? L"Set flags" : L"Clear flags"), b.text(at(1), L"Flags", false), word(L"of");
        b.chip(nameOf(at(0).text.substr(0, at(0).text.find('('))).name, [a = at(0)](draw::Rect box) {
            refresh();
            std::string storage, to;
            if (pickPlace(For::Flags, a.text, storage, to, box)) put(a, to);
        });
    } else if (op == "fireweapon") {
        word(L"Fire"), b.wholeEntry(at(0), "weapons");
    } else if (op == "fireweapon_at") {
        word(L"Fire"), b.wholeEntry(at(1), "weapons"), word(L"at"), b.object(at(0));
    } else if (op == "create_unit" || op == "create_sprite") {
        const bool unit = op == "create_unit";
        word(unit ? L"Create" : L"Create sprite"), b.wholeEntry(at(0), unit ? "units" : "sprites");
        b.position(at(1), at(2));
        b.word(L","), word(L"for"), b.whole(at(3), Is::Player);
        if (!unit) b.word(L","), word(L"elevation"), b.whole(at(4), Is::Number);
    } else if (op == "issue_order") {
        word(L"Give order"), b.wholeEntry(at(0), "orders"), b.position(at(1), at(2));
    } else if (op == "give_unit") {
        word(L"Give"), b.object(at(0)), word(L"to"), b.whole(at(1), Is::Player);
    } else if (op == "transform") {
        word(L"Change type of"), b.object(at(0)), word(L"to"), b.wholeEntry(at(1), "units");
    } else if (op == "hide_unit" || op == "show_unit") {
        word(op == "hide_unit" ? L"Hide" : L"Show"), b.object(at(0));
    } else if (op == "imgul_on" || op == "imgol_on") {
        word(L"Add image"), b.wholeEntry(at(1), "images"), word(op == "imgol_on" ? L"on top of" : L"below"), b.object(at(0));
        word(L"at"), b.whole(at(2), Is::Number), b.word(L","), b.whole(at(3), Is::Number);
    } else if (op == "playfram") {
        word(L"Show frame"), b.whole(at(0), Is::Number);
        if (const auto e = is::pluginNumber(at(0).text, g.vars); e && e->kind == ExprKind::Number) out.parts.back().frame = int(e->number), out.parts.back().room = true;
    } else if (op == "print") {
        word(L"Print"), b.text(at(0), L"Message", true);
    } else {
        word(L"Print game string"), b.text(at(0), L"Name of string", false);
    }
    if (op == "fireweapon" || op == "fireweapon_at" || op == "create_unit" || op == "create_sprite") b.variables(p, s);
    return true;
}

// --- A new step ---

// The command of a new step: what it is about is picked first. False: canceled.
bool newPlugin(const std::string& op, std::string& line, draw::Rect box) {
    const auto entry = [&](const char* dat, std::string& v) { return sdlChoose(tr(Builder::titleOf(dat)), entryItems(dat), "0", v, box); };
    const auto unit = [&](std::string& v) { return sdlChoose(tr(L"Unit"), unitItems(), "unit", v, box); };
    const std::string own = " flingy.position_x flingy.position_y";
    std::string v, storage;
    line = op;
    if (op == "if" || op == "if call") {
        if ((v = pickCondition(box)).empty()) return false;
        return line = "if " + v + (op == "if" ? " goto " : " call ") + g.steps.start(g.anim), true;
    }
    if (op == "set") {
        if (!pickPlace(For::Write, "", storage, v, box)) return false;
        std::string any = "x", bad;  // (the place of the first line: a name that no variable has)
        while (g.vars.count(any)) any += "x";
        line = Builder::newSet("set global " + any + " = 0", storage, v, "0", bad);
        if (line.empty() && !bad.empty()) setMessage(widen(bad));
        return !line.empty();
    }
    if (op == "set_flag" || op == "clear_flag") return pickPlace(For::Flags, "", storage, v, box) && (line += " " + v + " 0x1", true);
    if (op == "fireweapon") return entry("weapons", v) && (line += " " + v, true);
    if (op == "fireweapon_at") return entry("weapons", v) && (line += " unit.target " + v, true);
    if (op == "create_unit") return entry("units", v) && (line += " " + v + own + " player", true);
    if (op == "create_sprite") return entry("sprites", v) && (line += " " + v + own + " player 4", true);
    if (op == "issue_order") return entry("orders", v) && (line += " " + v + own, true);
    if (op == "transform") return entry("units", v) && (line += " unit " + v, true);
    if (op == "imgul_on" || op == "imgol_on") return entry("images", v) && (line += " unit.target " + v + " 0 0", true);
    if (op == "give_unit") return unit(v) && (line += " " + v + " player", true);
    if (op == "hide_unit" || op == "show_unit") return unit(v) && (line += " " + v, true);
    const bool key = op == "print_stat_txt";
    if (!askLine(tr(key ? L"Name of string" : L"Message"), v, box, [&](const std::string& t) { return t.find('#') != t.npos ? narrow(tr(L"The text cannot contain #")) : is::pluginLine(op + " " + t, g.vars).problem; })) return false;
    return line += " " + v, true;
}
// The plugin is on, or the user turns it on now.
bool pluginOn() {
    if (dataExtras().scripts.plugin()) return true;
    if (!shellAskYesNo(tr(L"The game reads this step only with the plugin aice. Turn on aice?"), tr(L"IScript"), tr(L"Turn on aice"), tr(L"Cancel"))) return false;
    if (!modSetPlugin("aice", true)) return false;
    const int step = g.step;
    g.edits = -1, refresh();
    g.step = step < int(g.flow.size()) ? step : -1;
    return dataExtras().scripts.plugin();
}

}  // namespace scriptsview
