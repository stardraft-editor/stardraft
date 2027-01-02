// Quick add and Find in triggers (roadmap R61, R60; portable, core.inc): Q (or Edit > Quick picker) opens the quick picker
// with the blocks (the Triggers workspace) or the conditions and actions (the Classic triggers page). Type a part of
// the name, Enter: it goes in after the selected one, as the Add menu puts it.

// A row of the quick picker: its name, its group under it, and the words it is found by (lower case).
inline PaletteUnit quickRow(int value, const std::wstring& label, const std::wstring& section, const std::wstring& more = {}) {
    PaletteUnit u;
    u.value = value, u.label = label, u.section = section;
    u.hay = searchText(label + L" " + section + L" " + more);
    return u;
}

// --- The Triggers workspace -------------------------------------------------------------------------------------------

// The blocks that the Add menu offers (conditions and actions; no values), by their place in TriggerDef::listed().
std::vector<PaletteUnit> trigQuickAddRows() {
    std::vector<PaletteUnit> out;
    const auto all = TriggerDef::listed();
    for (size_t i = 0; i < all.size(); ++i) {
        const TriggerDef& d = *all[i];
        if (d.value) continue;
        out.push_back(quickRow(int(i), widen(d.title), std::wstring(tr(d.condition ? L"Condition" : L"Action")) + L"  \x00B7  " + tr(widen(d.category).c_str()),
                               widen(d.sentence) + L" " + tr(widen(d.title)) + L" " + widen(trigSentence(d.sentence)) + L" " + blockAliases(d.id)));  // (TRG-154: also its other words)
    }
    return out;
}

void trigQuickAdd() {
    if (!trigSelected()) return setMessage(tr(L"Select trigger first"));
    if (trigHasParts(trigSelected(), trigAddTarget(false).first)) return trigAddWithPicker({{}, 1}, trigAddTarget(false).second);  // (only its parts)
    gQuickCustom.cue = tr(L"Add a block after the selected one");
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::Triggers;
    gQuickCustom.rows = trigQuickAddRows;
    gQuickCustom.run = [](int v) {
        const auto all = TriggerDef::listed();
        if (v < 0 || v >= int(all.size()) || !trigSelected()) return;
        const TriggerDef& d = *all[size_t(v)];
        const auto [ref, at] = trigAddTarget(d.condition);
        trigAddTo(ref, at, d);
    };
    shellShowQuickPickerCustom();
}

// --- The Classic triggers page ----------------------------------------------------------------------------------------

// A new condition (kind 0) or action (kind 1) of this type after the selected one of its kind (an action after the
// selected action's block, at its depth); else at the end of its list.
inline void ctAddAfterSelected(CtPageHost& h, int kind, uint8_t type) {
    CtModel& m = h.model();
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t) return h.message(tr(L"Select trigger first"));
    bool ok;
    if (kind) {
        int at = -1, depth = 0;
        if (m.kind == 1 && m.entry >= 0 && m.entry < t->actionCount()) at = t->blockEnd(m.entry), depth = t->actions[size_t(m.entry)].depth;
        ClassicAction a = makeClassicAction(type);
        a.depth = uint8_t(depth);
        ok = ctInsertAction(h, a, at);
    } else {
        ok = ctInsertCondition(h, makeClassicCondition(type), m.kind == 0 && m.entry >= 0 ? m.entry + 1 : -1);
    }
    if (!ok) h.message(tr(L"The list is full"));
}

