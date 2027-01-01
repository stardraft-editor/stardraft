// The Data workspace's entry form (portable, core.inc): where the parts of each field's row sit, from the form's
// metrics (the program scales them to the display), and the form itself as a view (DataFormView, below): its paint on
// the Canvas, its scroll and its click areas. The Windows form (main.cpp: DataFormProgram, dataFormProc) hosts it.

// The form's sizes in pixels (scaled by the program).
struct DataFormScale {
    int two = 0;      // the inset of a value box from its row
    int eight = 0;    // the gap after a label's check box, a value box and a flag's name
    int four = 0;     // the room kept at the right of a flag's cell
    int seven = 0;    // the inset of a value's text from its box
    int boolW = 0;    // the width of a yes/no value's cell
    int dropW = 0;    // the width of a dropdown's box
    int flagW = 0;    // the width of one flag in the grid
    int flagH = 0;    // the height of one flag's row in the grid
    int box = 0;      // the size of a check box
};

// The parts of a field's row (its label's box; the value's box, a yes/no value's cell and check box and text; a
// dropdown's box; a number's note).
struct DataFieldRow {
    draw::Rect label, box, dropBox, boolCell, boolCheck, boolText, note;
};

DataFieldRow dataFieldRow(int x0, int labelW, int valW, int y, int rowH, int colRight, const DataFormScale& s) {
    DataFieldRow r;
    r.label = {x0, y, x0 + labelW, y + rowH};
    r.box = {x0 + labelW, y + s.two, x0 + labelW + valW, y + rowH - s.two};
    r.dropBox = {x0 + labelW, y + s.two, x0 + labelW + s.dropW, y + rowH - s.two};
    r.boolCell = {x0 + labelW, y + s.two, x0 + labelW + s.boolW, y + rowH - s.two};
    const int cb = s.box;
    r.boolCheck = {r.boolCell.left, y + (rowH - cb) / 2, r.boolCell.left + cb, y + (rowH - cb) / 2 + cb};
    r.boolText = {r.boolCheck.right + s.eight, y, r.boolCell.right, y + rowH};
    r.note = {r.box.right + s.eight, y, colRight, y + rowH};
    return r;
}

// The value's text box: the value box with its inset (the number's arrows take the right end of it, the caller's).
draw::Rect dataValueText(draw::Rect box, const DataFormScale& s) {
    return {box.left + s.seven, box.top, box.right - s.seven, box.bottom};
}

// The flags' grid: how many flags go across (the column's width less the label, in flag widths; at least one).
int dataFlagCols(int colW, int labelW, const DataFormScale& s) { return std::max(1, (colW - labelW) / s.flagW); }

// The height of a flags grid of `count` flags across `cols` columns, with the gap under it.
int dataFlagGridHeight(size_t count, int cols, const DataFormScale& s) {
    return int((count + size_t(cols) - 1) / size_t(cols)) * s.flagH + s.eight;
}

struct DataFlagCell {
    draw::Rect cell, check, text;  // the click area of the flag (its row's cell), its check box and its name
};

DataFlagCell dataFlagCell(int x0, int labelW, int y, int cols, size_t b, const DataFormScale& s) {
    const int cx = x0 + labelW + int(b % size_t(cols)) * s.flagW, cy = y + int(b / size_t(cols)) * s.flagH;
    DataFlagCell f;
    f.check = {cx, cy + (s.flagH - s.box) / 2, cx + s.box, cy + (s.flagH - s.box) / 2 + s.box};
    f.cell = {cx, cy, cx + s.flagW - s.four, cy + s.flagH};
    f.text = {f.check.right + s.eight, cy, cx + s.flagW - s.four, cy + s.flagH};
    return f;
}

// A yes/no value on the Canvas: the check box on the value's cell and "Yes", "No" or "Yes (n)" beside it (faint when
// read only, green when it differs from the game). `hot` tells whether the mouse is over a box of the form. The caller
// records the cell as a click area.
void paintDataBool(draw::Canvas& c, const DataFieldRow& fr, uint32_t v, bool ro, bool mod, const std::function<bool(draw::Rect)>& hot) {
    kitpaint::drawCheckMark(c, fr.boolCheck, v != 0, !ro && hot(fr.boolCell), !ro);
    const std::wstring label = v == 0 ? tr(L"No") : v == 1 ? tr(L"Yes") : tr(L"Yes (") + std::to_wstring(v) + L")";
    c.text(fr.boolText, label, ro ? kFaint : mod ? kGood : kText, draw::kMiddle);
}

// A flag field's grid under its value, on the Canvas: each flag's check box and name (green when it differs from the
// game, lit when the mouse is over it, faint and with no click area when read only). Each flag's click area goes to
// `hit(area, bit)`. Returns the grid's height.
int paintDataFlags(draw::Canvas& c, const DatField& f, const DatTable& t, int u, uint32_t v, bool ro, int x0, int labelW, int y, int colW,
                   const DataFormScale& s, const std::function<bool(draw::Rect)>& hot, const std::function<void(draw::Rect, int)>& hit) {
    const int cols = dataFlagCols(colW, labelW, s);
    for (size_t b = 0; b < f.flags.size(); ++b) {
        const DataFlagCell fc = dataFlagCell(x0, labelW, y, cols, b, s);
        const bool set = (v >> b) & 1, bmod = ((t.stock(f, u) >> b) & 1) != set;
        const bool lit = !ro && hot(fc.cell);
        kitpaint::drawCheckMark(c, fc.check, set, lit, !ro);
        c.text(fc.text, widen(f.flags[b]), ro ? kFaint : bmod ? kGood : set || lit ? kText : kDim, draw::kMiddle | draw::kEllipsis);
        if (!ro) hit(fc.cell, int(b));
    }
    return dataFlagGridHeight(f.flags.size(), cols, s);
}

