// The Campaign window's pictures (portable, core.inc): the flow chart of the maps (CampaignChart), with a card and a small
// picture for each map and lines with the values that take them, and the table of the scenario outcomes against the maps
// (CampaignTable). Both show what the window gives them and tell it what the user does; they know no campaign.

// The small picture of a map file (sdl_recent_previews.inc: made on a thread; null until it is there).
draw::Bitmap* shellMapPicture(const std::filesystem::path& path);

// A small text in a rounded box, as a badge. Returns its right edge.
enum class CampaignTone { Neutral, Accent, Good, Warn, Bad };
inline int campaignPill(draw::Canvas& c, int x, int y, int maxW, const std::wstring& text, CampaignTone tone, double zoom = 1,
                        const draw::FontDesc& font = kitpaint::smallFontDesc()) {
    const draw::Font of = c.setFont(c.font(font));
    const int pad = int(scale(6) * zoom), h = std::max(scale(15), int(scale(18) * zoom)), w = std::min(maxW, c.measure(text) + 2 * pad);
    const draw::Color line = tone == CampaignTone::Accent ? kAccentLine : tone == CampaignTone::Good ? kGoodLine : tone == CampaignTone::Neutral ? kBorder : tone == CampaignTone::Warn ? kWarn : kBad;
    const draw::Color fill = tone == CampaignTone::Accent ? kSel : tone == CampaignTone::Good ? kGoodFill : kBg;
    const draw::Color col = tone == CampaignTone::Accent ? kAccent : tone == CampaignTone::Good ? kGood : tone == CampaignTone::Neutral ? kDim : tone == CampaignTone::Warn ? kWarn : kBad;
    kitpaint::drawBox(c, {x, y, x + w, y + h}, fill, line, 9);
    c.text({x + pad, y, x + w - pad, y + h}, text, col, draw::kMiddle | draw::kEllipsis);
    c.setFont(of);
    return x + w;
}

class CampaignChart final : public draw::View {
public:
    struct Card {
        std::wstring name, note, tip;                              // the name, the line under it, the tooltip
        std::filesystem::path file;                                // its picture's map file
        std::vector<std::pair<std::wstring, CampaignTone>> pills;  // what it sets, its values, its problems
        bool missing = false;                                      // the file does not open
        bool plus = true;                                          // it has the + for the next map
    };
    struct Link {
        int from = 0, to = 0;
        std::wstring label, tip;
    };
    std::function<void()> onSelect;
    std::function<void(int)> onOpen, onNext;                // a double click on card i; its +
    std::function<void(int, int)> onLink;                   // the + of a card dragged onto another card
    std::function<void(int, draw::Point)> onMenu;           // a right click on card i
    std::function<void()> onRemove;                         // Delete
    std::function<void(int)> onStep;                        // Alt+Left and Alt+Right: the card one place earlier or later
    // Where a dragged card can go: onto a line, before or after a card, onto a card (its settings), or out (dropOut: over the
    // owner's place for it).
    struct Drop {
        enum Kind { None, Line, Before, After, Onto, Out } kind = None;
        int at = -1;  // the line, or the card
        bool operator==(const Drop&) const = default;
    };
    std::function<bool(draw::Point)> dropOut;
    std::function<std::pair<bool, std::wstring>(int, Drop)> dropText;  // what the drop of card i does (false: why it cannot); empty: nothing
    std::function<void(int, Drop)> onDrop;
    std::function<void()> onDrag;  // a card's drag starts, changes its place or ends
    bool movable = true;
    std::wstring emptyHint;

