// Floating cards: the program's own panels over the map in the main window (the Display card, Symmetry options, the
// Mining simulation, Measure, a trigger value's pick), in place of the system's tool windows. Each card has a header
// with its title, which moves it (it stays in the map's area; it does not dock), and a quiet close button; Esc closes it
// too. The content is a view of its own under the header, with the same look in each card (SHL-122): pad() at its
// edges, and its groups under kitpaint::drawSectionHeader (the name and a line under it). The cards are the main window's last children (over the map and the pies); the layout
// gives them the map's area (floatingCardsPlace) and each keeps its place in it while it is open and after.
class FloatingCard;
std::vector<FloatingCard*>& floatingCards() {
    static std::vector<FloatingCard*> cards;
    return cards;
}
draw::Rect gFloatingArea{};  // the map's area at the last layout

class FloatingCard final : public draw::View {
public:
    // `closed`: the close button or Esc closed the card (not hide()).
    FloatingCard(std::wstring title, draw::View& content, std::function<void()> closed)
        : title_(std::move(title)), content_(content), closed_(std::move(closed)) {
        add(content_, {0, 0, 0, 0});
        floatingCards().push_back(this);
    }
    static int headerH() { return scale(40); }
    static int pad() { return scale(12); }  // (the content's margin in each card)
    bool isShown() const { return shown_; }
    // A new title (the card of a trigger value's pick names the value: sdl_map_pick.inc).
    void setTitle(std::wstring title) {
        title_ = std::move(title);
        invalidate();
    }
    const std::wstring& title() const { return title_; }
    // Shows the card with its content `size` (the card adds its header and border). `at`: the place in the map's area
    // the first time (-1: at its top left, below and right of the cards that show there); after that its own place. `focus`: the card takes the keyboard (the
    // Measure card does not: the map keeps Esc and Enter).
    void show(draw::Point size, draw::Point at = {-1, -1}, bool focus = true) {
        size_ = size;
        if (at_.x < 0) at_ = at;
        const bool was = shown_;
        if (!was)  // (a card that shows goes in front of the others: its header is not under them)
            if (draw::View* p = parent()) p->toFront(*this);
        shown_ = true;
        place();
        if (!was && focus)
            if (draw::Host* h = host()) h->focus(content_.focusable() ? content_ : *this);
    }
    // A new size of the content while the card shows (its place stays).
    void resize(draw::Point size) {
        if (size.x == size_.x && size.y == size_.y) return;
        size_ = size;
        place();
    }
    void hide() {
        if (!shown_) return;
        shown_ = false;
        if (dragging_)  // (closed during a drag of its header: the mouse goes back to the window)
            if (draw::Host* h = host()) h->capture(*this, false);
        dragging_ = false;
        place();
    }
    // The card's place and size in the map's area (the main window's layout, a move, a new size).
    void place() {
        const draw::Rect a = gFloatingArea;
        const bool on = shown_ && a.width() > 0 && a.height() > 0;
        if (on) {
            const int w = std::min(size_.x + 2, a.width()), h = std::min(size_.y + headerH() + 1, a.height());
            if (at_.x < 0) at_ = firstPlace();
            // Partly out of the map's area if the user moves it there (VIEW-81): 96 px of its header stay in the
            // window, and its header's top in the map's area, so the mouse can always take it again.
            const int winW = parent() ? parent()->width() : a.right, keep = std::min(w, scale(96));
            at_.x = std::clamp(at_.x, -a.left - (w - keep), std::max(-a.left - (w - keep), winW - a.left - keep));
            at_.y = std::clamp(at_.y, 0, std::max(0, a.height() - headerH()));
            setFrame({a.left + at_.x, a.top + at_.y, a.left + at_.x + w, a.top + at_.y + h});
            content_.setFrame({1, headerH(), w - 1, h - 1});
        }
        if (visible() != on) setVisible(on);
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.key != draw::Key::Escape) return false;
        if (hasFocus() && content_.key(e)) return true;  // (the content's own Esc first: Rush distance's pick of the ends)
        closeCard();
        return true;
    }
    bool focusable() const override { return true; }
    bool mouse(const draw::MouseEvent& e) override {
        if (dragging_) {
            if (e.kind == draw::MouseKind::Move) {
                const draw::Rect f = frame();
                at_ = {f.left + e.pt.x - grab_.x - gFloatingArea.left, f.top + e.pt.y - grab_.y - gFloatingArea.top};
                place();
            } else if (e.kind == draw::MouseKind::Up) {
                dragging_ = false;
                if (draw::Host* h = host()) h->capture(*this, false);
            }
            return true;
        }
        const bool overClose = closeRect().contains(e.pt);
        if (e.kind == draw::MouseKind::Leave || e.kind == draw::MouseKind::Move) {
            if (overClose != closeHot_) closeHot_ = overClose, invalidate();
            if (e.kind == draw::MouseKind::Leave) closeHot_ = false;
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) {
            if (overClose) {
                closeCard();
                return true;
            }
            if (e.pt.y < headerH()) {
                dragging_ = true, grab_ = e.pt;
                if (draw::Host* h = host()) h->capture(*this, true);
            }
            return true;
        }
        return true;  // (the map under the card gets no clicks)
    }
    void captureLost() override { dragging_ = false; }
    int wheelScrolls(draw::Point) override { return 0; }  // (it keeps the wheel off the map)
    draw::Cursor cursor(draw::Point pt) override {
        return pt.y < headerH() && !closeRect().contains(pt) ? draw::Cursor::SizeAll : closeRect().contains(pt) ? draw::Cursor::Hand
                                                                                                                : draw::Cursor::Arrow;
    }
    void paint(draw::Canvas& c) override {
        const int W = width(), H = height();
        // Square: a view is opaque, so round corners would show the window's background over the map, not the map.
        c.fill({0, 0, W, H}, kPanel);
        c.frame({0, 0, W, H}, kBorderStrong);
        c.text({scale(14), 0, W - scale(52), headerH()}, tr(title_.c_str()), kText, draw::kMiddle | draw::kEllipsis);
        const draw::Rect cr = closeRect();
        if (closeHot_) c.roundBox(cr, kRowHot, kRowHot, float(cr.height()) / 2);
        c.icon(cr, int(UiIcon::Close), closeHot_ ? kText : kDim, scale(16));
        c.fill({1, headerH() - 1, W - 1, headerH()}, kBorder);
    }