// The form's metrics at the display's scale (the Windows form's sizes).
inline DataFormScale dataFormScale() {
    return {scale(2), scale(8), scale(4), scale(7), scale(110), scale(320), scale(190), scale(22), scale(14)};
}

// The form's columns for a form `width` px wide. Two columns when the fields and the pictures both have room: the
// fields on the left (at most 650 px), each section's pictures beside them (at least 160 px, so that a window 1280 px
// wide, as 2560 x 1600 at 200 %, has two columns: Discord feedback #90). One column: the pictures under the section's
// fields, so that the values stay in view. A narrow column makes the dropdowns narrower first (to 200 px), then the
// labels (to 160 px; in one column less), so that the parts of a row do not go over the next.
struct DataFormLayout {
    DataFormScale s;
    int full = 0;              // the width inside the margins
    bool twoCol = false;
    int colW = 0, labelW = 0;  // the fields' column, and its labels' width
    int picX = 0, picW = 0;    // the pictures' left (from the form's left) and width
};
bool dataHasPictures();  // (core/data_map.inc)
// A Cosmonarchy map has no pictures here: one column, of the fields' full width.
inline DataFormLayout dataFormLayout(int width) {
    DataFormLayout l;
    l.s = dataFormScale();
    const int x0 = scale(18), gap = scale(20), picMin = scale(160), colMax = scale(650);
    const int after = scale(52);  // after a dropdown: its open button and a sound's play button
    const int colMin = scale(160) + scale(200) + after;
    l.full = std::max(scale(200), width - 2 * x0);
    const bool pictures = dataHasPictures();
    l.twoCol = pictures && l.full >= colMin + gap + picMin;
    l.colW = l.twoCol ? std::min(std::clamp(l.full * 11 / 20, colMin, colMax), l.full - gap - picMin) : pictures ? l.full : std::min(l.full, colMax);
    l.labelW = std::clamp(l.colW - l.s.dropW - after, std::min(scale(160), l.colW * 2 / 5), scale(230));
    l.s.dropW = std::clamp(l.colW - l.labelW - after, scale(80), l.s.dropW);
    if (l.twoCol) l.picX = x0 + l.colW + gap, l.picW = l.full - l.colW - gap;
    else l.picX = x0 + l.labelW, l.picW = l.full - l.labelW;
    return l;
}

// --- The form as a view ---------------------------------------------------------------------------------------------
// A .dat entry's form (DataFormView): the title, the Rename and String links, the sections in the schema's order with
// each section's fields (labels, value boxes, yes/no values, dropdowns, notes, flag grids), the scroll (the window's own
// bar) and the mouse on the fields. The parts that are still the program's (the pictures beside the fields, the Units
// display, the requirements, the map's players, the Strings and Buttons tabs, their click areas and tooltips) come in
// through DataFormViewHost, drawn on the same Canvas.

// A click area of a field, from the last paint (the view's coordinates).
struct DataFormHit {
    draw::Rect r;
    int field = 0;  // the field's index in its schema
    int bit = 0;    // -1 the value box; >=0 a flag; -2 a reference link; -3 the label; -4 a dropdown; -5 a yes/no value;
                    // -6 a number's up arrow; -7 its down arrow; -8 the help icon (on the row under the mouse)
};

// A part of the form from the last paint, for a check (the SDL program's --check dataform): a section's fields or
// pictures, the Units display, the requirements, the map's players; its rectangle in the view's coordinates.
struct DataFormPart {
    std::string what;
    draw::Rect r;
};

// core/data_model.inc
std::wstring dataBadValueText(const DatField& f, uint32_t v);
std::wstring dataBadValuesText(int n);
std::pair<std::string, int> dataFieldTarget(const DatField& f, uint32_t v);  // (core/data_nav.inc)