// A Cosmonarchy command (CRIG `i`) after the selected entry of its kind (a condition or an action), as
// ctAddAfterSelected adds the game's.
constexpr int kCtQuickCrig = 0x10000;  // (Quick add's value of command i: kCtQuickCrig + i)
inline void ctAddCrigAfterSelected(CtPageHost& h, size_t i) {
    CtModel& m = h.model();
    const ClassicTrigger* t = ctModelSelected(m);
    const auto& all = stardraft::cmbw::crigCommands();
    if (!t) return h.message(tr(L"Select trigger first"));
    if (i >= all.size()) return;
    auto c = std::make_shared<ClassicCrig>();
    c->line = stardraft::cmbw::crigNewLine(all[i]);
    bool ok;
    if (all[i].kind != "condition") {
        int at = -1, depth = 0;
        if (m.kind == 1 && m.entry >= 0 && m.entry < t->actionCount()) at = t->blockEnd(m.entry), depth = t->actions[size_t(m.entry)].depth;
        ClassicAction a;
        a.type = kClassicCrigType, a.depth = uint8_t(depth), a.crig.p = c;
        ok = ctInsertAction(h, a, at);
    } else {
        ClassicCondition k;
        k.type = kClassicCrigType, k.crig.p = c;
        ok = ctInsertCondition(h, k, m.kind == 0 && m.entry >= 0 ? m.entry + 1 : -1);
    }
    if (!ok) h.message(tr(L"The list is full"));
}

// The conditions, then the actions: the value is kind * 256 + type (a Cosmonarchy map: its commands too,
// kCtQuickCrig + the command's index).
inline std::vector<PaletteUnit> ctQuickAddRows() {
    std::vector<PaletteUnit> out;
    for (int kind = 0; kind < 2; ++kind)
        for (const ClassicDef* def : kind ? classicActionDefs() : classicConditionDefs())
            out.push_back(quickRow(kind * 256 + def->type, widen(def->name), tr(kind ? L"Action" : L"Condition")));
    if (modTab()) {
        const auto& all = stardraft::cmbw::crigCommands();
        for (size_t i = 0; i < all.size(); ++i)
            out.push_back(quickRow(kCtQuickCrig + int(i), widen(stardraft::cmbw::crigTitle(all[i])),
                                   all[i].kind == "condition" ? tr(L"Condition") : tr(L"Action")));
    }
    return out;
}

inline void ctQuickAdd(CtPageHost& h) {
    if (!ctModelSelected(h.model())) return h.message(tr(L"Select trigger first"));
    gQuickCustom.cue = tr(L"Add a condition or an action after the selected one");
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::Triggers;
    gQuickCustom.rows = ctQuickAddRows;
    gQuickCustom.run = [&h](int v) {
        ctAddThenValues(h, [&] {
            if (v >= kCtQuickCrig) ctAddCrigAfterSelected(h, size_t(v - kCtQuickCrig));
            else ctAddAfterSelected(h, v / 256, uint8_t(v % 256));
        });
    };
    shellShowQuickPickerCustom();
}

// --- Trigger search (roadmap R60) -------------------------------------------------------------------------------------
// Edit > Triggers > Find in triggers (Ctrl+Shift+F) in the Triggers workspace and on the Classic triggers page: the quick picker
// lists every trigger, condition, action and block (inside other blocks too), each with its trigger under it, found by
// the words of its sentence and its comment. A pick goes to it: the editor shows and selects it. The list of triggers
// stays as it is.

// A block's sentence with its values, as the pane reads it (a value block: its title).
std::wstring trigCallSentence(const TriggerDef& d, const TriggerCall& call) {
    const std::string s = trigShownSentence(d, call);
    std::wstring out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '{') {
            const size_t e = s.find('}', i);
            if (e != std::string::npos) {
                const int p = d.param(s.substr(i + 1, e - i - 1));
                if (p >= 0 && size_t(p) < call.argBlocks.size() && !call.argBlocks[size_t(p)].empty()) {
                    const TriggerDef* v = TriggerDef::find(call.argBlocks[size_t(p)][0].def);
                    out += v ? widen(v->title) : L"(a value)";
                } else if (p >= 0) {
                    out += trigValueText(d.params[size_t(p)].type, size_t(p) < call.args.size() ? call.args[size_t(p)] : std::string());
                }
                i = e + 1;
                continue;
            }
        }
        const size_t n = s.find('{', i + 1);
        out += widen(s.substr(i, n == std::string::npos ? std::string::npos : n - i));
        i = n == std::string::npos ? s.size() : n;
    }
    if (!out.empty()) out[0] = wchar_t(towupper(out[0]));
    return out;
}

