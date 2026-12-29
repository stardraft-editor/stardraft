// The Notes panel (the Notes mode's place in the side bar, or a window of its own), the list of the notes at its end: the color, the thickness (with the Erase
// tool: the eraser's size), how much a shape is filled, a text's size, card and shadow, a selected image's transparency, and
// whether the notes show. It has only the settings that the selected notes have, or with none the tool's (NotesUses). A change is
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
    bool stroke = false, closed = false, text = false, color = false, image = false;
    const auto take = [&](const MapNote& n) {
        if (n.kind == MapNote::Kind::Image) {
            if (!std::exchange(image, true)) s.transparency = n.transparency;
            return;
        }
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

// The settings that the selected notes have; with none selected, the ones that the tool uses (Select: none).
struct NotesUses {
    bool color = false, width = false, fill = false, text = false, image = false;
    bool operator==(const NotesUses&) const = default;
};
NotesUses notesUses() {
    NotesUses u;
    const auto take = [&u](const MapNote& n) {
        if (n.kind == MapNote::Kind::Image) return void(u.image = true);
        u.color = true;
        if (n.kind == MapNote::Kind::Text) u.text = true;
        else u.width = true, u.fill = u.fill || n.closed;
    };
    if (gNotes.editing) return take(gNotes.draft), u;
    const int tool = appState().toolByMode[int(Mode::Notes)];
    if (tool == NErase) return u.width = true, u;
    for (int i : gNotes.selected)
        if (i < int(gNotes.notes.items.size())) take(gNotes.notes.items[size_t(i)]);
    if (!gNotes.selected.empty()) return u;
    if (tool == NText) u.color = u.text = true;
    else if (notesStrokeTool(tool)) u.color = u.width = true, u.fill = notesFillTool(tool);
    return u;
}

// The list of the notes, the top one first, as the Layer List (views_layers.inc). Each row: the eye (show or hide), what it is in
// its color, its name, and under the mouse the lock and the grip (a locked note always shows its lock). A click selects (Ctrl:
// one more; Shift: a run), and the map goes to a note that is out of view; a double click renames; a drag moves the selected
// notes in the order; a right click opens the menu.
void shellMenuAt(draw::View& from, draw::Point at, const MenuModel& m, const std::wstring& on, std::function<void(int)> pick);  // (sdl_panels.inc)
class NotesListView final : public draw::View {
public:
    NotesListView() {
        add(bar_, {0, 0, 0, 0});
        bar_.onScroll = [this](int p) { scrollTo(p); };
    }
    ~NotesListView() override { remove(bar_); }
    void resized() override { place(); }
    // After a change of the notes or of what is selected: a note that was selected on the map scrolls into view.
    void sync() {
        place();
        const uint32_t first = gNotes.selected.empty() ? 0 : gNotes.notes.items[size_t(gNotes.selected.front())].id;
        if (first && first != shown_ && !mine_ && height() > 0) {
            const int y = rowTop(gNotes.selected.front()) + scroll_;
            if (y < scroll_) scrollTo(y);
            else if (y + rowH() > scroll_ + height()) scrollTo(y + rowH() - height());
        }
        shown_ = first;
        invalidate();
    }
    void paint(draw::Canvas& c) override {
        const MutedAccent muted(appState().mode != Mode::Notes);  // (no focus: gray)
        c.fill({0, 0, width(), height()}, kPanel);
        const int n = count(), w = right();
        if (!n) return c.text({scale(4), 0, width() - scale(4), std::min(height(), scale(48))}, tr(L"No notes. Draw on the map or add an image."), kDim, draw::kWrap);
        for (int row = std::max(0, scroll_ / rowH()); row < n && row * rowH() < scroll_ + height(); ++row) {
            const int i = n - 1 - row, y = rowTop(i);
            const MapNote& note = gNotes.notes.items[size_t(i)];
            const draw::Rect r{0, y, w, y + rowH()};
            const bool sel = notesSelected(i), over = hasPointer_ && !drag_.dragging() && r.contains(pointer_), hidden = notesHidden(i);
            kitpaint::drawListRow(c, r, sel, over);
            kitpaint::drawIconFace(c, eyeRect(y), hidden ? UiIcon::ShowOff : UiIcon::Show, kitpaint::Tone::Quiet, false, over && eyeRect(y).contains(pointer_));
            const bool image = note.kind == MapNote::Kind::Image;
            const UiIcon icon = image ? UiIcon::DatImages : note.kind == MapNote::Kind::Text ? UiIcon::DatStrings : note.closed ? UiIcon::Contour : UiIcon::Line;
            const int left = eyeRect(y).right + scale(4);
            if (!image) c.roundBox({left, y + scale(7), left + scale(5), y + rowH() - scale(7)}, notesColor(note.color), draw::kNone, float(scale(2)));
            c.icon({left + scale(8), y, left + scale(24), y + rowH()}, int(icon), hidden ? kFaint : kDim, scale(15));
            c.text({left + scale(29), y, lockRect(y).left - scale(2), y + rowH()}, notesLabel(note), hidden ? kDim : kitpaint::rowText(sel), draw::kMiddle | draw::kEllipsis);
            if (note.locked || over)
                kitpaint::drawIconFace(c, lockRect(y), note.locked ? UiIcon::Lock : UiIcon::Unlock, note.locked ? kitpaint::Tone::Primary : kitpaint::Tone::Quiet, false,
                                       over && lockRect(y).contains(pointer_));
            if (over || (drag_.dragging() && i == drag_.item)) kitpaint::drawGrip(c, gripRect(y).left, gripRect(y).top, drag_.dragging());
        }
        if (drag_.dragging() && to_ >= 0) kitpaint::drawDropLine(c, 0, w, std::clamp(rowTop(to_ - 1), scale(1), std::max(scale(1), height() - scale(1))));
    }
    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        if (e.kind == MouseKind::Wheel) {
            if (e.horizontal) return false;
            scrollTo(scroll_ - int(std::lround(e.wheel * 3 * float(rowH()))));
            return true;
        }
        if (e.kind == MouseKind::Leave) return hasPointer_ = false, invalidate(), false;
        pointer_ = e.pt, hasPointer_ = true;
        const int i = noteAt(e.pt);
        switch (e.kind) {
        case MouseKind::Down:
            if (!notesSync() || e.button > 1) return true;
            if (appState().mode != Mode::Notes) setMode(Mode::Notes);
            if (e.button == 1) {
                if (i >= 0 && !notesSelected(i)) select(i, 0);
                return menu(i >= 0), true;
            }
            if (i < 0) return notesDeselect(), true;
            if (eyeRect(rowTop(i)).contains(e.pt)) return notesHide(of(i), !notesHidden(i)), true;
            if (lockRect(rowTop(i)).contains(e.pt)) return notesLock(of(i), !gNotes.notes.items[size_t(i)].locked), true;
            later_ = notesSelected(i) && !(e.mods & (draw::kCtrl | draw::kShift | draw::kSuper)) ? i : -1;  // (a drag moves all the selected ones; a click selects it alone)
            if (later_ < 0) select(i, e.mods);
            drag_.press(*this, i, e.pt), to_ = -1;
            return true;
        case MouseKind::Move:
            if (drag_.move(*this, e.pt)) {
                if (e.pt.y < 0) scrollTo(scroll_ - rowH());
                else if (e.pt.y > height()) scrollTo(scroll_ + rowH());
                const int row = std::clamp((e.pt.y + scroll_ + rowH() / 2) / rowH(), 0, count());
                to_ = count() - row;  // (before the note that is there now, from the bottom up)
            }
            invalidate();
            return true;
        case MouseKind::Up: {
            const bool dragged = drag_.dragging();
            if (drag_.release(*this, e.pt) >= 0 && to_ >= 0) notesReorder(size_t(to_), L"Changed the note order");
            else if (!dragged && later_ >= 0 && later_ < count()) select(later_, 0);
            to_ = later_ = -1;
            invalidate();
            return true;
        }
        case MouseKind::DoubleClick:
            drag_.cancel(*this), to_ = later_ = -1;
            if (e.button != 0 || i < 0) return true;
            // (two quick clicks on the eye or the lock are two clicks)
            if (eyeRect(rowTop(i)).contains(e.pt)) notesHide(of(i), !notesHidden(i));
            else if (lockRect(rowTop(i)).contains(e.pt)) notesLock(of(i), !gNotes.notes.items[size_t(i)].locked);
            else notesRename(i);
            return true;
        default: return true;
        }
    }
    draw::Cursor cursor(draw::Point p) override {
        if (drag_.dragging()) return draw::Cursor::SizeNS;
        const int i = noteAt(p);
        if (i < 0) return draw::Cursor::Arrow;
        const int y = rowTop(i);
        return gripRect(y).contains(p) ? draw::Cursor::SizeNS : eyeRect(y).contains(p) || lockRect(y).contains(p) ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point p) override {
        const int i = noteAt(p);
        if (i < 0) return {};
        const int y = rowTop(i);
        if (eyeRect(y).contains(p)) return tr(notesHidden(i) ? L"Show the note" : L"Hide the note");
        if (lockRect(y).contains(p)) return tr(gNotes.notes.items[size_t(i)].locked ? L"Unlock the note" : L"Lock the note");
        if (gripRect(y).contains(p)) return tr(L"Drag to change the order");
        return {};
    }

private:
    int rowH() const { return scale(26); }
    int count() const { return int(gNotes.notes.items.size()); }
    int right() const { return bar_.shown() ? bar_.frame().left : width(); }
    int rowTop(int i) const { return (count() - 1 - i) * rowH() - scroll_; }
    draw::Rect eyeRect(int y) const { return {scale(2), y + scale(2), scale(24), y + scale(24)}; }
    draw::Rect lockRect(int y) const { return {right() - scale(38), y + scale(2), right() - scale(16), y + scale(24)}; }
    draw::Rect gripRect(int y) const { return {right() - scale(14), y + scale(7), right() - scale(2), y + scale(21)}; }
    int noteAt(draw::Point p) const {
        if (p.x < 0 || p.x >= right() || p.y < 0 || p.y >= height()) return -1;
        const int row = (p.y + scroll_) / rowH();
        return row < count() ? count() - 1 - row : -1;
    }
    // The notes that the eye or the lock of `i` is for: all the selected ones when it is one of them.
    std::vector<int> of(int i) const { return notesSelected(i) ? gNotes.selected : std::vector<int>{i}; }
    void scrollTo(int p) {
        scroll_ = std::clamp(p, 0, std::max(0, count() * rowH() - height()));
        bar_.setPos(scroll_);
        invalidate();
    }
    void place() {
        const int bw = scale(10), all = count() * rowH();
        bar_.setFrame({width() - bw, 0, width(), height()});
        bar_.setRange(all, height());
        bar_.setVisible(all > height());
        scrollTo(scroll_);
    }
    void select(int i, unsigned mods) {
        std::vector<int>& sel = gNotes.selected;
        if (!inSelection()) enterSelection();  // (a drag on the map moves them)
        const int from = anchor_ && !sel.empty() ? [&] { const auto at = notesPlaces({anchor_}); return at.empty() ? -1 : at.front(); }() : -1;
        if ((mods & draw::kShift) && from >= 0) {
            sel.clear();
            for (int k = std::min(from, i); k <= std::max(from, i); ++k) sel.push_back(k);
        } else if (mods & (draw::kCtrl | draw::kSuper)) {
            if (notesSelected(i)) std::erase(sel, i);
            else sel.push_back(i);
        } else sel = {i};
        if (!(mods & draw::kShift) || from < 0) anchor_ = gNotes.notes.items[size_t(i)].id;
        if (notesSelected(i)) look(i);
        appState().dirty = true;
        mine_ = true;
        notesPanelChanged();
        mine_ = false;
        shellMenusChanged();
    }
    // The map goes to a note that is out of view.
    void look(int i) {
        AppState& app = appState();
        int w = 0, h = 0;
        viewSize(w, h);
        if (w <= 0 || h <= 0 || app.zoom <= 0) return;
        const NoteBox b = size_t(i) < gNotes.shown.size() ? gNotes.shown[size_t(i)].box : noteBox(gNotes.notes.items[size_t(i)]);
        const float vw = float(w) / app.zoom, vh = float(h) / app.zoom;
        if (float(b.right) >= app.camX && float(b.left) <= app.camX + vw && float(b.bottom) >= app.camY && float(b.top) <= app.camY + vh) return;
        app.camX = float(b.left + b.right) / 2 - vw / 2, app.camY = float(b.top + b.bottom) / 2 - vh / 2;
        clampCamera();
    }
    void menu(bool onNote) {
        MenuModel m;
        if (onNote) {
            m.push_back(menuItem(ID_EDIT_CUT, L"Cu&t", L"Ctrl+X")), m.push_back(menuItem(ID_EDIT_COPY, L"&Copy", L"Ctrl+C"));
            m.push_back(menuItem(ID_EDIT_DUPLICATE, L"D&uplicate", L"Ctrl+D")), m.push_back(menuItem(ID_EDIT_DELETE, L"&Delete", L"Del"));
            m.push_back(menuSeparator());
            notesMenuItems(m);
        } else m.push_back(menuItem(ID_NOTES_CMD + int(NotesDo::AddImage), L"Add image\x2026"));
        shellMenuAt(*this, pointer_, m, L"the Notes list", [](int id) {
            if (id >= ID_NOTES_CMD && id <= ID_NOTES_CMD + int(NotesDo::Last)) notesDo(NotesDo(id - ID_NOTES_CMD));
            else notesCommand(id);
        });
    }
    void captureLost() override {
        if (drag_.armed()) drag_.cancel(*this), to_ = later_ = -1, invalidate();
    }
    kit::ScrollBar bar_{kit::Axis::Vertical};
    kitui::ItemDrag drag_;  // (a row's drag: its note)
    draw::Point pointer_{};
    bool hasPointer_ = false, mine_ = false;  // (mine_: a click in the list selects)
    int scroll_ = 0, to_ = -1, later_ = -1;
    uint32_t shown_ = 0, anchor_ = 0;  // (ids: the first selected note as last seen; where a Shift+click's run starts)
};