class DataFormViewHost {
public:
    virtual ~DataFormViewHost() = default;
    virtual const DatTable* table() = 0;             // the open .dat (null: it did not load, or there is no project)
    virtual DatTable* editTable() = 0;               // the same table, to change its values
    virtual int entry() = 0;                         // the open entry
    virtual int& scroll() = 0;                       // the form's scroll in pixels (kept by the program: a tab switch resets it)
    virtual std::set<std::string>& hotFields() = 0;  // the fields under the mouse (the form's and the pictures')
    virtual bool hot(draw::Rect r) = 0;              // the mouse is over r
    virtual std::wstring noTableText() = 0;          // why there is no table to edit
    virtual bool mapPreview() { return true; }       // a map shows the graphics values (a mod's tab has none)
    // The paint: before it (the program's click areas go), the Strings or Buttons tab (true: it is that tab, painted from
    // y down), and after it (what is drawn over the form).
    virtual void beforePaint() = 0;
    virtual bool paintExtraTab(draw::Canvas& c, int& y) = 0;
    virtual void afterPaint(draw::Canvas& c) = 0;
    // The entry's title: its picture (empty: none) and its kind's icon.
    virtual draw::Image entryIcon() = 0;
    virtual UiIcon tabIcon() = 0;
    // The stat_txt.tbl string that names the entry in the game (0: none, or no strings to change); Rename and the link.
    virtual int nameString() = 0;
    virtual bool mapNames() = 0;  // the name is the map's own, not a string (a Cosmonarchy map's units)
    virtual bool renamed() = 0;   // and the map gave the entry another one
    virtual void rename(int sid, draw::Rect link) = 0;  // (`link`: Rename, in the form's coordinates; the pop-out goes under it)
    virtual void openString(int sid) = 0;
    virtual std::function<void()> importGraphics() { return {}; }  // a mod's unit: new graphics for it (empty: no link)
    // A field's note (the name of its value) and why it cannot be changed (empty: it can).
    virtual std::wstring fieldNote(const DatField& f, uint32_t v) = 0;
    virtual std::wstring readOnlyWhy(const DatField& f) = 0;
    virtual std::vector<std::pair<bool, std::wstring>> fieldProblems(const DatField&) { return {}; }  // what its value breaks (true: a crash)
    virtual draw::Image refIcon(const std::string& dat, uint32_t v) = 0;  // the picture of entry v of a .dat (empty: none)
    // The program's parts, each from y down; each returns the y under it.
    virtual int widgets(draw::Canvas& c, int section, int x, int y, int w) = 0;  // a section's pictures
    virtual void soundButton(draw::Canvas& c, draw::Rect r, int sfx) = 0;
    virtual void fieldMenu(draw::Canvas&, const DatField&, uint32_t /*v*/, draw::Rect) {}  // a button after a dropdown, at the place of the open button
    virtual int graphics(draw::Canvas&, int y, int /*right*/, int /*labelW*/) { return y; }  // a mod's graphics (images.dat); the next y
    virtual int unitDisplay(draw::Canvas& c, int y) = 0;
    virtual int requirements(draw::Canvas& c, int x0, int y, int colW) = 0;
    virtual int mapPlayers(draw::Canvas& c, int x0, int y, int colW, int labelW, int rowH) = 0;
    // A click area of the program's kind (a link, a read-only row): its click (may be null), tip and cursor.
    virtual void area(draw::Rect r, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor) = 0;
    // The mouse on the program's parts (they come first): a press (true: taken; the view then captures the mouse), a
    // move while pressed (true: taken), the release (lost: the mouse capture went before the button went up: a drag's
    // value is saved, a click does not run), the hover (true: the form repaints; `fields`: the fields the part
    // under the mouse shows), the cursor, the name feedback gives, a part that the wheel steps (its place; empty: none) and
    // its steps (above 0: up), and the right button (true: taken).
    virtual bool widgetPress(draw::Point pt) = 0;
    virtual bool widgetDrag(draw::Point pt) = 0;
    virtual void widgetRelease(bool lost) = 0;
    virtual bool widgetHover(draw::Point pt, std::set<std::string>& fields) = 0;
    virtual bool widgetCursor(draw::Point pt, draw::Cursor& c) = 0;
    virtual std::wstring widgetName(draw::Point pt) = 0;
    virtual draw::Rect widgetWheelTarget(draw::Point) { return {}; }
    virtual void widgetStep(draw::Point, int /*steps*/, int /*mods*/) {}
    virtual bool widgetMenu(draw::Point) { return false; }
    // What the fields do.
    virtual void commitEdit() = 0;                                  // the number entry's value goes in
    virtual void beginEdit(int field, draw::Rect box) = 0;          // the number entry on a value box
    virtual void dropdown(const DatField& f, draw::Rect box) = 0;   // a dropdown's list, under its box
    virtual std::vector<ListPickItem> dropdownItems(const DatField& f, uint32_t current) = 0;
    virtual void valueSet() = 0;                                    // after a value's change: the program saves it (an undo step) and repaints
    virtual void paintNow() = 0;                                    // the form's paint now (its click areas follow the last paint)
    virtual void goTo(const std::string& dat, int entry) = 0;       // a reference: open that entry
    virtual void fieldMenu(const DatField& f, draw::Point pt) = 0;  // the right button on a field (pt: the view's)
    virtual void status(const std::wstring& text) = 0;
    virtual bool travel(int button) = 0;                            // the mouse's back (1) and forward (2) buttons
    virtual void help(const DatField& f) = 0;                       // the field's help page (its help icon)
    virtual bool hasHelp(const DatField& f) = 0;                    // the field has a help page
};

class DataFormView final : public draw::View {
public:
    explicit DataFormView(DataFormViewHost& host) : host_(host) {}

    const std::vector<DataFormHit>& hits() const { return hits_; }
    int contentHeight() const { return height_; }                         // the form's height, from the last paint
    const std::vector<int>& sectionTops() const { return sectionTops_; }  // each section's place (content coordinates)
    // Scrolls to `pos` (kept inside the form).
    void scrollTo(int pos) {
        host_.scroll() = std::clamp(pos, 0, std::max(0, height_ - height()));
        invalidate();
    }
    // The field `name` of the open entry scrolls into view, and its row is marked until a press or another entry.
    void reveal(const std::string& name) { marked_ = name, markedAt_ = markKey(), revealDue_ = true, invalidate(); }
    // A field's value on the open entry (kept inside what the field can hold), saved with its undo step.
    void setValue(const DatField& f, uint32_t v) {
        DatTable* t = host_.editTable();
        if (!t) return;
        if (!dataApplyValue(*t, f, host_.entry(), v)) return host_.status(dataBadValueText(f, v));
        host_.valueSet();
    }
    // Tab (delta 1) and Shift+Tab (-1) in the number entry on `field`'s value box: its value goes in, and the entry goes
    // to the next (previous) value box in the form's order, scrolled into view.
    void editNeighbour(int field, int delta);
    const DatField* field(int index) const {
        const DatTable* t = host_.table();
        if (!t) return nullptr;
        for (const auto& f : t->schema().fields)
            if (f.index == index) return &f;
        return nullptr;
    }

