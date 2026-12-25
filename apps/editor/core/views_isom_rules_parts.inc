// Tools > Cosmonarchy > Mod terrain mapper (portable, core.inc; research/terrain-builder/STATUS.md; the Custom isom terrain
// editor that used the same view is gone: Cosmonarchy maps use the mod author's terrain rules). The mod's
// isometric terrain rules (stardraft/mods/terrain_rules.h): each mod terrain is a game border (its template: a stand-in
// terrain on a ground) with the mod's tiles in the template's rects. Left: the tileset's terrains (search; New terrain
// from a template, with the game's tiles or empty). Middle: the example, the terrain painted by the real brush on its
// bordering terrain (a NULL half: black, a red frame; a borrowed rect, the game's own tiles:
// a blue frame); under it the target rect large (the game's tiles beside yours) and the checklist: every rect of the
// template by its role (edge N, corner SE top...) with its state. Click a rect, a hole or a checklist row: it is the
// target. Right of the example (or left: the tiles' right-click menu): the tileset's tiles, a tile group a row (16
// subtiles), the column's width dragged at the edge between them; a click puts the tile into the target (2 tiles: both halves, the tile and the next in its row; 1 tile: the half), and a
// done rect hands the target to the next rect with no tile; Up / Down walk the checklist; the tiles scroll to the
// target's row. Ctrl+Z / Ctrl+Y undo
// and redo; Clear all makes every rect NULL; Holes get the game's tiles; Copy from takes another terrain's tiles by
// role; Draft marks a terrain as not checked yet. Load and Save the rules file (.isom); the ISOM terrain rules
// override (Program options > Plugins) uses such a file. Closing with unsaved changes asks Save, Do not save or Cancel.
// Terse texts: a tool for the mod's tile makers (not STE100).

const GameData* cmbwGameData(std::string& err);  // (core/cmbw.inc)
void cmbwApplyTerrainOverride();
bool cmbwIsTerrainOverride(const std::filesystem::path& f);   // (core/cmbw.inc: f is the ISOM terrain rules override in use)
bool cmbwReloadTerrainRules(const std::filesystem::path& f);  // (f is the override in use: the open map loads its rules again)
void shellShowTerrainMapperWindow();  // (the host: the Mod terrain mapper's window, once)
void shellSetTerrainMapperTitle(const std::wstring& title);
void setMessage(const std::wstring& m);  // (the program's status bar)
inline void isomProgramMessage(const std::wstring& m) { setMessage(m); }  // (the view's own setMessage hides it)
void shellSetTerrainOverride(const std::filesystem::path& file);  // (the host: Program options > Plugins' override)
int shellContextMenuAt(draw::View& from, draw::Point at, const std::vector<std::wstring>& items);  // (the host)
bool shellPopupMenuAt(draw::View& from, draw::Point at, std::vector<stardraft::kit::MenuItem> items, const std::wstring& on, stardraft::kit::MenuOptions opts);  // (the host: check items too)

