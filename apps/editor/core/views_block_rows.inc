// How a block looks and what it does in each list of blocks: the Triggers pane (core/views_triggers_pane.inc), Classic triggers
// (core/views_classic_triggers.inc), Dynamic triggers (sdl_dynamic_triggers.inc), the Briefing (core/views_briefing_page.inc), AI
// scripts (core/views_ai_scripts.inc), a mission's choices (core/views_mod_rows.inc), animation steps (sdl_script_blocks.inc) and
// unit effects (core/views_mod_effects.inc). Here: a block's box with the grip, the color at its left and the chips of its
// values; its buttons' tooltips; its menu; the scroll at the list's edges while a block is dragged (the drag itself:
// kitui::ItemDrag). The sizes are the Triggers pane's, and follow its compact rows (TRG-206).

bool shellPopupMenuAt(draw::View& from, draw::Point at, std::vector<stardraft::kit::MenuItem> items, const std::wstring& on, stardraft::kit::MenuOptions opts);  // (the host)

const COLORREF &kTrigBlue = kAccent, &kTrigRed = kBad, &kTrigAmber = kWarn;
// The trigger editor's own colors, for each theme: purple (events), a sentence's words, If / While blocks (a warm
// ground and line), the "condition" and "Else" labels inside them.
COLORREF trigPurple() { return gLightTheme ? RGB(128, 56, 200) : RGB(190, 120, 255); }
COLORREF trigWords() { return gLightTheme ? kText : RGB(176, 206, 236); }
COLORREF trigContainerFill() { return gLightTheme ? RGB(250, 245, 232) : RGB(46, 42, 32); }
COLORREF trigContainerLine() { return gLightTheme ? RGB(200, 170, 110) : RGB(120, 100, 60); }
COLORREF trigConditionLabel() { return gLightTheme ? RGB(140, 98, 0) : RGB(220, 184, 104); }
COLORREF trigElseLabel() { return gLightTheme ? RGB(178, 64, 44) : RGB(224, 140, 120); }

