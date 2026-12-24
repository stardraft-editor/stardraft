// The Tiles list's walkability filter (TER-128, the portable core): which of a tile's 16 blocks (its minitiles, 8 x 8 px)
// can be walked on, the choice of the second filter box, and the pattern box under it.

// The choices of the box (TilesView::walk).
enum class TilesWalk { Any, Fully, Mostly, Partly, None, Pattern, Count };

// The blocks of a tile that can be walked on: bit y * 4 + x. A tile with no picture in the tileset: none.
uint16_t tilesWalkBits(uint16_t v) {
    const Tileset& ts = appState().ed->tileset();
    const int mega = ts.megatileFor(v);
    if (mega < 0 || size_t(mega) >= ts.minitileFlags.size()) return 0;
    uint16_t bits = 0;
    for (size_t k = 0; k < 16; ++k)
        if (ts.minitileFlags[size_t(mega)][k] & Tileset::kWalkable) bits |= uint16_t(1u << k);
    return bits;
}

int tilesWalkCount(uint16_t bits) { return std::popcount(bits); }

// Do these blocks fit the choice?
bool tilesWalkFits(uint16_t bits, TilesWalk walk, uint16_t pattern) {
    const int n = tilesWalkCount(bits);
    switch (walk) {
    case TilesWalk::Fully: return n == 16;
    case TilesWalk::Mostly: return n >= 8 && n < 16;
    case TilesWalk::Partly: return n >= 1 && n < 8;
    case TilesWalk::None: return n == 0;
    case TilesWalk::Pattern: return bits == pattern;
    default: return true;
    }
}

// The pattern box: 4 x 4 blocks. A click marks a block as walkable or takes the mark away, a drag does the same with
// the blocks it goes over. With the keyboard: the arrow keys and Space.
class TilesWalkPattern final : public draw::View {
public:
    std::function<void(uint16_t)> onChange;
    uint16_t value() const { return bits_; }
    void setValue(uint16_t bits) {
        if (bits_ != bits) bits_ = bits, invalidate();
    }
    static int cell() { return scale(20); }
    static int heightNow() { return 4 * cell() + scale(1); }
    draw::Rect cellRect(int k) const {
        const int s = cell(), x = k % 4 * s, y = k / 4 * s;
        return {x, y, x + s + scale(1), y + s + scale(1)};  // (neighbors share their line)
    }
    void paint(draw::Canvas& c) override {
        for (int k = 0; k < 16; ++k) {
            const draw::Rect r = cellRect(k);
            const bool on = bits_ >> k & 1;
            c.fill(r, on ? kAccentFill : kCtl);
            c.frame(r, kBorderStrong);
            if (on) {  // (a check mark: not the color alone)
                const int w = r.width(), h = r.height();
                const draw::Point mark[3] = {{r.left + w * 28 / 100, r.top + h * 52 / 100},
                                             {r.left + w * 44 / 100, r.top + h * 68 / 100},
                                             {r.left + w * 72 / 100, r.top + h * 34 / 100}};
                c.polyline(mark, 3, kOnText, std::max(1, scale(2)));
            }
        }
        if (hasFocus() && !pointer_) c.frame(cellRect(at_), kAccent, std::max(2, scale(2)));
        else if (hot_ >= 0) c.frame(cellRect(hot_), kAccent);
        const int x = 4 * cell() + scale(12);
        const std::wstring what = shellTr(L"Mark the walkable blocks");
        const unsigned wrap = draw::kLeft | draw::kWrap;  // (a narrow panel, a long translation)
        const int below = c.measureBox(what, std::max(1, width() - x), wrap).y;
        c.text({x, 0, width(), below}, what, kText, wrap);
        c.text({x, below + scale(2), width(), height()}, tr(L"Walkable: ") + std::to_wstring(tilesWalkCount(bits_)) + tr(L" of 16"), kDim, wrap);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int k = hit(e.pt);
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (k != hot_) hot_ = k, invalidate();
            if (down_ && k >= 0) mark(k);
            return true;
        case draw::MouseKind::Leave:
            if (hot_ >= 0) hot_ = -1, invalidate();
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button != 0 || k < 0) return false;
            down_ = pointer_ = true, to_ = !(bits_ >> k & 1);
            if (auto* h = host()) h->capture(*this, true);
            mark(k);
            return true;
        case draw::MouseKind::Up:
            if (e.button != 0 || !down_) return false;
            down_ = false;
            if (auto* h = host()) h->capture(*this, false);
            return true;
        default: return false;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.mods & (draw::kCtrl | draw::kAlt))) return false;
        const int x = at_ % 4, y = at_ / 4;
        switch (e.key) {
        case draw::Key::Left: at_ = y * 4 + std::max(0, x - 1); break;
        case draw::Key::Right: at_ = y * 4 + std::min(3, x + 1); break;
        case draw::Key::Up: at_ = std::max(0, y - 1) * 4 + x; break;
        case draw::Key::Down: at_ = std::min(3, y + 1) * 4 + x; break;
        case draw::Key::Space:
            to_ = !(bits_ >> at_ & 1);
            mark(at_);
            break;
        default: return false;
        }
        pointer_ = false;
        invalidate();
        return true;
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { pointer_ = false, invalidate(); }
    void captureLost() override { down_ = false; }
    draw::Cursor cursor(draw::Point p) override { return hit(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point p) override { return hit(p) >= 0 ? L"The list shows the tiles with exactly these walkable blocks" : L""; }
    std::wstring feedbackName(draw::Point) override { return L"the walkable pattern of the Tiles list"; }

private:
    static int hit(draw::Point p) {
        const int s = cell();
        return p.x >= 0 && p.y >= 0 && p.x < 4 * s && p.y < 4 * s ? p.y / s * 4 + p.x / s : -1;
    }
    void mark(int k) {
        const uint16_t now = uint16_t(to_ ? bits_ | 1u << k : bits_ & ~(1u << k));
        at_ = k;
        if (now == bits_) return;
        bits_ = now;
        invalidate();
        if (onChange) onChange(bits_);
    }
    uint16_t bits_ = 0;
    int at_ = 0, hot_ = -1;  // the block of the keyboard, and under the mouse
    bool down_ = false, to_ = false, pointer_ = false;  // a drag, and what it makes of the blocks
};
