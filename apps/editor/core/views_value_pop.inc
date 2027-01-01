// The value pop-out (portable, core.inc): a value is typed in a small window by the value, never in place. Enter or OK
// applies, Esc or Cancel leaves the value as it was. What it shows adapts to the value: its range, what a number means
// in the units players think in (frames as seconds, hit points as stored), and for numbers the variables that fit
// (double-click one to put it in). A text with values is the game text editor (core/views_game_text.inc) with each
// value a chip; a text the game shows has its colors (Preview and Raw).
//
// The model (the spec, the hint, the suggestions, the values to put in, a value's words) is the Windows pop-out's too
// (main.cpp: showValuePopup, its RichEdit and list box); ValuePopView is the pop-out as core views, which the SDL
// program opens through the seam (shellEditValue, shellEditValueBelow) and for the Triggers pane's values
// (core/triggers_values.inc: trigPopValue). The Windows program keeps its native one for now.

struct ValuePopSpec {
    std::wstring title, help;
    bool inRepeat = false, inPlayerLoop = false;  // what the block sits in: counter and current player exist there
    bool listItem = false;  // which item of a list: the current player is suggested outside a loop too (one item for each player)
    std::string type;                      // the value's type
    const TriggerProperty* prop = nullptr;  // when the value is a property's
    long long min = 0, max = -1;
    bool constantOnly = false;   // a number known when the map builds (a variable's size or starting value)
    bool constantsNamed = false;  // ... which may be a constant, by name (a list's size)
    bool* wantsGame = nullptr;    // set: a "From the game..." button, which closes the pop-out and sets it
    std::string* ownValue = nullptr;  // set: the own values (Definitions) are in the list; one that is picked closes the pop-out, its id here
    bool* wantsMap = nullptr;     // set: a "Select on the map..." button (a block's point, TRG-137), which closes the pop-out and sets it
    bool pointPaste = false;      // a point's x or y: "x, y" (Copy position) is taken too, and sets both
    bool insertValues = false;    // a text with values: an "Insert value" button
    bool lobbyColors = false;     // (with colorsOnly) the mission objectives: the lobby's colors
    bool colorsOnly = false;      // the game's text with its colors, as rich text (no values; braces are braces)
    bool lines = false;           // words of several lines (a description): Enter makes a line, OK or Tab applies
    std::function<std::wstring(const std::string&)> problem;  // (with code) another language: what is wrong with the text (empty: nothing)
    int rows = 8;                 // (with code) the lines that show
    bool code = false;            // epScript: a box of several lines in the code font (Enter: a new line; OK applies)
    bool timerFrames = false;     // a time (TimerLength, TimerAmount): in frames, else in seconds
    bool* timerUnit = nullptr;    // set: the pop-out has the buttons seconds and frames, and OK sets it (a timer's own length)
    std::string initial;
    std::vector<ListPickItem> inserts;  // a text in another language: an "Insert value" button with these, whose value goes in at the caret
    // A property block's .dat value: shown in a picture with the value it would have (set, add or subtract).
    std::string previewDat, previewField;
    int previewEntry = -1, previewMod = 0;  // 0 set to, 1 add, 2 subtract
};
// A row of the suggestions: a heading, a note, or something to put in (its name, kind, what it is, what goes in).
struct ValueSuggestion {
    enum class Kind { Heading, Note, Item } kind = Kind::Item;
    std::wstring name, tag, about;
    std::wstring insert;
    std::string block;                   // an own value's id: it takes the value's place (nothing is put in)
    int selectFrom = -1, selectLen = 0;  // what to select after putting it in (an array's index)
    bool dim = false;                    // fits the kind but not here (a constant out of range)
};

// Whether the value is typed as a number (an expression with the variables); the rest are typed as text.
inline bool valuePopIsNumber(const ValuePopSpec& spec) {
    const TriggerType* t = triggerType(spec.type);
    return spec.type != "DecimalSeconds" && (!t || t->picker == TriggerPicker::Number || t->picker == TriggerPicker::Unclear || triggerPlayerType(spec.type));
}

// What the typed text means (`hint`, `bad` when it is a problem); false when it cannot be used as it is.
inline bool valuePopHint(const ValuePopSpec& spec, bool number, const std::string& text, std::wstring& hint, bool& bad) {
    bad = false;
    if (spec.problem) return hint = spec.problem(text), bad = !hint.empty(), !bad;
    if (spec.type == "DecimalSeconds") {  // seconds, with decimals (kept as milliseconds)
        char* end = nullptr;
        const double v = std::strtod(text.c_str(), &end);
        if (text.empty() || end == text.c_str() || *end || v < 0 || v > 2000000) return hint = L"Type a number of seconds, for example 2.5", bad = true, false;
        hint = std::to_wstring(std::lround(v * 1000)) + L" milliseconds";
        return true;
    }
    if (!number) {
        hint = spec.type == "Code"    ? L"Build puts this code into generated\\triggers.eps unchanged."
               : spec.type == "Sound" ? (text.empty() ? L"The path of a sound file in the map (sound\\\x2026\\name.wav)" : L"Build makes sure that this file is in the map")
                                      : L"";  // (no letter count: a name or a text needs none)
        return true;
    }
    if (spec.type == "TimerLength" || spec.type == "TimerAmount") {  // a time; one that the game calculates: as every number
        const bool length = spec.type == "TimerLength";
        if (length && !spec.timerUnit && text.empty()) return hint = tr(L"The timer's own length"), true;
        const auto vars = trigVariables();
        int64_t ms = 0;
        const bool constant = triggerTimerMs(text, spec.timerFrames, vars, ms);
        if (constant || spec.constantOnly || text.empty() || text.find('.') != std::string::npos) {
            const std::string error = length                                ? triggerTimerLengthError(text, spec.timerFrames, vars)
                                      : !constant                           ? "The time must be a number from 0 or a constant"
                                      : ms > int64_t(1000000) * 1000 ? "The time is at most 1000000 seconds"
                                                                            : "";
            if (!error.empty()) return hint = trMessage(error), bad = true, false;
            wchar_t b[96];
            if (spec.timerFrames) {  // (exact: up to 3 decimals, without zeros at the end)
                std::string s = std::to_string(ms / 1000) + "." + std::to_string(1000 + ms % 1000).substr(1);
                s.erase(s.find_last_not_of('0') + 1);
                if (s.back() == '.') s.pop_back();
                std::swprintf(b, 96, tr(L"%ls seconds at Fastest"), widen(s).c_str());
            } else {
                std::swprintf(b, 96, tr(L"About %lld frames at Fastest"), std::llround(double(ms) / kGameFrameMs));
            }
            return hint = b, true;
        }
    }
    if (int px, py; spec.pointPaste && parseMapPoint(text, px, py)) return hint = tr(L"Sets x and y"), true;  // (TRG-137)
    std::map<std::string, const TriggerNode*> names = trigVariables();
    if (spec.constantOnly)
        std::erase_if(names, [&](const auto& kv) { return !spec.constantsNamed || kv.second->variable.kind != TriggerVariable::Kind::Constant; });
    const TriggerExprResult r = triggerExpression(text.empty() ? "0" : text, names, 8);
    if (!r.ok && spec.ownValue)  // (an own value's name, or its start: the list shows it, no error)
        for (const TriggerDef* d : TriggerDef::ownBlocks())
            if (d->value && text.size() <= d->title.size() && std::equal(text.begin(), text.end(), d->title.begin(), [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }))
                return hint = L"", bad = false, false;
    if (!r.ok) return hint = trMessage(r.error), bad = true, false;
    if (spec.constantOnly && !r.constant) return hint = spec.constantsNamed ? L"a number or a constant here" : L"a plain number here", bad = true, false;
    if (!r.constant) {
        hint = L"The game calculates this value while it runs";
        return true;
    }
    if (spec.max >= spec.min && (r.value < spec.min || r.value > spec.max))
        return hint = tr(L"Use value from ") + std::to_wstring(spec.min) + tr(L" to ") + std::to_wstring(spec.max), bad = true, false;
    auto seconds = [](double s) {
        wchar_t b[48];
        if (s >= 60) std::swprintf(b, 48, L"%d:%02d", int(s) / 60, int(s) % 60);
        else std::swprintf(b, 48, L"%.2g seconds", s);
        return std::wstring(b);
    };
    const std::string label = spec.prop ? spec.prop->label : "";
    std::wstring h;
    if (label.find("frames") != std::string::npos) h = L"\x2248 " + seconds(stardraft::secondsOfFrames(double(r.value))) + tr(L" at Fastest (one frame is 42 ms)");
    else if (spec.type == "Seconds") h = L"= " + seconds(double(r.value)) + tr(L" of game time");
    else if (spec.type == "Milliseconds") h = L"= " + seconds(double(r.value) / 1000.0);
    else if (spec.type == "Count" && r.value == 0) h = L"0 means all that match the other values";
    else if (spec.type == "Percent") h = std::to_wstring(r.value) + L"%";
    if (spec.prop && spec.prop->scale > 1)
        h += (h.empty() ? L"" : L"; ") + std::wstring(tr(L"the game keeps it as ")) + std::to_wstring(r.value * spec.prop->scale) + L" (\x00D7" +
             std::to_wstring(spec.prop->scale) + L")";
    hint = h;
    return true;
}