namespace isomrules {

// A header's dropdown: Up and Down do not step it while its list is closed (they are the editor's: the rects,
// the palette), so a pick leaves no trap for the keys.
struct HeaderPick final : stardraft::kit::Dropdown {
    HeaderPick() : Dropdown({}, -1) {}
    bool key(const draw::KeyEvent& e) override {
        if (!listOpen() && (e.key == draw::Key::Up || e.key == draw::Key::Down) && !(e.mods & draw::kAlt)) return false;
        return Dropdown::key(e);
    }
};
// The menu bar: Up and Down go to the editor while no menu is open (the bar keeps the focus after Escape).
struct EditorMenuBar final : stardraft::kit::MenuBar {
    bool key(const draw::KeyEvent& e) override {
        if (openIndex() < 0 && (e.key == draw::Key::Up || e.key == draw::Key::Down) && !e.mods) return false;
        return MenuBar::key(e);
    }
};

using stardraft::terrainrules::Family;
using stardraft::terrainrules::PieceState;
using stardraft::terrainrules::TemplateRect;
using ModTerrain = stardraft::Tileset::ModTerrain;

// A label in title case: each word's first letter capital, but the small words inside ("edge S top 1": "Edge S Top 1").
inline std::wstring titleCase(std::wstring s) {
    static const wchar_t* kSmall[] = {L"a", L"an", L"and", L"as", L"at", L"for", L"in", L"of", L"on", L"or", L"the", L"to", L"vs"};
    for (size_t i = 0; i < s.size();) {
        size_t j = i;
        while (j < s.size() && s[j] != L' ') ++j;
        const std::wstring w = s.substr(i, j - i);
        const bool minor = i > 0 && std::any_of(std::begin(kSmall), std::end(kSmall), [&](const wchar_t* k) { return w == k; });
        if (!minor && j > i && s[i] >= L'a' && s[i] <= L'z') s[i] = wchar_t(s[i] - L'a' + L'A');
        i = j + 1;
    }
    return s;
}
// A tileset's name as the program's lists have it (Jungle World, Ash World).
inline std::wstring tilesetTitle(int e) {
    static const wchar_t* kNames[8] = {L"Badlands", L"Space Platform", L"Installation", L"Ash World", L"Jungle World", L"Desert World", L"Ice World", L"Twilight World"};
    return kNames[e & 7];
}
inline std::wstring familyName(Family f) { return titleCase(widen(stardraft::terrainrules::familyName(f))); }
inline bool isNull(const std::array<uint16_t, 3>& p) { return p[1] == 0 && p[2] == 1; }
// A half with no tile yet (the null tile's subtile: 0 or 1); a piece with one: not done.
inline bool nullHalf(uint16_t v) { return v <= 1; }
inline bool anyNull(const std::array<uint16_t, 3>& p) { return nullHalf(p[1]) || nullHalf(p[2]); }

// A picture of map tiles (SD), as a bitmap (each tile 32 x 32).
inline std::unique_ptr<draw::Bitmap> tilesBitmap(const stardraft::Tileset& ts, const std::vector<uint16_t>& tiles, int w, int h) {
    const stardraft::Sprite s = stardraft::mapTilesPicture(ts, tiles, w, 0, 0, w, h);
    if (s.width <= 0 || s.height <= 0) return nullptr;
    auto b = std::make_unique<draw::Bitmap>(s.width, s.height);
    uint32_t* px = b->pixels();
    for (size_t i = 0; i < size_t(s.width) * size_t(s.height); ++i) {
        const uint8_t* p = &s.rgba[i * 4];
        px[i] = p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | 0xFF000000u;
    }
    b->changed();
    return b;
}

// A terrain's picture for a list (its solid tile; null: none), as the terrain dropdowns show it (also the Ramp and bridge
// mapper's).
inline std::shared_ptr<draw::Bitmap> terrainPicture(const stardraft::Tileset& ts, uint16_t terrain) {
    if (ts.groups.empty()) return nullptr;
    if (const stardraft::Tileset::ModTerrain* m = ts.modTerrain(terrain); m && !m->pieces.empty()) {
        // (a mod's terrain, which the CV5 gives no group: its piece for its stand-in's solid rect (its fill), else its
        // first piece, as the Terrain palette's picture: previews.cpp)
        const int fill = stardraft::solidTileGroup(ts, m->standIn, 0);
        uint16_t v = m->pieces.front()[1];
        for (const auto& p : m->pieces)
            if (int(p[0]) == fill) {
                v = p[1];
                break;
            }
        if (ts.megatileFor(v) > 0) return std::shared_ptr<draw::Bitmap>(tilesBitmap(ts, {v}, 1, 1));
    }
    const int g = stardraft::solidTileGroup(ts, terrain);
    const uint16_t v = g >= 0 ? stardraft::terrainrules::gameTile(ts, uint32_t(g)) : 0;
    return v ? std::shared_ptr<draw::Bitmap>(tilesBitmap(ts, {v}, 1, 1)) : nullptr;
}

// The window's worker thread: the tileset loads and the examples paint there, one job after the other (the window stays
// open and answers meanwhile). It is never stopped: the program's end stops it.
class Worker {
public:
    void post(std::function<void()> f) {
        {
            std::lock_guard<std::mutex> lock(m_);
            if (stopped_) return;
            if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
            jobs_.push_back(std::move(f));
        }
        cv_.notify_one();
    }
    // The program ends: the jobs that wait go, the one that runs ends first (before the window and the game data go).
    void stop() {
        {
            std::lock_guard<std::mutex> lock(m_);
            stopped_ = true, jobs_.clear();
        }
        cv_.notify_one();
        if (thread_.joinable()) thread_.join();
    }

private:
    void run() {
        for (;;) {
            std::function<void()> f;
            {
                std::unique_lock<std::mutex> lock(m_);
                cv_.wait(lock, [this] { return !jobs_.empty() || stopped_; });
                if (stopped_) return;
                f = std::move(jobs_.front());
                jobs_.pop_front();
            }
            f();
        }
    }
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> jobs_;
    std::thread thread_;
    bool stopped_ = false;
};
inline Worker& worker() {
    static Worker w;
    return w;
}

// New Terrain: a small window with the name, the reference (the template: a game border or a terrain to copy) and the
// bordering terrain (each item: its tile, then its name). Enter: Create; Esc: Cancel.
class NewTerrainDialog final : public draw::View {
public:
    NewTerrainDialog(std::vector<stardraft::kit::DropdownItem> models, int model, std::vector<stardraft::kit::DropdownItem> grounds, int ground)
        : create_(L"Create", stardraft::kit::Tone::Primary, [this] { finish(true); }), cancel_(L"Cancel", stardraft::kit::Tone::Normal, [this] { finish(false); }) {
        model_.setItems(std::move(models)), model_.setValue(model);
        ground_.setItems(std::move(grounds)), ground_.setValue(ground);
        for (stardraft::kit::Dropdown* d : {&model_, &ground_})  // (long lists in a small window: 20 rows, past its edge)
            d->searchable = true, d->enterOpens = false, d->listRows = 20, d->listInWindow = false;
        model_.onChange = [this](int v) {
            if (onModel) onModel(v);
        };
        ground_.onChange = [this](int) { autoName(); };
        name_.onChange = [this] { named_ = true; };
        name_.onEnter = [this] { finish(true); };
        name_.onEscape = [this] { finish(false); };
        add(name_, {}), add(model_, {}), add(ground_, {}), add(cancel_, {}), add(create_, {});
        autoName();
    }
    // The template changed (index): the caller sets the bordering terrain to its ground (setGround).
    std::function<void(int)> onModel;
    void setGround(int i) { ground_.setValue(i), autoName(); }
    int model() const { return model_.value(); }
    int ground() const { return ground_.value(); }
    const std::wstring& name() const { return name_.text(); }
    bool created() const { return created_; }
    static draw::Point size() { return {scale(460), scale(200)}; }

    void resized() override {
        const int pad = scale(16), lw = scale(90), fh = scale(stardraft::kit::kFieldH), rowH = scale(36);
        for (int i = 0; i < 3; ++i) {
            const int y = pad + i * rowH;
            draw::View& f = i == 0 ? static_cast<draw::View&>(name_) : i == 1 ? static_cast<draw::View&>(model_) : ground_;
            f.setFrame({pad + lw, y, width() - pad, y + fh});
        }
        const int bw = scale(stardraft::kit::kButtonMinW), bh = scale(stardraft::kit::kButtonH), by = height() - pad - bh;
        cancel_.setFrame({width() - pad - 2 * bw - scale(8), by, width() - pad - bw - scale(8), by + bh});
        create_.setFrame({width() - pad - bw, by, width() - pad, by + bh});
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, name_.focus();  // (the window shows: the keys go to the name)
        const auto& th = stardraft::kit::theme();
        c.fill({0, 0, width(), height()}, th.bg);
        const int pad = scale(16), fh = scale(stardraft::kit::kFieldH), rowH = scale(36);
        const wchar_t* labels[] = {L"Name", L"Reference", L"Bordering"};
        for (int i = 0; i < 3; ++i) c.text({pad, pad + i * rowH, pad + scale(86), pad + i * rowH + fh}, labels[i], th.dim, draw::kMiddle);
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || stardraft::kit::Dropdown::anyListOpen()) return false;
        if (e.key == draw::Key::Enter && !e.mods) return finish(true), true;
        if (e.key == draw::Key::Escape && !e.mods) return finish(false), true;
        return false;
    }

private:
    void autoName() {  // (the name follows the bordering terrain until it is typed)
        if (named_) return;
        const auto& g = ground_.items();
        const int i = ground_.value();
        name_.setText(L"Primary (" + (i >= 0 && i < int(g.size()) ? g[size_t(i)].label : std::wstring()) + L")");
    }
    void finish(bool create) {
        if (create && (model_.value() < 0 || ground_.value() < 0 || name_.text().empty())) return;
        created_ = create;
        if (draw::Host* h = host()) h->closeWindow(*this);
    }
    stardraft::kit::Dropdown model_{{}, -1}, ground_{{}, -1};
    stardraft::kit::TextField name_;
    stardraft::kit::Button create_, cancel_;
    bool named_ = false, created_ = false, focused_ = false;
};

