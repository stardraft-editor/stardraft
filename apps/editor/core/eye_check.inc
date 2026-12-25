// Show or hide (docs/dev/PATTERNS.md): an overlay's or a guide's switch with the eye of the program's lists (the Layer
// List, the Display card), not a check box. A color: its dot after the label, while the overlay shows.
struct EyeCheck : stardraft::kit::CheckBox {
    using CheckBox::CheckBox;
    draw::Color dot = draw::kNone;
    std::function<void(bool)> onHover;  // (the mouse comes on it or leaves: a preview)
    void hover(bool in) {  // (false: also when its window opens again: a window that closes tells no leave)
        if (in == over_) return;
        over_ = in;
        if (onHover) onHover(in);
    }
    bool mouse(const draw::MouseEvent& e) override {
        hover(e.kind == draw::MouseKind::Move ? draw::Rect{0, 0, width(), height()}.contains(e.pt) : over_ && e.kind != draw::MouseKind::Leave);
        return CheckBox::mouse(e);
    }
    void paint(draw::Canvas& c) override {
        CheckBox::paint(c);
        if (dot == draw::kNone || !on()) return;
        const int d = scale(8), x = preferredWidth(c) + scale(6);
        c.ellipse({x, (height() - d) / 2, x + d, (height() + d) / 2}, dot, kBorderStrong);
    }

protected:
    void drawMark(draw::Canvas& c, draw::Rect b, bool over, bool) const override {
        const int cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2, h = scale(11);
        c.icon({cx - h, cy - h, cx + h, cy + h}, int(on() ? UiIcon::Show : UiIcon::ShowOff), on() ? kAccent : over ? kText : kFaint, scale(16));
    }

private:
    bool over_ = false;
};
