// The Triggers pane's values (portable, core.inc): which pop-out a value opens and with what. A click on a value of a
// block (trigEditFlow, the pane's TrigPaneHost::editValue) opens the pop-out its type has: the list picker of the game's
// values (unit types with their icons, locations, switches, players, sounds, variables, triggers, the .dat entries, the
// game's texts, a set's buttons, a structure's properties), the value pop-out (core/views_value_pop.inc) for a number,
// a text, a text with values or colors, and a code, or the button pop-out; Tab in a pop-out applies the value and opens
// the next value's (Shift+Tab: the one before). A value block in a slot has its menu (another value from the game, or a
// number); a value of one unit can be picked on the map. The name at the top of a page and the variable form's fields
// open theirs too. Each program gives the pop-outs under a point of the pane (its coordinates): trigPopList,
// trigPopValue, trigPopValueBlock, trigPopButton and trigPopAdvance (main.cpp: the Windows ones; sdl_triggers.inc: the
// SDL program's), and trigPanePaintNow paints the pane at once.

bool trigPopList(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, draw::Point at, std::string& out);
bool trigPopValue(const ValuePopSpec& spec, draw::Point at, std::string& out);
std::string trigPopValueBlock(draw::Point at, const std::string& current);  // a value from the game: its id, or ""
bool trigPopButton(std::string& text, draw::Point at);  // a whole button (buttonToText's text): true when OK
int trigPopAdvance();  // Tab (+1) or Shift+Tab (-1) closed the last pop-out; 0 none (and it is 0 after the call)
void trigPopSetAdvance(int dir);  // (a pop-out of several steps: its Tab is the whole value's)
void trigPanePaintNow();
void trigEditText(TrigParamHit h, const std::string& value, bool number, bool wide);
// Changes a value of a block. The values whose type it gives (the variable that is set, the first value of a comparison)
// start over when their type is another one then.
template <class Change>
void trigChangeCall(TriggerCall& c, const TriggerDef& d, int changed, Change change) {
    const auto vars = trigVariables();
    std::vector<std::string> was;
    for (int i = 0; i < int(d.params.size()); ++i) was.push_back(triggerCallType(d, c, i, vars));
    change();
    for (int i = 0; i < int(std::min(d.params.size(), c.args.size())); ++i) {
        const std::string now = triggerCallType(d, c, i, vars);
        if (i == changed || now == was[size_t(i)]) continue;
        c.args[size_t(i)] = TriggerSet::newParam("", now).variable.initial;
        if (now == "UnitRef" && i < int(c.argBlocks.size())) c.argBlocks[size_t(i)].clear();  // (a value from the game is a number)
    }
    trigChanged();
}
void trigEditTextPart(TrigParamHit h);
void trigEditParam(TrigParamHit h);

// Where the pickers list a variable: with the block's parameters, its local variables or the project's variables.
const wchar_t* trigVariableSection(const TriggerNode& n) {
    const TriggerNode* t = trigSelected();
    if (t && std::any_of(t->params.begin(), t->params.end(), [&](const TriggerNode& p) { return &p == &n; })) return L"Parameters";
    return gTrigLocals && std::any_of(gTrigLocals->begin(), gTrigLocals->end(), [&](const TriggerNode& l) { return &l == &n; }) ? L"Local variables" : L"Variables";
}

// The per-player variables that hold `holds` (unit types, locations): a block takes the current player's value (GH#108).
std::vector<ListPickItem> trigPerPlayerItems(const std::string& holds) {
    std::vector<ListPickItem> items;
    for (const auto& [name, node] : trigVariables())
        if (node->variable.kind == TriggerVariable::Kind::PerPlayer && node->variable.holds == holds)
            items.push_back({widen(name) + tr(L" (the current player's)"), tr(L"Player arrays"), name});
        else if ((node->variable.kind == TriggerVariable::Kind::Number || node->variable.kind == TriggerVariable::Kind::Constant) && node->variable.holds == holds)
            items.push_back({widen(name), trigVariableSection(*node), name});
    return items;
}

// A list's item as a unit type, a location or a switch: the picker's rows (the lists of it, and of numbers), and then which
// item ("types[wave]").
std::vector<ListPickItem> trigListItems(const std::string& type) {
    std::vector<ListPickItem> items;
    for (const auto& [name, node] : trigVariables())
        if (node->variable.kind == TriggerVariable::Kind::Array && (node->variable.holds.empty() ? type != "Switch" : node->variable.holds == type)) items.push_back({widen(name) + L"[\x2026]", L"Lists", "\x01list:" + name});
    return items;
}
bool trigPickListItem(TriggerNode& t, const TrigListRef& ref, const std::string& now, draw::Point at, std::string& picked) {
    const std::string name = picked.substr(6);
    const auto vars = trigVariables();
    const auto it = vars.find(name);
    if (it == vars.end()) return false;
    ValuePopSpec spec;
    spec.type = "Number", spec.min = 0, spec.max = triggerListSize(it->second->variable, vars) - 1;
    spec.title = tr(L"Item of ") + widen(name) + L"   0\x2013" + std::to_wstring(spec.max);
    spec.inRepeat = trigInsideEffect(t, ref, "counter"), spec.inPlayerLoop = trigInsideEffect(t, ref, "curplayer");
    spec.initial = now.rfind(name + "[", 0) == 0 && now.back() == ']' ? now.substr(name.size() + 1, now.size() - name.size() - 2) : "0";
    std::string index;
    if (!trigPopValue(spec, at, index)) return false;
    picked = name + "[" + index + "]";
    return true;
}

// The variables a value of this type can use, as list items.
std::vector<ListPickItem> trigVariableItems(const std::string& type) {
    std::vector<ListPickItem> items;
    if (type == "DrawButtonTarget" || type == "DrawLabelTarget") {  // the parts of the drawings
        for (const EffectAt& e : elementNodes(gTE.set))
            for (const TriggerCall& c : e.node->actions)
                if (const TriggerDef* d = TriggerDef::find(c.def); d && d->param("name") >= 0 && !c.args[size_t(d->param("name"))].empty() && (type == "DrawLabelTarget" || c.def == "act.drawbutton"))
                    items.push_back({widen(c.args[size_t(d->param("name"))]), widen(e.node->name), e.node->name + "/" + c.args[size_t(d->param("name"))]});
        return items;
    }
    for (const auto& [name, node] : trigVariables()) {
        const auto k = node->variable.kind;
        const std::string& holds = node->variable.holds;
        if (TriggerSet::paramFixed(holds) || (holds == "Switch" && type != "NumberTarget" && type != "ListTarget")) continue;  // (no numbers)
        bool fits = false;
        if (type == "Flag" || type == "FlagTarget") fits = k == TriggerVariable::Kind::Flag;
        else if (type == "UnitTarget" || type == "UnitRef") fits = k == TriggerVariable::Kind::Unit;
        else if (type == "TimerTarget") fits = k == TriggerVariable::Kind::Timer;
        else if (type == "MenuTarget") fits = k == TriggerVariable::Kind::Menu;
        else if (type == "CardTarget") fits = k == TriggerVariable::Kind::Card;
        else if (type == "DrawingTarget") fits = k == TriggerVariable::Kind::Drawing;
        else if (type == "EffectTarget") fits = k == TriggerVariable::Kind::Effect;
        else if (type == "UnitGroupTarget") fits = k == TriggerVariable::Kind::UnitGroup;
        else if (type == "TextTarget") fits = k == TriggerVariable::Kind::Text;
        else if (k == TriggerVariable::Kind::UnitGroup || k == TriggerVariable::Kind::Code) fits = false;
        else if (type == "ListTarget") fits = k == TriggerVariable::Kind::Array || k == TriggerVariable::Kind::PerPlayer;
        else fits = k == TriggerVariable::Kind::Number || k == TriggerVariable::Kind::PerPlayer || k == TriggerVariable::Kind::Array ||
                    (k == TriggerVariable::Kind::Flag && type != "NumberTarget") || ((k == TriggerVariable::Kind::Constant || k == TriggerVariable::Kind::Timer) && type == "Number");
        if (fits) items.push_back({widen(name) + L"   " + trigVariableText(node->variable), trigVariableSection(*node), name});
        if (fits && node->variable.unitEachPlayer)  // (its name: the current player's unit)
            for (int p = 0; p < 8; ++p) {
                const std::string v = name + "[" + std::to_string(p) + "]";
                items.push_back({trigValueText("UnitRef", v), trigVariableSection(*node), v});
            }
    }
    // The block's own first: its parameters, then its local variables.
    const auto rank = [](const ListPickItem& i) { return i.section == L"Parameters" ? 0 : i.section == L"Local variables" ? 1 : 2; };
    std::stable_sort(items.begin(), items.end(), [&](const ListPickItem& a, const ListPickItem& b) { return rank(a) < rank(b); });
    return items;
}
// The variables that a value of a type takes (a player, a weapon): those for it first, then the numbers; none for another type.
std::vector<ListPickItem> trigTypedItems(const std::string& type) {
    std::vector<ListPickItem> items = trigVariableItems("Number");
    const auto vars = trigVariables();
    std::erase_if(items, [&](const ListPickItem& i) {
        const TriggerVariable& v = vars.at(i.value)->variable;
        return v.kind == TriggerVariable::Kind::Array || (!v.holds.empty() && v.holds != type);
    });
    std::stable_partition(items.begin(), items.end(), [&](const ListPickItem& i) { return vars.at(i.value)->variable.holds == type; });
    for (ListPickItem& i : trigListItems(type)) items.push_back(std::move(i));  // (then which item: trigPickListItem)
    return items;
}
// A location in a list: its number and its name (Anywhere: only its name).
std::wstring trigLocationRow(const Editor& ed, int i) {
    return i == kAnywhereLocation ? widen(ed.locationName(i)) : numberedLabel(i + 1, widen(ed.locationName(i)));
}
// The values of a type that are known when the map is built, for a default value.
std::vector<ListPickItem> trigTypeValues(const std::string& type) {
    std::vector<ListPickItem> items;
    const TriggerType* t = triggerType(type);
    if (!t) return items;
    if (type == "UnitType") {
        for (auto& it : unitRows()) items.push_back(std::move(it));
    } else if (type == "Location") {
        if (const Editor* ed = appState().ed.get())
            for (int i = 0; i < ed->locationCount(); ++i)
                if (ed->locationUsed(i) || i == kAnywhereLocation) items.push_back(ofKind({trigLocationRow(*ed, i), L"", std::to_string(i + 1)}, "locations"));
    } else if (t->picker == TriggerPicker::Switch) {
        for (int s = 1; s <= 256; ++s) items.push_back(ofKind({numberedLabel(s, trigValueText(type, std::to_string(s))), L"", std::to_string(s)}, "switches"));
    } else if (t->picker == TriggerPicker::Choice) {
        for (const auto& ch : t->choices)
            items.push_back(triggerPlayerType(type) ? playerOrGroupRow(ch.label, trigLabelText(ch.label), ch.code) : ListPickItem{trigLabelText(ch.label), L"", ch.code});
    } else if (t->picker == TriggerPicker::DatEntry) {
        dataLoadForProject();
        for (int e = 0; e < t->count; ++e)
            items.push_back(ofKind({numberedLabel(e, trigValueText(type, std::to_string(e))), L"", std::to_string(e), t->of, datHasIcons(t->of) ? e : -1}, t->of));
    }
    return items;
}
// "No unit type" or "no location", which only a typed variable can hold.
void trigAddNoValue(std::vector<ListPickItem>& items, const std::string& type) {
    if (type == "UnitType") items.insert(items.begin(), {tr(L"no unit type"), L"", "228"});
    if (type == "Location") items.insert(items.begin(), {tr(L"no location"), L"", "0"});
}

