// The Classic triggers page's model (portable, core.inc; classic maps only): the sentence of a condition or an action as
// parts in order (its words, its value chips with the parameter each shows, and the EUD tag), and the variables of the
// blocks that hold an action. The page (classic_triggers.inc) paints the parts and makes the chips clickable; the
// program passes the names and the chip texts (they come from the open map).

// A picker's value that is a block's variable: kCtVariable plus the block's depth (a field that holds it, not a value).
constexpr uint32_t kCtVariable = 0xFFFF0000u;
// A sound file of the map that no string names yet, as a picker's value: kCtSoundFile + its place among those
// (ctSoundFileChoices).
constexpr uint32_t kCtSoundFile = 0xFFFE0000u;

// One part of a sentence: a run of words, a value chip (`param`: the index of the parameter it shows), or the EUD tag.
enum class CtPart { Word, Chip, Eud };
struct CtSegment {
    CtPart part = CtPart::Word;
    std::wstring text;
    int param = -1;
};

// What the sentence needs from the program: the names of the map's units, locations, strings and switches, and the text
// of a parameter's value in its chip (a choice's name, or "(EUD value)").
struct CtSentenceEnv {
    ClassicNames names;
    std::function<std::wstring(const ClassicParam&, uint32_t)> chipText;
};

// The variable slot k (classicVarField) of the action at `index` holds a variable: its block's depth plus 1, else 0.
int ctVarOf(const ClassicTrigger& t, int index, int k) {
    return index >= 0 && index < t.actionCount() ? t.actions[size_t(index)].var[size_t(k)] : 0;
}
// The blocks that hold the row at `row`, by depth (scope[d] is the block at depth d).
std::vector<const ClassicBatch*> ctScopeOf(const ClassicTrigger& t, int row) {
    std::vector<const ClassicBatch*> chain;
    for (int i = 0; i < row && i < t.actionCount(); ++i) {
        const ClassicAction& a = t.actions[size_t(i)];
        chain.resize(std::min(chain.size(), size_t(a.depth)));
        if (a.type == kClassicBlockType) chain.push_back(a.batch.get());
    }
    if (row >= 0 && row < t.actionCount()) chain.resize(std::min(chain.size(), size_t(t.actions[size_t(row)].depth)));
    return chain;
}
// The variable slot (classicVarField) of a field, or -1.
int ctVarSlotOfField(ClassicField f) {
    for (int k = 0; k < kClassicVarFields; ++k)
        if (classicVarField(k) == f) return k;
    return -1;
}
// The depth of the block whose variable the field of the action at `index` holds, or -1 (a value).
int ctVarDepthAt(const ClassicTrigger& t, int index, ClassicField f) {
    const int slot = ctVarSlotOfField(f);
    const int v = slot < 0 ? 0 : ctVarOf(t, index, slot);
    return v ? v - 1 : -1;
}

// A Cosmonarchy command's value (CRIG) as its chip shows it: a unit's or a player's name, the rest as written
// (core/views_crigs.inc).
inline std::wstring ctCrigValueText(const std::string& kind, const std::string& v);

// The sentence of a condition or action (`t` and `index` give an action's trigger and row: its blocks' variables; null
// for a condition). Each value is a chip; a sentence that starts with a value starts with a capital.
// A saved value's row in a mission of a mod (core/saved_values.inc): its words and its chips (`chip`: kSavedChip and the
// next numbers, or a parameter of the row's action, whose text the caller makes; -1: a word). Empty: another row.
constexpr int kSavedChip = 1000;
struct SavedPart {
    std::wstring text;
    int chip = -1;
};
std::vector<SavedPart> savedRowParts(const ClassicCondition& c);
std::vector<SavedPart> savedRowParts(const ClassicAction& a);
// The map's triggers without the parts that StarDraft keeps for the saved values, and with them.
ClassicTriggers savedMapCollapse(ClassicTriggers in);
bool savedMapExpand(ClassicTriggers in, const Editor& ed, ClassicTriggers& out, std::string& error);
template <class E>
std::vector<CtSegment> ctSentenceParts(const E& e, int kind, const ClassicTrigger* t, int index, const CtSentenceEnv& env) {
    std::vector<CtSegment> out;
    const ClassicDef* def = kind ? classicActionDef(e.type) : classicConditionDef(e.type);
    auto word = [&out](std::wstring s) {
        if (!s.empty()) out.push_back({CtPart::Word, std::move(s), -1});
    };
    if (e.type == kClassicCrigType && e.crig) {  // a Cosmonarchy command (CRIG): its name, then its values as chips
        const auto l = stardraft::cmbw::parseCrigLine(e.crig->line);
        if (!l.command) {  // a line that is not a command: kept as text
            word(e.crig->line.empty() ? std::wstring(tr(L"Comment: (an empty line)")) : tr(L"Comment: ") + widen(e.crig->line));
            return out;
        }
        word(widen(stardraft::cmbw::crigTitle(*l.command)) + (l.command->args.empty() ? L"" : L": "));
        bool first = true;
        for (size_t k = 0; k < l.command->args.size(); ++k) {
            const bool given = k < l.values.size();
            if (!stardraft::cmbw::crigArgShown(l, k)) continue;
            if (!first) word(L", ");
            first = false;
            out.push_back({CtPart::Chip, given ? ctCrigValueText(stardraft::cmbw::crigArgKind(l.command->args[k]), l.values[k]) : std::wstring(l.command->args[k].optional ? L"\x2026" : L"?"), int(k)});
        }
        // (the rest of its line: a chip where the command reads more of it, or where the line has more; its param is the
        // one after the values: ctCrigArgClick edits it)
        if (!l.rest.empty() || l.command->readsMore) {
            if (!first) word(L", ");
            out.push_back({CtPart::Chip, l.rest.empty() ? std::wstring(tr(L"more")) + L"\x2026" : widen(l.rest), int(l.command->args.size())});
        }
        return out;
    }
    if constexpr (std::is_same_v<E, ClassicAction>) {
        if (e.type == kClassicBlockType) {  // a block: "For each unit in ..." (its chevron is painted by the list)
            word(widen(classicBatchText(*e.batch, env.names)));
            return out;
        }
    }
    std::vector<const ClassicBatch*> scope;
    if constexpr (std::is_same_v<E, ClassicAction>)
        if (kind == 1 && t) scope = ctScopeOf(*t, index);
    {  // a saved value's row (ClassicNames::conditionSentence, actionSentence are set in a mission's map)
        for (SavedPart& p : savedRowParts(e)) {
            if (def && p.chip >= 0 && p.chip < int(def->params.size())) p.text = env.chipText(def->params[size_t(p.chip)], classicValue(e, def->params[size_t(p.chip)].field));
            out.push_back({p.chip < 0 ? CtPart::Word : CtPart::Chip, std::move(p.text), p.chip});
        }
        if (!out.empty()) return out;
    }
    if (!def) {
        std::string s;
        if constexpr (std::is_same_v<E, ClassicAction>) s = classicActionText(e, env.names, &scope);
        else s = classicConditionText(e, env.names);
        for (char& ch : s)
            if (static_cast<unsigned char>(ch) < 32) ch = ' ';
        word(widen(s));
        return out;
    }
    const std::wstring s = tr(widen(def->sentence));
    std::wstring run;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != L'{') {
            run += s[i];
            continue;
        }
        const size_t end = s.find(L'}', i);
        if (end == std::wstring::npos) break;
        const std::string key = narrow(s.substr(i + 1, end - i - 1));
        i = end;
        word(run);
        run.clear();
        for (int pi = 0; pi < int(def->params.size()); ++pi) {
            const ClassicParam& p = def->params[size_t(pi)];
            if (key != p.name) continue;
            const int vd = kind == 1 && t ? ctVarDepthAt(*t, index, p.field) : -1;
            std::wstring v = vd >= 0 && size_t(vd) < scope.size() && scope[size_t(vd)] ? widen(classicBatchVariableText(*scope[size_t(vd)]))
                                                                                       : env.chipText(p, classicValue(e, p.field));
            const bool first = std::none_of(out.begin(), out.end(), [](const CtSegment& g) { return !g.text.empty(); });
            if (first && !v.empty()) v[0] = towupper(v[0]);  // a sentence that starts with a value
            if (!v.empty()) out.push_back({CtPart::Chip, std::move(v), pi});
            break;
        }
    }
    word(run);
    if (classicEud(e)) out.push_back({CtPart::Eud, L"  EUD", -1});
    return out;
}

// The right-click menus of the page (classic_triggers.inc builds them with the program's menu and runs the command of the
// pick; the same commands as the rows' buttons and the keys). A text's tab is its shortcut. An item with id 0 is a separator.
enum : int { kCtmToggle = 1, kCtmDuplicate, kCtmDelete, kCtmCopy, kCtmPaste, kCtmIn, kCtmOut, kCtmBlock, kCtmHeading, kCtmCrigText, kCtmText, kCtmCut, kCtmUp, kCtmDown };
struct CtMenuItem {
    int id = 0;
    std::wstring text;
    bool enabled = true;
};
// A trigger's menu: turn on (when it is off) or turn off, Duplicate, Delete, a separator, Copy, Paste (`canPaste`: the
// clipboard holds triggers).
inline std::vector<CtMenuItem> ctTriggerMenuItems(bool off, bool canPaste) {
    return {{kCtmToggle, off ? L"Turn on" : L"Turn off"},
            {kCtmDuplicate, L"Duplicate\tCtrl+D"},
            {kCtmDelete, L"Delete\tDel"},
            {0, L""},
            {kCtmCopy, L"Copy\tCtrl+C"},
            {kCtmPaste, L"Paste\tCtrl+V", canPaste},
            {0, L""},
            {kCtmHeading, L"Add heading\x2026"},
            {kCtmText, L"Edit as text"}};
}
// The menu of the trigger list's empty space.
inline std::vector<CtMenuItem> ctTriggerListMenuItems(bool canPaste) {
    return {{kCtmPaste, L"Paste\tCtrl+V", canPaste}, {kCtmHeading, L"Add heading\x2026"}};
}
// What an entry's menu depends on: a condition or an action, a block (its edit replaces the turn off), the turn off state,
// a Cosmonarchy command (CRIG: Edit as text, its line as typed text), the moves (actions only), and whether the clipboard
// holds this kind of entry.
struct CtEntryMenuState {
    bool isAction = false;
    bool block = false;
    bool off = false;
    bool canMoveOut = false;
    bool canMoveIn = false;
    bool canPaste = false;
    bool crig = false;
    bool canMoveUp = true, canMoveDown = true;
};
inline std::vector<CtMenuItem> ctEntryMenuItems(const CtEntryMenuState& s) {
    std::vector<CtMenuItem> items;
    if (s.block) items.push_back({kCtmBlock, L"Edit block\x2026"});
    if (s.crig) items.push_back({kCtmCrigText, L"Edit as text\x2026"});
    if (!items.empty()) items.push_back({0, L""});
    items.push_back({kCtmCut, L"Cut\tCtrl+X"});  // (then as each block's menu: blockrows::addMenu)
    items.push_back({kCtmCopy, L"Copy\tCtrl+C"});
    items.push_back({kCtmPaste, L"Paste\tCtrl+V", s.canPaste});
    items.push_back({kCtmDuplicate, L"Duplicate\tCtrl+D"});
    items.push_back({0, L""});
    if (!s.block) items.push_back({kCtmToggle, s.off ? L"Turn on" : L"Turn off"});
    items.push_back({kCtmUp, L"Move up\tAlt+Up", s.canMoveUp});
    items.push_back({kCtmDown, L"Move down\tAlt+Down", s.canMoveDown});
    if (s.isAction) {
        items.push_back({kCtmOut, L"Move out\tCtrl+Left", s.canMoveOut});
        items.push_back({kCtmIn, L"Move in\tCtrl+Right", s.canMoveIn});
    }
    items.push_back({0, L""});
    items.push_back({kCtmDelete, L"Delete\tDel"});
    return items;
}

// The list's model (the Triggers page on both systems): a trigger's line, its search text and the rows a search shows.
// `n` gives the names of the map (the page passes its own; the same text on Windows and SDL).

