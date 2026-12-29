// The Pathing fix card (core/pathing_layer.inc, "Suggest a fix"; OBJ-140): a floating card over the map with the problem,
// the suggested terrain changes one at a time, and Apply. While Preview is on, the map shows the suggestion that the card
// is at, with the pathing after it. The map changes only with Apply (or Enter), as one undo step; the close button and Esc
// leave the map as it is.
namespace {
class PathingFixPanel final : public draw::View {
public:
    PathingFixPanel() {
        prev_.onClick = [] { pathingFixStep(-1); };
        next_.onClick = [] { pathingFixStep(1); };
        preview_.onChange = [](bool on) { pathingFixPreview(on); };
        apply_.onClick = [] { pathingFixApply(); };
        apply_.setTone(kit::Tone::Primary);
        for (draw::View* v : std::initializer_list<draw::View*>{&prev_, &next_, &preview_, &apply_}) add(*v, {});
    }
    static draw::Point preferredSize() { return {scale(340), scale(12 + kProblem + kState + kChange + 8) + scale(kit::kButtonH) + scale(12)}; }
    void refresh() {
        prev_.setTip(tr(L"Previous suggestion")), next_.setTip(tr(L"Next suggestion"));
        preview_.setLabel(tr(L"Preview")), apply_.setText(tr(L"Apply"));
        const bool any = pathingFixCount() > 0;
        prev_.setEnabled(pathingFixCount() > 1), next_.setEnabled(pathingFixCount() > 1);
        preview_.setEnabled(any), preview_.setOn(gPathingFix.preview), apply_.setEnabled(any);
        const std::wstring now = gPathingFix.problem + L"\n" + pathingFixStateText() + L"\n" + pathingFixChangeText();
        if (now != text_) text_ = now, invalidate();
    }
    bool focusable() const override { return true; }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.mods) return false;
        if (e.key == draw::Key::Up || e.key == draw::Key::Down) return pathingFixStep(e.key == draw::Key::Up ? -1 : 1), true;
        if (e.key == draw::Key::Enter && !e.repeat) return pathingFixApply(), true;
        return false;
    }
    void resized() override {
        const int pad = FloatingCard::pad(), W = width(), b = scale(24), y = scale(12 + kProblem), bh = scale(kit::kButtonH), aw = scale(96);
        next_.setFrame({W - pad - b, y, W - pad, y + b});
        prev_.setFrame({W - pad - 2 * b, y, W - pad - b, y + b});
        const int by = height() - scale(12) - bh;
        preview_.setFrame({pad, by, W - pad - aw - scale(8), by + bh});
        apply_.setFrame({W - pad - aw, by, W - pad, by + bh});
    }
    void paint(draw::Canvas& c) override {
        const int pad = FloatingCard::pad(), W = width();
        c.fill({0, 0, W, height()}, kPanel);
        int y = scale(12);
        c.text({pad, y, W - pad, y + scale(kProblem - 6)}, gPathingFix.problem, kDim, draw::kWrap | draw::kEllipsis);
        y += scale(kProblem);
        c.text({pad, y, W - pad - 2 * scale(24), y + scale(24)}, pathingFixStateText(), kText, draw::kMiddle | draw::kEllipsis);
        y += scale(kState);
        c.text({pad, y, W - pad, y + scale(kChange)}, pathingFixChangeText(), kDim, draw::kWrap);
    }

private:
    static constexpr int kProblem = 58, kState = 28, kChange = 38;  // the rows' heights
    kit::IconButton prev_{kit::IconGlyph::ofIcon(int(UiIcon::ChevronUp)), kit::IconStyle::Bare, L"", nullptr}, next_{kit::IconGlyph::ofIcon(int(UiIcon::ChevronDown)), kit::IconStyle::Bare, L"", nullptr};
    kit::CheckBox preview_;
    kit::Button apply_;
    std::wstring text_;
};
PathingFixPanel gPathingFixPanel;
FloatingCard gPathingFixCard{L"Pathing fix", gPathingFixPanel, [] {
    pathingFixClose();
    shellFocusView();
}};
}  // namespace

// Each frame: the search's result, and the card while a fix is suggested.
void pathingFixFrame() {
    pathingFixPoll();
    if (pathingFixOpen()) {
        gPathingFixPanel.refresh();
        if (!gPathingFixCard.isShown()) gPathingFixCard.show(PathingFixPanel::preferredSize());
    } else if (gPathingFixCard.isShown()) {
        gPathingFixCard.hide();
        shellFocusView();
    }
}
