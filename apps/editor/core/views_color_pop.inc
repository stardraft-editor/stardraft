// The player color picker (portable, core.inc): the colors of paletteColors() as squares in a pop-out: the game's own player
// colors first, a line, then the others, one family after the other. A click or Enter picks, the arrows move, Esc closes. The name of the color under the mouse (or the keys) is under them.
// Map properties (core/views_players.inc) and the block Change player color (core/triggers_values.inc) open it through
// pickPlayerColor (sdl_triggers.inc).

bool pickPlayerColor(draw::Point at, int current, int& picked, int* advance = nullptr);  // (at: a point of the main window; the numbers: PaletteColor::index)

// A color's name in the program's language ("Green 3": the family is translated).
std::wstring paletteColorName(const stardraft::PaletteColor& c) {
    const size_t digit = c.name.find_first_of("0123456789");
    if (digit == std::string::npos) return tr(widen(c.name));
    return tr(widen(c.name.substr(0, digit - 1))) + L" " + widen(c.name.substr(digit));
}

class PlayerColorPopView final : public draw::View {
public:
    explicit PlayerColorPopView(int current) : colors_(stardraft::paletteColors()) {
        for (size_t i = 0; i < colors_.size(); ++i) {
            const bool family = i && colors_[i].family != colors_[i - 1].family;
            if (family || (i && cells_.back().x + 1 == kColumns)) cells_.push_back({0, cells_.back().y + 1});
            else cells_.push_back(i ? draw::Point{cells_.back().x + 1, cells_.back().y} : draw::Point{0, 0});
            if (colors_[i].index == current) now_ = at_ = int(i);
        }
    }
    std::function<void()> onDone;
    int picked() const { return picked_; }  // (-1: closed)
    int advance() const { return advance_; }  // Tab: 1, Shift+Tab: -1
    draw::Point outerSize() const { return {2 * pad() + kColumns * pitch() - gap(), 2 * pad() + (cells_.back().y + 1) * pitch() + split() + scale(20)}; }

    bool focusable() const override { return true; }
    draw::Cursor cursor(draw::Point p) override { return hit(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        const int line = pad() + standardRows() * pitch() - gap() + (split() + gap()) / 2;
        c.fill({pad(), line, width() - pad(), line + 1}, kBorder);
        for (int i = 0; i < int(colors_.size()); ++i) {
            const draw::Rect r = cell(i);
            const uint32_t v = colors_[size_t(i)].rgb;
            c.roundBox(r, draw::rgb(int(v >> 16), int(v >> 8 & 255), int(v & 255)), kBorder, float(scale(3)));
            if (i == now_ || i == at_) c.roundBox({r.left - 2, r.top - 2, r.right + 2, r.bottom + 2}, draw::kNone, i == at_ ? kText : kAccent, float(scale(4)));
        }
        if (at_ >= 0) c.text({pad(), height() - pad() - scale(18), width() - pad(), height() - pad() + scale(2)}, paletteColorName(colors_[size_t(at_)]), kText, draw::kMiddle | draw::kEllipsis);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int i = hit(e.pt);
        if (e.kind == draw::MouseKind::Move && i >= 0 && i != at_) at_ = i, keyed_ = false, invalidate();
        if (e.kind == draw::MouseKind::Down && !e.button && i >= 0) choose(i);
        return true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.mods && !(e.key == draw::Key::Tab && e.mods == draw::kShift))) return false;
        const int n = int(colors_.size());
        switch (e.key) {
        case draw::Key::Escape: finish(); return true;
        case draw::Key::Enter:
        case draw::Key::Space:
            if (at_ >= 0) choose(at_);
            return true;
        case draw::Key::Tab:  // (in a block: the next value, Shift+Tab: the one before; only a color that the keys went to is picked)
            advance_ = e.mods & draw::kShift ? -1 : 1;
            if (keyed_ && at_ >= 0) choose(at_);
            else finish();
            return true;
        case draw::Key::Left: at_ = std::max(0, at_ - 1); break;
        case draw::Key::Right: at_ = std::min(n - 1, at_ + 1); break;
        case draw::Key::Home: at_ = 0; break;
        case draw::Key::End: at_ = n - 1; break;
        case draw::Key::Up: row(-1); break;
        case draw::Key::Down: row(1); break;
        default: return false;
        }
        keyed_ = true;
        invalidate();
        return true;
    }

private:
    static constexpr int kColumns = 16;
    static int pad() { return scale(10); }
    static int gap() { return scale(4); }
    static int pitch() { return scale(24); }
    static int split() { return scale(10); }  // between the standard colors and the others
    int standardRows() const {
        int rows = 0;
        for (size_t i = 0; i < cells_.size() && colors_[i].family == stardraft::kStandardColor; ++i) rows = cells_[i].y + 1;
        return rows;
    }
    draw::Rect cell(int i) const {
        const int x = pad() + cells_[size_t(i)].x * pitch(), y = pad() + cells_[size_t(i)].y * pitch() + (colors_[size_t(i)].family == stardraft::kStandardColor ? 0 : split());
        return {x, y, x + pitch() - gap(), y + pitch() - gap()};
    }
    int hit(draw::Point p) const {
        for (int i = 0; i < int(cells_.size()); ++i)
            if (cell(i).contains(p)) return i;
        return -1;
    }
    // The row above or below: the color in this column, or the row's last one.
    void row(int dir) {
        if (at_ < 0) return void(at_ = 0);
        const draw::Point from = cells_[size_t(at_)];
        int best = -1;
        for (int i = 0; i < int(cells_.size()); ++i)
            if (cells_[size_t(i)].y == from.y + dir && cells_[size_t(i)].x <= from.x) best = i;
        if (best >= 0) at_ = best;
    }
    void choose(int i) { picked_ = colors_[size_t(i)].index, finish(); }
    void finish() {
        if (onDone) onDone();
    }
    const std::vector<stardraft::PaletteColor>& colors_;
    std::vector<draw::Point> cells_;  // each color's column and row
    int now_ = -1, at_ = -1, picked_ = -1, advance_ = 0;
    bool keyed_ = false;  // the keys moved at_, not the mouse
};
