// CRIGs (portable, core.inc; included by views_classic_page.inc before the editor view): a Cosmonarchy map's trigger
// comment commands, under the selected Comment action of the Classic triggers page (core/cmbw.inc: modTab). The mod reads
// each line of a trigger's comment as a command ("kill Anywhere 2 * 5 true", "condition deaths ..."); this view shows
// each line as its command and arguments (stardraft::cmbw::crigCommands), each argument a chip: units, players and
// locations from lists, the other values typed. Add a command, delete one; each change is the comment's new text (one
// undo step). Lines that are not commands stay as they are (plain text).

inline std::vector<std::string> crigSplitLines(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text)
        if (c == '\n') out.push_back(cur), cur.clear();
        else if (c != '\r') cur += c;
    out.push_back(cur);
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

inline std::wstring ctCrigValueText(const std::string& kind, const std::string& v) {
    const Editor* ed = appState().ed.get();
    const bool number = !v.empty() && v.size() <= 6 && std::all_of(v.begin(), v.end(), [](char ch) { return ch >= '0' && ch <= '9'; });
    const int n = number ? std::atoi(v.c_str()) : -1;  // (6 digits at most: no overflow)
    if ((kind == "unit" || kind == "units") && number && ed && n < int(ed->unitTypes().size()) && !ed->unitTypes()[uint16_t(n)].name.empty())
        return unitDisplayName(n);
    if ((kind == "player" || kind == "players") && number) {
        const int p = n;
        if (p >= 1 && p <= 8) return tr(L"Player ") + std::to_wstring(p);
        static const std::map<int, const wchar_t*> named = {{0, L"none"}, {12, L"neutral"}, {13, L"current player"}, {14, L"allies"},
                                                            {15, L"enemies"}, {17, L"all players"}, {18, L"force 1"}, {19, L"force 2"},
                                                            {20, L"force 3"}, {21, L"force 4"}};
        if (auto it = named.find(p); it != named.end()) return tr(it->second);
    }
    if ((kind == "player" || kind == "players") && v == "*") return tr(L"all players");
    if (kind == "order" && number && ed) {
        static const GameData* namesFor = nullptr;
        static std::vector<std::string> names;
        if (namesFor != &ed->gameData()) names = stardraft::cmbw::orderNames(ed->gameData()), namesFor = &ed->gameData();
        if (n < int(names.size()) && !names[size_t(n)].empty()) return widen(names[size_t(n)]);
    }
    if (kind == "flag" && (v == "0" || v == "1" || v == "true" || v == "false")) return v == "1" || v == "true" ? tr(L"on") : tr(L"off");
    if (kind == "units" && v == "*") return tr(L"all units");
    return widen(v);
}

// The name of an argument as the program shows it: the mod's, and "variable" for the name of a variable (the mod's "name").
inline std::wstring crigArgLabel(const stardraft::cmbw::CrigCommand& c, size_t k) {
    return stardraft::cmbw::crigNamesVariable(c, k) ? std::wstring(tr(L"variable")) : widen(c.args[k].name);
}

