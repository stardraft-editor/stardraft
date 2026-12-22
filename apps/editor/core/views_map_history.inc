// Edit > Map history (portable, core.inc; VIEW-89): the entries of the map's history (stardraft/map_history.h), the newest
// first, and a picture of the map after the chosen one. Restore makes the map that state again, Export snapshot writes it
// to a new map. The host (sdl_history.inc: sdlShowMapHistory) runs it and does both.

constexpr int kMapHistoryRestore = 1, kMapHistoryClose = 2, kMapHistoryExport = 3;

class MapHistoryView final : public draw::View {
public:
    static constexpr int kPad = 16, kListW = 372, kPictureW = 336, kTop = 24 + 12, kH = kTop + kPictureW;
    static constexpr int kNumberW = 44, kTimeW = 116;

    // `canRestore`: false in a shared session (its terrain is everyone's).
    MapHistoryView(Editor& ed, bool canRestore) : ed_(ed), canRestore_(canRestore) {
        keep_.setLabel(tr(L"Keep history"));
        keep_.setPlainLabel(true);
        keep_.onChange = [this](bool on) { setKeep(on); };
        add(keep_, {0, 0, 0, 0});
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect row, stardraft::kit::RowState s) { paintRow(c, i, row, s); };
        list_.label = [this](int i) { return rowName(i); };
        list_.onSelect = [this] { show(); };
        add(list_, {0, 0, 0, 0});
        fill();
    }

    void setDialog(stardraft::kit::Dialog* d) { dlg_ = d, sync(); }
    bool allows(int result) const {
        if (result == kMapHistoryRestore) return canRestore_ && has_ && size_t(chosen()) < count_;
        return result != kMapHistoryExport || has_;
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
        if (!n) return tr(L"Start of the history");
        return historyText(widen(h->entry(n).name).c_str(), h->entry(n).count);
    }
    // The entry's time: the hour of today's, the day too of an older one.
    static std::wstring timeText(int64_t at) {
        const std::time_t t = std::time_t(at), now = std::time(nullptr);
        const std::tm* lt = std::localtime(&now);
        if (!lt) return {};
        const int year = lt->tm_year, day = lt->tm_yday;
        lt = std::localtime(&t);
        if (!at || !lt) return {};
        wchar_t s[32] = L"";
        if (lt->tm_year == year && lt->tm_yday == day) std::swprintf(s, 32, L"%02d:%02d", lt->tm_hour, lt->tm_min);
        else std::swprintf(s, 32, L"%04d-%02d-%02d %02d:%02d", lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday, lt->tm_hour, lt->tm_min);
        return s;
    }

    void setKeep(bool on) {
        const MapHistory* h = ed_.history();
        // (on, with a history in the file that this version cannot read: the new one takes its place)
        if ((on ? !ed_.historyProblem().empty() : h && h->size()) &&
            !shellAskYesNo(tr(L"Delete the history of this map?"), tr(L"Map history"), tr(L"Delete"), tr(L"Cancel"))) {
            keep_.setOn(!on);
            return;
        }
        ed_.setKeepHistory(on);
        fill();
    }
    void fill() {
        const MapHistory* h = ed_.history();
        count_ = h ? h->size() : 0;
        keep_.setOn(h != nullptr);
        keep_.setEnabled(h || !ed_.isProtectedMap());
        list_.setEmptyHint(ed_.historyProblem().empty() ? std::wstring() : tr(widen(ed_.historyProblem())));
        list_.setCount(h ? int(count_) + 1 : 0);
        shownN_ = -1;
        if (h) list_.selectOnly(0);
        show();
    }
    void sync() {
        if (!dlg_) return;
        for (int r : {kMapHistoryRestore, kMapHistoryExport}) dlg_->setEnabledFor(r, allows(r));
    }
    // The picture of the chosen state.
    void show() {
        const int n = chosen();
        const MapHistory* h = ed_.history();
        if (n < 0 || !h) {
            has_ = false;
        } else if (n != shownN_) {
            HistoryState s;
            Chk chk;
            std::string error;
            // (down the list: on from the state that shows)
            has_ = h->stateAt(size_t(n), s, error, shownN_ > n ? &shown_ : nullptr, size_t(std::max(shownN_, 0))) && ed_.historyChk(s, chk);
            if (has_) {
                const stardraft::Image img = stardraft::preview::render(chk, colorsOf(stardraft::preview::readInfo(chk).era), scale(kPictureW));
                picture_.resize(img.width, img.height);
                picture_.opaque = true;
                std::memcpy(picture_.pixels(), img.rgba.data(), std::min(img.rgba.size(), size_t(img.width) * size_t(img.height) * 4));
                picture_.changed();
                shown_ = std::move(s), shownN_ = n;
            } else {
                shownN_ = -1;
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
        const int x = row.left + scale(kNumberW), t = row.right - scale(kTimeW);
        if (n) {
            c.text({row.left, row.top, x - scale(10), row.bottom}, std::to_wstring(n), th.dim, draw::kRight | draw::kMiddle);
            c.text({t, row.top, row.right - scale(10), row.bottom}, timeText(h->entry(n).time), th.dim, draw::kRight | draw::kMiddle);
        }
        c.text({x, row.top, n ? t : row.right, row.bottom}, rowName(i), s.selected ? th.accent : th.text, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        if (s.focused) c.frame(row, th.accent);
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, (list_.count() ? static_cast<draw::View&>(list_) : keep_).focus();
        c.fill({0, 0, width(), height()}, kBg);
        c.frame({0, scale(kTop) , scale(kListW), scale(kH)}, kBorder);
        const draw::Rect box{width() - scale(kPictureW), scale(kTop), width(), scale(kH)};
        c.fill(box, kPanel);
        c.frame(box, kBorder);
        if (!has_ || picture_.width() <= 0 || picture_.height() <= 0) return;
        const double k = std::min(double(box.width() - 2) / picture_.width(), double(box.height() - 2) / picture_.height());
        const int w = std::max(1, int(picture_.width() * k)), hh = std::max(1, int(picture_.height() * k));
        const int x = box.left + (box.width() - w) / 2, y = box.top + (box.height() - hh) / 2;
        c.bitmap(picture_, {0, 0, picture_.width(), picture_.height()}, {x, y, x + w, y + hh});
    }
    void resized() override {
        keep_.setFrame({0, 0, scale(kListW), scale(stardraft::kit::kFieldH)});
        list_.setFrame({1, scale(kTop) + 1, scale(kListW) - 1, scale(kH) - 1});
    }

    Editor& ed_;
    const bool canRestore_;
    stardraft::kit::Dialog* dlg_ = nullptr;
    size_t count_ = 0;
    bool has_ = false, focused_ = false;
    int shownN_ = -1;  // the state in shown_ and in the picture (-1: none)
    HistoryState shown_;
    draw::Bitmap picture_;
    std::map<uint16_t, std::vector<uint32_t>> colors_;  // the tiles' colors of each tileset that a state has
    stardraft::kit::CheckBox keep_;
    stardraft::kit::ListView list_;
};

// The dialog around the view: its buttons and its size.
inline draw::Point mapHistoryDialogSetup(stardraft::kit::Dialog& dlg, MapHistoryView& view) {
    using V = MapHistoryView;
    dlg.setContent(view);
    std::vector<stardraft::kit::DialogButton> buttons;
    buttons.push_back({tr(L"Export snapshot\x2026"), kMapHistoryExport, false, false, true, 0, true});
    buttons.push_back({tr(L"Restore"), kMapHistoryRestore, true, false, false, 0});
    buttons.push_back({tr(L"Close"), kMapHistoryClose, false, true, false, 0});
    dlg.setButtons(std::move(buttons));
    dlg.setAllow([&view](int r) { return view.allows(r); });
    dlg.setInsets({V::kPad, V::kPad, V::kPad, V::kPad, V::kPad, 8});
    view.setDialog(&dlg);
    return {scale(V::kListW + V::kPad + V::kPictureW + 2 * V::kPad), scale(V::kH + 3 * V::kPad + stardraft::kit::kButtonH)};
}
