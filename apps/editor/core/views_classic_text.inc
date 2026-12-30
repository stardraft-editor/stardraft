// The Classic triggers as text (portable, core.inc; after views_classic_page.inc): the page's code pane has all the map's
// triggers in SCMDraft 2's text syntax (stardraft/classic_text.h; docs/spec/triggers.md, "Classic triggers as text"). The
// text can be edited or replaced, read from a file (Import file) and saved to one (Export file); Apply reads it and sets
// the map's triggers as one undo step. The More menu beside Import and Export has the syntax, this one (TrigEdit) or
// TrigEditPlus's (TrigEdit+; a change of it writes the text again), and what the pane shows: colors, line numbers. The line under it says what is wrong while it is typed; an error leaves the
// triggers as they are.

bool shellPopupMenuAt(draw::View& from, draw::Point at, std::vector<stardraft::kit::MenuItem> items, const std::wstring& on, stardraft::kit::MenuOptions opts);  // (the host)

// The names that the text uses: the map's locations, switches and forces, its units' names (read only) and the AI scripts.
inline ClassicTextNames ctTextNames(Editor& ed, const std::vector<ClassicAiScript>& ai) {
    ClassicTextNames n;
    n.locations.assign(size_t(ed.locationCount()) + 1, "");
    for (int i = 0; i < ed.locationCount(); ++i) n.locations[size_t(i) + 1] = ed.locationName(i);
    n.switches.resize(256);
    for (int s = 0; s < 256; ++s) n.switches[size_t(s)] = ed.switchName(s);
    for (int f = 0; f < 4; ++f) n.forces.push_back(ed.force(f).name);
    const size_t units = std::max<size_t>(228, ed.unitTypes().size());
    for (size_t u = 0; u < units; ++u) n.units.push_back(u < 228 || u > 232 ? narrow(unitNameBeforeData(int(u))) : std::string());
    for (size_t u = 0; u < units; ++u)
        if (const std::wstring name = mapDataUnitName(int(u)); !name.empty()) n.newUnits[uint32_t(u)] = narrow(name);
    n.ai = ai;
    n.syntax = stardraft::ClassicTextSyntax(gDock.triggerSyntax);
    n.props = stardraft::UnitPropSlots::read(ed.chk());
    n.propsInUse = ctPropsInUse(ed.classicTriggers().triggers);
    return n;
}

// The map's trigger (its place in the TRIG) of the page's trigger `sel`: a batch or a long trigger is one row of the page
// and more triggers in the map. -1: -1.
inline int ctMapTriggerIndex(const CtModel& m, int sel) {
    if (sel <= 0) return sel;
    ClassicTriggers prefix = m.trig;
    prefix.triggers.resize(std::min(size_t(sel), prefix.triggers.size()));
    StringTable strings = m.strings;
    const ClassicTriggers commands = stardraft::cmbw::crigExpand(prefix, strings);
    return int(classicExpandBatches(commands, strings).triggers.size());
}

// The text's colors (sorted, no overlap; the characters in no span have the text color), as epScript's code has them: the
// headings and Trigger, the names of the conditions and actions, the texts in quotes, the numbers, the other values and
// the comments. A condition or action that is turned off (a ";" before it) is faint. Read as classic_text.cpp's Lexer
// does: a text ends at its quote, also on a later line.
inline std::vector<stardraft::kit::Span> classicTextSpans(std::wstring_view t, bool light, draw::Color faint) {
    const ScriptColors col = epScriptColors(light);
    const std::wstring_view marks = L"(){},;:\"\n";
    const auto isSpace = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; };
    const auto isDigit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
    std::vector<stardraft::kit::Span> out;
    const size_t n = t.size();
    bool off = false;        // in a condition or action that is turned off
    bool ends = false;       // a ";" here ends what is before it on the line; else it turns off what is after it
    const auto add = [&](size_t from, size_t to, draw::Color c) { out.push_back({from, to - from, off ? faint : c, false}); };
    for (size_t i = 0; i < n;) {
        const wchar_t c = t[i];
        if (isSpace(c)) {
            if (c == L'\n') ends = false;
            ++i;
        } else if (c == L'/' && i + 1 < n && t[i + 1] == L'/') {
            const size_t e = std::min(n, t.find(L'\n', i));
            out.push_back({i, e - i, col.comment, false});
            i = e;
        } else if (c == L'"') {
            size_t e = i + 1;
            while (e < n && t[e] != L'"') e += t[e] == L'\\' ? 2 : 1;
            e = std::min(n, e + 1);
            add(i, e, col.string);
            i = e;
        } else if (marks.find(c) != std::wstring_view::npos) {
            if (c == L';' && !ends) off = true;
            if (off) add(i, i + 1, faint);
            if (c == L')' || c == L'{' || c == L'}') off = false;
            ends = c == L')';
            ++i;
        } else {
            size_t e = i;
            while (e < n && marks.find(t[e]) == std::wstring_view::npos && !(t[e] == L'/' && e + 1 < n && t[e + 1] == L'/')) ++e;
            size_t to = e;
            while (to > i + 1 && isSpace(t[to - 1])) --to;
            const std::wstring_view word = t.substr(i, to - i);
            const wchar_t after = e < n ? t[e] : L'\0';
            const bool number = isDigit(word[0]) || (word[0] == L'-' && word.size() > 1 && isDigit(word[1]));
            const bool trigger = word.size() == 7 && (word[0] == L'T' || word[0] == L't') && (word.substr(1) == L"rigger" || word.substr(1) == L"RIGGER");
            add(i, to, number ? col.number : after == L':' || (after == L'(' && trigger) ? col.declare : after == L'(' ? col.call : col.type);
            ends = true;
            i = e;
        }
    }
    return out;
}