    void paint(draw::Canvas& c) override;
    const std::vector<DataFormPart>& parts() const { return parts_; }
    // The notes after the value boxes from the last paint: the field (its name in the schema) and the text (a converted
    // value, "= 40 hit points", or the name of the value), for a check.
    const std::vector<std::pair<std::string, std::wstring>>& notes() const { return notes_; }
    bool mouse(const draw::MouseEvent& e) override;
    draw::Cursor cursor(draw::Point pt) override;
    std::wstring feedbackName(draw::Point pt) override;
    bool vscroll(int code, int pos, int track, int page) override;
    draw::Rect wheelTarget(draw::Point p) override {  // (a dropdown or a number: draw::WheelGesture)
        if (const draw::Rect r = host_.widgetWheelTarget(p); !r.empty()) return r;
        for (const auto& h : hits_)
            if ((h.bit == -1 || h.bit == -4) && h.r.contains(p)) {
                const DatField* f = field(h.field);
                const DatTable* t = host_.table();
                if (f && t && (h.bit == -4 || fieldIsNumber(t->schema().name, *f))) return h.r;
            }
        return {};
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, height_ - 1), page = height(), pos = host_.scroll();
        return true;
    }
    bool extraButton(int button) override { return (button == 1 || button == 2) && host_.travel(button); }
    void captureLost() override {  // (Alt+Tab during a drag: the value as it is goes in, with its undo step)
        if (std::exchange(pressed_, false)) host_.widgetRelease(true);
    }
    // The field that F1 opens the help page of: the field under the mouse, else the field that was clicked last on
    // this entry's form (its name in the schema; "" when none).
    std::string helpField() const {
        if (!host_.hotFields().empty()) {
            if (hoverField_ >= 0)
                if (const DatField* f = field(hoverField_); f && host_.hotFields().count(f->name)) return f->name;
            return *host_.hotFields().begin();
        }
        if (const DatField* f = field(lastField_)) return f->name;
        return "";
    }
    // The help icon of the row under the mouse (empty: none).
    draw::Rect helpIcon() const {
        for (const DataFormHit& h : hits_)
            if (h.bit == -8) return h.r;
        return {};
    }

private:
    void press(draw::Point pt, bool right);
    void hover(draw::Point pt);
    void wheel(const draw::MouseEvent& e);

    DataFormViewHost& host_;
    std::vector<DataFormHit> hits_;
    std::vector<int> sectionTops_;
    std::vector<DataFormPart> parts_;
    std::vector<std::pair<std::string, std::wstring>> notes_;
    int height_ = 0;
    bool pressed_ = false;  // a press on a program's part: the mouse is captured until it goes up
    int lastField_ = -1;    // the field that was clicked last (its index; F1's page when the mouse is on no field)
    std::string marked_, markedAt_;  // reveal: the field, and the entry that it is of
    bool revealDue_ = false;
    std::string markKey() const {
        const DatTable* t = host_.table();
        return t ? t->schema().name + ":" + std::to_string(host_.entry()) : std::string();
    }
    int hoverField_ = -1;   // the field whose row is under the mouse (-1: none)
};

