// The Classic triggers as text (portable, core.inc; after views_classic_page.inc): a window with the map's whole trigger
// list in SCMDraft 2's text syntax (stardraft/classic_text.h; docs/spec/triggers.md, "Classic triggers as text"). The
// text can be edited, read from a file (Import file) and saved to one (Export file); OK and Apply read it and set the
// map's triggers as one undo step. An error leaves the triggers as they are: the line under the text says what is
// wrong, and the caret goes to its line.

// The names that the text uses: the map's locations, switches and forces, its units' names (read only) and the AI scripts.
inline ClassicTextNames ctTextNames(Editor& ed, const std::vector<ClassicAiScript>& ai) {
    ClassicTextNames n;
    n.locations.assign(size_t(ed.locationCount()) + 1, "");
    for (int i = 0; i < ed.locationCount(); ++i) n.locations[size_t(i) + 1] = ed.locationName(i);
    n.switches.resize(256);
    for (int s = 0; s < 256; ++s) n.switches[size_t(s)] = ed.switchName(s);
    for (int f = 0; f < 4; ++f) n.forces.push_back(ed.force(f).name);
    const size_t units = std::max<size_t>(228, ed.unitTypes().size());
    for (size_t u = 0; u < units; ++u) n.units.push_back(u < 228 || u > 232 ? narrow(unitDisplayName(int(u))) : std::string());
    n.ai = ai;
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

constexpr int kCtTextOk = 1, kCtTextApply = 2, kCtTextCancel = 3, kCtTextImport = 4, kCtTextExport = 5;

class CtClassicTextView final : public draw::View {
public:
    CtClassicTextView() {
        field_.setMultiline(true);
        field_.setWrap(false);
        field_.setFont(draw::FontDesc{draw::Face::Mono, 0});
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
    std::set<uint32_t> own;  // the strings that this window's Apply made (ctApplyTriggerText)
    // The caret at the start of `line` (from 1), which comes into view.
    void goToLine(int line) {
        const std::wstring& t = field_.text();
        size_t at = 0;
        for (int l = 1; l < line && at < t.size(); ++l) {
            const size_t nl = t.find(L'\n', at);
            if (nl == std::wstring::npos) break;
            at = nl + 1;
        }
        field_.model().setCaret(at);
        field_.scrollToLine(size_t(std::max(0, line - 4)));
        field_.focus();
    }
    void resized() override {
        const int noteH = scale(40), gap = scale(8);
        field_.setFrame({gutter_, 0, width(), std::max(scale(40), height() - noteH - gap)});
        note_.setFrame({0, height() - noteH, width(), height()});
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, field_.focus();  // the text has the keyboard when the window opens
        c.fill({0, 0, width(), height()}, kBg);
    }
    // The line numbers, left of the text (as it is scrolled now); the caret's line brighter. The gutter grows with the
    // number of lines.
    void paintOver(draw::Canvas& c) override {
        const std::wstring& t = field_.text();
        const int lines = 1 + int(std::count(t.begin(), t.end(), L'\n'));
        const draw::Font prev = c.setFont(c.font(draw::FontDesc{draw::Face::Mono, 0}));
        const int want = c.measure(std::to_wstring(lines)) + scale(14);
        if (want != gutter_) {  // (the next frame places the field)
            gutter_ = want;
            resized();
            invalidate();
        }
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
            c.text({0, y, f.left - scale(8), y + lineH}, std::to_wstring(i + 1), i == caretLine ? kText : kFaint, draw::kRight | draw::kMiddle);
        }
        c.setFont(prev);
    }

private:
    stardraft::kit::TextField field_;
    stardraft::kit::Label note_;
    bool focused_ = false;
    int gutter_ = 0;  // the line numbers' width (paintOver)
};

// The text of the map's triggers, as the window shows it (the lines end with \n), and the line of trigger `at` (from 1).
inline std::wstring ctTriggersText(Editor& ed, const ClassicTextNames& names, int at, int& atLine) {
    const ClassicTriggers t = ed.classicTriggers();
    const StringTable strings = ed.strings();
    std::string text;
    atLine = 1;
    for (size_t i = 0; i < t.triggers.size(); ++i) {
        if (int(i) == at) atLine = 1 + int(std::count(text.begin(), text.end(), '\n'));
        text += classicTriggersToText({t.triggers[i]}, strings, names);
    }
    return widen(text);
}

// Reads the window's text and sets the map's triggers (one undo step). False with the error shown under the text.
inline bool ctApplyTriggerText(CtClassicTextView& v, Editor& ed, const ClassicTextNames& names) {
    std::string text = narrow(v.field().text());
    const StringTable& before = ed.strings();
    StringTable strings = before;
    std::vector<ClassicTrigger> read;
    ClassicTextError err;
    if (!classicTriggersFromText(text, strings, names, read, err)) {
        v.setNote((err.line ? tr(L"Line ") + std::to_wstring(err.line) + L": " : std::wstring()) + widen(err.message), true);
        if (err.line) v.goToLine(err.line);
        return false;
    }
    ClassicTriggers t = ed.classicTriggers();  // (the bytes after the last trigger stay)
    classicKeepUnchanged(read, t.triggers, strings, names);
    t.triggers = std::move(read);
    // The strings that this window made and no trigger uses now go again (a text changed twice leaves no old string).
    for (uint32_t id = 1; id <= uint32_t(strings.size()); ++id)
        if (!strings.get(id).empty() && (id > uint32_t(before.size()) || before.get(id).empty())) v.own.insert(id);
    for (uint32_t id : v.own) {
        bool used = false;
        for (const ClassicTrigger& trig : t.triggers)
            for (const ClassicAction& a : trig.actions)
                if (a.type && (a.text == id || a.wav == id)) used = true;
        if (!used && id <= uint32_t(strings.size())) strings.set(id, "");
    }
    const size_t n = t.triggers.size();
    if (!ed.setClassicTriggers(t, &strings)) {
        v.setNote(tr(L"No change"), false);
        return true;
    }
    const std::wstring set = std::wstring(tr(L"Set classic triggers")) + L": " + std::to_wstring(n);
    v.setNote(set, false);
    setMessage(set);
    shellState().dirty = true;
    return true;
}

// Import file: the text of a file (UTF-8, else Korean or Western as the program reads map texts) in place of the
// window's. `readOnly`: the window has no OK and no Apply.
inline void ctImportTriggerText(CtClassicTextView& v, bool readOnly) {
    ShellFilePick d;
    d.title = tr(L"Import file\x2026");
    d.filters = {{tr(L"Text triggers (*.txt)"), L"*.txt"}, {tr(L"All files (*.*)"), L"*.*"}};
    const fs::path file = shellPickFile(d);
    if (file.empty()) return;
    std::ifstream in(file, std::ios::binary);
    if (!in) return v.setNote(tr(L"Could not read the file: ") + file.filename().wstring(), true);
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() >= 3 && bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) bytes.erase(0, 3);
    std::wstring text = shellCodePageText(bytes);
    std::erase(text, L'\r');
    v.field().setText(text);
    v.setNote(tr(L"Read ") + file.filename().wstring() + (readOnly ? std::wstring() : L". " + std::wstring(tr(L"OK or Apply sets the triggers."))), false);
}