// A value block in a slot: replace it, or go back to a plain value.
void trigValueBlockMenu(TrigParamHit h) {
    TriggerCall* call = trigHitCall(h);
    const int slot = trigHitParam(h);
    if (!call || slot >= int(call->argBlocks.size()) || call->argBlocks[size_t(slot)].empty()) return;
    const draw::Point at{h.r.left, h.r.bottom};
    std::string choice;
    if (!trigPopList(L"Value", {{L"Another value from the game\x2026", L"", "1"}, {L"A number or variable instead\x2026", L"", "2"}}, "", at, choice)) return;
    const int pick = std::atoi(choice.c_str());
    if (pick == 1) {
        const std::string id = trigPopValueBlock(at, call->argBlocks[size_t(slot)][0].def);
        call = trigHitCall(h);
        if (call && !id.empty()) call->argBlocks[size_t(slot)] = {trigNewCall(*TriggerDef::find(id))}, trigChanged();
    } else if (pick == 2) {
        const TriggerDef* d = TriggerDef::find(call->def);
        const TrigScope scope(h.ref);  // (the block's local variables)
        const std::string type = triggerCallType(*d, *call, slot, trigVariables());
        const bool held = type != d->params[size_t(slot)].type && !triggerCallProperty(*d, call->args);  // (a typed variable's value: its own picker)
        call->argBlocks[size_t(slot)].clear();
        call->args[size_t(slot)] = held ? TriggerSet::newParam("", type).variable.initial : triggerTypeDefault(triggerParamType(*d, call->args, slot));
        trigChanged();
        trigPanePaintNow();
        h.bracket = false;
        if (held) return trigEditParam(h);
        trigEditText(h, call->args[size_t(slot)], true, false);
    }
}

// Opens a value's popover; Tab in it applies and opens the next value's, Shift+Tab the previous one's.
void trigEditFlow(TrigParamHit h) {
    for (int guard = 0; guard < 64; ++guard) {
        trigUnmark();
        gTP.focus = h, gTP.sel = h.ref;
        trigPaneRepaint();
        trigPopAdvance();  // (none yet)
        trigEditParam(h);
        const int dir = trigPopAdvance();
        trigPaneRepaint();
        trigPanePaintNow();
        if (!dir) return;
        const auto order = trigTabOrder(h.ref);
        int at = -1;
        for (size_t i = 0; i < order.size(); ++i)
            if (trigSameHit(order[i], h) || (at < 0 && order[i].param == h.param && order[i].inner.empty())) at = int(i);
        const int next = at + dir;
        if (at < 0 || next < 0 || next >= int(order.size())) return;
        h = order[size_t(next)];
    }
}