inline void DataFormView::paint(draw::Canvas& c) {
    const draw::Font uiFont = c.setFont(c.font({draw::Face::Ui}));  // (the font the paint starts with: put back after each part)
    c.setFont(uiFont);
    const draw::Rect rc{0, 0, width(), height()};
    c.fill(rc, kBg);
    host_.beforePaint();
    hits_.clear();
    int& scrollPos = host_.scroll();
    const std::function<bool(draw::Rect)> hotRect = [this](draw::Rect r) { return host_.hot(r); };
    int y = scale(12) - scrollPos;
    const int x0 = scale(18), valW = scale(110), rowH = scale(26);
    const DataFormLayout lay = dataFormLayout(rc.right);
    const DataFormScale& s = lay.s;
    const int labelW = lay.labelW, colW = lay.colW, colRight = x0 + colW;
    const bool twoCol = lay.twoCol;
    parts_.clear();
    notes_.clear();
    if (!marked_.empty() && markKey() != markedAt_) marked_.clear(), revealDue_ = false;
    int markedY = -1;  // (in the form)
    const DatTable* tp = host_.table();
    if (host_.paintExtraTab(c, y)) {
    } else if (!tp) {
        c.text({x0, scale(40), rc.right - x0, rc.bottom},
               host_.noTableText(), kDim, draw::kWrap);
    } else {
        const DatTable& t = *tp;
        const std::string& dat = t.schema().name;
        const int u = host_.entry();
        // Title: icon, name, id.
        int changedHere = 0;
        for (const auto& f : t.schema().fields) changedHere += f.covers(u) && t.changed(f, u);
        changedHere += host_.renamed();
        const std::wstring name = datEntryName(dat, u);
        const int sid = host_.nameString();  // (below 0: a mod's unit that has no name yet, or a Cosmonarchy map's unit)
        const bool toString = sid > 0 && !host_.mapNames();
        const int buttonsW = sid == 0 ? 0 : scale(toString ? 64 : 36);  // (the buttons after the name)
        const kitpaint::TitleLayout title =
            kitpaint::drawTitle(c, x0, y, rc.right - x0 - buttonsW, host_.entryIcon(), true, host_.tabIcon(), name.empty() ? L"(unnamed)" : name,
                                widen(dat) + tr(L".dat entry ") + std::to_wstring(u) +
                                    (changedHere ? L"  \x00B7  " + std::to_wstring(changedHere) + tr(L" changed") : L""),
                                false);
        if (sid != 0) {  // Rename: the pencil after the name, as in Map data (its stat_txt.tbl string, with colors)
            const int bs = scale(26);
            const draw::Rect pencil{title.textRight + scale(8), y, title.textRight + scale(8) + bs, y + bs};
            kitpaint::drawIconFace(c, pencil, UiIcon::Edit, kitpaint::Tone::Normal, false, host_.hot(pencil));
            host_.area(pencil, [this, sid, pencil] { host_.rename(sid, pencil); },
                       host_.mapNames() ? L"Change the name that the game shows. An empty name gives the unit its old name back."
                                         : L"Change the name that the game shows. Each entry that uses this string gets the new name.", draw::Cursor::Hand);
            if (toString) {  // The name's string in Strings
                const draw::Rect open{pencil.right + scale(2), y, pencil.right + scale(2) + bs, y + bs};
                kitpaint::drawIconFace(c, open, UiIcon::OpenExternal, kitpaint::Tone::Primary, false, host_.hot(open));
                host_.area(open, [this, sid] { host_.openString(sid); }, trMessage(L"Open string " + std::to_wstring(sid) + L" in Strings"), draw::Cursor::Hand);
            }
        }
        y = title.next;
        c.setFont(uiFont);
        if (auto import = sid != 0 && !host_.mapNames() ? host_.importGraphics() : nullptr) {
            const std::wstring text = tr(L"Import graphics");
            const draw::Rect r{x0 + scale(52), y - scale(12), x0 + scale(52) + c.measure(text), y + scale(10)};
            kitpaint::drawLinkFace(c, r, text, kitpaint::Tone::Primary, host_.hot(r));
            host_.area(r, std::move(import), L"Import a sprite sheet, a GRP file or an ANIM file", draw::Cursor::Hand);
            y += scale(14);
        }
        int rightTop = y;  // where the right column is free
        // Sections in the schema's order, fields in each section's order.
        const auto& sch = t.schema();
        const int sections = int(sch.sections.size()) + 1;
        for (int si = 0; si < sections; ++si) {
            std::vector<const DatField*> fields;
            for (const auto& f : sch.fields)
                if (f.section == si) fields.push_back(&f);
            if (fields.empty()) continue;
            std::sort(fields.begin(), fields.end(), [](const DatField* a, const DatField* b) { return a->order < b->order; });
            // Section header.
            const std::wstring title = si < int(sch.sections.size()) ? datLabel(sch.sections[size_t(si)]) : L"Other";
            if (sectionTops_.size() <= size_t(si)) sectionTops_.resize(size_t(si) + 1, 0);
            sectionTops_[size_t(si)] = y + scrollPos;
            y = kitpaint::drawSectionHeader(c, x0, twoCol ? colRight : rc.right - x0, y, scale(stardraft::kit::kRowH), title);
            int widgetsBottom = y;
            if (twoCol) {  // the pictures, under what the right column already holds; none: the fields go on as they are
                const int wy = std::max(y, rightTop), wb = host_.widgets(c, si, lay.picX, wy, lay.picW);
                if (wb > wy) widgetsBottom = wb, rightTop = wb + scale(14), parts_.push_back({"pictures " + std::to_string(si), {lay.picX, wy, lay.picX + lay.picW, wb}});
            }
            const int fieldsTop = y;
            c.setFont(uiFont);
            auto& hotFields = host_.hotFields();
            // A changed value that the map view does not show (DAT-109: GRP File, the sizes, the overlays): a dim
            // chip at the end of its row. Returns the right edge that is left for the row's note.
            // `minLeft`: where the chip may start at the most (a dropdown keeps its least width); no room: no chip.
            auto notOnMap = [&](const DatField& f, bool mod, int rowY, int minLeft = 0) {
                if (!mod || !host_.mapPreview() || stardraft::datFieldMapLook(dat, f.name) != stardraft::DatMapLook::NotShown) return colRight;
                const std::wstring text = tr(L"Not shown on the map");
                const int cw = c.measure(text) + scale(16);
                if (colRight - cw < minLeft) return colRight;
                const draw::Rect r{colRight - cw, rowY + scale(4), colRight, rowY + rowH - scale(4)};
                kitpaint::drawChipFace(c, r, false, true);
                c.text(r, text, kFaint, draw::kMiddle | draw::kCenter);
                host_.area(r, nullptr, tr(L"The map view does not show this value. The game uses it."), draw::Cursor::Arrow);
                return int(r.left) - scale(8);
            };
            // A text that its place cuts off: the whole text as its tooltip.
            auto cutTip = [&](const draw::Rect& r, const std::wstring& text) {
                if (c.measure(text) > r.right - r.left) host_.area(r, nullptr, text, draw::Cursor::Arrow);
            };
            // Under a value that crashes the game or stops a unit together with others (DAT-122): what goes wrong.
            const auto problems = [&](const DatField& f) {
                for (const auto& [crash, text] : host_.fieldProblems(f)) {
                    const int left = x0 + labelW, icon = scale(16), textLeft = left + icon + scale(8);
                    const int h = std::max(rowH, int(c.measureBox(text, colRight - textLeft, draw::kWrap).y) + scale(8));
                    c.icon({left, y + scale(4), left + icon, y + scale(4) + icon}, int(crash ? UiIcon::Error : UiIcon::Warning), crash ? kBad : kWarn, icon);
                    c.text({textLeft, y + scale(4), colRight, y + h}, text, crash ? kBad : kWarn, draw::kWrap);
                    parts_.push_back({"problem " + f.name, {left, y, colRight, y + h}});
                    y += h;
                }
            };
            for (const DatField* fp : fields) {
                const DatField& f = *fp;
                const bool has = f.covers(u), mod = has && t.changed(f, u);
                const uint32_t v = has ? t.value(f, u) : 0;
                const std::wstring readOnlyWhy = has ? host_.readOnlyWhy(f) : L"";
                const bool ro = !readOnlyWhy.empty();
                const DataFieldRow fr = dataFieldRow(x0, labelW, valW, y, rowH, colRight, s);
                if (ro) host_.area({x0, y, colRight, y + rowH}, nullptr, readOnlyWhy, draw::Cursor::No);
                if (f.name == marked_) markedY = y + scrollPos;
                if (hotFields.count(f.name) || f.name == marked_) c.fill({x0 - scale(8), y, colRight, y + rowH}, kSel);
                // The row under the mouse: the help icon at the label's end (a click opens the field's help page).
                draw::Rect labelText = fr.label;
                if (hotFields.count(f.name) && host_.hasHelp(f)) {
                    const int ib = scale(stardraft::kit::kIconBox) - scale(4);
                    const draw::Rect hi{fr.label.right - scale(6) - ib, y + (rowH - ib) / 2, fr.label.right - scale(6), y + (rowH - ib) / 2 + ib};
                    kitpaint::drawIconFace(c, hi, UiIcon::Help, kitpaint::Tone::Normal, false, host_.hot(hi));
                    hits_.push_back({hi, f.index, -8});
                    host_.area(hi, nullptr, L"Open the help page of this field (F1)", draw::Cursor::Hand);
                    labelText.right = hi.left - scale(4);
                }
                cutTip(labelText, datLabel(f.name));
                c.text(labelText, datLabel(f.name), !has || ro ? kFaint : mod ? kGood : kDim, draw::kMiddle | draw::kEllipsis);
                hits_.push_back({fr.label, f.index, -3});  // (read only too: the right-click menu has Copy and Reset)
                // A yes/no value: a checkbox (click: 0 or 1).
                if (has && fieldIsBool(dat, f)) {
                    notOnMap(f, mod, y);
                    paintDataBool(c, fr, v, ro, mod, hotRect);
                    if (!ro) hits_.push_back({fr.boolCell, f.index, -5});
                    y += rowH;
                    problems(f);
                    continue;
                }
                // A reference or a choice: a dropdown (icon, name, number, the chevron). Anything else: a number to type.
                if (has && fieldIsDropdown(f)) {
                    const std::string refDat = fieldRefDat(f);
                    draw::Rect vb = fr.dropBox;
                    const std::wstring note = host_.fieldNote(f, v);
                    // (the chip at the row's end: the box and its open button end before it)
                    const int gap = scale(8 + stardraft::kit::kIconBox);  // (the open button between the box and the chip)
                    if (const int chipLeft = notOnMap(f, mod, y, vb.left + scale(60) + gap); chipLeft < colRight)
                        vb.right = std::min(vb.right, chipLeft - gap);
                    kitpaint::drawPickFace(c, vb, note.empty() ? L"#" + std::to_wstring(v) : note, mod, !ro && host_.hot(vb),
                                           refDat.empty() ? draw::Image{} : host_.refIcon(refDat, v + fieldRefFrom(f)), int(v), !ro);
                    if (!ro) hits_.push_back({vb, f.index, -4});
                    int after = vb.right + scale(4);  // (the buttons after the box)
                    if (dataFieldTarget(f, v).second >= 0) {  // follow it
                        const draw::Rect gt = kitpaint::square({after, y + scale(2), after + scale(stardraft::kit::kIconBox), y + rowH - scale(2)});
                        after = gt.right + scale(2);
                        kitpaint::drawIconFace(c, gt, UiIcon::OpenExternal, kitpaint::Tone::Primary, false, host_.hot(gt));  // open: jump to the entry
                        hits_.push_back({gt, f.index, -2});
                        if (refDat == "sfxdata") host_.soundButton(c, {gt.right + scale(4), gt.top, gt.right + scale(30), gt.bottom}, int(v));
                    }
                    if (refDat == "iscript") host_.fieldMenu(c, f, v, {after, y + scale(2), after + scale(stardraft::kit::kIconBox), y + rowH - scale(2)});
                    y += rowH;
                    problems(f);
                    continue;
                }
                const draw::Rect vb = fr.box;
                kitpaint::drawFieldBox(c, vb,
                                       !has || ro ? kitpaint::Field::ReadOnly : mod ? kitpaint::Field::Changed : host_.hot(vb) ? kitpaint::Field::Hot : kitpaint::Field::Normal);
                const bool number = has && !ro && fieldIsNumber(dat, f);
                draw::Rect vt = dataValueText(fr.box, s);  // (the UI font: a form's number fields, as the other forms')
                if (number) vt.right = kitpaint::numberArrowsRect(vb).left;
                c.text(vt, has ? fieldValueText(f, v) : L"\x2014", !has || ro ? kFaint : mod ? kGood : kText, draw::kMiddle | draw::kRight);
                c.setFont(uiFont);
                if (number) {  // up and down (click, or the mouse wheel anywhere on the box)
                    draw::Rect up, down;
                    kitpaint::numberArrowHalves(vb, up, down);
                    kitpaint::drawNumberArrows(c, vb, host_.hot(vb), host_.hot(up), host_.hot(down));
                    hits_.push_back({up, f.index, -6});
                    hits_.push_back({down, f.index, -7});
                }
                if (has && !ro) hits_.push_back({vb, f.index, -1});
                const std::wstring note = has ? host_.fieldNote(f, v) : L"not used by this entry";
                const int noteRight = notOnMap(f, mod, y);
                if (!note.empty()) {
                    notes_.push_back({f.name, note});
                    const draw::Rect nt{fr.note.left, fr.note.top, std::max(fr.note.left, noteRight), fr.note.bottom};

                    const DatSchema* target = f.ref.empty() ? nullptr : DatSchema::find(f.ref);
                    cutTip(nt, note);
                    const bool isLink = has && target && v < uint32_t(datEntries(f.ref)) && !datReserved(f.ref, int(v));
                    c.text(nt, note, isLink ? kAccent : mod ? kGood : kDim, draw::kMiddle | draw::kEllipsis);
                    if (isLink) hits_.push_back({{nt.left, nt.top, std::min(nt.right, nt.left + c.measure(note)), nt.bottom}, f.index, -2});
                }
                y += rowH;
                // Flags: a grid of checkboxes under the value.
                if (has && !f.flags.empty()) {
                    const int gridTop = y;
                    y += paintDataFlags(c, f, t, u, v, ro, x0, labelW, y, colW, s, hotRect,
                                        [this, &f](draw::Rect cell, int b) { hits_.push_back({cell, f.index, b}); });
                    if (ro) host_.area({x0, gridTop, colRight, y}, nullptr, readOnlyWhy, draw::Cursor::No);
                }
                problems(f);
            }
            if (y > fieldsTop) parts_.push_back({"fields " + std::to_string(si), {x0, fieldsTop, colRight, y}});
            if (dat == "images" && si == 1) {  // (a mod's: under the fields, beside the animation)
                const int top = y + scale(14), bottom = host_.graphics(c, top, colRight, labelW);
                if (bottom > top) parts_.push_back({"graphics", {x0, top, colRight, bottom}}), y = bottom;
                c.setFont(uiFont);
            }
            if (twoCol) y = std::max(y, widgetsBottom);
            else if (const int wy = y + scale(14), wb = host_.widgets(c, si, lay.picX, wy, lay.picW); wb > wy)  // one column: under the fields
                parts_.push_back({"pictures " + std::to_string(si), {lay.picX, wy, lay.picX + lay.picW, wb}}), y = wb;
            c.setFont(uiFont);
            y += scale(14);
        }
        // The parts under the sections, each across the fields' column (the part's name and its rows, for a check).
        auto part = [&](const char* what, int top, int bottom) {
            if (bottom > top) parts_.push_back({what, {x0, top, colRight, bottom}});
            c.setFont(uiFont);
            return bottom;
        };
        if (dat == "units") y = part("display", y, host_.unitDisplay(c, y));
        y = part("requirements", y, host_.requirements(c, x0, y, colW));
        y = part("players", y + scale(8), host_.mapPlayers(c, x0, y + scale(8), colW, labelW, rowH));  // the map's settings for each player
        y += rowH;
    }
    height_ = y + scrollPos;
    if (const int most = std::max(0, height_ - rc.bottom); scrollPos > most)  // taller window: the bar hides, so no scroll is left
        scrollPos = most, invalidate();
    if (std::exchange(revealDue_, false) && markedY >= 0 && (markedY < scrollPos || markedY + rowH > scrollPos + rc.bottom)) scrollTo(markedY - rc.bottom / 3);
    host_.afterPaint(c);
}