namespace blockrows {

inline RECT toRect(draw::Rect r) { return {r.left, r.top, r.right, r.bottom}; }

inline int pad() { return scale(gDock.triggersCompact ? 2 : 9); }        // above and below a block's sentence
inline int gap() { return scale(gDock.triggersCompact ? 1 : 5); }        // under a block, before its lists
inline int listGap() { return scale(gDock.triggersCompact ? 1 : 4); }    // under a block and its lists
inline int addH() { return scale(gDock.triggersCompact ? 22 : 30); }     // the add row under a list
inline int addGap() { return scale(gDock.triggersCompact ? 3 : 6); }
inline int labelH() { return scale(gDock.triggersCompact ? 20 : 24); }   // the name of a block's list (Then, Else)
inline int lineH() { return scale(22); }                                 // a line of a sentence
inline int textX() { return scale(26); }                                 // from the block's left edge
inline int listX() { return scale(28); }                                 // a block's own list, from its left edge

inline void roundRect(draw::Canvas& c, RECT r, COLORREF fill, COLORREF line) { c.roundBox(r, fill, line, float(scale(stardraft::kit::kRadius))); }

struct Face {
    bool on = false, hot = false, moving = false, dim = false, error = false;
    bool container = false;  // it holds blocks of its own
    bool note = false;       // a comment: no box of its own, so that it reads as a note between the blocks
    COLORREF color = 0;      // the stripe at its left
    bool grip = true;        // it can be dragged
    bool stop = false;       // the game stopped here: the error's line also when it is selected
};
inline void drawFace(draw::Canvas& c, RECT head, const Face& f) {
    const COLORREF border = f.stop ? kTrigRed : f.on ? kTrigBlue : f.error ? kTrigRed : kBorder;
    if (f.note && !f.on && !f.moving) roundRect(c, head, kBg, f.hot || f.error ? border : kBg);
    else roundRect(c, head, f.moving ? kCtlDown : f.on ? kSel : f.container ? trigContainerFill() : kCtl, f.container && !f.on && !f.error ? trigContainerLine() : border);
    // The drag handle: on the row under the mouse, centered on the first line of the sentence (12 px high).
    if (f.grip && (f.on || f.hot || f.moving)) kitpaint::drawGrip(c, head.left + scale(7), head.top + pad() + scale(11 - 6), f.on);
    const int in = scale(gDock.triggersCompact ? 3 : 5);
    if (!f.dim && !f.note) c.fill({head.left + scale(2), head.top + in, head.left + scale(4), head.bottom - in}, f.color);
}
// The line at the left of a block's own lists, from under its box to `bottom`.
inline void drawListLine(draw::Canvas& c, int x, int top, int bottom, bool on) { c.fill({x + scale(10), top, x + scale(12), bottom}, on ? kTrigBlue : trigContainerLine()); }
inline void drawDropMark(draw::Canvas& c, int x, int w, int y) { kitpaint::drawDropLine(c, x, x + w, y - scale(2)); }
// The place of a block's buttons, at the right of its first line (kitpaint::rowActionRect).
inline RECT actionLine(RECT head) { return {head.left, head.top + pad() - scale(2), head.right - scale(4), head.top + pad() + scale(24)}; }

// A value's chip in a sentence, `r` as high as its line. `bad`: a value to fix.
inline int chipPad() { return scale(5); }
inline int chipIconW() { return scale(20); }
inline int chipWidth(int textW, bool icon, int most) { return std::min(textW + 2 * chipPad() + (icon ? chipIconW() : 0), most); }
inline void drawChip(draw::Canvas& c, RECT r, bool over, bool dim, bool bad, bool focused) {
    kitpaint::drawChipFace(c, {r.left, r.top + scale(2), r.right, r.bottom - scale(2)}, over, dim, bad, focused);
}
// A part of a sentence: words, or a value that a click changes.
struct Part {
    std::wstring text;
    std::function<void(draw::Rect)> edit;
    draw::Image icon = {};
    bool bold = false;
    std::function<void(int)> step = {};  // the wheel: 1 is up
    bool room = false;                   // the caller draws the icon
    bool line = false;                   // it begins a line
};
// The sentence from (x0, y0), as wide as `w`: words and chips, on as many lines as it needs. `word(part, rect, text)` and `chip(part, rect)` draw
// one. Returns its height.
template <class P, class Word, class Chip>
int sentence(draw::Canvas& c, const std::vector<P>& all, int x0, int y0, int w, Word word, Chip chip) {
    int x = x0, y = y0;
    const auto place = [&](int pw) {
        if (x > x0 && x + pw > x0 + w) x = x0, y += lineH();
        const draw::Rect r{x, y, x + pw, y + lineH()};
        return x += pw, r;
    };
    for (const P& p : all) {
        if (p.line && x > x0) x = x0, y += lineH();
        const draw::Font was = p.bold ? c.setFont(c.font([] { draw::FontDesc d; d.bold = true; return d; }())) : draw::Font{};
        if (p.edit) {
            chip(p, place(chipWidth(c.measure(p.text), p.icon || p.room, w)));
            x += c.measure(L" ");
        } else {
            for (size_t from = 0; from < p.text.size();) {
                const size_t to = std::min(p.text.find(L' ', from), p.text.size());
                const std::wstring t = p.text.substr(from, to - from);
                if ((t == L"," || t == L":" || t == L")") && x > x0) x -= c.measure(L" ");
                word(p, place(std::min(c.measure(t), w)), t);
                x += c.measure(L" "), from = to + 1;
            }
        }
        if (p.bold) c.setFont(was);
    }
    return y + lineH() - y0;
}
inline void drawChipIcon(draw::Canvas& c, RECT r, const draw::Image& icon) {
    c.fitted(icon, {r.left + chipPad() - scale(1), r.top + scale(3), r.left + chipPad() + scale(17), r.bottom - scale(3)});
}

// The tooltips of a block's buttons, in their order: turn on or off, duplicate, delete.
inline std::wstring tipToggle(bool off) { return tr(off ? L"Turn on" : L"Turn off"); }
inline std::wstring tipDuplicate() { return tipKey(L"Duplicate", ID_EDIT_DUPLICATE); }
inline std::wstring tipDelete() { return tipKey(L"Delete", ID_EDIT_DELETE); }

inline stardraft::kit::MenuItem menuItem(const std::wstring& label, UiIcon icon, std::function<void()> run, bool enabled = true, const std::wstring& keys = L"") {
    stardraft::kit::MenuItem m;
    m.label = label, m.icon = int(icon), m.enabled = enabled, m.run = std::move(run), m.shortcut = keys;
    return m;
}
inline stardraft::kit::MenuItem menuLine() {
    stardraft::kit::MenuItem m;
    m.separator = true;
    return m;
}
// The part of the right-click menu that all blocks have, after a block's own items. An item that cannot run now has no
// function, and shows dim. A list whose blocks cannot be turned off leaves `toggles` false.
struct MenuDo {
    std::function<void()> cut, copy, paste, duplicate, toggle, up, down, remove;
    bool off = false, toggles = true;
};
inline void addMenu(std::vector<stardraft::kit::MenuItem>& items, MenuDo d) {
    const auto put = [&](const wchar_t* label, UiIcon icon, std::function<void()>& run, const std::wstring& keys) {
        const bool can = run != nullptr;
        items.push_back(menuItem(tr(label), icon, std::move(run), can, keys));
    };
    if (!items.empty()) items.push_back(menuLine());
    put(L"Cut", UiIcon::Cut, d.cut, keymapMenuText(ID_EDIT_CUT));
    put(L"Copy", UiIcon::Copy, d.copy, keymapMenuText(ID_EDIT_COPY));
    put(L"Paste", UiIcon::Paste, d.paste, keymapMenuText(ID_EDIT_PASTE));
    put(L"Duplicate", UiIcon::Duplicate, d.duplicate, keymapMenuText(ID_EDIT_DUPLICATE));
    items.push_back(menuLine());
    if (d.toggles) put(d.off ? L"Turn on" : L"Turn off", UiIcon::Power, d.toggle, L"");
    put(L"Move up", UiIcon::MoveUp, d.up, L"Alt+Up");
    put(L"Move down", UiIcon::MoveDown, d.down, L"Alt+Down");
    items.push_back(menuLine());
    put(L"Delete", UiIcon::Delete, d.remove, keymapMenuText(ID_EDIT_DELETE));
}

// The scroll of a list while a block is dragged near its top or bottom edge, also when the mouse is still: call `at` on each move
// of the drag. `by(d)` finds the drop place again, scrolls by `d` pixels, and is false when the drag ended or the list does not
// scroll further. The nearer to the edge, the faster.
class EdgeScroll {
public:
    void at(draw::View& v, int y, int top, int bottom, std::function<bool(int)> by) {
        const int zone = std::min(scale(28), std::max(1, (bottom - top) / 4)), most = scale(14);
        const int over = y < top + zone ? y - (top + zone) : y > bottom - zone ? y - (bottom - zone) : 0;
        step_ = over ? std::clamp(over / 2 + (over < 0 ? -1 : 1), -most, most) : 0;
        by_ = std::move(by);
        if (step_ && !waits_) wait(v);
    }

private:
    void wait(draw::View& v) {
        draw::Host* h = v.host();
        if (!h) return;
        waits_ = true;
        h->timer(30, [this, view = &v, alive = std::weak_ptr<int>(alive_)] {
            if (alive.expired()) return;
            waits_ = false;
            const auto by = by_;  // (the call may start another drag's scroll)
            if (step_ && by && by(step_)) wait(*view);
        });
    }
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
    std::function<bool(int)> by_;
    int step_ = 0;
    bool waits_ = false;
};

}  // namespace blockrows
