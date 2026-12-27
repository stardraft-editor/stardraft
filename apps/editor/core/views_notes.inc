// The Notes panel (the Notes mode's place in the side bar, or a window of its own): the color, the thickness (with the Erase
// tool: the eraser's size), how much a shape is filled, a text's size, card and shadow, and whether the notes show. A change is
// for the next note and for the selected ones; with a selection, the panel shows the first selected note's look.

struct NotesSwatch {
    int rgb;
    const wchar_t* name;
};
constexpr NotesSwatch kNotesColors[16] = {
    {0xFFD21E, L"Yellow"}, {0xFF8A1E, L"Orange"}, {0xF0413C, L"Red"},       {0xFF6FB5, L"Pink"},  {0xA05AFF, L"Purple"},     {0x3C82FF, L"Blue"},      {0x28D2F0, L"Cyan"},     {0x3CC850, L"Green"},
    {0xFFFFFF, L"White"},  {0xB4B4B4, L"Gray"},   {0x646464, L"Dark gray"}, {0x141414, L"Black"}, {0x8C5A32, L"Brown"},      {0x8C1E1E, L"Dark red"},  {0x1E3C8C, L"Dark blue"}, {0x1E7832, L"Dark green"}};

// The look that the panel shows: the first selected note's (what it has of it), else the next note's.
NotesStyle notesShownStyle() {
    NotesStyle s = gNotesStyle;
    bool stroke = false, closed = false, text = false, color = false;
    const auto take = [&](const MapNote& n) {
        if (!std::exchange(color, true)) s.color = int(n.color);
        if (n.kind == MapNote::Kind::Text) {
            if (!std::exchange(text, true)) s.textSize = n.size, s.background = n.background, s.shadow = n.shadow;
        } else {
            if (!std::exchange(stroke, true)) s.width = n.width;
            if (n.closed && !std::exchange(closed, true)) s.fill = n.fill;
        }
    };
    if (gNotes.editing) take(gNotes.draft);
    else
        for (int i : gNotes.selected)
            if (i < int(gNotes.notes.items.size())) take(gNotes.notes.items[size_t(i)]);
    return s;
}

