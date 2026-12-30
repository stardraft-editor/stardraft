// The Classic triggers page's parts that both programs share (portable, core.inc; after views_classic_triggers.inc,
// views_classic_batch.inc, views_classic_value.inc and views_list_pick.inc): the entries' commands (add, duplicate,
// delete, turn off, move, copy and paste), the values of the selected entry and their pickers and pop-outs, the block
// dialog's program part, the right-click menus, the keys of the lists, the lists' program part (CtListHost), the side
// (the search, the count and the filter) and the editor (the selected entry's type, its flags and its values) as kit
// views, and the page's layout. The program's part is a CtPageHost: classic_triggers.inc on Windows,
// sdl_classic_triggers.inc on SDL.

// What the page's commands ask of the program, more than the model's commands (CtModelHost): the page's model, the
// map, the selected entry (the editor and the lists follow it), the editor's values again, the list's scroll, a sound's
// length, and the pickers, pop-outs, the block dialog and the menus. A picker or a menu opens at `at`, in the coordinates
// of the view `from`.
class CtPageHost : public CtModelHost {
public:
    virtual CtModel& model() = 0;
    virtual Editor& editor() = 0;
    virtual void selectEntry(int kind, int entry) = 0;  // the model's entry is set; the editor and the lists follow
    virtual void buildEditor() = 0;                     // the editor shows the selected entry's values again
    virtual void resetListScroll() = 0;                 // the trigger list goes back to its top (a new search or filter)
    virtual void entriesLaid() = 0;                     // the entries' height changed: the page places its parts again
    virtual uint32_t soundLength(const std::string& name) = 0;  // ms; 0 when the sound is not found
    // The searchable list (one pick): true with the picked value in `out`.
    virtual bool pickOne(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, const draw::View& from,
                         draw::Point at, std::string& out) = 0;
    // The multi-pick: true (OK) with the new checks in `checked`.
    virtual bool pickMany(const std::wstring& title, std::vector<ListPickItem> items, std::set<std::string>& checked, const std::wstring& okText,
                          const draw::View& from, draw::Point at) = 0;
    // The number pop-out (core/views_classic_value.inc): true (Set) with the digits in `out`.
    virtual bool editNumber(const std::wstring& title, const std::wstring& label, const std::wstring& current, std::wstring& out) = 0;
    // The text pop-out: true (Set) with the new text in `text`.
    virtual bool editText(const std::wstring& title, const std::wstring& label, std::string& text, bool lobby = false) = 0;
    virtual void typed() = 0;  // a key in a text of the editor changed the model: it goes into the map when the typing stops
    // The block dialog (core/views_classic_batch.inc, runBatchDialog): the button that closed it.
    // `bh` is the page's (CtBatchProgram); the host runs the dialog with gCtBatchView as its `shown`.
    virtual int editBlock(BatchHost& bh, ClassicBatch& b, bool editing) = 0;
    // A right-click menu of `items`: `run` gets the id of the item picked (it may run after this returns).
    virtual void menu(const draw::View& from, draw::Point at, const std::vector<CtMenuItem>& items, std::function<void(int)> run) = 0;
    // The search box is emptied and the filter shows all triggers (Find in triggers goes to a trigger they hide).
    virtual void queryCleared() {}
    // Edit as text (the trigger list's menu): the text window with the map's triggers, the caret at trigger `i`.
    virtual void editAsText(int /*i*/) {}
    // The page shows (its model can be read): a value selected on the map is set when the page is back.
    virtual bool pageShown() { return true; }
};

// Ctrl+C and Ctrl+V: a trigger, a condition or an action. The texts and sounds are kept as text, so a paste into
// another map gets that map's string ids.
struct ClassicTrigClip {
    int kind = -1;  // 0 condition, 1 action, 2 trigger
    std::vector<ClassicCondition> conditions;      // kind 0: the selected one, or the chosen ones
    std::vector<std::vector<ClassicAction>> rows;  // kind 1: the same, each an action, or a block with its children
    std::vector<ClassicTrigger> triggers;  // kind 2: the checked triggers (or the selected one), in the list's order
    std::vector<std::vector<std::pair<std::string, std::string>>> triggerTexts;  // per trigger, per action: the text and the sound
    std::vector<std::vector<std::pair<std::string, std::string>>> texts;  // per action of `rows`: the text and the sound
    UnitPropSlots props;  // the map's unit properties (an action has the number of one)
};
inline ClassicTrigClip gCtClip;
inline BatchView* gCtBatchView = nullptr;  // the block dialog (core/views_classic_batch.inc) while it is open

// --- The selected entry ---------------------------------------------------------------------------------------------

inline ClassicCondition* ctModelCondition(CtModel& m) {
    ClassicTrigger* t = ctModelSelectedMut(m);
    return t && m.kind == 0 && m.entry >= 0 && m.entry < t->conditionCount() ? &t->conditions[size_t(m.entry)] : nullptr;
}
inline ClassicAction* ctModelAction(CtModel& m) {
    ClassicTrigger* t = ctModelSelectedMut(m);
    return t && m.kind == 1 && m.entry >= 0 && m.entry < t->actionCount() ? &t->actions[size_t(m.entry)] : nullptr;
}
inline int ctEntryCount(const ClassicTrigger& t, int kind) { return kind ? t.actionCount() : t.conditionCount(); }
// The definition of the selected entry's type (its parameters), or nullptr.
inline const ClassicDef* ctModelDef(CtModel& m) {
    const ClassicCondition* c = ctModelCondition(m);
    const ClassicAction* a = ctModelAction(m);
    return c ? classicConditionDef(c->type) : a ? classicActionDef(a->type) : nullptr;
}

// The choices of a picker: value and text. Units, locations, switches, sounds and AI scripts come from the map and
// the game; a value that is not in the list (an EUD value) is added by ctChoices, so it shows and stays.
inline std::vector<std::pair<uint32_t, std::wstring>> ctKindChoices(CtPageHost& h, ClassicKind k) {
    std::vector<std::pair<uint32_t, std::wstring>> out;
    CtModel& m = h.model();
    Editor& ed = h.editor();
    const ClassicNames n = h.names();
    switch (k) {
    case ClassicKind::Unit:
        for (int u = 0; u < 228; ++u) out.emplace_back(u, unitDisplayName(u));
        for (uint32_t g : {229u, 230u, 231u, 232u, 228u}) out.emplace_back(g, widen(classicValueText(k, g, n)));
        out[228].second[0] = towupper(out[228].second[0]);
        for (size_t i = 229; i < out.size(); ++i) out[i].second[0] = towupper(out[i].second[0]);
        if (mapHasNewUnits())  // a map with a mod: its named units past the groups
            for (uint16_t u = 233; u < ed.unitTypes().size(); ++u)
                if (!ed.unitTypes()[u].name.empty()) out.emplace_back(u, unitDisplayName(u));
        break;
    case ClassicKind::Location:
        for (int i = 0; i < ed.locationCount(); ++i)
            if (ed.locationUsed(i) || i == kAnywhereLocation) out.emplace_back(uint32_t(i + 1), widen(ed.locationName(i)));
        break;
    case ClassicKind::Switch:
        for (uint32_t s = 0; s < 256; ++s) {
            const std::string name = ed.switchName(int(s));
            out.emplace_back(s, name.empty() ? tr(L"Switch ") + std::to_wstring(s + 1) : widen(name) + L" (" + std::to_wstring(s + 1) + L")");
        }
        break;
    case ClassicKind::Sound:  // the map's WAV list, then the sound files in the map that it does not name (TRG-182)
        out.emplace_back(0, L"No sound");
        for (uint32_t id : ed.soundStrings()) out.emplace_back(id, widen(m.strings.get(id)));
        for (const CtSoundChoice& f : ctSoundFileChoices(ed, m.strings)) out.emplace_back(f.value, widen(f.path) + (f.game ? tr(L" (game)") : L""));
        break;
    case ClassicKind::AiScript:
        for (const ClassicAiScript& s : m.ai) out.emplace_back(s.id, widen(s.name) + L" (" + widen(classicFourCC(s.id)) + L")");
        break;
    case ClassicKind::Player:
        for (const ClassicChoice& c : classicChoices(k)) out.emplace_back(c.value, widen(classicPlayerName(c.value, n)));
        break;
    default:
        for (const ClassicChoice& c : classicChoices(k)) {
            std::wstring s = widen(c.name);
            if (!s.empty()) s[0] = towupper(s[0]);
            out.emplace_back(c.value, s);
        }
    }
    return out;
}

// A choice as a row of a list: a unit type, a location or a switch with its number first (TRG-231).
inline std::wstring ctNumberedChoice(CtPageHost& h, ClassicKind k, uint32_t v, const std::wstring& label) {
    if (k == ClassicKind::Unit && v < kCtVariable && (v < 228 || v > 232)) return numberedLabel(int(v), label);
    if (k == ClassicKind::Location && v >= 1 && v < kCtVariable && int(v) != kAnywhereLocation + 1) return numberedLabel(int(v), label);
    if (k == ClassicKind::Switch && v < 256) {
        const std::string name = h.editor().switchName(int(v));
        return numberedLabel(int(v) + 1, name.empty() ? label : widen(name));
    }
    return label;
}
// The choices as the rows of a list: the unit types, players, locations and switches look as in every list.
inline std::vector<ListPickItem> ctChoiceRows(CtPageHost& h, ClassicKind k, const std::vector<std::pair<uint32_t, std::wstring>>& choices) {
    std::vector<ListPickItem> rows;
    for (const auto& [v, label] : choices) {
        const bool map = v < kCtVariable;  // (not a variable of a block)
        if (k == ClassicKind::Unit && map && (v < 228 || v > 232)) {
            rows.push_back(unitRow(int(v)));
            rows.back().label = ctNumberedChoice(h, k, v, label);  // (with its (EUD value))
        } else if (k == ClassicKind::Player && v < 12) {
            rows.push_back(playerRow(int(v)));
        } else {
            rows.push_back({ctNumberedChoice(h, k, v, label), k == ClassicKind::Unit && v >= 229 && v <= 232 ? L"Groups" : L"", std::to_string(v)});
            rows.back().kind = k == ClassicKind::Location ? "locations" : k == ClassicKind::Switch ? "switches" : k == ClassicKind::Player ? "players" : k == ClassicKind::Sound ? "sfxdata" : "";
        }
    }
    if (k != ClassicKind::Unit) return rows;
    std::stable_partition(rows.begin(), rows.end(), [](const ListPickItem& i) { return i.section != L"Groups"; });
    return unitRowsInSections(std::move(rows));
}

// The variable's depth of the selected action's field `f` (a condition has none): -1 when the field holds a value.
inline int ctVarDepthOf(CtModel& m, const ClassicCondition* c, ClassicField f) {
    const ClassicTrigger* t = ctModelSelected(m);
    if (c || !t) return -1;
    return ctVarDepthAt(*t, m.entry, f);
}
// The picker's choices, and the variables of the blocks that hold the selected action (a variable of this kind).
inline std::vector<std::pair<uint32_t, std::wstring>> ctChoices(CtPageHost& h, ClassicKind k, uint32_t current, ClassicField f) {
    CtModel& m = h.model();
    std::vector<std::pair<uint32_t, std::wstring>> out;
    const int slot = ctVarSlotOfField(f);
    if (const ClassicTrigger* t = ctModelSelected(m); t && slot >= 0 && m.kind == 1 && m.entry >= 0 && m.entry < t->actionCount()) {
        const ClassicAction& a = t->actions[size_t(m.entry)];
        const std::vector<const ClassicBatch*> scope = ctScopeOf(*t, m.entry);
        const auto noCount = [&](const ClassicBatch& b) {  // (a new unit of a Remastered mod in the block: it has no deaths, SCR-55)
            return k == ClassicKind::Unit && !modTab() && classicCountsDeaths(false, a.type) && std::any_of(b.values.begin(), b.values.end(), [](uint32_t v) { return v > 232; });
        };
        for (size_t d = 0; d < scope.size(); ++d)
            if (scope[d] && (!noCount(*scope[d]) || current == kCtVariable + uint32_t(d)) && classicVarAllowed(a, slot, scope[d]->kind) && classicBatchValueKind(scope[d]->kind) == k)
                out.emplace_back(kCtVariable + uint32_t(d), widen(classicBatchVariableText(*scope[d])));
    }
    for (auto& p : ctKindChoices(h, k)) out.push_back(std::move(p));
    // (Run AI script: the scripts that need no location, as the game's editor lists them; a town script there builds at
    // the map's top-left corner. Run AI script at location has them all.)
    if (const ClassicTrigger* t = ctModelSelected(m); k == ClassicKind::AiScript && t && m.kind == 1 && m.entry >= 0 && m.entry < t->actionCount() &&
                                                       t->actions[size_t(m.entry)].type == 15)
        std::erase_if(out, [&](const auto& p) {
            return p.first != current && std::any_of(m.ai.begin(), m.ai.end(), [&](const ClassicAiScript& s) { return s.id == p.first && s.location; });
        });
    // (a mod of Remastered: the game counts no deaths and no kills of a new unit, SCR-55)
    if (k == ClassicKind::Unit && !modTab()) {
        const ClassicCondition* c = ctModelCondition(m);
        const ClassicAction* a = ctModelAction(m);
        if ((c && classicCountsDeaths(true, c->type)) || (a && classicCountsDeaths(false, a->type)))
            std::erase_if(out, [&](const auto& p) { return p.first > 232 && p.first < kCtVariable && p.first != current; });
    }
    if (std::none_of(out.begin(), out.end(), [&](const auto& p) { return p.first == current; }))
        out.emplace_back(current, widen(classicValueText(k, current, h.names())) + tr(L" (EUD value)"));
    return out;
}

// A value's text on its button in the editor: the variable's name, the list's name, the number, or the first line of a
// text (dim "None" when empty).
inline std::wstring ctEditorValueText(CtPageHost& h, const ClassicParam& p, uint32_t v, int varDepth) {
    CtModel& m = h.model();
    if (varDepth >= 0) {
        const ClassicTrigger* t = ctModelSelected(m);
        const std::vector<const ClassicBatch*> scope = t ? ctScopeOf(*t, m.entry) : std::vector<const ClassicBatch*>{};
        if (size_t(varDepth) < scope.size() && scope[size_t(varDepth)]) return widen(classicBatchVariableText(*scope[size_t(varDepth)]));
    }
    const ClassicNames n = h.names();
    if (p.kind == ClassicKind::Text) {
        std::wstring s = widen(n.string(v));  // (the names' string is the text without its codes)
        for (wchar_t& ch : s)
            if (ch < 32) ch = L' ';
        return s.empty() ? L"None" : s;
    }
    if (ctPickerIsList(p.kind)) return ctChipTextOf(p, v, n, ctIsChoiceOf(h.editor(), m.ai, p.kind, v, p.kind == ClassicKind::Sound && v ? m.strings.get(v) : std::string()));
    return widen(classicValueText(p.kind, v, n));
}

