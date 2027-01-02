// The Log (bottom of the window; View > Panels > Log, Ctrl+M): everything the status bar said, euddraft's build output and the
// start-up checks, newest last. Collapsed it is one line: the latest message. It opens by itself on an error. A drag on
// its bar changes its height (gDock.logH), also from collapsed; below 12 pixels of lines it collapses. A click on the bar
// opens or closes it; it opens to its height from before it closed, but at least 4 lines. The model and its view are portable; the
// Windows program keeps its own panel (main.cpp's LogView, with the native edit) until the SDL program replaces it. The
// host places the view (computeLayout's log slot, logPaneHeight).

struct LogState {
    std::wstring text;  // the lines, each "hh:mm:ss  " (and "ERROR  ") before it, newest last
    std::wstring latest, latestTime;  // the latest line and when (hh:mm)
    std::chrono::steady_clock::time_point latestAt{};  // then (an older line shows dim: not a message from now)
    bool latestError = false, expanded = false;
    int errors = 0;
    std::vector<std::pair<std::wstring, int>> stops;  // the lines where the running game stopped (game_watch.inc), and their lines of generated/triggers.eps
    size_t buildAt = 0;  // where the newest build's lines start in `text` (an older build's line numbers are of other code)
    bool sizing = false;  // the mouse is down on its bar: a drag changes the height
    bool moved = false;   // the mouse moved after it went down (not a click)
    bool wasExpanded = false;  // open when the mouse went down
    int grabY = 0, grabH = 0, grabLogH = 0;
};

// 96-dpi pixels: the bar, and the open Log's least height (the bar and 12 pixels of lines; a drag below it collapses).
constexpr int kLogBarH = 24, kLogMinH = kLogBarH + 12;
LogState& logState() {
    static LogState s;
    return s;
}

// Adds a line with its time. False when it is not added: empty, or the same message again (an error is always added).
// The newest half stays when the text gets long. `quiet`: only in the open Log, not the latest message of its bar (a
// fact for a report, such as the video card, that is not news for the user).
bool logAdd(LogState& s, const std::wstring& line, bool error, bool quiet = false) {
    if (line.empty() || (!error && line == s.latest)) return false;
    if (s.text.size() > 400000) {
        const size_t cut = s.text.find(L'\n', s.text.size() / 2);
        const std::wstring note = tr(L"(older lines dropped)") + std::wstring(L"\n");
        const size_t kept = cut == std::wstring::npos ? s.text.size() : cut + 1;
        s.buildAt = note.size() + (s.buildAt > kept ? s.buildAt - kept : 0);
        s.text = note + s.text.substr(kept);
    }
    const std::time_t now = std::time(nullptr);
    const std::tm* t = std::localtime(&now);
    wchar_t stamp[16] = L"", hm[8] = L"";
    if (t) std::swprintf(stamp, 16, L"%02d:%02d:%02d  ", t->tm_hour, t->tm_min, t->tm_sec), std::swprintf(hm, 8, L"%02d:%02d", t->tm_hour, t->tm_min);
    s.text += stamp + std::wstring(error ? L"ERROR  " : L"") + tr(line.c_str()) + L"\n";  // (the program's language; a crash report's lines stay English)
    if (quiet && !error) return true;
    s.latest = line, s.latestError = error;
    s.latestTime = hm, s.latestAt = std::chrono::steady_clock::now();
    if (error) ++s.errors;
    return true;
}

// Empties the Log. The next message is added also when it is the same as the last one.
void logClear(LogState& s) {
    s.text.clear(), s.latest.clear(), s.latestTime.clear();
    s.latestError = false, s.errors = 0, s.buildAt = 0;
}

