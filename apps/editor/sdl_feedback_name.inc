// The name of what a right click is on, for Report feedback (sdl_menus.inc: sdlFeedbackOn). A view that names its parts
// does it (View::feedbackName: a button's text, a tooltip, a field's name). Most pages paint their labels themselves: there
// the label is read from the paint. The view is painted once more on a canvas that draws nothing and keeps the texts and
// their places; the label at the mouse, or the one at its left in the same row, is the name, else the heading above it.
// Only texts of the program count (those of the translation tables): a map's, a unit's or a file's name that the user
// gave never goes into a report.

// Whether `t` is a text of the program: in the tables, in English or in the language in use.
bool feedbackUiText(std::wstring_view t) {
    static const std::unordered_set<std::wstring_view> english = [] {
        std::unordered_set<std::wstring_view> s;
        for (const auto& [en, text] : uiTable(UiLang::German)) s.insert(en);
        return s;
    }();
    if (english.count(t)) return true;
    if (gUiLang == UiLang::English) return false;
    static UiLang of = UiLang::English;
    static std::unordered_set<std::wstring_view> shown;
    if (of != gUiLang) {
        of = gUiLang, shown.clear();
        for (const auto& [en, text] : uiTable(gUiLang)) shown.insert(text);
    }
    return shown.count(t) > 0;
}

// A canvas that draws nothing and keeps the program's texts (`labels`), in the coordinates of the view that is painted.
class LabelCanvas final : public draw::Canvas {
public:
    struct Label {
        draw::Rect r;  // the letters' box
        std::wstring text;
        bool heading = false;  // bold, larger than the UI's text, or with a rule under it
        int end = 0;           // the rule's right end (0: no rule): the heading is of the parts between its left and that
    };
    explicit LabelCanvas(draw::Canvas& measure) : m_(measure) { plain_ = m_.metrics().height; }
    std::vector<Label> labels;
    // The headings with a rule under them ("Forces" and a line as wide as its section), after the paint.
    void findRules() {
        for (Label& l : labels)
            for (const draw::Rect& q : rules_)
                if (q.top >= l.r.bottom - 2 && q.top - l.r.bottom < scale(14) && q.left <= l.r.left + 2 && l.r.left - q.left < scale(26) && q.right > l.r.right)
                    l.heading = true, l.end = std::max(l.end, q.right);
    }

    void text(draw::Rect r, std::wstring_view t, draw::Color, unsigned flags) override {
        if (t.size() < 2 || (flags & draw::kAsIs)) return;
        std::wstring buf;
        const std::wstring_view shown = kit_sdl::uiText(t, buf);  // (as the canvas shows it)
        std::wstring_view key = t;
        while (!key.empty() && (key.back() == L':' || key.back() == L' ')) key.remove_suffix(1);
        if (key.size() < 2 || (!feedbackUiText(t) && !feedbackUiText(key) && shown == t)) return;
        const draw::Point size = m_.measureBox(shown, r.width(), flags);
        draw::Rect b = r;
        if (flags & draw::kCenter) b.left += std::max(0, (r.width() - size.x) / 2);
        else if (flags & draw::kRight) b.left = std::max(r.left, r.right - size.x);
        b.right = std::min(r.right, b.left + size.x);
        if (flags & draw::kMiddle) b.top += std::max(0, (r.height() - size.y) / 2);
        b.bottom = b.top + size.y;
        b = {b.left + at_.x, b.top + at_.y, b.right + at_.x, b.bottom + at_.y};
        if (b.right <= clip_.left || b.left >= clip_.right || b.bottom <= clip_.top || b.top >= clip_.bottom) return;  // (scrolled away)
        labels.push_back({b, std::wstring(shown), bold_ || m_.metrics().height > plain_});
    }
    void textAt(draw::Point at, std::wstring_view t, draw::Color c) override {
        text({at.x, at.y, at.x + m_.measure(t), at.y + m_.metrics().height}, t, c, draw::kLeft);
    }
    int measure(std::wstring_view t) override { return m_.measure(t); }
    int measureAt(std::wstring_view t) override { return m_.measureAt(t); }
    draw::Point measureBox(std::wstring_view t, int width, unsigned flags) override { return m_.measureBox(t, width, flags); }
    draw::FontMetrics metrics() override { return m_.metrics(); }
    draw::Font setFont(draw::Font f) override {
        bold_ = std::find(boldFonts_.begin(), boldFonts_.end(), f.handle) != boldFonts_.end();
        return m_.setFont(f);
    }
    draw::Font font(const draw::FontDesc& d) override {
        const draw::Font f = m_.font(d);
        if (d.bold || d.weight >= 600) boldFonts_.push_back(f.handle);
        return f;
    }

    void pushClip(draw::Rect r) override { save(), clipTo(r); }
    void popClip() override { restore(); }
    void pushView(draw::Rect r) override { save(), clipTo(r), at_.x += r.left, at_.y += r.top; }
    void popView() override { restore(); }

