// The establishing shot of a Cosmonarchy map (portable, core.inc; Map properties' last part, only for a Cosmonarchy map:
// core/cmbw.inc modTab): the pages with a picture and text that the mod shows before the map starts, when the map holds
// rez\est.txt (stardraft::cmbw::EstablishingShot). The pages as thumbnails at the left (a click shows a page, a drag
// moves it), the page as the game shows it, and under it what the page has: its picture, its text, the text's place and
// its display time; the shot's fade time. Each change goes into the map at once (one undo step).

// A picture of the shot as a thumbnail: made once for each content (the view is made again after each change).
struct EstThumb {
    static constexpr int kW = 256, kH = 144;
    std::vector<uint32_t> px;  // kW x kH; empty: not a picture that the game reads
};
// The content of a picture's file: its size, its name and its first and last 4 KB (the header; the palette at the end).
inline uint64_t estPictureKey(const ArchiveFile& f) {
    const size_t n = f.data.size(), part = std::min<size_t>(n, 4096);
    const char* d = reinterpret_cast<const char*>(f.data.data());
    const std::string_view head(d, part), tail(d + (n - part), part);
    return uint64_t(n) * 1000003u ^ std::hash<std::string_view>{}(head) * 31u ^ std::hash<std::string_view>{}(tail) ^ std::hash<std::string>{}(f.name);
}
inline std::shared_ptr<const EstThumb> estThumbOf(const ArchiveFile& f) {
    static std::map<uint64_t, std::shared_ptr<const EstThumb>> made;
    const uint64_t key = estPictureKey(f);
    if (const auto it = made.find(key); it != made.end()) return it->second;
    if (made.size() > 64) made.clear();
    auto t = std::make_shared<EstThumb>();
    made[key] = t;
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (!stardraft::cmbw::decodePcxRgba(f.data, w, h, rgba)) return t;
    t->px.resize(size_t(EstThumb::kW) * EstThumb::kH);
    for (int y = 0; y < EstThumb::kH; ++y)
        for (int x = 0; x < EstThumb::kW; ++x) {  // (the mean of the pixels under it)
            const int x0 = x * w / EstThumb::kW, x1 = std::max(x0 + 1, (x + 1) * w / EstThumb::kW);
            const int y0 = y * h / EstThumb::kH, y1 = std::max(y0 + 1, (y + 1) * h / EstThumb::kH);
            uint32_t sum[3] = {}, n = 0;
            for (int j = y0; j < y1; ++j)
                for (int i = x0; i < x1; ++i, ++n)
                    for (int k = 0; k < 3; ++k) sum[k] += rgba[(size_t(j) * size_t(w) + size_t(i)) * 4 + size_t(k)];
            t->px[size_t(y) * EstThumb::kW + size_t(x)] = 0xFF000000u | (sum[2] / n) << 16 | (sum[1] / n) << 8 | (sum[0] / n);
        }
    return t;
}

// The pages of the shot, one under the other, and Add page under them. A click shows a page, a drag moves it, the x on
// the page under the mouse deletes it. Keys: Up and Down, Alt+Up and Alt+Down (move), Delete.
class EstPagesView final : public draw::View {
public:
    static constexpr int kTileW = 128, kTileH = 72, kGap = 8, kAddH = 32;
    struct Item {
        std::wstring name;  // the first line of its text
        std::shared_ptr<const EstThumb> thumb;
    };
    std::function<void(int)> onSelect, onDelete;
    std::function<void(int from, int to)> onMove;  // (to: its place in the list without it)
    bool focusFromKeys() const { return keys_; }
    void setFocusFromKeys(bool on) { keys_ = on; }
    std::function<void()> onAdd;

    static int heightFor(int pages) { return scale((kTileH + kGap) * pages + kAddH); }
    void set(const std::vector<Item>& items, int current) {
        names_.clear();
        pics_.resize(items.size());
        for (size_t i = 0; i < items.size(); ++i) {
            names_.push_back(items[i].name);
            Pic& p = pics_[i];
            if (p.bitmap && p.of == items[i].thumb) continue;
            p.of = items[i].thumb;
            p.bitmap = std::make_unique<draw::Bitmap>();
            if (!p.of || p.of->px.empty()) continue;
            p.bitmap->resize(EstThumb::kW, EstThumb::kH);
            std::copy(p.of->px.begin(), p.of->px.end(), p.bitmap->pixels());
            p.bitmap->opaque = true;
            p.bitmap->changed();
        }
        current_ = current;
    }

    void paint(draw::Canvas& c) override {
        const int over = drag_.dragging() ? -1 : hot_;
        for (int i = 0; i < count(); ++i) {
            const draw::Rect r = tile(i);
            c.fill(r, RGB(0, 0, 0));
            draw::Bitmap* b = pics_[size_t(i)].bitmap.get();
            if (b && b->width()) c.bitmap(*b, {0, 0, b->width(), b->height()}, r, true);
            // (its number and its text's first line on a dark band: pages often have the same picture)
            const draw::Rect band{r.left, r.bottom - scale(20), r.right, r.bottom};
            c.fill(band, RGB(0, 0, 0), 170);
            const std::wstring no = std::to_wstring(i + 1);
            c.text({band.left + scale(6), band.top, band.right, band.bottom}, no, RGB(255, 255, 255), draw::kMiddle);
            c.text({band.left + scale(12) + c.measure(no), band.top, band.right - scale(4), band.bottom}, names_[size_t(i)], RGB(190, 190, 190),
                   draw::kMiddle | draw::kEllipsis);
            if (drag_.dragging() && drag_.item == i) c.fill(r, kBg, 150);
            const bool sel = i == current_;
            c.roundBox(r, draw::kNone, sel ? kAccent : i == over ? kBorderStrong : kBorder, 0.0f, sel ? std::max(1, scale(2)) : 1);
            if (i == over && count() > 1) {
                const draw::Rect x = closeOf(i);
                c.fill(x, xHot_ ? kBad : RGB(0, 0, 0), xHot_ ? 255 : 170);
                const int s = scale(16), l = (x.left + x.right - s) / 2, t = (x.top + x.bottom - s) / 2;
                c.icon({l, t, l + s, t + s}, int(UiIcon::Close), RGB(255, 255, 255), s);
            }
        }
        kitpaint::drawAddRowFace(c, addRect(), tr(L"Add page"), over == count());
        if (drag_.dragging() && drop_ >= 0) kitpaint::drawDropLine(c, 0, scale(kTileW), std::max(scale(1), tile(drop_).top - scale(kGap) / 2));
        if (keys_ && hasFocus()) paintFocusOutline(c, focusAdd_ ? addRect() : tile(current_));
    }
    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (drag_.move(*this, e.pt)) {
                drop_ = std::clamp((e.pt.y + scale(kTileH + kGap) / 2) / scale(kTileH + kGap), 0, count());
                invalidate();
                return true;
            }
            hover(e.pt);
            return true;
        case draw::MouseKind::Leave:
            if (hot_ != -1) hot_ = -1, xHot_ = false, invalidate();
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:  // (a quick second press on Add page or on an x)
            if (e.button != 0) return false;
            keys_ = false;
            hover(e.pt);
            focusAdd_ = hot_ == count();
            if (focusAdd_) onAdd();
            else if (hot_ >= 0 && xHot_) onDelete(hot_);
            else if (hot_ >= 0) {
                onSelect(hot_);
                drop_ = -1;
                drag_.press(*this, hot_, e.pt);
            }
            return true;
        case draw::MouseKind::Up: {
            if (e.button != 0) return false;
            const int at = std::exchange(drop_, -1), from = drag_.release(*this, e.pt);  // (the release ends the capture: captureLost)
            invalidate();
            if (from >= 0 && at >= 0) move(from, at > from ? at - 1 : at);
            return true;
        }
        default: return false;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (focusAdd_ && pressKey(e)) return onAdd(), true;
        const int d = e.key == draw::Key::Up ? -1 : e.key == draw::Key::Down ? 1 : 0;
        if (d && e.mods == draw::kAlt && !focusAdd_) return move(current_, current_ + d), true;
        if (e.mods) return false;
        if (d) {
            keys_ = true;
            if (focusAdd_) focusAdd_ = d > 0;
            else if (current_ + d >= count()) focusAdd_ = true;
            else if (current_ + d >= 0) onSelect(current_ + d);
            invalidate();
            return true;
        }
        if (e.key == draw::Key::Delete && !focusAdd_ && count() > 1) return onDelete(current_), true;
        return false;
    }
    void captureLost() override {
        if (drag_.armed()) drag_.cancel(*this), drop_ = -1, invalidate();
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return itemAt(a) == itemAt(b); }
    draw::Cursor cursor(draw::Point p) override {
        return drag_.dragging() ? draw::Cursor::SizeNS : itemAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = itemAt(p);
        if (i < 0) return {};
        if (i == count()) return tr(L"A new page after this one, with the same picture");
        if (count() > 1 && closeOf(i).contains(p)) return tr(L"Delete page");
        return tr(L"Page ") + std::to_wstring(i + 1);
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool) override { keys_ = true, focusAdd_ = false, invalidate(); }