// The selected entry's title: "Condition 2 of 3"; "Action 3 of 3" at the top, "Action 3 of 3 in For each unit" in a
// block (its place among the block's children).
inline std::wstring ctEntryTitle(CtModel& m, bool condition) {
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t || m.entry < 0) return L"";
    if (condition) return tr(L"Condition ") + std::to_wstring(m.entry + 1) + tr(L" of ") + std::to_wstring(t->conditionCount());
    const int entry = m.entry, n = t->actionCount();
    if (entry >= n) return L"";
    const int depth = t->actions[size_t(entry)].depth;
    int from = 0, to = n, parent = -1;
    for (int i = entry - 1; i >= 0; --i)  // the block that holds the row: the nearest row above that is less deep
        if (t->actions[size_t(i)].depth < depth) {
            parent = i, from = i + 1, to = t->blockEnd(i);
            break;
        }
    int siblings = 0, index = 0;
    for (int i = from; i < to; ++i)
        if (t->actions[size_t(i)].depth == depth && ++siblings && i == entry) index = siblings;
    std::wstring s = tr(L"Action ") + std::to_wstring(index) + tr(L" of ") + std::to_wstring(siblings);
    if (parent >= 0 && t->actions[size_t(parent)].batch) s += tr(L" in For each ") + widen(t->actions[size_t(parent)].batch->name);
    return s;
}

int ctCrigHeight(CtModel& m);  // (below: a Cosmonarchy map's Comment action, its CRIG rows; 0: none)
// The editor's height: a title row and the rows of values (two values in a row; a text takes a row).
// Whether the selected action's text is typed in the editor itself: a box of several lines (TRG-189). A Cosmonarchy map's
// Comment has its commands there (CrigView): its text opens in the pop-out.
inline bool ctTextInPlace(const ClassicAction* a) { return a && !(modTab() && a->type == kCtCommentType); }
// The text box's least height (its label over it, the box, two rows of color swatches) and its most, in 96-dpi pixels.
constexpr int kCtTextBoxH = 96 + 4 + 2 * kGameTextRowH, kCtTextBoxMaxH = kCtTextBoxH + 120;
inline int ctEditorHeight(CtModel& m, int step, int gap) {
    const ClassicCondition* c = ctModelCondition(m);
    const ClassicAction* a = ctModelAction(m);
    const ClassicDef* def = c ? classicConditionDef(c->type) : a && a->type != kClassicBlockType ? classicActionDef(a->type) : nullptr;
    const int rows = def ? int(def->params.size()) : 0;
    int texts = 0;
    if (def && ctTextInPlace(a))
        for (const ClassicParam& p : def->params)
            if (p.kind == ClassicKind::Text) texts += scale(kCtTextBoxH) + gap;
    if (texts) texts += scale(48);  // (the help under it)
    return step * (2 + std::max(1, rows)) + gap + texts + ctCrigHeight(m);  // (the title, the type and its buttons, a row per value: the right column's)
}

// Sets value `i` of the selected entry.
inline void ctSetValue(CtPageHost& h, int i, uint32_t v) {
    CtModel& m = h.model();
    ClassicCondition* c = ctModelCondition(m);
    ClassicAction* a = ctModelAction(m);
    const ClassicDef* def = c ? classicConditionDef(c->type) : a ? classicActionDef(a->type) : nullptr;
    if (!def || i < 0 || i >= int(def->params.size())) return;
    const ClassicParam& p = def->params[size_t(i)];
    if (a && ctVarSlotOfField(p.field) >= 0) {  // the variable: the field holds its block's depth; a value: none
        const int slot = ctVarSlotOfField(p.field);
        if (v >= kCtVariable) {
            a->var[size_t(slot)] = uint8_t(v - kCtVariable + 1);
            setClassicValue(*a, p.field, 0);
            h.changed();
            return;
        }
        a->var[size_t(slot)] = 0;
    }
    if (p.kind == ClassicKind::Sound && v >= kCtSoundFile && v < kCtVariable) {  // a sound file that no string names: a new one
        const std::vector<CtSoundChoice> files = ctSoundFileChoices(h.editor(), m.strings);
        const auto f = std::find_if(files.begin(), files.end(), [&](const CtSoundChoice& x) { return x.value == v; });
        if (f == files.end()) return;
        m.ownStrings.insert(v = m.strings.add(f->path));  // (Apply takes it out again when no action uses it)
    }
    if (c) setClassicValue(*c, p.field, v);
    else {
        setClassicValue(*a, p.field, v);
        if (p.kind == ClassicKind::Sound) a->time = v ? h.soundLength(m.strings.get(v)) : 0;  // Play WAV and Transmission hold the sound's length
    }
    h.changed();
}

// A text value of the selected entry: the map's string with this text (an existing one, else a new one); a text this
// page made is changed in place.
inline void ctSetText(CtPageHost& h, int i, const std::string& text) {
    CtModel& m = h.model();
    const ClassicAction* a = ctModelAction(m);
    const ClassicDef* def = a ? classicActionDef(a->type) : nullptr;
    if (!def || i < 0 || i >= int(def->params.size())) return;
    const ClassicParam& p = def->params[size_t(i)];
    uint32_t v = 0;
    const uint32_t old = a ? classicValue(*a, p.field) : 0;
    if (text.empty()) v = 0;
    else if (old && m.ownStrings.count(old)) m.textsChanged |= m.strings.get(old) != text, m.strings.set(old, text), v = old;
    else {
        for (uint32_t id = 1; id <= m.strings.size() && !v; ++id)
            if (m.strings.get(id) == text) v = id;
        if (v) m.ownStrings.erase(v);  // a string with the same text: now shared, never changed in place
        else m.ownStrings.insert(v = m.strings.add(text));
    }
    ctSetValue(h, i, v);
}

// A text typed in the editor: the lists show it at once; it goes into the map when the typing stops (one undo step).
inline void ctTypeText(CtPageHost& h, int i, const std::string& text) {
    CtModel& m = h.model();
    m.hold++;
    ctSetText(h, i, text);
    m.hold--;
    h.typed();
}

// A number value: the range the field keeps (a count up to 255, a unit up to 65535, never a variable's value).
inline uint32_t ctClampNumber(const ClassicParam& p, unsigned long long n) {
    uint32_t v = uint32_t(std::min<unsigned long long>(n, 0xFFFFFFFFull));
    if (p.kind == ClassicKind::Count) v = std::min<uint32_t>(v, 255);
    if (p.field == ClassicField::Unit) v = std::min<uint32_t>(v, 0xFFFF);
    return std::min<uint32_t>(v, kCtVariable - 1);
}

// Whether the action's text shows in the lobby's colors, not in those of the messages: Set mission objectives.
inline bool ctLobbyText(const ClassicAction* a) { return a && a->type == 12; }
// The pop-out of a number or a text value of the selected entry (parameter i), with Set and Cancel. Set sets the value.
inline void ctValuePopout(CtPageHost& h, int i) {
    CtModel& m = h.model();
    const ClassicCondition* c = ctModelCondition(m);
    const ClassicAction* a = ctModelAction(m);
    const ClassicDef* def = c ? classicConditionDef(c->type) : a ? classicActionDef(a->type) : nullptr;
    if (!def || i < 0 || i >= int(def->params.size())) return;
    const ClassicParam& p = def->params[size_t(i)];
    const uint32_t v = c ? classicValue(*c, p.field) : classicValue(*a, p.field);
    if (p.kind != ClassicKind::Text) {
        std::wstring number;
        if (!h.editNumber(ctKindLabel(p.kind, p.name), ctKindLabel(p.kind, p.name), std::to_wstring(v), number)) return;
        ctSetValue(h, i, ctClampNumber(p, std::wcstoull(number.c_str(), nullptr, 10)));
        h.buildEditor();
        return;
    }
    std::string text = m.strings.get(v);
    if (!h.editText(ctKindLabel(p.kind, p.name), ctKindLabel(p.kind, p.name), text, ctLobbyText(a))) return;
    ctSetText(h, i, text);
    h.buildEditor();
}

// The selected entry's type changes (the values it keeps: retypeClassicCondition, retypeClassicAction).
inline void ctSetType(CtPageHost& h, uint8_t type) {
    CtModel& m = h.model();
    if (ClassicCondition* c = ctModelCondition(m)) *c = retypeClassicCondition(*c, type);
    else if (ClassicAction* a = ctModelAction(m)) *a = retypeClassicAction(*a, type);
    if (ClassicTrigger* t = ctModelSelectedMut(m)) t->pruneBlocks();  // a variable whose field the new type does not hold goes
    h.changed();
    h.selectEntry(m.kind, m.entry);  // (the page lays out again: the editor's height follows the new type's values)
}
// The selected entry's flag (2: Turn off, 4: Always show) on or off.
inline void ctSetFlag(CtPageHost& h, uint8_t bit, bool on) {
    CtModel& m = h.model();
    uint8_t* flags = ctModelCondition(m) ? &ctModelCondition(m)->flags : ctModelAction(m) ? &ctModelAction(m)->flags : nullptr;
    if (flags) *flags = uint8_t(on ? *flags | bit : *flags & ~bit);
    h.changed();
}

// The list shows the triggers of a group (-1: all), or those with the words of a search. The selected trigger stays when
// it still shows, else the first one is selected.
inline void ctShowList(CtPageHost& h) {
    CtModel& m = h.model();
    h.resetListScroll();
    ctModelFill(m, h);
    h.selectTrigger(m.shown.empty() ? -1 : std::find(m.shown.begin(), m.shown.end(), m.sel) != m.shown.end() ? m.sel : m.shown[0]);
}
inline void ctSetFilter(CtPageHost& h, std::set<int> groups) {
    h.model().filter = std::move(groups);
    ctShowList(h);
}
inline void ctSetQuery(CtPageHost& h, const std::wstring& query) {
    h.model().query = query;
    ctShowList(h);
}

// --- Conditions and actions: add, duplicate, delete, turn off, move --------------------------------------------------

