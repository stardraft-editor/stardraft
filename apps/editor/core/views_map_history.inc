// Edit > Map history (portable, core.inc; VIEW-89): the entries of the map's history (stardraft/map_history.h), the newest
// first, and a picture of the map after the chosen one. Restore to this point makes the map that state again, Save as
// new map writes it to a new map that opens, a right click names it. The host (sdl_history.inc: sdlShowMapHistory) runs it and does the three.

// What the list and the timeline (core/views_timeline.inc) show of state n, the map after entry n: the entry's own name.
std::wstring historyStateName(const MapHistory& h, size_t n) {
    if (n > h.size()) return {};
    if (!n) return tr(L"Start of the history");
    return historyText(widen(h.entry(n).name).c_str(), h.entry(n).count);
}
// Its time: the hour of today's, the day too of an older one.
std::wstring historyTimeText(const MapHistory& h, size_t n) {
    const int64_t at = n && n <= h.size() ? h.entry(n).time : 0;
    const std::time_t t = std::time_t(at), now = std::time(nullptr);
    const std::tm* lt = std::localtime(&now);
    if (!at || !lt) return {};
    const int year = lt->tm_year, day = lt->tm_yday;
    lt = std::localtime(&t);
    if (!lt) return {};
    wchar_t s[32] = L"";
    if (lt->tm_year == year && lt->tm_yday == day) std::swprintf(s, 32, L"%02d:%02d", lt->tm_hour, lt->tm_min);
    else std::swprintf(s, 32, L"%04d-%02d-%02d %02d:%02d", lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday, lt->tm_hour, lt->tm_min);
    return s;
}
// The mark of a snapshot that has a name: a diamond around (x, y).
void paintSnapshotMark(draw::Canvas& c, float x, float y, float r, draw::Color color) {
    const draw::Canvas::PointF corners[] = {{x, y - r}, {x + r, y}, {x, y + r}, {x - r, y}};
    c.smoothPolygon(corners, 4, color);
}
// What a map with no history shows (the Map history window, the timeline): why it cannot keep one, else what Keep history does.
std::wstring historyNoneText(const Editor& ed) {
    if (ed.isProtectedMap()) return tr(L"The map is protected: it cannot keep a history");
    if (!ed.canKeepHistory()) return tr(L"Save the map as .scx or .scm to keep a history");
    if (!ed.historyProblem().empty()) return trMessage(ed.historyProblem());
    return tr(L"StarDraft can save each edit of the terrain and the objects in the map file, so that you can see and restore earlier versions");
}
// Keep history on or off for the map. False: the user keeps the history that would go.
bool setMapHistoryKept(Editor& ed, bool on) {
    const MapHistory* h = ed.history();
    // (on, with a history in the file that this version cannot read: the new one takes its place)
    if ((on ? !ed.historyProblem().empty() : h && h->size()) &&
        !shellAskYesNo(tr(L"Delete the history of this map?"), tr(L"Map history"), tr(L"Delete"), tr(L"Cancel")))
        return false;
    ed.setKeepHistory(on);
    return true;
}

constexpr int kMapHistoryRestore = 1, kMapHistoryClose = 2, kMapHistoryNewMap = 3;

class MapHistoryView final : public draw::View {
public:
    static constexpr int kPad = 16, kListW = 372, kPictureW = 336, kTop = 0, kH = kTop + kPictureW;
    static constexpr int kNumberW = 44, kTimeW = 116;

    // `canRestore`: false in a shared session (its terrain is everyone's). `walk`: the timeline's.
    MapHistoryView(Editor& ed, stardraft::HistoryWalk& walk, bool canRestore) : ed_(ed), walk_(walk), canRestore_(canRestore) {
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect row, stardraft::kit::RowState s) { paintRow(c, i, row, s); };
        list_.label = [this](int i) { return rowName(i); };
        list_.onSelect = [this] { show(); };
        list_.onContext = [this](int i, draw::Point pt) {
            if (i >= 0 && onMenu) onMenu(list_, pt, int(count_) - i);
        };
        keep_.onClick = [this] {
            if (setMapHistoryKept(ed_, true)) setMessage(tr(L"Map history on: the map file keeps the edits from now on")), fill(), resized(), list_.focus();
        };
        add(list_, {0, 0, 0, 0});
        add(keep_, {0, 0, 0, 0});
        fill();
    }
    ~MapHistoryView() override { endWay(); }

    std::function<void(draw::View&, draw::Point, int)> onMenu;  // a right click on a state
    std::function<void(int)> onName;                            // F2 on it

    void setDialog(stardraft::kit::Dialog* d) { dlg_ = d, sync(); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.repeat || e.mods || e.key != draw::Key::F2 || chosen() < 0 || !onName) return false;
        onName(chosen());
        return true;
    }
    bool allows(int result) const {
        if (result == kMapHistoryRestore) return canRestore_ && has_ && size_t(chosen()) < count_;
        return result != kMapHistoryNewMap || has_;
    }
    // The chosen state: the map after entry n (0: the start), -1 for none.
    int chosen() const { return list_.cursor() < 0 ? -1 : int(count_) - list_.cursor(); }
    void choose(int n) {
        if (n < 0 || n > int(count_) || !list_.count()) return;
        list_.selectOnly(int(count_) - n);
        list_.ensureVisible(int(count_) - n);
        show();
    }