    void set(std::vector<Card> cards, std::vector<Link> links) {
        cards_ = std::move(cards), links_ = std::move(links);
        if (card_ >= int(cards_.size())) card_ = int(cards_.size()) - 1;
        if (link_ >= int(links_.size())) link_ = -1;
        arrange();
        invalidate();
    }
    int card() const { return card_; }
    int link() const { return link_; }
    int dragged() const { return moving_ ? moveFrom_ : -1; }  // the card that the mouse moves
    Drop drop() const { return drop_; }
    void select(int card, int link = -1) {
        card_ = card, link_ = link;
        invalidate();
    }
    // The whole chart fits a view of this size when its text stays readable; else it is smaller only down to that. A zoom of
    // the user's (Ctrl and the wheel) stays.
    void fit(int w, int h) {
        if (zoomed_) return;
        const double was = std::exchange(zoom_, 1.0);
        arrange();
        if (contentW_ > w || contentH_ > h) zoom_ = std::clamp(std::min(double(w) / std::max(1, contentW_), double(h) / std::max(1, contentH_)), kLeast, 1.0);
        if (zoom_ != 1.0) arrange();
        if (zoom_ != was) invalidate();
    }
    std::function<void()> onZoom;  // the size of the chart changed (Ctrl and the wheel)
    // The size of the whole chart, and where a card is (to scroll to it).
    draw::Point contentSize() const { return {contentW_, contentH_}; }
    draw::Rect cardRect(int i) const {
        if (i < 0 || i >= int(place_.size())) return {};
        const draw::Point o = offset(), p = place_[size_t(i)];
        return {o.x + p.x, o.y + p.y, o.x + p.x + px(kW), o.y + p.y + px(kH)};
    }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        if (cards_.empty()) return c.text({0, 0, width(), height()}, emptyHint, kDim, draw::kMiddle | draw::kCenter);
        for (int i = 0; i < int(links_.size()); ++i)
            if (i != link_) paintLink(c, i);
        if (link_ >= 0) paintLink(c, link_);
        for (int i = 0; i < int(cards_.size()); ++i) paintCard(c, i);
        for (int i = 0; i < int(links_.size()); ++i) paintLabel(c, i);
        if (dragFrom_ >= 0 && dragging_) {
            const draw::Rect p = plusRect(dragFrom_);
            c.smoothLine({float(p.left + p.right) / 2, float(p.top + p.bottom) / 2}, {float(mouse_.x), float(mouse_.y)}, kAccentBright, float(px(2)));
        }
        if (dragged() >= 0) paintDrag(c);
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        switch (e.kind) {
            case draw::MouseKind::Move: {
                if (dragFrom_ >= 0) {
                    dragging_ |= movedFar(e.pt);
                    invalidate();
                    return true;
                }
                if (moveFrom_ >= 0) {
                    if (!moving_ && !movedFar(e.pt)) return true;
                    const Drop at = dropAt(e.pt);
                    const bool changed = !moving_ || !(at == drop_);
                    moving_ = true, drop_ = at;
                    text_ = dropText && at.kind != Drop::None ? dropText(moveFrom_, at) : std::pair<bool, std::wstring>{};
                    if (text_.second.empty()) drop_ = {};
                    invalidate();
                    if (changed && onDrag) onDrag();
                    return true;
                }
                const int card = cardAt(e.pt), plus = plusAt(e.pt), link = card < 0 && plus < 0 ? linkAt(e.pt) : -1;
                if (card != hot_ || plus != hotPlus_ || link != hotLink_) hot_ = card, hotPlus_ = plus, hotLink_ = link, invalidate();
                return true;
            }
            case draw::MouseKind::Leave:
                hot_ = hotPlus_ = hotLink_ = -1, invalidate();
                return true;
            case draw::MouseKind::Down:
            case draw::MouseKind::DoubleClick: {
                focus();
                if (const int p = plusAt(e.pt); p >= 0 && e.button == 0) {
                    dragFrom_ = p, dragging_ = false, pressed_ = e.pt;
                    if (host()) host()->capture(*this, true);
                    return true;
                }
                const int i = cardAt(e.pt);
                pick(i, i < 0 ? linkAt(e.pt) : -1);
                if (i >= 0 && e.button == 1 && onMenu) onMenu(i, e.pt);
                else if (i >= 0 && e.button == 0 && e.kind == draw::MouseKind::DoubleClick && onOpen) onOpen(i);
                else if (i >= 0 && e.button == 0 && movable) {
                    moveFrom_ = i, moving_ = false, pressed_ = e.pt;
                    if (host()) host()->capture(*this, true);
                }
                return true;
            }
            case draw::MouseKind::Up: {
                if (moveFrom_ >= 0) {
                    const int card = moveFrom_;
                    const Drop at = moving_ && text_.first ? drop_ : Drop{};
                    endDrag();
                    if (host()) host()->capture(*this, false);
                    if (at.kind != Drop::None && onDrop) onDrop(card, at);
                    return true;
                }
                if (dragFrom_ < 0) return false;
                const int from = dragFrom_, to = cardAt(e.pt);
                const bool moved = dragging_;
                endDrag();
                if (host()) host()->capture(*this, false);
                if (!moved && onNext) onNext(from);
                else if (moved && to >= 0 && onLink) onLink(from, to);
                return true;
            }
            case draw::MouseKind::Wheel:
            case draw::MouseKind::Pinch: {
                if (e.kind == draw::MouseKind::Wheel && !(e.mods & draw::kCtrl)) return false;
                const double z = std::clamp(zoom_ * (e.kind == draw::MouseKind::Pinch ? double(e.pinch) : std::pow(1.1, double(e.wheel))), 0.4, 1.6);
                if (z == zoom_) return true;
                zoom_ = z, zoomed_ = true;
                arrange(), invalidate();
                if (onZoom) onZoom();
                return true;
            }
            default: return false;
        }
    }
    void captureLost() override { endDrag(); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || cards_.empty()) return false;
        if (e.key == draw::Key::Escape && (moveFrom_ >= 0 || dragFrom_ >= 0)) {
            endDrag();
            if (host()) host()->capture(*this, false);
            return true;
        }
        if (e.key == draw::Key::Delete && (link_ >= 0 || card_ >= 0) && onRemove) return onRemove(), true;
        if ((e.mods & draw::kAlt) && (e.key == draw::Key::Left || e.key == draw::Key::Right) && card_ >= 0 && movable && onStep) return onStep(e.key == draw::Key::Left ? -1 : 1), true;
        if (e.key == draw::Key::Enter && card_ >= 0 && onOpen) return onOpen(card_), true;
        if (e.key == draw::Key::Insert && card_ >= 0 && cards_[size_t(card_)].plus && onNext) return onNext(card_), true;
        int dx = 0, dy = 0;
        if (e.key == draw::Key::Left) dx = -1;
        else if (e.key == draw::Key::Right) dx = 1;
        else if (e.key == draw::Key::Up) dy = -1;
        else if (e.key == draw::Key::Down) dy = 1;
        else return false;
        // The nearest card in that direction.
        const draw::Rect r = cardRect(std::max(0, card_));
        int best = -1;
        long bestD = 0;
        for (int i = 0; i < int(cards_.size()); ++i) {
            const draw::Rect q = cardRect(i);
            const long ax = q.left - r.left, ay = q.top - r.top;
            if (dx ? ax * dx <= 0 : ay * dy <= 0 || std::abs(ax) > px(kW)) continue;
            const long d = dx ? std::abs(ax) * 2 + std::abs(ay) : std::abs(ay) * 2 + std::abs(ax);
            if (best < 0 || d < bestD) best = i, bestD = d;
        }
        if (best >= 0) pick(best, -1);
        return true;
    }
    bool focusable() const override { return true; }
    draw::Cursor cursor(draw::Point p) override { return dragged() >= 0 ? draw::Cursor::SizeAll : plusAt(p) >= 0 || cardAt(p) >= 0 || linkAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        if (dragged() >= 0) return {};
        if (plusAt(p) >= 0) return tr(L"Add the next map. Drag it to a map to go there.");
        if (const int i = cardAt(p); i >= 0) return cards_[size_t(i)].tip;
        if (const int i = linkAt(p); i >= 0) return links_[size_t(i)].tip;
        return {};
    }
    // Two presses are a double click only on one card.
    bool sameItem(draw::Point a, draw::Point b) const override { return cardAt(a) == cardAt(b); }
    void resized() override { route(); }