// A trigger's line in the list: its conditions, then (dim) its actions (`actions`: the actions' line). It stops after
// `limit` characters (the list shows only the start); the search takes the whole trigger.
inline std::wstring ctTriggerLineOf(const ClassicTrigger& t, bool actions, const ClassicNames& n, size_t limit = 300) {
    std::string s;
    const int count = actions ? t.actionCount() : t.conditionCount();
    for (int i = 0; i < count && s.size() < limit; ++i) {
        if (actions) {
            const ClassicAction& a = t.actions[size_t(i)];
            const std::vector<const ClassicBatch*> scope = ctScopeOf(t, i);
            s += (s.empty() ? "" : " ") + (a.type == kClassicBlockType ? classicBatchText(*a.batch, n) : classicActionText(a, n, &scope));
        } else {
            s += (s.empty() ? "" : " ") + classicConditionText(t.conditions[size_t(i)], n);
        }
    }
    if (s.empty()) return tr(actions ? L"No actions" : L"No conditions");
    for (char& c : s)
        if (c == '\r' || c == '\n' || (static_cast<unsigned char>(c) < 32 && c != '\t')) c = ' ';
    return widen(s);
}

// A comment in one line: its line breaks and color codes are spaces, and several spaces are one.
inline std::wstring ctOneLine(const std::string& text) {
    std::string s;
    for (char c : text) {
        if (static_cast<unsigned char>(c) <= 32) c = ' ';
        if (c != ' ' || (!s.empty() && s.back() != ' ')) s += c;
    }
    if (!s.empty() && s.back() == ' ') s.pop_back();
    return widen(s);
}

// A trigger's name in the list when it has no comment: its first condition that tells something (not Always, not an
// elapsed game time of at least 0 seconds, not turned off); with none, "Always: " and its first action. (Many maps start
// most triggers with one of those: their first condition alone told them apart from nothing.)
inline std::wstring ctTriggerName(const ClassicTrigger& t, const ClassicNames& n) {
    for (int i = 0; i < t.conditionCount(); ++i) {
        const ClassicCondition& c = t.conditions[size_t(i)];
        const bool always = c.type == 22 || (c.type == 12 && c.comparison == 0 && c.amount == 0);  // (Always; Elapsed time)
        if (!always && !(c.flags & 2)) return widen(classicConditionText(c, n));
    }
    for (int i = 0; i < t.actionCount(); ++i) {  // (its first action that runs and is no Comment)
        const ClassicAction& a = t.actions[size_t(i)];
        if ((a.flags & 2) || a.type == 47) continue;
        const std::vector<const ClassicBatch*> scope = ctScopeOf(t, i);
        std::string s = a.type == kClassicBlockType ? classicBatchText(*a.batch, n) : classicActionText(a, n, &scope);
        for (char& ch : s)
            if (static_cast<unsigned char>(ch) < 32) ch = ' ';
        return tr(L"Always: ") + widen(s);
    }
    return t.conditionCount() ? widen(classicConditionText(t.conditions[0], n)) : L"Always";
}

// The trigger's comment (roadmap R62): its first Comment action at the top level (-1: none). The list shows its text
// as the trigger's title, as StarEdit does; the head edits it (core/views_classic_page.inc: ctEditComment).
constexpr uint8_t kCtCommentType = 47;
inline int ctCommentEntry(const ClassicTrigger& t) {
    for (int i = 0; i < t.actionCount(); ++i)
        if (t.actions[size_t(i)].type == kCtCommentType && t.actions[size_t(i)].depth == 0) return i;
    return -1;
}

// A heading (roadmap R59): a trigger that holds only a comment (no condition but Always, one Comment action). The list
// shows it as a heading, and a click on its arrow folds the triggers under it, up to the next heading. The game runs it
// as any trigger (it does nothing). Not in a Cosmonarchy map: its comments are commands the mod runs (CRIGs).
inline bool ctIsHeading(const ClassicTrigger& t) {
    if (modTab()) return false;
    if (t.actionCount() != 1 || t.actions[0].type != kCtCommentType || !t.actions[0].text) return false;
    for (int i = 0; i < t.conditionCount(); ++i)
        if (t.conditions[size_t(i)].type != 22) return false;  // (22: Always)
    return true;
}

// The text a search matches, in lower case: the trigger's sentences (its conditions and actions, names of units,
// locations and switches) and the names of its players.
// A Cosmonarchy command row's sentence as the rows say it ("Set race: Player 1, terran"), for Find and the search.
inline std::wstring ctCrigReadable(const ClassicCrig& c) {
    ClassicCondition k;  // (its parts: ctSentenceParts reads the line only)
    k.type = kClassicCrigType, k.crig.p = std::make_shared<ClassicCrig>(c);
    std::wstring s;
    for (const CtSegment& g : ctSentenceParts(k, 0, nullptr, 0, CtSentenceEnv{})) s += g.text;
    return s;
}

// The names with each unit's other names too (TRG-239), for the texts that a search looks at.
inline ClassicNames ctSearchNames(ClassicNames n) {
    n.unit = [shown = n.unit](uint32_t u) { return narrow(withoutCodes((shown ? widen(shown(u)) : std::wstring()) + L" " + unitSearchNames(int(u)))); };  // (a trigger's line makes a code a space)
    return n;
}
inline std::wstring ctSearchTextOf(const ClassicTrigger& t, const ClassicNames& shown) {
    const ClassicNames n = ctSearchNames(shown);
    std::wstring s = ctTriggerLineOf(t, false, n, SIZE_MAX) + L" " + ctTriggerLineOf(t, true, n, SIZE_MAX);
    for (int i = 0; i < t.conditionCount(); ++i)  // (a command row: its sentence too, beside its line)
        if (t.conditions[size_t(i)].crig) s += L" " + ctCrigReadable(*t.conditions[size_t(i)].crig.p);
    for (int i = 0; i < t.actionCount(); ++i)
        if (t.actions[size_t(i)].crig) s += L" " + ctCrigReadable(*t.actions[size_t(i)].crig.p);
    for (int g = 0; g < kClassicGroups; ++g)
        if (t.players[size_t(g)]) s += L" " + widen(classicPlayerName(uint32_t(g), n));
    return searchText(std::move(s));
}

// The words of a search (lower case, split at every wide space, as the stream's >> did).
inline std::vector<std::wstring> ctSearchWords(std::wstring q) {
    std::transform(q.begin(), q.end(), q.begin(), ::towlower);
    std::vector<std::wstring> words;
    std::wstring w;
    for (wchar_t c : q) {
        if (iswspace(c)) {
            if (!w.empty()) words.push_back(w);
            w.clear();
        } else {
            w += c;
        }
    }
    if (!w.empty()) words.push_back(w);
    return words;
}

// The search texts of the triggers, kept while the search is typed (ctSearchTextOf reads every sentence of a trigger).
// A trigger's text is made again when the trigger changes; all of them when the map's strings change.
struct CtSearchCache {
    uint64_t strings = 0;                // the strings' fingerprint (ctStringsPrint)
    std::vector<ClassicTrigger> trig;    // the triggers the texts are of
    std::vector<std::wstring> text;
};

inline uint64_t ctStringsPrint(const StringTable& st) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t id = 1; id <= uint32_t(st.size()); ++id) {
        for (unsigned char ch : st.get(id)) h = (h ^ ch) * 1099511628211ull;
        h = (h ^ 0xFF) * 1099511628211ull;
    }
    return h;
}

constexpr int kCtNoPlayers = -2;  // in the filter: the triggers that no player runs
inline bool ctNoPlayers(const ClassicTrigger& t) { return std::none_of(t.players.begin(), t.players.end(), [](uint8_t p) { return p != 0; }); }

// The rows of the list: the indices of the triggers that run for one of `filter` (empty: all; kCtNoPlayers) and have every word of
// the query, in the map's order. `cache`: the search texts kept from the last search (or null).
inline std::vector<int> ctShownTriggers(const std::vector<ClassicTrigger>& triggers, const std::set<int>& filter, const std::wstring& query,
                                        const ClassicNames& n, CtSearchCache* cache = nullptr) {
    const std::vector<std::wstring> words = ctSearchWords(query);
    std::vector<int> shown;
    for (int i = 0; i < int(triggers.size()); ++i) {
        const ClassicTrigger& t = triggers[size_t(i)];
        if (!filter.empty() && std::none_of(filter.begin(), filter.end(), [&](int g) { return g == kCtNoPlayers ? ctNoPlayers(t) : t.runsFor(g); })) continue;
        if (!words.empty()) {
            std::wstring made;
            const std::wstring* text = &made;
            if (cache) {
                if (cache->trig.size() != triggers.size()) cache->trig.resize(triggers.size()), cache->text.assign(triggers.size(), std::wstring());
                if (cache->text[size_t(i)].empty() || !(cache->trig[size_t(i)] == t))
                    cache->trig[size_t(i)] = t, cache->text[size_t(i)] = ctSearchTextOf(t, n) + L" ";  // (never empty once made)
                text = &cache->text[size_t(i)];
            } else {
                made = ctSearchTextOf(t, n);
            }
            const std::wstring& hay = *text;
            if (!std::all_of(words.begin(), words.end(), [&](const std::wstring& w) { return hay.find(w) != std::wstring::npos; })) continue;
        }
        shown.push_back(i);
    }
    return shown;
}

// The number of parts a trigger makes in the map: 1, or more when its blocks make more than 64 slots (a mod's command
// rows back in their Comments first, as they are written).
inline int ctPartsOf(const ClassicTrigger& t) {
    bool blocks = false;
    for (int i = 0; i < t.actionCount() && !blocks; ++i) blocks = t.actions[size_t(i)].type == kClassicBlockType;
    if (!blocks) return 1;
    ClassicTriggers one;
    one.triggers.push_back(t);
    StringTable scratch;
    one = stardraft::cmbw::crigExpand(one, scratch);
    return int(classicExpandBatches(one, scratch).triggers.size());
}

// Whether the action at `i` can move into the block before it (`in`) or out of its block: a trial on a copy.
inline bool ctCanMoveRow(const ClassicTrigger& t, int i, bool in) {
    if (i < 0 || i >= t.actionCount()) return false;
    ClassicTrigger trial = t;
    return in ? trial.indentAction(i) : trial.outdentAction(i);
}

// --- The page's model (both programs): the triggers as the page edits them, the list, and the trigger-level commands ---
// The groups of the filter: players 1-8, all players, forces 1-4.
constexpr int kCtGroups[] = {0, 1, 2, 3, 4, 5, 6, 7, 17, 18, 19, 20, 21};

// The page's working copy of the map's triggers, the selection and the list. The Windows page and the SDL page each hold
// one; the commands below change it, and the host says what the program shows (the list, the header, the map).
struct CtNextValue {  // the value that opens next, after an add (TRG-245)
    int kind = -1, entry = -1, after = -1;  // the entry (kind: 0 condition, 1 action; -1: none), and the value before it (-1: the first opens)
    bool scrolled = false;  // the entry was brought into view
};
inline bool gCtAdding = false;  // a value of a new entry opens by itself (true or false is a list then, not a click that changes it)
struct CtModel {
    ClassicTriggers trig;
    StringTable strings;
    UnitPropSlots props, propsBefore;       // the unit properties (Create unit with properties), and as the map has them
    std::set<uint32_t> ownStrings;          // strings this page made (a text typed again changes them in place)
    bool textsChanged = false;              // one of them changed in place since the map took the triggers (their ids are the same)
    std::vector<ClassicAiScript> ai;
    std::vector<ClassicTrigger> before;     // the map's triggers when the page read them (a change is a difference from these)
    std::vector<int> shown;                 // the triggers in the list
    std::wstring query;                     // the search box's words: a trigger shows when its text has them all
    std::set<int> filter;                   // the players ticked above the list: the triggers of any of them show (empty: all; kCtNoPlayers)
    int sel = -1;                           // the selected trigger
    int kind = 0, entry = -1;               // the selected condition (kind 0) or action (1)
    int anchor = -1;                        // the trigger a Shift click reaches from
    std::set<int> marked;                   // the triggers chosen with Ctrl or Shift click (the list's actions take them all)
    std::set<int> collapsed;                // the action rows of collapsed blocks (by row; cleared when the trigger changes)
    std::set<uint32_t> folded;              // the folded headings (by their comment's string: it stays when triggers move)
    CtNextValue next;
    std::set<int> markedEntries;            // the conditions (or actions: `kind`) chosen with Ctrl or Shift click (roadmap R23)
    CtSearchCache search;                   // the triggers' search texts (ctShownTriggers)
    int markedOf = -1, entryAnchor = -1;    // the trigger they belong to (other: none), the row a Shift click reaches from
    int markedKind = 0;                     // their kind (conditions 0, actions 1); cleared when the triggers change
    int hold = 0;                           // > 0: the changes of a batch (a paste of several triggers) go into the map once, at the end
};
// What the model's commands ask of the program: the names, the list's repaint, the selection (its entries and head follow),
// the header, the change into the map, the messages, and the keys.
class CtModelHost {
public:
    virtual ~CtModelHost() = default;
    virtual ClassicNames names() = 0;
    virtual void filled() = 0;               // the shown triggers changed: the count and the list's repaint
    virtual void selectTrigger(int i) = 0;   // the trigger i is selected (-1: none): the entries, the players and the header follow
    virtual void updateHeader() = 0;
    virtual void changed() = 0;              // a change: it goes into the map
    virtual void invalidate() = 0;           // the lists are painted again
    virtual void message(const std::wstring& text) = 0;
    virtual bool ctrl() = 0;
    virtual bool shift() = 0;
};