// The same for TrigEdit+ (classic_text_plus.inc's PlusLexer): the keys of the tables as headings; Disabled(...) is faint.
inline std::vector<stardraft::kit::Span> classicPlusSpans(std::wstring_view t, bool light, draw::Color faint) {
    const ScriptColors col = epScriptColors(light);
    const auto isDigit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };
    const auto isWord = [&](wchar_t c) { return isDigit(c) || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'_' || c >= 128; };
    const size_t n = t.size();
    const auto longEnd = [&](size_t i) {  // (the end of a long bracket [[ ]], [=[ ]=] at i; i: there is none)
        size_t e = i + 1;
        while (e < n && t[e] == L'=') ++e;
        if (i >= n || t[i] != L'[' || e >= n || t[e] != L'[') return i;
        const std::wstring close = L"]" + std::wstring(e - i - 1, L'=') + L"]";
        const size_t to = t.find(close, e);
        return to == std::wstring_view::npos ? n : to + close.size();
    };
    const auto quoteEnd = [&](size_t i) {  // (a text ends at its quote or its line)
        size_t e = i + 1;
        while (e < n && t[e] != t[i] && t[e] != L'\n') e += t[e] == L'\\' ? 2 : 1;
        return std::min(n, e < n && t[e] == t[i] ? e + 1 : e);
    };
    std::vector<stardraft::kit::Span> out;
    const auto add = [&](size_t from, size_t to, draw::Color c) { out.push_back({from, to - from, c, false}); };
    for (size_t i = 0; i < n;) {
        const wchar_t c = t[i];
        if (c == L'-' && i + 1 < n && t[i + 1] == L'-') {
            size_t e = longEnd(i + 2);
            if (e == i + 2) e = std::min(n, t.find(L'\n', i));
            add(i, e, col.comment);
            i = e;
        } else if (c == L'"' || c == L'\'') {
            const size_t e = quoteEnd(i);
            add(i, e, col.string);
            i = e;
        } else if (const size_t e = longEnd(i); e != i) {
            add(i, e, col.string);
            i = e;
        } else if (isWord(c) || (c == L'-' && i + 1 < n && isDigit(t[i + 1]))) {
            size_t to = i + 1;
            while (to < n && isWord(t[to])) ++to;
            size_t next = to;
            while (next < n && (t[next] == L' ' || t[next] == L'\t')) ++next;
            const wchar_t after = next < n ? t[next] : L'\0';
            std::wstring word(t.substr(i, to - i));
            for (wchar_t& ch : word)
                if (ch >= L'A' && ch <= L'Z') ch = wchar_t(ch + 32);
            if (word == L"disabled" && after == L'(') {  // (to its own ")")
                size_t end = next;
                for (int depth = 0; end < n && t[end] != L'\n';) {
                    if (t[end] == L'"' || t[end] == L'\'') {
                        end = quoteEnd(end);
                        continue;
                    }
                    if (t[end] == L'(' || t[end] == L'{') ++depth;
                    if ((t[end] == L')' || t[end] == L'}') && --depth == 0) {
                        ++end;
                        break;
                    }
                    ++end;
                    if (depth > 1 && end < n && t[end] == L'\n') while (end < n && (t[end] == L'\n' || t[end] == L'\t' || t[end] == L' ')) ++end;  // (unit properties: more lines)
                }
                add(i, end, faint);
                i = end;
                continue;
            }
            const bool number = isDigit(c) || c == L'-';
            add(i, to, number ? col.number : after == L'=' || word == L"trigger" ? col.declare : after == L'(' ? col.call : col.type);
            i = to;
        } else {
            ++i;
        }
    }
    return out;
}

// The text size of the code panes (gDock.codeZoom, TRG-252): one for all of them, apart from the zoom of the blocks. Ctrl+wheel
// over a pane changes it, Ctrl+0 resets it. A pane has one of these for its field, and asks `apply` at each paint.
class CodeZoom {
public:
    CodeZoom(draw::View& pane, stardraft::kit::TextField& field) : pane_(pane), field_(field) {
        field_.onZoom = [this](const draw::MouseEvent& e) { wheel(e); };
        panes().push_back(this);
    }
    ~CodeZoom() { std::erase(panes(), this); }
    CodeZoom(const CodeZoom&) = delete;
    CodeZoom& operator=(const CodeZoom&) = delete;