private:
    friend class CampaignView;
    static constexpr int kW = 172, kPic = 116, kH = 194, kGapX = 116, kGapY = 20, kPad = 16;  // (px at 100 %)

    static constexpr double kLeast = 0.62;
    int px(int v) const { return scale(int(std::lround(v * zoom_ * 16))) / 16; }
    draw::FontDesc nameFont() const {  // (the UI font with the zoom, not smaller than the small font)
        draw::FontDesc d;
        const int h = std::abs(shellUiFontLfHeight());
        d.px = -std::max(h * 5 / 6, int(std::lround(h * zoom_)));
        return d;
    }
    static draw::FontDesc smallFont() { return kitpaint::smallFontDesc(); }

    void pick(int card, int link) {
        if (card == card_ && link == link_) return;
        card_ = card, link_ = link;
        invalidate();
        if (onSelect) onSelect();
    }
    void endDrag() {
        const bool moved = moving_;
        dragFrom_ = moveFrom_ = -1, dragging_ = moving_ = false, drop_ = {}, text_ = {};
        invalidate();
        if (moved && onDrag) onDrag();
    }
    bool movedFar(draw::Point p) const { return std::abs(p.x - pressed_.x) + std::abs(p.y - pressed_.y) > scale(4); }
    Drop dropAt(draw::Point p) const {
        if (dropOut && dropOut(p)) return {Drop::Out, -1};
        const auto side = [&](int i) {
            const draw::Rect r = cardRect(i);
            return Drop{p.x < (r.left + r.right) / 2 ? Drop::Before : Drop::After, i};
        };
        if (const int i = cardAt(p); i >= 0) {
            const draw::Rect r = cardRect(i);
            const bool middle = p.x > r.left + r.width() / 4 && p.x < r.right - r.width() / 4;
            return i == moveFrom_ ? Drop{} : middle ? Drop{Drop::Onto, i} : side(i);
        }
        if (const int l = linkAt(p, px(34)); l >= 0) return links_[size_t(l)].from == moveFrom_ || links_[size_t(l)].to == moveFrom_ ? Drop{} : Drop{Drop::Line, l};
        // (the space beside a card)
        for (int i = 0; i < int(cards_.size()); ++i) {
            const draw::Rect r = cardRect(i);
            if (i != moveFrom_ && p.y > r.top && p.y < r.bottom && p.x > r.left - px(kGapX) && p.x < r.right + px(kGapX)) return side(i);
        }
        return {};
    }
    // The dragged card's picture at the mouse, where it goes, and what the drop does.
    void paintDrag(draw::Canvas& c) {
        const draw::Color col = text_.first ? kAccentBright : kWarn;
        if (drop_.kind == Drop::Before || drop_.kind == Drop::After) {
            const draw::Rect r = cardRect(drop_.at);
            const int x = drop_.kind == Drop::Before ? r.left - px(10) : r.right + px(10), w = std::max(2, px(3));
            c.fill({x - w / 2, r.top, x - w / 2 + w, r.bottom}, col);
        }
        const int w = px(96), h = px(72), x = mouse_.x + scale(12), y = mouse_.y + scale(12);
        const Card& d = cards_[size_t(moveFrom_)];
        kitpaint::drawBox(c, {x, y, x + w, y + h}, kCtl, col, 6);
        paintPicture(c, d, {x + px(4), y + px(4), x + w - px(4), y + h - px(4)});
        if (text_.second.empty()) return;
        const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
        const int tw = c.measure(text_.second) + scale(16);
        c.setFont(of);
        const int tx = std::max(scale(4), std::min(x, width() - tw - scale(4)));
        campaignPill(c, tx, y + h + scale(4), tw, text_.second, text_.first ? CampaignTone::Accent : CampaignTone::Warn);
    }
    static void paintPicture(draw::Canvas& c, const Card& d, draw::Rect pic) {
        draw::Bitmap* image = d.missing ? nullptr : shellMapPicture(d.file);
        if (image && image->width() > 0 && image->height() > 0) {
            const double fit = std::min(double(pic.width()) / image->width(), double(pic.height()) / image->height());
            const int w = std::max(1, int(image->width() * fit)), h = std::max(1, int(image->height() * fit));
            const int x = pic.left + (pic.width() - w) / 2, y = pic.top + (pic.height() - h) / 2;
            c.bitmap(*image, {0, 0, image->width(), image->height()}, {x, y, x + w, y + h}, true);
        } else {
            const int s = std::min(scale(32), pic.height()), x = (pic.left + pic.right - s) / 2, y = (pic.top + pic.bottom - s) / 2;
            c.icon({x, y, x + s, y + s}, int(UiIcon::Map), d.missing ? kBad : kFaint, s);
        }
    }
    // The chart is in the middle of a larger view.
    draw::Point offset() const { return {std::max(0, (width() - contentW_) / 2), std::max(0, (height() - contentH_) / 2)}; }
    draw::Rect plusRect(int i) const {
        const draw::Rect r = cardRect(i);
        const int s = px(26), x = r.right - s / 2, y = r.bottom - px(44);
        return {x, y, x + s, y + s};
    }
    int plusAt(draw::Point p) const {
        for (int i = 0; i < int(cards_.size()); ++i)
            if (cards_[size_t(i)].plus && plusRect(i).contains(p)) return i;
        return -1;
    }
    int cardAt(draw::Point p) const {
        for (int i = 0; i < int(cards_.size()); ++i)
            if (cardRect(i).contains(p)) return i;
        return -1;
    }
    int linkAt(draw::Point p, int within = 0) const {
        int best = -1;
        float least = float(within ? within : px(6));
        for (int i = 0; i < int(paths_.size()); ++i) {
            if (labels_[size_t(i)].contains(p)) return i;
            const auto& line = paths_[size_t(i)];
            for (size_t k = 1; k < line.size(); ++k) {
                const float ax = line[k - 1].x, ay = line[k - 1].y, bx = line[k].x - ax, by = line[k].y - ay;
                const float len = bx * bx + by * by, t = len > 0 ? std::clamp(((float(p.x) - ax) * bx + (float(p.y) - ay) * by) / len, 0.0f, 1.0f) : 0.0f;
                if (const float dist = std::hypot(float(p.x) - ax - t * bx, float(p.y) - ay - t * by); dist < least) best = i, least = dist;
            }
        }
        return best;
    }

    // The place of each card: a column for each step from the first map, so that a line always goes to the right (a way
    // back to a map before has no line: its card has a pill). A line over a column takes a place in it, between the cards.
    void arrange() {
        const int n = int(cards_.size());
        std::vector<int> column(size_t(n), 0);
        for (int i = 1; i < n; ++i) {
            int at = -1;
            for (const Link& l : links_)
                if (l.to == i && l.from < i) at = std::max(at, column[size_t(l.from)] + 1);
            column[size_t(i)] = at >= 0 ? at : column[size_t(i - 1)] + 1;  // (no map goes to it: after the map before it)
        }
        struct Slot {
            int card = -1, link = -1;
            double want = 0;
            int y = 0;
        };
        std::vector<std::vector<Slot>> columns(n ? size_t(*std::max_element(column.begin(), column.end()) + 1) : 0);
        for (int i = 0; i < n; ++i) columns[size_t(column[size_t(i)])].push_back({i, -1});
        for (int l = 0; l < int(links_.size()); ++l)
            for (int k = column[size_t(links_[size_t(l)].from)] + 1; k < column[size_t(links_[size_t(l)].to)]; ++k) columns[size_t(k)].push_back({-1, l});
        const int cardH = px(kH), gap = px(kGapY), lane = px(22);
        // From the left: each slot goes near the slots that lead to it.
        const auto placeOf = [&](size_t k, int card, int link) -> const Slot* {
            for (const Slot& s : columns[k])
                if ((card >= 0 && s.card == card) || (link >= 0 && s.link == link)) return &s;
            return nullptr;
        };
        const auto middle = [&](const Slot& s) { return s.y + (s.card >= 0 ? cardH : lane) / 2; };
        contentH_ = 0;
        std::vector<int> heights;
        for (size_t k = 0; k < columns.size(); ++k) {
            auto& col = columns[k];
            for (size_t i = 0; i < col.size(); ++i) {
                Slot& s = col[i];
                double sum = 0;
                int count = 0;
                const auto from = [&](int link) {
                    const Link& l = links_[size_t(link)];
                    if (!k) return;
                    const Slot* p = placeOf(k - 1, column[size_t(l.from)] == int(k) - 1 ? l.from : -1, column[size_t(l.from)] == int(k) - 1 ? -1 : link);
                    if (p) sum += middle(*p), ++count;
                };
                if (s.link >= 0) from(s.link);
                else
                    for (int l = 0; l < int(links_.size()); ++l)
                        if (links_[size_t(l)].to == s.card && column[size_t(links_[size_t(l)].from)] < int(k)) from(l);
                s.want = count ? sum / count : 0;
            }
            std::stable_sort(col.begin(), col.end(), [](const Slot& a, const Slot& b) { return a.want < b.want; });
            int y = 0;
            double shift = 0;
            for (Slot& s : col) s.y = y, y += (s.card >= 0 ? cardH : lane) + gap;
            // (the column as a whole in the middle of what leads to it)
            for (const Slot& s : col) shift += s.want - middle(s);
            const int move = k && !col.empty() ? int(shift / double(col.size())) : 0;
            for (Slot& s : col) s.y += move;
        }
        int top = 0, bottom = 0;
        bool first = true;
        for (const auto& col : columns)
            for (const Slot& s : col) {
                const int b = s.y + (s.card >= 0 ? cardH : lane);
                top = first ? s.y : std::min(top, s.y), bottom = first ? b : std::max(bottom, b), first = false;
            }
        const int pad = px(kPad), step = px(kW + kGapX);
        place_.assign(size_t(n), {});
        lanes_.assign(links_.size(), {});
        for (size_t k = 0; k < columns.size(); ++k)
            for (const Slot& s : columns[k]) {
                const int x = pad + int(k) * step, y = pad + s.y - top;
                if (s.card >= 0) place_[size_t(s.card)] = {x, y};
                else lanes_[size_t(s.link)].push_back({x, y + lane / 2});
            }
        contentW_ = n ? 2 * pad + int(columns.size()) * step - px(kGapX) + px(20) : 0;
        contentH_ = n ? 2 * pad + bottom - top : 0;
        route();
    }
    // The lines: from the right side of a card to the left side of the next, in the order of their ends.
    void route() {
        paths_.assign(links_.size(), {});
        labels_.assign(links_.size(), {});
        const draw::Point o = offset();
        for (int i = 0; i < int(links_.size()); ++i) {
            const Link& l = links_[size_t(i)];
            const draw::Rect a = cardRect(l.from), b = cardRect(l.to);
            if (b.left <= a.left) continue;  // (a way back)
            const auto port = [&](bool out) {  // (where on the side: the lines of one side keep apart)
                int before = 0, count = 0;
                const auto endOf = [&](int j) { return cardRect(out ? links_[size_t(j)].to : links_[size_t(j)].from).top; };
                for (int j = 0; j < int(links_.size()); ++j) {
                    const Link& m = links_[size_t(j)];
                    if ((out ? m.from != l.from : m.to != l.to) || cardRect(m.to).left <= cardRect(m.from).left) continue;
                    ++count;
                    if (endOf(j) < endOf(i) || (endOf(j) == endOf(i) && j < i)) ++before;
                }
                const int step = std::min(px(22), px(kPic - 16) / std::max(1, count));
                return px(kPic / 2 + 8) + (2 * before - (count - 1)) * step / 2;
            };
            std::vector<draw::Canvas::PointF> pts{{float(a.right), float(a.top + port(true))}};
            for (const draw::Point& lane : lanes_[size_t(i)]) {
                pts.push_back({float(o.x + lane.x), float(o.y + lane.y)});
                pts.push_back({float(o.x + lane.x + px(kW)), float(o.y + lane.y)});
            }
            pts.push_back({float(b.left - px(2)), float(b.top + port(false))});
            auto& path = paths_[size_t(i)];
            for (size_t k = 1; k < pts.size(); ++k) {
                const auto p = pts[k - 1], q = pts[k];
                if (k % 2 == 0) {  // (through a column: straight)
                    path.push_back(q);
                    continue;
                }
                const float mid = (p.x + q.x) / 2;
                constexpr int kSteps = 20;
                for (int s = k == 1 ? 0 : 1; s <= kSteps; ++s) {
                    const float t = float(s) / kSteps, u = 1 - t;
                    path.push_back({u * u * u * p.x + 3 * u * u * t * mid + 3 * u * t * t * mid + t * t * t * q.x,
                                    u * u * u * p.y + 3 * u * u * t * p.y + 3 * u * t * t * q.y + t * t * t * q.y});
                }
            }
        }
    }
    draw::Color linkColor(int i) const { return i == link_ || (drop_.kind == Drop::Line && drop_.at == i) ? kAccentBright : i == hotLink_ ? kText : card_ >= 0 && (links_[size_t(i)].from == card_ || links_[size_t(i)].to == card_) ? kAccent : kBorderStrong; }
    void paintLink(draw::Canvas& c, int i) {
        const auto& p = paths_[size_t(i)];
        if (p.size() < 2) return;
        const draw::Color col = linkColor(i);
        const float w = float(px(i == link_ || (drop_.kind == Drop::Line && drop_.at == i) ? 3 : 2));
        for (size_t k = 1; k < p.size(); ++k) c.smoothLine(p[k - 1], p[k], col, w);
        const auto e = p.back();
        const float s = float(px(7));
        const draw::Canvas::PointF tip[3] = {{e.x + 1, e.y}, {e.x - s * 1.3f, e.y - s * 0.8f}, {e.x - s * 1.3f, e.y + s * 0.8f}};
        c.smoothPolygon(tip, 3, col);
    }
    void paintLabel(draw::Canvas& c, int i) {
        const auto& p = paths_[size_t(i)];
        const std::wstring& text = links_[size_t(i)].label;
        if (p.size() < 2 || text.empty()) return;
        const draw::Font of = c.setFont(c.font(smallFont()));
        const int w = std::min(px(kGapX - 24), c.measure(text) + px(14)), h = std::max(scale(15), px(18));
        // (at the last bend, where the lines of one card are apart)
        const auto at = p[p.size() - 9];
        const draw::Rect r{int(at.x) - w / 2, int(at.y) - h / 2, int(at.x) - w / 2 + w, int(at.y) - h / 2 + h};
        labels_[size_t(i)] = r;
        kitpaint::drawBox(c, r, kBg, linkColor(i), 9);
        c.text({r.left + px(6), r.top, r.right - px(6), r.bottom}, text, i == link_ ? kAccentBright : kText, draw::kMiddle | draw::kCenter | draw::kEllipsis);
        c.setFont(of);
    }
    void paintCard(draw::Canvas& c, int i) {
        const Card& d = cards_[size_t(i)];
        const draw::Rect r = cardRect(i);
        const bool on = i == card_, over = i == hot_, target = (dragging_ && dragFrom_ >= 0 && r.contains(mouse_)) || (drop_.kind == Drop::Onto && drop_.at == i);
        kitpaint::drawBox(c, r, on ? kSel : over ? kCtlHot : kCtl, target ? kAccentBright : on ? kAccent : d.missing ? kBad : over ? kBorderHot : kBorder, 6);
        const int pad = px(8);
        const draw::Rect pic{r.left + pad, r.top + pad, r.right - pad, r.top + px(kPic)};
        c.fill(pic, kBg);
        paintPicture(c, d, pic);
        int y = r.top + px(kPic + 4);
        const draw::Font named = c.setFont(c.font(nameFont()));
        c.text({r.left + pad, y, r.right - pad, y + px(20)}, d.name, on ? kAccentBright : kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(named);
        y += px(20);
        const draw::Font of = c.setFont(c.font(smallFont()));
        c.text({r.left + pad, y, r.right - pad - px(8), y + px(18)}, d.note, d.missing ? kBad : kDim, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        y += px(24);
        int x = r.left + pad;
        const int right = r.right - px(18);
        for (size_t k = 0; k < d.pills.size() && right - x > px(28); ++k) x = campaignPill(c, x, y, right - x, d.pills[k].first, d.pills[k].second, zoom_, smallFont()) + px(4);
        if (!d.plus) return;
        const draw::Rect p = plusRect(i);
        const bool hot = i == hotPlus_ || i == dragFrom_;
        c.roundBox(p, hot ? kSelHot : kCtl, hot ? kAccentBright : on || over ? kAccent : kBorderStrong, float(p.width()) / 2);
        const int s = px(16);
        c.icon({p.left + (p.width() - s) / 2, p.top + (p.height() - s) / 2, p.left + (p.width() + s) / 2, p.top + (p.height() + s) / 2}, int(UiIcon::Add),
               hot ? kAccentBright : on || over ? kAccent : kDim, s);
    }

    std::vector<Card> cards_;
    std::vector<Link> links_;
    std::vector<draw::Point> place_;               // each card's top left corner in the chart
    std::vector<std::vector<draw::Point>> lanes_;  // each link's places in the columns that it goes over
    std::vector<std::vector<draw::Canvas::PointF>> paths_;
    std::vector<draw::Rect> labels_;
    int contentW_ = 0, contentH_ = 0;
    double zoom_ = 1;
    bool zoomed_ = false;  // the user's zoom: it does not follow the view
    int card_ = -1, link_ = -1, hot_ = -1, hotPlus_ = -1, hotLink_ = -1;
    int dragFrom_ = -1;  // the card whose + is held
    bool dragging_ = false;
    int moveFrom_ = -1;  // the card that is held
    bool moving_ = false;
    Drop drop_;
    std::pair<bool, std::wstring> text_;  // (it can go there, what the drop does)
    draw::Point pressed_, mouse_;
};

// The scenario outcomes (rows) against the maps (columns): where each is set, read and carried.
class CampaignTable final : public draw::View {
public:
    enum class Cell { None, Sets, SetHere, Reads, Carries };  // (SetHere: its map, where no trigger sets it)
    struct Row {
        std::wstring name, values;
        std::vector<std::vector<Cell>> cells;  // of each map
    };
    std::function<void()> onSelect;
    std::function<void(int)> onEdit, onMap;  // a double click on row i; a click on map i's name
    std::wstring emptyHint;

    void set(std::vector<std::wstring> maps, std::vector<Row> rows) {
        maps_ = std::move(maps), rows_ = std::move(rows);
        if (row_ >= int(rows_.size())) row_ = int(rows_.size()) - 1;
        invalidate();
    }
    int row() const { return row_; }
    void select(int i) { row_ = i, invalidate(); }
    void mark(int map) {  // (the chart's map: its column)
        if (map != marked_) marked_ = map, invalidate();
    }
    draw::Point contentSize() const { return {scale(kNameW + int(maps_.size()) * kColW), scale(kHeadH + int(rows_.size()) * kRowH)}; }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        if (rows_.empty()) return c.text({scale(12), 0, width() - scale(12), height()}, emptyHint, kDim, draw::kMiddle | draw::kCenter);
        const int nameW = scale(kNameW), colW = scale(kColW), headH = scale(kHeadH), rowH = scale(kRowH);
        if (marked_ >= 0 && marked_ < int(maps_.size())) c.fill({nameW + marked_ * colW, 0, nameW + (marked_ + 1) * colW, headH + int(rows_.size()) * rowH}, kRowHot);
        const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
        for (int m = 0; m < int(maps_.size()); ++m)
            c.text({nameW + m * colW + scale(8), 0, nameW + (m + 1) * colW - scale(4), headH}, maps_[size_t(m)], m == marked_ ? kAccent : kDim, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        for (int i = 0; i < int(rows_.size()); ++i) {
            const Row& r = rows_[size_t(i)];
            const int y = headH + i * rowH;
            if (i == row_) c.fill({0, y, width(), y + rowH}, kSel);
            c.fill({0, y, width(), y + 1}, kRowLine);
            c.text({scale(10), y + scale(3), nameW - scale(8), y + scale(22)}, r.name, i == row_ ? kAccentBright : kText, draw::kMiddle | draw::kEllipsis);
            const draw::Font f = c.setFont(c.font(kitpaint::smallFontDesc()));
            c.text({scale(10), y + scale(21), nameW - scale(8), y + scale(38)}, r.values, kDim, draw::kMiddle | draw::kEllipsis);
            c.setFont(f);
            for (int m = 0; m < int(maps_.size()) && m < int(r.cells.size()); ++m) {
                int x = nameW + m * colW + scale(8);
                const int right = nameW + (m + 1) * colW - scale(4);
                for (Cell cell : r.cells[size_t(m)])
                    if (cell == Cell::Carries) {  // (a line through the maps that the value goes over)
                        c.fill({nameW + m * colW + scale(8), y + rowH / 2, right, y + rowH / 2 + scale(2)}, kBorderStrong);
                    } else {
                        x = campaignPill(c, x, y + (rowH - scale(18)) / 2, right - x, text(cell), cell == Cell::Sets ? CampaignTone::Good : cell == Cell::Reads ? CampaignTone::Accent : CampaignTone::Warn) + scale(4);
                    }
            }
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        if ((e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick) || rows_.empty()) return false;
        focus();
        if (e.pt.y < scale(kHeadH)) {
            const int m = e.pt.x < scale(kNameW) ? -1 : (e.pt.x - scale(kNameW)) / scale(kColW);
            if (m >= 0 && m < int(maps_.size()) && onMap) onMap(m);
            return true;
        }
        const int i = (e.pt.y - scale(kHeadH)) / scale(kRowH);
        if (i >= int(rows_.size())) return true;
        choose(i);
        if (e.kind == draw::MouseKind::DoubleClick && onEdit) onEdit(i);
        return true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || rows_.empty()) return false;
        if (e.key == draw::Key::Up) return choose(std::max(0, row_ - 1)), true;
        if (e.key == draw::Key::Down) return choose(std::min(int(rows_.size()) - 1, row_ + 1)), true;
        if (e.key == draw::Key::Enter && row_ >= 0 && onEdit) return onEdit(row_), true;
        return false;
    }
    bool focusable() const override { return !rows_.empty(); }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = p.y < scale(kHeadH) ? -1 : (p.y - scale(kHeadH)) / scale(kRowH), m = p.x < scale(kNameW) ? -1 : (p.x - scale(kNameW)) / scale(kColW);
        if (i < 0) return m >= 0 && m < int(maps_.size()) ? maps_[size_t(m)] : std::wstring();
        if (i >= int(rows_.size())) return {};
        const Row& r = rows_[size_t(i)];
        if (m < 0) return r.name + L": " + r.values;
        if (m >= int(r.cells.size())) return {};
        for (Cell cell : r.cells[size_t(m)]) {
            if (cell == Cell::Sets) return tr(L"The triggers of this map set the value");
            if (cell == Cell::SetHere) return tr(L"No trigger of this map sets the value yet. Add the action Set scenario outcome in Classic triggers.");
            if (cell == Cell::Reads) return tr(L"The triggers of this map read the value");
            if (cell == Cell::Carries) return tr(L"The value goes through this map to a map after it");
        }
        return {};
    }

private:
    static constexpr int kNameW = 240, kColW = 130, kHeadH = 26, kRowH = 42;  // (px at 100 %)
    static std::wstring text(Cell cell) { return cell == Cell::Sets ? tr(L"Sets") : cell == Cell::Reads ? tr(L"Reads") : tr(L"Not set yet"); }
    void choose(int i) {
        if (i == row_) return;
        row_ = i, invalidate();
        if (onSelect) onSelect();
    }
    std::vector<std::wstring> maps_;
    std::vector<Row> rows_;
    int row_ = -1, marked_ = -1;
};
