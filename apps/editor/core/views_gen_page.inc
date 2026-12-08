// The Generate map page (portable, core.inc; docs/spec/terrain.md TER-85 to TER-96; research section 6c): the Melee
// template's controls (named steps, each a corpus percentile), the seed row (the seed code, Copy, Generate again, Back,
// Forward), the Advanced settings (closed), and a large live preview with widgets for the layout's large features: each
// player's main (drag; its size handle), the natural and the other bases (drag; double-click on the preview adds one,
// right-click removes one), the main's ramp and the natural's choke (drag round their edge; the wheel sets their width),
// and the symmetry's middle (a click: the next symmetry). A moved or set widget is pinned: Generate again and a new seed
// keep it (right-click unpins it; Unpin all). A drag to a place that breaks a rule snaps to the nearest valid place and
// says why. The preview is made on a worker thread; Create makes the same map (with doodads) in a tab of its own.
// The host (sdl_new_page.inc) makes the map and switches the page.

#include <atomic>
#include <mutex>
#include <thread>

// The program's part of the Generate map page.
class GenPageHost {
public:
    virtual ~GenPageHost() = default;
    // Cancel: the page closes (the New page shows again, or the map when the page came from the menu).
    virtual void cancel() = 0;
    // Makes the map with the page's settings, seed and pins (GenPageView's members).
    virtual bool make() = 0;
    virtual void message(const std::wstring& text) = 0;
    virtual void copyText(const std::wstring& text) = 0;
    virtual void pageChanged() {}
};

inline float genpageDist(float ax, float ay, float bx, float by) { return std::hypot(ax - bx, ay - by); }

namespace genpage {

// A control's named steps: the label shown, the value, and the tip (the numbers the step stands for).
struct Step {
    const wchar_t* label;
    int value;
    const wchar_t* tip;
};
const Step kPlayers[] = {{L"2", 2, L"Two players"}, {L"3", 3, L"Three players"}, {L"4", 4, L"Four players"}};
const Step kSizes[] = {{L"Small", 96, L"96 x 96 tiles"}, {L"Normal", 128, L"128 x 128 tiles, as most ladder maps"},
                       {L"Large", 160, L"160 x 160 tiles"}, {L"Huge", 192, L"192 x 192 tiles"}};
const Step kBases[] = {{L"2", 2, L"The main and the natural"}, {L"3", 3, L""}, {L"4", 4, L"Most ladder maps have 4 or 5 bases for each player"},
                       {L"5", 5, L""}, {L"6", 6, L""}, {L"8", 8, L""}};
const Step kRush[] = {{L"Short", 0, L"Start to start by ground, close positions: about 130 tiles (4 players)"},
                      {L"Medium", 1, L"Start to start by ground, close positions: about 140 tiles (4 players), as most ladder maps"},
                      {L"Long", 2, L"Start to start by ground, close positions: about 146 tiles (4 players)"}};
const Step kOpenness[] = {{L"Tight", 0, L"Paths about 6 tiles wide; more, smaller areas"},
                          {L"Normal", 1, L"Paths about 8 tiles wide, as most ladder maps"},
                          {L"Open", 2, L"Paths about 10 tiles wide; fewer, larger areas"}};
const Step kHeight[] = {{L"Little", 0, L"About 20% of the ground is high ground"}, {L"Some", 1, L"About 42% of the ground is high ground, as most ladder maps"},
                        {L"Lots", 2, L"About 55% of the ground is high ground"}};
const Step kWater[] = {{L"None", 0, L"No water"}, {L"Lakes", 1, L"Lakes: about 5% of the map"}, {L"Coast", 2, L"Water along the map's edge: about 12% of the map"}};
const Step kDoodads[] = {{L"None", 0, L"No doodads"}, {L"Few", 1, L"About 0.5 doodads for each 100 tiles"},
                         {L"Normal", 2, L"About 1 doodad for each 100 tiles, as most ladder maps"}, {L"Many", 3, L"About 2 doodads for each 100 tiles"}};
const Step kMainSize[] = {{L"600", 600, L"Tiles of the main's high ground"}, {L"800", 800, L"Tiles of the main's high ground, as most ladder maps"},
                          {L"1000", 1000, L"Tiles of the main's high ground"}, {L"1200", 1200, L"Tiles of the main's high ground"}};
const Step kRampWidth[] = {{L"1", 1, L"Slopes of the main's ramp"}, {L"2", 2, L"Slopes of the main's ramp, as most ladder maps"}, {L"3", 3, L""}, {L"4", 4, L""}};
const Step kChokeWidth[] = {{L"2", 2, L"Tiles across the natural's way out"}, {L"3", 3, L""}, {L"4", 4, L"Tiles across the natural's way out, as most ladder maps"},
                            {L"6", 6, L""}, {L"8", 8, L""}};
const Step kFields[] = {{L"5", 5, L""}, {L"6", 6, L""}, {L"7", 7, L""}, {L"8", 8, L""}, {L"9", 9, L""}, {L"10", 10, L""}};
const Step kGeysers[] = {{L"0", 0, L""}, {L"1", 1, L""}};

// The players' colors (the preview's starts and widgets).
const COLORREF kPlayerColor[8] = {RGB(244, 4, 4),   RGB(12, 72, 204),  RGB(44, 180, 148), RGB(136, 64, 156),
                                  RGB(248, 140, 20), RGB(112, 48, 20), RGB(204, 224, 208), RGB(252, 252, 56)};

}  // namespace genpage

class GenPageView final : public draw::View {
public:
    explicit GenPageView(GenPageHost& host) : host_(host) {
        add(seed_, {0, 0, 0, 0}), seed_.setVisible(false), seed_.setTabStop(true);
        add(tileset_, {0, 0, 0, 0}), tileset_.setVisible(false);
        add(bar_, {0, 0, 0, 0}), bar_.setVisible(false);
        bar_.onScroll = [this](int pos) {
            scroll = std::clamp(pos, 0, std::max(0, height_ - height()));
            invalidate();
        };
        std::vector<stardraft::kit::DropdownItem> eras;
        for (int e = 0; e < 8; ++e) eras.push_back({kTilesetNames[e], -1, -1});
        tileset_.setItems(std::move(eras));
        tileset_.onChange = [this](int i) {
            settings.era = uint16_t(i);
            loadTileset(), changed();
        };
        // The seed field: a seed, or a seed code with pins (Copy gives one); a typed one is used at Enter or when the
        // field is left.
        seed_.setMaxLength(2000);
        seed_.onEnter = seed_.onFocusLost = [this] { useSeedText(); };
        reset(0);
    }
    ~GenPageView() override {
        if (worker_.joinable()) worker_.join();
    }

    // The page's choices (the host reads them to make the map; the self-tests read them).
    MeleeSettings settings;
    uint32_t seed = 12345;
    MeleePins pins;
    bool advancedOpen = false;
    // The seeds (and their pins) of this page: Back and Forward go through the last 20.
    std::vector<std::pair<uint32_t, MeleePins>> history;
    int historyAt = 0;
    // The last preview: the map's tiles and the generator's result.
    std::vector<uint16_t> tiles;
    int tilesW = 0, tilesH = 0, tilesVersion = 0;
    MeleeResult result;
    bool resultFor = false;  // the result is for the current choices
    int previews = 0;        // previews made (the self-tests read it)
    std::wstring snapMessage;  // why the last drag snapped ("" none)
    // What the last paint showed (the self-tests read these).
    draw::Rect previewRect{}, footer{}, seedRect{};
    std::vector<std::pair<std::string, draw::Rect>> shownWidgets;  // the widgets' names and boxes (window pixels of the page)
    int scroll = 0;
    // The kind of the New page it came from (0 a classic map, 1 an EUD project): Create makes that.
    int kind = 0;
    bool fromMenu = false;  // opened from the menu (Cancel closes the page, not back to the New page)