// Duplicate with offset, in a window on one page: the bordering terrain of the copy (a list at the left, each its tile
// and name) and, at the right, every Mod tiles row as Mod tiles shows them (the row's offset from the source's first
// row, its number, its 16 tiles): the source's first edge tile is framed white, and a click on a tile puts the copy's
// first tile there; the copy's edge tiles are the source's moved as far (rows and columns). The name at the bottom.
// Up / Down: the copy a row up or down; Left / Right: the border list or the tiles; Enter: Create; Esc: Cancel. The
// owner draws the tiles (drawTile).
class DuplicateDialog final : public draw::View {
public:
    struct Border {
        std::wstring name;
        uint16_t tile = 0;  // (its picture: a tile of its inside)
    };
    // rows: the Mod tiles rows the source's edge tiles are in (in order); first: its first edge tile; groups: the
    // tileset's rows.
    DuplicateDialog(std::wstring source, std::vector<Border> borders, std::vector<int> rows, uint16_t first, int groups)
        : source_(std::move(source)), borders_(std::move(borders)), rows_(std::move(rows)), first_(first), groups_(std::max(1, groups)),
          create_(L"Create", stardraft::kit::Tone::Primary, [this] { create(); }), cancel_(L"Cancel", stardraft::kit::Tone::Normal, [this] { finish(false); }) {
        name_.onChange = [this] { named_ = true, invalidate(); };
        name_.onEnter = [this] { if (!enterHeld_) create(); };
        name_.onEscape = [this] { finish(false); };
        rowsBar_.onScroll = [this](int pos) { rScroll_ = pos, invalidate(); };
        add(name_, {}), add(cancel_, {}), add(create_, {}), add(rowsBar_, {});
    }
    std::function<void(draw::Canvas&, uint16_t, draw::Rect)> drawTile;
    std::function<std::wstring(int border)> nameFor;  // (the name the copy gets on a border, until one is typed)
    std::function<bool(uint16_t)> isTile;              // (a tile value with a picture)
    void autoName() {
        if (!named_ && nameFor) name_.setText(nameFor(border_)), named_ = false;
    }
    bool created() const { return created_; }
    int border() const { return border_; }
    int offset() const { return d_; }  // (in tiles: 16 a row)
    std::wstring name() const { return name_.text(); }
    static draw::Point size() { return {scale(1000), scale(640)}; }

    void resized() override {
        const int pad = scale(16), bw = scale(stardraft::kit::kButtonMinW), bh = scale(stardraft::kit::kButtonH), fh = scale(stardraft::kit::kFieldH);
        const int by = height() - pad - bh;
        create_.setFrame({width() - pad - bw, by, width() - pad, by + bh});
        cancel_.setFrame({width() - pad - 2 * bw - scale(8), by, width() - pad - bw - scale(8), by + bh});
        name_.setFrame({pad + scale(56), by + (bh - fh) / 2, std::min(cancel_.frame().left - scale(16), pad + scale(56) + scale(380)), by + (bh - fh) / 2 + fh});
        const int top = pad + scale(34), bottom = by - scale(14);
        borders_r_ = {pad, top + scale(24), pad + scale(220), bottom};
        const int sb = scale(stardraft::kit::kScrollBarW);  // (the rows' scroll bar, right of them)
        rows_r_ = {borders_r_.right + scale(16), top + scale(24), std::min(width() - pad - sb, borders_r_.right + scale(16) + scale(96) + 16 * scale(30)), bottom};
        rowsBar_.setFrame({rows_r_.right, rows_r_.top, rows_r_.right + sb, rows_r_.bottom});
        revealBorder(), revealTarget();
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, autoName(), focus();
        const auto& th = stardraft::kit::theme();
        c.fill({0, 0, width(), height()}, th.bg);
        const int pad = scale(16);
        c.text({pad, pad, width() - pad, pad + scale(22)}, L"Duplicate " + source_ + L" with offset", th.text, draw::kMiddle | draw::kEllipsis);
        c.text({borders_r_.left, borders_r_.top - scale(24), borders_r_.right, borders_r_.top - scale(4)}, L"Border", active_ == 0 ? th.text : th.dim, draw::kMiddle);
        c.text({rows_r_.left, rows_r_.top - scale(24), rows_r_.right, rows_r_.top - scale(4)},
               L"Offset: " + offsetText() + L"  \x00b7  white: the source's first tile; click the row of its place in the copy", active_ == 1 ? th.text : th.dim,
               draw::kMiddle | draw::kEllipsis);
        c.text({pad, name_.frame().top, pad + scale(52), name_.frame().bottom}, L"Name", th.dim, draw::kMiddle);
        hits_.clear();
        rowsBar_.setRange(groups_ * cell(), rows_r_.height()), rowsBar_.setPos(rScroll_);
        paintBorders(c), paintRows(c);
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Wheel) {
            if (borders_r_.contains(e.pt)) {
                bScroll_ = std::clamp(bScroll_ - int(e.wheel * float(scale(40))), 0, std::max(0, int(borders_.size()) * rowB() - borders_r_.height()));
                return invalidate(), true;
            }
            if (rows_r_.contains(e.pt)) {  // (the wheel: the list scrolls)
                rScroll_ = std::clamp(rScroll_ - int(e.wheel * float(3 * cell())), 0, std::max(0, groups_ * cell() - rows_r_.height()));
                return invalidate(), true;
            }
            return false;
        }
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (rows_r_.contains(e.pt)) {  // (a tile: the copy's first tile there)
                const int cl = cell(), x = e.pt.x - (rows_r_.left + lw());
                if (x >= 0 && x < 16 * cl) setTarget(rowAt(e.pt.y) * 16 + int(first_) % 16);  // (its row: the first tile's column always)
                return active_ = 1, focus(), invalidate(), true;
            }
            for (const auto& [r, k] : hits_)
                if (r.contains(e.pt) && borders_r_.contains(e.pt)) return active_ = 0, border_ = k, autoName(), focus(), invalidate(), true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (e.key == draw::Key::Enter && !e.mods) enterHeld_ = e.down && e.repeat;
        if (!e.down) return false;
        if (e.key == draw::Key::Enter && !e.mods) return e.repeat ? true : (create(), true);
        if (e.key == draw::Key::Escape && !e.mods) return finish(false), true;
        if (!e.mods && (e.key == draw::Key::Up || e.key == draw::Key::Down)) {
            const int d = e.key == draw::Key::Up ? -1 : 1;
            if (active_ == 0 && !borders_.empty()) border_ = std::clamp(border_ + d, 0, int(borders_.size()) - 1), autoName(), revealBorder(), invalidate();
            if (active_ == 1) setTarget(int(first_) + d_ + 16 * d);
            return true;
        }
        if (!e.mods && (e.key == draw::Key::Left || e.key == draw::Key::Right)) return active_ = e.key == draw::Key::Left ? 0 : 1, invalidate(), true;
        return false;
    }