inline const ClassicTrigger* ctModelSelected(const CtModel& m) {
    return m.sel >= 0 && m.sel < int(m.trig.triggers.size()) ? &m.trig.triggers[size_t(m.sel)] : nullptr;
}
inline ClassicTrigger* ctModelSelectedMut(CtModel& m) {
    return m.sel >= 0 && m.sel < int(m.trig.triggers.size()) ? &m.trig.triggers[size_t(m.sel)] : nullptr;
}

constexpr uint8_t kCtCreateWithProps = 11;  // Create unit with properties
// The numbers of the unit properties that these triggers have.
inline std::set<uint32_t> ctPropsInUse(const std::vector<ClassicTrigger>& triggers) {
    std::set<uint32_t> out;
    for (const ClassicTrigger& t : triggers)
        for (int i = 0; i < t.actionCount(); ++i)
            if (t.actions[size_t(i)].type == kCtCreateWithProps) out.insert(t.actions[size_t(i)].number);
    return out;
}
// The unit properties that the triggers had, or the page took, and no trigger has now are free again. (One that was in
// use and no trigger of the page had stays: something else has it.)
inline void ctFreeProps(CtModel& m) {
    const std::set<uint32_t> now = ctPropsInUse(m.trig.triggers), before = ctPropsInUse(m.before);
    for (uint32_t n = 1; n <= uint32_t(UnitPropSlots::kCount); ++n)
        if (m.props.used[n - 1] && !now.count(n) && (before.count(n) || !m.propsBefore.used[n - 1])) m.props.free(n);
}

// `before` becomes `now`: only the triggers between the first and the last one that differ are copied (a map can have
// thousands, and most edits change one).
inline void ctKeepTriggers(std::vector<ClassicTrigger>& before, const std::vector<ClassicTrigger>& now) {
    const auto from = std::mismatch(before.begin(), before.end(), now.begin(), now.end());
    auto was = before.end();
    auto is = now.end();
    while (was != from.first && is != from.second && *(was - 1) == *(is - 1)) --was, --is;
    before.insert(before.erase(from.first, was), from.second, is);
}

// The map's triggers as the page reads them (a batch is its template in the list).
inline void ctModelLoad(CtModel& m, Editor& ed) {
    m.strings = ed.strings();
    m.props = m.propsBefore = UnitPropSlots::read(ed.chk());
    m.trig = savedMapCollapse(classicCollapseBatches(ed.classicTriggers(), m.strings));
    if (modTab()) m.trig = stardraft::cmbw::crigCollapse(m.trig, m.strings);  // (a Cosmonarchy map: its commands as rows)
    m.before = m.trig.triggers;
}

// The list's rows: the triggers that run for the player shown and have every word of the query, in the map's order.
inline void ctModelFill(CtModel& m, CtModelHost& h) {
    m.markedEntries.clear();  // (the rows' numbers change with the triggers: a move, a delete, an undo)
    if (!m.query.empty()) {  // (the strings changed: every text is made again)
        if (const uint64_t print = ctStringsPrint(m.strings) * 31u ^ std::hash<std::string_view>{}({reinterpret_cast<const char*>(m.props.slots.data()), m.props.slots.size()}); print != m.search.strings) m.search = CtSearchCache{}, m.search.strings = print;
    }
    m.shown = ctShownTriggers(m.trig.triggers, m.filter, m.query, h.names(), &m.search);
    if (m.query.empty() && m.filter.empty() && !m.folded.empty()) {  // the triggers under a folded heading (a search shows them all)
        std::vector<int> kept;
        bool hide = false;
        for (int i : m.shown) {
            const ClassicTrigger& t = m.trig.triggers[size_t(i)];
            if (ctIsHeading(t)) hide = m.folded.count(t.actions[0].text) != 0;
            else if (hide && i != m.sel) continue;
            kept.push_back(i);
        }
        m.shown = std::move(kept);
    }
    m.marked.clear();  // (the rows changed: the checked ones are not known any more)
    h.filled();
}

// A trigger goes in at the place after the selected one (or at the end), and is selected.
inline void ctModelInsertTrigger(CtModel& m, CtModelHost& h, ClassicTrigger n) {
    const int at = ctModelSelected(m) ? m.sel + 1 : int(m.trig.triggers.size());
    m.trig.triggers.insert(m.trig.triggers.begin() + at, std::move(n));
    m.sel = at;
    ctModelFill(m, h);
    h.selectTrigger(at);
}
// A new trigger is for the players shown.
inline void ctPlayersShown(const CtModel& m, ClassicTrigger& t) {
    for (int g : m.filter)
        if (g >= 0) t.players[size_t(g)] = 1;
}
// A new trigger (Always, no actions) after the selected one, for the players shown.
inline void ctModelAddTrigger(CtModel& m, CtModelHost& h) {
    ClassicTrigger n = ClassicTrigger::make();
    ctPlayersShown(m, n);
    ctModelInsertTrigger(m, h, n);
}
// A copy of a trigger after it. A copy has not run: the flags that the game sets while it runs are cleared (the
// copy keeps "preserve trigger" and "disabled").
inline ClassicTrigger ctModelFreshCopy(CtModel& m, ClassicTrigger t) {
    t.flags &= 4u | 8u, t.currentAction = 0;
    for (const ClassicAction& a : t.actions) m.ownStrings.erase(a.text);  // its texts are shared now
    return t;
}
inline void ctModelDuplicateTrigger(CtModel& m, CtModelHost& h, int i) {
    if (i < 0 || i >= int(m.trig.triggers.size())) return;
    m.sel = i;
    ctModelInsertTrigger(m, h, ctModelFreshCopy(m, m.trig.triggers[size_t(i)]));
}
inline void ctModelDeleteTrigger(CtModel& m, CtModelHost& h, int i) {
    if (i < 0 || i >= int(m.trig.triggers.size())) return;
    m.trig.triggers.erase(m.trig.triggers.begin() + i);
    m.sel = -1;
    ctModelFill(m, h);
    int next = -1;  // the trigger that was after it in the list, else the one before
    for (int k : m.shown)
        if (next < 0 || k < i) next = k;
    for (int k : m.shown)
        if (k >= i) {
            next = k;
            break;
        }
    h.selectTrigger(next);
}
// Moves the trigger at place `from` of the list to place `to` of the list without it. With a player's triggers
// shown, it goes just before (after) the trigger it now has after (before) it in the list; the triggers that do not
// show keep their places.
inline void ctModelMoveShown(CtModel& m, CtModelHost& h, int from, int to) {
    if (from < 0 || from >= int(m.shown.size())) return;
    const int src = m.shown[size_t(from)];
    std::vector<int> rest = m.shown;
    rest.erase(rest.begin() + from);
    if (rest.empty() || to < 0) return;
    to = std::min(to, int(rest.size()));
    auto& v = m.trig.triggers;
    // A folded heading moves with the triggers under it (roadmap R59): the rows from it to the next heading.
    int end = src + 1;
    if (ctIsHeading(v[size_t(src)]) && m.folded.count(v[size_t(src)].actions[0].text))
        while (end < int(v.size()) && !ctIsHeading(v[size_t(end)])) ++end;
    const int n = end - src;
    int dest = to < int(rest.size()) ? rest[size_t(to)] - (rest[size_t(to)] > src ? n : 0) : int(v.size()) - n;
    const bool down = to < int(rest.size()) ? rest[size_t(to)] > src : true;
    std::vector<ClassicTrigger> moved(v.begin() + src, v.begin() + end);
    v.erase(v.begin() + src, v.begin() + end);
    if (n > 1) {  // a heading's group goes between two groups, not into one: down after the next group, up before its heading
        if (down)
            while (dest < int(v.size()) && !ctIsHeading(v[size_t(dest)])) ++dest;
        else
            while (dest > 0 && !ctIsHeading(v[size_t(dest)])) --dest;
    }
    v.insert(v.begin() + dest, moved.begin(), moved.end());
    m.sel = dest;
    ctModelFill(m, h);
    h.selectTrigger(dest);
}

// The triggers an action takes: the checked ones (Ctrl or Shift click), else the selected one. In the map's order.
inline std::vector<int> ctModelTargets(const CtModel& m) {
    std::vector<int> out(m.marked.begin(), m.marked.end());
    if (out.empty() && m.sel >= 0) out.push_back(m.sel);
    return out;
}
// A click on a trigger's row: a plain click selects it; Ctrl checks or unchecks it (the first one checks the selected
// trigger too); Shift checks the rows of the list from the anchor to it.
inline void ctModelClickTrigger(CtModel& m, CtModelHost& h, int i) {
    const bool ctrl = h.ctrl(), shift = h.shift();
    const auto at = std::find(m.shown.begin(), m.shown.end(), i);
    if (shift && m.anchor >= 0 && at != m.shown.end()) {
        const auto from = std::find(m.shown.begin(), m.shown.end(), m.anchor);
        if (from != m.shown.end()) {
            m.marked.clear();
            for (auto k = std::min(from, at); k <= std::max(from, at); ++k) m.marked.insert(*k);
        }
        h.selectTrigger(i);
    } else if (ctrl) {
        if (m.marked.empty() && std::find(m.shown.begin(), m.shown.end(), m.sel) != m.shown.end()) m.marked.insert(m.sel);
        if (!m.marked.erase(i)) m.marked.insert(i);
        m.anchor = i;
        h.selectTrigger(m.marked.empty() || m.marked.count(i) ? i : *m.marked.begin());  // (one taken out does not stay selected)
    } else {
        m.marked.clear(), m.anchor = i;
        if (i != m.sel) h.selectTrigger(i);
    }
    h.invalidate();
}
// Turn off (or on) the triggers that ctModelTargets gives: all off when the first one is on, else all on.
inline void ctModelToggleTriggers(CtModel& m, CtModelHost& h) {
    const std::vector<int> targets = ctModelTargets(m);
    if (targets.empty()) return;
    // The button shows the selected trigger's state: that decides, when it is one of the targets.
    const int shown = std::find(targets.begin(), targets.end(), m.sel) != targets.end() ? m.sel : targets[0];
    const bool off = !m.trig.triggers[size_t(shown)].disabled();
    for (int i : targets) m.trig.triggers[size_t(i)].setDisabled(off);
    h.updateHeader();
    h.changed();
    h.message(off ? (targets.size() > 1 ? L"Turned off the triggers" : L"Turned off the trigger") : (targets.size() > 1 ? L"Turned on the triggers" : L"Turned on the trigger"));  // (after the change: its own message)
}
// Turn off (or on) one trigger.
inline void ctModelToggleOne(CtModel& m, CtModelHost& h, int i) {
    if (i < 0 || i >= int(m.trig.triggers.size())) return;
    ClassicTrigger& t = m.trig.triggers[size_t(i)];
    t.setDisabled(!t.disabled());
    h.updateHeader();
    h.changed();
}
// Delete the triggers that ctModelTargets gives; the trigger after the first one deleted is selected.
inline void ctModelDeleteTriggers(CtModel& m, CtModelHost& h) {
    std::vector<int> targets = ctModelTargets(m);
    if (targets.empty()) return;
    const int first = *std::min_element(targets.begin(), targets.end());
    std::sort(targets.begin(), targets.end(), std::greater<int>());
    for (int i : targets) m.trig.triggers.erase(m.trig.triggers.begin() + i);
    m.marked.clear(), m.sel = -1;
    ctModelFill(m, h);
    int next = -1;  // the first trigger shown from the deleted place on, else the last one shown
    for (int k : m.shown) {
        next = k;
        if (k >= first) break;
    }
    h.selectTrigger(next);
    h.message(targets.size() > 1 ? L"Deleted the triggers" : L"Deleted the trigger");
}
// Duplicate the triggers that ctModelTargets gives: each copy goes after the last one (in the list's order).
inline void ctModelDuplicateTriggers(CtModel& m, CtModelHost& h) {
    const std::vector<int> targets = ctModelTargets(m);
    if (targets.empty()) return;
    const int after = *std::max_element(targets.begin(), targets.end());
    int at = after + 1;
    for (int i : targets) {
        const ClassicTrigger copy = ctModelFreshCopy(m, m.trig.triggers[size_t(i)]);
        m.trig.triggers.insert(m.trig.triggers.begin() + at++, copy);
    }
    m.marked.clear();
    m.sel = at - 1;
    ctModelFill(m, h);
    h.selectTrigger(at - 1);
    h.message(targets.size() > 1 ? L"Duplicated the triggers" : L"Duplicated the trigger");
}
// Players: the selected trigger runs for the checked groups (players 1-8, all players, forces 1-4, as their numbers).
inline void ctModelSetPlayers(CtModel& m, CtModelHost& h, const std::set<std::string>& checked) {
    ClassicTrigger* t = ctModelSelectedMut(m);
    if (!t) return;
    for (int g : kCtGroups) t->players[size_t(g)] = checked.count(std::to_string(g)) ? 1 : 0;
    ctModelFill(m, h);  // it can leave (or join) the list of the player shown
    h.changed();
}
// Players' multi-pick: the groups by their names (the values are the groups' numbers), and in `checked` the ones the
// trigger runs for.
inline std::vector<ListPickItem> ctPlayerItems(const ClassicTrigger& t, const ClassicNames& n, std::set<std::string>& checked) {
    std::vector<ListPickItem> items;
    for (int g : kCtGroups) {
        items.push_back(g < 12 ? playerRow(g) : ofKind({widen(classicPlayerName(uint32_t(g), n)), L"", std::to_string(g)}, "players"));
        if (t.runsFor(g)) checked.insert(std::to_string(g));
    }
    return items;
}
// The players the trigger runs for, comma-separated (the Players field's text).
inline std::wstring ctPlayersText(const ClassicTrigger& t, const ClassicNames& n) {
    std::wstring s;
    for (int g : kCtGroups)
        if (t.runsFor(g)) s += (s.empty() ? L"" : L", ") + widen(classicPlayerName(uint32_t(g), n));
    return s.empty() ? std::wstring(tr(L"No players")) : s;
}
// The change's check: a trigger differs from the map's when the page read them.
inline bool ctModelChanged(const CtModel& m) { return m.textsChanged || m.trig.triggers != m.before || m.props != m.propsBefore; }