// The names of a block's unit types that its sentence does not show (TRG-239), for Find in triggers.
inline std::wstring trigCallUnitNames(const TriggerDef& d, const TriggerCall& call) {
    std::wstring out;
    for (size_t p = 0; p < d.params.size() && p < call.args.size(); ++p) {
        const TriggerType* t = triggerType(d.params[p].type);
        if (t && (t->picker == TriggerPicker::UnitType || t->picker == TriggerPicker::UnitFilter) && trigIsNumberText(call.args[p]))
            if (const int u = std::atoi(call.args[p].c_str()); u < 228 || u > 232) out += L" " + unitSearchNames(u);  // (228 to 232: the groups)
    }
    return out;
}

struct TrigFindTarget {
    std::vector<int> path;  // the trigger
    TrigBlockRef ref;       // the block (index -1: the trigger itself)
};
inline std::vector<TrigFindTarget> gTrigFindTargets;
// Find in triggers from a location's or a unit's menu (OBJ-100, TRG-139): only the triggers, blocks and variables that
// use the object.
inline std::optional<TriggerObjectRef> gTrigFindObject;

inline std::vector<PaletteUnit> trigFindRows() {
    std::vector<PaletteUnit> out;
    gTrigFindTargets.clear();
    const std::optional<TriggerObjectRef> only = gTrigFindObject;
    const auto shared = gTE.set.variables();
    auto vars = shared;
    // (a trigger with a use: its row and the rows of the blocks that use the object)
    std::function<bool(const std::vector<TriggerCall>&)> anyUse = [&](const std::vector<TriggerCall>& list) {
        for (const TriggerCall& c : list) {
            if (triggerCallUses(c, *only, &vars)) return true;
            for (const auto& l : c.lists)
                if (anyUse(l)) return true;
        }
        return false;
    };
    std::function<void(const TriggerNode&, std::vector<int>&, const std::wstring&)> walk = [&](const TriggerNode& n, std::vector<int>& path,
                                                                                                 const std::wstring& where) {
        const std::wstring name = widen(n.kind == TriggerNode::Kind::Trigger ? n.shownName() : n.name);
        std::function<void(const std::vector<TriggerCall>&, const TrigListRef&)> calls = [&](const std::vector<TriggerCall>& list, const TrigListRef& ref) {
            for (size_t i = 0; i < list.size(); ++i) {
                const TriggerCall& c = list[i];
                const TriggerDef* d = TriggerDef::find(c.def);
                if (!d) continue;
                const TrigBlockRef b{ref, int(i)};
                if (only && !triggerCallUses(c, *only, &vars)) {  // (not a use: only the blocks in its lists can be)
                    for (size_t k = 0; k < c.lists.size(); ++k) calls(c.lists[k], trigInside(b, int(k)));
                    continue;
                }
                gTrigFindTargets.push_back({path, b});
                out.push_back(quickRow(int(gTrigFindTargets.size()) - 1, trigCallSentence(*d, c),
                                       name + L"  \x00B7  " + tr(stardraft::drawBlock(c.def) ? L"Element" : d->condition ? L"Condition" : L"Action") + L"  \x00B7  " + tr(widen(d->title)),
                                       trigCallUnitNames(*d, c)));
                for (size_t k = 0; k < c.lists.size(); ++k) calls(c.lists[k], trigInside(b, int(k)));
            }
        };
        if (n.kind == TriggerNode::Kind::Trigger) {
            const std::vector<TriggerNode> locals = only ? TriggerSet::localsIn(n) : std::vector<TriggerNode>{};
            vars = shared;
            for (const TriggerNode& l : locals) vars.emplace(l.name, &l);
            if (only && !anyUse(n.line) && !anyUse(n.conditions) && !anyUse(n.actions)) return;
            if (n.isLine() && !n.isButton() && n.lineText().empty()) return;
            gTrigFindTargets.push_back({path, {{{}, 1}, -1}});
            out.push_back(quickRow(int(gTrigFindTargets.size()) - 1, name, std::wstring(tr(n.isButton() ? L"Command card button" : n.isLine() ? L"Text menu line" : L"Trigger")) + (where.empty() ? L"" : L"  \x00B7  " + where), widen(n.comment)));
            calls(n.conditions, {{}, 0});
            calls(n.actions, {{}, 1});
            return;
        }
        if (n.kind == TriggerNode::Kind::Variable) {
            if (only && triggerVariableUses(n.variable, *only)) {  // (a per-player location, a unit variable)
                gTrigFindTargets.push_back({path, {{{}, 1}, -1}});
                out.push_back(quickRow(int(gTrigFindTargets.size()) - 1, widen(n.name), std::wstring(tr(L"Variable")) + (where.empty() ? L"" : L"  \x00B7  " + where)));
            }
            if (n.isDrawing()) calls(n.actions, {{}, 1});  // (its parts, and the blocks of its buttons)
            if (!n.isMenu() && !n.isCard()) return;
        }
        const std::wstring here = where.empty() ? widen(n.name) : where + L" / " + widen(n.name);
        for (size_t i = 0; i < n.children.size(); ++i) {
            path.push_back(int(i));
            walk(n.children[i], path, here);
            path.pop_back();
        }
    };
    for (size_t r = 0; r < gTE.set.roots.size(); ++r) {
        std::vector<int> path{int(r)};
        walk(gTE.set.roots[r], path, L"");
    }
    return out;
}