bool trigCodeLineKnown(int line);  // (views_triggers_help.inc)
bool trigShowCodeLine(int line);
// The newest build's lines that name a line of the triggers' code that a trigger made (PRJ-129): links.
struct LogLink {
    size_t start = 0, length = 0;
    int line = 0;  // of generated/triggers.eps
};
std::vector<LogLink> logLinks(const LogState& s) {
    std::vector<LogLink> out;
    for (size_t at = s.buildAt; (at = s.text.find(L"triggers", at)) != std::wstring::npos;) {
        const size_t nl = s.text.rfind(L'\n', at), from = nl == std::wstring::npos ? 0 : nl + 1, to = std::min(s.text.find(L'\n', at), s.text.size());
        at = to;
        const int line = stardraft::triggerErrorLine(narrow(s.text.substr(from, to - from)));
        if (!trigCodeLineKnown(line)) continue;
        size_t start = std::min(from + 10, to);  // (after "hh:mm:ss  " and "ERROR  ")
        if (s.text.compare(start, 7, L"ERROR  ") == 0) start += 7;
        start = std::min(s.text.find_first_not_of(L' ', start), to);
        if (start < to) out.push_back({start, to - start, line});
    }
    for (const auto& [text, line] : s.stops)
        for (size_t at = s.buildAt; trigCodeLineKnown(line) && (at = s.text.find(text, at)) != std::wstring::npos; at += text.size()) out.push_back({at, text.size(), line});
    std::sort(out.begin(), out.end(), [](const LogLink& a, const LogLink& b) { return a.start < b.start; });
    return out;
}

void logLinkStop(const std::wstring& text, int line) {
    auto& stops = logState().stops;
    std::erase_if(stops, [&](const auto& s) { return s.first == text; });
    stops.push_back({text, line});
}
void logClearStops() { logState().stops.clear(); }

// The Log's height in the window: the bar when it is closed; open, the height that the user dragged, but the workspace
// keeps at least 200 pixels (with the top bar, the tabs and the status bar above and below it).
int logPaneHeight(int clientH, int topBarH, int tabsH, int statusH) {
    const LogState& s = logState();
    if (!s.expanded) return scale(kLogBarH);
    const int room = clientH - topBarH - tabsH - statusH - scale(200);
    return std::clamp(scale(gDock.logH), scale(kLogMinH), std::max(scale(kLogMinH), room));
}

// The Log's view: the bar (the toggle, "Log", the error count, the time and the latest line) and, open, a button that
// clears the Log and the lines in a read-only text (select and copy them). A line that is wider than the Log wraps; its
// following lines start right of the time.
// Timeline at the right end of the Log's bar, under the strip that it opens and closes (VIEW-91): the way in that shows
// without a menu. A chevron and its name, as the Log's own.
class TimelineTab final : public draw::View {
public:
    int preferredWidth(draw::Canvas& c) const { return scale(8 + 16 + 6) + c.measure(tr(L"Timeline")) + scale(10); }
    void paint(draw::Canvas& c) override {
        const draw::Color col = timelineWanted() || hot_ ? kText : kDim;
        c.icon({scale(8), 0, scale(24), height()}, int(timelineWanted() ? UiIcon::ChevronDown : UiIcon::ChevronUp), col, scale(16));
        c.text({scale(30), 0, width(), height()}, tr(L"Timeline"), col, draw::kMiddle);
        if (keyFocus_ && hasFocus()) paintFocusOutline(c, {scale(2), scale(2), width() - scale(2), height() - scale(2)});
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            if (const bool hot = e.kind == draw::MouseKind::Move; hot != hot_) hot_ = hot, invalidate();
            return true;
        }
        if (e.button != 0 || (e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick && e.kind != draw::MouseKind::Up)) return false;
        keyFocus_ = false;
        if (e.kind != draw::MouseKind::Up) timelineToggle(), invalidate();
        return true;
    }
    bool focusable() const override { return visible(); }
    bool focusOnClick() const override { return false; }
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool) override { keyFocus_ = true, invalidate(); }
    bool key(const draw::KeyEvent& e) override {
        if (!pressKey(e)) return false;
        keyFocus_ = true;
        pressFromKeys([this] { timelineToggle(), invalidate(); });
        return true;
    }
    std::wstring focusedItem() const override { return keyFocus_ ? L"Timeline" : L""; }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    std::wstring tip(draw::Point) override { return timelineHistory() ? std::wstring() : tr(L"Keep the map's edits and play them back"); }

private:
    bool hot_ = false, keyFocus_ = false;
};

class LogPaneView final : public draw::View {
public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the Log"; }
    LogPaneView() {
        text_.setMultiline(true), text_.setHangingIndent(10), text_.setReadOnly(true), text_.setPlain(true);  // (10: "hh:mm:ss  ")
        text_.setFont({draw::Face::Mono, 0});
        add(text_, draw::Rect(0, 0, 0, 0));
        text_.setVisible(false);
        text_.onLink = [this](size_t start) {
            for (const LogLink& l : links_)
                if (l.start == start) {
                    if (!trigShowCodeLine(l.line)) setMessage(L"The trigger of this error no longer exists");
                    return;
                }
        };
        add(timeline_, draw::Rect(0, 0, 0, 0));
        timeline_.setVisible(false);
        clear_.onClick = [this] { clear(); };
        add(clear_, draw::Rect(0, 0, 0, 0));
        clear_.setVisible(false);
    }
    ~LogPaneView() override { remove(clear_), remove(timeline_), remove(text_); }