    static draw::FontDesc font() {  // (100 %: the font as it is with no zoom)
        return gDock.codeZoom == 100 ? draw::FontDesc{draw::Face::Mono, 0}
                                     : draw::FontDesc{draw::Face::Mono, MulDiv(stardraft::kit::px(15), gDock.codeZoom, 100), false, false, false, true};
    }
    // The field's font at the size now; the line at the top stays there.
    void apply() {
        if (shown_ == gDock.codeZoom) return;
        if (shown_ && field_.lineHeight() > 0) field_.scrollToLine(size_t(field_.scrollY() / field_.lineHeight()));
        shown_ = gDock.codeZoom;
        field_.setFont(font());
    }
    // Ctrl+wheel: 10 % a notch (the parts of a notch of a smooth wheel or a trackpad add up).
    bool wheel(const draw::MouseEvent& e) {
        if (e.kind != draw::MouseKind::Wheel || e.horizontal || !(e.mods & draw::kCtrl)) return false;
        part_ += e.exact ? e.panY / float(stardraft::kit::px(40)) : e.wheel;
        const int steps = int(part_);
        part_ -= float(steps);
        if (steps) set(gDock.codeZoom + 10 * steps);
        return true;
    }
    static void set(int percent) {
        const int z = std::clamp(percent, 70, 200);
        if (z != gDock.codeZoom) {
            gDock.codeZoom = z, saveDock();
            for (CodeZoom* p : panes()) p->pane_.invalidate();
        }
        setMessage(tr(L"Text size") + (L" " + std::to_wstring(z)) + (z == 100 ? std::wstring(L"%") : std::wstring(tr(L"% (Ctrl+0 resets it)"))));
    }
    // The pane is under the mouse (as for Ctrl+wheel: elsewhere Ctrl+0 is the zoom of the blocks, or the map's).
    bool underMouse() const {
        draw::Host* h = pane_.host();
        if (!h || !pane_.shown()) return false;
        const draw::Point at = h->mouse(pane_);
        return at.x >= 0 && at.y >= 0 && at.x < pane_.width() && at.y < pane_.height();
    }
    static std::vector<CodeZoom*>& panes() {
        static std::vector<CodeZoom*> all;
        return all;
    }

private:
    draw::View& pane_;
    stardraft::kit::TextField& field_;
    int shown_ = 0;    // the size that the field has (0: not painted yet)
    float part_ = 0;
};
// Ctrl+0 (View > Actual size): false when no code pane is under the mouse.
bool codeZoomReset() {
    if (std::none_of(CodeZoom::panes().begin(), CodeZoom::panes().end(), [](const CodeZoom* p) { return p->underMouse(); })) return false;
    CodeZoom::set(100);
    return true;
}

// The line numbers beside a code pane's text (the setting gDock.triggerLines, one for the triggers pages): the width that
// they need for `lines` lines in the text's font, and number `line` (from 0) in the row at `y`, its right edge at `right`.
inline int codeLineNumbersWidth(draw::Canvas& c, int lines) {
    const draw::Font prev = c.setFont(c.font(CodeZoom::font()));
    const int w = c.measure(std::to_wstring(lines)) + scale(14);
    c.setFont(prev);
    return w;
}
inline void paintCodeLineNumber(draw::Canvas& c, int line, int right, int y, int lineH, bool bright) {
    const draw::Font prev = c.setFont(c.font(CodeZoom::font()));
    c.text({0, y, right - scale(8), y + lineH}, std::to_wstring(line + 1), bright ? kText : kFaint, draw::kRight | draw::kMiddle);
    c.setFont(prev);
}

// The text with its line numbers, and the line under it (what is wrong, or that nothing is).
class CtClassicTextView final : public draw::View {
public:
    CtClassicTextView() {
        field_.setMultiline(true);
        field_.setWrap(false);
        note_.setWrap(true);
        note_.setTone(stardraft::kit::LabelTone::Dim);
        add(field_, {0, 0, 0, 0});
        add(note_, {0, 0, 0, 0});
    }
    stardraft::kit::TextField& field() { return field_; }
    void setNote(const std::wstring& t, bool error) {
        note_.setText(t);
        note_.setTone(error ? stardraft::kit::LabelTone::Bad : stardraft::kit::LabelTone::Dim);
    }
    const std::wstring& note() const { return note_.text(); }
    stardraft::ClassicTextSyntax syntax = stardraft::ClassicTextSyntax::TrigEdit;  // the text's (its colors)
    std::function<std::vector<stardraft::kit::Span>(const std::wstring&)> colors;  // another language's (the IScript tab's text)
    int noteRoom = 0;        // the pixels right of the line under the text that others use (the pane's buttons)
    int errorLine = 0;       // the line that is wrong (from 1), tinted; 0: none
    int markFrom = 0, markTo = -1;  // the selected trigger's lines (from 1), tinted
    // The caret at the start of `line` (from 1), which comes into view. `focus`: the text gets the keyboard.
    void goToLine(int line, bool focus = true) {
        const std::wstring& t = field_.text();
        size_t at = 0;
        for (int l = 1; l < line && at < t.size(); ++l) {
            const size_t nl = t.find(L'\n', at);
            if (nl == std::wstring::npos) break;
            at = nl + 1;
        }
        field_.model().setCaret(at);
        field_.scrollToLine(size_t(std::max(0, line - 4)));
        if (focus) field_.focus();
    }
    void resized() override {
        const int noteH = scale(40), gap = scale(8);
        field_.setFrame({gutter_, 0, width(), std::max(scale(40), height() - noteH - gap)});
        note_.setFrame({0, height() - noteH, std::max(1, width() - noteRoom), height()});
    }
    bool mouse(const draw::MouseEvent& e) override { return zoom_.wheel(e); }  // (over the line numbers; the text's own: TextField::onZoom)
    void paint(draw::Canvas& c) override {
        zoom_.apply();
        c.fill({0, 0, width(), height()}, kPanel);
        if (const ColorKey now{field_.model().revision(), gLightTheme, kFaint, syntax, gDock.triggerColors}; !(now == colored_)) {  // (the text or the theme changed)
            colored_ = now;
            const bool plus = syntax == stardraft::ClassicTextSyntax::TrigEditPlus;
            field_.setSpans(!gDock.triggerColors ? std::vector<stardraft::kit::Span>() : colors ? colors(field_.text()) : plus ? classicPlusSpans(field_.text(), gLightTheme, kFaint) : classicTextSpans(field_.text(), gLightTheme, kFaint));
        }
        const std::wstring& t = field_.text();  // (the numbers' width, before the text is painted beside them)
        const int want = gDock.triggerLines ? codeLineNumbersWidth(c, 1 + int(std::count(t.begin(), t.end(), L'\n'))) : scale(6);
        if (want != gutter_) gutter_ = want, resized();
    }
    // The line numbers, left of the text (as it is scrolled now); the caret's line brighter. The gutter grows with the
    // number of lines.
    void paintOver(draw::Canvas& c) override {
        const std::wstring& t = field_.text();
        const int lines = 1 + int(std::count(t.begin(), t.end(), L'\n'));
        const int lineH = std::max(1, field_.lineHeight());
        const draw::Rect f = field_.frame();
        const int pad = stardraft::kit::px(3);  // (the field's own padding at the top and the bottom)
        const int top = f.top + pad - field_.scrollY(), lo = f.top + pad, hi = f.bottom - pad - stardraft::kit::px(10);
        const size_t caret = std::min(field_.model().caret(), t.size());
        const int caretLine = int(std::count(t.begin(), t.begin() + std::ptrdiff_t(caret), L'\n'));
        const int first = std::max(0, (lo - top) / lineH), last = std::min(lines - 1, (hi - top) / lineH);
        for (int i = first; i <= last; ++i) {
            const int y = top + i * lineH;
            if (y < lo || y + lineH > hi + stardraft::kit::px(10)) continue;
            if (i + 1 == errorLine) c.fill({0, y, width(), y + lineH}, stardraft::kit::theme().bad, 50);
            else if (i + 1 >= markFrom && i + 1 <= markTo) c.fill({0, y, width(), y + lineH}, kAccent, 22), c.fill({0, y, scale(3), y + lineH}, kAccent);
            if (gDock.triggerLines) paintCodeLineNumber(c, i, f.left, y, lineH, i == caretLine);
        }
    }

private:
    stardraft::kit::TextField field_;
    CodeZoom zoom_{*this, field_};
    stardraft::kit::Label note_;
    int gutter_ = 0;  // the line numbers' width (paintOver)
    struct ColorKey {
        unsigned long long revision = ~0ull;
        bool light = false;
        draw::Color faint = 0;
        stardraft::ClassicTextSyntax syntax = stardraft::ClassicTextSyntax::TrigEdit;
        bool colors = true;
        bool operator==(const ColorKey&) const = default;
    };
    ColorKey colored_;  // what the text's colors are of (paint)
};