// (a trigger with a mod's command rows can have more than 64 rows: the list is full when their Comments would make more
// than 64 actions; the trigger is as before then)
inline bool ctTooLong(ClassicTrigger& t, const ClassicTrigger& before) {
    if (stardraft::cmbw::crigActionCount(t) <= kClassicActions) return false;
    t = before;
    return true;
}
inline bool ctInsertCondition(CtPageHost& h, const ClassicCondition& c, int at) {
    ClassicTrigger* t = ctModelSelectedMut(h.model());
    if (!t) return false;
    const ClassicTrigger before = *t;
    if (!t->addCondition(c, at) || ctTooLong(*t, before)) return false;
    h.selectEntry(0, at < 0 ? t->conditionCount() - 1 : at);
    h.changed();
    return true;
}
inline bool ctInsertAction(CtPageHost& h, const ClassicAction& a, int at) {
    ClassicTrigger* t = ctModelSelectedMut(h.model());
    if (!t) return false;
    const ClassicTrigger before = *t;
    if (!t->addAction(a, at) || ctTooLong(*t, before)) return false;
    h.model().collapsed.clear();  // the rows moved: the collapsed rows are not known any more
    h.selectEntry(1, at < 0 ? t->actionCount() - 1 : at);
    h.changed();
    return true;
}
// A new condition (action) of this type at the end of its list. A new action goes into the selected block (as its last
// child) when a block is selected.
inline bool ctAddEntry(CtPageHost& h, int kind, uint8_t type) {
    if (!kind) return ctInsertCondition(h, makeClassicCondition(type), -1);
    CtModel& m = h.model();
    ClassicTrigger* t = ctModelSelectedMut(m);
    if (t && m.kind == 1 && m.entry >= 0 && m.entry < t->actionCount() && t->actions[size_t(m.entry)].type == kClassicBlockType) {
        ClassicAction a = makeClassicAction(type);
        a.depth = uint8_t(t->actions[size_t(m.entry)].depth + 1);
        m.collapsed.erase(m.entry);
        return ctInsertAction(h, a, t->blockEnd(m.entry));
    }
    return ctInsertAction(h, makeClassicAction(type), -1);
}
// Several conditions or actions (roadmap R23): Ctrl+click adds a row to the chosen ones or takes it away, Shift+click
// chooses the rows from the last click to this one; a plain click chooses none. The chosen ones are of one kind (the
// selected entry's) in one trigger; the keys and the menu act on all of them.
inline std::vector<int> ctMarkedEntries(const CtModel& m) {
    if (m.markedOf != m.sel || m.markedKind != m.kind || m.markedEntries.empty()) return {};
    return std::vector<int>(m.markedEntries.begin(), m.markedEntries.end());
}
// The rows that a command on row `i` takes, in their order: all the chosen ones when it is one of them (an action of a chosen
// block goes with it), else `i`.
inline std::vector<int> ctChosenRows(const CtModel& m, int kind, int i) {
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t || i < 0 || i >= ctEntryCount(*t, kind)) return {};
    const std::vector<int> all = m.kind == kind ? ctMarkedEntries(m) : std::vector<int>{};
    if (all.size() < 2 || std::find(all.begin(), all.end(), i) == all.end()) return {i};
    std::vector<int> tops;
    for (int r : all)
        if (r < ctEntryCount(*t, kind) && (tops.empty() || !kind || r >= t->blockEnd(tops.back()))) tops.push_back(r);
    return tops;
}
// These rows are the chosen ones, and the first one is selected.
inline void ctChooseRows(CtPageHost& h, int kind, const std::vector<int>& rows) {
    CtModel& m = h.model();
    m.markedEntries.clear(), m.markedOf = m.sel, m.markedKind = kind;
    if (rows.size() > 1) m.markedEntries.insert(rows.begin(), rows.end());
    m.entryAnchor = rows.empty() ? -1 : rows[0];
    h.selectEntry(kind, m.entryAnchor);
}
// Several conditions before place `at` (the end when -1), as one change: all of them, or none when they do not fit. They are
// chosen then.
inline bool ctInsertConditions(CtPageHost& h, const std::vector<ClassicCondition>& all, int at) {
    ClassicTrigger* t = ctModelSelectedMut(h.model());
    if (!t || all.empty()) return false;
    const ClassicTrigger before = *t;
    std::vector<int> rows;
    int place = at < 0 ? t->conditionCount() : at;
    for (const ClassicCondition& c : all) {
        if (!t->addCondition(c, place)) return *t = before, false;
        rows.push_back(place++);
    }
    if (ctTooLong(*t, before)) return false;
    ctChooseRows(h, 0, rows);
    h.changed();
    return true;
}
// The same of actions and blocks with their children.
inline bool ctInsertActions(CtPageHost& h, const std::vector<std::vector<ClassicAction>>& all, int at, int depth) {
    ClassicTrigger* t = ctModelSelectedMut(h.model());
    if (!t || all.empty()) return false;
    const ClassicTrigger before = *t;
    std::vector<int> rows;
    int place = at < 0 ? t->actionCount() : at;
    for (const std::vector<ClassicAction>& part : all) {
        if (!t->pasteRows(part, place, depth)) return *t = before, false;
        rows.push_back(place), place += int(part.size());
    }
    if (ctTooLong(*t, before)) return false;
    h.model().collapsed.clear();
    ctChooseRows(h, 1, rows);
    h.changed();
    return true;
}
// A copy of the row, or of all the chosen ones, after the last of them (a block with its children).
inline void ctDuplicateEntry(CtPageHost& h, int kind, int i) {
    CtModel& m = h.model();
    const std::vector<int> rows = ctChosenRows(m, kind, i);
    if (rows.empty()) return;
    const ClassicTrigger& t = *ctModelSelected(m);
    if (!kind) {
        std::vector<ClassicCondition> all;
        for (int r : rows) all.push_back(t.conditions[size_t(r)]);
        if (!ctInsertConditions(h, all, rows.back() + 1)) h.message(L"The list is full");
        return;
    }
    std::vector<std::vector<ClassicAction>> all;
    for (int r : rows) {
        all.push_back(t.subtreeRows(r));
        for (const ClassicAction& a : all.back()) m.ownStrings.erase(a.text);  // shared now
    }
    if (!ctInsertActions(h, all, t.blockEnd(rows.back()), t.actions[size_t(rows.back())].depth)) h.message(L"The list is full");
}
inline void ctDeleteEntry(CtPageHost& h, int kind, int i) {
    CtModel& m = h.model();
    ClassicTrigger* t = ctModelSelectedMut(m);
    if (!t || i < 0 || i >= ctEntryCount(*t, kind)) return;
    if (kind) t->removeAction(i);
    else t->removeCondition(i);
    m.collapsed.clear(), m.markedEntries.clear();
    const int n = ctEntryCount(*t, kind);
    h.selectEntry(kind, n ? std::min(i, n - 1) : -1);
    h.changed();
}
// The row, or all the chosen ones: last first, one change.
inline void ctDeleteEntries(CtPageHost& h, int kind, int i) {
    CtModel& m = h.model();
    const std::vector<int> rows = ctChosenRows(m, kind, i);
    if (rows.size() < 2) return ctDeleteEntry(h, kind, i);
    m.hold++;
    for (auto it = rows.rbegin(); it != rows.rend(); ++it) ctDeleteEntry(h, kind, *it);
    m.hold--;
    h.changed();
    h.message(std::to_wstring(rows.size()) + (kind ? tr(L" actions deleted") : tr(L" conditions deleted")));
}
inline void ctClickEntry(CtPageHost& h, int kind, int i) {
    CtModel& m = h.model();
    const bool ctrl = h.ctrl(), shift = h.shift();
    if (m.markedOf != m.sel || m.markedKind != kind) m.markedEntries.clear(), m.markedOf = m.sel, m.markedKind = kind;
    if (shift && m.entryAnchor >= 0) {
        m.markedEntries.clear();
        for (int k = std::min(m.entryAnchor, i); k <= std::max(m.entryAnchor, i); ++k) m.markedEntries.insert(k);
    } else if (ctrl) {
        if (m.entry >= 0 && m.kind == kind && m.markedEntries.empty()) m.markedEntries.insert(m.entry);  // (the selected one is chosen too)
        if (!m.markedEntries.erase(i)) m.markedEntries.insert(i);
        m.entryAnchor = i;
    } else {
        m.markedEntries.clear(), m.entryAnchor = i;
    }
    h.selectEntry(kind, i);
    h.invalidate();
}
inline void ctToggleEntry(CtPageHost& h, int kind, int i) {
    CtModel& m = h.model();
    ClassicTrigger* t = ctModelSelectedMut(m);
    if (!t || i < 0 || i >= ctEntryCount(*t, kind)) return;
    if (kind && t->actions[size_t(i)].type == kClassicBlockType) return;  // a block is not turned off: its actions are
    const auto flags = [&](int r) -> uint8_t& { return kind ? t->actions[size_t(r)].flags : t->conditions[size_t(r)].flags; };
    const bool off = !(flags(i) & 2);
    std::vector<int> rows = m.kind == kind ? ctMarkedEntries(m) : std::vector<int>{};  // (all the chosen ones, as this one)
    if (std::find(rows.begin(), rows.end(), i) == rows.end()) rows = {i};
    for (int r : rows)
        if (r < ctEntryCount(*t, kind) && !(kind && t->actions[size_t(r)].type == kClassicBlockType)) flags(r) = uint8_t(off ? flags(r) | 2 : flags(r) & ~2);
    h.selectEntry(kind, i);
    h.changed();
}
// Moves entry `from` to place `to` (in the list without it).
inline void ctMoveEntry(CtPageHost& h, int kind, int from, int to) {
    ClassicTrigger* t = ctModelSelectedMut(h.model());
    if (!t) return;
    const int n = ctEntryCount(*t, kind);
    if (from < 0 || from >= n || to < 0 || to >= n || to == from) return;
    if (kind) t->moveAction(from, to);
    else t->moveCondition(from, to);
    h.model().collapsed.clear();
    h.selectEntry(kind, to);
    h.changed();
}
// Moves the row `from`, or all the chosen rows when it is one of them, before the row `before` (the rows' count: at the end).
// A block goes with its actions. A place that would take a row out of its block changes nothing.
inline void ctMoveEntries(CtPageHost& h, int kind, int from, int before) {
    CtModel& m = h.model();
    ClassicTrigger* t = ctModelSelectedMut(m);
    const int n = t ? ctEntryCount(*t, kind) : 0;
    if (from < 0 || from >= n) return;
    std::vector<int> rows = m.kind == kind ? ctMarkedEntries(m) : std::vector<int>{};
    if (rows.size() < 2 || std::find(rows.begin(), rows.end(), from) == rows.end()) rows = {from};
    const auto end = [&](int i) { return kind ? t->blockEnd(i) : i + 1; };
    const std::vector<int> tops = ctChosenRows(m, kind, from);
    before = std::clamp(before, 0, n);
    for (int r : tops)
        if (before >= r && before < end(r)) before = end(r);  // (in a row that moves: after it)
    const int anchor = before;
    std::vector<int> ids(static_cast<size_t>(n));  // the row that is at each place now, by its number before the move
    std::iota(ids.begin(), ids.end(), 0);
    const auto place = [&](int id) { return int(std::find(ids.begin(), ids.end(), id) - ids.begin()); };
    bool moved = false;
    for (int r : tops) {
        const int at = place(r), size = end(at) - at;
        const std::vector<int> part(ids.begin() + at, ids.begin() + at + size);
        const std::vector<int> was = ids;
        ids.erase(ids.begin() + at, ids.begin() + at + size);
        const int to = place(anchor);  // (none: the end)
        const int next = to < at ? to : to + size;  // (the row at `to`, in the list as it is)
        if (to == at || (kind && next < n && t->actions[size_t(next)].depth > t->actions[size_t(at)].depth)) {
            ids = was;
            continue;
        }
        if (kind) t->moveAction(at, to);
        else t->moveCondition(at, to);
        ids.insert(ids.begin() + to, part.begin(), part.end());
        moved = true;
    }
    if (!moved) return h.invalidate();
    m.collapsed.clear(), m.markedEntries.clear();
    m.markedOf = m.sel, m.markedKind = kind;
    if (rows.size() > 1)
        for (int r : rows) m.markedEntries.insert(place(r));
    m.entryAnchor = place(from);
    h.selectEntry(kind, place(from));
    h.changed();
}
// Alt+Up and Alt+Down (Ctrl too): the selected row, or all the chosen ones, by one place.
inline void ctNudgeEntry(CtPageHost& h, int kind, int i, int by) {
    const std::vector<int> rows = ctChosenRows(h.model(), kind, i);
    const ClassicTrigger* t = ctModelSelected(h.model());
    if (!t || rows.empty()) return;
    if (rows.size() < 2) return ctMoveEntry(h, kind, i, i + by);
    const int last = kind ? t->blockEnd(rows.back()) : rows.back() + 1;
    if (by < 0 ? rows.front() > 0 : last < ctEntryCount(*t, kind)) ctMoveEntries(h, kind, i, by < 0 ? rows.front() - 1 : last + 1);
}
// Can the action move into the block before it (in), or out of its block (out)? A trial on a copy.
inline bool ctCanMove(CtModel& m, int i, bool in) {
    const ClassicTrigger* t = ctModelSelected(m);
    return t && ctCanMoveRow(*t, i, in);
}
// Moves the action at row i one level in or out (Ctrl+Right and Ctrl+Left; the row's buttons).
inline void ctMoveRow(CtPageHost& h, int i, bool in) {
    ClassicTrigger* t = ctModelSelectedMut(h.model());
    if (!t) return;
    const bool moved = in ? t->indentAction(i) : t->outdentAction(i);
    if (!moved) return;
    h.model().collapsed.clear();
    h.changed();
    h.buildEditor();
}

// --- Copy and paste --------------------------------------------------------------------------------------------------

inline std::pair<std::string, std::string> ctActionTexts(CtModel& m, const ClassicAction& a) { return {m.strings.get(a.text), m.strings.get(a.wav)}; }
// The action's text and sound as this map's strings (an id that has no string stays as it is).
inline void ctResolveTexts(CtModel& m, ClassicAction& a, const std::pair<std::string, std::string>& texts) {
    if (!texts.first.empty()) a.text = classicStringId(m.strings, texts.first), m.ownStrings.erase(a.text);
    if (!texts.second.empty()) a.wav = classicStringId(m.strings, texts.second), m.ownStrings.erase(a.wav);
}
inline void ctCopy(CtPageHost& h, bool trigger) {
    CtModel& m = h.model();
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t) return;
    if (trigger) {  // the checked triggers (or the selected one), in the list's order
        gCtClip = {};
        gCtClip.props = m.props;
        gCtClip.kind = 2;
        for (int i : ctModelTargets(m)) {
            const ClassicTrigger& c = m.trig.triggers[size_t(i)];
            gCtClip.triggers.push_back(c);
            gCtClip.triggerTexts.emplace_back();
            for (const ClassicAction& a : c.actions) gCtClip.triggerTexts.back().push_back(ctActionTexts(m, a));
        }
        return h.message(gCtClip.triggers.size() > 1 ? L"Copied the triggers" : L"Copied the trigger");
    }
    if (m.entry < 0 || m.entry >= ctEntryCount(*t, m.kind)) return;
    gCtClip = {};
    gCtClip.props = m.props;
    gCtClip.kind = m.kind;
    const std::vector<int> rows = ctChosenRows(m, m.kind, m.entry);
    for (int r : rows) {
        if (!m.kind) {
            gCtClip.conditions.push_back(t->conditions[size_t(r)]);
            continue;
        }
        gCtClip.rows.push_back(t->subtreeRows(r));  // (a block takes its children with it)
        gCtClip.texts.emplace_back();
        for (const ClassicAction& a : gCtClip.rows.back()) gCtClip.texts.back().push_back(ctActionTexts(m, a));
    }
    if (rows.size() > 1) return h.message(tr(L"Copied ") + std::to_wstring(rows.size()) + tr(L" blocks"));
    h.message(!m.kind ? L"Copied the condition" : gCtClip.rows[0].size() > 1 ? L"Copied the block" : L"Copied the action");
}
// A pasted action, maybe from another map: the number of this map's unit properties with the same values. `used`: the
// numbers in use, with those of the rows pasted before it. False: all 64 are in use (its number is 0, none).
inline bool ctResolveProps(CtModel& m, ClassicAction& a, std::set<uint32_t>& used) {
    if (a.type != kCtCreateWithProps || a.number < 1 || a.number > uint32_t(UnitPropSlots::kCount)) return true;
    a.number = m.props.put(gCtClip.props.value(a.number), 0, used);
    if (a.number) used.insert(a.number);
    return a.number != 0;
}
inline void ctPaste(CtPageHost& h) {
    CtModel& m = h.model();
    std::set<uint32_t> props = ctPropsInUse(m.trig.triggers);
    const UnitPropSlots propsWas = m.props;  // (a paste that does not fit changes nothing)
    bool propsFit = true;
    const std::wstring noProps = tr(L"Pasted, but with no unit properties: the map has 64 sets, and all are in use");
    if (gCtClip.kind == 2) {  // each after the one before it: the selected trigger, then the pasted ones (one undo step)
        m.hold++;
        for (size_t k = 0; k < gCtClip.triggers.size(); ++k) {
            ClassicTrigger n = gCtClip.triggers[k];
            const auto& texts = gCtClip.triggerTexts[k];
            for (size_t i = 0; i < n.actions.size() && i < texts.size(); ++i) ctResolveTexts(m, n.actions[i], texts[i]), propsFit = ctResolveProps(m, n.actions[i], props) && propsFit;
            ctModelInsertTrigger(m, h, ctModelFreshCopy(m, n));
        }
        m.hold--;
        m.marked.clear();
        h.changed();
        return h.message(!propsFit ? noProps : gCtClip.triggers.size() > 1 ? L"Pasted the triggers" : L"Pasted the trigger");
    }
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t || gCtClip.kind < 0) return;
    bool ok;
    if (gCtClip.kind) {
        // After the selected action (after its block, at its depth); at the end of the trigger when none is selected.
        int at = -1, depth = 0;
        if (const std::vector<int> after = m.kind == 1 ? ctChosenRows(m, 1, m.entry) : std::vector<int>{}; !after.empty())  // (the last chosen one)
            at = t->blockEnd(after.back()), depth = t->actions[size_t(after.back())].depth;
        std::vector<std::vector<ClassicAction>> rows = gCtClip.rows;
        for (size_t k = 0; k < rows.size() && k < gCtClip.texts.size(); ++k)
            for (size_t i = 0; i < rows[k].size() && i < gCtClip.texts[k].size(); ++i)
                ctResolveTexts(m, rows[k][i], gCtClip.texts[k][i]), propsFit = ctResolveProps(m, rows[k][i], props) && propsFit;
        ok = ctInsertActions(h, rows, at, depth);
        if (!ok) m.props = propsWas;
        return h.message(!ok ? std::wstring(L"The list is full") : !propsFit ? noProps
                         : rows.size() > 1 ? tr(L"Pasted ") + std::to_wstring(rows.size()) + tr(L" blocks") : std::wstring(rows[0].size() > 1 ? L"Pasted the block" : L"Pasted the action"));
    }
    const std::vector<int> after = m.kind == 0 ? ctChosenRows(m, 0, m.entry) : std::vector<int>{};
    ok = ctInsertConditions(h, gCtClip.conditions, after.empty() ? -1 : after.back() + 1);
    h.message(!ok ? std::wstring(L"The list is full")
              : gCtClip.conditions.size() > 1 ? tr(L"Pasted ") + std::to_wstring(gCtClip.conditions.size()) + tr(L" blocks") : std::wstring(L"Pasted the condition"));
}

// --- The pickers, the pop-outs and the block dialog ------------------------------------------------------------------

// After a value was selected on the map (core/map_pick.inc): the page shows the same trigger and entry again. False
// when the page or the entry is not there now (the value then does not change).
inline bool ctReselect(CtPageHost& h, int sel, int kind, int entry) {
    if (!h.pageShown()) return false;
    CtModel& m = h.model();
    if (sel < 0 || sel >= int(m.trig.triggers.size())) return false;
    if (m.sel != sel) {
        if (std::find(m.shown.begin(), m.shown.end(), sel) == m.shown.end()) h.queryCleared();
        h.selectTrigger(sel);
    }
    if (m.kind != kind || m.entry != entry) {
        const ClassicTrigger& t = m.trig.triggers[size_t(sel)];
        if (entry < 0 || entry >= ctEntryCount(t, kind)) return false;
        h.selectEntry(kind, entry);
    }
    return m.sel == sel && m.kind == kind && m.entry == entry;
}