// A value's pop-out (`h` is a copy, see trigAddWithPicker).
bool unitPropsAsk(const std::wstring& title, bool percent, long long& n, int max) {
    std::vector<NumberAsk> ask{{title, percent ? L"%" : L"", double(n), 0, double(max), 0}};
    if (!shellAskNumbers(title, ask)) return false;
    n = (long long)ask[0].value;
    return true;
}
void trigEditParam(TrigParamHit h) {
    if (h.token != -1) return trigEditTextPart(h);
    if (h.bracket) return trigValueBlockMenu(h);
    const TrigScope scope(h.ref);  // (the block's local variables)
    TriggerNode* t = trigSelected();
    TriggerCall* call = trigHitCall(h);
    const int hp = trigHitParam(h);
    const TriggerDef* d = call ? TriggerDef::find(call->def) : nullptr;
    if (!d || hp >= int(d->params.size()) || hp >= int(call->args.size())) return;
    const TriggerParam& p = d->params[size_t(hp)];
    const auto scoped = trigVariables();
    const std::string typeName = triggerCallType(*d, *call, hp, scoped);
    const bool held = typeName != p.type && !triggerCallProperty(*d, call->args);  // (a value put in a typed variable, or compared with one)
    const TriggerType* type = triggerType(typeName);
    const std::string value = call->args[size_t(hp)];
    const draw::Point at{h.r.left, h.r.bottom};
    std::string picked;
    bool got = false;
    auto finish = [&](const std::string& v) {
        TriggerCall* c = trigHitCall(h);
        if (!c || hp >= int(c->args.size())) return;
        trigChangeCall(*c, *d, hp, [&] { c->args[size_t(hp)] = v; });
    };
    const auto other = [&](std::vector<ListPickItem>& items) {  // what else a typed variable takes
        if (!held) return;
        trigAddNoValue(items, typeName);
        if (typeName != "Switch") items.push_back({L"Type number or expression\x2026", L"Other", "\x01type"});
        items.push_back({L"A value from the game\x2026", L"Other", "\x01game"});
    };
    if (p.type == "DrawName") {  // a part of a drawing: the blocks that use it follow
        ValuePopSpec spec;
        spec.type = "Text", spec.title = tr(L"Name   the triggers use it"), spec.initial = value;
        if (!trigPopValue(spec, at, picked) || picked == value) return;
        if (picked.empty() || picked.find('/') != std::string::npos) return setMessage(tr(L"Type a name without the character /"));
        for (const TriggerCall& c : t->actions)
            if (const TriggerDef* o = TriggerDef::find(c.def); o && o->param("name") >= 0 && c.args[size_t(o->param("name"))] == picked)
                return setMessage(tr(L"Another part has this name: ") + widen(picked));
        TriggerCall* c = trigBlock(*t, h.ref);
        if (!c || hp >= int(c->args.size())) return;
        c->args[size_t(hp)] = picked;
        gTE.set.renamePart(t->name, value, picked);
        trigChanged();
        return;
    }
    if (p.type == "VarName") {  // a local variable's name: its uses follow
        ValuePopSpec spec;
        spec.type = "Text", spec.title = tr(L"Name   letters, digits and _"), spec.initial = value;
        if (!trigPopValue(spec, at, picked) || picked == value) return;
        const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; };
        if (picked.empty() || !letter(picked[0]) || !std::all_of(picked.begin(), picked.end(), [&](char c) { return letter(c) || std::isdigit(static_cast<unsigned char>(c)); }))
            return setMessage(tr(L"Use only letters, digits and _ in a variable's name"));
        if (scoped.count(picked)) return setMessage(tr(L"Another parameter or variable has this name: ") + widen(picked));
        std::vector<TriggerCall>* list = trigResolve(*t, h.ref.list);
        if (list && h.ref.index >= 0 && h.ref.index < int(list->size())) {  // (a later one, or one in a block after it)
            const auto later = TriggerSet::localsIn(std::vector<TriggerCall>(list->begin() + h.ref.index + 1, list->end()));
            if (std::any_of(later.begin(), later.end(), [&](const TriggerNode& l) { return l.name == picked; }))
                return setMessage(tr(L"Another parameter or variable has this name: ") + widen(picked));
        }
        if (list && h.ref.index >= 0) TriggerSet::renameLocal(*list, size_t(h.ref.index), picked, scoped.count(value) > 0), trigChanged();
        return;
    }
    if (typeName == "UnitProperties") {  // a list of the properties: a click on a state turns it on or off, on a value asks for it
        auto fields = unitPropsRead(value);
        for (;;) {
            std::string pick;
            std::vector<ListPickItem> items = unitPropsItems(fields);
            markNewChoices(items, typeName, "");
            const bool picked = trigPopList(tr(L"Unit properties"), items, "", at, pick);
            if (const int dir = trigPopAdvance()) return trigPopSetAdvance(dir);  // (Tab, Shift+Tab: the next value, nothing picked)
            if (!picked) return;
            choiceTaken(typeName, pick);
            unitPropsPicked(fields, pick);
            finish(unitPropsValue(fields));  // (each change at once: Esc keeps them)
            trigPanePaintNow();
        }
    }
    if (!type || type->picker == TriggerPicker::Unclear) {
        setMessage(L"\"" + widen(p.name) + tr(L"\" has no clear type yet (") + widen(typeName) + tr(L"). Type it as a number."));
        return trigEditText(h, value, true, false);
    }
    if (p.type == "GameString") {  // the game's texts (stat_txt.tbl), as on the Strings tab
        dataLoadForProject();
        std::vector<ListPickItem> items = entryItems("strings", true);
        for (auto& it : trigVariableItems("Number")) items.push_back(it);
        if (trigPopList(L"Search: game text (or a variable)", items, value, at, picked) && picked != value) finish(picked);
        return;
    }
    if (p.type == "ButtonIndex") {  // the set's buttons, as the Buttons tab lists them; a new one at the end
        const int sp = d->param("set");
        const std::string set = sp >= 0 ? call->args[size_t(sp)] : "";
        std::vector<ListPickItem> items;
        size_t count = 0;
        if (trigIsNumberText(set) && std::atoi(set.c_str()) < ButtonSets::kSets) {
            dataLoadForProject();
            const auto& bs = dataExtras().buttons.set(std::atoi(set.c_str()));
            count = bs.size();
            const std::wstring group = tr(L"Buttons of ") + buttonSetName(std::atoi(set.c_str()));
            for (size_t i = 0; i < bs.size(); ++i) items.push_back({buttonRowTextFrom(bs[i], bs[i].enabledString ? statString(bs[i].enabledString) : L""), group, std::to_string(i), "icons", int(bs[i].icon)});
        }
        items.push_back({L"+ A new button", L"Buttons", std::to_string(count)});
        for (auto& it : trigVariableItems("Number")) items.push_back(it);
        if (!trigPopList(L"Search: button", items, value, at, picked) || picked == value) return;
        finish(picked);
        // A button not set up yet starts as the one it replaces.
        const int bp = d->param("button");
        TriggerCall* c = trigHitCall(h);
        if (c && bp >= 0 && trigIsNumberText(picked) && trigIsNumberText(set) && std::atoi(set.c_str()) < ButtonSets::kSets &&
            c->args[size_t(bp)] == d->params[size_t(bp)].def) {
            const auto& bs = dataExtras().buttons.set(std::atoi(set.c_str()));
            if (size_t(std::atoi(picked.c_str())) < bs.size()) c->args[size_t(bp)] = buttonToText(bs[size_t(std::atoi(picked.c_str()))]), trigChanged();
        }
        return;
    }
    switch (type->picker) {
    case TriggerPicker::Property: {
        // Grouped as the properties are (Health, State, ... or the .dat's sections), Advanced last; each says its type.
        std::vector<ListPickItem> items, advanced;
        std::vector<std::string> groups;
        // (Change a unit's property: not the properties that a block only reads, except the one that it has: TRG-255)
        const auto offered = [&](const TriggerProperty& pr) { return d->id != "act.unitprop" || triggerPropertyWritable(pr) || pr.code == value; };
        for (const auto& pr : triggerProperties(type->of))
            if (!pr.advanced && std::find(groups.begin(), groups.end(), pr.group) == groups.end()) groups.push_back(pr.group);
        for (const auto& g : groups)
            for (const auto& pr : triggerProperties(type->of))
                if (!pr.advanced && pr.group == g && offered(pr)) {
                    const TriggerType* vt = triggerType(pr.type);
                    items.push_back({trigLabelText(pr.label) + L"   \x2192 " + (vt ? trigLabelText(vt->label) : widen(pr.type)), tr(widen(g)), pr.code});
                }
        for (const auto& pr : triggerProperties(type->of))
            if (pr.advanced) advanced.push_back({trigLabelText(pr.label) + L"   \x2192 " + widen(pr.code), tr(L"Advanced (eudplib names)"), pr.code});
        items.insert(items.end(), advanced.begin(), advanced.end());
        // An own block's parameters that say which property, first.
        std::vector<ListPickItem> params;
        for (const auto& pn : t->params)
            if (TriggerSet::paramType(pn) == typeName) params.push_back({widen(pn.name), L"Parameters", TriggerDef::kOwnParam + pn.name});
        items.insert(items.begin(), params.begin(), params.end());
        markNewChoices(items, typeName, value);
        got = trigPopList(tr(L"Search ") + widen(triggerStructureLabel(type->of)) + tr(L"'s properties"), items, value, at, picked);
        if (got) choiceTaken(typeName, picked);
        if (got && picked != value) {
            // The values whose type follows this property start over when their type changes.
            if (TriggerCall* c = trigHitCall(h)) {
                std::vector<std::string> before = c->args;
                c->args[size_t(hp)] = picked;
                for (size_t i = 0; i < d->params.size() && i < c->args.size(); ++i)
                    if (d->params[i].type == "ValueOf:" + p.name && triggerParamType(*d, before, int(i)) != triggerParamType(*d, c->args, int(i)))
                        c->args[i] = triggerTypeDefault(triggerParamType(*d, c->args, int(i)));
                // Adding to something that is not a number makes no sense: set it.
                const int mod = d->param("mod");
                const TriggerProperty* pr = triggerCallProperty(*d, c->args);
                if (mod >= 0 && pr && pr->type != "Number") c->args[size_t(mod)] = "SetTo";
                const int cmp = d->param("cmp");  // and yes / no is compared with exactly or not
                if (cmp >= 0 && pr && pr->type == "YesNo" && c->args[size_t(cmp)] != "!=") c->args[size_t(cmp)] = "==";
                trigChanged();
            }
            return;
        }
        break;
    }
    case TriggerPicker::DatEntry: {
        std::vector<ListPickItem> items = trigTypedItems(typeName);
        dataLoadForProject();  // the icons come from the project's .dat tables
        const bool icons = datHasIcons(type->of);
        for (int i = 0; i < type->count; ++i) {
            const std::wstring name = entryName(type->of, i);
            items.push_back({numberedLabel(i, name.empty() ? L"(unnamed)" : name), L"All, by number", std::to_string(i), type->of, icons ? i : -1, L"", L"", type->of});
        }
        other(items);
        got = trigPopList(tr(L"Search: ") + trigLabelText(type->label) + tr(L" (or a variable)"), items, value, at, picked);
        break;
    }
    case TriggerPicker::Choice: {
        std::vector<ListPickItem> items;
        for (const auto& ch : type->choices) {
            if (typeName == "TextPlace" && ch.code.rfind("line", 0) == 0) {  // the message lines: a section of their own
                const int n = std::atoi(ch.code.c_str() + 4) + 1;
                items.push_back({tr(L"line ") + std::to_wstring(n), tr(L"On a specific line"), ch.code});
                continue;
            }
            if (typeName == "TextPlace" && ch.code == "middle") {  // the error line, in the middle of the screen: line 12
                items.push_back({tr(L"line 12 (center of the screen)"), tr(L"On a specific line"), ch.code});
                continue;
            }
            items.push_back(triggerPlayerType(typeName) ? playerOrGroupRow(ch.label, trigLabelText(ch.label), ch.code) : ListPickItem{trigLabelText(ch.label), L"", ch.code});
        }
        if (typeName == "YesNo")
            for (auto& it : trigVariableItems("Flag")) items.push_back(it);
        if (typeName == "AIScript") {  // the project's own AI scripts first (the AI scripts workspace), by ID
            std::vector<ListPickItem> mine;
            for (const auto& [name, id] : aiProjectScripts()) mine.push_back({widen(name) + L"   (" + widen(id) + L")", L"This project's AI scripts", id});
            items.insert(items.begin(), mine.begin(), mine.end());
        }
        const bool player = triggerPlayerType(typeName);
        if (player) {  // a player can also be a number: a variable, a typed value, or a value from the game (Player 1 is 0)
            // An own block's player parameters first; the other numbers after the players.
            const auto vars = trigVariables();
            size_t front = 0;
            for (auto& it : trigTypedItems("Player"))
                if (vars.count(it.value) && vars.at(it.value)->variable.holds == "Player") items.insert(items.begin() + int(front++), it);
                else items.push_back(it);
            items.push_back({L"Type number or expression\x2026", L"Other", "\x01type"});
            items.push_back({L"A value from the game\x2026", L"Other", "\x01game"});
        }
        markNewChoices(items, typeName, value);
        got = trigPopList(trigLabelText(type->label), items, value, at, picked);
        if (got) choiceTaken(typeName, picked);
        break;
    }
    case TriggerPicker::UnitType:
    case TriggerPicker::UnitFilter: {
        std::vector<ListPickItem> items;
        if (type->picker == TriggerPicker::UnitFilter)
            for (int g = 229; g <= 232; ++g) items.push_back({trigUnitGroupName(g), L"Groups", std::to_string(g)});
        for (auto& it : trigPerPlayerItems("UnitType")) items.push_back(it);
        // Each player's value of a player array of unit types, and the number variables (GitHub #140).
        for (const auto& [name, node] : trigVariables()) {
            const auto k = node->variable.kind;
            if (k == TriggerVariable::Kind::PerPlayer && node->variable.holds == "UnitType")
                for (int p = 0; p < 8; ++p) {
                    wchar_t label[160];
                    std::swprintf(label, 160, tr(L"%ls of Player %d"), widen(name).c_str(), p + 1);
                    items.push_back({label, L"Player arrays", name + "[" + std::to_string(p) + "]"});
                }
            else if ((k == TriggerVariable::Kind::Number || k == TriggerVariable::Kind::Constant) && node->variable.holds.empty())
                items.push_back({widen(name), trigVariableSection(*node), name});
        }
        for (auto& it : trigListItems("UnitType")) items.push_back(it);
        for (auto& it : unitRows()) items.push_back(std::move(it));
        other(items);
        got = trigPopList(L"Search unit types", items, value, at, picked);
        break;
    }
    case TriggerPicker::Location: {
        std::vector<ListPickItem> items;
        if (const Editor* ed = appState().ed.get())
            for (int i = 0; i < ed->locationCount(); ++i)
                if (ed->locationUsed(i) || i == kAnywhereLocation) items.push_back(ofKind({trigLocationRow(*ed, i), L"", std::to_string(i + 1)}, "locations"));
        for (auto& it : trigPerPlayerItems("Location")) items.insert(items.begin(), it);
        items.insert(items.begin(), {tr(L"Select on map\x2026"), L"", "\x01map"});  // (TRG-134)
        for (const auto& [name, node] : trigVariables())  // (a number that holds a location, or a list's item)
            if (node->variable.kind == TriggerVariable::Kind::Number && node->variable.holds.empty()) items.push_back({widen(name), trigVariableSection(*node), name});
        for (auto& it : trigListItems("Location")) items.push_back(it);
        other(items);
        got = trigPopList(L"Search map locations", items, value, at, picked);
        if (got && picked == "\x01map") return trigStartLocationPick(h.ref, h.param, h.inner);
        break;
    }
    case TriggerPicker::Switch: {
        std::vector<ListPickItem> items = trigPerPlayerItems("Switch");  // (an own block's parameters)
        for (int i = 1; i <= 256; ++i) {
            items.push_back(ofKind({numberedLabel(i, trigValueText("Switch", std::to_string(i))), L"", std::to_string(i)}, "switches"));
        }
        for (auto& it : trigListItems("Switch")) items.push_back(it);
        other(items);
        got = trigPopList(L"Switch number", items, value, at, picked);
        break;
    }
    case TriggerPicker::Sound: {
        std::vector<ListPickItem> items;
        for (const auto& s : trigSoundFiles()) items.push_back({widen(s.path), s.map ? L"Map sounds" : L"Game sounds", s.path});
        if (items.empty()) {
            setMessage(L"There are no sounds. Type the path of a sound.");
            return trigEditText(h, value, false, true);
        }
        got = trigPopList(L"Search sounds", items, value, at, picked);
        break;
    }
    case TriggerPicker::Picture: {
        std::vector<ListPickItem> items;
        for (const auto& m : projectMedia().pictures) items.push_back({widen(m.name), L"", m.name});
        if (items.empty()) {
            setMessage(L"The project has no pictures. Add them on the Elements tab.");
            return;
        }
        got = trigPopList(L"Search pictures", items, value, at, picked);
        break;
    }
    case TriggerPicker::MusicTrack:
    case TriggerPicker::DotImage: {  // the project's music tracks or dot images (the Assets workspace), by name
        const bool track = type->picker == TriggerPicker::MusicTrack;
        std::vector<ListPickItem> items;
        if (track)
            for (const auto& m : projectMedia().tracks) items.push_back({widen(m.name), L"", m.name});
        else
            for (const auto& m : projectMedia().images) items.push_back({widen(m.name), L"", m.name});
        if (items.empty()) {
            setMessage(track ? L"The project has no music tracks. Add them in the Assets workspace." : L"The project has no dot images. Add them in the Assets workspace.");
            return;
        }
        got = trigPopList(track ? L"Search music tracks" : L"Search dot images", items, value, at, picked);
        break;
    }
    case TriggerPicker::Variable: {
        auto items = trigVariableItems(typeName);
        if (typeName == "EffectTarget") {  // the effects of the Elements workspace, or a new one
            for (auto& it : items) it.label = widen(it.value), it.section = tr(L"Effects");
            items.push_back({tr(L"New effect"), L"", "\x01new"});
            got = trigPopList(L"Search effects", items, value, at, picked);
            if (!got || picked != "\x01new") break;
            const std::string name = effectAdd();
            if (name.empty()) return;
            finish(name);
            if (const EffectAt e = effectNamed(name); e.node && !gTrigEditOverride) trigGoTo(e.path);
            return;
        }
        if (items.empty()) {
            setMessage(typeName == "DrawingTarget" ? L"There is no element. Add one on the Elements tab." : typeName == "DrawButtonTarget" ? L"There is no button. Add one on the Elements tab." : typeName == "DrawLabelTarget" ? L"There is no label. Add one on the Elements tab." : typeName == "TimerTarget" ? L"There is no timer. Add one in Definitions." : typeName == "MenuTarget" ? L"There is no text menu. Add one in Definitions." : typeName == "CardTarget" ? L"There is no command card. Add one in Definitions." : L"There is no variable of this kind. Right-click Definitions, then New variable.");
            return;
        }
        got = trigPopList(L"Search variables", items, value, at, picked);
        // Arrays and per-player values: say which one (name[index]).
        if (got && p.type == "NumberTarget")
            if (const auto vars = trigVariables(); vars.count(picked) && vars.at(picked)->variable.kind == TriggerVariable::Kind::Array) {
                finish(picked + "[0]");
                return trigEditText(h, picked + "[0]", false, false);
            }
        break;
    }
    case TriggerPicker::Trigger: {
        std::vector<ListPickItem> items;
        std::function<void(const TriggerNode&, const std::wstring&)> add = [&](const TriggerNode& n, const std::wstring& where) {
            if (n.kind == TriggerNode::Kind::Trigger) items.push_back({widen(n.name), where, n.name});
            const std::wstring inner = n.kind == TriggerNode::Kind::Folder ? widen(n.name) : where;
            for (const auto& c : n.children) add(c, inner);
        };
        if (!gTE.set.roots.empty()) add(gTE.set.roots[0], L"Definitions");
        if (items.empty()) {
            setMessage(L"There are no triggers in Definitions. Right-click Definitions, then New trigger.");
            return;
        }
        got = trigPopList(L"Search triggers", items, value, at, picked);
        break;
    }
    case TriggerPicker::UnitRef: {
        std::vector<ListPickItem> items;
        if (trigInUnitLoop(*t, h.ref.list)) items.push_back({L"the unit", trigOnTarget(*t, h.ref.list) ? L"Target" : L"For each unit", "the unit"});
        items.push_back({L"the next created unit", L"Created", "the next created unit"});
        for (const auto& item : trigVariableItems("UnitRef")) items.push_back({trigValueText("UnitRef", item.value), item.section == L"Variables" ? L"Unit variables" : item.section, item.value});
        if (held) items.push_back({tr(L"no unit"), L"", ""});
        items.push_back({L"Select on map\x2026", L"Map", "\x01pick"});
        got = trigPopList(L"One unit", items, value, at, picked);
        if (got && picked == "\x01pick") return trigStartUnitPick(h.ref, h.param, h.inner);
        break;
    }
    case TriggerPicker::Number: return trigEditText(h, value, true, false);
    case TriggerPicker::Text:
    case TriggerPicker::Code: return trigEditText(h, value, false, true);
    case TriggerPicker::Button: {
        std::string v = value;
        if (trigPopButton(v, at)) finish(v);
        return;
    }
    case TriggerPicker::Unclear: break;
    }
    if (got && picked.rfind("\x01list:", 0) == 0) got = trigPickListItem(*t, h.ref.list, value, at, picked);
    if (got && picked == "\x01type") return trigEditText(h, value, false, false);
    if (got && picked == "\x01game") {
        const std::string id = trigPopValueBlock(at, "");
        if (TriggerCall* c = trigHitCall(h); c && !id.empty() && hp < int(c->argBlocks.size())) c->argBlocks[size_t(hp)] = {trigNewCall(*TriggerDef::find(id))}, trigChanged();
        return;
    }
    if (got) finish(picked);
}