private:
    int rowB() const { return scale(32); }
    int lw() const { return scale(96); }
    int cell() const { return std::clamp((rows_r_.width() - scale(100)) / 16, scale(12), scale(30)); }
    std::wstring offsetText() const {  // ("+48 rows", "+2 rows, -3 columns")
        auto num = [](int v, const wchar_t* one, const wchar_t* many) { return (v > 0 ? L"+" : L"") + std::to_wstring(v) + L" " + (std::abs(v) == 1 ? one : many); };
        const int t = int(first_) + d_, rowsOff = t / 16 - int(first_) / 16, cols = t % 16 - int(first_) % 16;
        if (!cols) return num(rowsOff, L"row", L"rows");
        return num(rowsOff, L"row", L"rows") + L", " + num(cols, L"column", L"columns");
    }
    void setTarget(int t) {  // (the copy's first tile at tile value t)
        if (t < 16 || t >= groups_ * 16) return;
        d_ = t - int(first_), revealTarget(), invalidate();
    }
    void revealTarget() {
        if (rows_r_.height() <= 0) return;
        const int top = ((int(first_) + d_) / 16) * cell();
        if (top < rScroll_ || top + cell() > rScroll_ + rows_r_.height()) rScroll_ = top - rows_r_.height() / 3;
        rScroll_ = std::clamp(rScroll_, 0, std::max(0, groups_ * cell() - rows_r_.height()));
    }
    int rowAt(int y) const { return (y - rows_r_.top + rScroll_) / std::max(1, cell()); }
    void revealBorder() {
        if (borders_r_.height() <= 0 || border_ < 0) return;
        const int top = border_ * rowB();
        if (top < bScroll_) bScroll_ = top;
        if (top + rowB() > bScroll_ + borders_r_.height()) bScroll_ = top + rowB() - borders_r_.height();
    }
    void paintBorders(draw::Canvas& c) {
        const auto& th = stardraft::kit::theme();
        c.fill(borders_r_, th.panel);
        c.pushClip(borders_r_);
        const int t = rowB() - scale(8);
        for (size_t k = 0; k < borders_.size(); ++k) {
            const int y = borders_r_.top + int(k) * rowB() - bScroll_;
            if (y + rowB() < borders_r_.top || y > borders_r_.bottom) continue;  // (in view only)
            const draw::Rect r{borders_r_.left, y, borders_r_.right, y + rowB()};
            if (int(k) == border_) c.fill(r, th.ctl);
            if (drawTile) drawTile(c, borders_[k].tile, {r.left + scale(6), y + scale(4), r.left + scale(6) + t, y + scale(4) + t});
            c.text({r.left + scale(12) + t, y, r.right - scale(4), r.bottom}, borders_[k].name, th.text, draw::kMiddle | draw::kEllipsis);
            if (int(k) == border_) c.frame(r, active_ == 0 ? th.accent : th.border, scale(2));
            hits_.push_back({r, int(k)});
        }
        if (borders_.empty()) c.text(borders_r_, L"No other bordering terrain.", th.dim, draw::kMiddle | draw::kCenter);
        c.popClip();
    }
    void paintRows(draw::Canvas& c) {
        const auto& th = stardraft::kit::theme();
        c.fill(rows_r_, th.panel);
        c.pushClip(rows_r_);
        const int cl = cell(), x0 = rows_r_.left, firstRow = int(first_) / 16;
        const std::set<int> src(rows_.begin(), rows_.end());
        auto cellRect = [&](int v) {
            const int y = rows_r_.top + (v / 16) * cl - rScroll_, x = x0 + lw() + (v % 16) * cl;
            return draw::Rect{x, y, x + cl, y + cl};
        };
        for (int g = std::max(0, rScroll_ / cl); g < groups_ && g * cl - rScroll_ < rows_r_.height(); ++g) {
            const int y = rows_r_.top + g * cl - rScroll_;
            if (src.count(g)) c.fill({x0, y, x0 + scale(4), y + cl}, 0xFFFFFF);  // (a row of the source's edge tiles)
            const int off = g - firstRow;
            c.text({x0 + scale(8), y, x0 + scale(52), y + cl}, (off > 0 ? L"+" : L"") + std::to_wstring(off), off ? th.dim : th.text, draw::kMiddle | draw::kRight);
            c.text({x0 + scale(54), y, x0 + lw() - scale(4), y + cl}, std::to_wstring(g), th.dim, draw::kMiddle | draw::kRight);
            for (int k = 0; k < 16; ++k) {
                const uint16_t v = uint16_t(g * 16 + k);
                const draw::Rect r = cellRect(v);
                if (drawTile && g > 0 && (!isTile || isTile(v))) drawTile(c, v, r);
                else c.fill(r, 0x000000);
            }
        }
        // (the first tile's row: a white bar; the copy's: a blue one; the first tile itself framed in each)
        const draw::Rect a = cellRect(first_), b = cellRect(int(first_) + d_);
        const int gx0 = x0 + lw() - 1, gx1 = x0 + lw() + 16 * cl + 1;
        c.frame({gx0, a.top - 1, gx1, a.bottom + 1}, 0xFFFFFF, std::max(2, scale(2)));
        c.frame({a.left, a.top, a.right, a.bottom}, 0xFFFFFF, 1);
        if (d_) {
            c.frame({gx0, b.top - 1, gx1, b.bottom + 1}, th.accent, std::max(2, scale(3)));
            c.frame({b.left, b.top, b.right, b.bottom}, th.accent, 1);
        }
        c.popClip();
    }
    void create() {
        if (border_ < 0 || border_ >= int(borders_.size()) || name_.text().empty()) return;
        finish(true);
    }
    void finish(bool ok) {
        created_ = ok;
        if (draw::Host* h = host()) h->closeWindow(*this);
    }
    std::wstring source_;
    std::vector<Border> borders_;
    std::vector<int> rows_;
    uint16_t first_ = 16;
    int groups_ = 1, d_ = 0;
    int border_ = 0, bScroll_ = 0, rScroll_ = 0, active_ = 1;
    draw::Rect borders_r_{0, 0, 0, 0}, rows_r_{0, 0, 0, 0};
    std::vector<std::pair<draw::Rect, int>> hits_;
    stardraft::kit::TextField name_;
    stardraft::kit::Button create_, cancel_;
    stardraft::kit::ScrollBar rowsBar_;
    bool named_ = false, created_ = false, enterHeld_ = false, focused_ = false;
};