// "Select on the map..." in a location's list (TRG-134): the location by a click on the map; the value is set when the
// page is back (one change, which goes into the map: TRG-136).
inline void ctStartLocationPick(CtPageHost& h, int pi) {
    CtModel& m = h.model();
    const ClassicDef* def = ctModelDef(m);
    if (!def || pi < 0 || pi >= int(def->params.size())) return;
    const ClassicCondition* c = ctModelCondition(m);
    const ClassicParam p = def->params[size_t(pi)];
    const uint32_t v = c ? classicValue(*c, p.field) : ctModelAction(m) ? classicValue(*ctModelAction(m), p.field) : 0;
    MapPickRequest r;
    r.kind = MapPickKind::Location;
    r.currentLocation = int(v) - 1;
    r.what = std::wstring(tr(ctKindLabel(p.kind, p.name))) + L": " + widen(def->name);
    gValueApplied = false;  // (the page goes: no next value)
    CtPageHost* hp = &h;
    const int sel = m.sel, kind = m.kind, entry = m.entry, type = def->type;
    r.done = [hp, sel, kind, entry, type, pi](const MapPickResult& res) {
        const ClassicDef* now = ctReselect(*hp, sel, kind, entry) ? ctModelDef(hp->model()) : nullptr;
        if (!now || now->type != type) return setMessage(tr(L"Could not change the value. Its condition or action no longer exists."));
        ctSetValue(*hp, pi, uint32_t(res.location + 1));
        hp->buildEditor();
        if (const Editor* ed = appState().ed.get()) setMessage(tr(L"Selected ") + widen(ed->locationName(res.location)));
    };
    mapPickStart(std::move(r));
}

// The searchable list of a parameter's values (a unit, a location, a switch, ...), with the variables that fit it
// first. It opens at `at` in `from`; one click selects.
inline void ctPickValue(CtPageHost& h, int pi, const draw::View& from, draw::Point at) {
    CtModel& m = h.model();
    ClassicCondition* c = ctModelCondition(m);
    ClassicAction* a = ctModelAction(m);
    const ClassicDef* def = c ? classicConditionDef(c->type) : a ? classicActionDef(a->type) : nullptr;
    if (!def || pi < 0 || pi >= int(def->params.size())) return;
    const ClassicParam& p = def->params[size_t(pi)];
    const int vd = ctVarDepthOf(m, c, p.field);
    const uint32_t v = vd >= 0 ? kCtVariable + uint32_t(vd) : c ? classicValue(*c, p.field) : classicValue(*a, p.field);
    std::vector<ListPickItem> items;
    if (p.kind == ClassicKind::Location) items.push_back({tr(L"Select on map\x2026"), L"", "\x01map"});  // (TRG-134)
    for (ListPickItem& it : ctChoiceRows(h, p.kind, ctChoices(h, p.kind, v, p.field))) items.push_back(std::move(it));
    std::string picked;
    if (!h.pickOne(ctKindLabel(p.kind, p.name), std::move(items), std::to_string(v), from, at, picked) || picked.empty()) return;
    if (picked == "\x01map") return ctStartLocationPick(h, pi);
    const uint32_t nv = uint32_t(std::stoul(picked));
    if (nv == v) return;
    ctSetValue(h, pi, nv);
    h.buildEditor();
}
// A value of the selected entry was clicked (its chip in the entries, or its field in the editor): a list of choices
// under it, or the value's pop-out (a number or a text).
// The selected entry's Cosmonarchy command (CRIG), or nullptr.
inline const ClassicCrig* ctModelCrig(CtModel& m) {
    const ClassicCondition* c = ctModelCondition(m);
    const ClassicAction* a = ctModelAction(m);
    if (c && c->type == kClassicCrigType && c->crig) return c->crig.p.get();
    if (a && a->type == kClassicCrigType && a->crig) return a->crig.p.get();
    return nullptr;
}
// The selected Cosmonarchy command's new line (one undo step).
inline void ctSetCrigLine(CtPageHost& h, const std::string& line) {
    CtModel& m = h.model();
    const ClassicCrig* old = ctModelCrig(m);
    if (!old || old->line == line) return;
    auto c = std::make_shared<ClassicCrig>(*old);
    c->line = line;
    if (ClassicCondition* k = ctModelCondition(m)) k->crig.p = c;
    else if (ClassicAction* a = ctModelAction(m)) a->crig.p = c;
    h.changed();
}
// A Cosmonarchy command's value chip (core/views_crigs.inc): its list or its typed value.
inline void ctCrigArgClick(CtPageHost& h, int k, const draw::View& from, draw::Rect r, int step = 0);  // (`step`: the mouse wheel, 1 or -1)
// Edit as text (an entry's menu): the selected Cosmonarchy command's whole line, typed as the comment has it (also a
// command that StarDraft 2 does not know yet; GitHub #316).
inline void ctCrigEditText(CtPageHost& h) {
    const ClassicCrig* row = ctModelCrig(h.model());
    if (!row) return;
    std::string v = row->line;
    if (h.editText(tr(L"Line of the comment"), tr(L"Line of the comment"), v)) ctSetCrigLine(h, v);
}

// The properties of Create unit with properties: the list stays open until Esc, then the change goes into the map. The
// action gets the number of the map's properties with these values (UnitPropSlots::put).
inline void ctPickUnitProps(CtPageHost& h, int pi, const draw::View& from, draw::Point at) {
    CtModel& m = h.model();
    const ClassicAction* a = ctModelAction(m);
    if (!a) return;
    const uint32_t was = a->number;
    const auto start = unitPropsRead(m.props.value(was));
    auto fields = start;
    for (std::string pick; h.pickOne(tr(L"Unit properties"), unitPropsItems(fields), "", from, at, pick);) unitPropsPicked(fields, pick);
    gValueApplied = true;  // (Esc is how this list closes)
    if (fields == start) return;
    int users = 0;  // (the actions with its number: one of them alone changes it in place)
    for (const ClassicTrigger& t : m.trig.triggers)
        for (int i = 0; i < t.actionCount(); ++i) users += t.actions[size_t(i)].type == a->type && t.actions[size_t(i)].number == was;
    const uint32_t n = m.props.put(unitPropsValue(fields), users == 1 ? was : 0, ctPropsInUse(m.trig.triggers));
    if (!n) return h.message(tr(L"Not changed: the map has 64 sets of unit properties, and all are in use"));
    if (n == was) h.changed();
    else ctSetValue(h, pi, n);
    h.buildEditor();
}

// The rows of the saved values of a mod's campaign (core/saved_values.inc): the list of a chip, and the rows that the add lists offer.
void savedChipClick(CtPageHost& h, int chip, const draw::View& from, draw::Rect r);
void savedChipStep(CtPageHost& h, int chip, int dir);
std::vector<ListPickItem> savedAddItems(int kind);
void savedAdd(CtPageHost& h, int kind, const std::string& picked);
bool savedRow(const CtModel& m, const ClassicCondition* c, const ClassicAction* a);
inline void ctValueClick(CtPageHost& h, int pi, const draw::View& from, draw::Rect r) {
    if (pi >= kSavedChip) return savedChipClick(h, pi, from, r);
    if (ctModelCrig(h.model())) return ctCrigArgClick(h, pi, from, r);
    const ClassicDef* def = ctModelDef(h.model());
    if (!def || pi < 0 || pi >= int(def->params.size())) return;
    if (def->params[size_t(pi)].kind == ClassicKind::UnitProperties && ctModelAction(h.model()))
        return ctPickUnitProps(h, pi, from, {r.left, r.bottom + scale(2)});
    if (!ctPickerIsList(def->params[size_t(pi)].kind)) return ctValuePopout(h, pi);  // a number or a text: its pop-out
    ctPickValue(h, pi, from, {r.left, r.bottom + scale(2)});
}
// The wheel over a value chip (`dir` 1: the next, -1: the one before): its entry is selected, then a value of a list goes
// to the next choice (it stops at the ends) and a number goes up or down by 1. A text stays (its pop-out edits it).
inline void ctStepValue(CtPageHost& h, int kind, int i, int pi, int dir) {
    CtModel& m = h.model();
    if (m.kind != kind || m.entry != i) h.selectEntry(kind, i);
    if (pi >= kSavedChip) return savedChipStep(h, pi, dir);
    ClassicCondition* c = ctModelCondition(m);
    ClassicAction* a = ctModelAction(m);
    const ClassicDef* def = c ? classicConditionDef(c->type) : a ? classicActionDef(a->type) : nullptr;
    if (!def || pi < 0 || pi >= int(def->params.size())) return;
    const ClassicParam& p = def->params[size_t(pi)];
    if (p.kind == ClassicKind::Text || p.kind == ClassicKind::UnitProperties || ctVarDepthOf(m, c, p.field) >= 0) return;  // (a text; a block's variable)
    const uint32_t v = c ? classicValue(*c, p.field) : classicValue(*a, p.field);
    uint32_t nv = v;
    if (ctPickerIsList(p.kind)) {
        const auto choices = ctChoices(h, p.kind, v, p.field);
        int at = -1;
        for (size_t k = 0; k < choices.size(); ++k)
            if (choices[k].first == v) at = int(k);
        const int to = std::clamp(at + dir, 0, int(choices.size()) - 1);
        if (choices.empty() || at < 0 || to == at) return;
        nv = choices[size_t(to)].first;
    } else {
        if (dir < 0 && v == 0) return;
        nv = ctClampNumber(p, dir > 0 ? (unsigned long long)v + 1 : (unsigned long long)v - 1);
    }
    if (nv == v) return;
    ctSetValue(h, pi, nv);
    h.buildEditor();
}
// A value chip of the entries was clicked: its entry is selected first.
inline void ctChipClick(CtPageHost& h, int kind, int i, int pi, const draw::View& from, draw::Rect chip) {
    CtModel& m = h.model();
    if (m.kind != kind || m.entry != i) h.selectEntry(kind, i);
    ctValueClick(h, pi, from, chip);
}

// "+ condition", "+ action": the game's conditions (actions) to select from.
// When new blocks are offered (kClassicBatchesOffered), they come first in the actions' list (a section "Blocks"),
// then the actions (section "Actions").
inline std::vector<ListPickItem> ctAddItems(int kind) {
    std::vector<ListPickItem> items;
    const bool blocks = kind && kClassicBatchesOffered;
    items = savedAddItems(kind);  // (the saved values of a mod's campaign first, in a section of their own)
    const bool saved = !items.empty();
    if (blocks)
        for (const ClassicBlockKind& k : classicBlockKinds()) {
            ListPickItem it;
            it.label = tr(L"For each ") + widen(k.name), it.section = L"Blocks", it.value = "block:" + std::to_string(int(k.kind));
            items.push_back(std::move(it));
        }
    const bool crigs = modTab();  // (a Cosmonarchy map: its commands too, after the game's; those on each player's screen in a section of their own)
    for (const ClassicDef* def : kind ? classicActionDefs() : classicConditionDefs()) {
        ListPickItem it;
        it.label = widen(def->name), it.value = std::to_string(def->type);
        if (blocks || crigs || saved) it.section = kind ? L"Actions" : L"Conditions";
        items.push_back(std::move(it));
    }
    if (crigs) {
        const auto& all = stardraft::cmbw::crigCommands();
        for (const size_t i : stardraft::cmbw::crigAddList(kind != 0)) {
            ListPickItem it;
            it.label = widen(stardraft::cmbw::crigTitle(all[i]));
            it.section = !kind ? L"Conditions" : all[i].kind == "local_action" ? tr(L"Actions on each player's screen") : L"Actions";
            it.value = "crig:" + std::to_string(i);
            items.push_back(std::move(it));
        }
    }
    return items;
}

// A new Cosmonarchy command (CRIG `i`, crigCommands) at the end of the conditions or the actions.
inline bool ctAddCrig(CtPageHost& h, int kind, size_t i) {
    const auto& all = stardraft::cmbw::crigCommands();
    if (i >= all.size()) return false;
    auto c = std::make_shared<ClassicCrig>();
    c->line = stardraft::cmbw::crigNewLine(all[i]);
    if (!kind) {
        ClassicCondition row;
        row.type = kClassicCrigType, row.crig.p = c;
        return ctInsertCondition(h, row, -1);
    }
    ClassicAction row;
    row.type = kClassicCrigType, row.crig.p = c;
    return ctInsertAction(h, row, -1);
}

// The block dialog's program part (core/views_classic_batch.inc has the dialog): the values' names, the kind's values
// for the multi-pick, and the picker, which opens under the Add values button.
class CtBatchProgram final : public BatchHost {
public:
    explicit CtBatchProgram(CtPageHost& h) : h_(h) {}
    std::wstring valueText(ClassicBatchKind kind, uint32_t v) override { return widen(classicValueText(classicBatchValueKind(kind), v, h_.names())); }
    std::vector<std::pair<uint32_t, std::wstring>> offeredValues(ClassicBatchKind kind) override {
        return ctKindChoices(h_, classicBatchValueKind(kind));
    }
    bool pickValues(ClassicBatchKind kind, const std::vector<std::pair<uint32_t, std::wstring>>& offered, std::set<uint32_t>& checked, draw::Point at) override {
        BatchView* shown = gCtBatchView;  // (the dialog that is open: the picker opens over it)
        if (!shown) return false;
        const std::vector<ListPickItem> items = ctChoiceRows(h_, classicBatchValueKind(kind), offered);
        std::set<std::string> ch;
        for (uint32_t v : checked) ch.insert(std::to_string(v));
        const draw::Point o = shown->origin();  // (`at` is in the dialog's window: the picker takes it in the view's)
        if (!h_.pickMany(L"Search values", items, ch, L"Set", *shown, {at.x - o.x, at.y - o.y})) return false;
        checked.clear();
        for (const ListPickItem& it : items)
            if (ch.count(it.value)) checked.insert(uint32_t(std::stoul(it.value)));
        return true;
    }

private:
    CtPageHost& h_;
};