// A list's item or a player's value alone in a text ("scores[2]"): the list and which item.
inline bool textListValue(const std::string& text, std::string& list, std::string& index) {
    const size_t b = text.find('[');
    if (b == std::string::npos || text.back() != ']') return false;
    int depth = 0;
    for (size_t i = b; i < text.size(); ++i) {
        depth += text[i] == '[' ? 1 : text[i] == ']' ? -1 : 0;
        if (!depth && i + 1 < text.size()) return false;  // (a sum of two)
    }
    list = text.substr(0, b), index = text.substr(b + 1, text.size() - b - 2);
    const auto vars = trigVariables();
    const auto it = vars.find(list);
    return it != vars.end() && (it->second->variable.kind == TriggerVariable::Kind::Array || it->second->variable.kind == TriggerVariable::Kind::PerPlayer);
}
inline bool textListOfPlayers(const std::string& list) {
    const auto vars = trigVariables();
    const auto it = vars.find(list);
    return it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::PerPlayer;
}
inline ListPickItem textItemRow(const std::string& list) { return {textListOfPlayers(list) ? tr(L"Which player\x2026") : tr(L"Item number\x2026"), L"", "item"}; }
// Asks which item of a list, or which player's value of a player array: the one way for every block, value and text (TRG-355).
// `index`: the item of now; `loops`: the loops around the block. `pick` and `type` open the pop-outs.
template <class Pick, class Type>
bool askListItem(const std::string& list, std::string& index, const ValuePopSpec& loops, Pick pick, Type type) {
    const auto vars = trigVariables();
    const auto it = vars.find(list);
    if (it == vars.end()) return false;
    std::string out;
    if (textListOfPlayers(list)) {
        std::vector<ListPickItem> items{{tr(L"the current player"), L"", "current player"}};
        for (int p = 0; p < 8; ++p) items.push_back(playerRow(p));
        items.push_back({L"Type number or expression\x2026", L"Other", "\x01type"});
        if (!pick(tr(L"Which player of ") + widen(list), std::move(items), index, out) || out.empty()) return false;
        if (out != "\x01type") return index = out, true;
    }
    ValuePopSpec spec;
    spec.type = "Number", spec.min = 0, spec.max = triggerListSize(it->second->variable, vars) - 1;
    spec.title = tr(L"Item of ") + widen(list) + L"   0\x2013" + std::to_wstring(spec.max);
    spec.inRepeat = loops.inRepeat, spec.inPlayerLoop = loops.inPlayerLoop, spec.listItem = spec.max >= 7, spec.initial = index;
    if (!type(spec, out) || out.empty()) return false;
    return index = out, true;
}

// Where the word at the caret starts (letters, digits and _ before it).
inline size_t valuePopWordStart(const std::wstring& text, size_t caret) {
    size_t start = std::min(caret, text.size());
    while (start > 0 && (iswalnum(text[start - 1]) || text[start - 1] == L'_')) --start;
    return start;
}
// What fits, for the word at the caret: the project's variables, and what the loops around the block give.
inline std::vector<ValueSuggestion> valuePopSuggestions(const ValuePopSpec& spec, const std::wstring& text, size_t caret) {
    const size_t start = valuePopWordStart(text, caret);
    const std::wstring word = text.substr(start, std::min(caret, text.size()) - start);
    auto fits = [&](const std::wstring& name) { return name.rfind(word, 0) == 0; };
    std::vector<ValueSuggestion> rows, loop, vars;
    int open = 0;  // (between the [ ] of a list: as in the item's own pop-out)
    for (size_t k = 0; k < start; ++k) open += text[k] == L'[' ? 1 : text[k] == L']' ? -1 : 0;
    if (spec.inRepeat && fits(L"counter")) loop.push_back({ValueSuggestion::Kind::Item, L"counter", L"0, 1, 2 \x2026", L"", L"counter"});
    if ((spec.inPlayerLoop || spec.listItem || open > 0) && fits(L"current")) loop.push_back({ValueSuggestion::Kind::Item, L"current player", L"0\x2013" L"7", L"", L"current player"});
    if (!loop.empty()) {
        rows.push_back({ValueSuggestion::Kind::Heading, spec.inRepeat || spec.inPlayerLoop ? L"Loop" : L"Players"});
        rows.insert(rows.end(), loop.begin(), loop.end());
    }
    for (const auto& [name, node] : trigVariables()) {
        const TriggerVariable& v = node->variable;
        const std::wstring n = widen(name);
        if (v.kind == TriggerVariable::Kind::Unit || !fits(n)) continue;
        if (spec.constantOnly && v.kind != TriggerVariable::Kind::Constant) continue;
        ValueSuggestion s;
        s.name = n, s.insert = n;
        switch (v.kind) {
        case TriggerVariable::Kind::Constant: {
            const long long value = std::atoll(v.initial.c_str());
            s.tag = trigVariableText(v), s.about = L"= " + (v.holds.empty() ? std::to_wstring(value) : trigHeldText(v.holds, v.initial));
            if (spec.max >= spec.min && (value < spec.min || value > spec.max)) s.about += L"  \x00B7  out of range", s.dim = true;
            break;
        }
        case TriggerVariable::Kind::Number: s.tag = trigVariableText(v); break;
        case TriggerVariable::Kind::Flag: s.tag = L"flag"; break;
        case TriggerVariable::Kind::PerPlayer: s.tag = L"player array"; break;
        case TriggerVariable::Kind::Timer: s.tag = L"timer", s.about = tr(L"seconds left"); break;
        case TriggerVariable::Kind::Array:
            s.tag = tr(L"list of ") + std::to_wstring(v.size);
            s.about.clear();
            s.insert = n + L"[0]", s.selectFrom = int(n.size()) + 1, s.selectLen = 1;
            break;
        default: break;
        }
        if (!node->comment.empty()) {
            std::wstring note = widen(node->comment);  // (its lines on one)
            std::replace(note.begin(), note.end(), L'\n', L' ');
            s.about = note + (s.about.empty() ? L"" : L"  \x00B7  " + s.about);
        }
        vars.push_back(s);
    }
    if (!vars.empty()) {
        rows.push_back({ValueSuggestion::Kind::Heading, spec.constantOnly ? L"Constants" : L"Variables"});
        rows.insert(rows.end(), vars.begin(), vars.end());
    }
    if (spec.ownValue) {  // the own values, by what is typed (their names can have spaces)
        auto lower = [](std::wstring s) { return std::transform(s.begin(), s.end(), s.begin(), ::towlower), s; };
        const std::wstring typed = lower(text);
        bool heading = false;
        for (const TriggerDef* d : TriggerDef::ownBlocks()) {
            const std::wstring name = widen(d->title);
            if (!d->value || (lower(name).rfind(typed, 0) != 0 && !typed.empty() && typed != lower(widen(spec.initial)))) continue;
            if (!std::exchange(heading, true)) rows.push_back({ValueSuggestion::Kind::Heading, tr(L"My blocks")});
            ValueSuggestion s;
            s.name = name, s.tag = tr(L"value"), s.about = widen(d->docs.substr(0, d->docs.find('\n'))), s.block = d->id;
            rows.push_back(s);
        }
    }
    if (rows.empty()) rows.push_back({ValueSuggestion::Kind::Note, L"", L"", word.empty() ? L"No variables" : L"No match"});
    return rows;
}