inline bool DataFormView::mouse(const draw::MouseEvent& e) {
    if (e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) marked_.clear();
    using draw::MouseKind;
    switch (e.kind) {
    case MouseKind::Move:
        if (pressed_ && host_.widgetDrag(e.pt)) return true;
        hover(e.pt);
        return true;
    case MouseKind::Leave:
        host_.hotFields().clear();
        invalidate();  // what shows only under the mouse goes
        return true;
    case MouseKind::Down:
        if (e.button != 0) return false;
        press(e.pt, false);
        return true;
    case MouseKind::Up:
        if (e.button == 0) {
            if (pressed_) {
                pressed_ = false;
                if (draw::Host* h = host()) h->capture(*this, false);
                host_.widgetRelease(false);
            }
            return true;
        }
        if (e.button != 1) return false;
        press(e.pt, true);
        return true;
    case MouseKind::Wheel:
        if (e.horizontal) return false;
        wheel(e);
        return true;
    default: return false;
    }
}

inline void DataFormView::press(draw::Point pt, bool right) {
    if (draw::Host* h = host()) h->focus(*this);
    if (!right && host_.widgetPress(pt)) {
        pressed_ = true;
        if (draw::Host* h = host()) h->capture(*this, true);
        return;
    }
    if (right && host_.widgetMenu(pt)) return;
    for (const DataFormHit& hit : hits_) {
        if (!hit.r.contains(pt)) continue;
        const DataFormHit h = hit;  // (an action can paint the form again)
        const DatField* f = field(h.field);
        const DatTable* table = host_.table();
        if (!f || !table) break;
        lastField_ = h.field;
        if (h.bit == -8) {  // the help icon
            if (!right) host_.help(*f);
            break;
        }
        if (right) {  // a field (its label or value): copy, paste, reset
            host_.fieldMenu(*f, pt);
            break;
        }
        const uint32_t v = table->value(*f, host_.entry());
        if (h.bit == -1) host_.beginEdit(h.field, h.r);
        else if (h.bit == -4) host_.dropdown(*f, h.r);
        else if (h.bit == -5) setValue(*f, v ? 0 : 1);
        else if (h.bit == -6 || h.bit == -7) {  // a number's arrows: one up or down (Shift: 10)
            host_.commitEdit();
            const int64_t step = (host() && (host()->modifiers() & draw::kShift) ? 10 : 1) * (h.bit == -6 ? 1 : -1);
            setValue(*f, fieldStepped(*f, table->value(*f, host_.entry()), step));
        } else if (h.bit >= 0) setValue(*f, v ^ (1u << h.bit));
        else if (h.bit == -2) {
            if (const auto [dat, entry] = dataFieldTarget(*f, v); entry >= 0) host_.goTo(dat, entry);
        }
        break;
    }
}