// The .dat field of a property that a widget can show ("" when none).
std::pair<std::string, std::string> trigPropertyDatField(const TriggerProperty& p) {
    static const std::map<std::pair<std::string, std::string>, std::pair<std::string, std::string>> fields = {
        {{"Weapon", "minRange"}, {"weapons", "Minimum Range"}},
        {{"Weapon", "maxRange"}, {"weapons", "Maximum Range"}},
        {{"Weapon", "splashInnerRadius"}, {"weapons", "Inner Splash Range"}},
        {{"Weapon", "splashMiddleRadius"}, {"weapons", "Medium Splash Range"}},
        {{"Weapon", "splashOuterRadius"}, {"weapons", "Outer Splash Range"}},
        {{"Weapon", "damage"}, {"weapons", "Damage Amount"}},
        {{"Weapon", "damageBonus"}, {"weapons", "Damage Bonus"}},
        {{"Weapon", "damageFactor"}, {"weapons", "Damage Factor"}},
        {{"Weapon", "damageType"}, {"weapons", "Weapon Type"}},
        {{"Weapon", "cooldown"}, {"weapons", "Weapon Cooldown"}},
        {{"Weapon", "attackAngle"}, {"weapons", "Attack Angle"}},
        {{"Weapon", "launchSpin"}, {"weapons", "Launch Spin"}},
        {{"Weapon", "forwardOffset"}, {"weapons", "Forward Offset"}},
        {{"Weapon", "verticalOffset"}, {"weapons", "Upward Offset"}},
        {{"TrgUnit", "unitBoundsL"}, {"units", "Unit Size Left"}},
        {{"TrgUnit", "unitBoundsT"}, {"units", "Unit Size Up"}},
        {{"TrgUnit", "unitBoundsR"}, {"units", "Unit Size Right"}},
        {{"TrgUnit", "unitBoundsB"}, {"units", "Unit Size Down"}},
        {{"TrgUnit", "startDirection"}, {"units", "Unit Direction"}},
        {{"TrgUnit", "seekRange"}, {"units", "Target Acquisition Range"}},
        {{"TrgUnit", "sightRange"}, {"units", "Sight Range"}},
        {{"Flingy", "topSpeed"}, {"flingy", "Speed"}},
        {{"Flingy", "acceleration"}, {"flingy", "Acceleration"}},
        {{"Flingy", "haltDistance"}, {"flingy", "Halt Distance"}},
        {{"Flingy", "turnSpeed"}, {"flingy", "Turn Radius"}},
    };
    const auto it = fields.find({p.structure, p.code});
    return it != fields.end() ? it->second : std::pair<std::string, std::string>{};
}

