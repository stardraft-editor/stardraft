// How a block looks: a condition or an action of a trigger (core/views_triggers_pane.inc, and the Classic triggers page:
// core/views_classic_triggers.inc), and a row of a mission's choices and of what its
// players can use (core/views_mod_rows.inc). Its box with the grip, the color at its left and the chips of its values; the sizes are the
// Triggers pane's, and follow its compact rows (TRG-206).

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

inline int pad() { return scale(gDock.triggersCompact ? 2 : 9); }        // above and below a block's sentence
inline int gap() { return scale(gDock.triggersCompact ? 1 : 5); }        // under a block, before its lists
inline int listGap() { return scale(gDock.triggersCompact ? 1 : 4); }    // under a block and its lists
inline int addH() { return scale(gDock.triggersCompact ? 22 : 30); }     // the add row under a list
inline int addGap() { return scale(gDock.triggersCompact ? 3 : 6); }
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
};
inline void drawFace(draw::Canvas& c, RECT head, const Face& f) {
    const COLORREF border = f.on ? kTrigBlue : f.error ? kTrigRed : kBorder;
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

}  // namespace blockrows