inline void DataFormView::editNeighbour(int editing, int delta) {
    std::vector<int> boxes;  // fields with a value box, in the order the form shows them
    for (const auto& h : hits_)
        if (h.bit == -1) boxes.push_back(h.field);
    const auto it = std::find(boxes.begin(), boxes.end(), editing);
    host_.commitEdit();
    if (it == boxes.end() || boxes.empty()) return;
    const int next = boxes[size_t((int(it - boxes.begin()) + delta + int(boxes.size())) % int(boxes.size()))];
    auto boxOf = [&](draw::Rect& r) {
        host_.paintNow();  // the hits follow the last paint
        for (const auto& h : hits_)
            if (h.bit == -1 && h.field == next) return r = h.r, true;
        return false;
    };
    draw::Rect r;
    if (!boxOf(r)) return;
    if (r.top < 0 || r.bottom > height()) {
        scrollTo(host_.scroll() + (r.top < 0 ? r.top - scale(40) : r.bottom - height() + scale(40)));
        if (!boxOf(r)) return;
    }
    host_.beginEdit(next, r);
}

inline void DataFormView::hover(draw::Point pt) {
    std::set<std::string> now;
    if (host_.widgetHover(pt, now)) invalidate();
    hoverField_ = -1;
    if (now.empty())
        for (const auto& h : hits_)
            if (h.r.contains(pt) || (pt.y >= h.r.top && pt.y < h.r.bottom && h.bit == -3 && pt.x < h.r.right + scale(560))) {
                if (const DatField* f = field(h.field)) now.insert(f->name), hoverField_ = h.field;
                break;
            }
    auto& hot = host_.hotFields();
    if (now != hot) {
        hot = std::move(now);
        invalidate();
    }
}