    void fill(draw::Rect r, draw::Color, uint8_t) override {
        if (r.height() > 0 && r.height() <= 2 && r.width() >= scale(120)) rules_.push_back({r.left + at_.x, r.top + at_.y, r.right + at_.x, r.bottom + at_.y});
    }
    void roundBox(draw::Rect, draw::Color, draw::Color, float, int) override {}
    void smoothRoundOutline(draw::Rect, float, draw::Color, float) override {}
    void ellipse(draw::Rect, draw::Color, draw::Color) override {}
    void ring(draw::Rect, draw::Color, int, draw::LineStyle) override {}
    void frame(draw::Rect, draw::Color, int, draw::LineStyle) override {}
    void line(int x0, int y0, int x1, int y1, draw::Color c, int, draw::LineStyle) override {
        if (y0 == y1) fill({std::min(x0, x1), y0, std::max(x0, x1), y0 + 1}, c, 255);
    }
    void polyline(const draw::Point*, int, draw::Color, int, draw::LineStyle) override {}
    void polygon(const draw::Point*, int, draw::Color, draw::Color) override {}
    void bitmap(draw::Bitmap&, draw::Rect, draw::Rect, bool, uint8_t) override {}
    void icon(draw::Rect, int, draw::Color, int) override {}
    void fitted(const draw::Image&, draw::Rect) override {}

private:
    struct State {
        draw::Point at;
        draw::Rect clip;
    };
    void save() { saved_.push_back({at_, clip_}); }
    void restore() {
        if (!saved_.empty()) at_ = saved_.back().at, clip_ = saved_.back().clip, saved_.pop_back();
    }
    void clipTo(draw::Rect r) {
        clip_ = {std::max(clip_.left, r.left + at_.x), std::max(clip_.top, r.top + at_.y), std::min(clip_.right, r.right + at_.x), std::min(clip_.bottom, r.bottom + at_.y)};
    }
    draw::Canvas& m_;
    int plain_ = 0;
    bool bold_ = false;
    std::vector<const void*> boldFonts_;
    std::vector<draw::Rect> rules_;  // the thin horizontal lines
    draw::Point at_{0, 0};
    draw::Rect clip_{-100000, -100000, 100000, 100000};
    std::vector<State> saved_;
};

// The label of `v` at `pt` (its own point) and the heading above it (each empty: none). `part`: the control of `v` at the
// point, with no name of its own (a list, a text box): its label is the one at its left, or just above it. In a table it
// has both, the row's and the column's: "Color (Player 1)".
struct FeedbackLabel {
    std::wstring name, heading;
};
extern draw::Canvas* gSdlPageCanvas;  // (sdl_map_pages.inc: what the map pages' views measure with while they paint)
FeedbackLabel feedbackLabelAt(draw::View& v, draw::Point pt, const draw::View* part = nullptr) {
    // (the map draws no labels of the program; the value of a list or a text box is not its name: its page's label is)
    if ((gRoot && &v == &gRoot->map) || dynamic_cast<kit::TextField*>(&v) || dynamic_cast<kit::RichField*>(&v) || dynamic_cast<kit::Dropdown*>(&v)) return {};
    ImDrawList list(ImGui::GetDrawListSharedData());
    kit_sdl::ImguiCanvas measure(list, nullptr);
    LabelCanvas c(measure);
    draw::Canvas* const before = std::exchange(gSdlPageCanvas, &c);
    v.paint(c), v.paintOver(c);  // (a page ends its paint in paintOver)
    kitpaint::dropdownFaces().clear();  // (this paint is for the words only: its dropdowns are not the next view's)
    gSdlPageCanvas = before;
    for (draw::View* child : v.children())  // (a form's labels that are views)
        if (auto* l = dynamic_cast<kit::Label*>(child); l && l->visible()) c.pushView(l->frame()), l->paint(c), c.popView();
    c.findRules();
    FeedbackLabel out;
    const LabelCanvas::Label *in = nullptr, *left = nullptr, *head = nullptr, *over = nullptr;
    const int pad = scale(3), reach = scale(420);
    draw::Rect box{pt.x, pt.y, pt.x + 1, pt.y + 1};
    if (part) {
        const draw::Point o = v.origin(), q = part->origin();
        box = {q.x - o.x, q.y - o.y, q.x - o.x + part->width(), q.y - o.y + part->height()};
        for (const LabelCanvas::Label& l : c.labels)  // (the nearest text above it, from its left edge on: a column's header)
            if (!l.heading && l.text.size() <= 28 && l.r.bottom <= box.top + pad && l.r.left >= box.left - scale(12) && l.r.left < std::min(box.right, box.left + scale(40)) &&
                (!over || l.r.top > over->r.top))
                over = &l;
    }
    for (const LabelCanvas::Label& l : c.labels) {
        const int mid = (l.r.top + l.r.bottom) / 2;
        const bool row = (pt.y >= l.r.top - pad && pt.y < l.r.bottom + pad) || (part && mid >= box.top && mid < std::min(box.bottom, box.top + scale(60)));
        if (row && pt.x >= l.r.left - pad && pt.x < l.r.right + pad) in = &l;
        else if (row && l.r.right <= box.left + pad && box.left - l.r.right < (over ? 2 * reach : reach) && (!left || l.r.right > left->r.right)) left = &l;
        if (l.heading && l.r.bottom <= pt.y + pad && l.r.left <= pt.x + (l.end ? scale(26) : pad) && (l.end ? pt.x < l.end : pt.x - l.r.left < 2 * reach) &&
            (!head || l.r.top > head->r.top || (l.r.top == head->r.top && l.r.left > head->r.left)))
            head = &l;
    }
    if (left && head && head->end && left->r.left < head->r.left - scale(26)) left = nullptr;  // (of the column beside it)
    if (const auto* l = in ? in : left) out.name = l->text;
    if (part && over && !in) {
        if (out.name.empty() || box.top - over->r.bottom < scale(8)) {
            if (left && box.left - left->r.right < scale(200) && left->text != over->text && left->r.left < over->r.left) out.name = over->text + L" (" + left->text + L")";
            else out.name = over->text;
        } else out.name = over->text + L" (" + out.name + L")";
    }
    if (head) out.heading = head->text;
    if (out.name.empty()) out.name = out.heading;
    return out;
}