// The sound files a trigger can play: the map's (its files, then the game sounds it names), then the game's (a mod's
// map: the mod's too). One list for the Sound picker and the sound suggestions. `map`: the file is in the map.
struct TrigSoundFile {
    std::string path;
    bool map = false;
};
inline std::vector<TrigSoundFile> trigSoundFiles() {
    std::vector<TrigSoundFile> out;
    std::set<std::string> seen;  // (lower case: the game finds its files without case)
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), ::tolower);
        return s;
    };
    const Editor* ed = appState().ed.get();
    for (const auto& s : mapSounds())
        if (seen.insert(lower(s)).second) out.push_back({s, ed && ed->archiveFile(s)});
    for (const auto& s : gameSounds())
        if (seen.insert(lower(s)).second) out.push_back({s, false});
    return out;
}

// Where a sound file name is typed in epScript: in the sound argument of PlayWAV, PlayWAVAll or Transmission. `from`
// and `to` are the part that a sound replaces (in quotes: the text between them), `typed` the name typed up to the caret.
struct ValuePopSoundArg {
    bool in = false, quoted = false;
    size_t from = 0, to = 0;
    std::wstring typed;
    bool operator==(const ValuePopSoundArg&) const = default;
};
inline bool valuePopPathChar(wchar_t c) { return iswalnum(c) || c == L'_' || c == L'.' || c == L'\\' || c == L'/' || c == L'-'; }
inline ValuePopSoundArg valuePopSoundArg(const std::wstring& t, size_t caret) {
    caret = std::min(caret, t.size());
    struct Call {
        std::wstring name;
        int arg = 0;
        size_t argStart = 0;
    };
    std::vector<Call> calls;
    std::wstring word;  // the name before a "("
    bool inStr = false, lineComment = false, blockComment = false;
    wchar_t quote = 0;
    size_t strStart = 0;
    for (size_t i = 0; i < caret; ++i) {
        const wchar_t c = t[i], next = i + 1 < t.size() ? t[i + 1] : 0;
        if (lineComment) {
            lineComment = c != L'\n';
            continue;
        }
        if (blockComment) {
            if (c == L'*' && next == L'/') blockComment = false, ++i;
            continue;
        }
        if (inStr) {
            if (c == L'\\') ++i;
            else if (c == quote || c == L'\n') inStr = false, word.clear();
            continue;
        }
        if (c == L'/' && next == L'/') lineComment = true, ++i;
        else if (c == L'/' && next == L'*') blockComment = true, ++i;
        else if (c == L'"' || c == L'\'') inStr = true, quote = c, strStart = i;
        else if (iswalnum(c) || c == L'_') {
            if (i == 0 || !(iswalnum(t[i - 1]) || t[i - 1] == L'_')) word.clear();
            word += c;
        } else if (c == L'(') calls.push_back({word, 0, i + 1}), word.clear();
        else if (c == L')') {
            if (!calls.empty()) calls.pop_back();
            word.clear();
        } else if (c == L',') {
            if (!calls.empty()) ++calls.back().arg, calls.back().argStart = i + 1;
            word.clear();
        } else if (!iswspace(c)) word.clear();
    }
    ValuePopSoundArg a;
    if (calls.empty() || lineComment || blockComment) return a;
    const Call& call = calls.back();
    if (!(((call.name == L"PlayWAV" || call.name == L"PlayWAVAll") && call.arg == 0) || (call.name == L"Transmission" && call.arg == 2))) return a;
    if (inStr) {
        a.quoted = true, a.from = strStart + 1, a.to = caret;
        while (a.to < t.size() && t[a.to] != quote && t[a.to] != L'\n') a.to += t[a.to] == L'\\' ? 2 : 1;
        a.to = std::min(a.to, t.size());
        for (size_t i = a.from; i < caret; ++i) {  // (as the game reads it: "\\" is one backslash)
            if (t[i] == L'\\' && i + 1 < caret) ++i;
            a.typed += t[i];
        }
    } else {
        a.from = call.argStart;
        while (a.from < caret && iswspace(t[a.from])) ++a.from;
        for (size_t i = a.from; i < caret; ++i)
            if (!valuePopPathChar(t[i])) return a;
        a.to = caret;
        while (a.to < t.size() && valuePopPathChar(t[a.to])) ++a.to;
        if (a.to < t.size() && (t[a.to] == L'"' || t[a.to] == L'\'')) return a;  // (the caret before a string: not a name of its own)
        a.typed = t.substr(a.from, caret - a.from);
    }
    a.in = true;
    return a;
}

// A sound's path as an epScript string: "\\" for each backslash (in quotes when `addQuotes`).
inline std::wstring valuePopSoundText(const std::wstring& path, bool addQuotes) {
    std::wstring s;
    for (wchar_t c : path) s += c == L'\\' ? std::wstring(L"\\\\") : std::wstring(1, c);
    return addQuotes ? L"\"" + s + L"\"" : s;
}

// The sound files that hold the typed text (in any part of the path, with no case); each one's text to put in: in
// epScript a string ("sound\\misc\\buzz.wav", in quotes when `addQuotes`), else the path as it is.
inline std::vector<ValueSuggestion> valuePopSoundSuggestions(const std::wstring& typed, bool epScript, bool addQuotes) {
    constexpr size_t kMost = 200;  // (more rows tell nothing: the user types more of the name)
    std::wstring key = typed;
    for (auto& c : key) c = c == L'/' ? L'\\' : wchar_t(towlower(c));
    std::vector<ValueSuggestion> mine, game;
    size_t more = 0;
    for (const auto& f : trigSoundFiles()) {
        const std::wstring path = widen(f.path);
        std::wstring low = path;
        for (auto& c : low) c = wchar_t(towlower(c));
        if (low.find(key) == std::wstring::npos) continue;
        auto& to = f.map ? mine : game;
        if (to.size() >= kMost) {
            ++more;
            continue;
        }
        ValueSuggestion s;
        s.name = path;
        s.insert = epScript ? valuePopSoundText(path, addQuotes) : path;
        to.push_back(s);
    }
    std::vector<ValueSuggestion> rows;
    if (!mine.empty()) rows.push_back({ValueSuggestion::Kind::Heading, L"Map sounds"}), rows.insert(rows.end(), mine.begin(), mine.end());
    if (!game.empty()) rows.push_back({ValueSuggestion::Kind::Heading, L"Game sounds"}), rows.insert(rows.end(), game.begin(), game.end());
    if (more) {
        wchar_t b[96];
        std::swprintf(b, 96, tr(L"%zu more sound files. Type more of the name."), more);
        rows.push_back({ValueSuggestion::Kind::Note, L"", L"", b});
    }
    if (rows.empty()) rows.push_back({ValueSuggestion::Kind::Note, L"", L"", L"No sound file has this name"});
    return rows;
}

// What fits in a text (Insert value): the loop's values, the variables, a player's name, a text of the game, the
// values from the game and a calculation. The values: "\x01tbl" a text of the game, "\x01v:<id>" a value from the game,
// "\x01calc" a calculation, else the expression.
inline std::vector<ListPickItem> valuePopInsertItems(const ValuePopSpec& spec) {
    std::vector<ListPickItem> items;
    if (spec.inRepeat) items.push_back({L"counter", L"This loop", "counter"});
    for (const auto& [name, node] : trigVariables()) {
        const auto k = node->variable.kind;
        if (k == TriggerVariable::Kind::Unit || k == TriggerVariable::Kind::Menu || k == TriggerVariable::Kind::Card || k == TriggerVariable::Kind::Effect || k == TriggerVariable::Kind::Code || k == TriggerVariable::Kind::Drawing || node->variable.holds == "Switch" || node->variable.holds.rfind("Property:", 0) == 0) continue;
        if (k == TriggerVariable::Kind::Timer) {  // its three values (the last one is a value from the game)
            items.push_back({widen(name) + tr(L": seconds left"), L"Timers", name});
            items.push_back({widen(name) + tr(L": minutes and seconds left"), L"Timers", name + ":m"});
            items.push_back({widen(name) + tr(L": seconds passed"), L"Timers", "\x01timer:" + name});
            continue;
        }
        const std::string v = k == TriggerVariable::Kind::PerPlayer ? name + "[current player]"
                              : k == TriggerVariable::Kind::Array   ? name + "[0]"
                              : k == TriggerVariable::Kind::Text    ? name + ":s"
                                                                     : name;
        items.push_back({widen(k == TriggerVariable::Kind::Text ? name : v), k == TriggerVariable::Kind::Text ? L"Texts" : L"Variables", v});
    }
    items.push_back({L"the current player's name", L"Players", "name(current player):s"});
    if (spec.inPlayerLoop) items.push_back({L"current player", L"Players", "current player"});
    items.push_back({L"A text of the game\x2026", L"Texts", "\x01" "tbl"});
    const std::vector<const TriggerDef*> listed = TriggerDef::listed();
    for (const auto& cat : TriggerDef::listedCategories(2))
        for (const TriggerDef* d : listed)
            if (d->value && d->category == cat) items.push_back({widen(d->title), widen(cat), "\x01v:" + d->id});
    items.push_back({L"A calculation\x2026", L"Calculations", "\x01" "calc"});
    return items;
}