// A block's value typed in the pop-out.
void trigEditText(TrigParamHit h, const std::string& value, bool, bool) {
    TriggerNode* t = trigSelected();
    TriggerCall* call = trigHitCall(h);
    const int hp = trigHitParam(h);
    const TriggerDef* d = call ? TriggerDef::find(call->def) : nullptr;
    if (!d || hp < 0 || hp >= int(d->params.size())) return;
    const TrigScope scope(h.ref);  // (the block's local variables)
    const TriggerParam& p = d->params[size_t(hp)];
    const draw::Point at{h.r.left, h.r.bottom + scale(4)};  // (the pop-outs: under the value)
    ValuePopSpec spec;
    spec.type = p.type == "ValueOf:type" && d->id == "act.newvar" ? "Number" : triggerParamType(*d, call->args, hp);
    bool wantsGame = false, wantsMap = false;
    std::string ownValue;
    spec.ownValue = &ownValue;
    spec.wantsGame = &wantsGame;  // (also a value block's own values: values inside values)
    // A block's point (TRG-137): its x or y has Select on the map, and takes "x, y" for both.
    const bool point = (hp == d->pointX || hp == d->pointY) && d->pointX >= 0 && d->pointY >= 0 && !gTrigEditOverride;
    if (point) spec.wantsMap = &wantsMap, spec.pointPaste = true;
    spec.initial = value;
    spec.inRepeat = trigInsideEffect(*t, h.ref.list, "counter");
    spec.inPlayerLoop = trigInsideEffect(*t, h.ref.list, "curplayer");
    spec.min = p.min, spec.max = p.max;
    const TriggerType* type = triggerType(spec.type);
    if (p.type.rfind("ValueOf:", 0) == 0)
        if ((spec.prop = triggerCallProperty(*d, call->args))) spec.min = spec.prop->min, spec.max = spec.prop->max;
    spec.title = spec.prop ? trigLabelText(spec.prop->label) : (type ? trigLabelText(type->label) : widen(p.name));
    if (spec.title.rfind(L"ep", 0) != 0) spec.title[0] = wchar_t(towupper(spec.title[0]));  // (epScript keeps its small e)
    if (spec.prop) {  // a .dat value with a picture: which entry the block changes, and how
        auto [dat, field] = trigPropertyDatField(*spec.prop);
        if (!dat.empty())
            for (size_t k = 0; k < d->params.size() && k < call->args.size(); ++k) {
                const std::string& pt = d->params[k].type;
                if ((pt == "Dat:" + dat || (dat == "units" && pt == "UnitType")) && trigIsNumberText(call->args[k])) {
                    spec.previewDat = dat, spec.previewField = field, spec.previewEntry = std::atoi(call->args[k].c_str());
                    const int mi = d->param("mod");
                    const std::string mod = mi >= 0 && mi < int(call->args.size()) ? call->args[size_t(mi)] : "SetTo";
                    spec.previewMod = mod == "Add" ? 1 : mod == "Subtract" ? 2 : 0;
                    break;
                }
            }
    }
    spec.help = spec.prop && !spec.prop->notes.empty() ? tr(widen(spec.prop->notes)) : L"";
    spec.code = type && type->picker == TriggerPicker::Code;
    if (spec.type == "TimerLength" || spec.type == "TimerAmount") {
        const int unit = d->param("unit");
        spec.timerFrames = unit >= 0 && unit < int(call->args.size()) && call->args[size_t(unit)] == "f";
        if (spec.type == "TimerLength") spec.help = L"Empty: the timer's own length. A length typed here is for this round only.";
    }
    // A text the game shows (mission objectives, a transmission, a leaderboard's label, a player's name): its colors
    // and lines in the rich box (Preview and Raw), as Display text has them.
    if (p.type == "Text" && (d->id == "act.objectives" || d->id == "act.transmission" || d->id == "act.playername" || d->id.rfind("act.lb.", 0) == 0))
        spec.colorsOnly = true, spec.lobbyColors = d->id == "act.objectives";
    if (!triggerTypeClear(spec.type)) spec.help = tr(L"No clear type yet (") + widen(spec.type) + tr(L"). Type it as a number.");
    if (p.type == "Index") {
        const TriggerNode* list = trigIndexList(*d, *call);
        if (!list) {
            setMessage(L"Select the list first. Then the index can be 0 to the number of items minus 1.");
            return;
        }
        const int size = triggerListSize(list->variable, trigVariables());
        spec.min = 0, spec.max = size - 1;
        spec.title = tr(L"Which item of ") + widen(list->name) + tr(L"  (0 to ") + std::to_wstring(size - 1) + L")";
        spec.help.clear();
        if (list->variable.kind == TriggerVariable::Kind::PerPlayer) {
            // One per player: say which player.
            std::vector<ListPickItem> items;
            for (int pl = 0; pl < 8; ++pl) items.push_back(playerRow(pl));
            items.push_back({L"the current player", L"", "current player"});
            items.push_back({L"Other\x2026", L"A variable or number", "\x01other"});
            std::string pick;
            if (!trigPopList(L"Which player", items, value, at, pick)) return;
            if (pick != "\x01other") {
                if (TriggerCall* c = trigHitCall(h)) c->args[size_t(hp)] = pick, trigChanged();
                return;
            }
            spec.title = tr(L"Which player of ") + widen(list->name) + tr(L"  (0 to 7: Player 1 is 0)");
        }
    }
    if (spec.max >= spec.min && spec.title.find(L"(0 to") == std::wstring::npos)
        spec.title += L"   " + std::to_wstring(spec.min) + L"\x2013" + std::to_wstring(spec.max);
    std::string out;
    if (!trigPopValue(spec, at, out)) {
        if (wantsMap) return trigStartPointPick(h.ref, h.param, h.inner);
        if (!wantsGame && ownValue.empty()) return;
        const std::string id = ownValue.empty() ? trigPopValueBlock(at, "") : ownValue;
        if (TriggerCall* c = trigHitCall(h); c && !id.empty() && hp < int(c->argBlocks.size()))
            trigChangeCall(*c, *d, hp, [&] { c->argBlocks[size_t(hp)] = {trigNewCall(*TriggerDef::find(id))}; });
        return;
    }
    if (int px, py; point && parseMapPoint(out, px, py)) {  // ("x, y": both values, one undo step)
        TriggerCall* c = trigHitCall(h);
        if (!c || d->pointX >= int(c->args.size()) || d->pointY >= int(c->args.size())) return;
        const std::string xs = std::to_string(px), ys = std::to_string(py);
        const auto block = [&](int i) { return i < int(c->argBlocks.size()) && !c->argBlocks[size_t(i)].empty(); };
        if (c->args[size_t(d->pointX)] == xs && c->args[size_t(d->pointY)] == ys && !block(d->pointX) && !block(d->pointY)) return;
        c->args[size_t(d->pointX)] = xs, c->args[size_t(d->pointY)] = ys;
        for (int i : {d->pointX, d->pointY})  // (a value block in x or y: the number takes its place)
            if (i < int(c->argBlocks.size())) c->argBlocks[size_t(i)].clear();
        return trigChanged();
    }
    if (TriggerCall* c = trigHitCall(h); c && hp < int(c->args.size()) && c->args[size_t(hp)] != out) trigChangeCall(*c, *d, hp, [&] { c->args[size_t(hp)] = out; });
}