private:
    // The first place: the top left of the map's area, 16 px in; past each card that shows there, a header's height down
    // and right, so that each title stays in view.
    draw::Point firstPlace() const {
        draw::Point p{scale(16), scale(16)};
        for (bool moved = true; moved;) {
            moved = false;
            for (const FloatingCard* c : floatingCards())
                if (c != this && c->shown_ && std::abs(c->at_.x - p.x) < scale(8) && std::abs(c->at_.y - p.y) < scale(8))
                    p.x += headerH(), p.y += headerH(), moved = true;
        }
        return p;
    }
    draw::Rect closeRect() const {
        const int cs = scale(28), W = width();
        return {W - scale(8) - cs, (headerH() - cs) / 2, W - scale(8), (headerH() + cs) / 2};
    }
    void closeCard() {
        hide();
        if (closed_) closed_();
    }
    std::wstring title_;
    draw::View& content_;
    std::function<void()> closed_;
    draw::Point size_{0, 0}, at_{-1, -1}, grab_{};
    bool shown_ = false, dragging_ = false, closeHot_ = false;
};

// The main window's part (sdl_main_view.inc): the cards are its children; the layout gives them the map's area.
void floatingCardsAdd(draw::View& root) {
    for (FloatingCard* c : floatingCards()) root.add(*c, {0, 0, 0, 0}), c->setVisible(false);
}
bool isFloatingCard(const draw::View* v) {
    for (const FloatingCard* c : floatingCards())
        if (c == v) return true;
    return false;
}
void floatingCardsPlace(draw::Rect mapArea) {
    gFloatingArea = mapArea;
    for (FloatingCard* c : floatingCards()) c->place();
}