// The text of the map's triggers, as the pane shows it (the lines end with \n), and the line of trigger `at` (from 1).
// `lines`: each trigger's first line.
inline std::wstring ctTriggersText(Editor& ed, const ClassicTextNames& names, int at, int& atLine, std::vector<int>* lines = nullptr) {
    const ClassicTriggers t = ed.classicTriggers();
    const StringTable strings = ed.strings();
    std::string text;
    atLine = 1;
    int line = 1;
    for (size_t i = 0; i < t.triggers.size(); ++i) {
        if (int(i) == at) atLine = line;
        if (lines) lines->push_back(line);
        const std::string one = classicTriggersToText({t.triggers[i]}, strings, names);
        line += int(std::count(one.begin(), one.end(), '\n'));
        text += one;
    }
    return widen(text);
}

// What is wrong in `text` ("": it reads), its line in `line` (0: none), and how many triggers it has.
inline std::wstring ctTriggerTextProblem(const std::wstring& text, const StringTable& before, const ClassicTextNames& names, int& line, size_t& count) {
    StringTable strings = before;
    std::vector<ClassicTrigger> read;
    ClassicTextError err;
    line = 0, count = 0;
    if (classicTriggersFromText(narrow(text), strings, names, read, err)) return count = read.size(), std::wstring();
    line = err.line;
    return (err.line ? tr(L"Line ") + std::to_wstring(err.line) + L": " : std::wstring()) + trMessage(err.message);
}

// `text` (in the syntax of `names`) in the syntax `to`: a text that is not in the map yet, or the triggers' text of when
// its typing started. Empty with `error` (and its `line`): it does not read, or it has unit properties that have no number yet.
inline std::wstring ctConvertTriggerText(Editor& ed, ClassicTextNames names, const std::wstring& text, stardraft::ClassicTextSyntax to, std::wstring& error, int& line) {
    StringTable strings = ed.strings();
    std::vector<ClassicTrigger> read;
    ClassicTextError err;
    stardraft::UnitPropSlots props;
    error.clear(), line = 0;
    if (!classicTriggersFromText(narrow(text), strings, names, read, err, &props)) {
        line = err.line;
        error = (err.line ? tr(L"Line ") + std::to_wstring(err.line) + L": " : std::wstring()) + trMessage(err.message);
        return {};
    }
    const size_t size = size_t(stardraft::UnitPropSlots::kSize);
    for (uint32_t n : ctPropsInUse(read))
        if (n >= 1 && n <= uint32_t(stardraft::UnitPropSlots::kCount) && !std::equal(&props.slots[(n - 1) * size], &props.slots[(n - 1) * size] + size, &names.props.slots[(n - 1) * size]))
            return error = tr(L"Apply the new unit properties first."), std::wstring();
    const std::vector<ClassicTrigger> before = ed.classicTriggers().triggers;
    classicKeepUnchanged(read, before, strings, names);
    names.syntax = to;
    const std::string out = classicTriggersToText(read, strings, names);
    // Read back, it must give the same triggers: each syntax has values that the other one does not show.
    std::vector<ClassicTrigger> back;
    const bool reads = classicTriggersFromText(out, strings, names, back, err);
    if (reads) classicKeepUnchanged(back, before, strings, names);
    if (!reads || back != read) return error = tr(L"The other syntax cannot show all changes. Apply them first."), std::wstring();
    return widen(out);
}

// The strings that an Apply of the text made, by the map (Editor::openMark): they go again when nothing uses them.
inline std::map<uint64_t, std::map<uint32_t, std::string>>& ctTextStrings() {
    static std::map<uint64_t, std::map<uint32_t, std::string>> s;
    return s;
}