// Apply: TRIG (and the new strings) as one undo step (Editor::setClassicTriggers). The values the page does not know
// (EUD values, the bytes after the last trigger, the flags) stay as they are. The result: kCtApplyRefused (the map is not
// changed), kCtApplyUnchanged (the map has these triggers already) or kCtApplySet; `message` says what happened.
constexpr int kCtApplyRefused = 0, kCtApplyUnchanged = 1, kCtApplySet = 2;
inline int ctModelApply(CtModel& m, Editor& ed, std::wstring& message) {
    if (!stardraft::cmbw::crigFits(m.trig, m.strings)) {  // (a Cosmonarchy map: a Comment of commands takes a slot again)
        message = L"Could not set the classic triggers. A trigger needs more than 64 actions in the map.";
        return kCtApplyRefused;
    }
    // A long trigger needs a switch that no trigger uses (a trial with a mod's command rows back in their Comments: they
    // can make fewer long triggers).
    if (!classicCanExpand(m.trig)) {
        StringTable trial = m.strings;
        if (!classicCanExpand(stardraft::cmbw::crigExpand(m.trig, trial))) {
            message = L"Could not set the classic triggers. A long trigger needs a switch that no trigger uses.";
            return kCtApplyRefused;
        }
    }
    // The strings this page made that no action uses now go again (a Cosmonarchy command's row uses its Comment's).
    for (uint32_t id : m.ownStrings) {
        bool used = false;
        for (const ClassicTrigger& t : m.trig.triggers) {
            for (int i = 0; i < t.actionCount() && !used; ++i)
                used = t.actions[size_t(i)].text == id || t.actions[size_t(i)].wav == id || (t.actions[size_t(i)].crig && t.actions[size_t(i)].crig->text == id);
            for (int i = 0; i < t.conditionCount() && !used; ++i) used = t.conditions[size_t(i)].crig && t.conditions[size_t(i)].crig->text == id;
        }
        if (!used) m.strings.set(id, "");
    }
    ctFreeProps(m);
    // The batches' triggers, as the game reads them. Command rows (Cosmonarchy) go back into Comments first, on any map
    // (rows pasted into a standard map are Comments there); a Cosmonarchy map's page then reads them as the map opened
    // again would.
    ClassicTriggers reread;
    ClassicTriggers commands = stardraft::cmbw::crigExpand(m.trig, m.strings, &m.ownStrings, modTab() ? &reread : nullptr);
    // (a mission's saved values: what the game needs beside their rows)
    ClassicTriggers valued;
    if (std::string why; !savedMapExpand(std::move(commands), ed, valued, why)) {
        message = tr(L"Could not set the classic triggers. ") + trMessage(why);
        return kCtApplyRefused;
    }
    if (!classicCanExpand(valued)) {
        message = tr(L"Could not set the classic triggers. ") + trMessage("A long trigger needs a switch that no trigger uses.");
        return kCtApplyRefused;
    }
    const ClassicTriggers expanded = classicExpandBatches(std::move(valued), m.strings);
    if (modTab()) m.trig = std::move(reread);
    if (!ed.setClassicTriggers(expanded, &m.strings, &m.props)) {
        message = L"Classic triggers: no change";
        return kCtApplyUnchanged;
    }
    message = L"Set classic triggers";
    return kCtApplySet;
}

// The page's pure helpers (both programs): which parameters have a list, whether a value is one of the choices, the
// names of the kinds and the text of a chip.
inline bool ctPickerIsList(ClassicKind k) {
    switch (k) {
    case ClassicKind::Number:
    case ClassicKind::Milliseconds:
    case ClassicKind::Seconds:
    case ClassicKind::Count:
    case ClassicKind::Percent:
    case ClassicKind::UnitProperties:
    case ClassicKind::Text: return false;
    default: return true;
    }
}