// Make a block in the selected trigger, or change a block (its variable, its values). `kind`: the kind of a new block
// (the picker's choice); an edited block (the action at `editRow`) keeps its kind until it has no values.
inline void ctBatchClick(CtPageHost& h, ClassicBatchKind kind, int editRow) {
    CtModel& m = h.model();
    ClassicTrigger* t = ctModelSelectedMut(m);
    if (!t) return;
    const int row = editRow;
    const bool editing = row >= 0 && row < t->actionCount() && t->actions[size_t(row)].type == kClassicBlockType;
    if (!editing && stardraft::cmbw::crigActionCount(*t) >= kClassicActions) return h.message(L"A trigger has at most 64 actions");
    ClassicBatch b = editing ? *t->actions[size_t(row)].batch : ClassicBatch{};
    if (!editing) b.kind = kind, b.name = batchDefaultName(kind);
    CtBatchProgram program(h);
    const int r = h.editBlock(program, b, editing);
    t = ctModelSelectedMut(m);  // (the dialog ran: the selection is the same, but the trigger is read again)
    if (!t) return;
    if (r == kBatchRemove && editing) {
        t->unwrapAction(row);  // the block goes; its actions stay, one level out
        m.collapsed.clear();
        h.message(L"Removed the block");
        h.selectEntry(1, -1);
    } else if (r == kBatchOk && editing) {
        t->actions[size_t(row)].batch = std::make_shared<ClassicBatch>(b);
        t->pruneBlocks();
        h.message(L"Changed the block");
    } else if (r == kBatchOk) {  // a new block goes into the selected block (as its last child), else at the end
        ClassicAction blk;
        blk.type = kClassicBlockType;
        blk.batch = std::make_shared<ClassicBatch>(b);
        const int sel = m.entry;
        const bool inBlock = m.kind == 1 && sel >= 0 && sel < t->actionCount() && t->actions[size_t(sel)].type == kClassicBlockType;
        const int at = inBlock ? t->blockEnd(sel) : -1;
        if (inBlock) blk.depth = uint8_t(t->actions[size_t(sel)].depth + 1), m.collapsed.erase(sel);
        t->addAction(blk, at);
        h.message(L"Added a block");
        h.selectEntry(1, at >= 0 ? at : t->actionCount() - 1);
    } else {
        return;
    }
    ctModelFill(m, h);
    h.buildEditor();
    h.updateHeader();
    h.changed();
}

// "+ condition" or "+ action" was clicked: the list of the types under it (`link` in `from`); a block opens its dialog.
// `add` adds a condition or an action. When it did, the new entry's first value opens, then the next at each Enter (TRG-245).
template <class F>
inline void ctAddThenValues(CtPageHost& h, F&& add) {
    auto count = [&h] {
        const ClassicTrigger* t = ctModelSelected(h.model());
        return t ? t->conditionCount() + t->actionCount() : 0;
    };
    const int before = count();
    add();
    CtModel& m = h.model();
    if (count() > before) m.next = {m.kind, m.entry}, shellHoldKeys(true);
}
inline void ctAddClick(CtPageHost& h, int kind, const draw::View& from, draw::Rect link) {
    std::string picked;
    if (!h.pickOne(kind ? tr(L"Search actions") : tr(L"Search conditions"), ctAddItems(kind), "", from, {link.left, link.bottom + scale(2)}, picked) || picked.empty())
        return;
    if (picked.rfind("block:", 0) == 0) return ctBatchClick(h, ClassicBatchKind(std::stoi(picked.substr(6))), -1);
    if (picked.rfind("crig:", 0) == 0) {
        return ctAddThenValues(h, [&] { ctAddCrig(h, kind, size_t(std::stoul(picked.substr(5)))); });
    }
    if (picked.rfind("saved:", 0) == 0) return ctAddThenValues(h, [&] { savedAdd(h, kind, picked.substr(6)); });
    ctAddThenValues(h, [&] { ctAddEntry(h, kind, uint8_t(std::stoi(picked))); });
}

// Players: the players and forces that run the selected trigger (multi-pick: each checked or not), under `from`.
inline void ctPlayersClick(CtPageHost& h, const draw::View& from) {
    CtModel& m = h.model();
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t) return;
    std::set<std::string> checked;
    std::vector<ListPickItem> items = ctPlayerItems(*t, h.names(), checked);
    if (!h.pickMany(L"Search players", std::move(items), checked, L"Set", from, {0, from.height() + scale(2)})) return;
    ctModelSetPlayers(m, h, checked);
}

// --- Headings (roadmap R59) -------------------------------------------------------------------------------------------

// A heading's arrow: the triggers under it fold, or show again (the page's own state: the map does not change).
inline void ctFoldHeading(CtPageHost& h, int i) {
    CtModel& m = h.model();
    if (i < 0 || i >= int(m.trig.triggers.size()) || !ctIsHeading(m.trig.triggers[size_t(i)])) return;
    const uint32_t key = m.trig.triggers[size_t(i)].actions[0].text;
    if (!m.folded.erase(key)) m.folded.insert(key);
    ctModelFill(m, h);
    h.invalidate();
}
// Add a heading: a trigger with only a Comment action of the typed text, after the selected trigger.
inline void ctAddHeading(CtPageHost& h) {
    std::string text;
    if (!h.editText(tr(L"Add heading"), tr(L"Heading"), text) || text.empty()) return;
    CtModel& m = h.model();
    ClassicTrigger n = ClassicTrigger::make();
    ctPlayersShown(m, n);  // (it shows under the filter, as Add a trigger's)
    n.addAction(makeClassicAction(kCtCommentType));
    // A string of its own: another text with the same words does not change with it, and it folds alone.
    const uint32_t v = m.strings.add(text);
    m.ownStrings.insert(v);
    n.actions[0].text = v;
    ctModelInsertTrigger(m, h, std::move(n));
    h.changed();
}

// --- The right-click menus and the keys ------------------------------------------------------------------------------

// The right-click menus of the rows (the same commands as the rows' buttons and the keys). A right click on a row that
// is not checked selects it first (and the checks go).
inline void ctTriggerMenu(CtPageHost& h, int i, const draw::View& from, draw::Point at) {
    CtModel& m = h.model();
    if (i < 0)  // the list's empty space: a paste goes where Ctrl+V puts it (after the selected trigger, else at the end)
        return h.menu(from, at, ctTriggerListMenuItems(gCtClip.kind == 2), [&h](int pick) {
            if (pick == kCtmPaste) ctPaste(h);
            else if (pick == kCtmHeading) ctAddHeading(h);
        });
    if (!m.marked.count(i)) m.marked.clear(), h.selectTrigger(i);
    const ClassicTrigger* t = ctModelSelected(m);
    h.menu(from, at, ctTriggerMenuItems(t && t->disabled(), gCtClip.kind == 2), [&h](int pick) {
        CtModel& mm = h.model();
        switch (pick) {
        case kCtmToggle: return ctModelToggleTriggers(mm, h);
        case kCtmDuplicate: return ctModelDuplicateTriggers(mm, h);
        case kCtmDelete: return ctModelDeleteTriggers(mm, h);
        case kCtmCopy: return ctCopy(h, true);
        case kCtmPaste: return ctPaste(h);
        case kCtmHeading: return ctAddHeading(h);
        case kCtmText: return h.editAsText(mm.sel);
        }
    });
}
// The right-click menu of an entry's row: the row's commands (a block: its edit, no turn off).
inline void ctEntryMenu(CtPageHost& h, int kind, int i, const draw::View& from, draw::Point at) {
    CtModel& m = h.model();
    const std::vector<int> rows = ctChosenRows(m, kind, i);
    if (rows.size() < 2) m.markedEntries.clear();  // (one of the chosen rows: the menu acts on all of them)
    h.selectEntry(kind, i);
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t || rows.empty()) return;
    const bool block = kind && t->actions[size_t(i)].type == kClassicBlockType;
    const bool off = kind ? (t->actions[size_t(i)].flags & 2) != 0 : (t->conditions[size_t(i)].flags & 2) != 0;
    CtEntryMenuState st;
    st.isAction = kind != 0, st.block = block, st.off = off;
    st.canMoveOut = kind && ctCanMove(m, i, false), st.canMoveIn = kind && ctCanMove(m, i, true);
    st.canPaste = gCtClip.kind == (kind ? 1 : 0);
    st.crig = ctModelCrig(m) != nullptr;
    st.canMoveUp = rows.front() > 0, st.canMoveDown = (kind ? t->blockEnd(rows.back()) : rows.back() + 1) < ctEntryCount(*t, kind);
    h.menu(from, at, ctEntryMenuItems(st), [&h, kind, i](int pick) {
        switch (pick) {
        case kCtmCrigText: return ctCrigEditText(h);
        case kCtmBlock: return ctBatchClick(h, ClassicBatchKind::Unit, i);
        case kCtmToggle: return ctToggleEntry(h, kind, i);
        case kCtmOut: return ctMoveRow(h, i, false);
        case kCtmIn: return ctMoveRow(h, i, true);
        case kCtmDuplicate: return ctDuplicateEntry(h, kind, i);
        case kCtmDelete: return ctDeleteEntries(h, kind, i);
        case kCtmCut: return ctCopy(h, false), ctDeleteEntries(h, kind, i);
        case kCtmUp: return ctNudgeEntry(h, kind, i, -1);
        case kCtmDown: return ctNudgeEntry(h, kind, i, 1);
        case kCtmCopy: return ctCopy(h, false);
        case kCtmPaste: return ctPaste(h);
        }
    });
}

// The keys of a painted list: Delete, Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+D, Ctrl+Up and Ctrl+Down (move), Up and Down (select),
// Ctrl+Left and Ctrl+Right (an action out of or into a block). True when the key is one of them.
inline void ctQuickAdd(CtPageHost& h);  // (core/views_trigger_quick.inc)
inline bool ctListKey(CtPageHost& h, bool isList, const draw::KeyEvent& e) {
    using draw::Key;
    if (!e.down) return false;
    CtModel& m = h.model();
    const bool ctrl = (e.mods & draw::kCtrl) != 0;
    const Key k = e.key;
    if (ctrl && k == Key('C')) return ctCopy(h, isList), true;
    if (ctrl && k == Key('X')) {  // cut: copy, then delete (a block with its children)
        if (isList) {
            if (m.sel < 0) return true;  // (no trigger selected: nothing to cut)
            ctCopy(h, true);
            return ctModelDeleteTriggers(m, h), true;  // (the checked ones, as the copy took them)
        }
        if (m.entry < 0) return true;
        ctCopy(h, false);
        return ctDeleteEntries(h, m.kind, m.entry), true;
    }
    if (ctrl && k == Key('V')) return ctPaste(h), true;
    if (!ctrl && !(e.mods & (draw::kAlt | draw::kShift)) && k == Key('Q')) return ctQuickAdd(h), true;  // Quick add (core/views_trigger_quick.inc)
    if (isList) {  // the checked triggers (Ctrl or Shift click) when there are some, else the selected one
        if (k == Key::Delete) return ctModelDeleteTriggers(m, h), true;
        if (ctrl && k == Key('D')) return ctModelDuplicateTriggers(m, h), true;
        if (k != Key::Up && k != Key::Down) return false;
        const auto at = std::find(m.shown.begin(), m.shown.end(), m.sel);
        if (at == m.shown.end()) return true;
        const int i = int(at - m.shown.begin());
        const int to = i + (k == Key::Up ? -1 : 1);
        if (to < 0 || to >= int(m.shown.size())) return true;
        if (ctrl || (e.mods & draw::kAlt)) ctModelMoveShown(m, h, i, to);
        else ctModelClickTrigger(m, h, m.shown[size_t(to)]);  // (Shift: the rows from the anchor to it)
        return true;
    }
    const ClassicTrigger* t = ctModelSelected(m);
    if (ctrl && (k == Key('D') || k == Key('A'))) {  // the selected row, or all the chosen ones, again; all the rows of its list
        if (!t || m.entry < 0) return true;
        if (k == Key('D')) return ctDuplicateEntry(h, m.kind, m.entry), true;
        std::vector<int> all(size_t(ctEntryCount(*t, m.kind)));
        std::iota(all.begin(), all.end(), 0);
        return ctChooseRows(h, m.kind, all), h.invalidate(), true;
    }
    if (k != Key::Delete && k != Key::Up && k != Key::Down && !(ctrl && (k == Key::Left || k == Key::Right))) return false;
    if (!t || m.entry < 0) return true;
    const bool move = (ctrl || (e.mods & draw::kAlt)) && (k == Key::Up || k == Key::Down);
    if (k == Key::Delete) return ctDeleteEntries(h, m.kind, m.entry), true;
    if (!move && !ctrl && (e.mods & draw::kShift)) {  // Shift+Up and Shift+Down: the chosen rows grow or shrink
        if (ctMarkedEntries(m).empty()) m.entryAnchor = m.entry;
        const int to = std::clamp(m.entry + (k == Key::Up ? -1 : 1), 0, ctEntryCount(*t, m.kind) - 1), from = std::max(0, m.entryAnchor);
        m.markedEntries.clear(), m.markedOf = m.sel, m.markedKind = m.kind;
        for (int r = std::min(from, to); r <= std::max(from, to); ++r) m.markedEntries.insert(r);
        return h.selectEntry(m.kind, to), h.invalidate(), true;
    }
    if (!move) m.markedEntries.clear();  // (the arrows choose one row again)
    if (ctrl && (k == Key::Left || k == Key::Right)) {  // Move in, Move out
        if (m.kind == 1) ctMoveRow(h, m.entry, k == Key::Right);
        return true;
    }
    const int to = m.entry + (k == Key::Up ? -1 : 1);
    if (move) return ctNudgeEntry(h, m.kind, m.entry, to - m.entry), true;
    if (to >= 0 && to < ctEntryCount(*t, m.kind)) h.selectEntry(m.kind, to);
    else if (k == Key::Down && m.kind == 0 && t->actionCount()) h.selectEntry(1, 0);
    else if (k == Key::Up && m.kind == 1 && t->conditionCount()) h.selectEntry(0, t->conditionCount() - 1);
    return true;
}

// --- The lists' program part ------------------------------------------------------------------------------------------

// The two painted lists' host (core/views_classic_triggers.inc: CtListView): the page's state and its commands, the same
// on both systems. The page sets `list` and `entries` to its two list views (the menus and pickers open from them).
class CtPageList final : public CtListHost {
public:
    explicit CtPageList(CtPageHost& h) : h_(h) {}
    const draw::View* list = nullptr;
    const draw::View* entries = nullptr;