// The game borders' archetypes (research/terrain-builder/archetypes): borders that tile the same way in every tileset
// (the same rects, each with the same corner shapes and cliff row, both ways round), 1 to 9. {tileset, ground, terrain,
// archetype}; made by archetypes/group.py from the probe's borders list.
struct ArchetypeOf {
    uint8_t era;
    uint16_t ground, terrain;
    uint8_t k;
};
inline constexpr ArchetypeOf kArchetypes[] = {
    {0, 1, 6, 1}, {3, 2, 4, 1}, {3, 5, 7, 1}, {4, 1, 6, 1}, {4, 4, 5, 1}, {4, 4, 7, 1}, {4, 9, 10, 1}, {4, 9, 11, 1},
    {5, 1, 6, 1}, {5, 4, 5, 1}, {5, 4, 7, 1}, {5, 9, 10, 1}, {5, 9, 11, 1}, {6, 1, 6, 1}, {6, 4, 5, 1}, {6, 4, 7, 1},
    {6, 9, 10, 1}, {6, 9, 11, 1}, {7, 1, 6, 1}, {7, 4, 5, 1}, {7, 4, 7, 1}, {7, 9, 10, 1}, {7, 9, 11, 1}, {0, 1, 4, 2},
    {0, 1, 9, 2}, {0, 2, 7, 2}, {4, 1, 13, 2}, {5, 1, 13, 2}, {6, 1, 13, 2}, {7, 1, 13, 2}, {4, 1, 4, 2}, {4, 2, 9, 2},
    {5, 1, 4, 2}, {5, 2, 9, 2}, {6, 1, 4, 2}, {6, 2, 9, 2}, {7, 1, 4, 2}, {7, 2, 9, 2}, {0, 1, 5, 3}, {1, 2, 8, 3},
    {1, 2, 11, 3}, {1, 2, 14, 3}, {1, 4, 12, 3}, {2, 1, 4, 3}, {2, 1, 6, 3}, {2, 2, 5, 3}, {3, 2, 3, 3}, {3, 2, 8, 3},
    {3, 5, 6, 3}, {0, 5, 8, 4}, {1, 2, 13, 4}, {4, 4, 8, 4}, {4, 9, 12, 4}, {5, 4, 8, 4}, {5, 9, 12, 4}, {6, 4, 8, 4},
    {6, 9, 12, 4}, {7, 4, 8, 4}, {7, 9, 12, 4}, {3, 2, 5, 4}, {0, 1, 3, 5}, {1, 2, 9, 5}, {1, 2, 10, 5}, {4, 1, 3, 5},
    {5, 1, 3, 5}, {6, 1, 3, 5}, {7, 1, 3, 5}, {2, 1, 7, 6}, {2, 2, 3, 7}, {0, 1, 2, 8}, {1, 1, 2, 8}, {1, 2, 4, 8},
    {3, 1, 2, 8}, {4, 1, 2, 8}, {5, 1, 2, 8}, {6, 1, 2, 8}, {7, 1, 2, 8}, {2, 1, 2, 9}
};
inline std::wstring archetypeName(int k) {
    static const wchar_t* kNames[] = {L"Other", L"Patch", L"Field", L"Hard edge", L"Raised wall", L"Sunken wall", L"Pit wall", L"Roof wall", L"Cliff", L"Tall cliff"};
    return kNames[k >= 0 && k <= 9 ? k : 0];
}
// The archetype of a game border (its ground and terrain, either way round) in a tileset; 0: none known.
inline int archetypeOf(int era, uint16_t ground, uint16_t terrain) {
    for (const ArchetypeOf& a : kArchetypes)
        if (a.era == era && ((a.ground == ground && a.terrain == terrain) || (a.ground == terrain && a.terrain == ground))) return a.k;
    return 0;
}