// The values from the game, for a picker: "title   -> its sentence", by category.
inline std::vector<ListPickItem> valueBlockPickItems() {
    std::vector<ListPickItem> items;
    const std::vector<const TriggerDef*> listed = TriggerDef::listed();
    for (const auto& cat : TriggerDef::listedCategories(2))
        for (const TriggerDef* def : listed)
            if (const TriggerDef& d = *def; d.value && d.category == cat) {
                std::wstring sentence;
                const std::string text = trigSentence(d.sentence);
                for (size_t i = 0; i < text.size();) {
                    if (text[i] == '{') {
                        const size_t end = text.find('}', i);
                        const int pi = d.param(text.substr(i + 1, end - i - 1));
                        sentence += L"(" + (pi >= 0 ? trigTypeNote(d.params[size_t(pi)]) : L"?") + L")";
                        i = end + 1;
                        continue;
                    }
                    const size_t next = std::min(text.find('{', i), text.size());
                    sentence += widen(text.substr(i, next - i));
                    i = next;
                }
                items.push_back({tr(widen(d.title)) + L"   \x2192 " + sentence, widen(cat), d.id});
            }
    return items;
}

// A part of a value from the game in its words: where it is, and which of the value's values it is.
struct RichSeg {
    long from = 0, len = 0;
    int param = -1;
    bool block = false;  // a value from the game in it (its menu: another value, or a number)
};
// The type of a value with the project's variables (a value put in a typed variable has the variable's: TRG-226).
inline std::string trigPlainType(const TriggerDef& d, const TriggerCall& c, int p) {
    if (d.params[size_t(p)].type != "Number" || d.category != "Variables") return triggerParamType(d, c.args, p);
    const auto vars = trigVariables();
    return triggerCallType(d, c, p, vars);
}
// A value block as words: "kills of Zerg Zergling by Player 1"; `segs`: where its values are in them.
inline std::wstring trigPlainSentence(const TriggerCall& c, std::vector<RichSeg>* segs = nullptr) {
    const TriggerDef* d = TriggerDef::find(c.def);
    if (!d) return widen(c.def);
    std::wstring out;
    const std::string s = d->param("timer") < 0 ? trigSentence(d->sentence) : trigShownSentence(*d, c);
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '{') {
            const size_t end = s.find('}', i);
            const int p = end == std::string::npos ? -1 : d->param(s.substr(i + 1, end - i - 1));
            if (p >= 0) {
                const long at = long(out.size());
                const bool block = p < int(c.argBlocks.size()) && !c.argBlocks[size_t(p)].empty();
                if (block) out += L"(" + trigPlainSentence(c.argBlocks[size_t(p)][0]) + L")";
                else if (d->params[size_t(p)].type == "ButtonIndex") out += trigButtonIndexText(*d, c, p < int(c.args.size()) ? c.args[size_t(p)] : "", nullptr);
                else if (d->params[size_t(p)].type == "GameString") out += trigGameStringText(p < int(c.args.size()) ? c.args[size_t(p)] : "");
                else out += trigValueText(trigPlainType(*d, c, p), p < int(c.args.size()) ? c.args[size_t(p)] : "");
                if (segs) segs->push_back({at, long(out.size()) - at, p, block});
                i = end + 1;
                continue;
            }
        }
        const size_t next = std::min(s.find('{', i + 1), s.size());
        out += widen(s.substr(i, next - i));
        i = next;
    }
    return out;
}

// --- The pop-out as core views -------------------------------------------------------------------------------------

// The layout is the Windows pop-out's (showValuePopup), in pixels at 100 %.
namespace valuePopLayout {
constexpr int kPad = 12, kTitleH = 26, kHelpH = 36, kHintH = 22, kBoxH = 28, kButtonW = 96, kSideButtonW = 150;
constexpr int kRowH = 26, kTwoLineRowH = 44, kListRowH = 28, kListMaxH = 220;
constexpr int kToolsH = 24;  // the game text editor's tool row (core/views_game_text.inc: one row at this width)
constexpr int kPreviewH = 22;  // the .dat value's line ("Marine   40  ->  45")
inline int width(const ValuePopSpec& spec, bool number) {
    return spec.insertValues || spec.colorsOnly ? 680 : number ? (spec.wantsMap && spec.wantsGame ? 580 : 460) : 520;
}
}  // namespace valuePopLayout

// The pop-out's text box: the pop-out sees a key first (the sound suggestions take Up, Down, Enter and Tab from a
// box of several lines), and after a key or a click, where the caret is.
class ValuePopField final : public stardraft::kit::TextField {
public:
    std::function<bool(const draw::KeyEvent&)> beforeKey;
    std::function<void()> afterInput;
    bool key(const draw::KeyEvent& e) override {
        if (beforeKey && beforeKey(e)) return true;
        const bool used = TextField::key(e);
        if (afterInput) afterInput();
        return used;
    }
    bool mouse(const draw::MouseEvent& e) override {
        const bool used = TextField::mouse(e);
        if (afterInput && e.kind != draw::MouseKind::Move) afterInput();
        return used;
    }
};

// The values of a text (GameTextView with values): Insert value, a click on a value, whose color a player's color is.
struct TextValueEdit {
    GameTextView& text;
    std::vector<TriggerCall>& values;  // the text's values from the game ({#n})
    const ValuePopSpec& loops;         // what the text sits in (inRepeat, inPlayerLoop)
    // A list picker and a value pop-out under `box` (the text's owner's coordinates); "" or false: closed.
    std::function<std::string(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, draw::Rect box)> pick;
    std::function<bool(const ValuePopSpec& spec, draw::Rect box, std::string& out)> nested;
    std::function<std::vector<ListPickItem>()> gameTexts;