// Reads `text` and sets the map's triggers (one undo step). False: `error` says what is wrong (`line` its line), and
// nothing changed. `count`: the triggers; `changed`: they were not the map's.
inline bool ctSetTriggersFromText(Editor& ed, const ClassicTextNames& names, const std::wstring& text, std::wstring& error, int& line, size_t& count, bool& changed) {
    const StringTable& before = ed.strings();
    StringTable strings = before;
    std::vector<ClassicTrigger> read;
    ClassicTextError err;
    line = 0, count = 0, changed = false;
    ClassicTextNames after = names;  // (with the sets of unit properties that the text added)
    if (!classicTriggersFromText(narrow(text), strings, names, read, err, &after.props)) {
        line = err.line;
        error = (err.line ? tr(L"Line ") + std::to_wstring(err.line) + L": " : std::wstring()) + trMessage(err.message);
        return false;
    }
    ClassicTriggers t = ed.classicTriggers();  // (the bytes after the last trigger stay)
    classicKeepUnchanged(read, t.triggers, strings, after, &names.props);
    const std::set<uint32_t> propsNow = ctPropsInUse(read);
    if (names.syntax == stardraft::ClassicTextSyntax::TrigEditPlus)  // (a set that the triggers used and use no more is free again;
        for (uint32_t n : names.propsInUse)                         // TrigEdit has only its number, which can be pasted back)
            if (!propsNow.count(n)) after.props.free(n);
    for (uint32_t n : propsNow)
        if (n >= 1 && n <= uint32_t(stardraft::UnitPropSlots::kCount) && !names.propsInUse.count(n)) after.props.used[n - 1] = 1;
    const bool newProps = after.props != names.props;
    // The strings that the text made and nothing uses now go again (a text changed twice leaves no old string).
    // (Each with its text: a string that has another text now is somebody else's.)
    std::map<uint32_t, std::string>& own = ctTextStrings()[ed.openMark()];
    std::erase_if(own, [&](const auto& o) { return before.get(o.first) != o.second; });
    for (uint32_t id = 1; id <= uint32_t(strings.size()); ++id)
        if (!strings.get(id).empty() && (id > uint32_t(before.size()) || before.get(id).empty())) own[id] = strings.get(id);
    if (!own.empty()) {
        std::map<uint32_t, int> uses;  // by all but the map's triggers of now
        for (const auto& u : ed.mapStringUses()) ++uses[u.id];
        const auto count1 = [&](const std::vector<ClassicTrigger>& list, int by) {
            for (const ClassicTrigger& trig : list)
                for (const ClassicAction& a : trig.actions)
                    if (a.type) {
                        if (a.text) uses[a.text] += by;
                        if (a.wav) uses[a.wav] += by;
                    }
        };
        count1(t.triggers, -1), count1(read, 1);
        for (auto it = own.begin(); it != own.end();) {
            if (const auto u = uses.find(it->first); u != uses.end() && u->second > 0) {
                ++it;
                continue;
            }
            if (it->first <= uint32_t(strings.size())) strings.set(it->first, "");
            it = own.erase(it);
        }
    }
    t.triggers = std::move(read);
    count = t.triggers.size();
    changed = ed.setClassicTriggers(t, &strings, newProps ? &after.props : nullptr);
    if (changed) shellState().dirty = true;
    return true;
}

// The same with the view's text: the error shows under it, the caret at its line.
inline bool ctApplyTriggerText(CtClassicTextView& v, Editor& ed, const ClassicTextNames& names) {
    std::wstring error;
    int line = 0;
    size_t n = 0;
    bool changed = false;
    v.errorLine = 0;
    if (!ctSetTriggersFromText(ed, names, v.field().text(), error, line, n, changed)) {
        v.errorLine = line;
        v.setNote(error, true);
        if (line) v.goToLine(line);
        return false;
    }
    const std::wstring set = changed ? std::wstring(tr(L"Set classic triggers")) + L": " + std::to_wstring(n) : tr(L"No change");
    v.setNote(set, false);
    if (changed) setMessage(set);
    return true;
}

// Import file: the text of a file (UTF-8, else Korean or Western as the program reads map texts) in place of the
// pane's. False: no file, or it did not read.
inline bool ctImportTriggerText(CtClassicTextView& v) {
    ShellFilePick d;
    d.title = tr(L"Import file\x2026");
    d.filters = {{tr(L"Text triggers (*.txt)"), L"*.txt"}, {tr(L"All files (*.*)"), L"*.*"}};
    const fs::path file = shellPickFile(d);
    if (file.empty()) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return v.setNote(tr(L"Could not read the file: ") + file.filename().wstring(), true), false;
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() >= 3 && bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) bytes.erase(0, 3);
    std::wstring text = shellCodePageText(bytes);
    std::erase(text, L'\r');
    v.field().setText(text);
    return true;
}

// Export file: the pane's text (as it is now) in a file, UTF-8 with Windows line ends.
inline void ctExportTriggerText(CtClassicTextView& v) {
    ShellFilePick d;
    d.title = tr(L"Export file\x2026");
    d.save = true, d.fileName = L"triggers.txt", d.defaultExtension = L"txt";
    d.filters = {{tr(L"Text triggers (*.txt)"), L"*.txt"}};
    const fs::path file = shellPickFile(d);
    if (file.empty()) return;
    std::string text = narrow(v.field().text()), out;
    out.reserve(text.size() + text.size() / 16);
    for (char ch : text) {
        if (ch == '\n') out += '\r';
        out += ch;
    }
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(out.data(), std::streamsize(out.size()))) return v.setNote(tr(L"Could not write the file: ") + file.filename().wstring(), true);
    v.setNote(tr(L"Saved ") + file.filename().wstring(), false);
}