inline void DataFormView::wheel(const draw::MouseEvent& e) {
    const int delta = int(std::lround(e.wheel * 120));  // (the system's wheel units)
    if (!host_.widgetWheelTarget(e.pt).empty() && draw::wheelStep(e)) return host_.widgetStep(e.pt, delta / 120 ? delta / 120 : delta > 0 ? 1 : -1, e.mods);
    host_.commitEdit();
    // Over a dropdown: the wheel steps through its values (up: the one above in the list). Over a number: one up or down
    // (Shift: 10). Only when the wheel's gesture allows it (draw::wheelMayStep): a dropdown or a number that a scroll of
    // the form brings under the mouse does not change.
    if (draw::wheelMayStep(e))
        for (const auto& h : hits_) {
            if (h.bit == -1 && h.r.contains(e.pt)) {
                const DatField* f = field(h.field);
                const DatTable* t = host_.table();
                if (!f || !t || !fieldIsNumber(t->schema().name, *f)) continue;
                draw::noteWheelStepped();
                const int64_t step = ((e.mods & draw::kShift) ? 10 : 1) * (delta > 0 ? 1 : -1);
                setValue(*f, fieldStepped(*f, t->value(*f, host_.entry()), step));
                return;
            }
            if (h.bit != -4 || !h.r.contains(e.pt)) continue;
            const DatField* f = field(h.field);
            const DatTable* t = host_.table();
            if (!f || !t) break;
            draw::noteWheelStepped();
            const std::vector<ListPickItem> items = host_.dropdownItems(*f, t->value(*f, host_.entry()));
            const std::string cur = std::to_string(t->value(*f, host_.entry()));
            int i = -1;
            for (size_t k = 0; k < items.size(); ++k)
                if (items[k].value == cur) i = int(k);
            if (i < 0) return;  // (a value that the list does not have stays)
            const int steps = delta / 120, next = std::clamp(i - (steps ? steps : delta > 0 ? 1 : -1), 0, int(items.size()) - 1);
            if (next != i) {
                setValue(*f, uint32_t(std::stoul(items[size_t(next)].value)));
                host_.status(datLabel(f->name) + L": " + items[size_t(next)].label);
            }
            return;
        }
    if (e.exact) return scrollTo(host_.scroll() - int(e.panY));  // (macOS's trackpad: its own distance)
    scrollTo(host_.scroll() - delta * scale(26) * 3 / 120);
}

inline draw::Cursor DataFormView::cursor(draw::Point pt) {
    draw::Cursor c = draw::Cursor::Arrow;
    if (host_.widgetCursor(pt, c)) return c;
    for (const auto& h : hits_)
        if (h.r.contains(pt) && h.bit != -3 && h.bit != -8)  // a dropdown (-4) is a hand too
            return h.bit == -1 ? draw::Cursor::IBeam : h.bit <= -6 ? draw::Cursor::Arrow : draw::Cursor::Hand;
    return draw::Cursor::Arrow;
}

inline std::wstring DataFormView::feedbackName(draw::Point pt) {
    std::wstring n = host_.widgetName(pt);  // a preview's part: the fields it shows, else its tip
    if (!n.empty()) return n;
    for (const auto& h : hits_)  // a field: its name
        if (h.r.contains(pt))
            if (const DatField* f = field(h.field)) n = datLabel(f->name);
    return n.empty() ? L"the data form" : n;
}

inline bool DataFormView::vscroll(int code, int pos, int track, int page) {
    host_.commitEdit();
    // The window's bar (the SB_* requests): a line is a row, a page is the visible height.
    int s = host_.scroll();
    kitpaint::scrollRequest(code, s, scale(26), page, track);
    (void)pos;
    scrollTo(s);
    return true;
}