    // Takes out all lines, the count of errors and the latest message (a crash report keeps its own last lines).
    void clear() {
        logClear(logState());
        text_.setText(L"");
        linksAgain();
        clear_.setEnabled(false);
        invalidate();
    }

    // Timeline shows for a map in the Map workspace (the host places the panes).
    void setTimeline(bool on) {
        if (timeline_.visible() != on) timeline_.setVisible(on), invalidate();
    }

    // The text again (a line was added) and the bar.
    void changed() {
        LogState& s = logState();
        if (text_.text() != s.text) text_.setText(s.text);  // (the caret at the end: the newest lines in view)
        linksAgain();
        clear_.setEnabled(!s.text.empty());
        dimLater();
        invalidate();
    }
    // Opens or closes the Log (the host places the panes again).
    // Opened not by a drag (a click on the bar, View > Panels > Log, an error), it has its height from before it closed, but at
    // least 4 lines.
    void setExpanded(bool on) {
        LogState& s = logState();
        if (s.expanded == on) return;
        s.expanded = on;
        if (on && !s.sizing) gDock.logH = std::clamp(gDock.logH, fourLinesH(), 1200);
        text_.setVisible(on), clear_.setVisible(on);
        clear_.setEnabled(!s.text.empty()), clear_.setTip(tr(L"Clear the Log"));
        if (on) text_.setText(s.text), linksAgain();
        shellRelayout();
    }
    bool expanded() const { return logState().expanded; }

    void resized() override {
        const int bar = scale(24);
        text_.setFrame(draw::Rect(scale(6), bar + scale(2), std::max(scale(6), width() - scale(4)), std::max(bar + scale(2), height())));
    }
    void paint(draw::Canvas& c) override {
        const LogState& s = logState();
        const int w = width(), bar = scale(24);
        c.fill({0, 0, w, height()}, kBg);  // (the lines' background)
        c.fill({0, 0, w, bar}, kPanel);
        c.fill({0, 0, w, 1}, kBorder);  // the line at the top
        // A chevron from the icon set: down closes the log, up opens it.
        c.icon({scale(8), 0, scale(24), bar}, int(s.expanded ? UiIcon::ChevronDown : UiIcon::ChevronUp), kDim, scale(16));
        int x = std::max(scale(80), scale(30) + c.measure(tr(L"Log")) + scale(10)), end = w - scale(10);  // (longer in other languages)
        const int label = x;
        c.text({scale(30), 0, x, bar}, tr(L"Log"), kDim, draw::kMiddle);
        if (timeline_.visible()) {
            const int tw = timeline_.preferredWidth(c);
            timeline_.setFrame({w - tw, scale(1), w, bar});
            end = w - tw - scale(12);
        }
        if (clear_.visible()) {
            clear_.setFrame({end - scale(20), scale(2), end, scale(22)});
            end -= scale(20 + 8);
        }
        if (s.errors) {
            const std::wstring e = std::to_wstring(s.errors) + tr(s.errors == 1 ? L" error" : L" errors");
            c.text({x, 0, x + scale(90), bar}, e, kBad, draw::kMiddle);
            x += scale(90);
        }
        if (!s.latestTime.empty()) {  // its time, small and dim: a log line (the status bar says what is now)
            c.text({x, 0, x + scale(44), bar}, s.latestTime, kFaint, draw::kMiddle);
            x += scale(44);
        }
        const bool fresh = std::chrono::steady_clock::now() - s.latestAt < std::chrono::seconds(10);  // older: dim
        c.text({x, 0, end, bar}, s.latest, s.latestError ? kBad : fresh ? kText : kDim, draw::kMiddle | draw::kEllipsis);
        if (keyFocus_ && hasFocus()) paintFocusOutline(c, {scale(2), scale(2), label, bar - scale(2)});  // (the chevron and "Log")
    }