private:
    struct Pic {
        std::shared_ptr<const EstThumb> of;
        std::unique_ptr<draw::Bitmap> bitmap;
    };
    std::vector<std::wstring> names_;
    std::vector<Pic> pics_;
    int current_ = 0, hot_ = -1, drop_ = -1;  // (hot_: count() is Add page)
    bool xHot_ = false, keys_ = false, focusAdd_ = false;
    kitui::ItemDrag drag_;

    int count() const { return int(names_.size()); }
    static draw::Rect tile(int i) {
        const int y = scale(kTileH + kGap) * i;
        return {0, y, scale(kTileW), y + scale(kTileH)};
    }
    draw::Rect addRect() const {
        const int y = scale(kTileH + kGap) * count();
        return {0, y, scale(kTileW), y + scale(kAddH)};
    }
    static draw::Rect closeOf(int i) {
        const draw::Rect r = tile(i);
        const int s = scale(24);
        return {r.right - s, r.top, r.right, r.top + s};
    }
    int itemAt(draw::Point p) const {
        for (int i = 0; i < count(); ++i)
            if (tile(i).contains(p)) return i;
        return addRect().contains(p) ? count() : -1;
    }
    void hover(draw::Point p) {
        const int i = itemAt(p);
        const bool x = i >= 0 && i < count() && count() > 1 && closeOf(i).contains(p);
        if (i != hot_ || x != xHot_) hot_ = i, xHot_ = x, invalidate();
    }
    void move(int from, int to) {
        if (to >= 0 && to < count() && to != from) onMove(from, to);
    }
};

// The place of the page's text: the screen in nine parts. The part under the mouse shows the text there in the preview;
// a click keeps it. The arrow keys move it.
class EstPlaceView final : public draw::View {
public:
    std::function<void()> onHover;
    bool focusFromKeys() const { return keys_; }
    void setFocusFromKeys(bool on) { keys_ = on; }
    std::function<void(int)> onPick;
    void setValue(int v) { value_ = v; }
    int hot() const { return hot_; }  // (-1: none)

    void paint(draw::Canvas& c) override {
        kitpaint::drawBox(c, {0, 0, width(), height()}, kCtl, hot_ >= 0 ? kBorderHot : kBorder);
        for (int i = 0; i < 9; ++i) {
            const draw::Rect r = cell(i);
            const int w = scale(12), h = scale(4), x = (r.left + r.right - w) / 2, y = (r.top + r.bottom - h) / 2;
            c.fill({x, y, x + w, y + h}, i == value_ ? kAccent : i == hot_ ? kText : kFaint);
        }
        if (keys_ && hasFocus()) paintFocusOutline(c, {0, 0, width(), height()});
    }
    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Move: hover(at(e.pt)); return true;
        case draw::MouseKind::Leave: hover(-1); return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button != 0) return false;
            keys_ = false;
            if (const int i = at(e.pt); i >= 0 && i != value_) onPick(i);
            return true;
        default: return false;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.mods || value_ < 0) return false;
        int x = value_ % 3, y = value_ / 3;
        if (e.key == draw::Key::Left) --x;
        else if (e.key == draw::Key::Right) ++x;
        else if (e.key == draw::Key::Up) --y;
        else if (e.key == draw::Key::Down) ++y;
        else return false;
        keys_ = true;
        x = std::clamp(x, 0, 2), y = std::clamp(y, 0, 2);
        if (y * 3 + x != value_) onPick(y * 3 + x);
        return true;
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return at(a) == at(b); }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = at(p);
        const auto& places = stardraft::cmbw::establishingShotPlaces();
        std::wstring t = tr(L"Place of text");
        if (i >= 0 && i < int(places.size())) t += L": ", t += tr(widen(places[size_t(i)].second).c_str());
        return t;
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool) override { keys_ = true, invalidate(); }

private:
    int value_ = 0, hot_ = -1;
    bool keys_ = false;
    draw::Rect cell(int i) const {
        const int x = i % 3, y = i / 3;
        const int m = scale(3), w = width() - 2 * m, h = height() - 2 * m;
        return {m + w * x / 3, m + h * y / 3, m + w * (x + 1) / 3, m + h * (y + 1) / 3};
    }
    int at(draw::Point p) const {
        for (int i = 0; i < 9; ++i)
            if (cell(i).contains(p)) return i;
        return -1;
    }
    void hover(int i) {
        if (i == hot_) return;
        hot_ = i;
        onHover();
        invalidate();
    }
};