// Show text's text: the words (the text pop-out, with Insert value), a value typed in it, or a value from the game.
void trigEditTextPart(TrigParamHit h) {
    TriggerNode* t = trigSelected();
    TriggerCall* call = trigHitCall(h);
    if (!t || !call || h.param < 0 || h.param >= int(call->args.size())) return;
    const TrigScope scope(h.ref);  // (the block's local variables)
    const draw::Point at{h.r.left, h.r.bottom + scale(4)};
    ValuePopSpec spec;
    spec.inRepeat = trigInsideEffect(*t, h.ref.list, "counter");
    spec.inPlayerLoop = trigInsideEffect(*t, h.ref.list, "curplayer");
    std::string out;
    if (h.token == -2) {
        spec.type = "Text", spec.insertValues = true;
        spec.title = L"Text   @ puts in a value. Click a value to change it.";
        spec.initial = call->args[size_t(h.param)];
        gTE.textValuesFor = call->textValues();
        gTE.textValuesOut.clear();
        const bool ok = trigPopValue(spec, at, out);
        gTE.textValuesFor = nullptr;
        if (!ok) return;
        if ((call = trigHitCall(h))) {
            if (gTE.textValuesOut.empty()) std::erase_if(call->extraLists, [](const auto& l) { return l.first == "values"; });
            else *call->textValues(true) = std::move(gTE.textValuesOut);
            call->args[size_t(h.param)] = out, call->normalizeText(), trigChanged();
        }
        return;
    }
    auto parts = triggerTextParts(call->args[size_t(h.param)]);
    if (h.token < 0 || h.token >= int(parts.size())) return;
    TriggerTextPart& part = parts[size_t(h.token)];
    if (std::string list, index; part.kind == TriggerTextPart::Kind::Expression && textListValue(part.text, list, index)) {  // (its item, or another value)
        std::string choice;
        if (!trigPopList(L"Value", {textItemRow(list), {L"Change value\x2026", L"", "value"}, {L"Remove", L"", "remove"}}, "", at, choice)) return;
        if (choice == "item") {
            if (!askTextItem(list, index, spec, [&](const std::wstring& title, std::vector<ListPickItem> items, const std::string& now, std::string& to) { return trigPopList(title, std::move(items), now, at, to); },
                             [&](const ValuePopSpec& ask, std::string& to) { return trigPopValue(ask, at, to); }))
                return;
            part.text = list + "[" + index + "]";
        } else if (choice == "remove") {
            part = {TriggerTextPart::Kind::Words, "", -1};
        } else if (choice != "value") {
            return;
        }
        if (choice != "value") {
            if (!(call = trigHitCall(h))) return;
            call->args[size_t(h.param)] = triggerTextJoin(parts);
            call->normalizeText();
            return trigChanged();
        }
    }
    if (part.kind == TriggerTextPart::Kind::Expression) {
        spec.type = "Number", spec.title = L"A value in the text", spec.initial = part.text;
        if (!trigPopValue(spec, at, out)) return;
        part.text = out.empty() ? "0" : out;
        if (part.format == "m" && !triggerTimerAlone(part.text, trigVariables())) part.format.clear();  // (only a timer has it)
    } else if (part.kind == TriggerTextPart::Kind::GameValue) {
        std::string choice;
        if (!trigPopList(L"Value", {{L"Another value from the game\x2026", L"", "1"}, {L"A number or variable instead\x2026", L"", "2"}, {L"Remove", L"", "3"}},
                            "", at, choice))
            return;
        if (choice == "1") {
            const auto* values = call->textValues();
            const std::string id = trigPopValueBlock(at, values && part.value < int(values->size()) ? (*values)[size_t(part.value)].def : "");
            if (id.empty()) return;
            part = {TriggerTextPart::Kind::NewGameValue, id, -1};
        } else if (choice == "2") {
            spec.type = "Number", spec.title = L"A value in the text", spec.initial = "0";
            if (!trigPopValue(spec, at, out)) return;
            part = {TriggerTextPart::Kind::Expression, out.empty() ? "0" : out, -1};
        } else {
            part = {TriggerTextPart::Kind::Words, "", -1};
        }
    } else {
        return;
    }
    if (!(call = trigHitCall(h))) return;
    call->args[size_t(h.param)] = triggerTextJoin(parts);
    call->normalizeText();
    trigFillTimer(*call);
    trigChanged();
}

// The name at the top of a trigger's or a variable's page.
void trigEditTitle() {
    TriggerNode* n = trigSelectedNode();
    if (!n || n->kind == TriggerNode::Kind::Category) return;
    ValuePopSpec spec;
    spec.type = "Text";
    spec.title = n->kind == TriggerNode::Kind::Variable ? L"Name   letters, digits and _" : L"Name";
    spec.initial = n->name;
    const draw::Point at{gTP.title.left, gTP.title.bottom};
    std::string out;
    if (trigPopValue(spec, at, out)) trigRenameNode(gTE.sel, out);
}

// The trigger's comment (roadmap R62): the text pop-out under it; an empty text takes the comment away.
void trigEditComment() {
    TriggerNode* n = trigSelected();
    if (!n) return;
    ValuePopSpec spec;
    spec.type = "Text";
    spec.title = L"Comment";
    spec.initial = n->comment, spec.lines = true;
    const draw::Point at{gTP.comment.left, gTP.comment.bottom};
    std::string out;
    if (!trigPopValue(spec, at, out) || out == n->comment) return;
    n->comment = out;
    trigChanged();
}

// Run once (TRG-181): the trigger's check box.
void trigToggleOnce() {
    TriggerNode* n = trigSelected();
    if (!n) return;
    n->once = !n->once;
    trigChanged();
}