// The sound files in the map that the WAV list does not name (TRG-182), in the map's order, then the game's sounds: each
// with the id of a string of `strings` that has its path (the names of a map have no case), else kCtSoundFile + k (k
// counts those). `game`: the entry is a game sound.
struct CtSoundChoice {
    uint32_t value;
    std::string path;
    bool game = false;
};
inline std::vector<CtSoundChoice> ctSoundFileChoices(Editor& ed, const StringTable& strings) {
    auto lower = [](std::string s) {
        for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    std::set<std::string> seen;
    for (uint32_t id : ed.soundStrings()) seen.insert(lower(strings.get(id)));
    std::map<std::string, uint32_t> named;  // a sound path's string (the first)
    for (uint32_t id = 1; id <= strings.size(); ++id)
        if (const std::string& t = strings.get(id); isSoundName(t)) named.emplace(lower(t), id);
    std::vector<CtSoundChoice> out;
    uint32_t k = 0;
    for (const ArchiveFile& f : ed.archiveFiles()) {
        if (!isSoundName(f.name)) continue;
        const std::string l = lower(f.name);
        if (!seen.insert(l).second) continue;
        const auto it = named.find(l);
        out.push_back({it != named.end() ? it->second : kCtSoundFile + k++, f.name});
    }
    for (const std::string& g : gameSounds()) {
        const std::string l = lower(g);
        if (!seen.insert(l).second) continue;
        const auto it = named.find(l);
        out.push_back({it != named.end() ? it->second : kCtSoundFile + k++, g, true});
    }
    return out;
}

// Is `path` one of the game's sounds (without case)? The set is made again when the list changes (another game data).
inline bool ctIsGameSound(const std::string& path) {
    static const std::vector<std::string>* of = nullptr;
    static size_t count = 0;
    static std::set<std::string> lowered;
    const std::vector<std::string>& g = gameSounds();
    auto lower = [](std::string s) {
        for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    if (of != &g || count != g.size()) {
        lowered.clear();
        for (const std::string& s : g) lowered.insert(lower(s));
        of = &g, count = g.size();
    }
    return lowered.count(lower(path)) != 0;
}

// `text`: the value's string (a sound: a string that names a sound file of the map is a choice too).
inline bool ctIsChoiceOf(Editor& ed, const std::vector<ClassicAiScript>& ai, ClassicKind k, uint32_t v, const std::string& text = {}) {
    switch (k) {
    case ClassicKind::Unit: return v <= 232 || (mapHasNewUnits() && v < ed.unitTypes().size() && !ed.unitTypes()[uint16_t(v)].name.empty());
    case ClassicKind::Location: {
        const int i = int(v) - 1;
        return v >= 1 && i < ed.locationCount() && (ed.locationUsed(i) || i == kAnywhereLocation);
    }
    case ClassicKind::Switch: return v < 256;
    case ClassicKind::Sound: {
        if (v == 0) return true;
        const auto s = ed.soundStrings();
        if (std::find(s.begin(), s.end(), v) != s.end()) return true;
        return isSoundName(text) && (ed.archiveFile(text) || ctIsGameSound(text));  // (a file of the map or of the game: no case)
    }
    case ClassicKind::AiScript: return std::any_of(ai.begin(), ai.end(), [&](const ClassicAiScript& s) { return s.id == v; });
    default: {
        const auto& cs = classicChoices(k);
        return std::any_of(cs.begin(), cs.end(), [&](const ClassicChoice& c) { return c.value == v; });
    }
    }
}

inline const wchar_t* ctKindLabel(ClassicKind k, const char* name) {
    const std::string n = name;
    if (n == "to") return L"To player";
    if (n == "dest") return L"Destination";
    if (n == "duration") return L"Duration (ms)";
    switch (k) {
    case ClassicKind::Player: return L"Player";
    case ClassicKind::Comparison: return L"Comparison";
    case ClassicKind::Number: return L"Number";
    case ClassicKind::Unit: return L"Unit";
    case ClassicKind::Location: return L"Location";
    case ClassicKind::Resource: return L"Resource";
    case ClassicKind::Score: return L"Score";
    case ClassicKind::Switch: return L"Switch";
    case ClassicKind::SwitchState: return L"State";
    case ClassicKind::SwitchAction: return L"Action";
    case ClassicKind::Modifier: return L"Modifier";
    case ClassicKind::Text: return L"Text";
    case ClassicKind::Sound: return L"Sound";
    case ClassicKind::Milliseconds: return L"Time (ms)";
    case ClassicKind::Seconds: return L"Seconds";
    case ClassicKind::Count: return L"Count (0: all)";
    case ClassicKind::AiScript: return L"AI script";
    case ClassicKind::Order: return L"Order";
    case ClassicKind::Alliance: return L"Status";
    case ClassicKind::State: return L"State";
    case ClassicKind::UnitProperties: return L"Properties";
    case ClassicKind::Percent: return L"Percent";
    }
    return L"";
}

inline std::wstring ctChipTextOf(const ClassicParam& p, uint32_t v, const ClassicNames& n, bool choice) {
    std::wstring s = widen(classicValueText(p.kind, v, n));
    for (wchar_t& ch : s)
        if (ch < 32) ch = L' ';
    if (s.size() > 48) s = s.substr(0, 47) + L"\x2026";
    if (ctPickerIsList(p.kind) && !choice) s += L" (EUD value)";
    return s;
}

// --- The painted lists -------------------------------------------------------------------------------------------------
// The two lists of the page: the triggers (the list) and the conditions and actions (the entries). The page's state and
// its commands are the host's (classic_triggers.inc); the paint, the click areas, a row dragged by its grip, the wheel and
// the scroll bar are here, on the Canvas. A list's window is a Win32Host (or any host) of its view.

// The Triggers workspace's block that uses the same game action as a Classic condition or action (its eudplib name: "Set
// resources" is SetResources, "Display text message" starts with DisplayText): its help and its color. nullptr: none.
inline const TriggerDef* ctEntryBlock(bool condition, const std::string& name) {
    static std::map<std::pair<bool, std::string>, const TriggerDef*> found;  // (the rows ask at each paint)
    const auto [at, added] = found.try_emplace({condition, name}, nullptr);
    if (!added) return at->second;
    std::string key;
    for (char ch : name)
        if (std::isalnum(static_cast<unsigned char>(ch))) key += char(std::tolower(static_cast<unsigned char>(ch)));
    size_t bestLen = 0;
    for (const TriggerDef& d : TriggerDef::all()) {
        if (d.condition != condition || d.value || d.docs.empty() || d.tier == "hidden") continue;
        for (const std::string& e : d.eudplib) {
            std::string k;
            for (char ch : e) k += char(std::tolower(static_cast<unsigned char>(ch)));
            if (k.size() >= 5 && k.size() > bestLen && key.rfind(k, 0) == 0) at->second = &d, bestLen = k.size();
        }
    }
    return at->second;
}
COLORREF trigCategoryColor(const TriggerDef* d);  // (core/views_triggers_pane.inc)
uint32_t playerRgba(int owner, uint8_t alpha);    // (core/map_scene.inc)
// The color of a player of the map (0-7) as a small square, its left edge at x.
inline void ctPlayerSquare(draw::Canvas& c, int x, int cy, int size, int player) {
    const uint32_t rgb = playerRgba(player, 0) >> 8;
    c.roundBox({x, cy - size / 2, x + size, cy - size / 2 + size}, draw::rgb(int(rgb >> 16 & 255), int(rgb >> 8 & 255), int(rgb & 255)), kBorderHot, float(scale(2)));
}

// The program's part of the lists.
class CtListHost {
public:
    virtual ~CtListHost() = default;
    virtual const std::vector<ClassicTrigger>& triggers() const = 0;
    virtual const std::vector<int>& shown() const = 0;  // the triggers in the list, in order
    virtual const ClassicTrigger* selectedTrigger() const = 0;
    virtual int selectedIndex() const = 0;
    virtual bool marked(int i) const = 0;  // checked with Ctrl or Shift click
    virtual int entryKind() const = 0;     // the selected entry: 0 condition, 1 action
    virtual int entryIndex() const = 0;    // (-1: none)
    virtual bool collapsed(int i) const = 0;
    virtual ClassicNames names() const = 0;
    virtual std::wstring chipText(const ClassicParam& p, uint32_t v) = 0;
    virtual std::wstring chipTip(const ClassicParam& p) = 0;
    // Commands (the same as the rows' buttons, the keys and the menus).
    virtual void clickTrigger(int i) = 0;
    virtual void foldHeading(int i) {}  // a heading's arrow: its triggers fold, or show again
    virtual bool headingFolded(int i) const { return false; }
    virtual void toggleTrigger(int i) = 0;
    virtual void duplicateTrigger(int i) = 0;
    virtual void deleteTrigger(int i) = 0;
    virtual void moveShown(int from, int to) = 0;
    virtual void addTrigger() = 0;
    virtual void triggerMenu(int i, draw::Point at) = 0;  // `at`: in the list's coordinates; i -1: the list's empty space
    virtual void selectEntry(int kind, int i) = 0;
    virtual void clickEntry(int kind, int i) { selectEntry(kind, i); }  // a click: Ctrl and Shift choose several (R23)
    virtual bool entryMarked(int kind, int i) const { return false; }
    virtual void toggleEntry(int kind, int i) = 0;
    virtual void duplicateEntry(int kind, int i) = 0;
    virtual void deleteEntry(int kind, int i) = 0;
    virtual void moveEntry(int kind, int from, int before) = 0;  // it, or all the chosen ones, before the row `before` (the count: at the end)
    virtual void moveRow(int i, bool in) = 0;
    virtual void editBlock(int i) = 0;  // selects the block's action, then edits its block
    virtual void entryMenu(int kind, int i, draw::Point at) = 0;
    virtual void addClick(int kind, draw::Rect link) = 0;  // "Add a condition/action": `link` in the list's coordinates
    virtual void chipClick(int kind, int i, int pi, draw::Rect chip) = 0;
    // The value to open once the entries are painted (nullptr: the page has none), and its opening: `chip` in the list's coordinates.
    virtual CtNextValue* nextValue() { return nullptr; }
    virtual void openNextValue(int /*kind*/, int /*i*/, int /*pi*/, draw::Rect /*chip*/) {}
    virtual void chipStep(int /*kind*/, int /*i*/, int /*pi*/, int /*dir*/) {}  // the wheel over a value chip: the next (1) or the one before (-1)
    virtual void toggleCollapsed(int i) = 0;
    virtual void entriesLaid(int height) = 0;  // the entries' height changed: the editor follows
    virtual void addKey(int /*kind*/) {}       // C or A on the page: "Add a condition/action" as its click (the entries' link)
    // A key on a list (`isList`: the trigger list, else the entries): true when it is one of the list's keys.
    virtual bool listKey(bool /*isList*/, const draw::KeyEvent& /*e*/) { return false; }
};

// A click area of a painted list: the mouse on it runs `click`; a `drag` (a grip) starts a drag; the right button runs
// `context` (a menu, in the list's coordinates); `tip` is the tooltip.
struct CtHit {
    draw::Rect r;
    std::function<void()> click;
    std::function<void(draw::Point)> drag;
    std::function<void(draw::Point)> context;
    std::wstring tip;
    draw::Cursor cursor = draw::Cursor::Arrow;
    bool several = false;  // a block that is one of several chosen
};

// One of a row's actions at its right edge: a bare icon, its tip, what it does, its tone and state.
struct CtAction {
    UiIcon icon = UiIcon::Power;
    std::wstring tip;
    std::function<void()> click;
    stardraft::kit::Tone tone = stardraft::kit::Tone::Normal;
    bool on = false;
    bool enabled = true;
};

inline unsigned gCtClickMods = 0;  // the modifiers of the list click that runs now (the hosts' ctrl() and shift() add them)

class CtListView final : public draw::View {
public:
    std::wstring feedbackName(draw::Point p) override { std::wstring t = tip(p); return !t.empty() ? t : triggers_ ? L"the trigger list" : L"the trigger"; }
    // `triggers`: the list of triggers (else the entries: the conditions and the actions).
    CtListView(CtListHost& host, bool triggers) : host_(host), triggers_(triggers) {}

    // The scroll goes back to the top (a trigger was selected).
    void resetScroll() { scroll_ = 0; }
    int scrollPos() const { return scroll_; }
    // The content's height as the last paint made it (the editor's layout takes it for the entries).
    int contentHeight() const { return height_; }
    // The trigger at `k` in the list (its place among the shown triggers) is in view: the list scrolls to it when it is not.
    void revealShown(int k) {
        if (height() <= 0) return;
        const std::vector<int>& shown = host_.shown();
        int top = listTop();  // (the add row is above the rows)
        for (int i = 0; i < k && i < int(shown.size()); ++i) top += triggerRowH(shown[size_t(i)]);
        const int h = k < int(shown.size()) ? triggerRowH(shown[size_t(k)]) : 0;
        if (top < scroll_) scroll_ = top;
        else if (top + h > scroll_ + height()) scroll_ = top + h - height();
        invalidate();
    }

    // The conditions and actions at the Triggers workspace's zoom (Ctrl+mouse wheel; roadmap R23): sizes (scale) and
    // the UI font grow or shrink while they paint, as the workspace's pane does. The click areas are recorded as it paints.
    void paint(draw::Canvas& c) override {
        hits_.clear(), chips_.clear();
        if (triggers_) return paintTriggers(c);
        const int zoom = gDock.triggerZoom;
        draw::Font of{};
        if (zoom != 100) {
            gPaintZoom = zoom;
            of = c.setFont(c.font({draw::Face::Ui, MulDiv(stardraft::kit::px(15), zoom, 100), false, false, false, true}));  // (the UI text's size at the zoom)
        }
        paintEntries(c);
        gPaintZoom = 100;
        if (of) c.setFont(of);
    }
    bool key(const draw::KeyEvent& e) override {
        if (!triggers_ && e.down && !(e.mods & (draw::kCtrl | draw::kAlt)) && host_.entryIndex() >= 0) {
            const int kind = host_.entryKind(), i = host_.entryIndex();
            if (e.key == draw::Key::Tab || e.key == draw::Key::Enter) {  // the selected row's values
                std::vector<Chip> own;
                for (const Chip& ch : chips_)
                    if (ch.kind == kind && ch.i == i) own.push_back(ch);
                const bool back = (e.mods & draw::kShift) != 0;
                const int next = e.key == draw::Key::Enter ? std::max(0, focus_) : focus_ < 0 && back ? int(own.size()) - 1 : focus_ + (back ? -1 : 1);
                if (next < 0 || next >= int(own.size())) return focus_ = -1, invalidate(), false;  // (Tab goes on to the page's next part)
                focus_ = next, invalidate();
                const Chip ch = own[size_t(next)];
                return host_.chipClick(ch.kind, ch.i, ch.pi, ch.r), true;
            }
            if (e.key == draw::Key::Escape) return focus_ = -1, host_.clickEntry(kind, i), true;  // (only that one is chosen)
        }
        if (e.down && focus_ >= 0) focus_ = -1, invalidate();
        return host_.listKey(triggers_, e);
    }
    // C or A on the page (the program's keys, sdl_classic_triggers.inc: sdlClassicAdd): that list's add link, as a click
    // on it (nothing when no trigger is selected or the list is full). The picker opens at the link as last painted (at
    // the top before a paint), or at the view's edge when the link is scrolled out of it.
    void addFromKey(int kind) const {
        const ClassicTrigger* t = host_.selectedTrigger();
        if (!t || (kind ? stardraft::cmbw::crigActionCount(*t) >= kClassicActions : t->conditionCount() >= kClassicConditions)) return;
        draw::Rect r = addLink_[kind];
        if (r.width() <= 0) r = {blockX(), 0, width() - blockX(), scale(30)};
        const int dy = std::clamp(r.top, 0, std::max(0, height() - r.height())) - r.top;
        folded_[kind] = false;  // (what is added shows)
        host_.addClick(kind, {r.left, r.top + dy, r.right, r.bottom + dy});
    }

    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (drag_.from >= 0 && grip_.move(*this, e.pt)) {  // a row dragged: its place follows, and the list scrolls at its edges
                drag_.to = toIndex(drag_.list, e.pt.y);
                edge_.at(*this, e.pt.y, 0, height(), [this, y = e.pt.y](int by) {
                    if (drag_.from < 0 || !grip_.dragging()) return false;
                    drag_.to = toIndex(drag_.list, y);
                    const int was = scroll_;
                    scrollTo(was + by);
                    return invalidate(), scroll_ != was;
                });
            }
            if (grip_.dragging()) invalidate();  // (the drag moves the rows)
            else if (const draw::Rect over = hoverRectAt(e.pt); over != hoverRect_) hoverRect_ = over, invalidate();  // the hover moved to another part
            return true;
        case draw::MouseKind::Leave:
            if (hoverRect_.right > hoverRect_.left || hoverRect_.bottom > hoverRect_.top) hoverRect_ = {}, invalidate();
            return true;
        case draw::MouseKind::Down: {
            if (e.button != 0) return false;
            if (draw::Host* h = host()) h->focus(*this);
            const CtHit* hit = hitAt(e.pt, true);
            focus_ = -1, pressClick_ = nullptr;
            if (!hit) return true;
            if (hit->drag && hit->click) {  // a block: chosen now, and a drag moves it (all the chosen ones, when it is one of several)
                const auto click = hit->click;
                const bool several = hit->several;
                if (!(e.mods & (draw::kCtrl | draw::kShift))) {
                    hit->drag(e.pt);
                    grip_.press(*this, drag_.from, e.pt);
                    if (several) return pressClick_ = click, true;  // (the others stay chosen until the mouse goes up)
                }
                gCtClickMods = e.mods;
                click();  // (last: the page can be made again)
                gCtClickMods = 0;
                return true;
            }
            if (hit->drag) {
                hit->drag(e.pt);
                grip_.press(*this, drag_.from, e.pt);  // (kitui::ItemDrag: a drag after 4 px, the mouse captured, Esc ends it)
            } else if (hit->click) {
                auto click = hit->click;  // (the click may repaint, which clears the hits)
                gCtClickMods = e.mods;    // (Ctrl and Shift of the click itself, also for a posted click)
                click();
                gCtClickMods = 0;
            }
            return true;
        }
        case draw::MouseKind::Up: {
            if (e.button == 1) {  // the right button: the menu of the row
                const CtHit* hit = contextAt(e.pt);
                if (!hit && triggers_) return host_.triggerMenu(-1, e.pt), true;  // (the list's empty space: Paste)
                if (!hit) return false;
                auto context = hit->context;
                context(e.pt);
                return true;
            }
            if (e.button != 0 || drag_.from < 0) return true;
            const Drag d = std::exchange(drag_, Drag{});
            const auto click = std::exchange(pressClick_, nullptr);
            const bool was = grip_.dragging(), dropped = grip_.release(*this, e.pt) >= 0;  // (a click on the grip, or a release outside: no move)
            invalidate();
            if (!was && click) return click(), true;  // (a plain click on one of several: only that one)
            if (dropped && d.list) {  // conditions or actions: before that row
                const auto& at = rowIndex_[d.list];
                if (d.moved) d.moved(d.from, d.to < int(at.size()) ? at[size_t(d.to)] : INT_MAX);
            } else if (dropped && d.to != d.from && d.to != d.from + 1 && d.moved) {
                d.moved(d.from, d.to > d.from ? d.to - 1 : d.to);
            }
            return true;
        }
        case draw::MouseKind::Wheel:
            if (!triggers_ && !e.horizontal && (e.mods & draw::kCtrl)) {  // Ctrl+wheel: the zoom of the conditions and actions
                const int z = std::clamp(gDock.triggerZoom + (e.wheel > 0 ? 10 : -10), 70, 200);
                if (z != gDock.triggerZoom) gDock.triggerZoom = z, saveDock(), invalidate();
                setMessage(tr(L"Zoom ") + std::to_wstring(z) + tr(L"% (Ctrl+0 resets it)"));
                return true;
            }
            // Over a value chip when the wheel's gesture allows it (draw::wheelMayStep; a scroll past a chip changes
            // nothing): its value steps (as a dropdown's: away from the user, the one before); a part of a notch waits.
            if (!triggers_ && !e.horizontal && !(e.mods & draw::kCtrl))
                for (const Chip& ch : chips_)
                    if (ch.r.contains(e.pt) && draw::wheelStep(e)) {
                        wheelAcc_ += e.wheel;
                        while (wheelAcc_ >= 1) wheelAcc_ -= 1, host_.chipStep(ch.kind, ch.i, ch.pi, -1);
                        while (wheelAcc_ <= -1) wheelAcc_ += 1, host_.chipStep(ch.kind, ch.i, ch.pi, 1);
                        return true;
                    }
            wheelAcc_ = 0;
            {
                scrollTo(scroll_ - int(std::lround(draw::wheelDistance(e, float(scale(26)) * 3.0f))));
            }
            return true;
        default: return false;
        }
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (grip_.dragging()) return draw::Cursor::SizeAll;
        const CtHit* hit = hitAt(pt, true);
        if (hit && hit->drag && hit->click) return pt.x < hit->r.left + scale(20) ? draw::Cursor::SizeAll : draw::Cursor::Arrow;
        return hit ? hit->cursor : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(pt) && !it->tip.empty()) return it->tip;
        return {};
    }
    bool hoverTip() const override { return true; }

    // The bar: the list's height, its page (the visible height) and its position.
    draw::Rect wheelTarget(draw::Point p) override {  // (a value chip: draw::WheelGesture)
        if (!triggers_)
            for (const Chip& ch : chips_)
                if (ch.r.contains(p)) return ch.r;
        return {};
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, height_ - 1), page = height(), pos = scroll_;
        return true;
    }
    bool vscroll(int code, int /*pos*/, int track, int page) override {
        int s = scroll_;
        if (kitpaint::scrollRequest(code, s, scale(26), page, track)) scrollTo(s);  // a line is a row
        return true;
    }