class NotesPanelView final : public draw::View {
public:
    NotesPanelView() {
        width_.setRange(1, kNotesMaxWidth), fill_.setRange(0, 100), fill_.setStep(5), size_.setRange(MapNotes::kMinText, kNotesMaxText);
        width_.onChange = [](int v) { notesSetStyle(NotesPart::Width, v); };
        fill_.onChange = [](int v) { notesSetStyle(NotesPart::Fill, v); };
        size_.onChange = [](int v) { notesSetStyle(NotesPart::TextSize, v); };
        fill_.setTip(L"How much color is inside a closed shape");
        size_.setTip(L"The height of a text's letters, in map pixels");
        background_.onChange = [](bool on) { notesSetStyle(NotesPart::Background, on); };
        shadow_.onChange = [](bool on) { notesSetStyle(NotesPart::Shadow, on); };
        show_.onChange = [](bool on) {
            if (gLayers.notes != on) toggleNotesLayer();
        };
        for (draw::View* v : {static_cast<draw::View*>(&width_), static_cast<draw::View*>(&fill_), static_cast<draw::View*>(&size_), static_cast<draw::View*>(&background_),
                              static_cast<draw::View*>(&shadow_), static_cast<draw::View*>(&show_)})
            add(*v, {0, 0, 0, 0});
        sync();
    }
    void sync() {
        const NotesStyle s = notesShownStyle();
        const bool erasing = appState().mode == Mode::Notes && currentTool(appState()) == NErase;
        const int most = erasing ? kNotesMaxEraser : kNotesMaxWidth, w = erasing ? s.eraser : s.width;
        if (width_.maxValue() != most) width_.setRange(1, most);
        width_.setTip(erasing ? L"The eraser's size, in map pixels (Alt+wheel on the map)" : L"The line's thickness, in map pixels (Alt+wheel on the map)");
        if (width_.value() != w) width_.setValue(w);
        if (fill_.value() != s.fill) fill_.setValue(s.fill);
        if (size_.value() != s.textSize) size_.setValue(s.textSize);
        if (background_.on() != s.background) background_.setOn(s.background);
        if (shadow_.on() != s.shadow) shadow_.setOn(s.shadow);
        if (show_.on() != gLayers.notes) show_.setOn(gLayers.notes);
        shown_ = s, erasing_ = erasing;
        invalidate();
    }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        const MutedAccent muted(appState().mode != Mode::Notes);  // (no focus: gray)
        if ((appState().mode == Mode::Notes && currentTool(appState()) == NErase) != erasing_) sync();
        c.fill({0, 0, width(), height()}, kPanel);
        for (int k = 0; k < 16; ++k) {
            const draw::Rect r = swatch(k);
            const bool on = kNotesColors[k].rgb == shown_.color, over = k == over_;
            if (on || over) c.roundBox({r.left - scale(2), r.top - scale(2), r.right + scale(2), r.bottom + scale(2)}, draw::kNone, on ? kAccent : kBorderHot, float(scale(5)));
            c.roundBox(r, notesColor(uint32_t(kNotesColors[k].rgb)), kBorderStrong, float(scale(4)));
        }
        const auto row = [&](const draw::View& v, const wchar_t* label, int value, const wchar_t* unit) {
            const draw::Rect f = v.frame();
            c.text({0, f.top, f.left - scale(4), f.bottom}, tr(label), kText, draw::kMiddle | draw::kEllipsis);
            c.text({f.right + scale(4), f.top, width(), f.bottom}, std::to_wstring(value) + unit, kDim, draw::kMiddle | draw::kRight);
        };
        row(width_, erasing_ ? L"Eraser size" : L"Thickness", width_.value(), L"");
        row(fill_, L"Fill", fill_.value(), L" %");
        row(size_, L"Text size", size_.value(), L"");
        const int y = show_.frame().top - scale(5);
        c.fill({0, y, width(), y + 1}, kBorder);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = e.kind == draw::MouseKind::Leave ? -1 : swatchAt(e.pt);
        if (at != over_ && (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave)) over_ = at, invalidate();
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (at >= 0) notesSetStyle(NotesPart::Color, kNotesColors[at].rgb);
            if (appState().mode != Mode::Notes) setMode(Mode::Notes);
            return true;
        }
        return e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave;
    }
    std::wstring tip(draw::Point p) override {
        const int k = swatchAt(p);
        return k < 0 ? std::wstring() : tr(kNotesColors[k].name);
    }
    draw::Cursor cursor(draw::Point p) override { return swatchAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    static constexpr int kPerRow = 8;
    int swatchSize() const { return std::clamp((width() - scale(4) - (kPerRow - 1) * scale(6)) / kPerRow, scale(12), scale(26)); }
    draw::Rect swatch(int k) const {
        const int s = swatchSize(), step = s + scale(6), x = scale(2) + k % kPerRow * step, y = scale(4) + k / kPerRow * step;
        return {x, y, x + s, y + s};
    }
    int swatchAt(draw::Point p) const {
        for (int k = 0; k < 16; ++k)
            if (swatch(k).contains(p)) return k;
        return -1;
    }
    void place() {
        const int w = width(), rowH = scale(28), left = scale(84), right = scale(44);
        int y = swatch(15).bottom + scale(10);
        for (draw::View* v : {static_cast<draw::View*>(&width_), static_cast<draw::View*>(&fill_), static_cast<draw::View*>(&size_)})
            v->setFrame({left, y + scale(3), std::max(left + scale(20), w - right), y + rowH - scale(3)}), y += rowH;
        y += scale(4);
        for (draw::View* v : {static_cast<draw::View*>(&background_), static_cast<draw::View*>(&shadow_)}) v->setFrame({0, y, w, y + scale(24)}), y += rowH;
        y += scale(8);
        show_.setFrame({0, y, w, y + scale(24)});
    }
    kit::Slider width_, fill_, size_;
    kit::CheckBox background_{L"Text on a card"}, shadow_{L"Text shadow"}, show_{L"Show notes"};
    NotesStyle shown_;
    bool erasing_ = false;
    int over_ = -1;
};
NotesPanelView gNotesPanel;
void notesPanelChanged() { gNotesPanel.sync(); }