// A name as the menu and the report show it: one line without access keys and the end's punctuation. A tooltip that says
// what its part does ("Overlays: show the ground, ...") gives the part's name only.
std::wstring feedbackPartName(std::wstring t) {
    if (const size_t n = t.find_first_of(L"\r\n\t"); n != std::wstring::npos) t.resize(n);
    if (t.size() > 48)
        for (const wchar_t* end : {L": ", L" (", L". "})
            if (const size_t n = t.find(end); n != std::wstring::npos && n > 1 && n <= 48) {
                t.resize(n);
                break;
            }
    if (const size_t n = t.find(L" \""); n != std::wstring::npos && n > 0 && !feedbackUiText(t)) t.resize(n);  // (a name in it: a layer's)
    while (!t.empty() && t.back() == L'\x2026') t.pop_back();
    return feedbackShort(t);
}

// Whether `name` says only which page or pane it is ("the Players page"): a label in it says more. (Not the start page's
// cards, "the Classic map card".)
bool feedbackGeneral(const std::wstring& name) {
    return name.rfind(L"the ", 0) == 0 && (name.size() < 5 || name.compare(name.size() - 5, 5, L" card") != 0);
}

// What is at `at` of `from`: the names from the part outwards (the part, its section, the views around it).
std::vector<std::wstring> feedbackNamesAt(draw::View& from, draw::Point at) {
    std::vector<std::wstring> names, general;
    auto put = [](std::vector<std::wstring>& to, const std::wstring& name) {
        const std::wstring t = feedbackPartName(name);
        if (!t.empty() && std::find(to.begin(), to.end(), t) == to.end()) to.push_back(t);
    };
    draw::Point local;
    const draw::Point f = from.origin();
    const draw::View* part = nullptr;
    std::wstring tip;
    for (draw::View* v = from.viewAt(at, local); v; v = v->parent()) {
        const draw::Point o = v->origin(), pt{at.x + f.x - o.x, at.y + f.y - o.y};
        std::wstring own = v->feedbackName(pt);
        // (a list's tooltip is a sentence about it: its label is its name, if there is one)
        if (names.empty() && !own.empty() && dynamic_cast<kit::Dropdown*>(v)) tip = std::exchange(own, L"");
        // (a button's, a link's or a check box's text can be the user's: a trigger's comment; then its tooltip is its name)
        if (!own.empty() && (dynamic_cast<kit::Link*>(v) || dynamic_cast<kit::Button*>(v) || dynamic_cast<kit::ChoiceBox*>(v)) && !feedbackUiText(own)) {
            std::wstring key = own;
            while (!key.empty() && (key.back() == L'\x2026' || key.back() == L':' || key.back() == L' ')) key.pop_back();
            if (!feedbackUiText(key)) own = v->tip(pt);
            if (!own.empty() && !feedbackUiText(key) && !feedbackUiText(own)) own.clear();
        }
        put(feedbackGeneral(own) ? general : names, own);
        if (v == static_cast<draw::View*>(gRoot)) break;  // (the main window's own paint has no part's label)
        const FeedbackLabel l = feedbackLabelAt(*v, pt, names.empty() ? part : nullptr);
        if (part && names.empty() && !tip.empty() && (l.name.empty() || l.name == l.heading)) put(names, tip);
        const bool cards = dynamic_cast<StartView*>(v) != nullptr;  // (the cards' titles stand side by side, above its other lists)
        if ((own.empty() || feedbackGeneral(own)) && !(cards && l.name == l.heading)) put(names, l.name);
        if (!cards) put(names, l.heading);
        // (a control with no name: the label its page painted beside it)
        part = own.empty() && l.name.empty() ? v : nullptr;
    }
    if (names.empty()) put(names, tip);
    for (const std::wstring& g : general) put(names, g);
    return names;
}