class EstShotView final : public draw::View {
public:
    // The game's screen: a picture fills it (1080p: the mod's widescreen screen since October 2026; before, 640 x 480).
    static constexpr int kShotW = 1920, kShotH = 1080;
    static constexpr int kPreviewW = 640, kPreviewMinW = 320;  // (setRoom)
    int room_ = 0;

    EstShotView() : textEd_(textSpec()) {
        add_.setText(tr(L"Add establishing shot"));
        add_.setTone(stardraft::kit::Tone::Primary);
        add_.setTip(tr(L"Pages with a picture and text that Cosmonarchy shows before the map starts"));
        add_.onClick = [this] { create(); };
        picture_.setTip(tr(L"The picture of the page. The game shows it at 1920 x 1080 pixels with 256 colors."));
        picture_.onChange = [this](int i) { pickPicture(i); };
        textEd_.setColors(draw::rgb(184, 184, 232), draw::rgb(0x11, 0x11, 0x11));  // (the game's colors on its dark ground)
        textEd_.onChange = [this] { textDirty_ = true, invalidate(); };
        textEd_.onFocusLost = [this] { commitText(); };
        display_.setTip(tr(L"How long the game shows the page, in seconds"));
        display_.onChange = [this](int i) { setDisplay(i >= 0 && i < int(displayMs_.size()) ? displayMs_[size_t(i)] : -2); };
        timeTyping(display_, [this](int s) { setDisplay(s * 1000); });
        fade_.setTip(tr(L"How long each page fades in and out, in seconds"));
        fade_.onChange = [this](int i) { setFade(i >= 0 && i < int(fadeMs_.size()) ? fadeMs_[size_t(i)] : -2); };
        timeTyping(fade_, [this](int s) { setFade(s * 1000); });
        deletePage_.setGlyph(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Delete)));
        deletePage_.onClick = [this] { deletePage(page()); };
        remove_.setGlyph(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Delete)));
        remove_.setTip(tr(L"Delete the establishing shot and its pictures"));
        remove_.onClick = [this] { removeShot(); };
        place_.onPick = [this](int i) { setPlace(i); };
        place_.onHover = [this] { invalidate(); };
        pages_.onSelect = [this](int i) { commitText(), page() = i, sync(), invalidate(); };
        pages_.onDelete = [this](int i) { deletePage(i); };
        pages_.onMove = [this](int from, int to) { movePage(from, to); };
        pages_.onAdd = [this] { addPage(); };
        for (draw::View* v : std::initializer_list<draw::View*>{&add_, &pages_, &picture_, &textEd_, &place_, &display_, &fade_, &deletePage_, &remove_})
            add(*v, {0, 0, 0, 0});
        sync();
    }
    // (--check est: the page shown, of the pages, the place of its text, and each page's first line)
    std::string checkLine() {
        const Editor* ed = appState().ed.get();
        if (!ed || !ed->archiveFile("rez\\est.txt")) return "est: none";
        const auto shot = shotOf(*ed);
        const int n = int(shot.pages.size()), at = std::clamp(page(), 0, std::max(0, n - 1));
        std::string firsts;
        for (const auto& p : shot.pages) firsts += (firsts.empty() ? "" : "|") + (p.lines.empty() ? std::string("-") : p.lines.front());
        std::string out = "est: page=" + std::to_string(at + 1) + "/" + std::to_string(n) + " place=" + std::to_string(n ? placeIndex(shot.pages[size_t(at)]) : -1) +
                          " pages=" + firsts;
        // (the font file of each page, and white and red text on the shown page's picture)
        out += "\nest fonts:";
        for (const auto& p : shot.pages) out += " " + (p.font.empty() ? std::string("-") : p.font) + (ed->archiveFile(p.font) ? "" : " (not in the map)");
        if (const auto colors = n ? textColors(*ed, shot, at) : std::vector<draw::Color>{}; !colors.empty())
            for (const int code : {4, 8}) {
                char s[32];
                std::snprintf(s, sizeof s, " <%02X>=%d,%d,%d", code, int(colors[size_t(code)] & 255), int(colors[size_t(code)] >> 8 & 255), int(colors[size_t(code)] >> 16 & 255));
                out += s;
            }
        return out;
    }
    // The page's text has the keyboard: the page waits with its reload (the text goes into the map when it loses it).
    bool typing() const { return textEd_.hasFocusInside(); }
    // The part with the keyboard focus, for the view that is made again after a change: the keys go on there (-1: none).
    struct Focus {
        int part = -1;
        bool keys = false;
    };
    Focus focusNow() const {
        for (size_t i = 0; i < children().size(); ++i)
            if (children()[i]->hasFocus())
                return {int(i), children()[i] == &pages_ ? pages_.focusFromKeys() : children()[i] == &place_ && place_.focusFromKeys()};
        return {};
    }
    void focusAgain(Focus f) {
        if (f.part < 0 || f.part >= int(children().size())) return;
        children()[size_t(f.part)]->focus();
        pages_.setFocusFromKeys(f.keys), place_.setFocusFromKeys(f.keys);
    }
    // The room for the page (the host's, before it asks for the size): in a narrow window the preview is smaller, so that
    // the fields right of it show.
    void setRoom(int w) { room_ = w; }
    int previewWidth() const {
        const int rest = scale(stardraft::kit::kDialogPad * 2 + EstPagesView::kTileW + kGap + kFormGap + kLabelW + kBoxW);
        return room_ > 0 ? std::clamp(room_ - rest, scale(kPreviewMinW), scale(kPreviewW)) : scale(kPreviewW);
    }
    int preferredWidth() const {
        return scale(stardraft::kit::kDialogPad * 2 + EstPagesView::kTileW + kGap + kFormGap + kLabelW + kBoxW) + previewWidth();
    }
    int preferredHeight() const {
        const Editor* ed = appState().ed.get();
        const int pages = ed && ed->archiveFile("rez\\est.txt") ? int(shotOf(*ed).pages.size()) : 0;
        const int top = scale(stardraft::kit::kDialogPad + stardraft::kit::kRowH + 10);
        const int body = std::max({previewWidth() * kShotH / kShotW, EstPagesView::heightFor(pages), pages ? formHeight() : 0});
        return top + body + scale(stardraft::kit::kDialogPad);
    }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        const int pad = scale(stardraft::kit::kDialogPad), rowH = scale(stardraft::kit::kRowH), bh = scale(stardraft::kit::kButtonH);
        const int top = kitpaint::drawSectionHeader(c, pad, width() - pad, pad, rowH, tr(L"Establishing shot")) + scale(10);
        const Editor* ed = appState().ed.get();
        const bool has = ed && ed->archiveFile("rez\\est.txt");
        const auto shot = has ? shotOf(*ed) : stardraft::cmbw::EstablishingShot{};
        const int pages = int(shot.pages.size());
        page() = std::clamp(page(), 0, std::max(0, pages - 1));
        const stardraft::cmbw::EstablishingShot::Page* pg = pages ? &shot.pages[size_t(page())] : nullptr;
        // (no shot yet: the empty screen with Add on it)
        add_.setVisible(!has);
        for (draw::View* v : std::initializer_list<draw::View*>{&pages_, &fade_, &remove_}) v->setVisible(has);
        for (draw::View* v : std::initializer_list<draw::View*>{&picture_, &textEd_, &place_, &display_}) v->setVisible(pg != nullptr);
        deletePage_.setVisible(pages > 1);

        // The pages, left of the preview.
        std::vector<EstPagesView::Item> items;
        const std::vector<std::string> pics = shownPictures(shot);
        for (int i = 0; i < pages; ++i) {
            const ArchiveFile* f = pics[size_t(i)].empty() ? nullptr : ed->archiveFile(pics[size_t(i)]);
            std::wstring name;  // (its first line that is not empty)
            for (const std::string& l : linesOf(shot, i))
                if (name.empty()) name = gameTextPlain(l);
            items.push_back({name, f ? estThumbOf(*f) : nullptr});
        }
        pages_.set(items, page());
        const int listW = scale(EstPagesView::kTileW);
        pages_.setFrame({pad, top, pad + listW, top + EstPagesView::heightFor(pages)});

        // The preview: the page's picture (the page before's when it has none of its own), its text at its place.
        const int pw = previewWidth(), ph = pw * kShotH / kShotW, px = has ? pad + listW + scale(kGap) : pad;
        preview_ = {px, top, px + pw, top + ph};
        const draw::Rect pv = preview_;
        c.fill(pv, RGB(0, 0, 0));
        const std::string bg = pages ? pics[size_t(page())] : std::string();
        int picW = 0, picH = 0;
        draw::Bitmap* b = has && !bg.empty() ? pictureOf(*ed, bg, picW, picH) : nullptr;
        noPicture_ = pg && !b;
        if (b) c.bitmap(*b, {0, 0, b->width(), b->height()}, pv, true);
        else if (noPicture_) {  // (a click imports one)
            const int s = scale(32), cx = (pv.left + pv.right) / 2, cy = (pv.top + pv.bottom) / 2;
            const draw::Color col = overPicture_ ? kAccent : RGB(148, 148, 148);  // (on the game's black in each theme)
            c.icon({cx - s / 2, cy - s, cx + s / 2, cy}, int(UiIcon::DatImages), col, s);
            c.text({pv.left, cy + scale(6), pv.right, cy + scale(6) + rowH}, tr(L"Import picture\x2026"), col, draw::kMiddle | draw::kCenter);
        }
        c.roundBox(pv, draw::kNone, noPicture_ && overPicture_ ? kAccent : kBorder, 0.0f, 1);
        textAt_ = {};
        if (pg) paintText(c, linesOf(shot, page()), pg->place, textColors(*ed, shot, page()));
        // (only a picture that is not the game's screen says its size, on the picture)
        if (b && (picW != kShotW || picH != kShotH)) {
            const std::wstring info = std::to_wstring(picW) + L" x " + std::to_wstring(picH) + tr(L", not 1920 x 1080");
            const int l = pv.left + scale(8), t = pv.top + scale(8);
            const draw::Rect r{l, t, std::min(pv.right - scale(8), l + c.measure(info) + scale(16)), t + rowH};
            c.fill(r, RGB(0, 0, 0), 190);
            c.text({r.left + scale(8), r.top, r.right, r.bottom}, info, kWarn, draw::kMiddle | draw::kEllipsis);
        }
        if (!has) {
            const int w = add_.preferredWidth(c) + scale(24), x = (pv.left + pv.right - w) / 2, y = (pv.top + pv.bottom - bh) / 2;
            add_.setFrame({x, y, x + w, y + bh});
            return;
        }

        // Right of the preview, as the other parts of Map properties: the page's rows, then the rows of all pages.
        const int fh = scale(stardraft::kit::kFieldH), pitch = fh + scale(8), box = scale(stardraft::kit::kIconBox);
        const int lx = pv.right + scale(kFormGap), x1 = lx + scale(kLabelW), right = x1 + scale(kBoxW);
        const auto heading = [&](const std::wstring& t, int y, stardraft::kit::IconButton& icon) {
            c.text({lx, y, right - box, y + fh}, t, kText, draw::kMiddle);
            c.fill({lx, y + fh, right, y + fh + 1}, kBorder);
            icon.setFrame({right - box, y + (fh - box) / 2, right, y + (fh - box) / 2 + box});
        };
        const auto label = [&](const wchar_t* t, int y) { c.text({lx, y, x1 - scale(8), y + fh}, tr(t), kDim, draw::kMiddle); };
        int y = top;
        heading(tr(L"Page ") + std::to_wstring(page() + 1), y, deletePage_);
        deletePage_.setTip(tr(L"Delete page ") + std::to_wstring(page() + 1));
        y += pitch;
        label(L"Picture", y), picture_.setFrame({x1, y, right, y + fh}), y += pitch;
        const int textH = textEd_.heightFor(scale(kBoxW), scale(kTextH));
        label(L"Text", y), textEd_.setFrame({x1, y, right, y + textH}), y += textH + scale(10);
        place_.setValue(pg ? placeIndex(*pg) : -1);
        label(L"Text place", y), place_.setFrame({x1, y, x1 + scale(kPlaceW), y + scale(kPlaceH)}), y += scale(kPlaceH) + scale(8);
        label(L"Display time", y), display_.setFrame({x1, y, right, y + fh}), y += pitch + scale(14);
        heading(tr(L"All pages"), y, remove_);
        y += pitch;
        label(L"Fade time", y), fade_.setFrame({x1, y, right, y + fh});
    }
    // A click on the text edits it; on a page without a picture, a click on the screen imports one.
    bool mouse(const draw::MouseEvent& e) override {
        const bool text = textAt_.contains(e.pt), picture = !text && noPicture_ && preview_.contains(e.pt);
        switch (e.kind) {
        case draw::MouseKind::Move: over(text, picture); return false;
        case draw::MouseKind::Leave: over(false, false); return false;
        case draw::MouseKind::Down:
            over(text, picture);
            pressed_ = e.button == 0 && (text || picture);
            return pressed_;
        case draw::MouseKind::Up:
            if (e.button != 0 || !std::exchange(pressed_, false)) return false;
            if (text && overText_) textEd_.focus();
            else if (picture && overPicture_) choosePicture();
            return true;
        default: return false;
        }
    }
    draw::Cursor cursor(draw::Point p) override {
        return textAt_.contains(p) || (noPicture_ && preview_.contains(p)) ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }

private:
    static constexpr int kGap = 12, kFormGap = 32, kLabelW = 120, kBoxW = 320, kTextH = 96, kPlaceW = 72, kPlaceH = 40;
    stardraft::kit::Button add_;
    stardraft::kit::Dropdown picture_, display_, fade_;
    GameTextView textEd_;
    stardraft::kit::IconButton deletePage_, remove_;
    EstPagesView pages_;
    EstPlaceView place_;
    draw::Rect preview_{}, textAt_{};  // (as painted; textAt_: empty when the page has no text)
    bool noPicture_ = false, overText_ = false, overPicture_ = false, pressed_ = false;
    bool textDirty_ = false;                       // the text box has a change that is not in the map yet
    std::vector<std::string> pictureActs_;         // each picture item: a map file, "" the page before's, "\x01" Import
    std::vector<int> displayMs_, fadeMs_;          // each time item's milliseconds (-1: the default time)
    // The page shown of the open map. (Not the view's: each change of the map makes the view again.)
    static int& page() {
        static std::map<uint64_t, int> shown;  // (by Editor::openMark)
        const Editor* ed = appState().ed.get();
        return shown[ed ? ed->openMark() : 0];
    }
    draw::Bitmap picture_bitmap_;
    const Editor* pictureEd_ = nullptr;
    uint64_t pictureKey_ = 0;
    int pictureW_ = 0, pictureH_ = 0;
    uint64_t colorsKey_ = 0;
    std::vector<draw::Color> colors_;  // (textColors: of colorsKey_)

    static GameTextSpec textSpec() {
        GameTextSpec s;
        s.align = false;  // (the text's place sets its alignment)
        s.crlf = true;
        return s;
    }
    int formHeight() const {
        const int fh = scale(stardraft::kit::kFieldH), pitch = fh + scale(8);
        return pitch * 4 + textEd_.heightFor(scale(kBoxW), scale(kTextH)) + scale(10) + scale(kPlaceH) + scale(8) + scale(14) + fh;
    }
    // A time dropdown takes a typed whole number of seconds (0 to 600).
    static void timeTyping(stardraft::kit::Dropdown& d, std::function<void(int)> pick) {
        d.searchable = true, d.numberMax = 600;
        d.numberItem = [](int n) {
            stardraft::kit::DropdownItem it{std::to_wstring(n) + L" s", -1, n};
            it.numberHidden = true;
            return it;
        };
        d.onNumber = std::move(pick);
    }
    // The time items: the usual times and the value (when it is not one of them).
    static std::vector<stardraft::kit::DropdownItem> timeItems(std::vector<int>& ms, std::vector<int> usual, int now) {
        if (std::find(usual.begin(), usual.end(), now) == usual.end()) usual.push_back(now), std::sort(usual.begin(), usual.end());
        ms = usual;
        std::vector<stardraft::kit::DropdownItem> items;
        for (int v : usual) items.push_back({v < 0 ? tr(L"Default") : seconds(v), -1, -1});
        return items;
    }
    // The controls show the page's values (when the view is made and when another page shows).
    void sync() {
        const Editor* ed = appState().ed.get();
        if (!ed || !ed->archiveFile("rez\\est.txt")) return;
        const auto shot = shotOf(*ed);
        if (shot.pages.empty()) return;
        const int at = std::clamp(page(), 0, int(shot.pages.size()) - 1);
        const auto& pg = shot.pages[size_t(at)];
        // The picture: the map's pictures, the page before's (not the first page), Import.
        std::vector<stardraft::kit::DropdownItem> items;
        pictureActs_.clear();
        int value = -1;
        if (at > 0) {
            items.push_back({tr(L"Same as page ") + std::to_wstring(at), -1, -1}), pictureActs_.push_back("");
            if (pg.background.empty()) value = 0;
        }
        for (const ArchiveFile& f : ed->archiveFiles()) {
            const std::string& n = f.name;
            if (n.size() < 4 || !sameFile(n.substr(n.size() - 4), ".pcx")) continue;
            // (not the font files, but a page's own picture always)
            if (!sameFile(n, pg.background) && (madeFont(&f) || std::any_of(shot.pages.begin(), shot.pages.end(), [&](const auto& p) { return sameFile(p.font, n); })))
                continue;
            if (sameFile(n, pg.background)) value = int(items.size());
            items.push_back({widen(n), int(UiIcon::DatImages), -1}), pictureActs_.push_back(n);
        }
        items.push_back({tr(L"Import picture\x2026"), -1, -1}), pictureActs_.push_back("\x01");
        picture_.setItems(std::move(items));
        picture_.setValue(value);
        std::string text;
        for (size_t i = 0; i < pg.lines.size(); ++i) text += (i ? "\r\n" : "") + pg.lines[i];
        textEd_.setBytes(text);
        textDirty_ = false;
        display_.setItems(timeItems(displayMs_, {-1, 3000, 5000, 6500, 8000, 10000}, pg.displayMs));
        display_.setValue(int(std::find(displayMs_.begin(), displayMs_.end(), pg.displayMs) - displayMs_.begin()));
        fade_.setItems(timeItems(fadeMs_, {-1, 0, 500, 1000, 2000, 3000}, shot.fadeMs));
        fade_.setValue(int(std::find(fadeMs_.begin(), fadeMs_.end(), shot.fadeMs) - fadeMs_.begin()));
    }
    // The lines of page i as the preview shows them: the text box's while it has a change.
    std::vector<std::string> linesOf(const stardraft::cmbw::EstablishingShot& s, int i) const {
        if (!textDirty_ || i != page()) return s.pages[size_t(i)].lines;
        return splitLines(textEd_.readNow());
    }
    static std::vector<std::string> splitLines(const std::string& text) {
        std::vector<std::string> lines;
        std::string line;
        for (char ch : text)
            if (ch == '\n') lines.push_back(line), line.clear();
            else if (ch != '\r') line += ch;
        lines.push_back(line);
        return lines;
    }

    void over(bool text, bool picture) {
        if (text != overText_ || picture != overPicture_) overText_ = text, overPicture_ = picture, invalidate();
    }
    static int placeIndex(const stardraft::cmbw::EstablishingShot::Page& p) {
        const auto& places = stardraft::cmbw::establishingShotPlaces();
        for (size_t i = 0; i < places.size(); ++i)
            if (places[i].first == p.place) return int(i);
        return 0;
    }
    // Two names of the same file in the map (the map finds its files without case).
    static bool sameFile(const std::string& a, const std::string& b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    }
    // The picture that each page shows: its own, else the page before's (empty: none).
    static std::vector<std::string> shownPictures(const stardraft::cmbw::EstablishingShot& s) {
        std::vector<std::string> out;
        for (const auto& p : s.pages) out.push_back(!p.background.empty() ? p.background : out.empty() ? std::string() : out.back());
        return out;
    }
    // The font picture (FONTCOLOR) that the program makes for a picture: est\\est2.pcx has est\\est2_font.pcx. The game draws
    // the text with indexes into the picture's palette, so each picture needs its own (establishingShotFont). A file is a
    // made one by its content, never by its name: a mapper's own files stay.
    static bool madeFont(const ArchiveFile* f) { return f && stardraft::cmbw::isEstablishingShotFont(f->data); }
    static bool madeFont(const Editor& ed, const std::string& name) { return !name.empty() && madeFont(ed.archiveFile(name)); }
    // The name for the font of `picture`: with a number when a file that is not a made one has it.
    static std::string fontName(const Editor& ed, const std::vector<ArchiveFile>& files, const std::string& picture) {
        const size_t dot = picture.rfind('.'), slash = picture.find_last_of("\\/");
        const std::string stem = picture.substr(0, dot != std::string::npos && (slash == std::string::npos || dot > slash) ? dot : picture.size());
        for (int n = 1;; ++n) {
            const std::string name = stem + "_font" + (n > 1 ? std::to_string(n) : std::string()) + ".pcx";
            const ArchiveFile* f = ed.archiveFile(name);
            for (const ArchiveFile& g : files)
                if (sameFile(g.name, name)) f = &g;
            if (!f || madeFont(f)) return f ? f->name : name;
        }
    }
    // The file `name` of the map, else of the mod and the game; empty when there is none.
    static Bytes fileOf(const Editor& ed, const std::string& name) {
        if (const ArchiveFile* f = ed.archiveFile(name)) return f->data;
        Bytes b;
        std::string error;
        if (!ed.gameData().readFile(name, b, error)) b.clear();
        return b;
    }
    // The game's text colors (the mod's); empty when they cannot be read.
    static Bytes gameFont(const Editor& ed) { return fileOf(ed, "game\\tfontgam.pcx"); }
    // A page without a FONTCOLOR has the font of the page before it: a mapper's own one that goes on with the same picture
    // is written into the page (it stays the page's font when pages move or go).
    static void keepOwnFonts(const Editor& ed, stardraft::cmbw::EstablishingShot& s) {
        const auto shown = shownPictures(s);
        for (size_t i = 1; i < s.pages.size(); ++i) {
            const std::string& before = s.pages[i - 1].font;
            if (s.pages[i].font.empty() && !before.empty() && !madeFont(ed, before) && sameFile(shown[i], shown[i - 1])) s.pages[i].font = before;
        }
    }
    // Each page's FONTCOLOR: the made one of the picture that it shows, in `files` when the map does not have it as it is
    // now. A mapper's own font stays, and so does the font of a page whose picture cannot be read. The made fonts of `before`
    // that no page has now go into `gone`.
    static void setFonts(const Editor& ed, stardraft::cmbw::EstablishingShot& s, const std::vector<std::string>& before, std::vector<ArchiveFile>& files,
                         std::vector<std::string>& gone) {
        const Bytes game = gameFont(ed);
        if (game.empty()) return;
        const auto shown = shownPictures(s);
        for (size_t i = 0; i < s.pages.size(); ++i) {
            std::string& font = s.pages[i].font;
            if (!font.empty() && !madeFont(ed, font)) continue;
            if (shown[i].empty()) {
                font.clear();
                continue;
            }
            const auto put = std::find_if(files.begin(), files.end(), [&](const ArchiveFile& f) { return sameFile(f.name, shown[i]); });
            Bytes made = stardraft::cmbw::establishingShotFont(put != files.end() ? put->data : fileOf(ed, shown[i]), game);
            if (made.empty()) continue;
            font = fontName(ed, files, shown[i]);
            const ArchiveFile* has = ed.archiveFile(font);
            if ((has && has->data == made) || std::any_of(files.begin(), files.end(), [&](const ArchiveFile& f) { return sameFile(f.name, font); })) continue;
            files.push_back({font, std::move(made)});
        }
        for (const std::string& f : before)
            if (madeFont(ed, f) && std::none_of(s.pages.begin(), s.pages.end(), [&](const auto& p) { return sameFile(p.font, f); }) &&
                std::none_of(gone.begin(), gone.end(), [&](const std::string& g) { return sameFile(g, f); }))
                gone.push_back(mapName(ed, f));
    }
    // The colors that page i's text codes have in the game: its FONTCOLOR (the last one before it, else the game's own
    // indexes) in the palette of its picture. Empty: no picture to tell.
    const std::vector<draw::Color>& textColors(const Editor& ed, const stardraft::cmbw::EstablishingShot& s, int i) {
        const std::string picture = shownPictures(s)[size_t(i)];
        std::string font;
        for (int k = i; k >= 0 && font.empty(); --k) font = s.pages[size_t(k)].font;
        const ArchiveFile* p = picture.empty() ? nullptr : ed.archiveFile(picture);  // (as the preview: only the map's pictures show)
        const ArchiveFile* f = font.empty() ? nullptr : ed.archiveFile(font);
        const uint64_t key = p ? estPictureKey(*p) * 31u ^ (f ? estPictureKey(*f) : 1u) : 0;
        if (colorsKey_ == key) return colors_;
        colorsKey_ = key, colors_.clear();
        std::array<int, 32> rgb{};
        if (!p || !stardraft::cmbw::establishingShotTextColors(p->data, f ? f->data : gameFont(ed), rgb)) return colors_;
        for (const int v : rgb) colors_.push_back(v < 0 ? 0xFFFFFFFF : draw::rgb(v >> 16 & 255, v >> 8 & 255, v & 255));
        return colors_;
    }
    // The page's text in the preview, at its place (or at the place under the mouse), in the text's colors; a frame round
    // it under the mouse.
    void paintText(draw::Canvas& c, const std::vector<std::string>& lines, const std::string& place, const std::vector<draw::Color>& colors) {
        const auto& places = stardraft::cmbw::establishingShotPlaces();
        const int hot = place_.hot();
        const std::string& p = hot >= 0 && hot < int(places.size()) ? places[size_t(hot)].first : place;
        // (each line has the place's alignment before its own code, and a left one starts with the normal color: its
        // first two characters are then never a button's prefix)
        const bool left = p.find("LEFT") != std::string::npos, right = p.find("RIGHT") != std::string::npos;
        std::string t;
        int textW = 0;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (i) t += '\n';
            if (!left) t += right ? '\x12' : '\x13';
            else if (!i) t += '\x01';
            t += lines[i];
            textW = std::max(textW, c.measure(gameTextPlain(lines[i])));
        }
        const draw::Rect pv = preview_;
        const int m = pv.width() * 10 / 640;  // (the game's 10 pixels from the edge of a 640-pixel-wide screen, in the preview's scale)
        const draw::Rect inner{pv.left + m, pv.top + m, pv.right - m, pv.bottom - m};
        const int th = drawGameText(c, {inner.left, -100000, inner.right, -90000}, t, kDim);  // (its height: drawn out of view)
        const int ty = p.find("UPPER") != std::string::npos || p == "SCREENTOP" ? inner.top
                       : p.find("LOWER") != std::string::npos || p == "SCREENBOTTOM" ? inner.bottom - th
                                                                                      : inner.top + (inner.height() - th) / 2;
        std::string shadow;  // (the same text without its color codes, black, 1 px off)
        for (const char ch : t)
            if (static_cast<unsigned char>(ch) >= 0x20 || ch == '\n' || ch == '\x12' || ch == '\x13') shadow += ch;
        c.pushClip(pv);  // (a long word or many lines: nothing outside the picture)
        drawGameText(c, {inner.left + 1, ty + 1, inner.right + 1, ty + 1 + th}, shadow, RGB(0, 0, 0));
        const draw::Color normal = colors.empty() ? RGB(230, 230, 230) : colors[1];
        drawGameText(c, {inner.left, ty, inner.right, ty + th}, t, normal, 0, false, 0, colors.empty() ? nullptr : colors.data());
        c.popClip();
        if (!textW) return;
        textW = std::min(std::max(textW, scale(24)), inner.width());
        const int tx = left ? inner.left : right ? inner.right - textW : inner.left + (inner.width() - textW) / 2, e = scale(4);
        textAt_ = {std::max(pv.left, tx - e), std::max(pv.top, ty - e), std::min(pv.right, tx + textW + e), std::min(pv.bottom, ty + th + e)};
        if (overText_) c.roundBox(textAt_, draw::kNone, kAccent, 0.0f, 1);
    }

    static std::wstring seconds(int ms) {
        if (ms < 0) return tr(L"the default time");
        wchar_t s[32];
        std::swprintf(s, 32, L"%g s", ms / 1000.0);
        return s;
    }
    // The picture of the map's file `name` (decoded again when the file changes), and its size.
    draw::Bitmap* pictureOf(const Editor& ed, const std::string& name, int& w, int& h) {
        const ArchiveFile* f = ed.archiveFile(name);
        if (!f) return nullptr;
        const uint64_t key = estPictureKey(*f);
        if (pictureEd_ != &ed || pictureKey_ != key) {
            pictureEd_ = &ed, pictureKey_ = key;
            std::vector<uint8_t> rgba;
            if (!stardraft::cmbw::decodePcxRgba(f->data, pictureW_, pictureH_, rgba)) {
                picture_bitmap_.resize(0, 0), pictureW_ = pictureH_ = 0;
                return nullptr;
            }
            picture_bitmap_.resize(pictureW_, pictureH_);
            std::memcpy(picture_bitmap_.pixels(), rgba.data(), rgba.size());
            picture_bitmap_.opaque = true;
            picture_bitmap_.changed();
        }
        w = pictureW_, h = pictureH_;
        return picture_bitmap_.width() ? &picture_bitmap_ : nullptr;
    }
    // The name of the map's file `name` as the map has it (its case), else `name`.
    static std::string mapName(const Editor& ed, const std::string& name) {
        const ArchiveFile* f = ed.archiveFile(name);
        return f ? f->name : name;
    }
    static stardraft::cmbw::EstablishingShot shotOf(const Editor& ed) {
        const ArchiveFile* f = ed.archiveFile("rez\\est.txt");
        return stardraft::cmbw::parseEstablishingShot(f ? std::string(f->data.begin(), f->data.end()) : std::string());
    }
    // The map's shot, changed by `edit`, back into the map with the files `more` (a picture) and without the
    // files `gone`, all in one undo step.
    void change(const std::function<void(stardraft::cmbw::EstablishingShot&)>& edit, const std::wstring& message, std::vector<ArchiveFile> more = {},
                std::vector<std::string> gone = {}) {
        commitText();  // (a typed text first: its own step)
        Editor* ed = appState().ed.get();
        if (!ed) return;
        auto shot = shotOf(*ed);
        if (shot.pages.empty()) shot.pages.push_back({});
        std::vector<std::string> fonts;
        keepOwnFonts(*ed, shot);
        for (const auto& p : shot.pages) fonts.push_back(p.font);
        edit(shot);
        setFonts(*ed, shot, fonts, more, gone);
        const std::string text = stardraft::cmbw::establishingShotText(shot);
        more.push_back({mapName(*ed, "rez\\est.txt"), Bytes(text.begin(), text.end())});
        ed->setArchiveFiles(std::move(more), gone);
        setMessage(message);
        sync();  // (the fields show the change now: the page's reload comes later)
        invalidate();
    }
    stardraft::cmbw::EstablishingShot::Page& cur(stardraft::cmbw::EstablishingShot& s) {
        page() = std::clamp(page(), 0, int(s.pages.size()) - 1);
        return s.pages[size_t(page())];
    }
    void create() {
        page() = 0;
        change(
            [](stardraft::cmbw::EstablishingShot& s) {
                s.fadeMs = 1000;
                auto& p = s.pages.front();
                p.background = "est\\est.pcx", p.displayMs = 6500, p.place = "SCREENLOWERLEFT";
                if (p.lines.empty()) p.lines = {"MAP TITLE", "", "A place, a time"};
            },
            tr(L"Added an establishing shot"));
    }
    void addPage() {
        Editor* ed = appState().ed.get();
        if (!ed) return;
        const int at = page() + 1;
        change(
            [&](stardraft::cmbw::EstablishingShot& s) {
                stardraft::cmbw::EstablishingShot::Page p;
                const auto& was = cur(s);
                p.background = was.background, p.font = was.font, p.displayMs = was.displayMs, p.place = was.place, p.lines = {"NEW PAGE"};
                s.pages.insert(s.pages.begin() + std::min<int>(at, int(s.pages.size())), p);
            },
            tr(L"Added page ") + std::to_wstring(at + 1) + tr(L" to the establishing shot"));
        page() = at;
        sync();
        invalidate();
    }
    // After the pages went into another order (or one went): each of them shows the picture that it showed (`shown`).
    static void keepPictures(stardraft::cmbw::EstablishingShot& s, const std::vector<std::string>& shown) {
        for (size_t i = 0; i < s.pages.size(); ++i)
            if (s.pages[i].background.empty() && shown[i] != (i ? shown[i - 1] : std::string())) s.pages[i].background = shown[i];
    }
    void movePage(int from, int to) {
        const Editor* ed = appState().ed.get();
        if (!ed) return;
        const int n = int(shotOf(*ed).pages.size());
        if (from < 0 || to < 0 || from >= n || to >= n || from == to) return;
        change(
            [&](stardraft::cmbw::EstablishingShot& s) {
                auto shown = shownPictures(s);
                const auto pg = s.pages[size_t(from)];
                const std::string pic = shown[size_t(from)];
                s.pages.erase(s.pages.begin() + from), shown.erase(shown.begin() + from);
                s.pages.insert(s.pages.begin() + to, pg), shown.insert(shown.begin() + to, pic);
                keepPictures(s, shown);
            },
            tr(L"Moved page ") + std::to_wstring(from + 1) + tr(L" to place ") + std::to_wstring(to + 1));
        page() = to;
        sync();
        invalidate();
    }
    void deletePage(int at) {
        const Editor* ed = appState().ed.get();
        if (!ed) return;
        auto shot = shotOf(*ed);
        if (shot.pages.size() < 2 || at < 0 || at >= int(shot.pages.size())) return;
        const std::string pic = shot.pages[size_t(at)].background;
        const auto drop = [at](stardraft::cmbw::EstablishingShot& s) {
            auto shown = shownPictures(s);
            s.pages.erase(s.pages.begin() + at), shown.erase(shown.begin() + at);
            keepPictures(s, shown);
        };
        drop(shot);
        // (its picture goes too, when no other page shows it and the map holds it)
        std::vector<std::string> gone;
        if (!pic.empty() && ed->archiveFile(pic) &&
            std::none_of(shot.pages.begin(), shot.pages.end(), [&](const auto& p) { return sameFile(p.background, pic); }))
            gone.push_back(mapName(*ed, pic));
        change(drop, tr(L"Deleted page ") + std::to_wstring(at + 1) + tr(L" of the establishing shot"), {}, gone);
        if (page() >= at) page() = std::max(0, page() - 1);
        sync();
        invalidate();
    }
    // A file name in the map for page i's picture: est\est.pcx for the first, est\est<n>.pcx for the others.
    static std::string pictureName(const stardraft::cmbw::EstablishingShot& s, int i) {
        const std::string own = s.pages[size_t(i)].background;
        // (its own picture of the map, when no other page shows it: replaced in place)
        int users = 0;
        for (const auto& p : s.pages) users += sameFile(p.background, own);
        if (!own.empty() && users == 1 && sameFile(own.substr(0, 4), "est\\")) return own;
        for (int n = i + 1;; ++n) {
            const std::string name = n == 1 ? "est\\est.pcx" : "est\\est" + std::to_string(n) + ".pcx";
            if (std::none_of(s.pages.begin(), s.pages.end(), [&](const auto& p) { return sameFile(p.background, name); })) return name;
        }
    }
    void choosePicture() {
        Editor* ed = appState().ed.get();
        if (!ed) return;
        ShellFilePick pick;
        pick.title = tr(L"Import picture");
        pick.filters = {{L"Pictures (*.png;*.jpg;*.jpeg;*.bmp;*.pcx)", L"*.png;*.jpg;*.jpeg;*.bmp;*.pcx"}};
        const fs::path file = shellPickFile(pick);
        if (file.empty()) return;
        std::ifstream in(file, std::ios::binary);
        // (an 8-bit PCX goes into the map as it is; another picture becomes one of the game's size)
        Bytes data = stardraft::cmbw::establishingShotPicture(Bytes((std::istreambuf_iterator<char>(in)), {}));
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
        std::wstring how;
        if (!stardraft::cmbw::decodePcxRgba(data, w, h, rgba))
            return shellErrorBox(tr(L"StarDraft cannot read this picture. Use a PNG, JPG, BMP or 8-bit PCX file."), tr(L"Picture of the establishing shot"));
        if (w != kShotW || h != kShotH) {
            how = L" (" + std::to_wstring(w) + L" x " + std::to_wstring(h) + tr(L": the game's screen is 1920 x 1080)");
        }
        const auto shot = shotOf(*ed);
        if (shot.pages.empty()) return;
        const int at = std::clamp(page(), 0, int(shot.pages.size()) - 1);
        const std::string name = pictureName(shot, at);
        std::vector<ArchiveFile> picture;
        picture.push_back({mapName(*ed, name), std::move(data)});
        change([&](stardraft::cmbw::EstablishingShot& s) { cur(s).background = name; },
               tr(L"Imported ") + file.filename().wstring() + tr(L" for page ") + std::to_wstring(at + 1) + how, std::move(picture));
    }
    void pickPicture(int i) {
        if (i < 0 || i >= int(pictureActs_.size())) return;
        const std::string act = pictureActs_[size_t(i)];
        if (act == "\x01") {  // Import: a file; Cancel shows the page's picture again (Up, Down and the wheel only pass it)
            if (picture_.pickedFromList()) choosePicture();
            return sync(), invalidate();
        }
        change([&](stardraft::cmbw::EstablishingShot& s) { cur(s).background = act; },
               tr(L"Changed the picture of page ") + std::to_wstring(page() + 1));
    }
    // The text box's change into the map (when it loses the keyboard, and before another change).