// Export file: the window's text (as it is now) in a file, UTF-8 with Windows line ends.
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

// The window's parts: the view in the dialog with Import file and Export file at the left, OK, Apply and Cancel at the
// right. A read-only map (a shared map's triggers): no OK and no Apply.
inline void ctClassicTextParts(stardraft::kit::Dialog& dlg, CtClassicTextView& view, bool readOnly) {
    dlg.setContent(view);
    std::vector<stardraft::kit::DialogButton> b;
    b.push_back({tr(L"Import file\x2026"), kCtTextImport, false, false, true, 0, true});
    b.push_back({tr(L"Export file\x2026"), kCtTextExport, false, false, true, 0, true});
    if (!readOnly) {
        b.push_back({tr(L"OK"), kCtTextOk, true, false, false, 0, true});
        b.push_back({tr(L"Apply"), kCtTextApply, false, false, false, 0, true});
    }
    b.push_back({tr(readOnly ? L"Close" : L"Cancel"), kCtTextCancel, false, true, false, 0, false});
    dlg.setButtons(std::move(b));
    dlg.setResizable(true);
    dlg.setCenterOnWorkArea(true);
}

// Opens the window over `from` with the map's triggers, the caret at trigger `at` (-1: the first). `shown` is the view
// while it is open (a test reads it).
inline void ctRunClassicText(draw::View& from, int at, bool readOnly, const std::vector<ClassicAiScript>& ai, CtClassicTextView*& shown) {
    Editor& ed = *shellState().ed;
    const ClassicTextNames names = ctTextNames(ed, ai);
    CtClassicTextView view;
    int line = 1;
    view.field().setText(ctTriggersText(ed, names, at, line));
    if (readOnly) view.field().setReadOnly(true);
    const size_t count = ed.classicTriggers().triggers.size();
    view.setNote(std::to_wstring(count) + (count == 1 ? tr(L" trigger") : tr(L" triggers")) + L".", false);
    stardraft::kit::Dialog dlg;
    ctClassicTextParts(dlg, view, readOnly);
    dlg.stepped = [&](int r) {
        if (r == kCtTextImport) ctImportTriggerText(view, readOnly);
        else if (r == kCtTextExport) ctExportTriggerText(view);
        else if ((r == kCtTextOk || r == kCtTextApply) && ctApplyTriggerText(view, ed, names) && r == kCtTextOk) dlg.close(kCtTextOk);
    };
    shown = &view;
    if (at >= 0) view.goToLine(line);
    dlg.run(from, tr(L"Classic triggers as text"), draw::Point{scale(820), scale(600)});
    shown = nullptr;
}