    // A chip's words: a value from the game in its words, the others as the trigger pane shows them.
    std::wstring partLabel(const TriggerTextPart& part) {
        if (part.kind == TriggerTextPart::Kind::Expression) return textChipLabel(part.text, part.format);
        if (part.kind == TriggerTextPart::Kind::GameValue && part.value >= 0 && part.value < int(values.size()))
            return trigPlainSentence(values[size_t(part.value)]) + textFormatSuffix(part.format);
        return {};
    }
    // Insert value: a value at the caret, as a chip.
    void insertValue(draw::Rect box) {
        std::vector<ListPickItem> items = valuePopInsertItems(loops);
        std::vector<ListPickItem> texts = gameTexts ? gameTexts() : std::vector<ListPickItem>{};
        if (texts.empty()) std::erase_if(items, [](const ListPickItem& it) { return it.value == "\x01" "tbl"; });
        std::string picked = pick(tr(L"Insert value"), std::move(items), "", box);
        std::string token;
        std::wstring label;
        if (picked.empty()) return;
        if (picked == "\x01" "calc") {  // typed, with the variables offered as it is typed
            ValuePopSpec spec;
            spec.type = "Number", spec.title = L"A calculation   for example gold * 2 + 1";
            spec.inRepeat = loops.inRepeat, spec.inPlayerLoop = loops.inPlayerLoop;
            std::string out;
            if (!nested(spec, box, out) || out.empty()) return;
            token = "{" + out + "}", label = widen(out);
        } else if (picked == "\x01" "tbl") {  // a text of the game (stat_txt.tbl), as the Strings tab lists them
            const std::string n = pick(tr(L"Search: a text of the game"), std::move(texts), "", box);
            if (!trigIsNumberText(n) || std::atoi(n.c_str()) <= 0) return;
            token = "{tbl(" + n + "):s}", label = textChipLabel("tbl(" + n + ")", "s");
        } else if (picked.rfind("\x01v:", 0) == 0) {  // a value from the game
            const TriggerDef* d = TriggerDef::find(picked.substr(3));
            if (!d || !d->value) return;
            values.push_back(trigNewCall(*d));
            token = "{#" + std::to_string(values.size()) + "}", label = trigPlainSentence(values.back());
        } else if (picked.rfind("\x01timer:", 0) == 0) {  // a timer's seconds passed
            TriggerCall c = TriggerCall::make(*TriggerDef::find("val.timer"));
            c.args = {"passed", picked.substr(7), "CurrentPlayer"};
            values.push_back(std::move(c));
            token = "{#" + std::to_string(values.size()) + "}", label = trigPlainSentence(values.back());
        } else {
            if (std::string list, index; textListValue(picked, list, index)) {  // (which item)
                if (!askItem(list, index, box)) return;
                picked = list + "[" + index + "]";
            }
            const auto parts = triggerTextParts("{" + picked + "}");
            token = "{" + picked + "}", label = parts.empty() ? widen(picked) : textChipLabel(parts[0].text, parts[0].format);
        }
        text.insertValue(label, token);
    }
    // Which item of a list the text shows, under `box`.
    bool askItem(const std::string& list, std::string& index, draw::Rect box) {
        return askListItem(list, index, loops,
                           [&](const std::wstring& title, std::vector<ListPickItem> items, const std::string& now, std::string& to) { return to = pick(title, std::move(items), now, box), !to.empty(); },
                           [&](const ValuePopSpec& spec, std::string& to) { return nested(spec, box, to); });
    }
    // A click on a chip: a code can only go; a value its menu (its value, how it shows, Remove).
    void chipClicked(size_t index, const std::string& token, draw::Rect box) {
        const auto parts = triggerTextParts(token);
        if (parts.empty() || parts[0].kind == TriggerTextPart::Kind::Words) {
            if (pick(tr(L"Code"), {{L"Remove", L"", "remove"}}, "", box) == "remove") text.removeValue(index);
            return;
        }
        TriggerTextPart part = parts[0];
        const bool game = part.kind == TriggerTextPart::Kind::GameValue;
        std::vector<ListPickItem> items{{game ? L"Another value from the game\x2026" : L"Change value\x2026", L"", "value"}};
        std::string list, which;
        if (!game && textListValue(part.text, list, which)) items.insert(items.begin(), textItemRow(list));
        for (const auto& [code, name] : triggerTextFormats())
            if (code != "c" && (code != "m" || (!game && triggerTimerAlone(part.text, trigVariables())))) items.push_back({tr(L"Show as ") + widen(name), tr(L"Show as"), "f:" + code});  // (a player's color: the color row)
        items.push_back({L"Remove", L"", "remove"});
        const std::string choice = pick(tr(L"Value"), std::move(items), "f:" + part.format, box);
        if (choice == "remove") return text.removeValue(index);
        if (choice.rfind("f:", 0) == 0) part.format = choice.substr(2);
        else if (choice == "item") {
            if (!askItem(list, which, box)) return;
            part.text = list + "[" + which + "]";
        }
        else if (choice == "value" && game) {
            if (part.value < 0 || part.value >= int(values.size())) return;
            const std::string id = pick(tr(L"Search values from game"), valueBlockPickItems(), values[size_t(part.value)].def, box);
            const TriggerDef* nd = id.empty() ? nullptr : TriggerDef::find(id);
            if (!nd || !nd->value) return;
            values[size_t(part.value)] = trigNewCall(*nd);
        } else if (choice == "value") {
            ValuePopSpec spec;
            spec.type = "Number", spec.title = L"A value in the text", spec.initial = part.text;
            spec.inRepeat = loops.inRepeat, spec.inPlayerLoop = loops.inPlayerLoop;
            std::string out;
            if (!nested(spec, box, out) || out.empty()) return;
            part.text = out;
            if (part.format == "m" && !triggerTimerAlone(part.text, trigVariables())) part.format.clear();  // (only a timer has it)
        } else {
            return;
        }
        text.replaceValue(index, partLabel(part), triggerTextJoin({part}));
    }
    // The player's color swatch: whose color.
    bool pickPlayer(unsigned char& code) {
        std::vector<ListPickItem> items{{L"the current player", L"", "current player"}};
        for (int p = 1; p <= 8; ++p) items.push_back(playerRow(p - 1, "P" + std::to_string(p)));
        const draw::Rect caret = text.caretBox();
        const draw::Rect f = text.frame();
        const std::string picked = pick(tr(L"Whose color"), std::move(items), "", {f.left + caret.left, f.top + caret.top, f.left + caret.right, f.top + caret.bottom});
        code = gameTextPlayerCode(picked);
        return code != 0;
    }
};

class ValuePopView final : public draw::View {
public:
    explicit ValuePopView(const ValuePopSpec& spec) : spec_(spec), number_(valuePopIsNumber(spec)), rich_(spec.insertValues || spec.colorsOnly) {
        using namespace valuePopLayout;
        if (rich_) {
            GameTextSpec gs;
            gs.palette = spec.lobbyColors ? TextPalette::Scenario : TextPalette::Game, gs.multiline = true, gs.align = true;
            gs.values = spec.insertValues;  // (a plain string with colors: its braces are words)
            text_ = std::make_unique<GameTextView>(gs);
            text_->setColors(draw::rgb(184, 184, 232), draw::rgb(0x11, 0x11, 0x11));
            if (gs.values) {
                if (gTE.textValuesFor) values_ = *gTE.textValuesFor;
                text_->chipLabel = [this](const TriggerTextPart& part) { return valueEdit().partLabel(part); };
                text_->onValueClick = [this](size_t index, const std::string& token, draw::Rect box) { valueEdit().chipClicked(index, token, box); };
                text_->pickPlayerColor = [this](unsigned char& code) { return valueEdit().pickPlayer(code); };
            }
            text_->setBytes(spec.initial);
            text_->onChange = [this] { refresh(); };
            add(*text_, {0, 0, 0, 0});
        } else {
            field_.setMultiline(spec.code || spec.lines);
            if (spec.code) field_.setFont({draw::Face::Mono, 0});
            field_.setText(widen(spec.initial));
            if (spec.problem && spec.code && spec.inserts.empty()) field_.model().setCaret(0);
            else if (!spec.inserts.empty() && spec.initial.find_first_not_of("-0123456789.") != std::string::npos) field_.model().setCaret(field_.text().size());  // (a value goes in after the text)
            else if (spec.lines) field_.model().setCaret(field_.text().size());  // (Enter makes a line: it must not replace the text)
            else field_.model().selectAll();
            field_.onChange = [this] { refresh(); };
            if (!spec.code && !spec.lines) field_.onEnter = [this] { accept(); };
            field_.onEscape = [this] { finish(false); };
            field_.beforeKey = [this](const draw::KeyEvent& e) { return soundKey(e); };
            field_.afterInput = [this] {
                if (sounds_) refreshSounds(false);
            };
            add(field_, {0, 0, 0, 0});
        }
        if (spec.timerUnit) {
            seconds_ = std::make_unique<stardraft::kit::RadioButton>(tr(L"seconds"), units_, !spec.timerFrames);
            frames_ = std::make_unique<stardraft::kit::RadioButton>(tr(L"frames"), units_, spec.timerFrames);
            units_.onChange = [this](stardraft::kit::RadioButton& b) {
                spec_.timerFrames = &b == frames_.get();
                refresh();
            };
            add(*seconds_, {0, 0, 0, 0});
            add(*frames_, {0, 0, 0, 0});
        }
        ok_.setText(tr(L"OK")), ok_.setTone(stardraft::kit::Tone::Primary), ok_.onClick = [this] { accept(); };
        cancel_.setText(tr(L"Cancel")), cancel_.onClick = [this] { finish(false); };
        add(ok_, {0, 0, 0, 0});
        add(cancel_, {0, 0, 0, 0});
        if (spec.wantsGame && number_) {
            game_.setText(tr(L"From the game\x2026"));
            game_.onClick = [this] {
                *spec_.wantsGame = true;
                finish(false);
            };
            add(game_, {0, 0, 0, 0});
        }
        if (spec.wantsMap && number_) {
            map_.setText(tr(L"Select on map\x2026"));
            map_.onClick = [this] {
                *spec_.wantsMap = true;
                finish(false);
            };
            add(map_, {0, 0, 0, 0});
        }
        if (spec.insertValues) {
            insert_.setText(tr(L"Insert value"));  // (and a chevron, paintOver: not every font has the Windows label's U+25BE)
            insert_.onClick = [this] { valueEdit().insertValue(insert_.frame()); };
            add(insert_, {0, 0, 0, 0});
        } else if (!spec.inserts.empty()) {
            insert_.setText(tr(L"Insert value"));
            insert_.onClick = [this] {
                const std::string picked = pick(tr(L"Insert value"), spec_.inserts, "", insert_.frame());
                if (!picked.empty()) field_.model().insert(widen(picked)), field_.invalidate(), refresh();
                field_.focus();
            };
            add(insert_, {0, 0, 0, 0});
        }
        // The list is as tall as what it can hold (headings, the variables, the loop's values), up to a limit.
        // epScript and a sound's path: the sound files (in epScript, when the caret is in a sound's name).
        sounds_ = !rich_ && ((spec.code && !spec.problem) || spec.type == "Sound");
        if (sounds_) {  // the searchable list of the sound files (as the Briefing's sound picker)
            soundList_.setText(tr(L"Sound files\x2026"));
            soundList_.onClick = [this] { pickSoundFile(); };
            add(soundList_, {0, 0, 0, 0});
        }
        if ((number_ && (!spec.constantOnly || spec.constantsNamed)) || sounds_) {
            int rows = 2 + int(spec.inRepeat) + int(spec.inPlayerLoop || spec.listItem);
            for (const auto& [name, node] : trigVariables()) rows += node->variable.kind != TriggerVariable::Kind::Unit;
            listH_ = sounds_ ? scale(kListMaxH) : std::clamp(rows * scale(kListRowH), scale(kListRowH), scale(kListMaxH));
            bar_.onScroll = [this](int pos) {
                top_ = pos;
                invalidate();
            };
            add(bar_, {0, 0, 0, 0});
        }
        refresh();
    }