// The pane's text that is not in the map yet, by the map: it stays while the page is made again (an undo, another
// workspace, another tab), until Apply or Revert.
struct CtTextDraft {
    std::wstring base, text;  // the triggers' text when the typing started, and now
    std::vector<ClassicAiScript> ai;  // (the names of the text)
    stardraft::ClassicTextSyntax syntax = stardraft::ClassicTextSyntax::TrigEdit;
};
inline std::map<uint64_t, CtTextDraft>& ctTextDrafts() {  // (by Editor::openMark)
    static std::map<uint64_t, CtTextDraft> d;
    return d;
}

// A Save or a close: the map's text that is not in it goes in, when it reads and the triggers are as they were when the
// typing started. True: there is none now. Else `why` says why it stays (the user decides: Apply, Revert).
bool ctFlushTextDraft(Editor& ed, std::wstring& why) {
    const auto it = ctTextDrafts().find(ed.openMark());
    if (it == ctTextDrafts().end()) return true;
    bool collabTriggersLocked();  // (sdl_collab.inc)
    if (collabTriggersLocked()) return why = tr(L"the map's triggers are read-only now"), false;
    ClassicTextNames names = ctTextNames(ed, it->second.ai);
    names.syntax = it->second.syntax;
    int line = 0;
    size_t count = 0;
    bool changed = false;
    if (ctTriggersText(ed, names, -1, line) != it->second.base) return why = tr(L"the triggers changed in the list too"), false;
    if (!ctSetTriggersFromText(ed, names, it->second.text, why, line, count, changed)) return false;
    ctTextDrafts().erase(ed.openMark());
    return true;
}

// A pane's text's place, and whether it had the keyboard, for the pane that the page makes after it.
struct CtTextPaneKept {
    uint64_t mark = 0;
    size_t caret = 0;
    int top = 0;
    bool focus = false;
    std::chrono::steady_clock::time_point at{};
};

// The pane: Import file, Export file and the More menu (the syntax, what shows) over the text; under it what is wrong, and Revert and Apply while the text is
// changed. The host (sdl_classic_triggers.inc) gives the map.
class CtTextPane final : public draw::View {
public:
    struct Host {
        std::function<Editor*()> ed;                 // the open map (null: none), with what the page has
        std::function<ClassicTextNames()> names;
        std::function<const std::vector<ClassicAiScript>&()> ai;
        std::function<int()> selected;               // the selected trigger's place in the map (-1: none)
        std::function<bool()> locked;                // a shared map's triggers: read only
        std::function<void()> flush;                 // what is typed on the page goes into the map
        std::function<void(bool import)> file;       // Import file, Export file (after the click)
    };
    explicit CtTextPane(Host h) : host_(std::move(h)) {
        add(text_, {0, 0, 0, 0});
        for (stardraft::kit::Button* b : {&import_, &export_, &revert_, &apply_}) add(*b, {0, 0, 0, 0});
        import_.setText(L"Import file\x2026"), import_.onClick = [this] { host_.file(true); };
        export_.setText(L"Export file\x2026"), export_.onClick = [this] { host_.file(false); };
        revert_.setText(L"Revert"), revert_.onClick = [this] { revert(); };
        apply_.setText(L"Apply"), apply_.setTone(stardraft::kit::Tone::Primary), apply_.onClick = [this] { apply(); };
        add(more_, {0, 0, 0, 0});
        more_.setTip(tr(L"Text options"));
        more_.onClick = [this] { shellPopupMenuAt(more_, {0, more_.height()}, menuItems(), L"the trigger text", {}); };
        text_.field().onChange = [this] { typed(); };
        text_.field().onEnter = [this] { apply(); };  // (Ctrl+Enter)
    }
    ~CtTextPane() override {  // (the page is made again after each change of the map: the text's place and the keyboard stay)
        stopTimer();
        const stardraft::kit::TextField& f = text_.field();
        sKept = {mark_, f.model().caret(), f.lineHeight() > 0 ? f.scrollY() / f.lineHeight() : 0, f.hasFocus(), std::chrono::steady_clock::now()};
    }

    bool changed() const { return changed_; }
    CtClassicTextView& textView() { return text_; }