// The parameters of an own block (Definitions): their names, types and default values; a new one, or one less. The uses of
// the block keep their values.
std::vector<ListPickItem> trigParamTypeItems() {
    std::vector<ListPickItem> items;
    for (const std::string& type : TriggerSet::paramTypes())
        items.push_back({trigParamTypeName(type), type.rfind("Dat:", 0) == 0 ? L"Game data" : type.rfind("Property:", 0) == 0 ? L"Which field" : L"Values", type});
    return items;
}
void trigEditParamField(TrigVarHit h) {
    TriggerNode* t = trigSelected();
    if (!t) return;
    const draw::Point at{h.r.left, h.r.bottom + scale(4)};
    std::vector<TriggerNode> params = t->params;
    std::vector<int> from;
    for (int i = 0; i < int(params.size()); ++i) from.push_back(i);
    const size_t count = params.size();
    auto apply = [&] {
        TriggerNode* now = trigSelected();  // (the pop-out ran a message loop)
        if (!now || now->params.size() != count) return;
        gTE.set.setParams(*now, std::move(params), from);
        trigUnmark();
        trigChanged();
    };
    std::string pick;
    if (h.field == kTrigOwnSentence) {  // empty, or as it was: the usual one, which follows the names
        ValuePopSpec spec;
        const std::string usual = TriggerSet::ownSentence(*t, true);
        spec.type = "Text", spec.initial = TriggerSet::ownSentence(*t);
        spec.title = tr(L"Sentence   {name}: the place of a parameter; empty: the usual sentence");
        std::string out;
        if (!trigPopValue(spec, at, out)) return;
        TriggerNode* now = trigSelected();
        if (!now) return;
        if (out == usual) out.clear();
        if (out == now->sentence) return;
        now->sentence = out;
        gTE.set.setParams(*now, now->params, from);  // (the parameters follow the sentence's order)
        trigUnmark();
        return trigChanged();
    }
    if (h.field == kTrigParamAdd) {
        if (!trigPopList(tr(L"Kind of parameter"), trigParamTypeItems(), "Number", at, pick) || pick.empty()) return;
        const auto vars = trigVariables();
        const std::string known = trigTypeBaseName(pick), base = known.empty() ? "field" : known;
        std::string name = base;
        for (int k = 2; vars.count(name); ++k) name = base + std::to_string(k);
        params.push_back(TriggerSet::newParam(name, pick)), from.push_back(-1);
        return apply();
    }
    const int i = (h.field - kTrigParamField) / 4, what = (h.field - kTrigParamField) % 4;
    if (i < 0 || i >= int(params.size())) return;
    TriggerNode& p = params[size_t(i)];
    const std::string type = TriggerSet::paramType(p);
    if (what == 3) {
        params.erase(params.begin() + i), from.erase(from.begin() + i);
        return apply();
    }
    if (what == 0) {
        ValuePopSpec spec;
        spec.type = "Text", spec.title = tr(L"Name of the parameter"), spec.initial = p.name;
        std::string out;
        if (!trigPopValue(spec, at, out) || out == p.name) return;
        const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; };
        if (out.empty() || !letter(out[0]) || !std::all_of(out.begin(), out.end(), [&](char c) { return letter(c) || std::isdigit(static_cast<unsigned char>(c)); }))
            return setMessage(tr(L"Use only letters, digits and _ in a parameter's name"));
        const auto locals = TriggerSet::localsIn(*trigSelected());
        if (trigVariables().count(out) || std::any_of(locals.begin(), locals.end(), [&](const TriggerNode& l) { return l.name == out; })) return setMessage(tr(L"Another parameter or variable has this name: ") + widen(out));
        p.name = out;
        return apply();
    }
    if (what == 1) {
        if (!trigPopList(tr(L"Kind of parameter"), trigParamTypeItems(), type, at, pick) || pick.empty() || pick == type) return;
        p = TriggerSet::newParam(p.name, pick);
        from[size_t(i)] = -1;  // (a use's value of the old kind means nothing now: the default value)
        return apply();
    }
    std::vector<ListPickItem> items;  // the value a new use starts with
    if (type == "Number") {
        ValuePopSpec spec;
        spec.title = L"Default value", spec.type = "Number", spec.constantOnly = true, spec.initial = p.variable.initial;
        if (!trigPopValue(spec, at, p.variable.initial)) return;
        return apply();
    } else if (type == "Text") {
        ValuePopSpec spec;
        spec.title = tr(L"Default value"), spec.type = "Text", spec.lines = true, spec.initial = p.variable.initial;
        if (!trigPopValue(spec, at, p.variable.initial)) return;
        return apply();
    } else if (const TriggerType* vt = triggerType(type); !vt) {
        return;
    } else if (vt->picker == TriggerPicker::Property) {
        for (const bool advanced : {false, true})
            for (const auto& pr : triggerProperties(vt->of))
                if (pr.advanced == advanced) items.push_back({trigLabelText(pr.label), advanced ? std::wstring(tr(L"Advanced (eudplib names)")) : tr(widen(pr.group)), pr.code});
    } else {
        items = trigTypeValues(type);
        if (items.empty()) return;
    }
    if (!trigPopList(L"Default value", items, p.variable.initial, at, pick) || pick.empty()) return;
    p.variable.initial = pick;
    apply();
}

// A parameter's row dragged to before row `to` (the number of rows: to the end). With an own sentence the order is the sentence's.
void trigMoveParam(int from, int to) {
    TriggerNode* t = trigSelected();
    if (!t || !t->sentence.empty() || from < 0 || from >= int(t->params.size()) || to < 0 || to > int(t->params.size()) || to == from || to == from + 1) return;
    std::vector<int> order;
    for (int i = 0; i < int(t->params.size()); ++i)
        if (i != from) order.push_back(i);
    order.insert(order.begin() + (to > from ? to - 1 : to), from);
    std::vector<TriggerNode> params;
    for (const int i : order) params.push_back(t->params[size_t(i)]);
    gTE.set.setParams(*t, std::move(params), order);
    trigUnmark();
    trigChanged();
}

// The picker of a default value of the type `holds`, or a number's pop-out. False: nothing picked, or the pick goes on on the
// map (Select on map, TRG-134: `param` as in TrigMapTarget).
bool trigPickDefaultValue(const std::string& holds, const std::wstring& title, const std::string& now, int param, draw::Point at, std::string& pick) {
    if (holds.empty()) {
        ValuePopSpec spec;
        spec.title = title, spec.type = "Number", spec.constantOnly = true, spec.initial = now.empty() ? "0" : now;
        return trigPopValue(spec, at, pick);
    }
    std::vector<ListPickItem> items = trigTypeValues(holds);
    std::erase_if(items, [](const ListPickItem& i) { return i.value == "CurrentPlayer"; });
    trigAddNoValue(items, holds);
    if (holds == "Location") items.insert(items.begin(), {tr(L"Select on map\x2026"), L"", "\x01map"});
    if (!trigPopList(title, items, now, at, pick) || pick.empty()) return false;
    if (pick == "\x01map") return trigStartLocationPick({}, param), false;
    return true;
}

// A list's item (TRG-249): its own default value, or back to the list's.
void trigEditListItem(const TrigVarHit& h) {
    TriggerNode* v = trigSelectedNode();
    if (!v || v->variable.kind != TriggerVariable::Kind::Array) return;
    const bool reset = h.field >= kTrigItemReset;
    const int item = h.field - (reset ? kTrigItemReset : kTrigItemField);
    const std::string own = triggerItemValue(v->variable, item);
    std::string value;
    if (!reset && !trigPickDefaultValue(v->variable.holds, tr(L"Item ") + std::to_wstring(item) + tr(L": default value"), own.empty() ? v->variable.initial : own, -10 - item,
                                        {h.r.left, h.r.bottom + scale(4)}, value))
        return;
    v = trigSelectedNode();
    if (!v || v->kind != TriggerNode::Kind::Variable || v->variable.kind != TriggerVariable::Kind::Array || value == triggerItemValue(v->variable, item)) return;
    triggerSetItemValue(v->variable, item, value);
    trigChanged();
}