// A pick in the list: the editor shows the trigger and selects the block.
inline void trigFindGoTo(int v) {
    if (v < 0 || v >= int(gTrigFindTargets.size())) return;
    const TrigFindTarget t = gTrigFindTargets[size_t(v)];
    if (!gTE.set.at(t.path)) return;
    trigGoTo(t.path);
    gTP.sel = t.ref, gTP.focus = {}, gTP.focus.ref.index = -1;
    gTE.scroll = 0;
    if (t.ref.index >= 0) trigRevealBlock(t.ref);
    trigPaneRepaint();
    trigInfoRepaint();
}

// `only`: the uses of a location or a unit (TRG-139); none: a message, and no list.
void trigFind(std::optional<TriggerObjectRef> only, const std::wstring& name) {
    gTrigFindObject = only;
    if (only && trigFindRows().empty()) return setMessage(tr(L"No trigger uses ") + name);
    gQuickCustom.cue = only ? std::wstring(tr(L"Triggers that use ")) + name : std::wstring(tr(L"Find a trigger, a condition, an action or a block"));
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::Search;
    gQuickCustom.rows = trigFindRows;
    gQuickCustom.keep = only.has_value();  // (the uses: one after the other)
    gQuickCustom.run = trigFindGoTo;
    shellShowQuickPickerCustom();
}

// --- Find EUD error (Discord feedback #522) --------------------------------------------------------------------
// StarCraft: Remastered stops a map at an address that it does not permit, and its message has only a code. The code is
// the address (eudErrorAddress). The list shows the blocks that can use it, the most probable first.