private:
    // The row being dragged (`from`, `to` in its list) and what it does when it is dropped.
    struct Drag {
        int list = 0, from = -1, to = -1;  // (`to`: a row as painted)
        int left = 0;                      // a block's left edge (its drop line starts there)
        std::function<void(int, int)> moved;
    };

    bool visible(const draw::Rect& r) const { return r.bottom > 0 && r.top < height(); }
    bool hot(const draw::Rect& r) const {
        const draw::Host* h = host();
        return h && r.contains(h->mouse(*this));
    }
    CtHit& hit(draw::Rect r, std::function<void()> click, std::wstring tip = {}, draw::Cursor cur = draw::Cursor::Arrow) {
        hits_.push_back({r, std::move(click), nullptr, nullptr, std::move(tip), cur});
        return hits_.back();
    }
    const CtHit* hitAt(draw::Point pt, bool pressable) const {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(pt) && (!pressable || it->click || it->drag)) return &*it;
        return nullptr;
    }
    // The rectangle of the part under the point (its hit), or an empty one: the hover paints only when this changes.
    draw::Rect hoverRectAt(draw::Point pt) const {
        const CtHit* h = hitAt(pt, false);
        return h ? h->r : draw::Rect{};
    }
    const CtHit* contextAt(draw::Point pt) const {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(pt) && it->context) return &*it;
        return nullptr;
    }
    void scrollTo(int s) {
        s = std::clamp(s, 0, std::max(0, height_ - height()));
        if (s != scroll_) scroll_ = s, invalidate();
    }
    // The place a dragged row goes to: the first row whose middle is below the point (else the end).
    int toIndex(int list, int y) const { return kitpaint::dropIndex(rows_[list], y); }

    static int blockX() { return scale(20); }  // (the Triggers pane's margin)
    static int listTop() { return scale(42); }
    // A trigger's row: two lines (its name, its players); a heading's, and each row of the compact list: one.
    int triggerRowH(int i) const {
        return gDock.triggersCompact || ctIsHeading(host_.triggers()[size_t(i)]) ? scale(stardraft::kit::kRowH) : scale(44);
    }

    // A trigger's row, which can be reordered: its grip (on the row under the mouse, or while it is dragged) and the drag by the
    // grip. `at`: where the grip is, from the row's left edge.
    void reorderRow(draw::Canvas& c, int list, draw::Rect row, int index, std::function<void(int, int)> moved, int at = 0) {
        rows_[list].push_back(row);
        const bool dragging = drag_.from >= 0 && grip_.dragging() && drag_.list == list;
        const bool me = dragging && drag_.from == index;
        if (me) c.fill(row, kSel, 160);
        if (!at && (hot(row) || me)) kitpaint::drawGrip(c, row.left + scale(5), (row.top + row.bottom) / 2 - scale(6), me);
        const draw::Rect g{row.left + at, row.top, row.left + at + scale(18), row.bottom};
        CtHit& h = hit(g, nullptr, L"Drag to move", draw::Cursor::SizeAll);
        h.drag = [this, list, index, moved](draw::Point pt) {
            drag_.list = list, drag_.from = index, drag_.moved = moved;
            drag_.to = toIndex(list, pt.y);
        };
    }
    // After a list's rows: the line where the dragged row goes.
    void dropLine(draw::Canvas& c, int list) {
        if (drag_.from < 0 || !grip_.dragging() || drag_.list != list) return;
        const auto& rs = rows_[list];
        if (rs.empty()) return;
        const int y = drag_.to < int(rs.size()) ? rs[size_t(drag_.to)].top : rs.back().bottom;
        if (list) blockrows::drawDropMark(c, drag_.left, rs.front().right - drag_.left, drag_.to < int(rs.size()) ? y : y + blockrows::gap() + blockrows::listGap());
        else kitpaint::drawDropLine(c, rs.front().left, rs.front().right, y);
    }

    // An add row (the kit's, as under the Triggers pane's lists) with its key.
    void addRow(draw::Canvas& c, draw::Rect r, const std::wstring& text, std::function<void()> click, const std::wstring& tip, bool enabled,
                const wchar_t* keyName = nullptr) {
        const bool over = enabled && hot(r);
        kitpaint::drawAddRowFace(c, r, text, over, enabled);
        if (keyName && enabled) {  // (its key, faint, after the text)
            const int kx = r.left + scale(34) + c.measure(text) + scale(10);
            if (kx + c.measure(keyName) < r.right - scale(8)) c.text({kx, r.top, r.right, r.bottom}, keyName, kFaint, draw::kMiddle);
        }
        hit(r, enabled ? std::move(click) : nullptr, tip, enabled ? draw::Cursor::Hand : draw::Cursor::Arrow);
    }
    // A row's actions at its right edge (each a square of kIconBox): shown on the row under the mouse, or when `show`.
    void rowActions(draw::Canvas& c, draw::Rect row, const std::vector<CtAction>& acts, bool show, bool block = false) {  // `block`: Turn on or off as the Triggers pane's blocks have it
        if (!show && !hot(row)) return;
        for (size_t k = 0; k < acts.size(); ++k) {
            const CtAction& a = acts[k];
            const draw::Rect r = kitpaint::square(kitpaint::rowActionRect(row, int(k), int(acts.size())));
            const bool over = a.enabled && hot(r);
            hit(r, a.enabled ? a.click : nullptr, a.tip, a.enabled ? draw::Cursor::Hand : draw::Cursor::Arrow);
            if (a.icon != UiIcon::Power || block) {
                kitpaint::drawIconFace(c, r, a.icon, kitpaint::Tone(int(a.tone)), a.on, over, a.enabled);
                continue;
            }
            // Turn on or off: a check box, ticked while it is on (a.on: it is off)
            if (over) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
            const int bs = scale(14), bx = (r.left + r.right - bs) / 2, by = (r.top + r.bottom - bs) / 2;
            const draw::Rect b{bx, by, bx + bs, by + bs};
            const bool ticked = !a.on;
            kitpaint::drawCheckMark(c, b, ticked && a.enabled, over, true);
            if (ticked && !a.enabled) {  // a box that cannot change (a block's): its ground and its mark in the dim colors
                const draw::Point mark[3] = {{b.left + bs * 22 / 100, b.top + bs * 52 / 100}, {b.left + bs * 42 / 100, b.top + bs * 72 / 100},
                                             {b.left + bs * 78 / 100, b.top + bs * 30 / 100}};
                c.polyline(mark, 3, kDim, std::max(1, scale(2)));
            }
        }
    }
    // "None" in an empty list, at x; returns the y under it.
    int noneRow(draw::Canvas& c, int x, int y, int w) {
        c.text({x, y, w, y + scale(stardraft::kit::kRowH)}, L"None", kDim, draw::kMiddle);
        return y + scale(stardraft::kit::kRowH);
    }

    // A sentence's words and value chips (ctSentenceParts) placed in lines of the width `w`, as the Triggers pane's.
    struct Piece {
        draw::Rect r;
        std::wstring text;
        CtPart part;
        int param;
    };
    struct Sentence {
        std::vector<Piece> pieces;
        int height = 0;
    };
    template <class E>
    Sentence layoutSentence(draw::Canvas& c, const E& e, int kind, int index, int w) {
        CtSentenceEnv env;
        env.names = host_.names();
        env.chipText = [this](const ClassicParam& p, uint32_t v) { return host_.chipText(p, v); };
        const int lineH = blockrows::lineH();
        w = std::max(w, scale(60));
        Sentence s;
        int x = 0, y = 0;
        const auto put = [&](const std::wstring& text, int pw, int fit, CtPart part, int param, bool stays) {
            if (x > 0 && x + fit > w && !stays) x = 0, y += lineH;
            s.pieces.push_back({{x, y, x + std::min(pw, w), y + lineH}, text, part, param});
            x += pw;
        };
        for (const CtSegment& g : ctSentenceParts(e, kind, kind == 1 ? host_.selectedTrigger() : nullptr, index, env)) {
            if (g.text.empty()) continue;
            if (g.part == CtPart::Chip) {
                const int pw = blockrows::chipWidth(c.measure(g.text), false, w);
                put(g.text, pw, pw, g.part, g.param, false);
                continue;
            }
            for (size_t from = 0; from < g.text.size();) {  // word by word, each with the space after it
                const size_t space = g.text.find(L' ', from), to = space == std::wstring::npos ? g.text.size() : space + 1;
                const std::wstring word = g.text.substr(from, to - from), bare = word.substr(0, word.find(L' '));
                from = to;
                if (bare.empty() && x == 0) continue;
                // (a sign after a chip stays on its line)
                put(word, c.measure(word), c.measure(bare), g.part, g.param, bare.empty() || (bare.size() == 1 && std::iswpunct(bare[0])));
            }
        }
        s.height = y + lineH;
        return s;
    }
    // The sentence from (x, y): each chip is a click area (its value's picker).
    template <class E>
    void drawSentence(draw::Canvas& c, const Sentence& s, const E& e, int kind, int index, int x, int y, bool dim) {
        const ClassicDef* def = kind ? classicActionDef(e.type) : classicConditionDef(e.type);
        for (const Piece& p : s.pieces) {
            const draw::Rect r{x + p.r.left, y + p.r.top, x + p.r.right, y + p.r.bottom};
            if (p.part != CtPart::Chip) {
                c.text(r, p.text, dim ? kFaint : p.part == CtPart::Eud ? kDim : kText, draw::kMiddle | draw::kEllipsis);
                continue;
            }
            blockrows::drawChip(c, {r.left, r.top, r.right, r.bottom}, hot(r) && !grip_.dragging(), dim, false, focus_ >= 0 && kind == host_.entryKind() && index == host_.entryIndex() && int(std::count_if(chips_.begin(), chips_.end(), [&](const Chip& ch) { return ch.kind == kind && ch.i == index; })) == focus_);
            const int pad = blockrows::chipPad(), pi = p.param;
            if (const CtNextValue* n = host_.nextValue(); n && n->kind == kind && n->entry == index && pi >= 0) nextChips_.push_back({r, kind, index, pi});
            c.text({r.left + pad, r.top, r.right - pad + scale(1), r.bottom}, p.text, dim ? kFaint : kTrigBlue, draw::kMiddle | draw::kEllipsis);
            if (def && pi >= 0 && pi < int(def->params.size())) {
                hit(r, [this, kind, index, pi, r] { host_.chipClick(kind, index, pi, r); }, host_.chipTip(def->params[size_t(pi)]), draw::Cursor::Hand);
                chips_.push_back({r, kind, index, pi});
            } else if (e.type == kClassicCrigType ? pi >= 0 : pi >= kSavedChip) {  // a Cosmonarchy command's value, a campaign's
                hit(r, [this, kind, index, pi, r] { host_.chipClick(kind, index, pi, r); }, L"", draw::Cursor::Hand);
                chips_.push_back({r, kind, index, pi});  // (the wheel and Tab)
            }
        }
    }

    // After a paint: the content's height (the entries' height goes to the host, which the editor follows), and the scroll
    // is kept inside it.
    void settle(int y) {
        height_ = y + scroll_;
        if (!triggers_ && height_ != laid_) {  // (the page places its parts at the window's size, not at the list's zoom)
            const int zoom = std::exchange(gPaintZoom, 100);
            laid_ = height_, host_.entriesLaid(height_);
            gPaintZoom = zoom;
        }
        if (const int most = std::max(0, height_ - height()); scroll_ > most) scroll_ = most, invalidate();
    }

    // The trigger list, with the look of the Triggers workspace's tree: "Add trigger" first, then each trigger
    // in two lines (its name; its players) or one (the compact list), a heading as a folder with its triggers a level in, an
    // "Off" chip on a turned-off trigger, and the row's actions on the row under the mouse (or the selected one).
    void paintTriggers(draw::Canvas& c) {
        const int w = width(), pad = scale(8);
        rows_[0].clear();
        int y = -scroll_;
        const ClassicNames n = host_.names();
        addRow(c, {pad, y + scale(4), w - pad, y + scale(34)}, L"Add trigger", [this] { host_.addTrigger(); },
               L"Add a trigger after the selected one (T)", true, L"T");
        y += listTop();
        if (host_.shown().empty()) y = noneRow(c, scale(20), y, w);
        bool under = false;  // the row is a heading's trigger
        const std::vector<int> shown = host_.shown();
        for (int k = 0; k < int(shown.size()); ++k) {
            const int i = shown[size_t(k)];
            const draw::Rect r{0, y, w, y + triggerRowH(i)};
            y = r.bottom;
            const bool sel = i == host_.selectedIndex(), checked = host_.marked(i);
            const ClassicTrigger& t = host_.triggers()[size_t(i)];
            const bool heading = ctIsHeading(t);
            const int level = under && !heading ? scale(19) : 0;  // (the tree's level, icon and label: views_triggers_tree.inc)
            const int iconX = scale(22), textX = heading || level ? scale(43) : iconX;  // (only a heading has an icon; its triggers start under its name)
            under |= heading;
            if (visible(r)) {
                kitpaint::drawListRow(c, r, sel || checked, hot(r));
                const std::wstring cond = ctTriggerLineOf(t, false, n), acts = ctTriggerLineOf(t, true, n);  // (for the rows shown only)
                CtHit& h = hit(r, [this, i] { host_.clickTrigger(i); }, (cond.empty() ? L"" : cond + L". ") + acts);
                h.context = [this, i](draw::Point p) { host_.triggerMenu(i, p); };
            }
            reorderRow(c, 0, r, k, [this](int from, int to) { host_.moveShown(from, to); }, heading ? iconX : 0);
            if (!visible(r)) continue;
            const bool lit = sel || checked;
            if (heading) {  // a heading: its arrow, its folder, its comment, and how many triggers it holds
                const int is = scale(16), iy = (r.top + r.bottom - is) / 2;
                c.icon({iconX, iy, iconX + is, iy + is}, int(UiIcon::Folder), t.disabled() ? kFaint : kWarn, is);
                const draw::Rect arrow{0, r.top, scale(20), r.bottom};
                const bool folded = host_.headingFolded(i);
                kitpaint::drawFold(c, arrow, !folded, lit || hot(r));
                hit(arrow, [this, i] { host_.foldHeading(i); }, folded ? L"Show triggers under heading" : L"Fold triggers under heading");
                int count = 0;
                for (int j = i + 1; j < int(host_.triggers().size()) && !ctIsHeading(host_.triggers()[size_t(j)]); ++j) ++count;
                const std::wstring note = ctOneLine(n.string ? n.string(t.actions[0].text) : std::string());
                const bool icons = lit || hot(r);
                const std::wstring many = std::to_wstring(count);
                const int right = r.right - scale(10) - (icons ? scale(stardraft::kit::kIconBox) * 3 : c.measure(many) + scale(8));
                c.text({textX, r.top, right, r.bottom}, note, kitpaint::rowText(lit), draw::kMiddle | draw::kEllipsis);
                if (!icons) c.text({textX, r.top, r.right - scale(10), r.bottom}, many, kDim, draw::kMiddle | draw::kRight);
                rowActions(c, r,
                           {{UiIcon::Power, t.disabled() ? L"Turn on" : L"Turn off", [this, i] { host_.toggleTrigger(i); }, stardraft::kit::Tone::Quiet, t.disabled()},
                            {UiIcon::Duplicate, L"Duplicate (Ctrl+D)", [this, i] { host_.duplicateTrigger(i); }},
                            {UiIcon::Delete, L"Delete (Del)", [this, i] { host_.deleteTrigger(i); }, stardraft::kit::Tone::Danger}},
                           lit);
                continue;
            }
            const int parts = ctPartsOf(t);  // a trigger too long for 64 slots is several triggers in the map
            // (the text runs to the row's end, but for the icons on the selected or hovered row)
            const int right = r.right - scale(8) - (lit || hot(r) ? scale(stardraft::kit::kIconBox) * 3 : 0);
            const bool one = gDock.triggersCompact;
            const draw::Rect top{textX, r.top, right, one ? r.bottom : (r.top + r.bottom) / 2 + scale(1)}, bottom{textX, top.bottom, right, r.bottom};
            // Its name (ctTriggerName, or its comment), and the Off chip at the right of it.
            std::wstring first = ctTriggerName(t, n);
            if (const int ci = ctCommentEntry(t); ci >= 0 && t.actions[size_t(ci)].text && n.string) {  // the comment as its title
                const std::wstring note = ctOneLine(n.string(t.actions[size_t(ci)].text));
                if (!note.empty()) first = note;
            }
            if (parts > 1) first = tr(L"Becomes ") + std::to_wstring(parts) + tr(L" triggers in the map. ") + first;
            int textRight = right;
            if (t.disabled()) {
                const int cw = c.measure(L"Off") + scale(14);
                const int mid = one ? (r.top + r.bottom) / 2 : top.bottom - scale(9);
                const draw::Rect chip{right - cw, mid - scale(9), right, mid + scale(9)};
                kitpaint::drawChipFace(c, chip, false, true);
                c.text(chip, L"Off", kWarn, draw::kMiddle | draw::kCenter);
                textRight = chip.left - scale(8);
            }
            // (over the players' line by a part of it: the letters that go under the line show in full)
            const draw::Rect head{textX, one ? top.top : top.bottom - c.metrics().height, textRight, one ? top.bottom : top.bottom + scale(3)};
            // (a turned-off trigger's line is in the warning color, as the native paint left it after the Off chip)
            c.text(head, std::to_wstring(i + 1) + L". " + first, t.disabled() ? kWarn : kitpaint::rowText(lit),
                   (one ? draw::kMiddle : 0u) | draw::kEllipsis);
            // The players, each with its color: "Player 1, Player 2".
            if (!one && ctNoPlayers(t)) c.text(bottom, L"No players", kDim, draw::kEllipsis);
            if (!one) {
                int x = bottom.left, last = -1;
                for (int g = 0; g < kClassicGroups; ++g)
                    if (t.players[size_t(g)]) last = g;
                for (int g = 0; g <= last && x < bottom.right; ++g) {
                    if (!t.players[size_t(g)]) continue;
                    const std::wstring name = widen(classicPlayerName(uint32_t(g), n)) + (g < last ? L"," : L"");
                    if (g < 8) {
                        if (x + scale(24) > bottom.right) break;
                        ctPlayerSquare(c, x, bottom.top + c.metrics().height / 2 + scale(1), scale(8), g), x += scale(12);
                    }
                    c.text({x, bottom.top, bottom.right, bottom.bottom}, name, kDim, draw::kEllipsis);
                    x += c.measure(name) + scale(6);
                }
            }
            rowActions(c, r,
                       {{UiIcon::Power, t.disabled() ? L"Turn on" : L"Turn off", [this, i] { host_.toggleTrigger(i); }, stardraft::kit::Tone::Quiet, t.disabled()},
                        {UiIcon::Duplicate, L"Duplicate (Ctrl+D)", [this, i] { host_.duplicateTrigger(i); }},
                        {UiIcon::Delete, L"Delete (Del)", [this, i] { host_.deleteTrigger(i); }, stardraft::kit::Tone::Danger}},
                       lit);
        }
        dropLine(c, 0);
        settle(y);
    }

    // The entries, as the Triggers pane shows them (core/views_block_rows.inc): Conditions, then Actions, each a heading that
    // folds, its blocks and its add row. A For each block has its chevron, its child count ("2 actions", or "3 actions
    // hidden" when collapsed) and its children a level in, with the line at their left.
    // After an add (TRG-245): the row is brought into view, then the value after `after` opens, once this paint is done.
    void openNext(draw::Rect row) {
        CtNextValue* n = host_.nextValue();
        if (!n || n->kind < 0) return;
        const bool there = host_.entryKind() == n->kind && host_.entryIndex() == n->entry && row.height() > 0;
        if (there && !n->scrolled && (row.top < 0 || row.bottom > height())) {
            n->scrolled = true;
            scroll_ = std::max(0, scroll_ + (row.top < 0 || row.height() > height() ? row.top : row.bottom - height()));
            return invalidate();
        }
        size_t k = 0;
        if (n->after >= 0) {
            while (k < nextChips_.size() && nextChips_[k].pi != n->after) ++k;
            while (k < nextChips_.size() && nextChips_[k].pi == n->after) ++k;
        }
        *n = {};
        if (there && k < nextChips_.size()) host_.openNextValue(nextChips_[k].kind, nextChips_[k].i, nextChips_[k].pi, nextChips_[k].r);
        else shellHoldKeys(false);
    }
    void paintEntries(draw::Canvas& c) {
        nextChips_.clear();
        draw::Rect nextRow{};
        const int x0 = blockX(), x1 = std::max(x0 + scale(100), width() - blockX());
        const int under = blockrows::gap() + blockrows::listGap();
        int y = -scroll_;
        const ClassicTrigger* t = host_.selectedTrigger();
        for (int kind = 0; kind < 2; ++kind) {
            const int list = kind + 1;
            rows_[list].clear(), rowIndex_[list].clear();
            if (const CtNextValue* n = host_.nextValue(); n && n->kind == kind) folded_[kind] = false;  // (what is added shows)
            const draw::Rect head{x0, y, x1, y + scale(28)};
            kitpaint::drawFold(c, {head.left, head.top, head.left + scale(16), head.bottom}, !folded_[kind], hot(head));
            c.text({head.left + scale(20), head.top, head.right, head.bottom}, kind ? L"Actions" : L"Conditions", kText, draw::kMiddle);
            c.fill({x0, head.bottom, x1, head.bottom + 1}, kBorder);
            hit(head, [this, kind] { folded_[kind] = !folded_[kind], invalidate(); });
            y += scale(gDock.triggersCompact ? 32 : 36);
            addLink_[kind] = head;  // (folded: the picker of its key opens at the heading)
            if (folded_[kind]) {
                y += scale(gDock.triggersCompact ? 6 : 14);
                continue;
            }
            const int count = t ? (kind ? t->actionCount() : t->conditionCount()) : 0;
            if (!t) y = noneRow(c, x0, y, x1);  // (a trigger: its add row says it)
            int hiddenEnd = -1;  // the children of a collapsed block are not shown: up to this row
            int chosen = 0;
            for (int i = 0; i < count; ++i) chosen += host_.entryMarked(kind, i);
            for (int i = 0; i < count; ++i) {
                if (kind && i < hiddenEnd) continue;
                hiddenEnd = -1;
                const ClassicAction* act = kind ? &t->actions[size_t(i)] : nullptr;
                const bool isBlock = act && act->type == kClassicBlockType;
                if (isBlock && host_.collapsed(i)) hiddenEnd = t->blockEnd(i);
                const int depth = act ? act->depth : 0, x = x0 + depth * blockrows::listX();
                const uint8_t type = act ? act->type : t->conditions[size_t(i)].type;
                const bool off = ((act ? act->flags : t->conditions[size_t(i)].flags) & 2) != 0;
                // The row's actions: a block (edit, turn on or off, duplicate, delete); an action (turn on or off, move out
                // and move in when it can go out of or into a For each block, duplicate, delete); a condition (turn on or
                // off, duplicate, delete).
                std::vector<CtAction> acts;
                if (isBlock) acts.push_back({UiIcon::Edit, L"Edit block", [this, i] { host_.editBlock(i); }});
                acts.push_back({UiIcon::Power, off ? L"Turn on" : L"Turn off", [this, kind, i] { host_.toggleEntry(kind, i); }, stardraft::kit::Tone::Quiet, off, !isBlock});
                if (const bool canOut = kind && ctCanMoveRow(*t, i, false), canIn = kind && ctCanMoveRow(*t, i, true); canOut || canIn) {
                    acts.push_back({UiIcon::Back, L"Move out (Ctrl+Left)", [this, i] { host_.moveRow(i, false); }, stardraft::kit::Tone::Normal, false, canOut});
                    acts.push_back({UiIcon::Forward, L"Move in (Ctrl+Right)", [this, i] { host_.moveRow(i, true); }, stardraft::kit::Tone::Normal, false, canIn});
                }
                acts.push_back({UiIcon::Duplicate, blockrows::tipDuplicate(), [this, kind, i] { host_.duplicateEntry(kind, i); }});
                acts.push_back({UiIcon::Delete, blockrows::tipDelete(), [this, kind, i] { host_.deleteEntry(kind, i); }, stardraft::kit::Tone::Danger});
                const int textX = x + blockrows::textX() + (isBlock ? scale(18) : 0);
                const int textRight = x1 - scale(8) - scale(stardraft::kit::kIconBox) * int(acts.size()) - (isBlock ? scale(100) : 0);
                const Sentence s = act ? layoutSentence(c, *act, 1, i, textRight - textX) : layoutSentence(c, t->conditions[size_t(i)], 0, i, textRight - textX);
                const draw::Rect r{x, y, x1, y + s.height + 2 * blockrows::pad()};
                y = r.bottom + under;
                if (const CtNextValue* n = host_.nextValue(); n && n->kind == kind && n->entry == i) nextRow = r;
                const bool sel = (host_.entryKind() == kind && host_.entryIndex() == i) || host_.entryMarked(kind, i);
                const bool marked = host_.entryMarked(kind, i);
                const bool moving = drag_.list == list && grip_.dragging() && (drag_.from == i || (marked && host_.entryMarked(kind, drag_.from)));
                // The line at the left of each block that the row is in.
                for (int lv = 0; lv < depth; ++lv) blockrows::drawListLine(c, x0 + lv * blockrows::listX(), r.top - under, r.bottom, false);
                if (visible(r)) {
                    const ClassicDef* def = kind ? classicActionDef(type) : classicConditionDef(type);
                    blockrows::Face f;
                    f.on = sel, f.hot = hot(r) && !grip_.dragging(), f.moving = moving, f.dim = off || moving, f.container = isBlock;
                    f.note = act && type == kCtCommentType;  // (a comment reads as a note between the blocks)
                    f.color = trigCategoryColor(def ? ctEntryBlock(!kind, def->name) : nullptr);
                    if (isBlock) f.color = trigContainerLine();
                    blockrows::drawFace(c, {r.left, r.top, r.right, r.bottom}, f);
                    CtHit& h = hit(r, [this, kind, i] { host_.clickEntry(kind, i); });
                    h.context = [this, kind, i](draw::Point p) { host_.entryMenu(kind, i, p); };
                    h.several = marked && chosen > 1;
                    h.drag = [this, list, kind, i, left = r.left](draw::Point pt) {
                        drag_.list = list, drag_.from = i, drag_.left = left, drag_.to = toIndex(list, pt.y);
                        drag_.moved = [this, kind](int from, int before) { host_.moveEntry(kind, from, before); };
                    };
                }
                rows_[list].push_back(r), rowIndex_[list].push_back(i);
                if (!visible(r)) continue;
                const int ty = r.top + blockrows::pad();
                if (isBlock) {  // the chevron: expanded (down) or collapsed (right)
                    const bool shut = host_.collapsed(i);
                    const draw::Rect arrow{r.left + blockrows::textX(), ty, r.left + blockrows::textX() + scale(16), ty + blockrows::lineH()};
                    kitpaint::drawFold(c, arrow, !shut, hot(arrow));
                    hit(arrow, [this, i] { host_.toggleCollapsed(i); }, shut ? L"Show actions of block" : L"Hide actions of block", draw::Cursor::Hand);
                    // the child count: "2 actions", or "3 actions hidden" when collapsed
                    const int children = t->blockEnd(i) - i - 1;
                    const std::wstring childText = std::to_wstring(children) + (children == 1 ? L" action" : L" actions") + (hiddenEnd >= 0 ? L" hidden" : L"");
                    c.text({textRight + scale(4), ty, textRight + scale(96), ty + blockrows::lineH()}, childText, kDim, draw::kMiddle | draw::kRight);
                }
                if (act) drawSentence(c, s, *act, 1, i, textX, ty, off || moving);
                else drawSentence(c, s, t->conditions[size_t(i)], 0, i, textX, ty, off || moving);
                const RECT line = blockrows::actionLine({r.left, r.top, r.right, r.bottom});
                if (!grip_.dragging() && (hot(r) || (sel && chosen < 2))) rowActions(c, {line.left, line.top, line.right, line.bottom}, acts, true, true);
            }
            dropLine(c, list);
            if (t) {  // the add row: an action inside the selected block says which block
                // (a mod's command rows: full when their Comments would make 64 actions)
                const bool full = kind ? stardraft::cmbw::crigActionCount(*t) >= kClassicActions : count >= kClassicConditions;
                const draw::Rect lr{x0, y, x1, y + blockrows::addH()};
                std::wstring text = kind ? L"Add action" : L"Add condition";
                std::wstring tip = full ? (kind ? L"A trigger has at most 64 actions" : L"A trigger has at most 16 conditions") : L"";
                if (kind && !full && host_.entryKind() == 1 && host_.entryIndex() >= 0 && host_.entryIndex() < count &&
                    t->actions[size_t(host_.entryIndex())].type == kClassicBlockType) {
                    text = tr(L"Add action to For each ") + widen(t->actions[size_t(host_.entryIndex())].batch->name);
                    tip = L"Add an action inside the block (the end of its actions)";
                }
                addRow(c, lr, text, [this, kind, lr] { host_.addClick(kind, lr); }, tip.empty() ? (kind ? L"Add an action (A)" : L"Add a condition (C)") : tip,
                       !full, kind ? L"A" : L"C");
                addLink_[kind] = lr;
                y = lr.bottom + blockrows::addGap();
            }
            y += scale(gDock.triggersCompact ? 6 : 14);
        }
        settle(y);
        openNext(nextRow);
    }

    CtListHost& host_;
    bool triggers_ = true;
    mutable bool folded_[2] = {};  // Conditions and Actions: folded under their headings
    std::vector<CtHit> hits_;
    std::vector<int> rowIndex_[3];     // (which condition or action each is: a collapsed block hides its actions)
    std::vector<draw::Rect> rows_[3];  // the rows of each list as painted: the triggers, the conditions, the actions
    Drag drag_;
    blockrows::EdgeScroll edge_;
    int focus_ = -1;                     // the selected row's value that Tab is on
    std::function<void()> pressClick_;   // the press was on one of several chosen rows: its click, when the mouse goes up
    kitui::ItemDrag grip_;  // (the drag of drag_'s row: its threshold, the capture, Esc)