    // The window's outer size (its border is the host's).
    draw::Point outerSize() const {
        using namespace valuePopLayout;
        const int boxRows = spec_.code ? spec_.rows : spec_.lines ? 5 : 1;
        int h = scale(kPad) + scale(kTitleH) + (spec_.help.empty() ? 0 : scale(kHelpH));
        if (rich_) h += scale(kBoxH) * 6 + scale(4) + scale(kToolsH) + scale(6);
        else h += scale(kBoxH) * boxRows + scale(6) + scale(kHintH);
        if (listH_) h += scale(4) + listH_;
        if (spec_.previewEntry >= 0) h += scale(kPad) + scale(kPreviewH);
        h += scale(kPad) + scale(stardraft::kit::kButtonH) + scale(kPad) + 2;
        return {scale(valuePopLayout::width(spec_, number_)), h};
    }
    // Where the window is (a point in the program's window; the pickers it opens go below their place in it).
    void setPlace(draw::Point at) { place_ = at; }

    bool accepted() const { return accepted_; }
    bool done() const { return done_; }
    const std::string& result() const { return result_; }
    // The value from the game's values of a text with values, as the pop-out left them.
    const std::vector<TriggerCall>& values() const { return values_; }
    // Tab (+1) or Shift+Tab (-1) applied the value and asks for the next one; 0 none.
    int advance() const { return advance_; }
    // The view with the keyboard when the window opens.
    draw::View& focusView() { return rich_ ? static_cast<draw::View&>(text_->preview()) : field_; }
    // The text box (the self-tests type into it); the game text editor of a text with colors or values.
    ValuePopField& field() { return field_; }
    GameTextView* textView() { return text_.get(); }
    // Runs when the pop-out closes itself (OK, Cancel, Esc, From the game): the host closes its window.
    std::function<void()> onDone;
    // The texts of the game for "A text of the game..." (the Strings tab's entries); empty: the item is left out.
    std::function<std::vector<ListPickItem>()> gameTexts;

    // OK: the value, when it can be used as it is.
    void accept() {
        if (number_ && spec_.ownValue)  // (an own value's name, typed)
            for (const ValueSuggestion& r : rows_)
                if (!r.block.empty() && sameName(r.name, field_.text())) return takeOwn(r.block);
        if (!check()) return invalidate();
        if (rich_) {
            result_ = text_->bytes();
            if (spec_.insertValues) gTE.textValuesOut = values_;
        } else {
            result_ = narrow(field_.text());
            if (spec_.code || spec_.lines) std::erase(result_, '\r');  // the lines as \n
            if (spec_.lines) result_.erase(result_.find_last_not_of(" \n") + 1);  // (no empty lines at the end; only those: no text)
        }
        if (spec_.timerUnit) *spec_.timerUnit = spec_.timerFrames;
        accepted_ = true;
        finish(true);
    }
    static bool sameName(const std::wstring& a, const std::wstring& b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) { return towlower(x) == towlower(y); });
    }
    void takeOwn(const std::string& id) {
        *spec_.ownValue = id;
        finish(false);
    }
    void finish(bool ok) {
        if (done_) return;
        done_ = true, accepted_ = ok && accepted_;
        if (onDone) onDone();
    }

    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (e.key == draw::Key::Escape) return finish(false), true;
        if (e.key == draw::Key::Tab && !rich_ && !spec_.code) {  // Tab applies and asks for the next value (Shift+Tab: the one before)
            accept();
            if (accepted_) advance_ = (e.mods & draw::kShift) ? -1 : 1;
            return true;
        }
        if (e.key == draw::Key::Enter && !rich_ && !spec_.code && !spec_.lines) return accept(), true;
        if (listH_ && (e.key == draw::Key::Down || e.key == draw::Key::Up)) {  // the suggestions: the next row to put in
            const int step = e.key == draw::Key::Down ? 1 : -1;
            for (int i = sel_ + step; i >= 0 && i < int(rows_.size()); i += step)
                if (rows_[size_t(i)].kind == ValueSuggestion::Kind::Item) return select(i), true;
            return true;
        }
        return false;
    }

    void resized() override { layout(); }

    void paint(draw::Canvas& c) override {
        using namespace valuePopLayout;
        c.fill({0, 0, width(), height()}, kBg);
        if (spec_.insertValues) insert_.setEnabled(!text_->isRaw());  // Insert value makes a chip: Preview only
        // The title and the help under it
        c.text(titleRect_, spec_.title, kText, draw::kMiddle | draw::kEllipsis);
        if (!spec_.help.empty())
            c.text({titleRect_.left, titleRect_.bottom, titleRect_.right, titleRect_.bottom + scale(kHelpH)}, spec_.help, kDim, draw::kWrap | draw::kEllipsis);
        // The box's line (the kit field draws its own; the game text editor too)
        if (!rich_) c.text(hintRect_, hint_, hintBad_ ? kBad : kGood, draw::kMiddle | draw::kEllipsis);
        if (listH_) paintList(c);
        if (spec_.previewEntry >= 0) paintPreview(c);
    }

    void paintOver(draw::Canvas& c) override {
        if (!spec_.insertValues && spec_.inserts.empty()) return;
        const draw::Rect b = insert_.frame();
        const int is = scale(12), x = b.right - scale(10) - is, y = (b.top + b.bottom - is) / 2;
        c.icon({x, y, x + is, y + is}, int(UiIcon::ChevronDown), text_ && text_->isRaw() ? kDim : kText, is);
    }

    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        if (!listH_ || !list_.contains(e.pt)) return false;
        if (e.kind == MouseKind::Wheel) return scrollTo(top_ - int(draw::wheelDistance(e, float(scale(kListWheelStep))))), true;
        const int i = rowAt(e.pt);
        if (e.kind == MouseKind::Down && e.button == 0) {
            if (i >= 0 && rows_[size_t(i)].kind == ValueSuggestion::Kind::Item) select(i);
            return true;
        }
        if (e.kind == MouseKind::DoubleClick && e.button == 0) {  // a double click puts it in
            if (i >= 0 && rows_[size_t(i)].kind == ValueSuggestion::Kind::Item) select(i), putIn();
            return true;
        }
        return e.kind != MouseKind::Move;
    }

    // The suggestion row `i` is put in at the caret, in place of the word there (the self-tests).
    void putIn(int i) {
        select(i);
        putIn();
    }
    const std::vector<ValueSuggestion>& suggestions() const { return rows_; }
    const std::wstring& hint() const { return hint_; }