    const std::vector<ClassicTrigger>& triggers() const override { return h_.model().trig.triggers; }
    const std::vector<int>& shown() const override { return h_.model().shown; }
    const ClassicTrigger* selectedTrigger() const override { return ctModelSelected(h_.model()); }
    int selectedIndex() const override { return h_.model().sel; }
    bool marked(int i) const override { return h_.model().marked.count(i) != 0; }
    int entryKind() const override { return h_.model().kind; }
    int entryIndex() const override { return h_.model().entry; }
    bool collapsed(int i) const override { return h_.model().collapsed.count(i) != 0; }
    ClassicNames names() const override { return h_.names(); }
    std::wstring chipText(const ClassicParam& p, uint32_t v) override {
        return ctChipTextOf(p, v, h_.names(), !ctPickerIsList(p.kind) ||
                                                  ctIsChoiceOf(h_.editor(), h_.model().ai, p.kind, v, p.kind == ClassicKind::Sound && v ? h_.model().strings.get(v) : std::string()));
    }
    std::wstring chipTip(const ClassicParam& p) override { return ctKindLabel(p.kind, p.name); }
    void clickTrigger(int i) override { ctModelClickTrigger(h_.model(), h_, i); }
    void foldHeading(int i) override { ctFoldHeading(h_, i); }
    bool headingFolded(int i) const override {
        const CtModel& m = h_.model();
        return i >= 0 && i < int(m.trig.triggers.size()) && ctIsHeading(m.trig.triggers[size_t(i)]) && m.folded.count(m.trig.triggers[size_t(i)].actions[0].text);
    }
    void toggleTrigger(int i) override { ctModelToggleOne(h_.model(), h_, i); }
    void duplicateTrigger(int i) override { ctModelDuplicateTrigger(h_.model(), h_, i); }
    void deleteTrigger(int i) override { ctModelDeleteTrigger(h_.model(), h_, i); }
    void moveShown(int from, int to) override { ctModelMoveShown(h_.model(), h_, from, to); }
    void addTrigger() override { ctModelAddTrigger(h_.model(), h_); }
    void triggerMenu(int i, draw::Point at) override {
        if (list) ctTriggerMenu(h_, i, *list, at);
    }
    void selectEntry(int kind, int i) override { h_.selectEntry(kind, i); }
    void clickEntry(int kind, int i) override { ctClickEntry(h_, kind, i); }
    bool entryMarked(int kind, int i) const override {
        const CtModel& m = h_.model();
        return m.markedOf == m.sel && m.markedKind == kind && m.kind == kind && m.markedEntries.count(i);
    }
    void toggleEntry(int kind, int i) override { ctToggleEntry(h_, kind, i); }
    void duplicateEntry(int kind, int i) override { ctDuplicateEntry(h_, kind, i); }
    void deleteEntry(int kind, int i) override { ctDeleteEntries(h_, kind, i); }
    void moveEntry(int kind, int from, int before) override { ctMoveEntries(h_, kind, from, before); }
    void moveRow(int i, bool in) override { ctMoveRow(h_, i, in); }
    void editBlock(int i) override {
        h_.selectEntry(1, i);
        ctBatchClick(h_, ClassicBatchKind::Unit, i);
    }
    void entryMenu(int kind, int i, draw::Point at) override {
        if (entries) ctEntryMenu(h_, kind, i, *entries, at);
    }
    void addClick(int kind, draw::Rect link) override {
        if (entries) ctAddClick(h_, kind, *entries, link);
    }
    void addKey(int kind) override {
        if (const auto* v = dynamic_cast<const CtListView*>(entries)) v->addFromKey(kind);
    }
    void chipStep(int kind, int i, int pi, int dir) override {
        CtModel& m = h_.model();
        if (m.kind != kind || m.entry != i) h_.selectEntry(kind, i);
        if (!ctModelCrig(m)) ctStepValue(h_, kind, i, pi, dir);
        else if (entries) ctCrigArgClick(h_, pi, *entries, {}, dir);
    }
    void chipClick(int kind, int i, int pi, draw::Rect chip) override {
        if (entries) ctChipClick(h_, kind, i, pi, *entries, chip);
    }
    CtNextValue* nextValue() override { return &h_.model().next; }
    void openNextValue(int kind, int i, int pi, draw::Rect chip) override {
        shellPost([this, sel = h_.model().sel, kind, i, pi, chip] {  // (the entries are painting)
            auto same = [&] { return h_.pageShown() && entries && h_.model().sel == sel && h_.model().kind == kind && h_.model().entry == i; };
            if (!same()) return shellHoldKeys(false);
            if (const ClassicCrig* row = ctModelCrig(h_.model())) {  // (a command's values, not the rest of its line)
                const auto l = stardraft::cmbw::parseCrigLine(row->line);
                if (!l.command || pi >= int(l.command->args.size())) return shellHoldKeys(false);
            }
            gValueApplied = false;
            gCtAdding = true;
            ctValueClick(h_, pi, *entries, chip);
            gCtAdding = false;  // (the program can quit here, and the page is gone then: same() asks first)
            const bool on = gValueApplied && same();
            shellHoldKeys(on);
            if (on) h_.model().next = {kind, i, pi}, const_cast<draw::View*>(entries)->invalidate();
        });
    }
    void toggleCollapsed(int i) override {
        CtModel& m = h_.model();
        if (m.collapsed.count(i)) m.collapsed.erase(i);
        else m.collapsed.insert(i);
        h_.changed();
    }
    void entriesLaid(int /*height*/) override { h_.entriesLaid(); }
    bool listKey(bool isList, const draw::KeyEvent& e) override { return ctListKey(h_, isList, e); }

private:
    CtPageHost& h_;
};

// --- The side and the editor (kit views) ------------------------------------------------------------------------------

// The page's sizes (96-dpi pixels; the native page's): the search's row and the filter's row at the left, the editor's
// title row and its values (a label and a field; two in a row, a text takes a row).
namespace ctLayoutPx {
constexpr int kEditTitleW = 360, kEditTitleH = 28;            // the editor's title ("Action 1 of 2")
constexpr int kTypeX = 370, kTypeW = 200, kTurnOffX = 580, kTurnOffW = 110, kAlwaysX = 700, kAlwaysW = 140, kTitleRowDown = 2;
constexpr int kValueLabelW = 110, kValueW = 260, kValueColGap = 24, kTextMaxW = 560, kTextCut = 16;
}  // namespace ctLayoutPx

// A value's field in the editor: the value's text in a field box with a chevron; a click (Space, Enter) opens its list or
// pop-out, the mouse wheel steps the value (onStep: 1 the next, -1 the one before; as a dropdown's). (The native page's
// value buttons were drawn so: paintDarkButton's BS_LEFT face.)
class CtPickButton final : public draw::View {
public:
    std::function<void()> onClick;
    std::function<void(int dir)> onStep;
    void setText(std::wstring t) {
        text_ = std::move(t);
        invalidate();
    }
    const std::wstring& text() const { return text_; }
    void setTip(std::wstring t) { tip_ = std::move(t); }

    void paint(draw::Canvas& c) override {
        const draw::Rect r{0, 0, width(), height()};
        c.fill(r, kBg);  // (the page's ground around the round corners)
        kitpaint::drawFieldBox(c, r, hasFocus() ? kitpaint::Field::Focus : hot_ ? kitpaint::Field::Hot : kitpaint::Field::Normal);
        c.text({r.left + scale(8), r.top, r.right - scale(22), r.bottom}, text_, kText, draw::kMiddle | draw::kEllipsis);
        kitpaint::drawGlyph(c, {r.right - scale(20), r.top, r.right - scale(6), r.bottom}, UiIcon::Dropdown, hot_ ? kText : kDim, 9);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const bool inside = e.pt.x >= 0 && e.pt.y >= 0 && e.pt.x < width() && e.pt.y < height();
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (inside != hot_) hot_ = inside, invalidate();
            return true;
        case draw::MouseKind::Leave:
            if (hot_ && !down_) hot_ = false, invalidate();
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button != 0) return false;
            down_ = true;
            if (draw::Host* h = host()) h->capture(*this, true), h->focus(*this);
            return true;
        case draw::MouseKind::Up:
            if (e.button != 0 || !down_) return false;
            down_ = false;
            if (draw::Host* h = host()) h->capture(*this, false);
            hot_ = inside;
            invalidate();
            if (inside && onClick) onClick();
            return true;
        case draw::MouseKind::Wheel: {  // away from the user: the one before; a part of a notch waits
            if (!onStep || e.horizontal) return false;
            // (only when the wheel's gesture allows it, draw::wheelMayStep: a scroll past a field changes nothing)
            if (!draw::wheelStep(e)) return wheel_ = 0, false;
            wheel_ += e.wheel;
            // (a step makes the editor's fields again: this one goes; the wheel's gesture, which noted the step, lets
            // the next notches step the new one under the pointer)
            const std::function<void(int)> step = onStep;
            while (wheel_ >= 1) wheel_ -= 1, step(-1);
            while (wheel_ <= -1) wheel_ += 1, step(1);
            return true;
        }
        default: return false;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.key != draw::Key::Space && e.key != draw::Key::Enter)) return false;
        if (onClick) onClick();
        return true;
    }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    draw::Rect wheelTarget(draw::Point) override { return onStep ? draw::Rect{0, 0, width(), height()} : draw::Rect{}; }  // (draw::WheelGesture)
    std::wstring tip(draw::Point) override { return tip_; }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }

private:
    std::wstring text_, tip_;
    bool hot_ = false, down_ = false;
    float wheel_ = 0;  // (a part of a wheel notch)
};

// The side of the page above the trigger list: the search box (the triggers whose text has its words).
class CtSideView final : public draw::View {
public:
    CtSideView() {
        search.setPlaceholder(L"Search triggers");
        search.onChange = [this] {
            if (onSearch) onSearch(search.text());
        };
        add(search, {0, 0, 0, 0});
    }
    SearchBox search;
    std::function<void(const std::wstring&)> onSearch;

    void resized() override { search.setFrame({0, 0, width(), scale(stardraft::kit::kFieldH)}); }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg); }
};

// The players' menu, which the field over the trigger list opens: All triggers and each player and force with its number of
// triggers. A click on a row shows only its triggers and closes the menu; a click on its check box adds or removes it, and the
// menu stays open. A new trigger is for the ticked ones. The rows: the players in the game and All players always, the others that
// a trigger has, and the triggers that no player runs.
class CtPlayersView final : public draw::View {
public:
    std::function<void(const std::set<int>& groups)> onPick;  // (empty: all triggers; kCtNoPlayers)
    std::function<void()> onDone;                             // the menu closes

    void refresh(const CtModel& m, const ClassicNames& n, const Editor* ed) {
        rows_.clear();
        pick_ = m.filter;
        std::array<int, kClassicGroups> count{};
        int none = 0;
        for (const ClassicTrigger& t : m.trig.triggers) {
            for (int g = 0; g < kClassicGroups; ++g) count[size_t(g)] += t.players[size_t(g)] != 0;
            none += ctNoPlayers(t);
        }
        rows_.push_back({-1, tr(L"All triggers"), int(m.trig.triggers.size())});
        for (int g : kCtGroups) {
            bool show = count[size_t(g)] > 0 || g == 17 || m.filter.count(g);
            if (g < 8 && ed && ed->isOpen()) {
                const Editor::Controller k = ed->player(g).controller;
                show |= k == Editor::Controller::Human || k == Editor::Controller::Computer || k == Editor::Controller::Rescue || k == Editor::Controller::Neutral;
            }
            if (show) rows_.push_back({g, widen(classicPlayerName(uint32_t(g), n)), count[size_t(g)]});
        }
        if (none || m.filter.count(kCtNoPlayers)) rows_.push_back({kCtNoPlayers, tr(L"No players"), none});
        for (size_t i = rows_.size(); i-- > 0;)
            if (ticked(rows_[i])) at_ = int(i);
        invalidate();
    }
    static int rowH() { return scale(28); }  // (the pick lists')
    static int pad() { return scale(4); }
    int contentHeight() const { return rowH() * int(rows_.size()); }
    // (in the pop-out's 1 px border)
    draw::Point menuSize(int fieldW) const { return {std::max(fieldW, scale(240)) - 2, std::min(contentHeight(), 20 * rowH()) + 2 * pad()}; }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        scrollTo(scroll_);
        c.pushClip({0, pad(), width(), height() - pad()});
        for (int k = 0; k < int(rows_.size()); ++k) {
            const Row& row = rows_[size_t(k)];
            const draw::Rect r{pad(), pad() + k * rowH() - scroll_, width() - pad(), pad() + (k + 1) * rowH() - scroll_};
            if (r.bottom <= 0 || r.top >= height()) continue;
            if (k == at_) c.roundBox({r.left, r.top + scale(1), r.right, r.bottom - scale(1)}, kSel, kSel, float(scale(stardraft::kit::kRadius)));
            const int box = scale(14), top = (r.top + r.bottom - box) / 2;
            kitpaint::drawCheckMark(c, {r.left + scale(8), top, r.left + scale(8) + box, top + box}, ticked(row), k == at_ && boxHot_, true);
            const int x = r.left + kBoxW();
            if (row.group >= 0 && row.group < 8) ctPlayerSquare(c, x + scale(2), (r.top + r.bottom) / 2, scale(12), row.group);
            else {
                const int s = scale(16), y = (r.top + r.bottom - s) / 2;
                const bool all = row.group == -1, none = row.group == kCtNoPlayers;
                c.icon({x, y, x + s, y + s}, int(all ? UiIcon::Triggers : none ? UiIcon::Warning : UiIcon::Units), all ? kAccent : none ? kWarn : kDim, s);
            }
            const std::wstring many = std::to_wstring(row.count);
            const int right = r.right - scale(10);
            c.text({x + scale(24), r.top, right - c.measure(many) - scale(8), r.bottom}, row.name, row.count || row.group == -1 ? kText : kDim, draw::kMiddle | draw::kEllipsis);
            c.text({x, r.top, right, r.bottom}, many, row.count ? kDim : kFaint, draw::kMiddle | draw::kRight);
        }
        c.popClip();
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int k = rowAt(e.pt);
        const bool box = k >= 0 && e.pt.x < pad() + kBoxW();
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (k >= 0 && (k != at_ || box != boxHot_)) at_ = k, boxHot_ = box, invalidate();
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button != 0) return false;
            if (k >= 0) at_ = k, box ? toggle() : pickOnly();
            return true;
        case draw::MouseKind::Wheel:
            if (e.horizontal) return false;
            scrollTo(scroll_ - int(std::lround(draw::wheelDistance(e, float(rowH()) * 3.0f))));
            return true;
        default: return false;
        }
    }
    // Up and Down: the row before or after; Space ticks it; Enter shows only it; Esc closes the menu.
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        switch (e.key) {
        case draw::Key::Space: return toggle(), true;
        case draw::Key::Enter: return pickOnly(), true;
        case draw::Key::Escape:
            if (onDone) onDone();
            return true;
        case draw::Key::Up:
        case draw::Key::Down: {
            at_ = std::clamp(at_ + (e.key == draw::Key::Up ? -1 : 1), 0, std::max(0, int(rows_.size()) - 1));
            boxHot_ = false;
            const int top = at_ * rowH();  // (it comes into view)
            scrollTo(std::max(std::min(scroll_, top), top + rowH() + 2 * pad() - height()));
            invalidate();
            return true;
        }
        default: return false;
        }
    }
    bool focusable() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int k = rowAt(p);
        return k >= 0 && rows_[size_t(k)].group == kCtNoPlayers ? std::wstring(L"These triggers never run, because they have no player") : std::wstring();
    }
    bool hoverTip() const override { return true; }
    // The closed field: the ticked rows' names, and the color of a player on its own.
    stardraft::kit::DropdownItem field() const {
        stardraft::kit::DropdownItem it;
        for (const Row& r : rows_)
            if (ticked(r)) it.label += (it.label.empty() ? L"" : L", ") + r.name;
        if (pick_.size() == 1 && *pick_.begin() >= 0 && *pick_.begin() < 8) {
            it.swatch = playerSwatch(*pick_.begin());
        }
        return it;
    }
    // (--check classicrows: the rows)
    std::string check() const {
        std::string s = "players:";
        for (const Row& r : rows_) s += (ticked(r) ? " [" : " ") + narrow(r.name) + " " + std::to_string(r.count) + (ticked(r) ? "]" : "") + (&r == &rows_.back() ? "" : ",");
        return s;
    }