    // Fresh choices: the tileset `era`, the defaults, seed 12345.
    void reset(uint16_t era) {
        settings = MeleeSettings{};
        settings.era = era;
        settings.symmetry = meleeSymmetries(settings.players).front();
        seed = 12345, pins = {};
        history = {{seed, pins}}, historyAt = 0;
        advancedOpen = false, scroll = 0, snapMessage.clear();
        tileset_.setValue(era);
        setSeedField();
        loadedEra_ = 0xFFFF;
        loadTileset();
        resultFor = false;
    }

    // The choices as text (the self-tests compare them).
    std::string choicesText() const {
        const MeleeSettings& s = settings;
        return "era " + std::to_string(s.era) + " players " + std::to_string(s.players) + " size " + std::to_string(s.size) + " bases " +
               std::to_string(s.basesPerPlayer) + " rush " + std::to_string(s.rush) + " openness " + std::to_string(s.openness) + " height " +
               std::to_string(s.height) + " water " + std::to_string(s.water) + " doodads " + std::to_string(s.doodads) + " symmetry " +
               meleeSymmetryName(s.symmetry) + " seed " + meleeSeedCode(seed, pins);
    }
    std::string stateText() const {
        char buf[200];
        std::snprintf(buf, sizeof buf, "; %d previews, %s; ok %d try %d rush %.0f natural %.0f bases %d ramps %d; history %d of %zu; %s", previews,
                      resultFor ? "for these choices" : "for other choices", result.ok ? 1 : 0, result.tries, result.rushTiles, result.naturalTiles, result.bases,
                      result.ramps, historyAt + 1, history.size(), busy() ? "busy" : "idle");
        return choicesText() + buf + (snapMessage.empty() ? "" : "; snapped: " + narrow(snapMessage));
    }
    bool busy() const { return running_; }
    // The page closes or Create makes the map: the preview being made ends first (no other preview after it), so no
    // two threads plan ramps at once.
    void stopPreview() {
        stopped_ = true, hasPending_ = false;
        if (worker_.joinable()) worker_.join();
    }

    // A choice changed: a new preview (after the one being made).
    void changed() {
        resultFor = false;
        request();
        invalidate();
    }
    // A new seed for the same settings and pins (Generate again).
    void generateAgain() {
        rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull + uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
        setSeed(uint32_t(rng_ >> 33) % 999999u + 1, pins);
    }
    void setSeed(uint32_t s, const MeleePins& p) {
        seed = s, pins = p;
        history.resize(size_t(historyAt) + 1);
        if (history.empty() || history.back().first != seed || !(history.back().second == pins)) history.push_back({seed, pins});
        while (history.size() > 20) history.erase(history.begin());
        historyAt = int(history.size()) - 1;
        setSeedField();
        changed();
    }
    // Back and Forward: the seed (and its pins) before or after in this page's list.
    void historyStep(int dir) {
        const int at = std::clamp(historyAt + dir, 0, int(history.size()) - 1);
        if (at == historyAt) return;
        historyAt = at, seed = history[size_t(at)].first, pins = history[size_t(at)].second;
        setSeedField();
        changed();
    }
    void copySeed() {
        host_.copyText(widen(meleeSeedCode(seed, pins)));
        host_.message(tr(L"Copied the seed: ") + widen(meleeSeedCode(seed, pins)));
    }
    // The pins changed (a widget moved or was set): the history's entry takes them.
    void pinsChanged() {
        if (historyAt < int(history.size())) history[size_t(historyAt)].second = pins;
        setSeedField();
        changed();
    }
    void unpinAll() {
        if (pins.empty()) return;
        pins = {};
        snapMessage.clear();
        pinsChanged();
    }

    bool create() { return host_.make(); }
    void cancelPage() { host_.cancel(); }

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape) return cancelPage(), true;
        return false;
    }
    bool vscroll(int code, int pos, int track, int) override {
        (void)pos;
        int s = scroll;
        if (!kitpaint::scrollRequest(code, s, scale(32), height(), track)) return false;
        const int s2 = std::clamp(s, 0, std::max(0, height_ - height()));
        if (s2 != scroll) scroll = s2, invalidate();
        return true;
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, height_ - 1), page = height(), pos = scroll;
        return true;
    }
    void resized() override { host_.pageChanged(); }
    draw::Cursor cursor(draw::Point pt) override {
        if (widgetAt(pt) >= 0) return draw::Cursor::Hand;
        const int hi = hitAt(pt);
        return hi >= 0 ? hits_[size_t(hi)].cursor : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        if (const int w = widgetAt(pt); w >= 0) return widgets_[size_t(w)].tip;
        const int hi = hitAt(pt);
        return hi >= 0 ? hits_[size_t(hi)].tip : std::wstring();
    }
    bool hoverTip() const override { return true; }
    std::wstring feedbackName(draw::Point pt) override {
        if (const int w = widgetAt(pt); w >= 0) return widgets_[size_t(w)].tip;
        const int hi = hitAt(pt);
        if (hi >= 0 && !hits_[size_t(hi)].name.empty()) return hits_[size_t(hi)].name;
        return L"the Generate map page";
    }
    bool focusable() const override { return false; }
    void captureLost() override {
        if (drag_.on) drag_ = {}, invalidate();
        dragging_ = -1;
    }

    // The preview's tileset (its colors); loaded for the page's era.
    Tileset tileset;
    std::vector<GenTerrain> roles;