private:
    static constexpr int kListWheelStep = 3 * valuePopLayout::kRowH;  // (3 rows a notch, as the list box)

    void layout() {
        using namespace valuePopLayout;
        const int w = width(), pad = scale(kPad), eh = scale(kBoxH), bw = scale(kButtonW), bh = scale(stardraft::kit::kButtonH);
        int y = pad;
        titleRect_ = {pad, y, w - pad, y + scale(kTitleH)};
        y += scale(kTitleH) + (spec_.help.empty() ? 0 : scale(kHelpH));
        if (rich_) {
            const int th = eh * 6 + scale(4) + scale(kToolsH);
            text_->setFrame({pad, y, w - pad, y + th});
            y += th + scale(6);
        } else {
            const int rows = spec_.code ? spec_.rows : spec_.lines ? 5 : 1;
            const int unitW = spec_.timerUnit ? scale(96) : 0;  // (each of the two buttons, at the right of the box)
            field_.setFrame({pad, y, w - pad - 2 - 2 * unitW, y + eh * rows});
            if (spec_.timerUnit) {
                seconds_->setFrame({w - pad - 2 * unitW + scale(8), y, w - pad - unitW, y + eh});
                frames_->setFrame({w - pad - unitW + scale(8), y, w - pad, y + eh});
            }
            y += eh * rows + scale(6);
            hintRect_ = {pad, y, w - pad, y + scale(kHintH)};
            y += scale(kHintH);
        }
        if (listH_) {
            y += scale(4);
            list_ = {pad, y, w - pad - 2, y + listH_};
            y += listH_;
            syncBar();
        }
        if (spec_.previewEntry >= 0) y += pad, previewRect_ = {pad, y, w - pad - 2, y + scale(kPreviewH)}, y += scale(kPreviewH);
        y += pad;
        ok_.setFrame({w - pad - 2 * bw - scale(8) - 2, y, w - pad - bw - scale(8) - 2, y + bh});
        cancel_.setFrame({w - pad - bw - 2, y, w - pad - 2, y + bh});
        game_.setFrame({pad, y, pad + scale(kSideButtonW), y + bh});
        const int mapLeft = spec_.wantsGame ? pad + scale(kSideButtonW) + scale(8) : pad;
        map_.setFrame({mapLeft, y, mapLeft + scale(kSideButtonW), y + bh});
        insert_.setFrame({pad, y, pad + scale(kSideButtonW), y + bh});
        soundList_.setFrame({pad, y, pad + scale(kSideButtonW), y + bh});
    }

    bool check() {
        const std::string text = rich_ ? std::string() : narrow(field_.text());
        const bool ok = rich_ ? true : valuePopHint(spec_, number_, text, hint_, hintBad_);
        if (rich_) hint_.clear(), hintBad_ = false;
        return ok;
    }
    void refresh() {
        check();
        if (sounds_) refreshSounds(true);
        else if (listH_) {
            rows_ = valuePopSuggestions(spec_, field_.text(), field_.model().selectionStart());  // (as the Windows list: the selection's start)
            sel_ = -1, top_ = 0;
            syncBar();
        }
        invalidate();
    }
    // The sound files for the text at the caret; only when what was typed or where changed (`always`: the text changed).
    void refreshSounds(bool always) {
        const std::wstring& text = field_.text();
        ValuePopSoundArg a;
        if (spec_.code) a = valuePopSoundArg(text, field_.model().caret());
        else a.in = true, a.from = 0, a.to = text.size(), a.typed = text;
        if (!always && a == soundArg_ && !rows_.empty()) return;
        soundArg_ = a;
        if (a.in) rows_ = valuePopSoundSuggestions(a.typed, spec_.code, spec_.code && !a.quoted);
        else rows_ = {{ValueSuggestion::Kind::Note, L"", L"", L"Sound files show here when you type the sound of PlayWAV or Transmission"}};
        sel_ = -1, top_ = 0;
        syncBar();
        invalidate();
    }
    bool soundItems() const {
        return sounds_ && std::any_of(rows_.begin(), rows_.end(), [](const ValueSuggestion& r) { return r.kind == ValueSuggestion::Kind::Item; });
    }
    // Down selects a sound file, Up the one before (with none selected, Up moves the caret); Enter puts in the selected
    // one, Tab the selected one or else the first. With Shift, Ctrl or Alt the keys are the text box's.
    bool soundKey(const draw::KeyEvent& e) {
        if (!e.down || !soundItems() || (e.mods & (draw::kCtrl | draw::kAlt | draw::kShift))) return false;
        if (e.key == draw::Key::Up && sel_ < 0) return false;
        if (e.key == draw::Key::Down || e.key == draw::Key::Up) {
            const int step = e.key == draw::Key::Down ? 1 : -1;
            for (int i = sel_ + step; i >= 0 && i < int(rows_.size()); i += step)
                if (rows_[size_t(i)].kind == ValueSuggestion::Kind::Item) return select(i), true;
            if (step < 0) sel_ = -1, invalidate();  // (Up from the first one: back to the text)
            return true;
        }
        if (e.key == draw::Key::Enter && sel_ >= 0) return putIn(), true;
        if (e.key == draw::Key::Tab && spec_.code && !(e.mods & draw::kShift)) {
            if (sel_ < 0)
                for (int i = 0; i < int(rows_.size()); ++i)
                    if (rows_[size_t(i)].kind == ValueSuggestion::Kind::Item) {
                        sel_ = i;
                        break;
                    }
            return putIn(), true;
        }
        return false;
    }

    // --- The suggestions ----------------------------------------------------------------------------------------
    int rowHeight(size_t i) const {
        const bool twoLines = rows_[i].kind == ValueSuggestion::Kind::Item && !rows_[i].about.empty();
        return scale(twoLines ? valuePopLayout::kTwoLineRowH : valuePopLayout::kRowH);
    }
    int contentH() const {
        int h = 0;
        for (size_t i = 0; i < rows_.size(); ++i) h += rowHeight(i);
        return h;
    }
    draw::Rect rowRect(size_t i) const {
        int y = list_.top - top_;
        for (size_t k = 0; k < i; ++k) y += rowHeight(k);
        const int right = barShown() ? list_.right - scale(stardraft::kit::kScrollBarW) : list_.right;
        return {list_.left, y, right, y + rowHeight(i)};
    }
    int rowAt(draw::Point p) const {
        if (barShown() && p.x >= list_.right - scale(stardraft::kit::kScrollBarW)) return -1;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rowRect(i).contains(p)) return int(i);
        return -1;
    }
    bool barShown() const { return contentH() > list_.height(); }
    void syncBar() {
        bar_.setVisible(barShown());
        bar_.setFrame({list_.right - scale(stardraft::kit::kScrollBarW), list_.top, list_.right, list_.bottom});
        bar_.setRange(contentH(), list_.height());
        bar_.setPos(top_);
    }
    void scrollTo(int top) {
        top = std::clamp(top, 0, std::max(0, contentH() - list_.height()));
        if (top == top_) return;
        top_ = top;
        bar_.setPos(top_);
        invalidate();
    }
    void select(int i) {
        sel_ = i;
        const draw::Rect r = rowRect(size_t(i));
        if (r.top < list_.top) scrollTo(top_ - (list_.top - r.top));
        else if (r.bottom > list_.bottom) scrollTo(top_ + (r.bottom - list_.bottom));
        invalidate();
    }
    // The selected suggestion in place of the word at the caret (an array's index selected after it).
    void putIn() {
        if (sel_ < 0 || sel_ >= int(rows_.size()) || rows_[size_t(sel_)].kind != ValueSuggestion::Kind::Item) return;
        const ValueSuggestion row = rows_[size_t(sel_)];
        if (!row.block.empty()) return takeOwn(row.block);
        auto& m = field_.model();
        if (sounds_) {  // (in place of the sound's name: in quotes the text between them, else the whole value)
            if (!soundArg_.in) return;
            m.setSelection(soundArg_.from, std::min(soundArg_.to, field_.text().size()));
            m.insert(row.insert);
            if (const size_t c = m.caret(); soundArg_.quoted && c < field_.text().size() && (field_.text()[c] == L'"' || field_.text()[c] == L'\''))
                m.setCaret(c + 1);  // (after the closing quote)
            field_.focus();
            field_.invalidate();
            refresh();
            return;
        }
        const size_t caret = m.caret(), start = valuePopWordStart(field_.text(), caret);
        m.setSelection(start, caret);
        m.insert(row.insert);
        if (row.selectFrom >= 0) m.setSelection(start + size_t(row.selectFrom), start + size_t(row.selectFrom + row.selectLen));
        field_.focus();
        field_.invalidate();
        refresh();
    }
    // Sound files...: a sound from the searchable list, in place of the sound's name (epScript: at the caret when the
    // caret is not in one, as a string in quotes).
    void pickSoundFile() {
        refreshSounds(false);
        std::vector<ListPickItem> items;
        for (const auto& f : trigSoundFiles()) items.push_back({widen(f.path), f.map ? L"Map sounds" : L"Game sounds", f.path});
        if (items.empty()) return;
        const std::string current = spec_.code ? std::string() : narrow(field_.text());
        const std::string picked = pick(tr(L"Search sounds"), std::move(items), current, soundList_.frame());
        if (picked.empty()) return;
        auto& m = field_.model();
        const std::wstring path = widen(picked);
        if (!spec_.code) m.selectAll(), m.insert(path);
        else if (soundArg_.in) m.setSelection(soundArg_.from, std::min(soundArg_.to, field_.text().size())), m.insert(valuePopSoundText(path, !soundArg_.quoted));
        else m.insert(valuePopSoundText(path, true));
        field_.focus();
        field_.invalidate();
        refresh();
    }
    // A row: on the window's ground, the selected row a rounded pill (as the pickers); a heading small and dim; an item
    // its name (as it is typed) and its kind, and below your description (or a constant's value) when there is one.
    void paintList(draw::Canvas& c) {
        c.pushClip(list_);
        for (size_t i = 0; i < rows_.size(); ++i) {
            const draw::Rect rr = rowRect(i);
            if (rr.bottom < list_.top || rr.top > list_.bottom) continue;
            const ValueSuggestion& row = rows_[i];
            if (int(i) == sel_ && row.kind == ValueSuggestion::Kind::Item)
                c.roundBox({rr.left + scale(2), rr.top + scale(1), rr.right - scale(2), rr.bottom - scale(1)}, kSel, kSel, float(scale(stardraft::kit::kRadius)));
            const draw::Rect r{rr.left + scale(10), rr.top, rr.right - scale(10), rr.bottom};
            if (row.kind == ValueSuggestion::Kind::Heading) {
                const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));  // (ui::smallFont)
                c.text({r.left, r.top + scale(6), r.right, r.bottom}, row.name, kDim, draw::kMiddle);
                c.setFont(of);
                continue;
            }
            if (row.kind == ValueSuggestion::Kind::Note) {
                c.text(r, row.about, kDim, draw::kMiddle | draw::kEllipsis);
                continue;
            }
            const draw::Rect top = row.about.empty() ? r : draw::Rect{r.left, r.top + scale(4), r.right, r.top + scale(22)};
            c.text(top, row.name, row.dim ? kDim : kAccent, draw::kMiddle);
            c.text(top, row.tag, kDim, draw::kMiddle | draw::kRight);
            if (!row.about.empty()) c.text({r.left, r.top + scale(22), r.right, r.bottom - scale(2)}, row.about, kDim, draw::kEllipsis);
        }
        c.popClip();
    }
    // The .dat value the block changes: the entry, its value now and the value it would have.
    void paintPreview(draw::Canvas& c) {
        const int scaleBy = spec_.prop ? std::max(1, spec_.prop->scale) : 1;
        const long long now = datValue(spec_.previewDat, spec_.previewField, spec_.previewEntry);
        const std::wstring text = field_.text();
        wchar_t* end = nullptr;
        const long long typed = std::wcstoll(text.c_str(), &end, 0);
        const bool known = !text.empty() && end && *end == 0;
        long long after = now;
        if (known) after = spec_.previewMod == 1 ? now + typed * scaleBy : spec_.previewMod == 2 ? now - typed * scaleBy : typed * scaleBy;
        if (const DatField* f = datFieldNamed(spec_.previewDat, spec_.previewField)) after = std::clamp<long long>(after, 0, f->maxValue());
        std::wstring caption = std::wstring(entryName(spec_.previewDat, spec_.previewEntry)) + L"   " + std::to_wstring(now / scaleBy);
        caption += known ? L"  \x2192  " + std::to_wstring(after / scaleBy) : L"  (set while the game runs)";
        c.text(previewRect_, caption, kDim, draw::kMiddle | draw::kEllipsis);
    }

    // --- A text with values -------------------------------------------------------------------------------------
    // A list picker under `box` (this view's coordinates): the picked value, or "" when none.
    std::string pick(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, draw::Rect box) {
        ListPickView v(title, std::move(items), current);
        const draw::Point o = origin();  // (the picker belongs to this pop-out: a point in its window)
        if (!runListPick(v, {o.x + box.left, o.y + box.bottom + scale(2)})) return {};
        return v.result();
    }
    // A value pop-out from this one (a calculation, a value in the text), under `box`.
    bool nested(const ValuePopSpec& spec, draw::Rect box, std::string& out);
    TextValueEdit valueEdit() {
        return {*text_, values_, spec_, [this](const std::wstring& title, std::vector<ListPickItem> items, const std::string& now, draw::Rect box) { return pick(title, std::move(items), now, box); },
                [this](const ValuePopSpec& spec, draw::Rect box, std::string& out) { return nested(spec, box, out); }, gameTexts};
    }

    ValuePopSpec spec_;
    bool number_ = false, rich_ = false;
    std::unique_ptr<GameTextView> text_;
    ValuePopField field_;
    stardraft::kit::RadioGroup units_;
    std::unique_ptr<stardraft::kit::RadioButton> seconds_, frames_;  // (timerUnit)
    stardraft::kit::ScrollBar bar_;
    stardraft::kit::Button ok_, cancel_, game_, map_, insert_, soundList_;
    std::vector<TriggerCall> values_;  // the text's values from the game ({#n}), changed here until OK
    std::vector<ValueSuggestion> rows_;
    std::wstring hint_;
    bool hintBad_ = false, done_ = false, accepted_ = false, sounds_ = false;
    ValuePopSoundArg soundArg_;  // where the sound's name is (sounds_)
    int advance_ = 0, listH_ = 0, sel_ = -1, top_ = 0;
    draw::Rect titleRect_, hintRect_, list_, previewRect_;
    draw::Point place_{0, 0};
    std::string result_;
};