private:
    struct Row {
        int group = -1;
        std::wstring name;
        int count = 0;
    };
    static int kBoxW() { return scale(32); }  // (the check box's part of a row)
    bool ticked(const Row& r) const { return r.group == -1 ? pick_.empty() : pick_.count(r.group) != 0; }
    int rowAt(draw::Point p) const {
        if (p.x < 0 || p.y < pad() || p.x >= width() || p.y >= height() - pad()) return -1;
        const int k = (p.y - pad() + scroll_) / rowH();
        return k < int(rows_.size()) ? k : -1;
    }
    void scrollTo(int s) {
        s = std::clamp(s, 0, std::max(0, contentHeight() + 2 * pad() - height()));
        if (s != scroll_) scroll_ = s, invalidate();
    }
    void picked() {
        invalidate();
        if (onPick) onPick(pick_);
    }
    // The row in or out (the last one out: all triggers); All triggers unticks the others.
    void toggle() {
        if (at_ < 0 || at_ >= int(rows_.size())) return;
        const int g = rows_[size_t(at_)].group;
        if (g == -1) pick_.clear();
        else if (!pick_.erase(g)) pick_.insert(g);
        picked();
    }
    void pickOnly() {
        if (at_ < 0 || at_ >= int(rows_.size())) return;
        const int g = rows_[size_t(at_)].group;
        pick_.clear();
        if (g != -1) pick_.insert(g);
        picked();
        if (onDone) onDone();
    }
    std::vector<Row> rows_;
    std::set<int> pick_;
    int at_ = 0, scroll_ = 0;  // at_: the row of the keys and the mouse
    bool boxHot_ = false;
};

// The editor under the entries: the selected entry's title, its type, Turn off (and Always show for the actions that
// have it), and a field for each value (two in a row; a text takes the width under them). A block's row shows its title
// only. show() reads the selected entry from the page's model; the callbacks are the page's commands.
// What a Classic condition or action does (roadmap R23): the help of the Triggers workspace's block that uses the same
// game action (ctEntryBlock). "": none found.
inline std::wstring ctEntryHelp(bool condition, const std::string& name) {
    const TriggerDef* d = ctEntryBlock(condition, name);
    return d ? widen(d->docs) : std::wstring();
}

#include "views_crigs.inc"  // a Cosmonarchy map's trigger comment commands (CrigView, under a Comment action's fields)

// The help of a Cosmonarchy command's row: what kind it is and what it does (the mod's docs), then a blank line and its
// values, a line each (their kinds, their words). (That the game keeps the commands in a Comment does not show.)
inline std::wstring ctCrigHelp(const ClassicCrig& row) {
    const auto l = stardraft::cmbw::parseCrigLine(row.line);
    if (!l.command) return tr(L"A line of the trigger's Comment that is not a command: kept as it is.");
    const auto& c = *l.command;
    static const std::map<std::string, const wchar_t*> kinds = {
        {"area", L"a location"}, {"players", L"players (* all)"}, {"player", L"a player"}, {"units", L"unit types or a group (* all)"},
        {"unit", L"a unit type"}, {"quota", L"a comparison and a number"}, {"timequota", L"a comparison and a time"}, {"equality", L"a comparison"},
        {"time", L"a time (5s, 750ms)"}, {"seconds", L"seconds"}, {"number", L"a number"}, {"decimal", L"a decimal number"}, {"bool", L"true or false"},
        {"text", L"a text in quotes, or a variable that has a text"}, {"name", L"a name"}, {"position", L"a position"}, {"word", L"a word"},
        {"value", L"a number, a text in quotes, a variable, or a calculation: $base + $bonus * 2"},
        {"amount", L"a number, a variable, or a calculation for each unit: 50% * [unit_max_health]"},
        {"amountquota", L"a comparison with a number or a calculation for each unit: <= 50% * [unit_max_health]"},
        {"timevalue", L"a time (10s, 750ms), a variable, or random and two times"},
        {"values", L"the values for each {} of the text, in order"}};
    std::wstring s = c.kind == "condition"   ? tr(L"A condition: the trigger runs while it is true.")
                     : c.kind == "local_action" ? tr(L"An action on each player's screen.")
                                               : std::wstring();
    if (const std::string help = stardraft::cmbw::crigHelp(c); !help.empty()) s += (s.empty() ? L"" : L" ") + widen(help);
    if (!c.args.empty() || c.readsMore) s += (s.empty() ? L"" : L"\n\n") + std::wstring(tr(L"Values"));
    for (size_t k = 0; k < c.args.size(); ++k) {
        const auto& a = c.args[k];
        const auto it = kinds.find(a.kind);
        const std::wstring what = stardraft::cmbw::crigNamesVariable(c, k) ? std::wstring(tr(L"a variable of the map, or a new name"))
                                  : it != kinds.end()                      ? std::wstring(tr(it->second))
                                                                           : widen(a.kind);
        s += L"\n    " + crigArgLabel(c, k) + L": " + what + (a.optional ? L" " + std::wstring(tr(L"(optional)")) : std::wstring());
        const auto& words = stardraft::cmbw::crigWordChoices(c.names.front(), a.name);
        if (!words.empty()) {
            s += L": ";
            for (size_t i = 0; i < words.size(); ++i) s += (i ? L", " : L"") + widen(words[i]);
        }
    }
    if (c.readsMore) s += L"\n    " + std::wstring(tr(L"more")) + L": " + std::wstring(tr(L"the values after these, as the command reads them"));
    return s;
}

// The height of a command row's help: a line for each of its lines (a long line wraps: about 70 letters a line).
inline int ctCrigHelpHeight(const std::wstring& help) {
    int lines = 0;
    size_t start = 0;
    while (start <= help.size()) {
        const size_t end = std::min(help.find(L'\n', start), help.size());
        lines += 1 + int((end - start) / 70);
        start = end + 1;
    }
    return scale(18) * lines + scale(8);
}

inline int ctCrigHeight(CtModel& m) {
    if (modTab() && ctModelCrig(m)) {  // (one row: its name, a row per value, the help under it; as CrigView::rowHeight)
        int rows = 1;
        const auto l = stardraft::cmbw::parseCrigLine(ctModelCrig(m)->line);
        if (l.command) {
            for (size_t k = 0; k < l.command->args.size(); ++k) rows += stardraft::cmbw::crigArgShown(l, k);
            rows += !l.rest.empty() || l.command->readsMore;
        }
        return scale(16) + scale(stardraft::kit::kFormRowH) * (rows + 1) + scale(8) + ctCrigHelpHeight(ctCrigHelp(*ctModelCrig(m))) + scale(8);
    }
    const ClassicAction* a = ctModelAction(m);
    if (!modTab() || !a || a->type != kCtCommentType || a->batch) return 0;
    return scale(56) + CrigView::heightFor(a->text ? int(crigSplitLines(m.strings.get(a->text)).size()) : 0);
}

class CtEditorView final : public draw::View {
public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the trigger"; }
    struct Callbacks {
        std::function<void(uint8_t type)> type;
        std::function<void(uint8_t bit, bool on)> flag;  // 2: Turn off, 4: Always show
        std::function<void(int param, const draw::View& field)> value;
        std::function<void(int param, int dir)> step;  // the wheel over a value's field (ctStepValue)
        std::function<void(int param, const std::string& text)> text;  // a key in a text's box: its text now
    };
    explicit CtEditorView(Callbacks cb) : cb_(std::move(cb)) {
        title.setFont(kitpaint::titleFontDesc());  // the page's title font (ui::titleFont)
        type.onChange = [this](int i) {
            if (cb_.type && i >= 0 && i < int(types_.size())) cb_.type(types_[size_t(i)]);
        };
        disabled.setPlainLabel(true), always.setPlainLabel(true);  // (the native check boxes' labels were in the text color)
        disabled.setTip(L"On: the condition or action works in the game (off: it does nothing)");
        always.setTip(L"The game's Always display flag for this action");
        disabled.onChange = [this](bool on) {
            if (cb_.flag) cb_.flag(2, !on);  // (ticked: on, the disabled flag clear)
        };
        always.onChange = [this](bool on) {
            if (cb_.flag) cb_.flag(4, on);
        };
        add(title, {0, 0, 0, 0});
        add(type, {0, 0, 0, 0});
        add(disabled, {0, 0, 0, 0});
        add(always, {0, 0, 0, 0});
        help.setTone(stardraft::kit::LabelTone::Dim);
        help.setWrap(true);
        add(help, {0, 0, 0, 0});
        crig.setVisible(false);
        add(crig, {0, 0, 0, 0});
    }

    stardraft::kit::Label title;
    stardraft::kit::Dropdown type;
    stardraft::kit::CheckBox disabled{L"On"}, always{L"Always show"};  // disabled: ticked while the entry is on
    stardraft::kit::Label help;  // what the selected condition or action does (ctEntryHelp)
    CrigView crig;               // a Cosmonarchy map's Comment action: its commands (core/views_crigs.inc)

    // The field of parameter `param` (nullptr: none shows).
    CtPickButton* field(int param) {
        for (Value& v : values_)
            if (v.param == param) return v.field.get();
        return nullptr;
    }
    // Picks the type's item of this type, as a click in its list does.
    void pickType(uint8_t t) {
        for (size_t i = 0; i < types_.size(); ++i)
            if (types_[i] == t) {
                type.setValue(int(i));
                if (cb_.type) cb_.type(t);
                return;
            }
    }

    // The selected entry of the page's model (ctBuildEditor of the native page).
    void show(CtPageHost& h) {
        CtModel& m = h.model();
        for (Value& v : values_) remove(*v.label), remove(v.box ? static_cast<draw::View&>(*v.box) : *v.field);
        for (Value& v : values_) retired_.push_back(std::move(v));  // (a field's click may be the one that runs: it goes at the next paint)
        values_.clear();
        ClassicCondition* c = ctModelCondition(m);
        ClassicAction* a = ctModelAction(m);
        // A block's row has no type and no values of its own: its title says what it repeats, and its controls are not shown.
        const bool block = a && a->type == kClassicBlockType && a->batch;
        const bool crigRow = modTab() && ctModelCrig(m);  // a Cosmonarchy command: its own editor (no game type, no fields)
        const bool any = (c || a) && !block && !crigRow;
        title.setVisible(any || block);
        type.setVisible(any), disabled.setVisible(any);
        always.setVisible(a && !block && (a->type == 7 || a->type == 9));
        help.setText(L""), help.setTone(stardraft::kit::LabelTone::Dim);
        crigRow_ = crigRow;
        const bool crigs = crigRow || (modTab() && a && !block && a->type == kCtCommentType);
        crig.setVisible(crigs);
        crig.show(crigs ? &h : nullptr);
        if (crigRow) {
            title.setVisible(true);
            title.setText(c ? tr(L"Condition") : tr(L"Action"));
            help.setTone(stardraft::kit::LabelTone::Normal);  // (a long text: the dim color is hard to read)
            help.setText(ctCrigHelp(*ctModelCrig(m)));
            place();
            return;
        }
        if (block) {
            title.setText(widen(classicBatchText(*a->batch, h.names())));
            place();
            return;
        }
        if (!any) return place();
        title.setText(ctEntryTitle(m, c != nullptr));
        if (savedRow(m, c, a)) {  // a saved value: its sentence has all of it, and the game's row under it is not for people
            type.setVisible(false), disabled.setVisible(false);
            return place();
        }
        const uint8_t t = c ? c->type : a->type;
        const uint8_t flags = c ? c->flags : a->flags;
        std::vector<stardraft::kit::DropdownItem> items;
        types_.clear();
        int cur = -1;
        for (const ClassicDef* def : c ? classicConditionDefs() : classicActionDefs()) {
            if (def->type == t) cur = int(items.size());
            items.push_back({widen(def->name)});
            types_.push_back(def->type);
        }
        if (cur < 0) {  // a type the game does not have: shown, kept
            cur = int(items.size());
            items.push_back({tr(L"Type ") + std::to_wstring(t) + tr(L" (not a game type)")});
            types_.push_back(t);
        }
        type.setItems(std::move(items));
        type.setValue(cur);
        disabled.setOn((flags & 2) == 0);
        always.setOn((flags & 4) != 0);
        // The fields: two columns; a text takes the whole width under them.
        const ClassicDef* def = c ? classicConditionDef(t) : classicActionDef(t);
        help.setText(def ? ctEntryHelp(c != nullptr, def->name) : std::wstring());
        std::vector<int> order;  // the texts last
        if (def) {
            for (int i = 0; i < int(def->params.size()); ++i)
                if (def->params[size_t(i)].kind != ClassicKind::Text) order.push_back(i);
            for (int i = 0; i < int(def->params.size()); ++i)
                if (def->params[size_t(i)].kind == ClassicKind::Text) order.push_back(i);
        }
        for (int i : order) {
            const ClassicParam& p = def->params[size_t(i)];
            const int varDepth = ctVarDepthOf(m, c, p.field);
            const uint32_t v = varDepth >= 0 ? kCtVariable + uint32_t(varDepth) : c ? classicValue(*c, p.field) : classicValue(*a, p.field);
            Value val;
            val.param = i, val.text = p.kind == ClassicKind::Text;
            val.label = std::make_unique<stardraft::kit::Label>(ctKindLabel(p.kind, p.name), stardraft::kit::LabelTone::Dim);
            if (val.text && ctTextInPlace(a)) {
                val.box = std::make_unique<GameTextView>(ctTextSpec(ctLobbyText(a)));
                GameTextView* box = val.box.get();
                box->setColors(ctTextNormal(ctLobbyText(a)), draw::rgb(0x11, 0x11, 0x11));  // (the game's colors on its dark ground)
                box->setBytes(m.strings.get(v));
                box->onChange = [this, i, box] {
                    if (cb_.text) cb_.text(i, box->bytes());
                };
                add(*val.label, {0, 0, 0, 0});
                add(*val.box, {0, 0, 0, 0});
                values_.push_back(std::move(val));
                continue;
            }
            val.field = std::make_unique<CtPickButton>();
            val.field->setText(ctEditorValueText(h, p, v, varDepth));
            CtPickButton* f = val.field.get();
            val.field->onClick = [this, i, f] {
                if (cb_.value) cb_.value(i, *f);
            };
            if (p.kind != ClassicKind::Text) val.field->onStep = [this, i](int dir) {
                if (cb_.step) cb_.step(i, dir);
            };
            add(*val.label, {0, 0, 0, 0});
            add(*val.field, {0, 0, 0, 0});
            values_.push_back(std::move(val));
        }
        place();
    }

    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        retired_.clear();
        c.fill({0, 0, width(), height()}, kBg);
    }