class NotesPanelView final : public draw::View {
public:
    NotesPanelView() {
        width_.setRange(1, kNotesMaxWidth), fill_.setRange(0, 100), fill_.setStep(5), size_.setRange(MapNotes::kMinText, kNotesMaxText), transparency_.setRange(0, 100), transparency_.setStep(5);
        width_.onChange = [](int v) { notesSetStyle(NotesPart::Width, v); };
        fill_.onChange = [](int v) { notesSetStyle(NotesPart::Fill, v); };
        size_.onChange = [](int v) { notesSetStyle(NotesPart::TextSize, v); };
        transparency_.onChange = [](int v) { notesSetStyle(NotesPart::Transparency, v); };
        transparency_.setTip(L"The transparency of the selected image");
        fill_.setTip(L"The opacity of the color inside a closed shape");
        size_.setTip(L"The letter height, in map pixels");
        background_.onChange = [](bool on) { notesSetStyle(NotesPart::Background, on); };
        shadow_.onChange = [](bool on) { notesSetStyle(NotesPart::Shadow, on); };
        for (draw::View* v : {static_cast<draw::View*>(&width_), static_cast<draw::View*>(&fill_), static_cast<draw::View*>(&size_), static_cast<draw::View*>(&background_),
                              static_cast<draw::View*>(&shadow_),
                              static_cast<draw::View*>(&transparency_), static_cast<draw::View*>(&list_)})
            add(*v, {0, 0, 0, 0});
        sync();
    }
    void sync() {
        const NotesStyle s = notesShownStyle();
        const bool erasing = appState().toolByMode[int(Mode::Notes)] == NErase;
        const int most = erasing ? kNotesMaxEraser : kNotesMaxWidth, w = erasing ? s.eraser : s.width;
        if (width_.maxValue() != most) width_.setRange(1, most);
        width_.setTip(erasing ? tr(L"The brush width, in map pixels (Alt+wheel)") : tr(L"The line thickness, in map pixels (Alt+wheel)"));
        if (width_.value() != w) width_.setValue(w);
        if (fill_.value() != s.fill) fill_.setValue(s.fill);
        if (size_.value() != s.textSize) size_.setValue(s.textSize);
        if (background_.on() != s.background) background_.setOn(s.background);
        if (shadow_.on() != s.shadow) shadow_.setOn(s.shadow);
        if (transparency_.value() != s.transparency) transparency_.setValue(s.transparency);
        shown_ = s, erasing_ = erasing;
        if (const NotesUses u = notesUses(); !(u == uses_)) {
            uses_ = u;
            width_.setVisible(u.width), fill_.setVisible(u.fill), size_.setVisible(u.text), background_.setVisible(u.text), shadow_.setVisible(u.text), transparency_.setVisible(u.image);
            place();
        }
        list_.sync();
        invalidate();
    }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        const MutedAccent muted(appState().mode != Mode::Notes);  // (no focus: gray)
        if (!(notesUses() == uses_)) sync();  // (another tool)
        c.fill({0, 0, width(), height()}, kPanel);
        for (int k = 0; uses_.color && k < 16; ++k) {
            const draw::Rect r = swatch(k);
            const bool on = kNotesColors[k].rgb == shown_.color, over = k == over_;
            if (on || over) c.roundBox({r.left - scale(2), r.top - scale(2), r.right + scale(2), r.bottom + scale(2)}, draw::kNone, on ? kAccent : kBorderHot, float(scale(5)));
            c.roundBox(r, notesColor(uint32_t(kNotesColors[k].rgb)), kBorderStrong, float(scale(4)));
        }
        const auto row = [&](const draw::View& v, const wchar_t* label, int value, const wchar_t* unit) {
            if (!v.visible()) return;
            const draw::Rect f = v.frame();
            c.text({0, f.top, f.left - scale(4), f.bottom}, tr(label), kText, draw::kMiddle | draw::kEllipsis);
            c.text({f.right + scale(4), f.top, width(), f.bottom}, std::to_wstring(value) + unit, kDim, draw::kMiddle | draw::kRight);
        };
        row(width_, erasing_ ? L"Brush size" : L"Thickness", width_.value(), L"");
        row(fill_, L"Fill", fill_.value(), L"%");
        row(size_, L"Text size", size_.value(), L"");
        row(transparency_, L"Transparency", transparency_.value(), L"%");
        if (const int y = listHeadY_ - scale(5); y > 0) c.fill({0, y, width(), y + 1}, kBorder);
        const auto hot = [this](draw::Rect r) { return hasPointer_ && r.contains(pointer_); };
        c.text({0, listHeadY_, showRect().left - scale(4), listHeadY_ + scale(24)}, tr(L"Notes"), kText, draw::kMiddle | draw::kEllipsis);
        kitpaint::drawIconFace(c, showRect(), gLayers.notes ? UiIcon::Show : UiIcon::ShowOff, kitpaint::Tone::Quiet, false, hot(showRect()));  // (the eye, as a row's)
        kitpaint::drawIconFace(c, addRect(), UiIcon::Add, kitpaint::Tone::Quiet, false, hot(addRect()), gLayers.notes && gNotes.ed != nullptr);
        kitpaint::drawIconFace(c, deleteRect(), UiIcon::Delete, kitpaint::Tone::Quiet, false, hot(deleteRect()), !gNotes.selected.empty());
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = e.kind == draw::MouseKind::Leave ? -1 : swatchAt(e.pt);
        const auto hot = [&] { return !hasPointer_ ? 0 : addRect().contains(pointer_) ? 1 : deleteRect().contains(pointer_) ? 2 : showRect().contains(pointer_) ? 3 : 0; };
        const int was = hot();
        pointer_ = e.pt, hasPointer_ = e.kind != draw::MouseKind::Leave;
        if (hot() != was) invalidate();
        if (at != over_ && (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave)) over_ = at, invalidate();
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (showRect().contains(e.pt)) return toggleNotesLayer(), invalidate(), true;
            if (at >= 0) notesSetStyle(NotesPart::Color, kNotesColors[at].rgb);
            if (appState().mode != Mode::Notes) setMode(Mode::Notes);
            if (addRect().contains(e.pt) && gLayers.notes) notesDo(NotesDo::AddImage);
            else if (deleteRect().contains(e.pt)) notesCommand(ID_EDIT_DELETE);
            return true;
        }
        return e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave;
    }
    std::wstring tip(draw::Point p) override {
        if (addRect().contains(p)) return tr(L"Add an image to the notes");
        if (showRect().contains(p)) return tr(gLayers.notes ? L"Hide notes" : L"Show notes");
        if (deleteRect().contains(p)) return tr(L"Delete the selected notes (Del)");
        const int k = swatchAt(p);
        return k < 0 ? std::wstring() : tr(kNotesColors[k].name);
    }
    draw::Cursor cursor(draw::Point p) override { return swatchAt(p) >= 0 || addRect().contains(p) || deleteRect().contains(p) || showRect().contains(p) ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    static constexpr int kPerRow = 8;
    int swatchSize() const { return std::clamp((width() - scale(4) - (kPerRow - 1) * scale(6)) / kPerRow, scale(12), scale(26)); }
    draw::Rect swatch(int k) const {
        const int s = swatchSize(), step = s + scale(6), x = scale(2) + k % kPerRow * step, y = scale(4) + k / kPerRow * step;
        return {x, y, x + s, y + s};
    }
    int swatchAt(draw::Point p) const {
        for (int k = 0; uses_.color && k < 16; ++k)
            if (swatch(k).contains(p)) return k;
        return -1;
    }
    void place() {
        const int w = width(), rowH = scale(28), left = scale(92), right = scale(44);
        int y = uses_.color ? swatch(15).bottom + scale(10) : 0;
        for (draw::View* v : {static_cast<draw::View*>(&width_), static_cast<draw::View*>(&fill_), static_cast<draw::View*>(&size_), static_cast<draw::View*>(&transparency_)})
            if (v->visible()) v->setFrame({left, y + scale(3), std::max(left + scale(20), w - right), y + rowH - scale(3)}), y += rowH;
        if (y) y += scale(4);
        for (draw::View* v : {static_cast<draw::View*>(&background_), static_cast<draw::View*>(&shadow_)})
            if (v->visible()) v->setFrame({0, y, w, y + scale(24)}), y += rowH;
        if (y) y += scale(8);
        listHeadY_ = y;
        y += scale(28);
        list_.setFrame({0, y, w, std::max(y, height())});
    }
    // The list's head: its name, the eye that shows or hides all the notes, Add and Delete.
    draw::Rect showRect() const { return {width() - scale(78), listHeadY_, width() - scale(54), listHeadY_ + scale(24)}; }
    draw::Rect addRect() const { return {width() - scale(52), listHeadY_, width() - scale(28), listHeadY_ + scale(24)}; }
    draw::Rect deleteRect() const { return {width() - scale(26), listHeadY_, width() - scale(2), listHeadY_ + scale(24)}; }
    int listHeadY_ = 0;
    kit::Slider width_, fill_, size_, transparency_;
    kit::CheckBox background_{L"Text background"}, shadow_{L"Text shadow"};
    NotesListView list_;
    NotesStyle shown_;
    NotesUses uses_{true, true, true, true, true};  // (every setting shows until the first sync)
    bool erasing_ = false, hasPointer_ = false;
    draw::Point pointer_{};
    int over_ = -1;
};
NotesPanelView gNotesPanel;
void notesPanelChanged() { gNotesPanel.sync(); }