// Runs the pop-out at `at` (the SDL program: a point in the window that takes the input now: the main window, or the dialog or pop-out it opens from) until it is applied or closed.
// True when applied (`out` holds the value). `shown` is the pop-out while it is open (the self-tests reach it there);
// `gameTexts` gives "A text of the game..." its entries; `advance` gets Tab's +1 or Shift+Tab's -1 (0: OK or Enter).
inline bool runValuePop(const ValuePopSpec& spec, draw::Point at, std::string& out, ValuePopView** shown = nullptr,
                        std::function<std::vector<ListPickItem>()> gameTexts = {}, int* advance = nullptr) {
    ValuePopView v(spec);
    v.setPlace(at);
    v.gameTexts = std::move(gameTexts);
    v.onDone = [&v] { shellClosePopout(v); };
    if (shown) *shown = &v;
    const draw::Point size = v.outerSize();
    shellRunPopout(v, at.x, at.y, size.x, size.y, &v.focusView(), nullptr);
    if (shown) *shown = nullptr;
    gValueApplied = v.accepted();
    if (advance) *advance = v.accepted() ? v.advance() : 0;
    if (!v.accepted()) return false;
    out = v.result();
    return true;
}
inline bool ValuePopView::nested(const ValuePopSpec& spec, draw::Rect box, std::string& out) {
    const draw::Point o = origin();  // (the nested pop-out belongs to this one: a point in its window)
    return runValuePop(spec, {o.x + box.left, o.y + box.bottom + scale(2)}, out, nullptr, gameTexts);
}