private:
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::function<void(draw::Point)> press;
        std::function<void(int)> wheel;
        std::wstring tip, name;
        draw::Cursor cursor = draw::Cursor::Arrow;
    };
    // A widget on the preview: a base (node), the size handle of a main, a ramp or a choke (link), the symmetry's middle.
    struct Widget {
        enum Kind { Node, Size, Ramp, Choke, Center } kind = Node;
        int index = -1;  // the layout's node or link
        draw::Point at{};
        int r = 0;
        std::wstring tip;
    };
    // A drag of a widget: where it is now (tiles, in the dragging player's part).
    struct Drag {
        bool on = false, moved = false;
        Widget w;
        float x = 0, y = 0;
        draw::Point from{};
    };

    void setSeedField() {
        const std::wstring code = widen(meleeSeedCode(seed, pins));
        if (seed_.text() != code) {
            seed_.setText(code);
            seed_.model().setCaret(0);
        }
    }
    void useSeedText() {
        uint32_t s = 0;
        MeleePins p;
        if (!parseMeleeSeedCode(narrow(seed_.text()), s, p)) {
            host_.message(tr(L"Type a seed: a number, or a seed code that Copy gave"));
            setSeedField();
            return;
        }
        if (s != seed || !(p == pins)) setSeed(s, p);
    }
    void loadTileset() {
        if (loadedEra_ == settings.era) return;
        std::string err;
        if (!tileset.load(appState().data, settings.era, err)) return;
        loadedEra_ = settings.era;
        roles = generatorTerrains(settings.era, tileset);
        megaColor_ = newpage::megaColors(tileset);
        tileColor_ = newpage::tileColors(megaColor_);
        // (the terrain mix: the tileset's own shares to start; a preview made with the last tileset's mix is made again)
        if (!settings.shares.empty()) settings.shares.clear(), changed();
    }

    // The preview: one job at a time on a worker thread; a change while one runs asks for the next after it.
    struct Job {
        MeleeSettings s;
        uint32_t seed = 0;
        MeleePins pins;
        int id = 0;
    };
    void request() {
        stopped_ = false;
        Job j{settings, seed, pins, ++jobId_};
        if (running_) {
            pending_ = j, hasPending_ = true;
            return;
        }
        start(j);
    }
    void start(const Job& j) {
        if (worker_.joinable()) worker_.join();
        // (the game's data is read on this thread: the worker's map has its tileset and unit data loaded)
        if (!previewEd_) previewEd_ = std::make_unique<Editor>(appState().data);
        std::string err;
        if (previewEd_->era() != j.s.era || !previewEd_->isOpen()) previewEd_->newMap(16, 16, j.s.era, 1, err);
        running_ = true;
        worker_ = std::thread([this, j] {
            MeleeResult r;
            std::string err;
            const bool ok = generateMelee(*previewEd_, j.s, j.seed, j.pins, r, err, true);
            std::vector<uint16_t> t = ok ? previewEd_->terrain().tiles : std::vector<uint16_t>{};
            const int w = previewEd_->width(), h = previewEd_->height();
            shellPost([this, j, ok, r = std::move(r), t = std::move(t), w, h, err]() mutable { done(j, ok, std::move(r), std::move(t), w, h, err); });
        });
    }
    void done(const Job& j, bool ok, MeleeResult r, std::vector<uint16_t> t, int w, int h, std::string err) {
        running_ = false;
        if (worker_.joinable()) worker_.join();
        ++previews;  // (a failed one too: the page does not ask again and again)
        if (ok) {
            // (a drag that is open goes: its widget is the old layout's)
            if (drag_.on) {
                drag_ = {};
                if (host()) host()->capture(*this, false);
            }
            tiles = std::move(t), tilesW = w, tilesH = h, ++tilesVersion;
            result = std::move(r);
            resultFor = j.id == jobId_;
            rebuildWidgets();  // (the new layout's widgets: a press before the next paint finds them)
        } else {
            host_.message(tr(L"Could not generate the preview. ") + widen(err));
        }
        if (hasPending_ && !stopped_) {
            hasPending_ = false;
            start(pending_);
        }
        invalidate();
    }

    // Drawing helpers.
    void hitAdd(draw::Rect r, std::function<void()> click, std::wstring tip = L"", draw::Cursor cur = draw::Cursor::Hand) {
        Hit h;
        h.r = r, h.click = std::move(click), h.tip = std::move(tip), h.cursor = cur;
        hits_.push_back(std::move(h));
    }
    bool hot(draw::Rect r) const { return host() && r.contains(host()->mouse(*this)); }
    int hitAt(draw::Point pt) const {
        for (size_t i = hits_.size(); i-- > 0;)
            if (hits_[i].r.contains(pt)) return int(i);
        return -1;
    }
    int widgetAt(draw::Point pt) const {
        for (size_t i = widgets_.size(); i-- > 0;) {
            const Widget& w = widgets_[i];
            const int dx = pt.x - w.at.x, dy = pt.y - w.at.y;
            if (dx * dx + dy * dy <= w.r * w.r) return int(i);
        }
        return -1;
    }
    void button(draw::Canvas& c, draw::Rect r, const std::wstring& text, bool primary, std::function<void()> click, const std::wstring& tip = L"",
                bool enabled = true) {
        kitpaint::drawButtonFace(c, r, text, primary ? kitpaint::Tone::Primary : kitpaint::Tone::Normal,
                                 !enabled ? kitpaint::ButtonState::Disabled : hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hitAdd(r, enabled ? std::move(click) : nullptr, tip, enabled ? draw::Cursor::Hand : draw::Cursor::Arrow);
    }
    // A row of named steps (a segmented control); returns the row's bottom.
    template <size_t N>
    int stepsRow(draw::Canvas& c, int x, int y, int labelW, int right, const wchar_t* label, const genpage::Step (&steps)[N], int value,
                 std::function<void(int)> set, const wchar_t* tip = L"");
    void paintPreview(draw::Canvas& c, draw::Rect pv);
    void rebuildWidgets();
    void dropWidget();
    int widgetsFor_ = -1;  // the preview (tilesVersion) that the widgets are made for

    GenPageHost& host_;
    stardraft::kit::TextField seed_;
    NewPageDropdown tileset_;
    stardraft::kit::ScrollBar bar_;
    std::vector<Hit> hits_;
    std::vector<Widget> widgets_;
    Drag drag_;
    int dragging_ = -1;
    int height_ = 0;
    uint16_t loadedEra_ = 0xFFFF;
    std::vector<uint32_t> megaColor_, tileColor_, pixels_;
    draw::Bitmap bitmap_;
    int bitmapVersion_ = -1, bitmapW_ = 0, bitmapH_ = 0;
    uint64_t rng_ = 0x2545F4914F6CDD1Dull;
    std::unique_ptr<Editor> previewEd_;
    std::thread worker_;
    bool running_ = false, hasPending_ = false, stopped_ = false;
    Job pending_;
    int jobId_ = 0;
};