private:
    struct Value {
        int param = -1;
        bool text = false;
        std::unique_ptr<stardraft::kit::Label> label;
        std::unique_ptr<CtPickButton> field;  // the value's list or pop-out
        std::unique_ptr<GameTextView> box;    // a text typed in place (no field then)
    };
    // The parts at their places (the native page's: ctLayout and ctBuildEditor), from the view's top left corner.
    void place() {
        using namespace ctLayoutPx;
        const int rowH = scale(stardraft::kit::kFieldH), step = scale(stardraft::kit::kFormRowH), gap = scale(8);
        auto put = [](draw::View& v, int x, int y, int w, int hh) { v.setFrame({x, y, x + std::max(0, w), y + std::max(0, hh)}); };
        // Wide: the title, the type and the buttons in one row, the values in two columns. Narrow (the page's right
        // column): the title, then the type and the buttons, then the values in one column as wide as the editor.
        const bool wide = width() >= scale(kAlwaysX + kAlwaysW);
        int y = step + gap;
        if (wide) {
            put(title, 0, 0, scale(kEditTitleW), scale(kEditTitleH));
            put(type, scale(kTypeX), scale(kTitleRowDown), scale(kTypeW), rowH);
            put(disabled, scale(kTurnOffX), scale(kTitleRowDown), scale(kTurnOffW), rowH);
            put(always, scale(kAlwaysX), scale(kTitleRowDown), scale(kAlwaysW), rowH);
        } else {
            put(title, 0, 0, width(), scale(kEditTitleH));
            const int turnW = scale(kTurnOffW - 20), alwaysW = scale(kAlwaysW - 20);
            const int typeW = std::max(scale(120), width() - turnW - alwaysW - 2 * gap);
            put(type, 0, step, typeW, rowH);
            put(disabled, typeW + gap, step, turnW, rowH);
            put(always, typeW + gap + turnW + gap, step, alwaysW, rowH);
            if (type.visible()) y = 2 * step + gap;  // (a Cosmonarchy command's row has no type: no row for it)
        }
        const int labelW = scale(wide ? kValueLabelW : kValueLabelW - 20);
        const int pickW = wide ? scale(kValueW) : std::max(scale(120), width() - labelW), colW = labelW + pickW + scale(kValueColGap);
        int col = 0;
        for (Value& v : values_) {
            if (v.text && col) col = 0, y += step;
            const int x = col * colW;
            const int w = v.text ? std::min(width() - labelW - (wide ? scale(kTextCut) : 0), scale(kTextMaxW)) : pickW;
            put(*v.label, x, y, labelW, rowH);
            if (v.box) {  // (beside its label when wide, else under it, as wide as the editor; as tall as there is room for)
                const int top = wide ? y : y + scale(24), help2 = scale(48);
                const int h = std::clamp(height() - top - 2 * gap - help2, scale(kCtTextBoxH), scale(kCtTextBoxMaxH));
                put(*v.box, wide ? labelW : 0, top, wide ? w : std::min(width(), scale(kTextMaxW)), h);
                y = top + h + gap;
                continue;
            }
            put(*v.field, x + labelW, y, w, rowH);
            if (!wide || ++col == 2 || v.text) col = 0, y += step;
        }
        if (col) y += step;
        if (crig.visible() && crigRow_) {  // (a Cosmonarchy command's row: its editor under the title, its help under it)
            const int ch = crig.rowHeight();
            put(crig, 0, y + gap, std::min(width(), scale(kTextMaxW) + labelW), ch);
            put(help, 0, y + gap + ch + gap, std::min(width(), scale(kTextMaxW) + labelW), ctCrigHelpHeight(help.text()));
            return;
        }
        if (crig.visible()) {  // (a Cosmonarchy comment: the help in two lines, then the commands)
            put(help, 0, y + gap, std::min(width(), scale(kTextMaxW) + labelW), scale(48));
            put(crig, 0, y + gap + scale(56), std::min(width(), scale(kTextMaxW) + labelW), CrigView::heightFor(crig.lineCount()));
            return;
        }
        put(help, 0, y + gap, std::min(width(), scale(kTextMaxW) + labelW), std::max(0, height() - y - gap));  // (under the fields)
    }

    Callbacks cb_;
    bool crigRow_ = false;        // a Cosmonarchy command's row is shown (its editor only)
    std::vector<uint8_t> types_;  // the type of each item of `type`
    std::vector<Value> values_, retired_;
};

// --- The page's layout ------------------------------------------------------------------------------------------------

// The page's parts at a size W x H, in panes with a line between them, as the Triggers workspace's: the left one (the
// side, the list, the note under it; as wide as that workspace's tree, gDock.dataListW), the middle one (the head, the
// entries) and the right one (the editor of the selected entry). The editor (the details) can be at the bottom of the
// middle pane in place of the right one (gDock.ctDetailsBelow), and the code pane (gDock.ctCode) at the page's right edge
// or at the bottom too, right of the details there (gDock.triggerCodeBelow). `needH`: the least height the parts take (a
// shorter page is made this tall, and its view scrolls). `editorH`, `playersH`: the heights that their contents need (the
// players take at most half of the room that they share with the list, and scroll).
struct CtPageRects {
    draw::Rect side, players, list, note, head, entries, editor;
    draw::Rect code, splitX, splitY;  // the code pane; the edges to drag: the code pane's left one, the bottom panels' top one (empty: none)
    draw::Rect splitList, splitDetails;  // the edges at the list's right and at the details' left (empty: none)
    int needH = 0;
};
constexpr int kCtSplit = 8;    // (the edges to drag: this wide, a line in the middle)
constexpr int kCtPanePad = 20;  // (a pane's margin: the Triggers pane's)
constexpr int kCtListMinW = 240, kCtMainMinW = 440;
constexpr int kCtDetailsMinW = 400, kCtCodeMinW = 240;
constexpr int kCtCodeRoomW = 420;  // (the code pane's width at the right that the details pane leaves, else it hides)
// The panes' least width without the details and the code: the list and the entries.
inline int ctColumnsMinWidth() { return scale(kCtListMinW) + scale(kCtSplit) + scale(kCtMainMinW); }
// The details pane at the right shows: always without the code pane beside it, else only where both have room.
inline bool ctDetailsFit(int W) {
    const bool codeRight = gDock.ctCode && !gDock.triggerCodeBelow;
    return gDock.ctDetailsBelow || !codeRight || W >= ctColumnsMinWidth() + scale(2 * kCtSplit + kCtDetailsMinW + kCtCodeRoomW);
}
// The least width the panes take (a narrower page is made this wide, and its view scrolls).
inline int ctPageMinWidth(bool withCode = true) {
    const bool code = withCode && gDock.ctCode, both = code && gDock.triggerCodeBelow && gDock.ctDetailsBelow;  // (side by side under the entries)
    const bool codeRight = code && !gDock.triggerCodeBelow;
    return scale(kCtListMinW) + scale(kCtSplit) + (both ? scale(kCtDetailsMinW + kCtSplit + kCtCodeMinW) : scale(kCtMainMinW)) +
           (gDock.ctDetailsBelow || codeRight ? 0 : scale(kCtSplit + kCtDetailsMinW)) + (codeRight ? scale(kCtSplit + kCtCodeMinW) : 0);
}

inline CtPageRects ctPageLayout(int W, int H, bool noteShown, int editorH) {
    CtPageRects L;
    const int pad = scale(kCtPanePad), top = scale(14), gap = scale(8), split = scale(kCtSplit), rowH = scale(stardraft::kit::kFieldH);
    const int headH = scale(110);
    const bool below = gDock.ctDetailsBelow, codeBelow = gDock.ctCode && gDock.triggerCodeBelow, codeRight = gDock.ctCode && !codeBelow;
    // The code pane at the right edge: the other panes keep their least width. R: where they end.
    const bool details = !below && ctDetailsFit(W);  // (too narrow for the details beside the code: they hide)
    const int columns = ctColumnsMinWidth() + (details ? scale(kCtSplit + kCtDetailsMinW) : 0);
    const int codeW = codeRight ? std::clamp(triggerCodeWidth(W, 0), scale(kCtCodeMinW), std::max(scale(kCtCodeMinW), W - columns - split)) : 0;
    const int R = codeRight ? W - codeW - split : W;
    if (codeRight) L.splitX = {R, 0, R + split, H}, L.code = {R + split, 0, W, H};
    // The panels at the bottom.
    const int topMin = headH + scale(160), bottomMin = std::max(scale(120), below ? gap + editorH + gap : 0);
    const bool bottom = below || codeBelow;
    L.needH = bottom ? topMin + split + bottomMin : topMin;
    if (details) L.needH = std::max(L.needH, top + editorH + (codeBelow ? split + bottomMin : gap));
    const int bottomTop = bottom ? H - std::max(bottomMin, triggerBottomHeight(H, (below ? topMin : std::max(topMin, top + editorH)) + split)) : H;
    const int mainBottom = bottom ? bottomTop - split : H;

    const int listW = std::clamp(scale(gDock.dataListW), scale(kCtListMinW), std::max(scale(kCtListMinW), R - (columns - scale(kCtListMinW))));
    const int x0 = listW + split;
    const int editMost = std::max(scale(kCtDetailsMinW), R - x0 - scale(kCtMainMinW) - split);
    const int editW = !details ? 0 : std::clamp(gDock.ctDetailsW > 0 ? scale(gDock.ctDetailsW) : std::min(scale(560), R * 30 / 100 + 2 * pad), scale(kCtDetailsMinW), editMost);
    const int x1 = details ? R - editW : R;  // (the details pane's left edge)
    const int mainRight = std::max(x0 + scale(kCtMainMinW), x1 - (details ? split : 0));
    // Left: the search, the players, the list, the note.
    L.side = {gap, gap, listW - gap, gap + rowH};
    const int noteTop = H - (noteShown ? scale(44) + 2 * gap : 0);
    const int playersTop = L.side.bottom + scale(6);
    L.players = {gap, playersTop, listW - gap, playersTop + rowH};
    const int listTop = L.players.bottom + gap + 1;  // (a line between them)
    L.list = {0, listTop, listW, std::max(listTop, noteTop)};
    L.note = {scale(12), noteTop + gap, listW - gap, noteTop + gap + (noteShown ? scale(44) : 0)};
    L.splitList = {listW, 0, x0, H};
    // Middle: the head (the title, the comment, the players), the entries to the bottom (their margin is their view's).
    L.head = {x0 + pad, 0, mainRight - pad - scale(stardraft::kit::kScrollBarW), headH};  // (as wide as the entries, which have a scroll bar)
    L.entries = {x0, headH, mainRight, std::max(headH + scale(160), mainBottom)};
    // Right: the editor.
    if (details) L.splitDetails = {x1 - split, 0, x1, mainBottom}, L.editor = {x1 + pad, top, R - pad, std::max(top + editorH, mainBottom - gap)};
    if (!bottom) return L;
    // The bottom: the details, the code, or the details and the code beside them.
    L.splitY = {x0 - split / 2, bottomTop - split, R, bottomTop};
    const int cx = below && codeBelow ? std::max(x0 + scale(kCtDetailsMinW), x0 + (R - x0) * 55 / 100) : x0;
    if (below) L.editor = {x0 + pad, bottomTop + gap, codeBelow ? cx - gap : R - pad, H - gap};
    if (codeBelow) L.code = {cx, bottomTop, R, H};
    return L;
}
// The trigger's comment (roadmap R62): the text of its first Comment action, the game's own place for it (as StarEdit
// lists the triggers by it). Edit: the text pop-out; a new comment is a Comment action at the end, an empty text takes
// the action away.
inline std::string ctCommentText(const CtModel& m, const ClassicTrigger& t) {
    const int i = ctCommentEntry(t);
    return i < 0 || !t.actions[size_t(i)].text ? std::string() : m.strings.get(t.actions[size_t(i)].text);
}
inline void ctEditComment(CtPageHost& h) {
    CtModel& m = h.model();
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t) return;
    int i = ctCommentEntry(*t);
    std::string text = ctCommentText(m, *t);
    if (!h.editText(tr(L"Comment"), tr(L"Comment"), text) || text == ctCommentText(m, *t)) return;
    m.hold++;  // (the new action and its text: one change, one undo step)
    if (i < 0) {
        if (text.empty() || !ctInsertAction(h, makeClassicAction(kCtCommentType), -1)) {
            m.hold--;
            if (!text.empty()) h.message(tr(L"The list is full"));
            return;
        }
        i = ctModelSelected(m)->actionCount() - 1;
    }
    h.selectEntry(1, i);  // (the text goes to the selected action)
    if (text.empty()) ctDeleteEntry(h, 1, i);
    else ctSetText(h, 0, text), h.buildEditor();
    m.hold--;
    h.changed();
}

// The head's parts in the head (its coordinates, from 0), as the Triggers pane's: the title with the on/off box and Delete
// at its right, the comment under it, then the players.
inline void ctPlaceHead(CtHeadView& hv) {
    const int W = hv.width(), rowH = scale(stardraft::kit::kFieldH), gap = scale(8), box = scale(stardraft::kit::kIconBox);
    auto put = [](draw::View& v, int px, int py, int w, int hh) { v.setFrame({px, py, px + std::max(0, w), py + std::max(0, hh)}); };
    const int delX = W - box, turnX = delX - gap - box;
    const int countW = std::min(scale(110), std::max(0, turnX - gap)), countX = turnX - gap - countW;
    put(hv.title, 0, scale(14), countX - gap, scale(28));
    put(hv.count, countX, scale(16), countW, rowH);
    put(hv.turnOff, turnX, scale(16), box, rowH);
    put(hv.deleteTrig, delX, scale(16), box, rowH);
    put(hv.comment, 0, scale(44), W, rowH);
    const int label = scale(70);
    put(hv.playersLabel, 0, scale(74), label, rowH);
    put(hv.players, label, scale(74), W - label, rowH);
}
// The head's texts for the selected trigger: its name, its count, the Turn off button and the buttons' states.
inline void ctUpdateHead(CtHeadView& h, const CtModel& m) {
    const ClassicTrigger* t = ctModelSelected(m);
    h.title.setText(t ? tr(L"Trigger ") + std::to_wstring(m.sel + 1) : std::wstring(L"None"));
    h.count.setText(t && t->disabled() ? std::wstring(tr(L"Turned off")) : std::wstring());
    h.turnOff.setOn(t && !t->disabled());
    h.turnOff.setTip(t && t->disabled() ? L"Turn on trigger" : L"Turn off trigger");
    const std::wstring comment = t ? ctOneLine(ctCommentText(m, *t)) : std::wstring();
    h.comment.setText(!t ? std::wstring() : comment.empty() ? std::wstring(tr(L"Add comment")) : comment);
    h.comment.setTip(tr(L"The trigger's comment: the text of its Comment action"));
    h.turnOff.setEnabled(t != nullptr), h.deleteTrig.setEnabled(t != nullptr);
}
// The head's Players field for the selected trigger: its players, comma-separated.
inline void ctShowPlayers(CtHeadView& h, const CtModel& m, const ClassicNames& n) {
    const ClassicTrigger* t = ctModelSelected(m);
    h.players.setItems({{t ? ctPlayersText(*t, n) : std::wstring()}});
    h.players.setValue(0);
    h.players.setEnabled(t != nullptr);
}
// The note under the list: a project's map (L.4), the EUD values the triggers hold (they stay as they are).
inline std::wstring ctNoteText(const CtModel& m, bool project) {
    std::wstring note;
    if (project) note = L"The project's map has these classic triggers. The built map keeps them; they run with the project's triggers.";
    int eud = 0;
    for (const ClassicTrigger& t : m.trig.triggers) {
        for (int i = 0; i < t.conditionCount(); ++i) eud += classicEud(t.conditions[size_t(i)]);
        for (int i = 0; i < t.actionCount(); ++i) eud += classicEud(t.actions[size_t(i)]);
    }
    if (eud) note += (note.empty() ? L"" : L" ") + std::to_wstring(eud) + tr(L" conditions and actions have EUD values. They stay as they are.");
    return note;
}