// "Select on the map..." for a Cosmonarchy area or position (TRG-138): only a location with a name that the mod reads
// can be selected; it gives its name (quoted when it has a space). A position takes a point too: "(x y)" (Alt+click: the
// location there). `set` gets the value when the page is back.
inline void crigStartMapPick(bool position, const std::string& current, const std::wstring& what, std::function<void(const std::string&)> set) {
    const Editor* ed = appState().ed.get();
    if (!ed) return;
    gValueApplied = false;  // (the page goes: no next value)
    const auto named = std::make_shared<std::set<std::string>>(stardraft::cmbw::crigMapInfo(ed->chk(), 0).locations);  // (lower case)
    auto lower = [](std::string s) {
        for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    MapPickRequest r;
    r.kind = position ? MapPickKind::Point : MapPickKind::Location;
    r.what = what;
    r.locationOk = [named, lower](int loc) {
        const Editor* e = appState().ed.get();
        return e && named->count(lower(e->locationName(loc))) != 0;
    };
    const std::string cur = lower(current.size() >= 2 && current.front() == '"' && current.back() == '"' ? current.substr(1, current.size() - 2) : current);
    for (int li = 0; li < ed->locationCount(); ++li)
        if (ed->locationUsed(li) && li != kAnywhereLocation && lower(ed->locationName(li)) == cur) r.currentLocation = li;
    if (int x, y; position && parseMapPoint(current, x, y)) r.currentX = x, r.currentY = y;
    r.done = [set](const MapPickResult& m) {
        const Editor* e = appState().ed.get();
        if (!e) return;
        if (m.location < 0) return set("(" + std::to_string(m.x) + " " + std::to_string(m.y) + ")");
        std::string n = e->locationName(m.location);
        if (n.find_first_of(" \t") != std::string::npos) n = "\"" + n + "\"";
        set(n);
    };
    mapPickStart(std::move(r));
}

// One operand of a calculation that crigEditValue changes (CrigView's parts of a value), and what was picked for it.
struct CrigOperand {
    std::string text;        // ("": a new one)
    bool canRemove = false;  // (its list has Remove)
    enum { Set, Group, Remove } act = Set;  // (Group: "(text + 1)")
};

// The lines that the parts of a value take in the editor (the line of each part, from 0): a new line starts at an operator, or at
// one of format's values. From the letters, not from the font: the page needs the height before it paints.
// `viewW`: the width of the editor (all sizes in pixels).
inline int crigViewW(int viewW) { return std::min(viewW, scale(560)); }  // (the width of the editor in its pane)
inline int crigLabelW(int viewW) { return std::min(scale(150), viewW / 3); }
inline std::vector<int> crigPartLines(const std::string& text, const std::vector<stardraft::cmbw::CrigPart>& parts, int viewW) {
    using Part = stardraft::cmbw::CrigPart;
    const int lineW = viewW - crigLabelW(viewW) - scale(stardraft::kit::kFieldH + 4);  // (the add button has its place)
    std::vector<int> lines(parts.size());
    int x = 0, line = 0, depth = 0;
    for (size_t i = 0; i < parts.size();) {
        size_t end = i;
        int w = 0;
        do {
            depth += parts[end].kind == Part::Open ? 1 : parts[end].kind == Part::Close ? -1 : 0;
            w += parts[end].kind == Part::Open || parts[end].kind == Part::Close ? scale(10) : std::min(scale(int(parts[end].size) * 7 + 18), scale(266));
            ++end;
        } while (end < parts.size() && parts[end].kind != Part::Operator && (depth || parts[end - 1].kind == Part::Compare || parts[end].kind == Part::Close));
        if (x && x + w > lineW) ++line, x = 0;
        x += w;
        for (; i < end; ++i) lines[i] = line;
    }
    return lines;
}

// How many rows a command's line takes in its editor: its name, a row for each value (more for a long calculation), one for the rest.
inline int crigRowCount(const std::string& line, int viewW) {
    const auto l = stardraft::cmbw::parseCrigLine(line);
    if (!l.command) return 1;
    int rows = 1 + (!l.rest.empty() || l.command->readsMore);
    for (size_t k = 0; k < l.command->args.size(); ++k) {
        if (!stardraft::cmbw::crigArgShown(l, k)) continue;
        ++rows;
        if (k >= l.values.size()) continue;
        const auto parts = stardraft::cmbw::crigParts(l.values[k], l.command->args[k].kind);
        if (!parts.empty()) rows += crigPartLines(l.values[k], parts, viewW).back();
    }
    return rows;
}

inline std::vector<ListPickItem> crigCompareItems() {
    std::vector<ListPickItem> ops;
    for (auto [o, n] : std::initializer_list<std::pair<const char*, const wchar_t*>>{
             {">=", L"at least"}, {"<=", L"at most"}, {"==", L"exactly"}, {"!=", L"not"}, {">", L"more than"}, {"<", L"fewer than"}})
        ops.push_back({widen(o) + L"   " + tr(n), L"", o});
    return ops;
}

// Argument k of a command's line, from its list (units, players, locations, the mod's words) or typed; a bool toggles.
// The pickers open at `at` under `from`. False when nothing was picked. `mapSet` (an area or a position): its list has
// Select on the map..., and the value selected there goes to `mapSet` later (this returns false). `operand`: only this operand of the
// argument's calculation, not the argument (`l` stays).
inline bool crigEditValue(CtPageHost& h, const draw::View& from, draw::Point at, stardraft::cmbw::CrigLine& l, int k,
                          std::function<void(const std::string&)> mapSet = {}, int step = 0, CrigOperand* operand = nullptr) {
    if (!l.command || k < 0 || k >= int(l.command->args.size())) return false;
    const auto& arg = l.command->args[size_t(k)];
    while (int(l.values.size()) <= k) l.values.push_back(stardraft::cmbw::crigFirstValue(*l.command, l.command->args[l.values.size()]));
    std::string& v = operand ? operand->text : l.values[size_t(k)];
    const std::wstring title = crigArgLabel(*l.command, size_t(k));
    const Editor* ed = appState().ed.get();
    // (typed: the value pop-out's plain text, not the game text's dialog: the mod reads the line's bytes as they are)
    // `step` (the mouse wheel over the chip, SHL-142): nothing opens. A list takes its next (1) or previous (-1) value, but not
    // the rows that ask for more (type, select on the map, a value of the game); a number goes up or down by 1, with its operator and unit ("<= 5s") kept.
    auto pickOne = [&](const std::wstring& t, std::vector<ListPickItem> items, const std::string& current, const draw::View& f, draw::Point p, std::string& got) {
        if (!step) return h.pickOne(t, std::move(items), current, f, p, got);
        std::erase_if(items, [](const ListPickItem& it) { return !it.value.empty() && (it.value[0] == '\x01' || it.value[0] == '['); });
        const auto at = std::find_if(items.begin(), items.end(), [&](const ListPickItem& it) { return it.value == current; });
        if (at == items.end() || (step < 0 ? at == items.begin() : at + 1 == items.end())) return false;
        got = (at + step)->value;
        return true;
    };
    auto stepNumber = [&] {
        const size_t d = std::min(v.find_first_not_of("<>=! "), v.size()), end = std::min(v.find_first_not_of("0123456789", d), v.size());
        const std::string unit = v.substr(end);  // ("5s")
        if (end == d || end - d > 9 || (unit != "" && unit != "s" && unit != "ms")) return false;
        const int n = std::atoi(v.substr(d, end - d).c_str()) + step;
        if (n < 0) return false;
        v = v.substr(0, d) + std::to_string(n) + unit;
        return true;
    };
    auto typed = [&] {
        if (step) return arg.kind != "text" && arg.kind != "name" && stepNumber();
        const draw::Rect field{at.x, at.y - scale(2) - scale(stardraft::kit::kFieldH), at.x + scale(240), at.y - scale(2)};
        if (!shellEditValueBelow(const_cast<draw::View&>(from), field, title, v)) return false;
        if (arg.kind == "name" && v.find('"') == std::string::npos) {  // (a name is one word: a second one would be the next value)
            v.erase(0, v.find_first_not_of(" \t"));
            v.erase(v.find_last_not_of(" \t") + 1);
            std::replace(v.begin(), v.end(), ' ', '_');
        }
        v = stardraft::cmbw::crigTypedValue(arg.kind, v);  // (a text without its quotes gets them)
        return true;
    };
    // A choice from a list, with Type a value... first (its value: "\x01").
    const bool onMap = mapSet && (arg.kind == "area" || arg.kind == "position");
    // The player of a value of the game that was picked: "... [player_gas 13]" is asked for its player.
    auto getterPlayer = [&](std::string& value) {
        const std::string current = " 13]";
        if (value.size() < current.size() || value.compare(value.size() - current.size(), current.size(), current) != 0) return true;
        std::vector<ListPickItem> items = {{tr(L"Current player"), L"", "13"}};
        for (int p = 1; p <= 8; ++p) items.push_back(playerRow(p - 1, std::to_string(p)));
        std::string got;
        if (!pickOne(tr(L"Player"), std::move(items), "13", from, at, got)) return false;
        value.replace(value.size() - 3, 2, got);
        return true;
    };
    const std::string kind = stardraft::cmbw::crigArgKind(arg);
    // What is typed in the search is the last row ("Use value "5""), and Enter takes it when it is a number and `number`; the
    // value that is there is the first row when the list does not have it, so Enter keeps it. `before`: what the typed value goes after.
    auto pick = [&](std::vector<ListPickItem> items, bool number = false, const std::string& before = "") {
        if (step && number) return typed();
        const bool own = (!v.empty() || (kind == "values" && !operand)) && std::none_of(items.begin(), items.end(), [&](const ListPickItem& it) { return it.value == v; });
        items.insert(items.begin(), {tr(L"Type value\x2026"), L"", "\x01"});
        items[0].searchLabel = tr(L"Use value"), items[0].typedNumber = number;
        if (operand) {
            if (operand->canRemove) items.insert(items.begin() + 1, {tr(L"Remove"), L"", "\x01remove"});
            if (!v.empty() && v.front() != '"') items.insert(items.begin() + 1, {L"( )   " + std::wstring(tr(L"add in parentheses")), L"", "\x01group"});
        }
        items[0].fromSearch = [before, kind](const std::string& t) {
            const size_t a = t.find_first_not_of(" \t"), b = t.find_last_not_of(" \t");
            if (a == std::string::npos) return std::string();
            const bool op = std::string("<>=!").find(t[a]) != std::string::npos;  // (an operator typed with the time takes the place of the one there)
            return (op ? std::string() : before) + stardraft::cmbw::crigTypedValue(kind, t.substr(a, b - a + 1));
        };
        if (own) items.insert(items.begin(), {v.empty() ? std::wstring(tr(L"None")) : widen(v), L"", v});
        if (onMap) items.insert(items.begin() + 1 + own, {tr(L"Select on map\x2026"), L"", "\x01map"});  // (TRG-138)
        std::string got;
        if (!pickOne(title, std::move(items), v, from, at, got)) return false;
        if (got == "\x01map") {
            std::wstring what = widen(arg.name);
            if (!what.empty()) what[0] = wchar_t(towupper(what[0]));
            crigStartMapPick(arg.kind == "position", v, what + L": " + widen(stardraft::cmbw::crigTitle(*l.command)), mapSet);
            return false;
        }
        if (operand && (got == "\x01remove" || got == "\x01group")) return operand->act = got == "\x01remove" ? CrigOperand::Remove : CrigOperand::Group, true;
        if (got == "\x01") return typed();
        if (own && got == v) return true;
        if (!getterPlayer(got)) return false;
        v = got;
        return true;
    };
    // The map's variables ("$name": the variable's value when the trigger runs) that the value can be: with a number, for a text
    // the ones with a text, for var and format each.
    auto variables = [&] {
        using Info = stardraft::cmbw::CrigMapInfo;
        std::vector<ListPickItem> items;
        // (a calculation: the values of the game that it can have, "[player_minerals 13]"; a unit's only where the command has units)
        const bool ofUnits = kind == "amount" || kind == "amountquota";
        if (kind == "value" || kind == "values" || ofUnits)
            for (const auto& g : stardraft::cmbw::crigGetters()) {
                const std::string takes = g.args.empty() ? "" : g.args[0].kind;
                if (takes == "unit" && !ofUnits) continue;
                items.push_back({widen(stardraft::cmbw::crigTitle(g)), tr(L"Game values"), "[" + g.names.front() + (takes == "player" ? " 13]" : "]")});
            }
        if (!ed) return items;
        const Info info = stardraft::cmbw::crigMapInfo(ed->chk(), 0);
        for (const auto& [n, types] : info.variables) {
            const auto type = info.variableType(n);
            const bool any = kind == "value" || kind == "values" || (kind == "quota" && l.condition && l.command->names.front() == "var");
            if (!any && (kind == "text" ? type != Info::Text : type == Info::Text)) continue;
            items.push_back({widen("$" + n), tr(L"Variables"), "$" + n});
        }
        return items;
    };
    if (operand) return pick(variables(), true);
    // The name of the variable that the command sets or shows: one of the map's, or a new one.
    if (stardraft::cmbw::crigNamesVariable(*l.command, size_t(k)) && ed) {
        // (a name that the map does not have: typed in the search, it is a row that adds it. print_var makes no variable.)
        const bool makes = l.command->names.front() != "print_var";
        std::vector<ListPickItem> items = {{makes ? std::wstring(tr(L"New variable")) + L"\x2026" : std::wstring(tr(L"Type value\x2026")), L"", "\x01"}};
        if (makes) items[0].fromSearch = stardraft::cmbw::crigVariableName;
        for (const auto& [n, types] : stardraft::cmbw::crigMapInfo(ed->chk(), 0).variables) {
            items.push_back({widen(n), tr(L"Variables"), n});
            if (makes) items.back().kind = "variables";
        }
        if (items.size() == 1 && !makes) return typed();
        if (!v.empty() && std::none_of(items.begin(), items.end(), [&](const ListPickItem& it) { return it.value == v; })) items.insert(items.begin(), {widen(v), L"", v});
        std::string got;
        if (!pickOne(title, std::move(items), v, from, at, got)) return false;
        if (got == "\x01") return typed();
        v = got;
        return true;
    }
    // True or false, 0 or 1: a click changes it; with variables in the map, or right after the command is added, a list of the two and the variables.
    if (kind == "bool" || kind == "flag") {
        if (std::vector<ListPickItem> vars = variables(); !vars.empty() || v.find('$') != std::string::npos || gCtAdding || step) {
            const bool words = kind == "bool" || v == "true" || v == "false";
            vars.insert(vars.begin(), {{tr(L"on"), L"", words ? "true" : "1"}, {tr(L"off"), L"", words ? "false" : "0"}});
            return pick(std::move(vars));
        }
    }
    if (kind == "bool") {
        v = v == "true" || v == "1" ? "false" : "true";
        return true;
    }
    if (kind == "flag") {  // (a number that is 0 or 1: do_loop, show...; true and false as the map writes them)
        v = v == "1" ? "0" : v == "0" ? "1" : v == "true" ? "false" : v == "false" ? "true" : "1";
        return true;
    }
    if (kind == "order" && ed) {  // (the mod's orders by name)
        std::vector<ListPickItem> items;
        const std::vector<std::string> names = stardraft::cmbw::orderNames(ed->gameData());
        for (size_t i = 0; i < names.size(); ++i)
            if (!names[i].empty()) items.push_back(ofKind({numberedLabel(int(i), widen(names[i])), tr(L"Orders"), std::to_string(i)}, "orders"));
        for (ListPickItem& it : variables()) items.push_back(std::move(it));
        return pick(std::move(items));
    }
    if ((kind == "unit" || kind == "units") && ed) {
        std::vector<ListPickItem> items;
        if (kind == "units") {
            items.push_back({tr(L"All units"), tr(L"Groups"), "*"});
            for (const char* g : {"men", "buildings", "factories", "workers", "military", "combatants", "transports", "townhalls", "depots", "nodes",
                                  "terran", "protoss", "zerg", "askosi", "bloodsummon", "tech", "tech_tier", "factional"})
                items.push_back({widen(g), tr(L"Groups"), g});
        }
        for (ListPickItem& it : unitRows()) items.push_back(std::move(it));
        for (ListPickItem& it : variables()) items.push_back(std::move(it));
        return pick(std::move(items));
    }
    if (kind == "player" || kind == "players") {
        std::vector<ListPickItem> items;
        for (int p = 1; p <= 8; ++p) items.push_back(playerRow(p - 1, std::to_string(p)));
        if (arg.kind == "number") {  // (a player as a plain number: tyrannize, rescue_unit...; no groups; or a variable)
            items.push_back({tr(L"Neutral"), L"", "12"});
            for (ListPickItem& it : variables()) items.push_back(std::move(it));
            return pick(std::move(items));
        }
        for (auto [p, n] : std::initializer_list<std::pair<const char*, const wchar_t*>>{{"13", L"Current player"}, {"14", L"Allies"}, {"15", L"Enemies"},
                                                                                          {"12", L"Neutral"}, {"*", L"All players"}, {"18", L"Force 1"},
                                                                                          {"19", L"Force 2"}, {"20", L"Force 3"}, {"21", L"Force 4"}})
            items.push_back({tr(n), L"", p});
        for (ListPickItem& it : variables()) items.push_back(std::move(it));
        return pick(std::move(items));
    }
    // (a position: the map's locations as for an area (the mod takes a location's middle), or typed "(x y)")
    if ((arg.kind == "area" || arg.kind == "position") && ed) {
        std::vector<ListPickItem> items;
        const auto named = stardraft::cmbw::crigMapInfo(ed->chk(), 0).locations;  // (lower case; a nameless location has none)
        for (int li = 0; li < ed->locationCount(); ++li)
            if (ed->locationUsed(li)) {
                std::string n = ed->locationName(li), low = n;
                for (char& ch : low) ch = char(std::tolower(static_cast<unsigned char>(ch)));
                if (!named.count(low)) continue;
                if (n.find(' ') != std::string::npos) n = "\"" + n + "\"";  // (a name with spaces: quoted)
                items.push_back(ofKind({li == kAnywhereLocation ? widen(ed->locationName(li)) : numberedLabel(li + 1, widen(ed->locationName(li))), tr(L"Locations"), n}, "locations"));
            }
        return pick(std::move(items));
    }
    if (arg.kind == "equality") return pick({{tr(L"== (is)"), L"", "=="}, {tr(L"!= (is not)"), L"", "!="}});
    if (arg.kind == "quota" || arg.kind == "amountquota") {  // (the operator from a list, then the number typed or a variable: ">= 3", ">= $needed")
        const size_t sp = v == "*" ? std::string::npos : v.find_first_not_of("<>=! ");  // (a text too: == "Ready")
        const std::string op = sp == std::string::npos ? v : v.substr(0, sp), old = v;
        if (step && stepNumber()) return true;  // (the number; with a variable: the operator)
        std::string got;
        std::string cur = op;
        while (!cur.empty() && cur.back() == ' ') cur.pop_back();
        if (!pickOne(title, crigCompareItems(), cur, from, at, got)) return false;
        v = sp == std::string::npos ? "1" : old.substr(sp);
        std::vector<ListPickItem> vars = variables();
        // (the operator is picked already: Esc or a click outside keeps it, with the number that was there)
        if (const std::string number = v; !step && !(vars.empty() ? typed() : pick(std::move(vars), true))) v = number;
        v = got + " " + v;
        return true;
    }
    if (arg.kind == "text" && (arg.name == "filename" || arg.name == "path") && ed) {  // (a sound or music file of the map)
        std::vector<ListPickItem> items;
        for (const ArchiveFile& f : ed->archiveFiles()) {
            std::string ext = f.name.size() > 4 ? f.name.substr(f.name.size() - 4) : "";
            for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            if (ext != ".wav" && ext != ".ogg" && ext != ".mp3") continue;
            items.push_back({widen(f.name), tr(L"Files in the map"), f.name.find(' ') != std::string::npos ? "\"" + f.name + "\"" : f.name});
        }
        for (ListPickItem& it : variables()) items.push_back(std::move(it));
        return pick(std::move(items));
    }
    if (arg.kind == "number" && arg.name == "color_id" && ed) {  // (the mod's player colors by name)
        std::vector<ListPickItem> items;
        for (int i = 0, n = ed->colorCount(); i < n; ++i)
            items.push_back({numberedLabel(i, widen(ed->colorName(i))), tr(L"Colors"), std::to_string(i)});
        for (ListPickItem& it : variables()) items.push_back(std::move(it));
        return pick(std::move(items));
    }
    if (const auto& words = stardraft::cmbw::crigWordChoices(l.command->names.front(), arg.name); arg.kind == "word" && !words.empty()) {
        std::vector<ListPickItem> items;
        if (arg.name == "operation" || arg.name == "op") {  // (var and timer: the value goes with an operation that takes none, and comes back)
            static const std::map<std::string, const wchar_t*> named = {
                {"=", L"set"}, {"+=", L"add"}, {"-=", L"subtract"}, {"*=", L"multiply"}, {"/=", L"divide"}, {"%=", L"remainder"},
                {"+==", L"add, from 0 if new"}, {"-==", L"subtract, from 0 if new"}, {"*==", L"multiply, from 0 if new"},
                {"/==", L"divide, from 0 if new"}, {"%==", L"remainder, from 0 if new"}, {"floor", L"round down"}, {"ceil", L"round up"},
                {"|=", L"turn flags on"}, {"&=", L"keep only these flags"}, {"^=", L"switch flags"}, {"round", L"round to nearest"}, {"trunc", L"cut off decimals"}, {"toggle", L"switch 0 and 1"}, {"unset", L"remove"}};
            for (const std::string& w : words) {
                const auto it = named.find(w);
                items.push_back({widen(w) + (it == named.end() ? L"" : L"   " + std::wstring(tr(it->second))), L"", w});
            }
            std::string got;
            if (!pickOne(title, std::move(items), v, from, at, got)) return false;
            v = got;
            if (arg.name == "op") return true;
            if (!stardraft::cmbw::crigOperationHasValue(got)) l.values.resize(size_t(k) + 1);
            else if (int(l.values.size()) == k + 1 && k + 1 < int(l.command->args.size()))
                l.values.push_back(stardraft::cmbw::crigFirstValue(*l.command, l.command->args[size_t(k) + 1]));
            return true;
        }
        for (const std::string& w : words) items.push_back({widen(w), L"", w});
        return pick(std::move(items));
    }
    if (kind == "values") {  // (format's: a variable from the list goes after the ones that are there)
        if (step) return false;
        std::vector<ListPickItem> vars = variables();
        if (vars.empty()) return typed();
        if (!v.empty())
            for (ListPickItem& it : vars) it.value = v + " " + it.value;
        return pick(std::move(vars), true, v.empty() ? "" : v + " ");
    }
    // A number, a time (a variable: seconds), an amount: typed, or one of the map's variables. A time with an operator keeps it.
    if (stardraft::cmbw::crigTakesVariable(arg))
        if (std::vector<ListPickItem> vars = variables(); !vars.empty()) {
            std::string op;
            if (const size_t end = v.find_first_not_of("<>=! "); arg.kind == "timequota" && end != std::string::npos && end > 0) op = v.substr(0, end);
            for (ListPickItem& it : vars) it.value = op + it.value;
            return pick(std::move(vars), true, op);
        }
    return typed();
}

inline void ctCrigArgClick(CtPageHost& h, int k, const draw::View& from, draw::Rect r, int step) {
    const ClassicCrig* row = ctModelCrig(h.model());
    if (!row) return;
    auto set = [&h](const std::string& line) { ctSetCrigLine(h, line), h.buildEditor(); };  // (the details show it too)
    auto l = stardraft::cmbw::parseCrigLine(row->line);
    if (step && (!l.command || k >= int(l.command->args.size()))) return;  // (a text)
    if (!l.command) {  // a line of text: typed
        std::string v = row->line;
        if (h.editText(tr(L"Line of the comment"), tr(L"Line of the comment"), v)) set(v);
        return;
    }
    if (k == int(l.command->args.size())) {  // (the chip after the values: the rest of the line)
        std::string v = l.rest;
        if (!h.editText(tr(L"The rest of the command"), tr(L"The rest of the command"), v)) return;
        l.rest = v;
        return set(stardraft::cmbw::crigLineText(l));
    }
    // (Select on the map: the value goes into the same row when the page is back, if its line is the same)
    CtPageHost* hp = &h;
    const int sel = h.model().sel, kind = h.model().kind, entry = h.model().entry;
    const std::string old = row->line;
    auto mapSet = [hp, sel, kind, entry, old, k](const std::string& v) {
        const ClassicCrig* now = ctReselect(*hp, sel, kind, entry) ? ctModelCrig(hp->model()) : nullptr;
        if (!now || now->line != old) return setMessage(tr(L"Could not change the value. Its command no longer exists."));
        auto nl = stardraft::cmbw::parseCrigLine(now->line);
        if (!nl.command || k >= int(nl.command->args.size())) return;
        while (int(nl.values.size()) <= k) nl.values.push_back(stardraft::cmbw::crigFirstValue(*nl.command, nl.command->args[nl.values.size()]));
        nl.values[size_t(k)] = v;
        ctSetCrigLine(*hp, stardraft::cmbw::crigLineText(nl));
        hp->buildEditor();
        setMessage(tr(L"Selected ") + widen(v));
    };
    if (!crigEditValue(h, from, {r.left, r.bottom + scale(2)}, l, k, mapSet, step)) return;
    // A whole recolor line pasted into a value (Tools > Cosmonarchy > Recolor preview's Copy: "recolor (1 0.8 0.8 1 1) 2"):
    // the action is that line.
    stardraft::cmbw::RecolorValue rv;
    if (k < int(l.values.size()) && stardraft::cmbw::parseRecolorLine(l.values[size_t(k)], rv)) return set(l.values[size_t(k)]);
    set(stardraft::cmbw::crigLineText(l));
}

// What the game says of the selected command row's line in its Comment (crigCommentProblems): the action rows before it from
// the same Comment, then the row. Empty: nothing.
inline std::string ctCrigRowProblem(CtModel& m) {
    const ClassicAction* a = ctModelAction(m);
    const ClassicTrigger* t = ctModelSelectedMut(m);
    if (!a || a->type != kClassicCrigType || !a->crig) return {};
    std::vector<std::string> lines = {a->crig->line};
    for (int i = m.entry - 1; i >= 0; --i) {
        const ClassicAction& b = t->actions[size_t(i)];
        if (b.type != kClassicCrigType || !b.crig || b.depth != a->depth || b.flags != a->flags || b.crig->group != a->crig->group) break;
        lines.insert(lines.begin(), b.crig->line);
    }
    return stardraft::cmbw::crigCommentProblems(lines).back();
}

class CrigView final : public draw::View {
public:
    // The selected Comment action's page (nullptr: not shown); or the selected Cosmonarchy command's row (one line).
    void show(CtPageHost* h) {
        host_ = h;
        lines_.clear(), lineProblems_.clear();
        single_ = false;
        const Editor* ed = appState().ed.get();  // (the map's locations and units: the values' marks)
        info_ = ed && h ? stardraft::cmbw::crigMapInfo(ed->chk(), ed->unitTypes().size()) : stardraft::cmbw::CrigMapInfo{};
        if (ed && h) info_.orders = stardraft::cmbw::orderNames(ed->gameData()).size();
        if (!h) return invalidate();
        CtModel& m = h->model();
        if (const ClassicCrig* row = ctModelCrig(m)) {
            lines_ = {row->line}, single_ = true;
            lineProblems_ = {ctCrigRowProblem(m)};
            return invalidate();
        }
        const ClassicAction* a = ctModelAction(m);
        if (a && a->text) lines_ = crigSplitLines(m.strings.get(a->text)), lineProblems_ = stardraft::cmbw::crigCommentProblems(lines_);
        invalidate();
    }
    // The rows' height (a heading, a row per line, Add a command).
    static int heightFor(int lines) { return scale(stardraft::kit::kFormRowH) * (lines + 2) + scale(8); }
    // A command row's height: the heading, the command's name, a row for each of its values (and one for more).
    int rowHeight(int viewW) const {
        return scale(stardraft::kit::kFormRowH) * ((lines_.empty() ? 1 : crigRowCount(lines_[0], viewW)) + 1) + scale(8);
    }
    int lineCount() const { return int(lines_.size()); }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        surface_.begin();
        const int step = scale(stardraft::kit::kFormRowH), rowH = scale(stardraft::kit::kFieldH);
        c.text({0, 0, width(), rowH}, single_ ? tr(L"Command") : tr(L"Commands in this comment"), kText,
               draw::kMiddle);
        c.fill({0, rowH - 1, width(), rowH}, kBorder);
        int y = step;
        for (size_t i = 0; i < lines_.size(); ++i, y += step) {
            if (lines_[i].empty()) continue;
            const auto l = stardraft::cmbw::parseCrigLine(lines_[i]);
            const bool note = stardraft::cmbw::crigLooksLikeNote(lines_[i]);
            auto problem = [&](size_t k) { return note ? std::wstring() : widen(stardraft::cmbw::crigValueProblem(l, k, info_)); };
            const std::wstring restProblem = note ? std::wstring() : widen(stardraft::cmbw::crigRestProblem(l, info_));
            const std::wstring lineProblem = i < lineProblems_.size() ? widen(lineProblems_[i]) : std::wstring();
            int x = 0;
            const draw::Rect del{width() - rowH, y, width(), y + rowH};
            kitpaint::drawIconFace(c, del, UiIcon::Delete, kitpaint::Tone::Danger, false, surface_.hot(del));
            surface_.add({del, nullptr, [this, i] { deleteLine(int(i)); }, tr(L"Delete this command")});
            const int right = del.left - scale(8);
            if (!l.command) {  // plain text
                chip(c, x, y, right, tr(L"Text"), widen(lines_[i]), [this, i] { editPlain(int(i)); }, lineProblem);
                continue;
            }
            const std::wstring name = (l.condition ? L"condition " : L"") + widen(l.command->names.front());
            if (single_) {  // (a row: its name, then each value in a row of its own, as the editor's values)
                c.text({0, y, right, y + rowH}, name, kAccent, draw::kMiddle | draw::kEllipsis);
                const int labelW = crigLabelW(width());
                auto row = [&](const std::wstring& label, const std::wstring& value, std::function<void()> run, const std::wstring& bad = L"") {
                    y += step;
                    c.text({0, y, labelW - scale(6), y + rowH}, label, bad.empty() ? kDim : kBad, draw::kMiddle | draw::kEllipsis);
                    chip(c, labelW, y, width(), L"", value, std::move(run), bad);
                };
                for (size_t k = 0; k < l.command->args.size(); ++k) {
                    const auto& arg = l.command->args[k];
                    const bool given = k < l.values.size();
                    if (!stardraft::cmbw::crigArgShown(l, k)) continue;
                    if (const auto parts = given ? stardraft::cmbw::crigParts(l.values[k], arg.kind) : std::vector<stardraft::cmbw::CrigPart>{}; !parts.empty()) {
                        const std::wstring bad = problem(k);
                        c.text({0, y + step, labelW - scale(6), y + step + rowH}, crigArgLabel(*l.command, k), bad.empty() ? kDim : kBad, draw::kMiddle | draw::kEllipsis);
                        y = paintParts(c, labelW, y + step, int(i), int(k), l.values[k], parts, bad);
                        continue;
                    }
                    row(crigArgLabel(*l.command, k), given ? valueText(stardraft::cmbw::crigArgKind(arg), l.values[k]) : arg.optional ? L"\x2026" : L"?", [this, i, k] { editArg(int(i), int(k)); }, problem(k));
                }
                if (!l.rest.empty() || l.command->readsMore)
                    row(tr(L"more"), l.rest.empty() ? L"\x2026" : widen(l.rest), [this, i] { editRest(int(i)); }, restProblem);
                continue;
            }
            const int nw = c.measure(name) + scale(4);
            c.text({x, y, x + nw, y + rowH}, name, kAccent, draw::kMiddle);
            x += nw + scale(8);
            for (size_t k = 0; k < l.command->args.size() && x < right; ++k) {
                const auto& arg = l.command->args[k];
                const bool given = k < l.values.size();
                if (!stardraft::cmbw::crigArgShown(l, k)) continue;
                const std::wstring value = given ? valueText(stardraft::cmbw::crigArgKind(arg), l.values[k]) : arg.optional ? L"\x2026" : L"?";
                x = chip(c, x, y, right, crigArgLabel(*l.command, k), value, [this, i, k] { editArg(int(i), int(k)); }, problem(k));
            }
            if (!l.rest.empty() || l.command->readsMore)
                chip(c, x, y, right, tr(L"more"), l.rest.empty() ? L"\x2026" : widen(l.rest), [this, i] { editRest(int(i)); }, restProblem);
        }
        if (single_) return;  // (a row: the lists' Add adds commands)
        const draw::Rect addRow{0, y, std::min(width(), scale(320)), y + rowH};
        kitpaint::drawAddRowFace(c, addRow, tr(L"Add command"), surface_.hot(addRow));
        surface_.add({addRow, nullptr, [this] { addCommand(); }, tr(L"A Cosmonarchy command or condition, as a new line of the comment")});
    }

    bool mouse(const draw::MouseEvent& e) override {
        return e.kind == draw::MouseKind::DoubleClick || surface_.mouse(*this, e);  // (a second quick press on the same part does not delete a second line)
    }
    draw::Cursor cursor(draw::Point p) override { return surface_.cursor(p); }
    std::wstring tip(draw::Point p) override { return surface_.tip(p); }
    bool sameItem(draw::Point a, draw::Point b) const override { return surface_.sameItem(a, b); }

private:
    CtPageHost* host_ = nullptr;
    std::vector<std::string> lines_;
    std::vector<std::string> lineProblems_;  // crigCommentProblems: one for each line
    bool single_ = false;  // a Cosmonarchy command's row (its one line), not a Comment's lines
    kitui::Surface surface_;
    draw::Rect lastChip_{};
    stardraft::cmbw::CrigMapInfo info_;

    // An argument's chip at x (its name dim, its value in a box; `problem`: the value in red, the problem its tip); returns
    // the x after it.
    int chip(draw::Canvas& c, int x, int y, int right, const std::wstring& name, const std::wstring& value, std::function<void()> run,
             const std::wstring& problem = L"") {
        const int rowH = scale(stardraft::kit::kFieldH), pad = scale(6);
        const int lw = name.empty() ? 0 : c.measure(name) + scale(4);
        if (x + lw >= right) return x;
        c.text({x, y, x + lw, y + rowH}, name, kDim, draw::kMiddle);
        x += lw;
        const int vw = std::min(c.measure(value) + 2 * pad, std::max(scale(30), std::min(scale(260), right - x)));
        const draw::Rect r{x, y + scale(2), x + vw, y + rowH - scale(2)};
        kitpaint::drawChipFace(c, r, surface_.hot(r), false);
        c.text({r.left + pad, r.top, r.right - pad, r.bottom}, value, problem.empty() ? kAccent : kBad, draw::kMiddle | draw::kEllipsis);
        if (!problem.empty()) c.fill({r.left, r.bottom, r.right, r.bottom + scale(2)}, kBad);  // (a mark under it: its tip says why)
        surface_.add({r, nullptr, [this, r, run] { lastChip_ = r, run(); }, problem.empty() ? name : problem});
        return r.right + scale(10);
    }

    // A calculation's parts (crigParts), a chip for each operand and operator, then a button that adds one. Returns the last line's y.
    int paintParts(draw::Canvas& c, int left, int y, int i, int k, const std::string& text, const std::vector<stardraft::cmbw::CrigPart>& parts, const std::wstring& bad) {
        using Part = stardraft::cmbw::CrigPart;
        const int rowH = scale(stardraft::kit::kFieldH), step = scale(stardraft::kit::kFormRowH), gap = scale(4);
        const std::vector<int> lines = crigPartLines(text, parts, width());
        const int right = width() - rowH - gap;  // (the add button is always there)
        int x = left, line = 0;
        for (size_t p = 0; p < parts.size(); ++p) {
            if (lines[p] != line) line = lines[p], x = left, y += step;
            const std::string part = text.substr(parts[p].from, parts[p].size);
            if (parts[p].kind == Part::Open || parts[p].kind == Part::Close) {
                const std::wstring s = widen(part);
                const int w = c.measure(s);
                if (x + w <= right) c.text({x, y, x + w, y + rowH}, s, kText, draw::kMiddle);
                x += w + gap;
                continue;
            }
            x = chip(c, x, y, right, L"", part.empty() ? std::wstring(L">=") : widen(part), [this, i, k, p] { editPart(i, k, int(p)); }, bad) - scale(10) + gap;
        }
        const int addX = std::min(x, width() - rowH);
        const draw::Rect add{addX, y, addX + rowH, y + rowH};
        const bool values = stardraft::cmbw::parseCrigLine(lines_[size_t(i)]).command->args[size_t(k)].kind == "values";
        kitpaint::drawIconFace(c, add, UiIcon::Add, kitpaint::Tone::Normal, false, surface_.hot(add));
        surface_.add({add, nullptr, [this, add, i, k] { lastChip_ = add, editPart(i, k, -1); }, values ? tr(L"Add value") : tr(L"Add to calculation")});
        return y;
    }
    // Part `p` of the calculation that is value `k` of line `i`, from its list; -1: one more operand at its end.
    void editPart(int i, int k, int p) {
        namespace cm = stardraft::cmbw;
        if (!host_) return;
        auto l = cm::parseCrigLine(lines_[size_t(i)]);
        if (!l.command || k >= int(l.values.size())) return;
        std::string& text = l.values[size_t(k)];
        const std::string kind = l.command->args[size_t(k)].kind;
        const auto parts = cm::crigParts(text, kind);
        const draw::Point at{lastChip_.left, lastChip_.bottom + scale(2)};
        const std::wstring title = crigArgLabel(*l.command, size_t(k));
        if (p >= int(parts.size())) return;
        const std::string was = p < 0 ? std::string() : text.substr(parts[size_t(p)].from, parts[size_t(p)].size);
        if (p >= 0 && parts[size_t(p)].kind != cm::CrigPart::Value) {
            std::vector<ListPickItem> items = crigCompareItems();
            if (parts[size_t(p)].kind == cm::CrigPart::Operator) {
                items.clear();
                for (auto [o, n] : std::initializer_list<std::pair<const char*, const wchar_t*>>{
                         {"+", L"add"}, {"-", L"subtract"}, {"*", L"multiply"}, {"/", L"divide"}, {"%", L"remainder"}})
                    items.push_back({widen(o) + L"   " + tr(n), L"", o});
            }
            std::string got;
            if (!host_->pickOne(title, std::move(items), was.empty() ? ">=" : was, *this, at, got)) return;
            text = cm::crigSetPart(text, kind, size_t(p), got);
        } else {
            CrigOperand o;
            o.text = was, o.canRemove = p >= 0 && cm::crigCanRemovePart(text, kind, size_t(p));
            if (!crigEditValue(*host_, *this, at, l, k, {}, 0, &o)) return;
            if (o.act == CrigOperand::Remove) text = cm::crigRemovePart(text, kind, size_t(p));
            else if (o.text.empty()) return;
            else if (p < 0) text = cm::crigAddPart(text, kind, o.text);
            else text = cm::crigSetPart(text, kind, size_t(p), o.act == CrigOperand::Group ? "(" + o.text + " + 1)" : o.text);
        }
        lines_[size_t(i)] = cm::crigLineText(l);
        store();
    }

    // A value as the chip shows it: a unit's or a player's name, the rest as written.
    std::wstring valueText(const std::string& kind, const std::string& v) const { return ctCrigValueText(kind, v); }

    // The new lines into the comment (one undo step).
    void store() {
        // (a condition added to a Comment goes to the Conditions as a row of its own: the Comment can be gone then, and
        // buildEditor has cleared host_)
        CtPageHost* const h = host_;
        if (!h) return;
        if (single_) {  // the row's line (a deleted line: the row goes)
            CtModel& m = h->model();
            if (lines_.empty()) ctDeleteEntry(*h, ctModelCondition(m) ? 0 : 1, m.entry);
            else ctSetCrigLine(*h, lines_[0]);
            h->buildEditor();
            return;
        }
        std::string text;
        for (size_t i = 0; i < lines_.size(); ++i) text += (i ? "\r\n" : "") + lines_[i];
        CtModel& m = h->model();
        m.hold++;
        ctSetText(*h, 0, text);
        m.hold--;
        h->changed();
        h->buildEditor();
        h->entriesLaid();  // (the editor's height follows the lines: the page places its parts again)
    }
    void deleteLine(int i) {
        if (i < 0 || i >= int(lines_.size())) return;
        lines_.erase(lines_.begin() + i);
        store();
    }
    bool typed(const std::wstring& title, std::string& value) { return host_ && host_->editText(title, title, value); }
    void editPlain(int i) {
        std::string v = lines_[size_t(i)];
        if (typed(tr(L"Line of the comment"), v)) lines_[size_t(i)] = v, store();
    }
    void editRest(int i) {
        auto l = stardraft::cmbw::parseCrigLine(lines_[size_t(i)]);
        std::string v = l.rest;
        if (!typed(tr(L"The rest of the command"), v)) return;
        l.rest = v;
        lines_[size_t(i)] = stardraft::cmbw::crigLineText(l);
        store();
    }
    // A choice from a list; `typeIt` adds Type a value... (its value: "\x01").
    bool pick(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, bool typeIt, std::string& out) {
        if (!host_) return false;
        if (typeIt) items.insert(items.begin(), {tr(L"Type value\x2026"), L"", "\x01"});
        return host_->pickOne(title, std::move(items), current, *this, {lastChip_.left, lastChip_.bottom + scale(2)}, out);
    }
    void editArg(int i, int k) {
        auto l = stardraft::cmbw::parseCrigLine(lines_[size_t(i)]);
        if (!host_) return;
        // (Select on the map: the value goes into the same line of the same Comment when the page is back; this view is
        // made again by then, so the change goes through the page's model)
        CtPageHost* hp = host_;
        const int sel = hp->model().sel, kind = hp->model().kind, entry = hp->model().entry;
        const std::string old = lines_[size_t(i)];
        const bool single = single_;  // (a command's own row: its line; else a line of the Comment action's text)
        auto mapSet = [hp, sel, kind, entry, i, k, old, single](const std::string& v) {
            CtModel& m = hp->model();
            const bool there = ctReselect(*hp, sel, kind, entry);
            const ClassicCrig* row = there && single ? ctModelCrig(m) : nullptr;
            const ClassicAction* a = there && !single ? ctModelAction(m) : nullptr;
            std::vector<std::string> lines = row ? std::vector<std::string>{row->line}
                                             : a && a->text ? crigSplitLines(m.strings.get(a->text)) : std::vector<std::string>{};
            if (i >= int(lines.size()) || lines[size_t(i)] != old) return setMessage(tr(L"Could not change the value. Its command no longer exists."));
            auto nl = stardraft::cmbw::parseCrigLine(old);
            if (!nl.command || k >= int(nl.command->args.size())) return;
            while (int(nl.values.size()) <= k) nl.values.push_back(stardraft::cmbw::crigFirstValue(*nl.command, nl.command->args[nl.values.size()]));
            nl.values[size_t(k)] = v;
            if (single) {
                ctSetCrigLine(*hp, stardraft::cmbw::crigLineText(nl));
                hp->buildEditor();
                return setMessage(tr(L"Selected ") + widen(v));
            }
            lines[size_t(i)] = stardraft::cmbw::crigLineText(nl);
            std::string text;
            for (size_t n = 0; n < lines.size(); ++n) text += (n ? "\r\n" : "") + lines[n];
            m.hold++;
            ctSetText(*hp, 0, text);
            m.hold--;
            hp->changed();
            hp->buildEditor();
            hp->entriesLaid();
            setMessage(tr(L"Selected ") + widen(v));
        };
        if (!crigEditValue(*host_, *this, {lastChip_.left, lastChip_.bottom + scale(2)}, l, k, mapSet)) return;
        lines_[size_t(i)] = stardraft::cmbw::crigLineText(l);
        store();
    }
    void addCommand() {
        std::vector<ListPickItem> items;
        const auto& all = stardraft::cmbw::crigCommands();
        // The actions first, then each player's screen's, then the conditions (a search for "kill" finds the action kill
        // before the condition kills: the picker keeps the order of rows that match as well).
        std::vector<size_t> order;
        for (const char* kind : {"action", "local_action", "condition"})
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i].kind == kind) order.push_back(i);
        for (size_t i : order) {
            const auto& c = all[i];
            std::wstring args;
            for (size_t k = 0; k < c.args.size(); ++k) args += (args.empty() ? L"" : L", ") + crigArgLabel(c, k) + (c.args[k].optional ? L"?" : L"");
            const std::wstring section = c.kind == "condition" ? tr(L"Conditions") : c.kind == "local_action" ? tr(L"Actions for each player's screen") : tr(L"Actions");
            items.push_back({widen(c.names.front()) + (args.empty() ? L"" : L"   (" + args + L")"), section, std::to_string(i)});
        }
        lastChip_ = {0, height() - scale(stardraft::kit::kFormRowH), scale(320), height()};
        std::string got;
        if (!pick(tr(L"Add Cosmonarchy command"), std::move(items), "", false, got)) return;
        const size_t pickIndex = size_t(std::strtoul(got.c_str(), nullptr, 10));
        if (pickIndex >= all.size()) return;
        lines_.push_back(stardraft::cmbw::crigNewLine(all[pickIndex]));
        store();
    }
};