public:
    // The typed text into the map now (a Save, Build, Undo or a tab switch: mapPageFlush).
    void flush() { commitText(); }

private:
    void commitText() {
        if (!textDirty_) return;
        textDirty_ = false;
        const std::vector<std::string> lines = splitLines(textEd_.bytes());
        const Editor* ed = appState().ed.get();
        if (!ed || !ed->archiveFile("rez\\est.txt")) return;
        auto shot = shotOf(*ed);
        if (shot.pages.empty() || cur(shot).lines == lines) return;
        const std::wstring message = tr(L"Changed the text of page ") + std::to_wstring(page() + 1);
        change([&](stardraft::cmbw::EstablishingShot& s) { cur(s).lines = lines; }, message);
    }
    void setPlace(int i) {
        const auto& places = stardraft::cmbw::establishingShotPlaces();
        if (i < 0 || i >= int(places.size())) return;
        change([&](stardraft::cmbw::EstablishingShot& s) { cur(s).place = places[size_t(i)].first; },
               tr(L"Moved the text of page ") + std::to_wstring(page() + 1) + tr(L" to ") + tr(widen(places[size_t(i)].second).c_str()));
    }
    // How long the page shows (-1: the default time; -2: nothing picked).
    void setDisplay(int ms) {
        if (ms < -1) return;
        change([&](stardraft::cmbw::EstablishingShot& s) { cur(s).displayMs = ms; },
               tr(L"Changed the display time of page ") + std::to_wstring(page() + 1));
    }
    void setFade(int ms) {
        if (ms < -1) return;
        change([&](stardraft::cmbw::EstablishingShot& s) { s.fadeMs = ms; }, tr(L"Changed the fade time"));
    }
    void removeShot() {
        Editor* ed = appState().ed.get();
        if (!ed) return;
        // (the script, and the pictures and fonts of its pages that the map holds)
        std::vector<std::string> names = {mapName(*ed, "rez\\est.txt")};
        for (const auto& p : shotOf(*ed).pages)
            for (const std::string& f : {p.background, p.font})
                if (!f.empty() && ed->archiveFile(f) && std::find(names.begin(), names.end(), mapName(*ed, f)) == names.end()) names.push_back(mapName(*ed, f));
        ed->removeArchiveFiles(names);
        page() = 0;
        setMessage(tr(L"Deleted the establishing shot"));
        invalidate();
    }
};