    // The keyboard: the bar is one Tab stop; Enter and Space open or close the Log.
    bool focusable() const override { return true; }
    bool focusOnClick() const override { return false; }  // (a click leaves the keyboard where it is)
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool) override { keyFocus_ = true, invalidate(); }
    bool key(const draw::KeyEvent& e) override {
        if (!hasFocus() || !pressKey(e)) return false;  // (not a key of the Log's text)
        keyFocus_ = true;
        pressFromKeys([this] { setExpanded(!expanded()); });
        return true;
    }
    std::wstring focusedItem() const override { return keyFocus_ ? (expanded() ? L"Log (open)" : L"Log") : L""; }
    bool mouse(const draw::MouseEvent& e) override {
        LogState& s = logState();
        // The window's coordinates: the panel moves as it grows.
        const int y = e.pt.y + origin().y;
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (s.sizing) {
                if (!s.moved && std::abs(y - s.grabY) < scale(3)) return true;  // (a click, not yet a drag)
                s.moved = true;
                const int h = (s.grabH - (y - s.grabY)) * 96 / int(std::max(1u, shellDpi()));
                if (h < kLogMinH) {  // below the bar and 12 pixels of lines: collapsed
                    setExpanded(false);
                } else {
                    const int logH = std::min(h, 1200);
                    const bool changed = logH != gDock.logH;
                    gDock.logH = logH;
                    if (!s.expanded) setExpanded(true);
                    else if (changed) shellRelayout();
                }
            }
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button != 0) return false;
            keyFocus_ = false;
            if (e.pt.y < scale(kLogBarH)) {  // the bar: a drag changes the height, a click opens or closes the Log
                s.sizing = true, s.moved = false, s.wasExpanded = s.expanded;
                s.grabY = y, s.grabH = height(), s.grabLogH = gDock.logH;
                // (the mouse stays here until it goes up: the up must not click the view the panel uncovers)
                if (draw::Host* h = host()) h->capture(*this, true);
            }
            return true;
        case draw::MouseKind::Up:
            if (e.button != 0) return false;
            if (s.sizing) {
                const bool click = !s.moved;
                endDrag();
                if (draw::Host* h = host()) h->capture(*this, false);
                if (click) setExpanded(!s.wasExpanded);
            }
            return true;
        default: return false;
        }
    }
    draw::Cursor cursor(draw::Point p) override {
        return logState().sizing || p.y < scale(kLogBarH) ? draw::Cursor::SizeNS : draw::Cursor::Arrow;
    }
    void captureLost() override { endDrag(); }  // the drag ends (the mouse went up, or the system took the mouse)

    stardraft::kit::TextField& lines() { return text_; }

private:
    void linksAgain() {
        std::vector<LogLink> links = logLinks(logState());
        if (links.empty() && links_.empty()) return;
        links_ = std::move(links);
        std::vector<stardraft::kit::Span> spans;
        for (const LogLink& l : links_) spans.push_back({.start = l.start, .length = l.length, .color = kAccent, .link = true});
        text_.setSpans(std::move(spans));
    }
    std::vector<LogLink> links_;
    // 96-dpi pixels: the bar and 4 lines of the text (the least height that a click or View > Panels > Log opens to).
    int fourLinesH() const {
        const int line = text_.lineHeight() > 0 ? text_.lineHeight() * 96 / int(std::max(1u, shellDpi())) : 16;
        return kLogBarH + 2 + 4 * line + 6;
    }
    // The drag on the bar ends: open, the height is kept; collapsed, the height from before the drag stays (a click on the
    // bar and View > Panels > Log open the Log to it).
    void endDrag() {
        LogState& s = logState();
        if (!std::exchange(s.sizing, false) || !s.moved) return;
        if (s.expanded) gDock.logH = std::clamp(height() * 96 / int(std::max(1u, shellDpi())), kLogMinH, 1200);
        else gDock.logH = std::clamp(s.grabLogH, kLogMinH, 1200);
        saveDock();
    }
    // The latest line turns dim 10.5 seconds after it came (a message from before is not "now").
    void dimLater() {
        draw::Host* h = host();
        if (!h) return;
        if (dimTimer_) h->cancelTimer(dimTimer_);
        dimTimer_ = h->timer(10500, [this] {
            dimTimer_ = 0;
            invalidate();
        });
    }
    stardraft::kit::TextField text_;
    TimelineTab timeline_;
    stardraft::kit::IconButton clear_{stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Delete)), stardraft::kit::IconStyle::Bare, L"", nullptr};
    int dimTimer_ = 0;
    bool keyFocus_ = false;  // the focus came from Tab: the outline shows
};