    // The map or the selected trigger changed (each paint of the page asks): the triggers' text as it is now, and the
    // selected trigger's lines in view. A changed text stays as it is until Apply or Revert.
    void refresh() {
        Editor* ed = host_.ed();
        if (!ed) return;
        if (mark_ != ed->openMark()) {
            mark_ = ed->openMark(), revision_ = 0, changed_ = false;
            const auto it = ctTextDrafts().find(mark_);
            text_.syntax = it != ctTextDrafts().end() ? it->second.syntax : stardraft::ClassicTextSyntax(gDock.triggerSyntax);
            if (it != ctTextDrafts().end()) {  // (the page made again)
                base_ = it->second.base, changed_ = true;
                quietly(it->second.text);
                check();
            } else {
                read(*ed);
            }
            if (sKept.mark == mark_) {  // (as it was before)
                text_.field().model().setCaret(std::min(sKept.caret, text_.field().text().size()));
                text_.field().scrollToLine(size_t(std::max(0, sKept.top)));
                if (sKept.focus && std::chrono::steady_clock::now() - sKept.at < std::chrono::seconds(2)) text_.field().focus();
            } else {
                text_.goToLine(1, false);
            }
            sync();
        }
        if (changed_ && !ctTextDrafts().count(mark_)) changed_ = false, revision_ = 0, sync();  // (a Save put it in the map)
        if (const bool ro = host_.locked(); ro != text_.field().readOnly()) text_.field().setReadOnly(ro), sync();
        if (changed_) return;
        const int sel = host_.selected();
        if (revision_ != ed->revision()) {
            // (a long text is written and laid out again when the edits stop for a moment, not at each one)
            if (revision_ && base_.size() > 200000 && !due_ && host()) {
                if (laterFor_ != ed->revision()) {
                    laterFor_ = ed->revision();
                    if (later_) host()->cancelTimer(later_);
                    timerHost_ = host(), later_ = host()->timer(400, [this] { later_ = 0, due_ = true, invalidate(); });
                }
                return;
            }
            due_ = false;
            read(*ed);
        }
        if (sel != selected_) {
            const bool first = selected_ == -2 && shownSel_ == sel;  // (the same trigger, after a change: the text stays where it is)
            selected_ = shownSel_ = sel;
            const bool has = sel >= 0 && size_t(sel) + 1 < lines_.size();
            text_.markFrom = has ? lines_[size_t(sel)] : 0, text_.markTo = has ? lines_[size_t(sel) + 1] - 1 : -1;
            if (has && !first && !text_.field().hasFocus()) text_.goToLine(lines_[size_t(sel)], false);
            text_.invalidate();
        }
    }
    // The map's triggers as text now; the text's place stays.
    void read(Editor& ed) {
        revision_ = ed.revision();
        lines_.clear();
        int line = 1;
        std::wstring now = ctTriggersText(ed, names(), -1, line, &lines_);
        lines_.push_back(1 + int(std::count(now.begin(), now.end(), L'\n')));
        if (now != text_.field().text()) {
            const size_t caret = std::min(text_.field().model().caret(), now.size());
            const int top = text_.field().lineHeight() > 0 ? text_.field().scrollY() / text_.field().lineHeight() : 0;
            quietly(now);
            text_.field().model().setCaret(caret), text_.field().scrollToLine(size_t(std::max(0, top)));
        }
        base_ = std::move(now);
        check();
        selected_ = -2;
    }
    // The text at trigger `at` (its place in the map), with the keyboard.
    void show(int at) {
        refresh();
        if (!changed_ && at >= 0 && size_t(at) < lines_.size()) text_.goToLine(lines_[size_t(at)]);
        else text_.field().focus();
    }
    bool apply() {
        if (!host_.ed() || !changed_ || host_.locked()) return !changed_;
        stopTimer();
        const std::weak_ptr<int> alive = alive_;
        host_.flush();
        if (alive.expired()) return false;  // (the flush made the page again: the text waits in the new pane)
        Editor* ed = host_.ed();
        if (!ed) return false;
        const ClassicTextNames names = this->names();
        int line = 0;
        // Changed on the page since: the user is told once, and Apply again replaces those triggers (not later ones).
        if (std::wstring now = ctTriggersText(*ed, names, -1, line); now != base_ && now != told_) {
            told_ = std::move(now);
            text_.setNote(tr(L"The triggers changed after you started. Apply again to replace them."), true);
            return false;
        }
        if (!ctApplyTriggerText(text_, *ed, names)) return text_.invalidate(), false;
        ctTextDrafts().erase(mark_);
        told_.clear();
        changed_ = false, revision_ = 0, shownSel_ = host_.selected();
        sync();
        return true;
    }
    void revert() {
        stopTimer();
        ctTextDrafts().erase(mark_);
        told_.clear();
        changed_ = false, revision_ = 0;
        refresh();
        sync();
        text_.field().focus();
    }
    void typed() {
        if (quiet_) return;
        changed_ = text_.field().text() != base_;
        if (changed_) ctTextDrafts()[mark_] = {base_, text_.field().text(), host_.ai(), text_.syntax}, text_.markFrom = 0, text_.markTo = -1;
        else ctTextDrafts().erase(mark_), revision_ = 0;
        sync();
        stopTimer();  // (what is wrong: when the typing stops for a moment)
        if (draw::Host* h = host()) timerHost_ = h, timer_ = h->timer(300, [this] { timer_ = 0, check(); });
        else check();
    }
    // The More menu's items.
    std::vector<stardraft::kit::MenuItem> menuItems() {
        std::vector<stardraft::kit::MenuItem> items;
        const auto item = [&](const std::wstring& label, bool checked, bool radio, std::function<void()> run) {
            stardraft::kit::MenuItem m;
            m.label = label, m.checked = checked, m.radio = radio;
            m.run = [run = std::move(run), alive = std::weak_ptr<int>(alive_)] {  // (the page can be made again while the menu is open)
                if (!alive.expired()) run();
            };
            items.push_back(std::move(m));
        };
        using stardraft::ClassicTextSyntax;
        item(L"TrigEdit", text_.syntax == ClassicTextSyntax::TrigEdit, true, [this] { setSyntax(ClassicTextSyntax::TrigEdit); });
        item(L"TrigEdit+", text_.syntax == ClassicTextSyntax::TrigEditPlus, true, [this] { setSyntax(ClassicTextSyntax::TrigEditPlus); });
        items.emplace_back().separator = true;
        item(tr(L"Syntax colors"), gDock.triggerColors, false, [this] { toggle(gDock.triggerColors); });
        item(tr(L"Line numbers"), gDock.triggerLines, false, [this] { toggle(gDock.triggerLines); });
        return items;
    }
    // The text in the other syntax, which the next maps have too. A changed text is converted when it reads; else it stays
    // as it is, with what is wrong under it.
    void setSyntax(stardraft::ClassicTextSyntax to) {
        Editor* ed = host_.ed();
        if (!ed || to == text_.syntax) return;
        std::wstring text, base;
        if (changed_) {
            stopTimer();
            const ClassicTextNames from = names();
            std::wstring error;
            int line = 0;
            text = ctConvertTriggerText(*ed, from, text_.field().text(), to, error, line);
            if (!error.empty()) {
                text_.errorLine = line;
                text_.setNote(error, true);
                if (line) text_.goToLine(line);
                return text_.invalidate();
            }
            // (triggers changed in the list since the typing started: Apply still says so)
            ClassicTextNames other = from;
            other.syntax = to;
            const bool same = ctTriggersText(*ed, from, -1, line) == base_;
            base = same ? ctTriggersText(*ed, other, -1, line) : ctConvertTriggerText(*ed, from, base_, to, error, line);
        }
        useSyntax(to);
        told_.clear();
        revision_ = 0;
        if (changed_) {
            base_ = std::move(base);
            quietly(text);
            typed();
            text_.goToLine(1, false);
        }
        refresh();
        text_.invalidate();
    }
    // A file's text is in the pane: its own syntax from now on.
    void imported() {
        Editor* ed = host_.ed();
        if (const auto of = stardraft::classicTextSyntaxOf(narrow(text_.field().text())); ed && of && *of != text_.syntax) {
            useSyntax(*of);
            told_.clear();
            int line = 0;
            base_ = ctTriggersText(*ed, names(), -1, line);
        }
        typed();
    }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        if (!applyW_) {  // (the buttons' widths need a canvas)
            importW_ = import_.preferredWidth(c), exportW_ = export_.preferredWidth(c);
            revertW_ = revert_.preferredWidth(c), applyW_ = apply_.preferredWidth(c);
            place();
        }
    }