public:
    void captureLost() override {
        if (grip_.armed()) grip_.cancel(*this), drag_ = {}, pressClick_ = nullptr, invalidate();
    }
private:
    draw::Rect hoverRect_;  // the part the mouse is over (its hit's rectangle at the last move)
    draw::Rect addLink_[2];  // the entries' add links as last painted: the conditions', the actions'
    struct Chip {  // a value chip as last painted: its entry and its value (the wheel steps it)
        draw::Rect r;
        int kind, i, pi;
    };
    std::vector<Chip> chips_;
    std::vector<Chip> nextChips_;  // the value chips of the entry of host_.nextValue, in the sentence's order
    float wheelAcc_ = 0;
    int scroll_ = 0, height_ = 0, laid_ = -1;
};

// The page's head (classic_triggers.inc: the head's window is a view window with this view): the selected trigger's name
// and its count, its Turn off and Delete buttons, and its players (a field that shows them, comma-separated; a click opens
// the list of players 1-8, All players and the forces, each checked or not).
// The kit widgets are the page's; the page places them (ctLayout) and the callbacks are its commands. The page's own
// changes (setOn, setEnabled, the texts) do not call back; only a click does.
class CtHeadView final : public draw::View {
public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the trigger"; }
    struct Callbacks {
        std::function<void()> players;  // the Players field was clicked: its list
        std::function<void(bool on)> turnOff;  // the On box was clicked: the trigger on or off as it is now
        std::function<void()> deleteTrig;
        std::function<void()> comment;  // the trigger's comment (roadmap R62)
    };
    explicit CtHeadView(Callbacks cb)
        : turnOff(L"", false, std::move(cb.turnOff)),
          deleteTrig(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Delete)), stardraft::kit::IconStyle::Bare, L"Delete trigger", std::move(cb.deleteTrig),
                     stardraft::kit::Tone::Danger),
          comment(L"", std::move(cb.comment), stardraft::kit::Tone::Quiet) {
        title.setFont(kitpaint::titleFontDesc());  // the page's title font (ui::titleFont: 1.5 times the UI size)
        title.setText(L"None");
        count.setTone(stardraft::kit::LabelTone::Dim);  // the old count was the dim static (kCtDim)
        playersLabel.setTone(stardraft::kit::LabelTone::Dim);
        players.pickMany(std::move(cb.players));
        players.setItems({{L""}});
        players.setValue(0);
        players.setTip(L"Players: the players and forces that run the trigger");
        add(title, {0, 0, 0, 0});
        add(count, {0, 0, 0, 0});
        add(turnOff, {0, 0, 0, 0});
        add(deleteTrig, {0, 0, 0, 0});
        add(comment, {0, 0, 0, 0});
        add(playersLabel, {0, 0, 0, 0});
        add(players, {0, 0, 0, 0});
    }

    stardraft::kit::Label title, count, playersLabel{L"Players"};
    stardraft::kit::CheckBox turnOff;      // on or off: ticked while the trigger is on
    stardraft::kit::IconButton deleteTrig;  // (an icon: the page's quieter look)
    stardraft::kit::Link comment;  // the trigger's comment: Add a comment, or its text (a click edits it)
    stardraft::kit::Dropdown players;  // the players, comma-separated; a click opens their list (ctPlayersClick)

    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, stardraft::kit::theme().bg); }
};