// A game border in the New terrain page: its tileset and terrains (isometric terrain ids).
struct ArchetypeThumb {
    int era = -1;
    uint16_t ground = 0, terrain = 0;
};
// A reversed template: a border seen from its ground's side (Substructure on Floor), for a terrain that no game border
// puts on another (a tileset's bottom terrain: Substructure); its tileset has no border of it, so it is always made
// from its own tileset's tiles (a foreign template).
inline bool reversedTemplate(int era, uint16_t ground, uint16_t terrain) {
    const IsomTerrainTable* game = IsomTerrainTable::forEra(uint16_t(era));
    if (!game) return false;
    bool fwd = false, back = false;
    for (const auto& pr : game->pairs()) fwd = fwd || (pr.a == ground && pr.b == terrain), back = back || (pr.a == terrain && pr.b == ground);
    return back && !fwd;
}
inline bool reversedTemplate(const ArchetypeThumb& a) { return reversedTemplate(a.era, a.ground, a.terrain); }
// The New terrain page's templates of tileset e: each game border, then each border of a bottom terrain reversed.
inline std::vector<ArchetypeThumb> templatesOf(int e) {
    std::vector<ArchetypeThumb> out;
    const IsomTerrainTable* game = IsomTerrainTable::forEra(uint16_t(e));
    if (!game) return out;
    std::set<uint16_t> upper;
    for (const auto& pr : game->pairs())
        if (game->isTerrain(pr.a) && game->isTerrain(pr.b)) out.push_back({e, pr.a, pr.b}), upper.insert(pr.b);
    for (const auto& pr : game->pairs())
        if (game->isTerrain(pr.a) && game->isTerrain(pr.b) && !upper.count(pr.a)) out.push_back({e, pr.b, pr.a});
    return out;
}

// The Mod terrain mapper's New terrain page, in the place of the terrain canvas: the tileset, the template (every game
// border of every tileset, searchable, each painted with the same strokes; its archetype, rects and room for random
// variants under it), the border (the bordering terrain) and the name (the border's name is added in parentheses).
// A click picks a template (onPick); Create (onCreate) or Cancel (onCancel). The owner gives the pictures (pic), each
// template's line (info: empty when it has none yet), which templates the tileset can use (available) and the summary.
class ArchetypePage final : public draw::View {
public:
    ArchetypePage()
        : create_(L"Create", stardraft::kit::Tone::Primary, [this] { if (onCreate) onCreate(); }),
          cancel_(L"Cancel", stardraft::kit::Tone::Normal, [this] { if (onCancel) onCancel(); }) {
        std::vector<stardraft::kit::DropdownItem> eras;
        for (int e = 0; e < 8; ++e) eras.push_back({tilesetTitle(e)});
        era_.setItems(eras), era_.setValue(0);
        era_.onChange = [this](int e) { if (onTileset) onTileset(e); };
        search_.setPlaceholder(L"Search templates: tileset, terrain, archetype");
        search_.onChange = [this] { scroll_ = 0, invalidate(); };
        search_.onEscape = [this] { if (onCancel) onCancel(); };
        ground_.searchable = true, ground_.listRows = 20;
        ground_.onChange = [this](int v) {
            groundSet_ = true, invalidate();
            if (onGround) onGround(v);
        };
        name_.onChange = [this] { named_ = true, invalidate(); };
        name_.onEnter = [this] { if (onCreate) onCreate(); };
        name_.onEscape = [this] { if (onCancel) onCancel(); };
        for (draw::View* v : std::initializer_list<draw::View*>{&era_, &search_, &ground_, &name_, &cancel_, &create_}) add(*v, {});
    }
    std::function<std::shared_ptr<draw::Bitmap>(const ArchetypeThumb&)> pic;
    std::function<std::wstring(const ArchetypeThumb&)> info;
    std::function<bool(const ArchetypeThumb&)> available;
    std::function<void(int)> onTileset;
    std::function<void(int)> onGround;  // (the border changed: its index, by hand or as a pick suggests)
    std::function<void(const ArchetypeThumb&)> onPick;
    std::function<void()> onCreate, onCancel;

    // Shown again: no template picked, the name follows the template, the list at its top (made here the first time:
    // the game's tables are read then, not when the program starts).
    void reset() {
        if (all_.empty())
            for (int e = 0; e < 8; ++e)
                for (const ArchetypeThumb& a : templatesOf(e)) all_.push_back(a);
        named_ = groundSet_ = false, sel_ = -1, scroll_ = 0, summary_.clear(), search_.setText(L""), name_.setText(L"");
        invalidate();
    }
    void setEra(int e) { era_.setValue(e), invalidate(); }
    void setGrounds(std::vector<stardraft::kit::DropdownItem> items, int v) { ground_.setItems(std::move(items)), ground_.setValue(v), groundSet_ = false, invalidate(); }
    // The template's own border, until one is picked by hand.
    void suggestGround(int v) {
        if (groundSet_) return;
        ground_.setValue(v), invalidate();
        if (onGround) onGround(v);
    }
    void setSummary(std::wstring s) { summary_ = std::move(s), invalidate(); }
    const std::wstring& summary() const { return summary_; }
    bool pickTest(const ArchetypeThumb& a) {  // (a snapshot's: that template picked)
        for (size_t k = 0; k < all_.size(); ++k)
            if (all_[k].era == a.era && all_[k].ground == a.ground && all_[k].terrain == a.terrain) return pick(int(k)), true;
        return false;
    }
    void setGroundTest(int v) {  // (a snapshot's: the border picked as by hand)
        ground_.setValue(v), groundSet_ = true;
        if (onGround) onGround(v);
    }
    void clearPick() { sel_ = -1, summary_.clear(), invalidate(); }
    bool picked() const { return sel_ >= 0; }
    int ground() const { return ground_.value(); }
    // The name: what is typed (else the template's terrain), then the border's name in parentheses.
    std::wstring name() const {
        std::wstring base = name_.text();
        if (base.empty() && sel_ >= 0)
            if (const IsomTerrainTable* t = IsomTerrainTable::forEra(uint16_t(all_[size_t(sel_)].era))) base = widen(t->terrainName(all_[size_t(sel_)].terrain));
        const auto& g = ground_.items();
        const int i = ground_.value();
        return base.empty() ? std::wstring() : base + (i >= 0 && i < int(g.size()) ? L" (" + g[size_t(i)].label + L")" : std::wstring());
    }
    void focusSearch() { search_.focus(); }
    // A pick as a click makes it (a snapshot's): tileset e's template whose terrain is named n.
    bool pickTestName(int e, const std::wstring& n) {
        for (size_t i = 0; i < all_.size(); ++i)
            if (const IsomTerrainTable* t = IsomTerrainTable::forEra(uint16_t(e)); all_[i].era == e && t && widen(t->terrainName(all_[i].terrain)) == n) return pick(int(i)), true;
        return false;
    }
    // A pick as a click makes it (a snapshot's): tileset e's first template of archetype k.
    bool pickTest(int k, int e) {
        for (size_t i = 0; i < all_.size(); ++i)
            if (all_[i].era == e && archetypeOf(e, all_[i].ground, all_[i].terrain) == k) return pick(int(i)), true;
        return false;
    }