private:
    std::wstring rowName(int i) const {
        const size_t n = count_ - size_t(i);
        const MapHistory* h = ed_.keepsHistory() ? ed_.history() : nullptr;
        if (!h || n > h->size()) return {};
        return h->label(n).empty() ? historyStateName(*h, n) : widen(h->label(n));
    }

    void fill() {
        const MapHistory* h = ed_.history();
        count_ = h ? h->size() : 0;
        list_.setCount(h ? int(count_) + 1 : 0);
        shownN_ = -1;
        list_.setVisible(h != nullptr), keep_.setVisible(!h && canRestore_ && ed_.canKeepHistory());
        if (h) list_.selectOnly(0);
        show();
    }
    void sync() {
        if (!dlg_) return;
        for (int r : {kMapHistoryRestore, kMapHistoryNewMap}) dlg_->setEnabledFor(r, allows(r));
    }
    void endWay() {
        if (timer_) timerHost_->cancelTimer(std::exchange(timer_, 0));
    }
    // The picture of the chosen state. The first way back over a long history takes a while: the pictures of the places that
    // it comes to show, and the two buttons for it wait.
    void show() {
        const int n = chosen();
        const MapHistory* h = ed_.history();
        endWay();
        if (n < 0 || !h) {
            has_ = false, picture_.resize(0, 0);
        } else if (n != shownN_) {
            const size_t to = host() ? walk_.quick(*h, size_t(n)) : size_t(n);
            Chk chk;
            std::string error;
            const HistoryState* s = walk_.at(*h, to, error);
            const bool ok = s && ed_.historyChk(*s, chk);
            has_ = ok && to == size_t(n), shownN_ = has_ ? n : -1;
            if (ok) {
                const stardraft::Image img = stardraft::preview::render(chk, colorsOf(stardraft::preview::readInfo(chk).era), scale(kPictureW));
                picture_.resize(img.width, img.height);
                picture_.opaque = true;
                std::memcpy(picture_.pixels(), img.rgba.data(), std::min(img.rgba.size(), size_t(img.width) * size_t(img.height) * 4));
                picture_.changed();
            } else {
                picture_.resize(0, 0);
            }
            if (ok && !has_) {
                timerHost_ = host();
                timer_ = timerHost_->timer(1, [this] { timer_ = 0, show(); });
            }
        }
        sync();
        invalidate();
    }
    const std::vector<uint32_t>* colorsOf(uint16_t era) {
        const auto it = colors_.find(era);
        if (it != colors_.end()) return it->second.empty() ? nullptr : &it->second;
        std::vector<uint32_t>& c = colors_[era];
        if (era == (ed_.era() & 7)) {
            c = stardraft::preview::tileColors(ed_.tileset());
        } else {
            Tileset ts;
            std::string error;
            if (ts.load(ed_.gameData(), era, error)) c = stardraft::preview::tileColors(ts);
        }
        return c.empty() ? nullptr : &c;
    }

    void paintRow(draw::Canvas& c, int i, draw::Rect row, stardraft::kit::RowState s) {
        const auto& th = stardraft::kit::theme();
        if (s.selected) c.fill(row, th.sel), c.fill({row.left, row.top, row.left + scale(2), row.bottom}, th.accent);
        else if (s.hot) c.fill(row, th.rowHot);
        const size_t n = count_ - size_t(i);
        const MapHistory* h = ed_.history();
        if (!h || n > h->size()) return;
        int x = row.left + scale(kNumberW);
        const int right = n ? row.right - scale(kTimeW) : row.right;
        if (n) {
            c.text({row.left, row.top, x - scale(10), row.bottom}, std::to_wstring(n), th.dim, draw::kRight | draw::kMiddle);
            c.text({right, row.top, row.right - scale(10), row.bottom}, historyTimeText(*h, n), th.dim, draw::kRight | draw::kMiddle);
        }
        const bool named = !h->label(n).empty();
        if (named) {  // (the snapshot's name, then the entry's own)
            paintSnapshotMark(c, float(x + scale(4)), float(row.top + row.bottom) / 2, float(scale(5)), th.accent);
            x += scale(16);
        }
        const std::wstring name = rowName(i);
        c.text({x, row.top, right, row.bottom}, name, s.selected ? th.accent : th.text, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        x += named ? c.measure(name) + scale(10) : 0;
        if (named && x < right) c.text({x, row.top, right, row.bottom}, historyStateName(*h, n), th.dim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        if (s.focused) c.frame(row, th.accent);
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, keep_.visible() ? keep_.focus() : list_.focus();
        c.fill({0, 0, width(), height()}, kBg);
        c.frame({0, scale(kTop) , scale(kListW), scale(kH)}, kBorder);
        const draw::Rect box{width() - scale(kPictureW), scale(kTop), width(), scale(kH)};
        c.fill(box, kPanel);
        c.frame(box, kBorder);
        if (!ed_.keepsHistory()) {  // (what it is, and the button that begins it)
            if (const int w = keep_.preferredWidth(c); w != keepW_) keepW_ = w, resized();
            const int pad = scale(24), mid = scale(kTop + kH / 2);
            c.text({pad, mid - scale(84), scale(kListW) - pad, mid - scale(60)}, tr(L"This map keeps no history"), kText, draw::kCenter | draw::kMiddle | draw::kEllipsis);
            c.text({pad, mid - scale(56), scale(kListW) - pad, mid + scale(24)}, historyNoneText(ed_), kDim, draw::kCenter | draw::kWrap);
        }
        if (picture_.width() <= 0 || picture_.height() <= 0) return;
        const double k = std::min(double(box.width() - 2) / picture_.width(), double(box.height() - 2) / picture_.height());
        const int w = std::max(1, int(picture_.width() * k)), hh = std::max(1, int(picture_.height() * k));
        const int x = box.left + (box.width() - w) / 2, y = box.top + (box.height() - hh) / 2;
        c.bitmap(picture_, {0, 0, picture_.width(), picture_.height()}, {x, y, x + w, y + hh});
    }
    void resized() override {
        list_.setFrame({1, scale(kTop) + 1, scale(kListW) - 1, scale(kH) - 1});
        const int x = (scale(kListW) - keepW_) / 2, y = scale(kTop + kH / 2 + 32);
        keep_.setFrame({x, y, x + keepW_, y + scale(28)});
    }

    Editor& ed_;
    stardraft::HistoryWalk& walk_;
    const bool canRestore_;
    stardraft::kit::Dialog* dlg_ = nullptr;
    size_t count_ = 0;
    bool has_ = false, focused_ = false;
    int shownN_ = -1;  // the state in the picture (-1: none, or one on the way to it)
    draw::Host* timerHost_ = nullptr;
    int timer_ = 0;  // the next part of that way
    draw::Bitmap picture_;
    std::map<uint16_t, std::vector<uint32_t>> colors_;  // the tiles' colors of each tileset that a state has
    stardraft::kit::ListView list_;
    stardraft::kit::Button keep_{tr(L"Keep history"), stardraft::kit::Tone::Primary, {}};
    int keepW_ = 0;
};

// The dialog around the view: its buttons and its size.
inline draw::Point mapHistoryDialogSetup(stardraft::kit::Dialog& dlg, MapHistoryView& view) {
    using V = MapHistoryView;
    dlg.setContent(view);
    std::vector<stardraft::kit::DialogButton> buttons;
    buttons.push_back({tr(L"Save as new map\x2026"), kMapHistoryNewMap, false, false, true, 0});
    buttons.push_back({tr(L"Restore to this point"), kMapHistoryRestore, true, false, false, 0});
    buttons.push_back({tr(L"Close"), kMapHistoryClose, false, true, false, 0});
    dlg.setButtons(std::move(buttons));
    dlg.setAllow([&view](int r) { return view.allows(r); });
    dlg.setInsets({V::kPad, V::kPad, V::kPad, V::kPad, V::kPad, 8});
    view.setDialog(&dlg);
    return {scale(V::kListW + V::kPad + V::kPictureW + 2 * V::kPad), scale(V::kH + 3 * V::kPad + stardraft::kit::kButtonH)};
}