template <size_t N>
int GenPageView::stepsRow(draw::Canvas& c, int x, int y, int labelW, int right, const wchar_t* label, const genpage::Step (&steps)[N], int value,
                          std::function<void(int)> set, const wchar_t* tip) {
    const int rowH = scale(stardraft::kit::kFormRowH), bh = scale(stardraft::kit::kButtonH), by = y + (rowH - bh) / 2;
    c.text({x, y, x + labelW - scale(8), y + rowH}, label, kDim, draw::kMiddle | draw::kEllipsis);
    Hit name;
    name.r = {x, y, x + labelW, y + rowH}, name.name = label, name.tip = tip;
    hits_.push_back(name);
    const int x0 = x + labelW, w = right - x0, gap = scale(4);
    for (size_t k = 0; k < N; ++k) {
        const int sx = x0 + int(w * k / N), ex = x0 + int(w * (k + 1) / N) - (k + 1 < N ? gap : 0);
        const draw::Rect r{sx, by, ex, by + bh};
        const bool on = steps[k].value == value;
        kitpaint::drawButtonFace(c, r, steps[k].label, on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal,
                                 hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
        const int v = steps[k].value;
        hitAdd(r, [set, v] { set(v); }, steps[k].tip);
        hits_.back().name = std::wstring(label) + L": " + steps[k].label;
    }
    return y + rowH;
}

// The widgets of the layout on the preview (their places, sizes and tips): made from the last preview's layout, not by
// the paint, so that a press finds them before the next paint.
void GenPageView::rebuildWidgets() {
    widgets_.clear();
    shownWidgets.clear();
    const MeleeLayout& L = result.layout;
    const draw::Rect pv = previewRect;
    if (L.width <= 0 || pv.width() <= 0) return;
    const float k = float(std::min(pv.width(), pv.height())) / float(L.width);
    auto toScreen = [&](float x, float y) { return draw::Point{pv.left + int(std::lround(x * k)), pv.top + int(std::lround(y * k))}; };
    const std::wstring pinned = std::wstring(L"  \x00B7  ") + tr(L"Pinned (a right-click unpins it)");
    {
        Widget w;
        w.kind = Widget::Center, w.at = toScreen(L.cx, L.cy), w.r = scale(9);
        w.tip = tr(L"Symmetry: ") + std::wstring(tr(widen(meleeSymmetryName(L.symmetry)))) + L". " + tr(L"A click selects the next symmetry");
        widgets_.push_back(w);
        shownWidgets.push_back({"center", {w.at.x - w.r, w.at.y - w.r, w.at.x + w.r, w.at.y + w.r}});
    }
    for (size_t i = 0; i < L.links.size(); ++i) {
        const MeleeLink& l = L.links[i];
        if (l.kind == MeleeLink::Path) continue;
        Widget w;
        w.kind = l.kind == MeleeLink::Ramp ? Widget::Ramp : Widget::Choke, w.index = int(i), w.at = toScreen(l.x, l.y), w.r = scale(10);
        w.tip = l.kind == MeleeLink::Ramp ? tr(L"The main's ramp: drag it along the main's edge; the wheel sets its width (") + std::to_wstring(int(l.width)) +
                                                tr(L" slopes)")
                                          : tr(L"The natural's way out: drag it round the natural; the wheel sets its width (") + std::to_wstring(int(l.width)) +
                                                tr(L" tiles)");
        if (l.pinned) w.tip += pinned;
        widgets_.push_back(w);
        shownWidgets.push_back({(l.kind == MeleeLink::Ramp ? "ramp" : "choke") + std::to_string(l.player), {w.at.x - w.r, w.at.y - w.r, w.at.x + w.r, w.at.y + w.r}});
    }
    for (size_t i = 0; i < L.nodes.size(); ++i) {
        const MeleeNode& n = L.nodes[i];
        const draw::Point p = toScreen(n.x, n.y);
        const int r = std::max(scale(6), int(n.radius * k));
        Widget w;
        w.kind = Widget::Node, w.index = int(i), w.at = p, w.r = std::max(scale(8), r / 2);
        w.tip = n.kind == MeleeNode::Main      ? tr(L"A main and its start location: drag it; the handle sets its size")
                : n.kind == MeleeNode::Natural ? tr(L"A natural: drag it")
                                               : tr(L"A base: drag it; right-click removes it");
        if (n.pinned) w.tip += pinned;
        widgets_.push_back(w);
        shownWidgets.push_back({(n.kind == MeleeNode::Main ? "main" : n.kind == MeleeNode::Natural ? "natural" : "base" + std::to_string(n.slot) + "_") +
                                    std::to_string(n.player),
                                {p.x - w.r, p.y - w.r, p.x + w.r, p.y + w.r}});
        if (n.kind == MeleeNode::Main) {  // (the size handle: on the ring at the right)
            Widget sw;
            sw.kind = Widget::Size, sw.index = int(i), sw.at = {p.x + r, p.y}, sw.r = scale(7);
            sw.tip = tr(L"The main's size: drag it");
            widgets_.push_back(sw);
            shownWidgets.push_back({"size" + std::to_string(n.player), {sw.at.x - sw.r, sw.at.y - sw.r, sw.at.x + sw.r, sw.at.y + sw.r}});
        }
    }
    widgetsFor_ = tilesVersion;
}

// The preview: the map's tiles fitted into `pv`, the resources and starts, the widgets of the layout.
void GenPageView::paintPreview(draw::Canvas& c, draw::Rect pv) {
    c.fill(pv, RGB(0, 0, 0));  // (a picture of the game: dark in both themes)
    rebuildWidgets();
    const MeleeLayout& L = result.layout;
    if (tilesW > 0 && tilesH > 0) {
        const int side = std::min(pv.width(), pv.height());
        if (bitmapVersion_ != tilesVersion || bitmapW_ != side) {
            newpage::paintTiles(tileset, megaColor_, tileColor_, tiles, tilesW, tilesH, side, side, pixels_);
            newpage::toBitmap(pixels_, side, side, bitmap_);
            bitmapVersion_ = tilesVersion, bitmapW_ = side, bitmapH_ = side;
        }
        c.bitmap(bitmap_, {0, 0, bitmapW_, bitmapH_}, {pv.left, pv.top, pv.left + side, pv.top + side}, true);
    }
    c.roundBox(pv, draw::kNone, kBorder, float(scale(2)));
    if (L.width <= 0) {
        c.text(pv, running_ ? tr(L"Generating the preview\x2026") : L"", kDim, draw::kCenter | draw::kMiddle);
        return;
    }
    const float k = float(std::min(pv.width(), pv.height())) / float(L.width);
    auto toScreen = [&](float x, float y) { return draw::Point{pv.left + int(std::lround(x * k)), pv.top + int(std::lround(y * k))}; };
    // The resources and the starts (from the last preview).
    for (const MeleeResult::Dot& d : result.dots) {
        const draw::Point p = toScreen(d.x / 32, d.y / 32);
        const int r = std::max(2, int(k * (d.kind == 2 ? 1.6f : 0.6f)));
        if (d.kind == 2) c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(d.player, 0, 7)], RGB(255, 255, 255));
        else c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, d.kind == 1 ? RGB(60, 200, 90) : RGB(90, 170, 255), draw::kNone);
    }
    // The symmetry's axes (mirrors) or middle (turns).
    const draw::Point mid = toScreen(L.cx, L.cy);
    const COLORREF axis = RGB(255, 255, 255);
    if (L.symmetry == MeleeSymmetry::MirrorLeftRight || L.symmetry == MeleeSymmetry::MirrorBoth)
        c.line(mid.x, pv.top, mid.x, pv.bottom, axis, 1, draw::LineStyle::Dash);
    if (L.symmetry == MeleeSymmetry::MirrorTopBottom || L.symmetry == MeleeSymmetry::MirrorBoth)
        c.line(pv.left, mid.y, pv.right, mid.y, axis, 1, draw::LineStyle::Dash);
    c.ellipse({mid.x - scale(6), mid.y - scale(6), mid.x + scale(6), mid.y + scale(6)}, RGB(30, 30, 30), axis);
    // The links: the main's ramp and the natural's choke (a diamond and a bar), with their width.
    for (size_t i = 0; i < L.links.size(); ++i) {
        const MeleeLink& l = L.links[i];
        if (l.kind == MeleeLink::Path) continue;
        float lx = l.x, ly = l.y;
        if (drag_.on && (drag_.w.kind == Widget::Ramp || drag_.w.kind == Widget::Choke) && drag_.w.index == int(i)) lx = drag_.x, ly = drag_.y;
        const draw::Point p = toScreen(lx, ly);
        const int r = scale(7);
        const COLORREF col = genpage::kPlayerColor[std::clamp(l.player, 0, 7)];
        if (l.kind == MeleeLink::Ramp) {
            const draw::Point d[4] = {{p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y}};
            c.polygon(d, 4, col, RGB(255, 255, 255));
        } else {
            const int hw = std::max(r, int(l.width * k / 2));  // (as wide as the choke)
            const draw::Point a{int(p.x - l.dy * hw), int(p.y + l.dx * hw)}, b{int(p.x + l.dy * hw), int(p.y - l.dx * hw)};
            c.line(a.x, a.y, b.x, b.y, RGB(255, 255, 255), std::max(3, scale(4)));
            c.line(a.x, a.y, b.x, b.y, col, std::max(1, scale(2)));
        }
        if (l.pinned) c.icon({p.x + r - scale(2), p.y - r - scale(10), p.x + r + scale(10), p.y - r + scale(2)}, int(UiIcon::Pin), RGB(255, 255, 255), scale(12));
    }
    // The bases: a ring as large as their open ground, in the player's color; a main has a size handle.
    for (size_t i = 0; i < L.nodes.size(); ++i) {
        const MeleeNode& n = L.nodes[i];
        float nx = n.x, ny = n.y, nr = n.radius;
        if (drag_.on && drag_.w.index == int(i) && drag_.w.kind == Widget::Node) nx = drag_.x, ny = drag_.y;
        if (drag_.on && drag_.w.index == int(i) && drag_.w.kind == Widget::Size) nr = std::max(9.0f, genpageDist(drag_.x, drag_.y, n.x, n.y));
        const draw::Point p = toScreen(nx, ny);
        const int r = std::max(scale(6), int(nr * k));
        const COLORREF col = genpage::kPlayerColor[std::clamp(n.player, 0, 7)];
        c.ring({p.x - r, p.y - r, p.x + r, p.y + r}, col, std::max(1, scale(2)), n.kind == MeleeNode::Base ? draw::LineStyle::Dash : draw::LineStyle::Solid);
        if (n.pinned) c.icon({p.x - scale(6), p.y - scale(6), p.x + scale(6), p.y + scale(6)}, int(UiIcon::Pin), RGB(255, 255, 255), scale(12));
        if (n.kind == MeleeNode::Main) {  // (the size handle: on the ring at the right)
            const draw::Point h{p.x + r, p.y};
            c.fill({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, RGB(255, 255, 255));
            c.frame({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, col, 1);
        }
    }
}

void GenPageView::paint(draw::Canvas& c) {
    loadTileset();
    if (!resultFor && !running_ && (previews == 0 || stopped_)) request();  // (the first preview, or one that a close stopped)
    hits_.clear();
    const int W = width(), H = height();
    c.fill({0, 0, W, H}, kBg);
    const int pad = scale(stardraft::kit::kDialogPad), gap = scale(28), rowH = scale(stardraft::kit::kFormRowH);
    const int bh = scale(stardraft::kit::kButtonH), fieldH = scale(stardraft::kit::kFieldH);
    const int ctrlW = std::clamp((W - 2 * pad) / 3, scale(380), scale(480));
    int y = pad - scroll;
    const int x0 = pad, right = W - pad - (bar_.visible() ? scale(stardraft::kit::kScrollBarW) : 0);
    {
        const std::wstring sub = std::wstring(tr(kTilesetNames[settings.era & 7])) + L"  \x00B7  " + std::to_wstring(settings.size) + L" x " +
                                 std::to_wstring(settings.size) + L"  \x00B7  " + tr(L"Melee");
        y = kitpaint::drawTitle(c, x0, y, right, {}, true, UiIcon::Map, L"Generate map", sub, false).next + scale(8);
    }
    const int top = y;
    // The preview at the left (as large as the page lets it be), the controls at the right.
    const int side = std::max(scale(280), std::min(right - x0 - ctrlW - gap, H - (top + scroll) - bh - 3 * pad - scale(48)));
    const draw::Rect pv{x0, top, x0 + side, top + side};
    previewRect = pv;
    paintPreview(c, pv);
    int ly = pv.bottom + scale(8);
    // The numbers under the preview (in tiles) and the check's problem.
    {
        std::wstring line;
        if (result.layout.width > 0) {
            line = std::wstring(tr(L"Rush")) + L" " + std::to_wstring(int(std::lround(result.rushTiles))) + L" " + tr(L"tiles") + L"  \x00B7  " + tr(L"Natural") + L" " +
                   std::to_wstring(int(std::lround(result.naturalTiles))) + L" " + tr(L"tiles") + L"  \x00B7  " + std::to_wstring(result.bases) + L" " +
                   tr(L"bases") + L"  \x00B7  " + std::to_wstring(result.ramps) + L" " + tr(L"ramps") + L"  \x00B7  " + tr(L"Water") + L" " +
                   std::to_wstring(int(std::lround(result.water * 100))) + L"%";
            if (running_) line += L"  \x00B7  " + std::wstring(tr(L"Generating\x2026"));
        }
        c.text({x0, ly, x0 + side, ly + rowH}, line, kText, draw::kMiddle | draw::kEllipsis);
        ly += rowH;
        std::wstring warn;
        if (result.layout.width > 0 && !result.ok) warn = tr(L"The check found a problem in every try. Generate again or move a widget.");
        else if (result.tries > 0) warn = tr(L"Seed ") + std::to_wstring(seed) + L", " + tr(L"try ") + std::to_wstring(result.tries + 1);
        if (!snapMessage.empty()) warn = snapMessage;
        if (!warn.empty()) {
            c.icon({x0, ly + scale(2), x0 + scale(16), ly + scale(18)}, int(UiIcon::Warning), kWarn, scale(16));
            c.text({x0 + scale(22), ly, x0 + side, ly + rowH}, warn, kWarn, draw::kMiddle | draw::kEllipsis);
            ly += rowH;
        }
    }
    // The controls.
    const int cx = pv.right + gap, cr = right, labelW = std::min(scale(150), (cr - cx) * 2 / 5);
    int cy = top;
    {  // the tileset
        c.text({cx, cy, cx + labelW, cy + rowH}, L"Tileset", kDim, draw::kMiddle);
        if (tileset_.value() != settings.era) tileset_.setValue(settings.era);
        const draw::Rect tr0{cx + labelW, cy + (rowH - fieldH) / 2, cr, cy + (rowH - fieldH) / 2 + fieldH};
        const bool show = tr0.top >= 0 && tr0.bottom <= H;
        if (show) tileset_.setFrame(tr0);
        if (tileset_.visible() != show) tileset_.setVisible(show);
        cy += rowH;
    }
    MeleeSettings& s = settings;
    cy = stepsRow(c, cx, cy, labelW, cr, L"Players", genpage::kPlayers, s.players, [this](int v) {
        settings.players = v;
        settings.symmetry = meleeSymmetries(v).front();
        changed();
    });
    {  // the symmetry: the choices for the players
        const std::vector<MeleeSymmetry> syms = meleeSymmetries(s.players);
        c.text({cx, cy, cx + labelW, cy + rowH}, L"Symmetry", kDim, draw::kMiddle);
        const int x1 = cx + labelW, w = cr - x1, n = int(syms.size()), bgap = scale(4), by = cy + (rowH - bh) / 2;
        for (int k = 0; k < n; ++k) {
            const draw::Rect r{x1 + w * k / n, by, x1 + w * (k + 1) / n - (k + 1 < n ? bgap : 0), by + bh};
            const bool on = syms[size_t(k)] == s.symmetry;
            const std::wstring label = syms[size_t(k)] == MeleeSymmetry::Rotate180         ? L"Turn 180\x00B0"
                                       : syms[size_t(k)] == MeleeSymmetry::MirrorBoth      ? L"Mirror both"
                                       : syms[size_t(k)] == MeleeSymmetry::MirrorLeftRight ? L"Mirror left-right"
                                       : syms[size_t(k)] == MeleeSymmetry::MirrorTopBottom ? L"Mirror top-bottom"
                                                                                           : L"Turn";
            kitpaint::drawButtonFace(c, r, label, on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
            const MeleeSymmetry sym = syms[size_t(k)];
            hitAdd(r, [this, sym] { settings.symmetry = sym, changed(); },
                   sym == MeleeSymmetry::Turn ? L"The players' parts are turned round the middle (the terrain is not exactly the same)"
                                              : L"Each player's part is the same, exactly");
            hits_.back().name = L"Symmetry: " + label;
        }
        cy += rowH;
    }
    cy = stepsRow(c, cx, cy, labelW, cr, L"Map size", genpage::kSizes, s.size, [this](int v) { settings.size = v, changed(); });
    cy = stepsRow(c, cx, cy, labelW, cr, L"Bases per player", genpage::kBases, s.basesPerPlayer, [this](int v) { settings.basesPerPlayer = v, changed(); },
                  L"With the main and the natural");
    cy = stepsRow(c, cx, cy, labelW, cr, L"Rush distance", genpage::kRush, s.rush, [this](int v) { settings.rush = v, changed(); },
                  L"Start to start by ground, in tiles");
    cy = stepsRow(c, cx, cy, labelW, cr, L"Openness", genpage::kOpenness, s.openness, [this](int v) { settings.openness = v, changed(); });
    cy = stepsRow(c, cx, cy, labelW, cr, L"Height", genpage::kHeight, s.height, [this](int v) { settings.height = v, changed(); });
    cy = stepsRow(c, cx, cy, labelW, cr, L"Water", genpage::kWater, s.water, [this](int v) { settings.water = v, changed(); });
    cy = stepsRow(c, cx, cy, labelW, cr, L"Doodads", genpage::kDoodads, s.doodads, [this](int v) { settings.doodads = v, changed(); },
                  L"Doodads go on the map that Create makes, not on the preview");
    cy += scale(8);
    {  // the seed row: the code, Copy, Generate again, Back, Forward
        c.text({cx, cy, cx + labelW, cy + rowH}, L"Seed", kDim, draw::kMiddle);
        const draw::Rect fr{cx + labelW, cy + (rowH - fieldH) / 2, cr, cy + (rowH - fieldH) / 2 + fieldH};
        seedRect = fr;
        const bool show = fr.top >= 0 && fr.bottom <= H;
        if (show) seed_.setFrame(fr);
        if (!show && seed_.hasFocus())
            if (draw::Host* h = seed_.host()) h->focus(*this);
        if (seed_.visible() != show) seed_.setVisible(show);
        cy += rowH;
        const int x1 = cx + labelW, w = cr - x1, bgap = scale(4), by = cy + (rowH - bh) / 2;
        const struct {
            const wchar_t* label;
            const wchar_t* tip;
            std::function<void()> run;
            bool enabled;
        } bs[4] = {{L"Copy", L"Copy the seed code: the seed and the pins", [this] { copySeed(); }, true},
                   {L"Generate again", L"A new seed: the settings and the pins stay", [this] { generateAgain(); }, true},
                   {L"Back", L"The seed before", [this] { historyStep(-1); }, historyAt > 0},
                   {L"Forward", L"The seed after", [this] { historyStep(1); }, historyAt + 1 < int(history.size())}};
        const int widths[4] = {2, 4, 2, 2};
        int at = x1;
        for (int k = 0; k < 4; ++k) {
            const int bw = w * widths[k] / 10;
            const draw::Rect r{at, by, at + bw - (k < 3 ? bgap : 0), by + bh};
            button(c, r, bs[k].label, k == 1, bs[k].run, bs[k].tip, bs[k].enabled);
            at += bw;
        }
        cy += rowH;
    }
    cy += scale(4);
    {  // Unpin all (when something is pinned)
        const int n = int(pins.nodes.size() + pins.links.size());
        const std::wstring t = n ? tr(L"Unpin all") + std::wstring(L" (") + std::to_wstring(n) + L")" : std::wstring(tr(L"Nothing is pinned"));
        const draw::Rect r = kitpaint::smallButtonRect(c, cx + labelW, cy, rowH, t);
        if (n) {
            kitpaint::drawButtonFace(c, r, t, kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hitAdd(r, [this] { unpinAll(); }, L"The widgets that you moved or set go back to the seed");
        } else {
            c.text({cx + labelW, cy, cr, cy + rowH}, t, kFaint, draw::kMiddle);
        }
        cy += rowH;
    }
    cy += scale(8);
    {  // Advanced (closed by default)
        const draw::Rect hr{cx, cy, cr, cy + rowH};
        c.icon({cx, cy + (rowH - scale(16)) / 2, cx + scale(16), cy + (rowH + scale(16)) / 2}, int(advancedOpen ? UiIcon::ChevronDown : UiIcon::ChevronRight),
               kText, scale(16));
        c.text({cx + scale(22), cy, cr, cy + rowH}, L"Advanced", hot(hr) ? kAccent : kText, draw::kMiddle);
        hitAdd(hr, [this] { advancedOpen = !advancedOpen, invalidate(); }, advancedOpen ? L"Hide the advanced settings" : L"Show the advanced settings");
        cy += rowH;
        if (advancedOpen) {
            cy = stepsRow(c, cx, cy, labelW, cr, L"Main size", genpage::kMainSize, s.mainSize, [this](int v) { settings.mainSize = v, changed(); },
                          L"Tiles of the main's high ground");
            cy = stepsRow(c, cx, cy, labelW, cr, L"Ramp width", genpage::kRampWidth, s.rampWidth, [this](int v) { settings.rampWidth = v, changed(); },
                          L"Slopes of the main's ramp, where the cliff takes them");
            cy = stepsRow(c, cx, cy, labelW, cr, L"Choke width", genpage::kChokeWidth, s.chokeWidth, [this](int v) { settings.chokeWidth = v, changed(); },
                          L"Tiles across the natural's way out");
            cy = stepsRow(c, cx, cy, labelW, cr, L"Main fields", genpage::kFields, s.mainFields, [this](int v) { settings.mainFields = v, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Main geysers", genpage::kGeysers, s.mainGeysers, [this](int v) { settings.mainGeysers = v, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Natural fields", genpage::kFields, s.naturalFields, [this](int v) { settings.naturalFields = v, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Natural geysers", genpage::kGeysers, s.naturalGeysers,
                          [this](int v) { settings.naturalGeysers = v, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Other fields", genpage::kFields, s.otherFields, [this](int v) { settings.otherFields = v, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Other geysers", genpage::kGeysers, s.otherGeysers, [this](int v) { settings.otherGeysers = v, changed(); });
            // The terrain mix: each patch terrain's share of the map, 0 to 100%; the rest is the ground and the high ground.
            cy += scale(4);
            cy = kitpaint::drawSectionHeader(c, cx, cr, cy, scale(stardraft::kit::kRowH), L"Terrain mix");
            const int sRow = scale(stardraft::kit::kRowH);
            float used = 0;
            for (const GenTerrain& g : roles) {
                if (g.role != GenTerrain::Patch) continue;
                const float v = g.id < settings.shares.size() && settings.shares[g.id] >= 0 ? settings.shares[g.id] : g.defaultShare;
                used += v;
                wchar_t num[16];
                std::swprintf(num, 16, L"%d%%", int(std::lround(v * 100)));
                const std::wstring name = std::wstring(size_t(std::max(0, g.depth - 1)) * 2, L' ') + tr(widen(g.name));
                c.text({cx, cy, cx + labelW - scale(44), cy + sRow}, name, kDim, draw::kMiddle | draw::kEllipsis);
                c.text({cx + labelW - scale(48), cy, cx + labelW - scale(4), cy + sRow}, num, kDim, draw::kMiddle | draw::kRight);
                const int sx0 = cx + labelW + scale(8), sx1 = cr - scale(8);
                const draw::Rect area{sx0 - scale(8), cy, cr, cy + sRow};
                kitpaint::drawSliderFace(c, sx0, sx1, cy + sRow / 2, v, hot(area));
                Hit h;
                h.r = area, h.cursor = draw::Cursor::Hand, h.name = std::wstring(L"Terrain mix: ") + widen(g.name);
                const uint16_t id = g.id;
                h.press = [this, id, sx0, sx1](draw::Point pt) {
                    const float f = std::clamp(float(pt.x - sx0) / float(std::max(1, sx1 - sx0)), 0.0f, 1.0f);
                    const float nv = std::round(f * 100) / 100;
                    if (settings.shares.size() <= id) settings.shares.resize(id + 1, -1.0f);
                    if (settings.shares[id] != nv) settings.shares[id] = nv, changed();
                };
                h.wheel = [this, id, g](int dir) {
                    if (settings.shares.size() <= id) settings.shares.resize(id + 1, -1.0f);
                    const float cur = settings.shares[id] >= 0 ? settings.shares[id] : g.defaultShare;
                    settings.shares[id] = std::clamp(std::round(cur * 100 + dir) / 100, 0.0f, 1.0f), changed();
                };
                hits_.push_back(h);
                cy += sRow;
            }
            wchar_t rest[64];
            std::swprintf(rest, 64, L"%d%%", int(std::lround(std::max(0.0f, 1 - used) * 100)));
            c.text({cx, cy, cx + labelW - scale(44), cy + sRow}, L"Rest", kDim, draw::kMiddle);
            c.text({cx + labelW - scale(48), cy, cx + labelW - scale(4), cy + sRow}, rest, kDim, draw::kMiddle | draw::kRight);
            c.text({cx + labelW + scale(8), cy, cr, cy + sRow}, L"The ground, the high ground and the water", kFaint, draw::kMiddle | draw::kEllipsis);
            cy += sRow;
        }
    }
    // Create and Cancel: under the higher of the two columns, at the right.
    const int bottom = std::max(ly, cy) + scale(16);
    const int cw = kitpaint::buttonWidth(c, L"Cancel"), crw = kitpaint::buttonWidth(c, L"Create"), bgap = scale(stardraft::kit::kButtonGap);
    button(c, {cr - cw, bottom, cr, bottom + bh}, L"Cancel", false, [this] { cancelPage(); }, fromMenu ? L"Close the page" : L"Back to the New page");
    button(c, {cr - cw - bgap - crw, bottom, cr - cw - bgap, bottom + bh}, L"Create", true, [this] { create(); },
           L"Make this map in a tab of its own, with its doodads");
    footer = {cr - cw - bgap - crw, bottom, cr, bottom + bh};
    height_ = bottom + bh + pad + scroll;
    const bool bar = height_ > H;
    if (bar) {
        const int bw2 = scale(stardraft::kit::kScrollBarW);
        bar_.setFrame({W - bw2, 0, W, H});
        bar_.setRange(height_, H);
        bar_.setPos(scroll);
    }
    if (bar_.visible() != bar) bar_.setVisible(bar), invalidate();
}

// The end of a widget's drag: its pin (in player 0's part), snapped to the rules.
void GenPageView::dropWidget() {
    const MeleeLayout& L = result.layout;
    const Widget& w = drag_.w;
    snapMessage.clear();
    if (w.kind == Widget::Node || w.kind == Widget::Size) {
        if (w.index < 0 || size_t(w.index) >= L.nodes.size()) return;
        const MeleeNode& n = L.nodes[size_t(w.index)];
        float x0, y0;
        L.fromPlayer(n.player, n.x, n.y, x0, y0);  // (player 0's place of the node)
        MeleePins::Node p;
        p.slot = n.slot, p.x = x0, p.y = y0, p.radius = n.radius;
        if (const MeleePins::Node* old = pins.node(n.slot)) p = *old, p.removed = false;
        if (w.kind == Widget::Node) L.fromPlayer(n.player, drag_.x, drag_.y, p.x, p.y);
        else p.radius = std::clamp(genpageDist(drag_.x, drag_.y, n.x, n.y), 9.0f, 22.0f), p.x = x0, p.y = y0;
        if (!pins.node(n.slot)) pins.nodes.push_back(p);
        else *pins.node(n.slot) = p;
        // (the rules: a place that breaks one snaps to the nearest valid place, and says why)
        std::vector<std::pair<int, MeleeSnap>> snaps;
        const MeleeLayout after = meleeLayout(settings, seed, pins, &snaps);
        for (const auto& [slot, sn] : snaps)
            if (slot == n.slot && sn.moved) {
                snapMessage = sn.reason == "edge"   ? tr(L"Moved: too near the map's edge (or its copy is)")
                              : sn.reason == "copy" ? tr(L"Moved: too near its own copy across the symmetry")
                              : sn.reason == "main" ? tr(L"Moved: a natural stays next to its main")
                                                    : tr(L"Moved: too near another base");
                if (const int at = after.nodeOf(0, n.slot); at >= 0) pins.node(n.slot)->x = after.nodes[size_t(at)].x, pins.node(n.slot)->y = after.nodes[size_t(at)].y;
            }
    } else if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
        if (w.index < 0 || size_t(w.index) >= L.links.size()) return;
        const MeleeLink& l = L.links[size_t(w.index)];
        // (the place round the main's edge or round the natural, in player 0's part: the angle from the default way)
        const int p0 = l.player;
        float mx, my;
        L.fromPlayer(p0, drag_.x, drag_.y, mx, my);
        const int a0 = L.nodeOf(0, w.kind == Widget::Ramp ? 0 : 1), n0 = L.nodeOf(0, 1);
        int src = -1;
        for (size_t i = 0; i < L.links.size(); ++i)
            if (L.links[i].player == 0 && L.links[i].kind == l.kind) src = int(i);
        if (a0 < 0 || n0 < 0 || src < 0) return;
        const MeleeNode& a = L.nodes[size_t(a0)];
        const MeleeLink& s0 = L.links[size_t(src)];
        const double cur = std::atan2(s0.dy, s0.dx), want = std::atan2(my - a.y, mx - a.x);
        double d = want - cur;
        while (d > 3.14159265358979) d -= 2 * 3.14159265358979;
        while (d < -3.14159265358979) d += 2 * 3.14159265358979;
        const double perUnit = w.kind == Widget::Ramp ? 0.61 : 1.05;
        MeleePins::Link p;
        p.slot = w.kind == Widget::Ramp ? 0 : 1;
        if (const MeleePins::Link* old = pins.link(p.slot)) p = *old;
        p.at = float(std::clamp(s0.at + d / perUnit, -1.0, 1.0));
        if (std::fabs(s0.at + d / perUnit) > 1.0) snapMessage = tr(L"Moved: as far round as the layout lets it go");
        if (!pins.link(p.slot)) pins.links.push_back(p);
        else *pins.link(p.slot) = p;
    }
    pinsChanged();
}

bool GenPageView::mouse(const draw::MouseEvent& e) {
    if (widgetsFor_ != tilesVersion && !drag_.on) rebuildWidgets();  // (a preview that came after the last paint)
    const MeleeLayout& L = result.layout;
    const float k = previewRect.width() > 0 && L.width > 0 ? float(std::min(previewRect.width(), previewRect.height())) / float(L.width) : 1.0f;
    auto toTiles = [&](draw::Point p, float& x, float& y) { x = float(p.x - previewRect.left) / k, y = float(p.y - previewRect.top) / k; };
    switch (e.kind) {
    case draw::MouseKind::Move:
    case draw::MouseKind::Leave:
        if (drag_.on && e.kind == draw::MouseKind::Move) {
            toTiles(e.pt, drag_.x, drag_.y);
            drag_.moved |= std::abs(e.pt.x - drag_.from.x) + std::abs(e.pt.y - drag_.from.y) > scale(3);
            invalidate();
            return true;
        }
        if (dragging_ >= 0 && e.kind == draw::MouseKind::Move) {
            if (hits_[size_t(dragging_)].press) hits_[size_t(dragging_)].press(e.pt);
            invalidate();
            return true;
        }
        invalidate();
        return false;
    case draw::MouseKind::Down:
    case draw::MouseKind::DoubleClick: {
        if (e.button == 1) {  // right: unpin a pinned widget, else remove a base
            const int wi = widgetAt(e.pt);
            if (wi < 0) return false;
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Node) {
                const MeleeNode& n = L.nodes[size_t(w.index)];
                MeleePins::Node* p = pins.node(n.slot);
                if (n.pinned && p) {
                    pins.nodes.erase(pins.nodes.begin() + (p - pins.nodes.data()));
                    if (n.slot >= 100) {  // (an added base: unpinned, it goes)
                    }
                } else if (n.slot >= 2) {
                    pins.nodes.push_back({n.slot, 0, 0, 0, true});
                } else {
                    return true;
                }
                snapMessage.clear();
                pinsChanged();
                return true;
            }
            if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
                const int slot = w.kind == Widget::Ramp ? 0 : 1;
                if (MeleePins::Link* p = pins.link(slot)) pins.links.erase(pins.links.begin() + (p - pins.links.data())), pinsChanged();
                return true;
            }
            return false;
        }
        if (e.button != 0) return false;
        const int wi = widgetAt(e.pt);
        if (wi >= 0) {
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Center) {  // the next symmetry for the players
                const std::vector<MeleeSymmetry> syms = meleeSymmetries(settings.players);
                auto it = std::find(syms.begin(), syms.end(), settings.symmetry);
                settings.symmetry = it == syms.end() || it + 1 == syms.end() ? syms.front() : *(it + 1);
                changed();
                return true;
            }
            drag_ = {};
            drag_.on = true, drag_.w = w, drag_.from = e.pt;
            toTiles(e.pt, drag_.x, drag_.y);
            if (host()) host()->capture(*this, true);
            return true;
        }
        // A double click on the preview's ground: a base there (pinned).
        if (e.kind == draw::MouseKind::DoubleClick && previewRect.contains(e.pt) && L.width > 0) {
            float x, y, x0, y0;
            toTiles(e.pt, x, y);
            // (the player whose part it is: the nearest main)
            int best = 0;
            float bd = 1e9f;
            for (const MeleeNode& n : L.nodes)
                if (n.kind == MeleeNode::Main && genpageDist(x, y, n.x, n.y) < bd) bd = genpageDist(x, y, n.x, n.y), best = n.player;
            L.fromPlayer(best, x, y, x0, y0);
            int slot = 100;
            for (const MeleePins::Node& p : pins.nodes) slot = std::max(slot, p.slot + 1);
            pins.nodes.push_back({slot, x0, y0, 0, false});
            snapMessage.clear();
            std::vector<std::pair<int, MeleeSnap>> snaps;
            const MeleeLayout after = meleeLayout(settings, seed, pins, &snaps);
            for (const auto& [sl, sn] : snaps)
                if (sl == slot && sn.moved) {
                    snapMessage = tr(L"Moved: the new base went to the nearest free place");
                    if (const int at = after.nodeOf(0, slot); at >= 0) pins.node(slot)->x = after.nodes[size_t(at)].x, pins.node(slot)->y = after.nodes[size_t(at)].y;
                }
            pinsChanged();
            return true;
        }
        const int hi = hitAt(e.pt);
        if (hi < 0) return false;
        Hit& h = hits_[size_t(hi)];
        if (h.press) {
            dragging_ = hi;
            if (host()) host()->capture(*this, true);
            h.press(e.pt);
            invalidate();
            return true;
        }
        if (h.click) {
            h.click();
            invalidate();
            return true;
        }
        return false;
    }
    case draw::MouseKind::Up:
        if (drag_.on) {
            const bool moved = drag_.moved;
            if (moved) dropWidget();  // (before the capture goes: captureLost ends the drag)
            drag_ = {};
            if (host()) host()->capture(*this, false);
            invalidate();
            return true;
        }
        if (dragging_ >= 0) {
            dragging_ = -1;
            if (host()) host()->capture(*this, false);
            invalidate();
            return true;
        }
        return false;
    case draw::MouseKind::Wheel: {
        const int notches = e.wheel > 0 ? 1 : -1;
        if (const int wi = widgetAt(e.pt); wi >= 0 && !e.exact) {  // the width of a ramp or a choke
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
                const MeleeLink& l = L.links[size_t(w.index)];
                MeleePins::Link p;
                p.slot = w.kind == Widget::Ramp ? 0 : 1;
                if (const MeleePins::Link* old = pins.link(p.slot)) p = *old;
                else p.at = l.at;
                const float lo = w.kind == Widget::Ramp ? 1.0f : 2.0f, hi = w.kind == Widget::Ramp ? 4.0f : 8.0f;
                p.width = std::clamp(l.width + float(notches), lo, hi);
                if (!pins.link(p.slot)) pins.links.push_back(p);
                else *pins.link(p.slot) = p;
                pinsChanged();
                return true;
            }
        }
        if (!e.exact)
            for (const Hit& h : hits_)
                if (h.wheel && h.r.contains(e.pt)) return h.wheel(notches), invalidate(), true;
        const int by = e.exact ? -int(std::lround(e.panY)) : -int(std::lround(double(e.wheel) * scale(96)));
        scroll = std::clamp(scroll + by, 0, std::max(0, height_ - height()));
        invalidate();
        return true;
    }
    default: return false;
    }
}