    void resized() override {
        const int pad = scale(16), lw = scale(84), fh = scale(stardraft::kit::kFieldH), rowH = scale(36);
        const int top = pad + scale(30);
        era_.setFrame({pad + lw, top, std::min(width() - pad, pad + lw + scale(220)), top + fh});
        search_.setFrame({pad + lw, top + rowH, std::min(width() - pad, pad + lw + scale(420)), top + rowH + fh});
        const int bw = scale(stardraft::kit::kButtonMinW), bh = scale(stardraft::kit::kButtonH), by = height() - pad - bh;
        cancel_.setFrame({width() - pad - 2 * bw - scale(8), by, width() - pad - bw - scale(8), by + bh});
        create_.setFrame({width() - pad - bw, by, width() - pad, by + bh});
        const int nameY = by - scale(34) - fh, groundY = nameY - rowH;
        ground_.setFrame({pad + lw, groundY, std::min(width() - pad, pad + lw + scale(320)), groundY + fh});
        name_.setFrame({pad + lw, nameY, std::min(width() - pad, pad + lw + scale(320)), nameY + fh});
        list_ = {pad, top + 2 * rowH, width() - pad, groundY - scale(10)};
        reveal();
    }
    void paint(draw::Canvas& c) override {
        const auto& th = stardraft::kit::theme();
        c.fill({0, 0, width(), height()}, th.bg);
        const int pad = scale(16), fh = scale(stardraft::kit::kFieldH);
        c.text({pad, pad, width() - pad, pad + scale(24)}, L"New terrain", th.text, draw::kMiddle);
        auto label = [&](const draw::View& f, const wchar_t* t) { c.text({pad, f.frame().top, pad + scale(80), f.frame().top + fh}, t, th.dim, draw::kMiddle); };
        label(era_, L"Tileset"), label(search_, L"Template"), label(ground_, L"Border"), label(name_, L"Name");
        if (const std::wstring full = name(); !full.empty())  // (the name the terrain gets)
            c.text({name_.frame().right + scale(10), name_.frame().top, width() - pad, name_.frame().bottom}, L"\x2192  " + full, th.dim, draw::kMiddle | draw::kEllipsis);
        c.fill(list_, th.panel);
        c.pushClip(list_);
        layoutCards();
        for (const Card& k : cards_) {
            const draw::Rect r{k.r.left, k.r.top - scroll_, k.r.right, k.r.bottom - scroll_};
            if (r.bottom < list_.top || r.top > list_.bottom) continue;
            if (k.header >= 0) {
                c.text({r.left, r.top, list_.right - scale(8), r.bottom}, tilesetTitle(k.header) + (k.header == era_.value() ? L"  \x00b7  this tileset" : L""),
                       k.header == era_.value() ? th.accentBright : th.text, draw::kMiddle);
                continue;
            }
            const ArchetypeThumb& a = all_[size_t(k.entry)];
            const bool on = !available || available(a);
            const draw::Rect pr{r.left, r.top, r.right, r.top + thumbH()};
            if (auto b = pic ? pic(a) : nullptr) c.bitmap(*b, {0, 0, b->width(), b->height()}, pr, true, on ? 255 : 100);
            else c.fill(pr, th.ctl);
            if (k.entry == sel_) {
                const int w = scale(3);
                c.fill({pr.left - w, pr.top - w, pr.right + w, pr.top}, th.accent), c.fill({pr.left - w, pr.bottom, pr.right + w, pr.bottom + w}, th.accent);
                c.fill({pr.left - w, pr.top, pr.left, pr.bottom}, th.accent), c.fill({pr.right, pr.top, pr.right + w, pr.bottom}, th.accent);
            } else if (k.entry == hover_ && on)
                c.fill({pr.left, pr.bottom - scale(2), pr.right, pr.bottom}, th.borderHot);
            const IsomTerrainTable* tt = IsomTerrainTable::forEra(uint16_t(a.era));
            const std::wstring what = tt ? widen(tt->terrainName(a.terrain)) + L" on " + widen(tt->terrainName(a.ground)) : std::wstring();
            c.text({r.left, pr.bottom + scale(2), r.right, pr.bottom + scale(19)}, what, on ? th.text : th.dim, draw::kMiddle | draw::kEllipsis);
            c.text({r.left, pr.bottom + scale(19), r.right, pr.bottom + scale(36)}, info ? info(a) : std::wstring(), th.dim, draw::kMiddle | draw::kEllipsis);
        }
        if (cards_.empty())
            c.text({list_.left + scale(12), list_.top + scale(12), list_.right, list_.top + scale(40)}, L"No template matches the search.", th.dim, draw::kMiddle);
        c.popClip();
        c.text({pad, height() - pad - scale(stardraft::kit::kButtonH), create_.frame().left - scale(150), height() - pad},
               summary_.empty() ? std::wstring(L"Pick a template") : summary_, summary_.empty() ? th.dim : th.text, draw::kMiddle | draw::kEllipsis);
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Wheel && list_.contains(e.pt)) {
            if (e.horizontal) return true;
            scroll_ = std::clamp(scroll_ - int(draw::wheelDistance(e, float(scale(60)))), 0, std::max(0, contentH_ - list_.height()));
            invalidate();
            return true;
        }
        const int at = hit(e.pt);
        if (e.kind == draw::MouseKind::Move) {
            if (at != hover_) hover_ = at, invalidate();
            return false;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && at >= 0) {
            if (!available || available(all_[size_t(at)])) pick(at);
            return true;
        }
        return e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::Up || e.kind == draw::MouseKind::DoubleClick;  // (the page's: not the editor's under it)
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.mods || stardraft::kit::Dropdown::anyListOpen()) return false;
        if (e.key == draw::Key::Escape) return onCancel ? (onCancel(), true) : false;
        if (e.key == draw::Key::Enter) return onCreate ? (onCreate(), true) : false;
        return false;
    }