// What an address that the game refused is, for the user.
inline std::wstring trigEudErrorPlace(uint32_t address) {
    wchar_t hex[16];
    std::swprintf(hex, 16, L"0x%08X", address);
    return std::wstring(tr(L"StarCraft refused address ")) + hex;
}
// The blocks for a code, as the quick picker's rows.
inline std::vector<PaletteUnit> trigEudErrorRows(uint32_t address) {
    std::vector<PaletteUnit> out;
    gTrigFindTargets.clear();
    std::map<const TriggerNode*, std::vector<int>> paths;
    std::function<void(const TriggerNode&, std::vector<int>)> walk = [&](const TriggerNode& n, std::vector<int> path) {
        paths[&n] = path;
        for (size_t i = 0; i < n.children.size(); ++i) {
            auto p = path;
            p.push_back(int(i));
            walk(n.children[i], p);
        }
    };
    for (size_t i = 0; i < gTE.set.roots.size(); ++i) walk(gTE.set.roots[i], {int(i)});
    for (const auto& s : gTE.set.eudErrorSuspects(trigMapInfo(), address, {.turbo = !gTE.project || gTE.project->turbo(), .unlimiter = gTE.project && gTE.project->unlimiter(), .scripts = gTE.project && gTE.project->ownScripts()})) {
        const auto at = paths.find(s.node);
        const TriggerDef* d = s.call ? TriggerDef::find(s.call->def) : nullptr;
        if (at == paths.end() || !d) continue;
        TrigBlockRef ref;
        TrigListRef conds, acts;
        conds.list = 0, acts.list = 1;
        if (!trigFindCall(s.node->conditions, conds, s.call, ref) && !trigFindCall(s.node->actions, acts, s.call, ref)) ref = {acts, -1};
        gTrigFindTargets.push_back({at->second, ref});
        using Why = stardraft::EudErrorSuspect::Why;
        const wchar_t* why = s.why == Why::SameAddress ? L"Uses this address" : s.why == Why::Address ? L"Calculates an address" : s.why == Why::ListIndex
                                 ? L"Calculates the number of a list item" : L"Calculates a player, a type or an entry";
        out.push_back(quickRow(int(gTrigFindTargets.size()) - 1, trigCallSentence(*d, *s.call), widen(s.node->shownName()) + L"  \x00B7  " + tr(why)));
    }
    return out;
}
std::wstring gameErrorCode();  // (core/game_watch.inc)
void trigFindEudError() {
    if (!activeProject()) return;
    std::wstring text = gSelfTest ? L"" : gameErrorCode();  // (StarCraft shows it now: no need to type it)
    std::optional<uint32_t> address;
    if (!shellPromptText(tr(L"Code in StarCraft's message (EUD ERROR: 0x\x2026)"), text) || text.empty()) return;
    address = stardraft::eudErrorAddress(narrow(text));
    if (!address) return shellWarningBox(tr(L"This is not an EUD error code. Type the code as StarCraft shows it, for example 0x6F033967."), tr(L"Find EUD error"));
    trigLoadSet();
    if (gWorkspace != Workspace::Triggers) setWorkspace(Workspace::Triggers);
    if (trigEudErrorRows(*address).empty())
        return shellInfoBox(trigEudErrorPlace(*address) + L".\n\n" +
                                tr(L"No block of this map calculates an address, a list item or a player. Look for the cause in your own scripts. An error that goes away after a new build can come back: each build puts the map's data in a different order."),
                            tr(L"Find EUD error"));
    gQuickCustom.cue = trigEudErrorPlace(*address) + tr(stardraft::eudMapMemory(*address) ? L", past the end of the map's data. Possible causes:" : L". Possible causes:");
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::Search;
    gQuickCustom.rows = [at = *address] { return trigEudErrorRows(at); };
    gQuickCustom.keep = true;  // (one after the other)
    gQuickCustom.run = trigFindGoTo;
    shellShowQuickPickerCustom();
}

// The Classic triggers page: each trigger (its conditions' line), condition and action.
struct CtFindTarget {
    int trigger, kind, entry;  // kind -1: the trigger
};
inline std::vector<CtFindTarget> gCtFindTargets;

