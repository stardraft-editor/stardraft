// How a block looks: a condition or an action of a trigger (core/views_triggers_pane.inc), and a row of a mission's choices and of what its
// players can use (core/views_mod_rows.inc). Its box with the grip, the color at its left and the chips of its values; the sizes are the
// Triggers pane's, and follow its compact rows (TRG-206).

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
};
inline void drawFace(draw::Canvas& c, RECT head, const Face& f) {
    const COLORREF border = f.on ? kTrigBlue : f.error ? kTrigRed : kBorder;
    if (f.note && !f.on && !f.moving) roundRect(c, head, kBg, f.hot || f.error ? border : kBg);
    else roundRect(c, head, f.moving ? kCtlDown : f.on ? kSel : f.container ? trigContainerFill() : kCtl, f.container && !f.on && !f.error ? trigContainerLine() : border);
    // The drag handle: on the row under the mouse, centered on the first line of the sentence (12 px high).
    if (f.on || f.hot || f.moving) kitpaint::drawGrip(c, head.left + scale(7), head.top + pad() + scale(11 - 6), f.on);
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
inline void drawChipIcon(draw::Canvas& c, RECT r, const draw::Image& icon) {
    c.fitted(icon, {r.left + chipPad() - scale(1), r.top + scale(3), r.left + chipPad() + scale(17), r.bottom - scale(3)});
}

}  // namespace blockrows