private:
    struct Card {
        draw::Rect r;     // (in the list's content: scroll_ not taken off)
        int header = -1;  // (a tileset's heading: its era)
        int entry = -1;   // (a template: an index of all_)
    };
    static int thumbW() { return scale(150); }
    static int thumbH() { return scale(75); }
    bool matches(const ArchetypeThumb& a, const std::wstring& q) const {
        if (q.empty()) return true;
        const IsomTerrainTable* tt = IsomTerrainTable::forEra(uint16_t(a.era));
        std::wstring n = tilesetTitle(a.era) + L" " + archetypeName(archetypeOf(a.era, a.ground, a.terrain)) +
                         (tt ? L" " + widen(tt->terrainName(a.terrain)) + L" on " + widen(tt->terrainName(a.ground)) : std::wstring());
        std::transform(n.begin(), n.end(), n.begin(), ::towlower);
        return n.find(q) != std::wstring::npos;
    }
    // The cards: each tileset's heading (this tileset first), then its templates in rows; only those the search finds.
    void layoutCards() {
        cards_.clear();
        std::wstring q = search_.text();
        std::transform(q.begin(), q.end(), q.begin(), ::towlower);
        const int gap = scale(10), tw = thumbW(), ch = thumbH() + scale(40), headH = scale(28);
        const int perRow = std::max(1, (list_.width() - scale(16) + gap) / (tw + gap));
        int y = list_.top + scale(6);
        std::vector<int> order = {era_.value()};
        for (int e = 0; e < 8; ++e)
            if (e != era_.value()) order.push_back(e);
        for (int e : order) {
            std::vector<int> in;
            for (size_t i = 0; i < all_.size(); ++i)
                if (all_[i].era == e && matches(all_[i], q)) in.push_back(int(i));
            if (in.empty()) continue;
            cards_.push_back({{list_.left + scale(8), y, list_.right, y + headH}, e, -1}), y += headH;
            for (size_t k = 0; k < in.size(); ++k) {
                const int col = int(k) % perRow, line = int(k) / perRow;
                const int x = list_.left + scale(8) + col * (tw + gap), cy = y + line * (ch + gap);
                cards_.push_back({{x, cy, x + tw, cy + ch}, -1, in[k]});
            }
            y += int((in.size() + size_t(perRow) - 1) / size_t(perRow)) * (ch + gap) + scale(6);
        }
        contentH_ = y - list_.top;
        scroll_ = std::clamp(scroll_, 0, std::max(0, contentH_ - list_.height()));
    }
    int hit(draw::Point pt) const {
        if (!list_.contains(pt)) return -1;
        for (const Card& k : cards_)
            if (k.entry >= 0 && pt.x >= k.r.left && pt.x < k.r.right && pt.y + scroll_ >= k.r.top && pt.y + scroll_ < k.r.bottom) return k.entry;
        return -1;
    }
    void reveal() {  // (the picked card in view)
        layoutCards();
        for (const Card& k : cards_)
            if (k.entry >= 0 && k.entry == sel_ && (k.r.top < list_.top + scroll_ || k.r.bottom > list_.top + scroll_ + list_.height()))
                scroll_ = std::clamp(k.r.top - list_.top - scale(30), 0, std::max(0, contentH_ - list_.height()));
    }
    void pick(int i) {
        sel_ = i;
        reveal(), invalidate();
        if (onPick) onPick(all_[size_t(i)]);
    }
    stardraft::kit::Dropdown era_{{}, -1}, ground_{{}, -1};
    stardraft::kit::TextField search_, name_;
    stardraft::kit::Button create_, cancel_;
    std::vector<ArchetypeThumb> all_;
    std::vector<Card> cards_;
    draw::Rect list_{0, 0, 0, 0};
    std::wstring summary_;
    int sel_ = -1, hover_ = -1, scroll_ = 0, contentH_ = 0;
    bool named_ = false, groundSet_ = false;
};

}  // namespace isomrules

// Go to group's field: while `passCtrl` says so (Rectangle match), the mapper's Ctrl keys (Ctrl+A accept, Ctrl+Shift+A
// accept all, Ctrl+F, Ctrl+Shift+K) are the window's, not the field's (GitHub #302: after a group number was typed,
// Ctrl+A selected the field's text).
class MapperRowField final : public stardraft::kit::TextField {
public:
    std::function<bool()> passCtrl;
    bool key(const draw::KeyEvent& e) override {
        const bool mapperKey = e.key == static_cast<draw::Key>('A') || e.key == static_cast<draw::Key>('F') || e.key == static_cast<draw::Key>('K');
        if (e.down && (e.mods & draw::kCtrl) && mapperKey && passCtrl && passCtrl()) return false;  // (to the window: IsomRulesView::key)
        return TextField::key(e);
    }
    bool mouse(const draw::MouseEvent& e) override {  // (the first click takes the whole text, so typing replaces it)
        if (e.kind == draw::MouseKind::Down && e.button == 0 && !hasFocus()) fresh_ = true;
        const bool took = TextField::mouse(e);
        if (e.kind == draw::MouseKind::Up && std::exchange(fresh_, false) && !model().hasSelection()) model().selectAll(), invalidate();
        return took;
    }

private:
    bool fresh_ = false;
};