// The variable form's fields.
void trigEditVariableField(TrigVarHit h) {
    if (h.field >= kTrigItemField) return trigEditListItem(h);
    if (h.field == kTrigOwnSentence || h.field == kTrigParamAdd || h.field >= kTrigParamField) return trigEditParamField(h);
    TriggerNode* v = trigSelectedNode();
    if (!v || v->kind != TriggerNode::Kind::Variable) return;
    draw::Point at{h.r.left, h.r.bottom};
    if (h.field == 0) {
        const std::string was = trigVariableKindKey(v->variable);
        std::string kind;
        at.y += scale(4);
        if (!trigPopList(L"Kind", trigVariableKindItems(v->variable.kind == TriggerVariable::Kind::UnitGroup), was, at, kind) || kind.empty() || kind == was) return;
        const bool typed = !trigIsNumberText(kind);
        const int pick = typed ? 1 : std::atoi(kind.c_str()) + 1;
        {
            const TriggerVariable before = v->variable;
            const bool wasText = v->variable.kind == TriggerVariable::Kind::Text, wasTimer = v->variable.kind == TriggerVariable::Kind::Timer;
            v->variable.kind = TriggerVariable::Kind(pick - 1);
            v->children.clear();  // (a text menu's lines, a command card's buttons)
            v->actions.clear();
            if (v->isDrawing()) v->actions = TriggerSet::newVariable("", TriggerVariable::Kind::Drawing).actions;
            if (v->isMenu()) v->children = TriggerSet::newVariable("", TriggerVariable::Kind::Menu).children;
            if (v->variable.kind == TriggerVariable::Kind::Text && !wasText)  // a text: its default length, and no number as its text
                v->variable.size = TriggerVariable::kTextRoom, v->variable.initial.clear();
            else if (wasText && v->variable.kind != TriggerVariable::Kind::Text) v->variable.size = 8, v->variable.initial = "0";
            const bool many = v->variable.kind == TriggerVariable::Kind::PerPlayer || v->variable.kind == TriggerVariable::Kind::Array || v->variable.kind == TriggerVariable::Kind::Constant;
            const std::string holds = typed ? kind : many ? v->variable.holds : "";  // (a location becomes a list of locations)
            if (holds != v->variable.holds && v->variable.kind != TriggerVariable::Kind::Text) v->variable.initial = holds.empty() ? "0" : TriggerSet::newParam("", holds).variable.initial;
            v->variable.holds = holds;
            if (v->variable.kind != before.kind || holds != before.holds) v->variable.playerValues.clear();  // (a player's or an item's values)
            if (v->variable.kind != TriggerVariable::Kind::Unit) v->variable.unitEachPlayer = false;
            if (v->variable.kind == TriggerVariable::Kind::Unit || v->isMenu() || v->isCard() || v->isDrawing()) v->variable.initial.clear();
            else if (!v->variable.initial.empty() && v->variable.initial[0] == '@') v->variable.initial = "0";
            if (const bool timer = v->variable.kind == TriggerVariable::Kind::Timer; timer != wasTimer) {  // (its length is no default value)
                const TriggerVariable fresh;
                v->variable.timerFrames = fresh.timerFrames, v->variable.timerAgain = fresh.timerAgain;
                v->variable.timerAtStart = fresh.timerAtStart, v->variable.timerEachPlayer = fresh.timerEachPlayer;
                if (timer) v->variable.initial = TriggerVariable::kTimerLength;
                else if (v->variable.kind != TriggerVariable::Kind::Text && v->variable.kind != TriggerVariable::Kind::Unit) v->variable.initial = holds.empty() ? "0" : TriggerSet::newParam("", holds).variable.initial;
                else v->variable.initial.clear();
            }
            trigChanged();
            trigRefreshTree(gTE.sel);
        }
        return;
    }
    if (v->variable.kind == TriggerVariable::Kind::Timer && h.field >= 20) {  // the lists of two: the second item is the setting's "true"
        bool& on = h.field == 20 ? v->variable.timerAgain : h.field == 21 ? v->variable.timerAtStart : v->variable.timerEachPlayer;
        const wchar_t* title = h.field == 20 ? L"When it ends" : h.field == 21 ? L"Starts" : L"One for";
        const std::vector<ListPickItem> items = {{h.field == 20 ? L"stops" : h.field == 21 ? L"when a trigger starts it" : L"the whole game", L"", "0"},
                                                 {h.field == 20 ? L"repeats" : h.field == 21 ? L"at map start" : L"each player", L"", "1"}};
        at.y += scale(4);
        std::string pick;
        if (!trigPopList(title, items, on ? "1" : "0", at, pick) || pick.empty() || (pick == "1") == on) return;
        on = pick == "1";
        trigChanged();
        return;
    }
    const bool typedDefault = h.field == 2 && triggerType(v->variable.holds) && !TriggerSet::paramFixed(v->variable.holds);
    if ((h.field == 4 && v->variable.kind != TriggerVariable::Kind::Unit) || typedDefault || (v->variable.kind == TriggerVariable::Kind::PerPlayer && h.field >= 10 && h.field < 18)) {
        at.y += scale(4);
        std::string pick;
        if (h.field == 4) {  // what its values are
            std::vector<ListPickItem> items;
            for (const std::string& type : TriggerSet::variableTypes())
                if (type != "YesNo" && type != "UnitRef") items.push_back({trigParamTypeName(type), type.rfind("Dat:", 0) == 0 ? L"Game data" : L"Values", type});
            if (!trigPopList(L"Holds", items, v->variable.holds.empty() ? "Number" : v->variable.holds, at, pick) || pick.empty()) return;
            const std::string holds = pick == "Number" ? "" : pick;
            if (holds == v->variable.holds) return;
            v->variable.holds = holds, v->variable.initial = holds.empty() ? "0" : TriggerSet::newParam("", holds).variable.initial;  // the old values are of another kind
            if (v->variable.kind == TriggerVariable::Kind::PerPlayer) v->variable.playerValues.assign(8, "");
            else v->variable.playerValues.clear();
            trigChanged();
            return;
        }
        const int p = h.field - 10;
        if (!typedDefault) v->variable.playerValues.resize(8);
        std::string& val = typedDefault ? v->variable.initial : v->variable.playerValues[size_t(p)];
        const std::string& holds = v->variable.holds;
        const std::wstring title = typedDefault ? std::wstring(tr(L"Default value"))
                                   : tr(L"Player ") + std::to_wstring(p + 1) + (holds == "UnitType" ? tr(L": search unit types") : holds == "Location" ? tr(L": search the map's locations") : tr(L": default value"));
        if (!trigPickDefaultValue(holds, title, val, typedDefault ? -1 : -10 - p, at, pick)) return;
        val = pick;
        trigChanged();
        return;
    }
    if (h.field == 4 && v->variable.kind == TriggerVariable::Kind::Unit) {  // one unit, or one for each player (a default unit is then its owner's)
        at.y += scale(4);
        std::string pick;
        const bool was = v->variable.unitEachPlayer;
        if (!trigPopList(L"Holds", {{L"one unit", L"", "0"}, {L"one for each player", L"", "1"}}, was ? "1" : "0", at, pick) || pick.empty() || (pick == "1") == was) return;
        std::string& one = v->variable.initial;
        auto& each = v->variable.playerValues;
        v->variable.unitEachPlayer = !was;
        if (was) {
            const auto first = std::find_if(each.begin(), each.end(), [](const std::string& x) { return !x.empty(); });
            one = first == each.end() ? "" : *first, each.clear();
        } else {
            const int owner = trigPickedUnitOwner(one);
            each.assign(8, "");
            if (owner >= 0 && owner < 8) each[size_t(owner)] = one;
            one.clear();
        }
        trigChanged();
        return;
    }
    if (v->variable.kind == TriggerVariable::Kind::Unit && (h.field == 2 || (h.field >= 10 && h.field < 18))) {  // a unit picked on the map, or none
        const int param = h.field == 2 ? -1 : -h.field;  // (-10: Player 1's)
        if (param != -1) v->variable.playerValues.resize(8);
        std::string& unit = param == -1 ? v->variable.initial : v->variable.playerValues[size_t(-10 - param)];
        if (unit.empty()) return trigStartUnitPick({}, param);
        std::vector<ListPickItem> items = {{L"Select another unit on map\x2026", L"", "pick"}, {L"No unit (empty)", L"", "none"}};
        at.y += scale(4);
        std::string pick;
        if (!trigPopList(L"Default value", items, "", at, pick)) return;
        if (pick == "pick") return trigStartUnitPick({}, param);
        if (pick == "none") unit.clear(), trigChanged();
        return;
    }
    ValuePopSpec spec;
    bool frames = v->variable.timerFrames;
    if (h.field == 2 && v->variable.kind == TriggerVariable::Kind::Timer) {
        spec.title = L"Length", spec.type = "TimerLength", spec.constantOnly = spec.constantsNamed = true;
        spec.initial = v->variable.initial, spec.timerFrames = frames, spec.timerUnit = &frames;
    } else if (h.field == 1 && v->variable.kind == TriggerVariable::Kind::Text) {
        spec.title = tr(L"Maximum length (letters)   1 to ") + std::to_wstring(TriggerVariable::kTextRoomMax);
        spec.help = L"Each text variable reserves space in the map for this many letters. A longer text overwrites other data in the map.";
        spec.type = "Number", spec.min = 1, spec.max = TriggerVariable::kTextRoomMax, spec.constantOnly = true;
        spec.initial = std::to_string(v->variable.size);
    } else if (h.field == 1 && v->variable.kind == TriggerVariable::Kind::UnitGroup) {
        spec.title = L"Room for (units)   1 to 1700";
        spec.type = "Number", spec.min = 1, spec.max = 1700, spec.constantOnly = true;
        spec.initial = std::to_string(v->variable.size);
    } else if (h.field == 1) {
        spec.title = L"Size   1 to 4096";
        spec.type = "Number", spec.min = 1, spec.max = 4096, spec.constantOnly = true, spec.constantsNamed = true;
        spec.initial = v->variable.sizeConstant.empty() ? std::to_string(v->variable.size) : v->variable.sizeConstant;
    } else if (h.field == 2) {
        const auto kind = v->variable.kind;
        const bool flag = kind == TriggerVariable::Kind::Flag;
        spec.title = kind == TriggerVariable::Kind::Constant ? L"Value" : kind == TriggerVariable::Kind::Array ? L"Default value of each item" : L"Default value";
        if (flag) spec.title += L"   1 on, 0 off";
        spec.type = "Number", spec.constantOnly = true, spec.initial = v->variable.initial.empty() ? "0" : v->variable.initial;
        if (flag) spec.min = 0, spec.max = 1;
        if (kind == TriggerVariable::Kind::Text)  // a text the game can show: its colors, Preview and Raw (#19)
            spec.title = L"Text", spec.type = "Text", spec.constantOnly = false, spec.colorsOnly = true, spec.initial = v->variable.initial;
    } else {
        spec.title = L"Description";
        spec.type = "Text", spec.initial = v->comment, spec.lines = true;
    }
    std::string out;
    if (!trigPopValue(spec, {h.r.left, h.r.bottom + scale(4)}, out)) return;
    v = trigSelectedNode();
    if (!v || v->kind != TriggerNode::Kind::Variable) return;
    if (h.field == 1) {
        // A constant by name keeps the link (the list follows the constant); a number is the size itself.
        const auto vars = trigVariables();
        const auto it = vars.find(out);
        if (v->variable.kind == TriggerVariable::Kind::UnitGroup) v->variable.size = std::clamp(std::atoi(out.c_str()), 1, 1700);
        else if (v->variable.kind == TriggerVariable::Kind::Text) v->variable.size = std::clamp(std::atoi(out.c_str()), 1, TriggerVariable::kTextRoomMax);
        else if (it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::Constant)
            v->variable.sizeConstant = out, v->variable.size = triggerListSize(v->variable, vars);
        else v->variable.sizeConstant.clear(), v->variable.size = std::clamp(std::atoi(out.c_str()), 1, 4096);
        // The values of items that the list no longer has go (Undo has them). With a constant they stay: it can grow again.
        if (v->variable.kind == TriggerVariable::Kind::Array && v->variable.sizeConstant.empty())
            while (int(v->variable.playerValues.size()) > v->variable.size) triggerSetItemValue(v->variable, int(v->variable.playerValues.size()) - 1, "");
    }
    else if (h.field == 2) v->variable.initial = out, v->variable.timerFrames = frames;
    else v->comment = out;
    trigChanged();
}