private:
    ClassicTextNames names() const {
        ClassicTextNames n = host_.names();
        n.syntax = text_.syntax;
        return n;
    }
    void toggle(bool& option) {
        option = !option;
        saveDock();
        text_.invalidate();
    }
    void useSyntax(stardraft::ClassicTextSyntax s) {
        text_.syntax = s;
        gDock.triggerSyntax = int(s);
        saveDock();
    }
    void quietly(const std::wstring& t) {
        quiet_ = true;
        text_.field().setText(t);
        quiet_ = false;
    }
    void place() {
        const int pad = scale(8), h = scale(stardraft::kit::kButtonH), noteH = scale(40);
        import_.setFrame({pad, pad, pad + importW_, pad + h});
        export_.setFrame({pad + importW_ + pad, pad, pad + importW_ + pad + exportW_, pad + h});
        // The More menu at the right, in a row of its own when the pane is too narrow for it.
        const bool below = pad + importW_ + pad + exportW_ + pad + h + pad > width();
        const int sy = below ? pad + h + scale(6) : pad, sx = below ? pad : width() - pad - h;
        more_.setFrame({sx, sy, sx + h, sy + h});
        const bool edits = changed_, applies = edits && !host_.locked();  // (a map that is shared now: only Revert)
        text_.noteRoom = edits ? (applies ? applyW_ + pad : 0) + revertW_ + pad : 0;
        const int top = sy + h + scale(6), bottom = height() - scale(4);
        text_.setFrame({pad, top, std::max(pad + 1, width() - pad), std::max(top + 1, bottom)});
        text_.resized();
        const int by = bottom - noteH + (noteH - h) / 2, bx = width() - pad, rx = applies ? bx - applyW_ - pad : bx;
        apply_.setVisible(applies), revert_.setVisible(edits);
        apply_.setFrame({bx - applyW_, by, bx, by + h});
        revert_.setFrame({rx - revertW_, by, rx, by + h});
    }
    void sync() {
        import_.setEnabled(!host_.locked());
        place();
        invalidate();
    }
    void check() {
        Editor* ed = host_.ed();
        if (!ed) return;
        int line = 0;
        size_t count = 0;
        std::wstring wrong;
        if (changed_) wrong = ctTriggerTextProblem(text_.field().text(), ed->strings(), names(), line, count);
        else count = lines_.empty() ? 0 : lines_.size() - 1;  // (the map's own text)
        text_.errorLine = line;
        const std::wstring all = std::to_wstring(count) + (count == 1 ? tr(L" trigger") : tr(L" triggers"));
        text_.setNote(!wrong.empty() ? wrong : changed_ ? tr(L"No errors") + (L" \x00B7 " + all) : all, !wrong.empty());
        text_.invalidate();
    }
    void stopTimer() {
        if (timer_ && timerHost_ && !gHostGone) timerHost_->cancelTimer(timer_);
        if (later_ && timerHost_ && !gHostGone) timerHost_->cancelTimer(later_);
        timer_ = later_ = 0, laterFor_ = 0;
    }

    Host host_;
    CtClassicTextView text_;
    stardraft::kit::Button import_, export_, revert_, apply_;
    stardraft::kit::IconButton more_{stardraft::kit::IconGlyph::ofIcon(int(UiIcon::More)), stardraft::kit::IconStyle::Boxed, std::wstring(), nullptr};
    std::wstring base_;               // the triggers' text as they are in the map
    std::vector<int> lines_;          // each trigger's first line, and the line after the last one
    uint64_t mark_ = 0, revision_ = 0;  // the map (Editor::openMark) and its revision that the text is of
    int selected_ = -2;               // the trigger that is marked (-2: not marked yet)
    static inline int shownSel_ = -2;  // ... the last one, also while the page is made again
    bool changed_ = false, quiet_ = false;
    std::wstring told_;               // the triggers that the user was told Apply replaces (apply)
    static inline CtTextPaneKept sKept;  // (of the pane before this one)
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);  // (dies with the pane)
    bool due_ = false;                // a long text is written again now (refresh)
    int later_ = 0;
    uint64_t laterFor_ = 0;
    int importW_ = 0, exportW_ = 0, revertW_ = 0, applyW_ = 0;
    int timer_ = 0;
    draw::Host* timerHost_ = nullptr;
};