// `only`: the triggers, conditions and actions that use the location or the unit type (TRG-139); with no use a message, and
// no list. None: all.
inline void ctFind(CtPageHost& h, std::optional<TriggerObjectRef> only = std::nullopt, const std::wstring& name = L"") {
    std::function<bool(const std::string&)> crigUses;
    ClassicKind kind = ClassicKind::Location;
    uint32_t value = 0;
    if (only) {
        const bool unitType = only->kind == TriggerObjectRef::Kind::UnitType;
        if (unitType) kind = ClassicKind::Unit;
        value = uint32_t(unitType ? only->unitType : only->location + 1);
        if (modTab() && unitType) crigUses = [u = only->unitType](const std::string& line) { return stardraft::cmbw::crigLineUsesUnitType(line, u); };
        else if (modTab() && appState().ed)
            crigUses = [n = appState().ed->locationName(only->location)](const std::string& line) { return stardraft::cmbw::crigLineUsesLocation(line, n); };
        if (classicUsesOf(h.model().trig.triggers, kind, value, crigUses).empty()) return h.message(tr(L"No trigger uses ") + name);
    }
    const bool uses = only.has_value();
    gQuickCustom.cue = uses ? std::wstring(tr(L"Triggers that use ")) + name : std::wstring(tr(L"Find a trigger, a condition or an action"));
    gQuickCustom.exact = false;
    gQuickCustom.icon = UiIcon::Search;
    gQuickCustom.rows = [&h, uses, kind, value, crigUses] {
        std::vector<PaletteUnit> out;
        gCtFindTargets.clear();
        const CtModel& m = h.model();
        const ClassicNames n = h.names(), all = ctSearchNames(n);
        for (int i = 0; i < int(m.trig.triggers.size()); ++i) {
            const ClassicTrigger& t = m.trig.triggers[size_t(i)];
            if (uses && classicUsesOf({t}, kind, value, crigUses).empty()) continue;
            const std::wstring title = std::wstring(tr(L"Trigger")) + L" " + std::to_wstring(i + 1);
            gCtFindTargets.push_back({i, -1, -1});
            const std::wstring conditions = t.conditionCount() ? ctTriggerLineOf(t, false, n) : std::wstring(tr(L"Always"));  // (as the list shows it)
            out.push_back(quickRow(int(gCtFindTargets.size()) - 1, title + L": " + conditions, ctTriggerLineOf(t, true, n), ctSearchTextOf(t, n)));
            for (int j = 0; j < t.conditionCount(); ++j) {
                const ClassicCondition& c = t.conditions[size_t(j)];
                if (uses && !classicConditionUses(c, kind, value, crigUses)) continue;
                gCtFindTargets.push_back({i, 0, j});
                if (c.crig) {  // a Cosmonarchy command: its sentence, found by its line too
                    out.push_back(quickRow(int(gCtFindTargets.size()) - 1, ctCrigReadable(*c.crig.p), title + L"  \x00B7  " + tr(L"Condition"),
                                           widen(c.crig->line)));
                    continue;
                }
                out.push_back(quickRow(int(gCtFindTargets.size()) - 1, widen(classicConditionText(c, n)), title + L"  \x00B7  " + tr(L"Condition"),
                                       widen(classicConditionText(c, all))));
            }
            for (int j = 0; j < t.actionCount(); ++j) {
                const ClassicAction& a = t.actions[size_t(j)];
                if (uses && !classicActionUses(a, kind, value, crigUses)) continue;
                const std::vector<const ClassicBatch*> scope = ctScopeOf(t, j);
                const auto textWith = [&](const ClassicNames& names) { return a.type == kClassicBlockType ? classicBatchText(*a.batch, names) : classicActionText(a, names, &scope); };
                gCtFindTargets.push_back({i, 1, j});
                if (a.crig) {
                    out.push_back(quickRow(int(gCtFindTargets.size()) - 1, ctCrigReadable(*a.crig.p), title + L"  \x00B7  " + tr(L"Action"),
                                           widen(a.crig->line)));
                    continue;
                }
                out.push_back(quickRow(int(gCtFindTargets.size()) - 1, widen(textWith(n)), title + L"  \x00B7  " + tr(L"Action"), widen(textWith(all))));
            }
        }
        return out;
    };
    gQuickCustom.keep = uses;
    gQuickCustom.run = [&h](int v) {
        if (v < 0 || v >= int(gCtFindTargets.size())) return;
        const CtFindTarget t = gCtFindTargets[size_t(v)];
        CtModel& m = h.model();
        if (t.trigger >= int(m.trig.triggers.size())) return;
        if (std::find(m.shown.begin(), m.shown.end(), t.trigger) == m.shown.end()) h.queryCleared();  // (hidden by the filter or the search)
        if (std::find(m.shown.begin(), m.shown.end(), t.trigger) == m.shown.end()) {  // under a folded heading: it opens
            for (int j = t.trigger - 1; j >= 0; --j)
                if (ctIsHeading(m.trig.triggers[size_t(j)])) {
                    m.folded.erase(m.trig.triggers[size_t(j)].actions[0].text);
                    break;
                }
            ctModelFill(m, h);
        }
        h.selectTrigger(t.trigger);
        if (t.kind >= 0) h.selectEntry(t.kind, t.entry);
    };
    shellShowQuickPickerCustom();
}
