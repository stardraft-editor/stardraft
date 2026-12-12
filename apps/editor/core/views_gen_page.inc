// The Generate map page (portable, core.inc; docs/spec/terrain.md TER-85 to TER-96; research section 6c): the Melee
// template's controls in groups (each value a slider with a number box: type it, or the wheel or the arrows step it;
// 0, 50 and 100 of rush, openness and height are the corpus percentiles), the land's shape, the seed row (the seed code, Copy, Generate again, Back,
// Forward), the Advanced settings (closed), and a large live preview with widgets for the layout's large features: each
// player's main (drag; its size handle), the natural and the other bases (drag; double-click on the preview adds one,
// right-click removes one), the main's ramp and the natural's choke (drag round their edge; the wheel sets their width),
// and the symmetry's middle (a click: the next symmetry). A moved or set widget is pinned: Generate again and a new seed
// keep it (right-click unpins it; Unpin all). A drag to a place that breaks a rule snaps to the nearest valid place and
// says why. The preview is made on a worker thread; Create makes the same map (with doodads) in a tab of its own.
// The host (sdl_new_page.inc) makes the map and switches the page.

#include <atomic>
#include <climits>
#include <map>
#include <mutex>
#include <set>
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
    // A map file chosen by the user ("": none): Learned's Add map.
    virtual std::wstring pickMapFile() { return {}; }
    // An image file chosen by the user ("": none): the Image type's Select image.
    virtual std::wstring pickImageFile() { return {}; }
    // A map file's small picture (as the start page's recent maps; nullptr until it is made) and its details.
    virtual draw::Bitmap* mapPicture(const std::filesystem::path&) { return nullptr; }
    virtual std::wstring mapDetails(const std::filesystem::path&) { return {}; }
};

inline float genpageDist(float ax, float ay, float bx, float by) { return std::hypot(ax - bx, ay - by); }
// Player 0's node of `slot` (a scenario: the node of `slot`, whoever's it is; -1 none).
inline int slotNode(const MeleeLayout& L, int slot) {
    if (L.symmetry != MeleeSymmetry::None) return L.nodeOf(0, slot);
    for (size_t i = 0; i < L.nodes.size(); ++i)
        if (L.nodes[i].slot == slot) return int(i);
    return -1;
}

namespace genpage {

// A control's named steps: the label shown, the value, and the tip (the numbers the step stands for).
struct Step {
    const wchar_t* label;
    int value;
    const wchar_t* tip;
};
const Step kWaterPlace[] = {{L"Lakes", 0, L"Lakes away from the bases"}, {L"Coast", 1, L"Water along the map's edge"}};
// The base of the map (step 1, beside the title; TER-114): Noise (0: terrain layers), Image (5), Remix (3: other maps) or
// Blank (6: the ground alone). Noise and Blank take features (step 2).
const Step kBases[] = {{L"Noise", 0, L"Terrain layers of random shapes"},
                       {L"Image", 5, L"The light and dark parts, or the colors, of an image"},
                       {L"Remix", 3, L"A new map that looks like another map"},
                       {L"Blank", 6, L"The ground alone"}};
const UiIcon kBaseIcons[] = {UiIcon::Terrain, UiIcon::DatImages, UiIcon::Remix, UiIcon::New};  // (Remix: the Remix brush's icon)
// The features (step 2, Noise and Blank): where the bases or areas are.
const Step kLayouts[] = {{L"Melee", 0, L"Start locations in parts that are the same for each player (a symmetry), each with a main and a natural"},
                         {L"Scenario", 1, L"No symmetry: start locations and bases spread over the map, paths with chokes, high ground beside them"},
                         {L"RPG", 2, L"Areas joined by corridors (fields, highlands, lakes or islands), with towns; the players start together"},
                         {L"None", 4, L"The base alone; bases round the map if you want them"}};
// The base of a kind: Noise (0) or Blank (6) for the features' kinds, else the kind.
inline int wayOf(int kind, bool blank = false) { return kind == 3 || kind == 5 ? kind : blank ? 6 : 0; }
// A layer's sizes (MeleeSettings::Layer::size): the tips; the page draws them as dots of growing size.
const wchar_t* const kLayerSizeTips[5] = {L"Tiny shapes (about 6 tiles)", L"Small shapes (about 12 tiles)", L"Medium shapes (about 24 tiles)",
                                          L"Large shapes (about 48 tiles)", L"Huge shapes (about 96 tiles)"};
const Step kShapeSymmetry[] = {{L"None", 0, L"No symmetry"}, {L"Mirror", 1, L"The map is mirrored"}, {L"Turn 180\x00B0", 4, L"The map is turned 180 degrees round its middle (2 players)"}};
const Step kMirrors[] = {{L"Left-right", 1, L"Mirror left and right"}, {L"Top-bottom", 2, L"Mirror top and bottom"}, {L"Both", 3, L"Mirror both ways (4 players)"}};
const Step kBasesOn[] = {{L"Low ground", 0, L""}, {L"High ground", 1, L""}};
const Step kSmallest[] = {{L"Diamond", 0, L"Shapes of whole diamonds, as the smallest brush of the isometric tool paints"},
                          {L"Half diamond", 1, L"Thin ridges and spurs and one-step rims are possible"}};
const Step kImageRead[] = {{L"Light and dark", 0, L"Dark parts are water, light parts are high ground, the rest is ground"},
                           {L"Colors", 1, L"Blue is water, white or light gray is high ground, the other colors are ground"}};
const Step kImageMake[] = {{L"Isometric terrain", 0, L"Water, ground and high ground with their edges: the map can be edited as usual"},
                           {L"Tiles", 1, L"Each tile is the tileset's tile with the nearest colors: no edges, no isometric terrain"}};
const Step kImageMatch[] = {{L"Colors", 0, L"The tiles nearest to the image's colors"},
                            {L"Light and saturation", 1, L"The tiles as light and as gray or colorful as the image, in any hue"}};
const Step kImageFit[] = {{L"Stretch", 0, L"All of the image, stretched to the map"}, {L"Crop", 1, L"The middle square of the image"}};
const Step kWorlds[] = {{L"Fields", 0, L"Land areas with water between them"}, {L"Islands", 1, L"Each area an island in the sea, joined by causeways"}};
// Remix: the terrain of the result (MeleeSettings::remixIsom).
const Step kRemixTerrain[] = {{L"Isometric", 0, L"Terrain that the terrain brush can edit, in the map's look"},
                              {L"Map's tiles", 1, L"The map's own tiles, also those that are not isometric terrain. No isometric terrain."}};
// Remix with the map's own tiles: keep the map's layout or mix its parts (MeleeSettings::remixKeepLayout).
const Step kRemixLayouts[] = {{L"Keep", 1, L"The new map has the map's water, levels and cliffs at the same places, with new tiles"},
                               {L"Mix", 0, L"The new map has parts of the map at random places: a new layout each time"}};

// The players' colors (the preview's starts and widgets).
const COLORREF kPlayerColor[8] = {RGB(244, 4, 4),   RGB(12, 72, 204),  RGB(44, 180, 148), RGB(136, 64, 156),
                                  RGB(248, 140, 20), RGB(112, 48, 20), RGB(204, 224, 208), RGB(252, 252, 56)};

// A base that no player owns (about as near another player's main as its own): the neutral color.
const COLORREF kNeutralColor = RGB(170, 170, 170);
inline bool neutralBase(const MeleeLayout& L, const MeleeNode& n) {
    if (n.kind != MeleeNode::Base) return false;
    float own = 1e9f, other = 1e9f;
    for (const MeleeNode& m : L.nodes)
        if (m.kind == MeleeNode::Main) {
            const float d = genpageDist(n.x, n.y, m.x, m.y);
            float& to = m.player == n.player ? own : other;
            to = std::min(to, d);
        }
    return other < own * 1.15f;
}
inline COLORREF nodeColor(const MeleeLayout& L, const MeleeNode& n) {
    // (an RPG's area middles and its other towns: no player's)
    return n.kind == MeleeNode::Area || (!L.regions.empty() && n.kind == MeleeNode::Base) || neutralBase(L, n) ? kNeutralColor : kPlayerColor[std::clamp(n.player, 0, 7)];
}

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
        cancel_ = true;
        if (worker_.joinable()) worker_.join();
        if (timer_)
            if (draw::Host* h = host()) h->cancelTimer(timer_);
        if (progressTimer_)
            if (draw::Host* h = host()) h->cancelTimer(progressTimer_);
    }

    // The page's choices (the host reads them to make the map; the self-tests read them).
    MeleeSettings settings;
    uint32_t seed = 12345;
    MeleePins pins;
    bool advancedOpen = false;
    // The seeds (and their pins) of this page: Back and Forward go through the last 20.
    std::vector<std::pair<uint32_t, MeleePins>> history;
    std::vector<MeleeSettings> historySettings;  // (each entry's settings: Back and Forward bring them back too)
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
        layoutKind_ = 0;
        settings.era = era;
        settings.symmetry = meleeSymmetries(settings.players).front();
        seed = 12345, pins = {};
        advancedOpen = false, scroll = 0, snapMessage.clear();
        tileset_.setValue(era);
        setSeedField();
        loadedEra_ = 0xFFFF;
        loadTileset();
        history = {{seed, pins}}, historySettings = {settings}, historyAt = 0;
        resultFor = false;
    }

    // The choices as text (the self-tests compare them).
    std::string choicesText() const {
        const MeleeSettings& s = settings;
        if (s.kind == 4)
            return "shapes " + layersText(s) + " era " + std::to_string(s.era) + " symmetry " + std::to_string(s.shapeSymmetry) + " bases " + std::to_string(s.shapeBases) +
                   " paths " + std::to_string(int(s.shapePaths)) + " high " + std::to_string(int(s.shapeBasesHigh)) + " half " + std::to_string(int(s.shapeHalf)) +
                   " height " + std::to_string(s.height) + " water " + std::to_string(s.water) + " doodads " + std::to_string(s.doodads) + " land " +
                   std::to_string(s.landScale) + "," + std::to_string(s.edges) + "," + std::to_string(s.detail) + "," + std::to_string(s.roughness) + " size " +
                   std::to_string(s.size) + " seed " + meleeSeedCode(seed, pins);
        if (s.kind == 5)
            return "image " + (s.image.empty() ? std::string("none") : narrow(s.image.filename().wstring())) + " era " + std::to_string(s.era) + " colors " +
                   std::to_string(int(s.imageColors)) + " water " + std::to_string(s.imageWater) + " high " + std::to_string(s.imageHigh) + " invert " +
                   std::to_string(int(s.imageInvert)) + " crop " + std::to_string(int(s.imageCrop)) + " tiles " + std::to_string(int(s.imageTiles)) +
                   " light " + std::to_string(int(s.imageMatchLight)) + " doodads " + std::to_string(s.doodads) + " size " +
                   std::to_string(s.size) + " seed " + meleeSeedCode(seed, pins);
        if (s.kind == 3)
            return "remix of " + (s.learnFrom.empty() ? std::string("none") : narrow(s.learnFrom.front().filename().wstring())) + " era " +
                   std::to_string(s.era) + " flip " + std::to_string(int(s.remixFlip)) + " symmetry " + std::to_string(s.remixSymmetry) + " isom " +
                   std::to_string(int(s.remixIsom)) + " layout " + std::to_string(int(s.remixKeepLayout)) + " size " + std::to_string(s.size) + " seed " +
                   meleeSeedCode(seed, pins);
        return std::string(s.kind == 2 ? "rpg world " + std::to_string(s.world) + " areas " + std::to_string(s.areas) + " towns " + std::to_string(s.towns) +
                                             " corridor " + std::to_string(s.corridor) + " resources " + std::to_string(int(s.resources)) + " " : "") +
               std::string(s.kind ? "scenario starts " + std::to_string(s.starts) + " total " + std::to_string(s.bases) + " choke " + std::to_string(s.chokeWidth) + " " : "") +
               "era " + std::to_string(s.era) + " players " + std::to_string(s.players) + " size " + std::to_string(s.size) + " bases " +
               std::to_string(s.basesPerPlayer) + " rush " + std::to_string(s.rush) + " openness " + std::to_string(s.openness) + " height " +
               std::to_string(s.height) + " water " + std::to_string(s.water) + (s.waterCoast ? " coast" : "") + " doodads " + std::to_string(s.doodads) + " land " + std::to_string(s.landScale) + "," + std::to_string(s.edges) + "," + std::to_string(s.detail) + "," +
               std::to_string(s.roughness) + " " + layersText(s) + " symmetry " +
               meleeSymmetryName(s.symmetry) + " seed " + meleeSeedCode(seed, pins);
    }
    std::string stateText() const {
        char buf[200];
        std::string buf2;
        std::snprintf(buf, sizeof buf, "; %d previews, %s; ok %d try %d rush %.0f natural %.0f bases %d ramps %d; history %d of %zu; %s", previews,
                      resultFor ? "for these choices" : "for other choices", result.ok ? 1 : 0, result.tries, result.rushTiles, result.naturalTiles, result.bases,
                      result.ramps, historyAt + 1, history.size(), busy() ? "busy" : "idle");
        int neutral = 0;  // (the bases in the neutral color)
        for (const MeleeNode& n : shownLayout().nodes) neutral += genpage::neutralBase(shownLayout(), n);
        if (settings.kind == 3) buf2 = "; learned maps " + std::to_string(result.learnedMaps) + " repairs " + std::to_string(result.repairs);
        if (settings.kind == 3) buf2 += " rebuilt " + std::to_string(result.remixRebuilt) + " problem " + result.problem;
        return choicesText() + buf + buf2 + "; neutral " + std::to_string(neutral) + (snapMessage.empty() ? "" : "; snapped: " + narrow(snapMessage));
    }
    bool busy() const { return running_; }
    // The page closes or Create makes the map: the preview being made ends first (no other preview after it), so no
    // two threads plan ramps at once.
    // Remix: the preview's map when it is done for the page's choices (Create then makes no new remix, TER-110); else null.
    const Chk* finishedRemix() const {
        return settings.kind == 3 && resultChk_ && !running_ && resultKey_ == jobKey(settings, seed, pins) ? &*resultChk_ : nullptr;
    }
    void stopPreview() {
        stopped_ = true, hasPending_ = false, cancel_ = true;
        if (worker_.joinable()) worker_.join();
    }
    // The Remix bar's Stop: the remix being made ends; its tiles so far stay in the preview. A change or Generate again
    // makes a new one.
    void stopRemix() {
        if (!running_) return;
        userStop_ = true, hasPending_ = false, cancel_ = true;
        invalidate();
    }

    // A choice changed: the layout at once (about 1 ms: the bases, ramps and chokes move now), then a new preview (the
    // one being made stops).
    void changed() {
        resultFor = false;
        if (historyAt < int(historySettings.size())) historySettings[size_t(historyAt)] = settings;  // (the try keeps its settings)
        live_ = liveLayout(pins), liveOn_ = true;
        request();
        invalidate();
    }
    // The layout for pins `p` (about 1 ms). Where the bases are where the last preview has them, its ramps and chokes
    // not pinned too (a try of the generator may have turned the ramps): a change of the terrain only does not move them.
    MeleeLayout liveLayout(const MeleePins& p) const {
        MeleeLayout L = meleeLayout(settings, seed, p);
        const MeleeLayout& R = result.layout;
        bool same = R.width == L.width && R.nodes.size() == L.nodes.size() && R.links.size() == L.links.size();
        for (size_t i = 0; same && i < L.nodes.size(); ++i)
            same = std::fabs(L.nodes[i].x - R.nodes[i].x) < 0.01f && std::fabs(L.nodes[i].y - R.nodes[i].y) < 0.01f &&
                   std::fabs(L.nodes[i].radius - R.nodes[i].radius) < 0.01f;
        for (size_t i = 0; same && i < L.links.size(); ++i) same = L.links[i].kind == R.links[i].kind && L.links[i].width == R.links[i].width;
        for (size_t i = 0; same && i < L.links.size(); ++i)  // (a pinned one is where its pin says)
            if (!L.links[i].pinned) L.links[i] = R.links[i];
        return L;
    }
    // The layout that the preview shows: the live one while the preview is not for the choices (or a drag is open).
    const MeleeLayout& shownLayout() const { return liveOn_ ? live_ : result.layout; }
    // A new seed for the same settings and pins (Generate again).
    void generateAgain() {
        rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull + uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
        setSeed(uint32_t(rng_ >> 33) % 999999u + 1, pins);
    }
    void setSeed(uint32_t s, const MeleePins& p) {
        seed = s, pins = p;
        history.resize(size_t(historyAt) + 1), historySettings.resize(history.size(), settings);
        if (history.empty() || history.back().first != seed || !(history.back().second == pins) || layersText(historySettings.back()) != layersText(settings))
            history.push_back({seed, pins}), historySettings.push_back(settings);
        while (history.size() > 20) history.erase(history.begin()), historySettings.erase(historySettings.begin());
        historyAt = int(history.size()) - 1;
        setSeedField();
        changed();
    }
    // Back and Forward: the seed (and its pins) before or after in this page's list.
    void historyStep(int dir) {
        const int at = std::clamp(historyAt + dir, 0, int(history.size()) - 1);
        if (at == historyAt) return;
        historyAt = at, seed = history[size_t(at)].first, pins = history[size_t(at)].second;
        if (size_t(at) < historySettings.size()) {  // (the try's settings; its tileset's terrains)
            settings = historySettings[size_t(at)];
            loadTileset(true);
        }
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
    // Random values for the settings (in the ranges of most ladder maps and a little past them) and a new seed; the
    // tileset and the map size stay, the pins go (they are for other settings).
    void randomSettings() {
        uint64_t r = uint64_t(seed) * 0x9E3779B97F4A7C15ull + 0x5241ull;  // (from the seed: the same seed gives the same settings)
        auto next = [&r](int lo, int hi) {
            r = r * 6364136223846793005ull + 1442695040888963407ull;
            return lo + int((r >> 33) % uint64_t(hi - lo + 1));
        };
        MeleeSettings& s = settings;
        if (s.kind == 1) s.starts = next(1, 4), s.bases = next(std::max(4, s.starts + 2), 12), s.chokeWidth = next(3, 6);
        if (s.kind == 2) s.starts = next(1, 6), s.areas = next(6, 16), s.towns = next(1, 4), s.corridor = next(3, 7), s.world = next(0, 3) == 0 ? 1 : 0;
        if (s.kind == 3) s.remixFlip = next(0, 1) == 1, s.remixSymmetry = next(0, 1) ? next(1, 4) : 0, s.remixKeepLayout = next(0, 1) == 1;
        if (s.kind == 4)
            s.shapeSymmetry = next(0, 4), s.shapeBases = next(0, 1) ? next(2, 8) : 0, s.shapePaths = next(0, 3) > 0, s.shapeBasesHigh = next(0, 2) == 0,
            s.shapeHalf = next(0, 3) == 0;
        if (s.kind == 5) s.imageWater = next(10, 40), s.imageHigh = next(55, 85);
        s.players = next(2, 4);
        const std::vector<MeleeSymmetry> syms = meleeSymmetries(s.players);
        s.symmetry = syms[size_t(next(0, int(syms.size()) - 1))];
        s.basesPerPlayer = next(3, 6);
        s.rush = next(10, 90), s.openness = next(15, 85), s.height = next(20, 90);
        s.water = next(0, 2) == 0 ? next(4, 15) : 0, s.waterCoast = next(0, 1) == 1;
        s.doodads = next(40, 90);
        s.landScale = next(14, 30) * 5, s.edges = next(15, 70), s.detail = next(20, 80), s.roughness = next(15, 65);
        if (genpage::wayOf(s.kind, s.blank) == 0 || (s.kind == 5 && !s.imageTiles)) s.layers = randomLayers(s.era, tileset, uint32_t(next(1, 1 << 30)));
        pins = {}, snapMessage.clear(), placing_ = -1;
        setSeed(uint32_t(next(1, 999999)), pins);
    }
    void unpinAll() {
        placing_ = -1;
        if (pins.empty()) return;
        pins = {};
        snapMessage.clear();
        pinsChanged();
    }

    bool create() { return host_.make(); }
    void cancelPage() { host_.cancel(); }
    // Esc: a feature that waits for its place does not (true), else false.
    bool cancelPlacing() {
        if (placing_ < 0) return false;
        placing_ = -1, invalidate();
        return true;
    }

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Escape && placing_ >= 0) return placing_ = -1, invalidate(), true;
        if (e.down && e.key == draw::Key::Escape) return cancelPage(), true;
        // (to experiment: Space, a new seed; Alt+Left and Alt+Right, the try before and after)
        if (e.down && e.key == draw::Key::Space && !(e.mods & (draw::kCtrl | draw::kAlt))) {
            if (!e.repeat) generateAgain();  // (held: one new seed)
            return true;
        }
        if (e.down && (e.mods & draw::kAlt) && (e.key == draw::Key::Left || e.key == draw::Key::Right)) {
            const int d = e.key == draw::Key::Left ? -1 : 1;
            if (historyAt + d >= 0 && historyAt + d < int(history.size())) historyStep(d);
            return true;
        }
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
        if (drag_.on) {
            drag_ = {};
            if (timer_)
                if (draw::Host* h = host()) h->cancelTimer(timer_), timer_ = 0;
            live_ = liveLayout(pins), liveOn_ = true;
            request();  // (the preview of the pins without the drag)
            invalidate();
        }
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
        enum Kind { Node, Size, Ramp, Choke, Center, Feature } kind = Node;
        int index = -1;  // the layout's node or link; a feature: the pins' feature
        int player = 0;  // a feature: the player whose copy it is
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
        MeleeLayout base;  // the layout when the drag began (w.index is its node or link)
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
    void loadTileset(bool keepLayers = false) {
        if (loadedEra_ == settings.era) return;
        std::string err;
        if (!tileset.load(appState().data, settings.era, err)) return;
        const bool newEra = loadedEra_ != 0xFFFF;  // (another tileset than the one loaded: not the page's first load)
        loadedEra_ = settings.era;
        roles = generatorTerrains(settings.era, tileset);
        megaColor_ = newpage::megaColors(tileset);
        tileColor_ = newpage::tileColors(megaColor_);
        // (the terrain mix: the tileset's own shares to start; the layers: the tileset's default ones, as the terrains are the
        // tileset's own)
        bool other = !settings.shares.empty() || (newEra && !keepLayers);
        for (const MeleeSettings::Layer& L : settings.layers) {
            bool found = false;
            for (const GenTerrain& g : roles) found |= g.id == L.terrain;
            other |= !found;
        }
        if (settings.layers.empty() || other) settings.layers = defaultLayers(settings.era, tileset);
        if (other) settings.shares.clear(), changed();
    }

    // The preview: one job at a time on a worker thread; a change while one runs asks for the next after it.
    struct Job {
        MeleeSettings s;
        uint32_t seed = 0;
        MeleePins pins;
        int id = 0;
        std::string key;  // the choices it is for (jobKey)
    };
    static std::string jobKey(const MeleeSettings& s, uint32_t seed, const MeleePins& pins) {
        std::string k = std::to_string(s.era) + "," + std::to_string(s.players) + "," + std::to_string(s.size) + "," + std::to_string(s.basesPerPlayer) + "," +
                        std::to_string(s.rush) + "," + std::to_string(s.openness) + "," + std::to_string(s.height) + "," + std::to_string(s.water) + "," +
                        std::to_string(int(s.symmetry)) + "," + std::to_string(s.mainSize) + "," + std::to_string(s.rampWidth) + "," +
                        std::to_string(s.chokeWidth) + "," + std::to_string(s.mainFields) + "," + std::to_string(s.mainGeysers) + "," +
                        std::to_string(s.naturalFields) + "," + std::to_string(s.naturalGeysers) + "," + std::to_string(s.otherFields) + "," +
                        std::to_string(s.otherGeysers) + "," + std::to_string(s.doodads) + "," + std::to_string(int(s.waterCoast)) + "," +
                        std::to_string(s.landScale) + "," + std::to_string(s.edges) + "," + std::to_string(s.detail) + "," + std::to_string(s.roughness) + "," +
                        std::to_string(s.kind) + "," + std::to_string(s.starts) + "," + std::to_string(s.bases) + "," + std::to_string(s.world) + "," +
                        std::to_string(s.areas) + "," + std::to_string(s.towns) + "," + std::to_string(s.corridor) + "," + std::to_string(int(s.resources));
        for (float f : s.shares) k += "," + std::to_string(int(std::lround(f * 1000)));
        for (const std::filesystem::path& f : s.learnFrom) k += "," + narrow(f.wstring());
        k += "," + std::to_string(s.learnVariety) + "," + std::to_string(s.learnRare) + "," + std::to_string(int(s.learnColumns)) + "," +
             std::to_string(int(s.learnDoodads));
        k += "," + std::to_string(int(s.learnRemix)) + "," + std::to_string(int(s.remixFlip)) + "," + std::to_string(s.remixSymmetry) + "," +
             std::to_string(int(s.remixIsom)) + "," + std::to_string(int(s.remixKeepLayout)) + "," + std::to_string(s.remixAttempts) + "," +
             std::to_string(s.remixGoBack) + "," + std::to_string(s.remixRestarts) + "," + std::to_string(s.remixTileRepairs) + "," +
             std::to_string(s.remixTileFixes) + "," + std::to_string(s.remixTileTries) + "," + std::to_string(int(s.remixCorpus)) + "," +
             (s.learnFrom.empty() ? std::string() : imageTime(s.learnFrom.front()));
        k += "," + std::to_string(s.shapeSymmetry) + "," + std::to_string(s.shapeBases) + "," + std::to_string(int(s.shapePaths)) + "," +
             std::to_string(int(s.shapeBasesHigh)) + "," + std::to_string(int(s.shapeHalf)) + "," + narrow(s.image.wstring()) + "," +
             imageTime(s.image) + "," +
             std::to_string(int(s.imageColors)) + "," + std::to_string(s.imageWater) + "," + std::to_string(s.imageHigh) + "," +
             std::to_string(int(s.imageInvert)) + "," + std::to_string(int(s.imageCrop)) + "," + std::to_string(int(s.imageTiles)) + "," +
             std::to_string(int(s.imageMatchLight));
        return k + "," + layersText(s) + " " + meleeSeedCode(seed, pins);
    }
    // The layers as text ("layers t:a:s:e:o,...", Blank: "blank").
    static std::string layersText(const MeleeSettings& s) {
        if (s.blank) return "blank";
        std::string k = "layers";
        for (const MeleeSettings::Layer& L : s.layers)
            k += " " + std::to_string(L.terrain) + ":" + std::to_string(L.amount) + ":" + std::to_string(L.size) + ":" + std::to_string(L.edges) + ":" +
                 std::to_string(int(L.on));
        return k;
    }
    // The image file's time (a changed file: a new preview).
    static std::string imageTime(const std::filesystem::path& f) {
        std::error_code ec;
        if (f.empty()) return {};
        const auto t = std::filesystem::last_write_time(f, ec);
        return ec ? std::string() : std::to_string(static_cast<long long>(t.time_since_epoch().count()));
    }
    // The Image type's Choose image: an image file (PNG, BMP, GIF or JPEG).
    void chooseImage() {
        const std::wstring picked = host_.pickImageFile();
        if (picked.empty()) return;
        settings.image = std::filesystem::path(picked);
        changed();
    }
    int layoutKind_ = 0;  // the layout that Make from Noise selects (the last one used; first Melee)
    // Remix's Add map: a map file, the one remixed (the first); it sets the tileset.
    void addLearnMap() {
        const std::wstring picked = host_.pickMapFile();
        if (picked.empty()) return;
        const std::filesystem::path f(picked);
        const int era = sampleMapEra(f);
        if (era < 0) return host_.message(tr(L"Could not read the map: ") + f.filename().wstring());
        auto& v = settings.learnFrom;
        v.erase(std::remove(v.begin(), v.end(), f), v.end());
        if (!v.empty() && sampleMapEra(v.front()) != era) v.clear();  // (the others: of one tileset with it)
        v.insert(v.begin(), f);
        settings.era = uint16_t(era);
        loadTileset(), changed();
    }
    // A preview of the choices (or of `p`, the pins of an open drag): the one being made stops, unless it is for them.
    void request() { request(pins); }
    void request(const MeleePins& p) {
        stopped_ = false, userStop_ = false;
        Job j{settings, seed, p, ++jobId_, jobKey(settings, seed, p)};
        wantKey_ = j.key;
        if (running_) {
            if (j.key == runningKey_) {  // (back to the choices being made: it goes on)
                hasPending_ = false, cancel_ = false;
                return;
            }
            pending_ = j, hasPending_ = true, cancel_ = true;
            return;
        }
        if (j.key == resultKey_ && previews > 0) {  // (the last preview is for these choices)
            resultFor = j.key == jobKey(settings, seed, pins);
            if (resultFor && !drag_.on) liveOn_ = false;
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
        running_ = true, runningKey_ = j.key, cancel_ = false;
        remixProgress_.done = 0, remixProgress_.total = 0, remixProgress_.attempt = 0;  // (the Remix's bar over the preview)
        runStart_ = std::chrono::steady_clock::now();
        worker_ = std::thread([this, j] {
            MeleeResult r;
            std::string err;
            // (the level field first: a sketch of the new map, shown until its tiles come)
            auto sketch = [this, key = j.key](const MeleeField& F) {
                shellPost([this, key, lv = F.levels, w = F.width, h = F.height]() mutable {
                    if (key != wantKey_) return;
                    sketch_ = std::move(lv), sketchW_ = w, sketchH_ = h, sketchKey_ = key, ++sketchVersion_;
                    invalidate();
                });
            };
            // (Remix: the blocks' tiles when they are placed, shown until the repaired tiles come)
            auto firstTiles = [this, key = j.key](const std::vector<uint16_t>& t, int w, int h) {
                shellPost([this, key, t, w, h]() mutable {
                    if (key != wantKey_ || key == resultKey_) return;
                    tiles = std::move(t), tilesW = w, tilesH = h, ++tilesVersion;
                    invalidate();
                });
            };
            const bool ok = generateMelee(*previewEd_, j.s, j.seed, j.pins, r, err, true, &cancel_, sketch, firstTiles,
                                          j.s.kind == 3 ? &remixProgress_ : nullptr);
            std::vector<uint16_t> t = ok ? previewEd_->terrain().tiles : std::vector<uint16_t>{};
            const int w = previewEd_->width(), h = previewEd_->height();
            shellPost([this, j, ok, r = std::move(r), t = std::move(t), w, h, err]() mutable { done(j, ok, std::move(r), std::move(t), w, h, err); });
        });
    }
    void done(const Job& j, bool ok, MeleeResult r, std::vector<uint16_t> t, int w, int h, std::string err) {
        running_ = false, runningKey_.clear();
        if (worker_.joinable()) worker_.join();
        const bool cancelled = !ok && err == kMeleeCancelled;
        if (!cancelled) lastRunMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - runStart_).count();
        if (cancelled && j.key == wantKey_ && !stopped_ && !userStop_ && !hasPending_ && resultKey_ != wantKey_) {  // (asked for again after its stop)
            start(j);
            invalidate();
            return;
        }
        if (!cancelled) ++previews;  // (a failed one too: the page does not ask again and again)
        if (ok) {
            // (an open drag goes on: it works on the layout of its start, and the live layout shows it)
            tiles = std::move(t), tilesW = w, tilesH = h, ++tilesVersion;
            result = std::move(r);
            resultKey_ = j.key;
            userStop_ = false;  // (a finished result: the line shows it, not Stopped)
            if (j.s.kind == 3 && result.learnedMaps > 0) resultChk_ = previewEd_->chk();  // (the worker is done; no map to remix: none, Create gives the error)
            else resultChk_.reset();
            resultFor = j.key == jobKey(settings, seed, pins);
            if (resultFor && !drag_.on) liveOn_ = false;
            rebuildWidgets();  // (the new layout's widgets: a press before the next paint finds them)
        } else if (!cancelled) {
            resultKey_.clear(), sketchKey_.clear();  // (no sketch of a map that could not be made)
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
    // An on or off value: a check box (a click on the row changes it). Returns the row's bottom.
    int checkRow(draw::Canvas& c, int x, int y, int labelW, int right, const wchar_t* label, bool on, std::function<void(bool)> set,
                 const wchar_t* tip = L"");
    // A value with a number box (type it; the arrows and the wheel step it), its unit and a slider (lo to hi by step).
    // `shown`: the number that the box shows for a value (null: the value), for the rush distance in tiles; a typed
    // number takes the value that shows nearest to it. Returns the row's bottom.
    struct NumberRow {
        int lo = 0, hi = 0, step = 1, value = 0;
        std::function<int(int)> shown;
        std::function<void(int)> set;
        std::wstring label;
    };
    int numberRow(draw::Canvas& c, int x, int y, int labelW, int right, const char* id, const wchar_t* label, int value, int lo, int hi, int step,
                  std::function<int(int)> shown, std::function<void(int)> set, const wchar_t* unit, const wchar_t* tip);
    void commitBox(const std::string& id);
    std::map<std::string, std::unique_ptr<stardraft::kit::TextField>> boxes_;
    std::map<std::string, NumberRow> rows_;
    std::set<std::string> placed_;  // the boxes that the last paint placed (the others hide)
    int sectionRow(draw::Canvas& c, int x, int right, int y, const wchar_t* title) {
        return kitpaint::drawSectionHeader(c, x, right, y + scale(6), scale(stardraft::kit::kRowH), title);
    }
    void paintPreview(draw::Canvas& c, draw::Rect pv);
    void paintRemixProgress(draw::Canvas& c, draw::Rect pv);
    // The added maps (Remix: the first is the one remixed): a card each (its picture, name and details, a remove button
    // on hover), side by side in a row that scrolls to the side (the wheel, Shift+wheel or the bar under it); returns the
    // bottom.
    int mapCards(draw::Canvas& c, int x, int y, int right);
    draw::Rect mapsStrip_{};
    int mapsScroll_ = 0, mapsMax_ = 0;
    // The terrain layers (TER-114): their rows and Add layer; returns the bottom.
    int layerRows(draw::Canvas& c, int x, int y, int labelW, int right);
    // A terrain's color (its solid tile's), for the layers' swatches.
    COLORREF terrainColor(uint16_t terrain) const {
        const int g = solidTileGroup(tileset, terrain);
        if (g < 0 || size_t(g) >= tileset.groups.size()) return kFaint;
        const size_t m = tileset.groups[size_t(g)].megatiles[0];
        const uint32_t rgb = m < tileColor_.size() ? tileColor_[m] : 0;
        return RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    }
    std::map<size_t, std::unique_ptr<NewPageDropdown>> layerDrops_;  // (each layer's terrain; the ones not shown are hidden)
    std::map<size_t, uint16_t> layerDropEra_;                       // (the tileset of each dropdown's items)
    std::set<size_t> placedDrops_;
    void rebuildWidgets();
    void dropWidget();
    // Adding a feature (the buttons under the preview): which one waits for its place on the preview (-1 none):
    // 0 a base (an RPG: a town), 1 high ground, 2 a lake, 3 an RPG area.
    int placing_ = -1;
    void placeAt(int what, float x, float y);
    // The pins with the open drag's place (snapped to the rules); `why`: the snap's reason ("" none).
    MeleePins dragPins(std::wstring* why) const;
    // A drag moved: the live layout with its pins at once, and their preview after a short pause.
    void dragMoved() {
        std::wstring why;
        const MeleePins p = dragPins(&why);
        live_ = liveLayout(p), liveOn_ = true;
        snapMessage = why;
        draw::Host* h = host();
        if (!h) return;
        if (timer_) h->cancelTimer(timer_);
        timer_ = h->timer(60, [this] {
            timer_ = 0;
            if (drag_.on) request(dragPins(nullptr));
        });
    }
    int widgetsFor_ = -1;  // the preview (tilesVersion) that the widgets are made for
    // The sketch: the level field of the preview being made (0 low, 1 high, 2 water), and its colors.
    std::vector<uint8_t> sketch_;
    int sketchW_ = 0, sketchH_ = 0, sketchVersion_ = 0, sketchBmpVersion_ = -1, sketchBmpSide_ = 0;
    std::string sketchKey_, wantKey_;
    uint32_t palette_[3] = {0x4A3C2C, 0x7A644C, 0x1E3A6A};
    draw::Bitmap sketchBmp_;
    MeleeLayout live_;     // the layout of the choices (or of an open drag), made at once
    bool liveOn_ = false;  // the preview shows live_ (the tiles are of an earlier preview)
    std::string resultKey_, runningKey_;  // the choices of `result` and of the preview being made
    std::optional<Chk> resultChk_;        // Remix: the map of `result` (Create uses it: the same seed gives the same map)
    std::atomic<bool> cancel_{false};
    int timer_ = 0;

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
    bool userStop_ = false;  // (the Remix bar's Stop: no new preview until a change or Generate again)
    bool remixMore_ = false;  // (Remix: the Contradictions settings show)
    RemixProgress remixProgress_;  // (the worker writes, the page reads)
    std::chrono::steady_clock::time_point runStart_{};
    double lastRunMs_ = 0;  // (the last preview that finished: its time)
    int progressTimer_ = 0;  // (a repaint while a remix runs: the time goes on)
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
    const int x0 = x + labelW, w = right - x0;
    for (size_t k = 0; k < N; ++k) {  // (joined segments: each touches the next)
        const int sx = x0 + int(w * k / N) - (k ? 1 : 0), ex = x0 + int(w * (k + 1) / N);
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

int GenPageView::checkRow(draw::Canvas& c, int x, int y, int labelW, int right, const wchar_t* label, bool on, std::function<void(bool)> set,
                          const wchar_t* tip) {
    const int rowH = scale(stardraft::kit::kFormRowH), s = scale(16);
    const draw::Rect r{x, y, std::min(right, x + labelW + s + scale(8)), y + rowH};
    const std::wstring text = tr(label);
    if (c.measure(text) > labelW - scale(8)) {  // (a long label: the box at the left, the label at its right)
        const draw::Rect wide{x, y, std::min(right, x + s + scale(8) + c.measure(text)), y + rowH};
        const bool over = hot(wide);
        kitpaint::drawCheckMark(c, {x, y + (rowH - s) / 2, x + s, y + (rowH - s) / 2 + s}, on, over, true);
        c.text({x + s + scale(8), y, right, y + rowH}, text, over ? kText : kDim, draw::kMiddle | draw::kEllipsis);
        hitAdd(wide, [set, on] { set(!on); }, tip);
        hits_.back().name = label;
        return y + rowH;
    }
    const bool over = hot(r);
    c.text({x, y, x + labelW - scale(8), y + rowH}, label, over ? kText : kDim, draw::kMiddle | draw::kEllipsis);
    kitpaint::drawCheckMark(c, {x + labelW, y + (rowH - s) / 2, x + labelW + s, y + (rowH - s) / 2 + s}, on, over, true);
    hitAdd(r, [set, on] { set(!on); }, tip);
    hits_.back().name = label;
    return y + rowH;
}

// The terrain layers (TER-114). A row each: the terrain (a dropdown with its color), its amount (a slider and the
// number), its size (five dots, tiny to huge), its edges (smooth to rough), then Randomize, Show or hide and Remove (the
// eye always; the others when the pointer is on the row). After a preview, the row of a terrain's last layer shows the
// share that the terrain got, with a warning when it got less than half of its layers' amount. With features or an
// image, the sea's and the high ground's layers are dim with a lock: the features or the image put them. Then Add layer.
int GenPageView::mapCards(draw::Canvas& c, int x, int y, int right) {
    const std::vector<std::filesystem::path> maps = settings.learnFrom;
    const int cardW = scale(168), pad = scale(6), imgH = scale(118), lineH = scale(20), gap = scale(10);
    const int cardH = pad + imgH + scale(4) + 2 * lineH + pad;
    const draw::Rect strip{x, y, right, y + cardH};
    mapsStrip_ = strip;
    const int contentW = int(maps.size()) * (cardW + gap) - gap;
    mapsMax_ = std::max(0, contentW - strip.width());
    mapsScroll_ = std::clamp(mapsScroll_, 0, mapsMax_);
    c.pushClip(strip);
    for (size_t i = 0; i < maps.size(); ++i) {
        const int left = x + int(i) * (cardW + gap) - mapsScroll_;
        const draw::Rect r{left, y, left + cardW, y + cardH};
        if (r.right <= strip.left || r.left >= strip.right) continue;
        const draw::Rect seen{std::max(r.left, strip.left), r.top, std::min(r.right, strip.right), r.bottom};
        const bool over = hot(seen), first = i == 0;
        c.roundBox(r, over ? kCtlHot : kCtl, first ? kAccent : over ? kBorderHot : kBorder, float(scale(6)));
        const draw::Rect pic{r.left + pad, r.top + pad, r.right - pad, r.top + pad + imgH};
        c.fill(pic, kBg);
        if (draw::Bitmap* image = host_.mapPicture(maps[i]); image && image->width() > 0 && image->height() > 0) {
            const double fit = std::min(double(pic.width()) / image->width(), double(pic.height()) / image->height());
            const int iw = std::max(1, int(image->width() * fit)), ih = std::max(1, int(image->height() * fit));
            const int ix = pic.left + (pic.width() - iw) / 2, iy = pic.top + (pic.height() - ih) / 2;
            c.bitmap(*image, {0, 0, image->width(), image->height()}, {ix, iy, ix + iw, iy + ih}, true);
        } else {
            const int side = scale(28), mx = (pic.left + pic.right) / 2, my = (pic.top + pic.bottom) / 2;
            c.icon({mx - side / 2, my - side / 2, mx + side / 2, my + side / 2}, int(UiIcon::Map), kFaint, side);
        }
        const int ty = pic.bottom + scale(4);
        c.text({r.left + pad + scale(2), ty, r.right - pad, ty + lineH}, maps[i].stem().wstring(), kText, draw::kMiddle | draw::kEllipsis);
        c.text({r.left + pad + scale(2), ty + lineH, r.right - pad, ty + 2 * lineH}, host_.mapDetails(maps[i]), kDim, draw::kMiddle | draw::kEllipsis);
        hitAdd(seen, nullptr, maps[i].wstring(), draw::Cursor::Arrow);
        if (over) {  // (remove: on hover, at the picture's top right)
            const int is = scale(stardraft::kit::kIconBox);
            const draw::Rect rm{pic.right - is - scale(2), pic.top + scale(2), pic.right - scale(2), pic.top + is + scale(2)};
            if (rm.left >= strip.left && rm.right <= strip.right) {
                c.roundBox(rm, hot(rm) ? kCtlHot : kCtl, kBorder, float(scale(4)));
                c.icon(rm, int(UiIcon::Close), hot(rm) ? kAccent : kDim, scale(14));
                hitAdd(rm, [this, f = maps[i]] {
                    auto& v = settings.learnFrom;
                    v.erase(std::remove(v.begin(), v.end(), f), v.end());
                    changed();
                }, L"Remove this map");
            }
        }
    }
    c.popClip();
    int bottom = strip.bottom;
    if (mapsMax_ > 0) {  // (the bar: drag it, or click the track)
        const int barH = scale(6), track = strip.width();
        const draw::Rect tk{strip.left, bottom + scale(4), strip.right, bottom + scale(4) + barH};
        const int thumbW = std::max(scale(32), track * strip.width() / std::max(1, contentW));
        const int thumbX = tk.left + (track - thumbW) * mapsScroll_ / mapsMax_;
        const draw::Rect th{thumbX, tk.top, thumbX + thumbW, tk.bottom};
        c.roundBox(tk, kBg, draw::kNone, float(barH / 2));
        c.roundBox(th, hot(tk) || dragging_ >= 0 ? kBorderHot : kBorder, draw::kNone, float(barH / 2));
        const draw::Rect grab{tk.left, tk.top - scale(4), tk.right, tk.bottom + scale(4)};
        hitAdd(grab, nullptr, L"", draw::Cursor::Arrow);
        hits_.back().press = [this, left = tk.left, track, thumbW](draw::Point p) {
            const int room = std::max(1, track - thumbW);
            mapsScroll_ = std::clamp((p.x - left - thumbW / 2) * mapsMax_ / room, 0, mapsMax_);
        };
        bottom = tk.bottom;
    }
    return bottom;
}

int GenPageView::layerRows(draw::Canvas& c, int x, int y, int labelW, int right) {
    MeleeSettings& s = settings;
    const int rowH = scale(stardraft::kit::kFormRowH), fieldH = scale(stardraft::kit::kFieldH), H = height(), is = scale(16);
    y = sectionRow(c, x, right, y, L"Terrain layers");
    const bool levelsSet = s.kind <= 2 || s.kind == 5;
    const GenTerrain* byId[1024] = {};
    std::vector<stardraft::kit::DropdownItem> items;
    std::vector<uint16_t> ids;
    for (const GenTerrain& g : roles) {
        if (g.id < 1024) byId[g.id] = &g;
        if (g.role == GenTerrain::Base || (s.kind <= 2 && (g.role == GenTerrain::Sea || g.role == GenTerrain::High))) continue;
        stardraft::kit::DropdownItem it;
        it.label = std::wstring(size_t(std::max(0, g.depth - 1)) * 2, L' ') + tr(widen(g.name));
        it.swatch = terrainColor(g.id);
        items.push_back(std::move(it)), ids.push_back(g.id);
    }
    auto info = [&byId](uint16_t t) -> const GenTerrain* { return t < 1024 ? byId[t] : nullptr; };
    // The amount each terrain asked for (its layers that are on), and its last layer (the row that shows what it got).
    std::map<uint16_t, int> asked;
    std::map<uint16_t, size_t> last;
    for (size_t i = 0; i < s.layers.size(); ++i) {
        if (s.layers[i].on) asked[s.layers[i].terrain] += s.layers[i].amount;
        last[s.layers[i].terrain] = i;
    }
    for (size_t i = 0; i < s.layers.size(); ++i) {
        const MeleeSettings::Layer L = s.layers[i];
        const GenTerrain* g = info(L.terrain);
        const bool locked = levelsSet && g && (g->role == GenTerrain::Sea || g->role == GenTerrain::High);
        if (locked && s.kind <= 2) continue;  // (the features' sliders set them: no row)
        const draw::Rect row{x, y, right, y + rowH};
        const bool over = hot(row), active = L.on && !locked;
        const int cy = y + rowH / 2;
        // Right to left: Remove, Randomize, Show; the share that the terrain got; edges; size; amount.
        const int iconW = scale(24);
        const draw::Rect rm{right - iconW, y, right, y + rowH}, dice{rm.left - iconW, y, rm.left, y + rowH}, eye{dice.left - iconW, y, dice.left, y + rowH};
        auto iconAt = [&](draw::Rect r, UiIcon icon, COLORREF ink) {
            c.icon({(r.left + r.right - is) / 2, cy - is / 2, (r.left + r.right + is) / 2, cy + is / 2}, int(icon), hot(r) ? kAccent : ink, is);
        };
        iconAt(eye, L.on ? UiIcon::Show : UiIcon::ShowOff, L.on ? kDim : kFaint);
        hitAdd(eye, [this, i] {
            if (i < settings.layers.size()) settings.layers[i].on = !settings.layers[i].on, changed();
        }, L.on ? L"Hide this layer" : L"Show this layer");
        hits_.back().name = L"Layer: show or hide";
        if (over && !locked) {
            iconAt(dice, UiIcon::Shuffle, kDim);
            hitAdd(dice, [this, i] {
                if (i >= settings.layers.size()) return;
                rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull + uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
                const std::vector<MeleeSettings::Layer> r = randomLayers(settings.era, tileset, uint32_t(rng_ >> 33));
                if (r.empty()) return;
                MeleeSettings::Layer& L2 = settings.layers[i];  // (its terrain stays: a new amount, size and edges)
                L2.amount = r[0].amount, L2.size = r[0].size, L2.edges = r[0].edges, L2.on = true;
                setSeed(seed, pins);
            }, L"Random amount, size and edges for this layer");
            hits_.back().name = L"Layer: randomize";
        }
        if (over) {
            iconAt(rm, UiIcon::Delete, kDim);
            hitAdd(rm, [this, i] {
                if (i >= settings.layers.size()) return;
                if (settings.layers.size() == 1) settings.layers[0].on = false;  // (the last one: hidden, the ground alone)
                else settings.layers.erase(settings.layers.begin() + long(i));
                changed();
            }, L"Remove this layer");
            hits_.back().name = L"Layer: remove";
        }
        const int gotW = scale(52), gx1 = eye.left - scale(4), gx0 = gx1 - gotW;
        if (resultFor && !locked && last[L.terrain] == i && L.terrain < result.layerGot.size()) {
            const int got = int(std::lround(result.layerGot[L.terrain] * 100)), want = asked[L.terrain];
            const bool short_ = want >= 4 && got * 2 < want;
            c.text({gx0, y, gx1, y + rowH}, std::to_wstring(got) + L"%", short_ ? kWarn : kFaint, draw::kMiddle | draw::kRight);
            if (short_) {
                const draw::Rect wr{gx0, cy - is / 2, gx0 + is, cy + is / 2};
                c.icon(wr, int(UiIcon::Warning), kWarn, is);
                const GenTerrain* par = g ? info(g->parent ? g->parent : roles.empty() ? 0 : roles.front().id) : nullptr;
                if (g && g->blocky && s.kind <= 2)
                    hitAdd({gx0, y, gx1, y + rowH}, nullptr, tr(L"Less than asked: paths and bases cannot have this terrain"), draw::Cursor::Arrow);
                else
                    hitAdd({gx0, y, gx1, y + rowH}, nullptr,
                           std::wstring(tr(L"Less than asked: there is little room on ")) + (par ? std::wstring(tr(widen(par->name))) : std::wstring()) +
                               tr(L". Add a layer of it, or a smaller amount."),
                           draw::Cursor::Arrow);
            } else
                hitAdd({gx0, y, gx1, y + rowH}, nullptr, tr(L"The share of the map that this terrain got"), draw::Cursor::Arrow);
        }
        // The terrain: a dropdown (locked: its name, dim, and a lock).
        const int nameW = std::min(labelW, scale(170));
        const draw::Rect nr{x, y + (rowH - fieldH) / 2, x + nameW - scale(8), y + (rowH - fieldH) / 2 + fieldH};
        std::unique_ptr<NewPageDropdown>& dd = layerDrops_[i];
        if (!dd) {
            dd = std::make_unique<NewPageDropdown>();
            add(*dd, {0, 0, 0, 0});
            dd->setVisible(false);
        }
        const uint16_t itemsKey = uint16_t((s.era + 1) * 2 + (s.kind <= 2));  // (the items of this tileset, with features or not)
        if (layerDropEra_[i] != itemsKey) {
            dd->setItems(items);
            layerDropEra_[i] = itemsKey;
        }
        dd->onChange = [this, i, ids](int k) {
            if (i < settings.layers.size() && k >= 0 && size_t(k) < ids.size()) settings.layers[i].terrain = ids[size_t(k)], changed();
        };
        if (locked) {
            c.fill({nr.left, cy - scale(5), nr.left + scale(10), cy + scale(5)}, terrainColor(L.terrain));
            c.text({nr.left + scale(16), y, nr.right, y + rowH}, g ? std::wstring(tr(widen(g->name))) : std::wstring(), kFaint, draw::kMiddle | draw::kEllipsis);
            const draw::Rect lr{nr.right + scale(8), cy - is / 2, nr.right + scale(8) + is, cy + is / 2};
            c.icon(lr, int(UiIcon::Lock), kFaint, is);
            hitAdd({nr.left, y, gx0, y + rowH}, nullptr, s.kind == 5 ? tr(L"The image puts this terrain") : tr(L"The features put this terrain"), draw::Cursor::Arrow);
            y += rowH;
            continue;
        }
        const auto at = std::find(ids.begin(), ids.end(), L.terrain);
        const int k = at == ids.end() ? -1 : int(at - ids.begin());
        if (k >= 0 && dd->value() != k) dd->setValue(k);
        if (nr.top >= 0 && nr.bottom <= H) dd->setFrame(nr), placedDrops_.insert(i);
        // Amount, size (dots) and edges, from the name to the share it got.
        const int ex1 = gx0 - scale(8), ex0 = ex1 - scale(56);
        const int dotW = scale(15), sx1 = ex0 - scale(12), sx0 = sx1 - 5 * dotW;
        const int nx1 = sx0 - scale(10), nx0 = nx1 - scale(40), ax0 = nr.right + scale(16), ax1 = nx0 - scale(8);
        const COLORREF ink = active ? kText : kFaint;
        if (ax1 > ax0) {
            const draw::Rect area{ax0 - scale(6), y, ax1 + scale(6), y + rowH};
            kitpaint::drawSliderFace(c, ax0, ax1, cy, float(std::clamp(L.amount, 0, 60)) / 60.0f, hot(area));
            Hit h;
            h.r = area, h.cursor = draw::Cursor::Hand, h.name = L"Layer: amount", h.tip = tr(L"The share of the map");
            h.press = [this, i, ax0, ax1](draw::Point pt) {
                const int v = int(std::lround(std::clamp(float(pt.x - ax0) / float(std::max(1, ax1 - ax0)), 0.0f, 1.0f) * 60));
                if (i < settings.layers.size() && settings.layers[i].amount != v) settings.layers[i].amount = v, settings.layers[i].on = true, changed();
            };
            h.wheel = [this, i](int dir) {
                if (i < settings.layers.size()) settings.layers[i].amount = std::clamp(settings.layers[i].amount + dir, 0, 60), changed();
            };
            hits_.push_back(h);
        }
        c.text({nx0, y, nx1, y + rowH}, std::to_wstring(L.amount) + L"%", ink, draw::kMiddle | draw::kRight);
        for (int d = 0; d < 5; ++d) {  // (the size: dots of growing size; the layer's is filled)
            const draw::Rect dr{sx0 + d * dotW, y, sx0 + (d + 1) * dotW, y + rowH};
            const int rad = scale(2) + d * std::max(1, scale(1)) + (d >= 3 ? std::max(1, scale(1)) : 0);
            const draw::Rect dot{(dr.left + dr.right) / 2 - rad, cy - rad, (dr.left + dr.right) / 2 + rad, cy + rad};
            const bool sel = L.size == d;
            c.roundBox(dot, sel ? (active ? kAccent : kFaint) : draw::kNone, sel ? draw::kNone : (hot(dr) ? kAccent : kFaint), float(rad), sel ? 0 : std::max(1, scale(1)));
            hitAdd(dr, [this, i, d] {
                if (i < settings.layers.size()) settings.layers[i].size = d, settings.layers[i].on = true, changed();
            }, genpage::kLayerSizeTips[d]);
            hits_.back().name = L"Layer: size";
        }
        {
            const draw::Rect area{ex0 - scale(4), y, ex1 + scale(4), y + rowH};
            kitpaint::drawSliderFace(c, ex0, ex1, cy, float(std::clamp(L.edges, 0, 100)) / 100.0f, hot(area));
            Hit h;
            h.r = area, h.cursor = draw::Cursor::Hand, h.name = L"Layer: edges", h.tip = tr(L"Edges: smooth to rough");
            h.press = [this, i, ex0, ex1](draw::Point pt) {
                const int v = int(std::lround(std::clamp(float(pt.x - ex0) / float(std::max(1, ex1 - ex0)), 0.0f, 1.0f) * 100));
                if (i < settings.layers.size() && settings.layers[i].edges != v) settings.layers[i].edges = v, changed();
            };
            h.wheel = [this, i](int dir) {
                if (i < settings.layers.size()) settings.layers[i].edges = std::clamp(settings.layers[i].edges + 5 * dir, 0, 100), changed();
            };
            hits_.push_back(h);
        }
        y += rowH;
    }
    // Add layer: the next terrain that has no layer (else the first), medium size.
    const std::wstring al = tr(L"Add layer");
    const int bh = scale(stardraft::kit::kButtonH);
    const draw::Rect ar{x, y + (rowH - bh) / 2, x + scale(34) + c.measure(al), y + (rowH - bh) / 2 + bh};
    kitpaint::drawButtonFace(c, ar, L"", kitpaint::Tone::Normal, hot(ar) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
    c.icon({ar.left + scale(8), ar.top + (bh - is) / 2, ar.left + scale(8) + is, ar.top + (bh + is) / 2}, int(UiIcon::Add), kText, is);
    c.text({ar.left + scale(28), ar.top, ar.right - scale(6), ar.bottom}, al, kText, draw::kMiddle);
    hitAdd(ar, [this, ids] {
        uint16_t t = ids.empty() ? 0 : ids.front();
        for (uint16_t id : ids) {
            bool used = false;
            for (const MeleeSettings::Layer& L : settings.layers) used |= L.terrain == id;
            if (!used) {
                t = id;
                break;
            }
        }
        if (!t) return;
        settings.layers.push_back({t, 10, 2, 35, true});
        changed();
    }, L"A new layer: a terrain in shapes of one size");
    hits_.back().name = L"Add layer";
    return y + rowH;
}

int GenPageView::numberRow(draw::Canvas& c, int x, int y, int labelW, int right, const char* id, const wchar_t* label, int value, int lo, int hi,
                           int step, std::function<int(int)> shown, std::function<void(int)> set, const wchar_t* unit, const wchar_t* tip) {
    const int rowH = scale(stardraft::kit::kFormRowH), fieldH = scale(stardraft::kit::kFieldH), cy = y + rowH / 2;
    const int H = height();
    auto show = [shown](int v) { return shown ? shown(v) : v; };
    const auto old = rows_.find(id);
    const bool moved = old != rows_.end() && old->second.value != value;  // (the arrows, the slider or the wheel set it)
    rows_[id] = {lo, hi, step, value, shown, set, label};
    c.text({x, y, x + labelW - scale(8), y + rowH}, label, kDim, draw::kMiddle | draw::kEllipsis);
    Hit name;
    name.r = {x, y, x + labelW, y + rowH}, name.name = label, name.tip = tip;
    hits_.push_back(name);
    // The number box and its arrows.
    std::unique_ptr<stardraft::kit::TextField>& box = boxes_[id];
    if (!box) {
        box = std::make_unique<stardraft::kit::TextField>();
        add(*box, {0, 0, 0, 0});
        box->setVisible(false), box->setTabStop(true), box->setMaxLength(6);
        const std::string key = id;
        box->onEnter = box->onFocusLost = [this, key] { commitBox(key); };
    }
    const int bx0 = x + labelW, bw = scale(52), aw = scale(16), fy = y + (rowH - fieldH) / 2;
    const draw::Rect fr{bx0, fy, bx0 + bw, fy + fieldH};
    const std::wstring text = std::to_wstring(show(value));
    if ((!box->hasFocus() || moved) && box->text() != text) box->setText(text);
    const bool on = fr.top >= 0 && fr.bottom <= H;
    if (on) box->setFrame(fr), placed_.insert(id);
    const draw::Rect ar{fr.right + scale(2), fy, fr.right + scale(2) + aw, fy + fieldH};
    draw::Rect up{ar.left, ar.top, ar.right, (ar.top + ar.bottom) / 2}, down{ar.left, up.bottom, ar.right, ar.bottom};
    const bool overArrows = hot(ar);
    kitpaint::drawGlyph(c, up, UiIcon::ChevronUp, overArrows && hot(up) ? kText : kDim, 7);
    kitpaint::drawGlyph(c, down, UiIcon::ChevronDown, overArrows && hot(down) ? kText : kDim, 7);
    const int v0 = value;
    auto stepTo = [lo, hi, step, set, v0](int dir) {
        const int nv = std::clamp((v0 / step + dir) * step, lo, hi);
        if (nv != v0) set(nv);
    };
    hitAdd(up, [stepTo] { stepTo(1); }, L"");
    hits_.back().wheel = [stepTo](int dir) { stepTo(dir); };
    hitAdd(down, [stepTo] { stepTo(-1); }, L"");
    hits_.back().wheel = [stepTo](int dir) { stepTo(dir); };
    // The unit, then the slider.
    const int ux = ar.right + scale(6), uw = scale(44);
    c.text({ux, y, ux + uw, y + rowH}, unit ? unit : L"", kFaint, draw::kMiddle | draw::kEllipsis);
    const int sx0 = ux + uw + scale(8), sx1 = right - scale(8);
    if (sx1 > sx0) {
        const draw::Rect area{sx0 - scale(8), y, right, y + rowH};
        kitpaint::drawSliderFace(c, sx0, sx1, cy, hi > lo ? float(value - lo) / float(hi - lo) : 0.0f, hot(area));
        Hit h;
        h.r = area, h.cursor = draw::Cursor::Hand, h.name = label, h.tip = tip;
        h.press = [lo, hi, step, set, sx0, sx1, v0](draw::Point pt) {
            const float f = std::clamp(float(pt.x - sx0) / float(std::max(1, sx1 - sx0)), 0.0f, 1.0f);
            const int nv = std::clamp(lo + int(std::lround(f * float(hi - lo) / float(step))) * step, lo, hi);
            if (nv != v0) set(nv);
        };
        h.wheel = [stepTo](int dir) { stepTo(dir); };
        hits_.push_back(h);
    }
    return y + rowH;
}

// A typed number: the value that shows nearest to it (a number out of the range is refused).
void GenPageView::commitBox(const std::string& id) {
    auto r = rows_.find(id);
    auto b = boxes_.find(id);
    if (r == rows_.end() || b == boxes_.end() || !b->second) return;
    const NumberRow& row = r->second;
    auto show = [&row](int v) { return row.shown ? row.shown(v) : v; };
    const std::wstring t = b->second->text();
    if (t == std::to_wstring(show(row.value))) return;  // (not changed: the value stays, also where values show the same)
    wchar_t* endp = nullptr;
    const long n = std::wcstol(t.c_str(), &endp, 10);
    const int a = show(row.lo), z = show(row.hi), mn = std::min(a, z), mx = std::max(a, z);
    if (t.empty() || !endp || *endp || n < mn || n > mx) {
        host_.message(tr(L"Type a number from ") + std::to_wstring(mn) + tr(L" to ") + std::to_wstring(mx) + L" (" + row.label + L")");
        b->second->setText(L"");  // (the paint puts the value back)
        invalidate();
        return;
    }
    int best = row.lo, bd = INT_MAX;
    for (int v = row.lo; v <= row.hi; v += row.step)
        if (const int d = std::abs(show(v) - int(n)); d < bd) bd = d, best = v;
    row.set(best);
    invalidate();
}

// The widgets of the layout on the preview (their places, sizes and tips): made from the last preview's layout, not by
// the paint, so that a press finds them before the next paint.
void GenPageView::rebuildWidgets() {
    widgets_.clear();
    shownWidgets.clear();
    const MeleeLayout& L = shownLayout();
    const draw::Rect pv = previewRect;
    if (L.width <= 0 || pv.width() <= 0) return;
    const float k = float(std::min(pv.width(), pv.height())) / float(L.width);
    auto toScreen = [&](float x, float y) { return draw::Point{pv.left + int(std::lround(x * k)), pv.top + int(std::lround(y * k))}; };
    const std::wstring pinned = std::wstring(L"  \x00B7  ") + tr(L"Pinned (a right-click unpins it)");
    // (first: a widget added later wins a click where they meet)
    for (int lake = 0; lake < 2; ++lake)  // (the features that the user added: high ground, lakes)
        for (const MeleePlateau& q : lake ? L.lakes : L.plateaus) {
            if (q.feature < 0) continue;
            Widget w;
            w.kind = Widget::Feature, w.index = q.feature, w.player = q.player, w.at = toScreen(q.x, q.y), w.r = scale(9);  // (its middle: the bases, ramps and the middle mark keep theirs)
            w.tip = lake ? tr(L"A lake: drag it; the wheel sets its size; right-click removes it")
                         : tr(L"High ground: drag it; the wheel sets its size; right-click removes it");
            widgets_.push_back(w);
            shownWidgets.push_back({(lake ? "lake" : "high") + std::to_string(q.feature) + "_" + std::to_string(q.player),
                                    {w.at.x - w.r, w.at.y - w.r, w.at.x + w.r, w.at.y + w.r}});
        }
    if (L.symmetry != MeleeSymmetry::None) {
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
                : n.kind == MeleeNode::Area    ? tr(L"An area's middle: drag it; right-click removes it")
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
    const MeleeLayout& L = shownLayout();
    if (tilesW > 0 && tilesH > 0) {
        const int side = std::min(pv.width(), pv.height());
        if (bitmapVersion_ != tilesVersion || bitmapW_ != side) {
            newpage::paintTiles(tileset, megaColor_, tileColor_, tiles, tilesW, tilesH, side, side, pixels_);
            newpage::toBitmap(pixels_, side, side, bitmap_);
            bitmapVersion_ = tilesVersion, bitmapW_ = side, bitmapH_ = side;
            // (the sketch's colors: the tiles' mean color on its low ground, high ground and water)
            if (sketchKey_ == resultKey_ && sketchW_ > 0 && sketch_.size() == size_t(sketchW_ + 1) * size_t(sketchH_ + 1)) {
                uint64_t sum[3][3] = {}, count[3] = {};
                for (int y = 0; y < sketchH_; ++y)
                    for (int x = 0; x < sketchW_; ++x) {
                        const uint8_t lv = std::min<uint8_t>(2, sketch_[size_t(y) * size_t(sketchW_ + 1) + size_t(x)]);
                        const int px = (x * 2 + 1) * side / (sketchW_ * 2), py = (y * 2 + 1) * side / (sketchH_ * 2);
                        const uint32_t col = pixels_[size_t(py) * size_t(side) + size_t(px)];
                        sum[lv][0] += col >> 16 & 255, sum[lv][1] += col >> 8 & 255, sum[lv][2] += col & 255, ++count[lv];
                    }
                for (int k = 0; k < 3; ++k)
                    if (count[k] > 20) palette_[k] = uint32_t(sum[k][0] / count[k]) << 16 | uint32_t(sum[k][1] / count[k]) << 8 | uint32_t(sum[k][2] / count[k]);
            }
        }
        c.bitmap(bitmap_, {0, 0, bitmapW_, bitmapH_}, {pv.left, pv.top, pv.left + side, pv.top + side}, true);
    }
    // While the tiles are of other choices: the sketch of the new ones (low ground, high ground and water, the cliffs
    // darker), when it came.
    if (liveOn_ && sketchKey_ == wantKey_ && sketchKey_ != resultKey_ && sketchW_ > 0 && sketch_.size() == size_t(sketchW_ + 1) * size_t(sketchH_ + 1)) {
        const int side = std::min(pv.width(), pv.height());
        if (sketchBmpVersion_ != sketchVersion_ || sketchBmpSide_ != side) {
            std::vector<uint32_t> px(size_t(side) * size_t(side));
            auto lvAt = [&](int x, int y) {
                x = std::clamp(x, 0, sketchW_), y = std::clamp(y, 0, sketchH_);
                return std::min<uint8_t>(2, sketch_[size_t(y) * size_t(sketchW_ + 1) + size_t(x)]);
            };
            for (int oy = 0; oy < side; ++oy)
                for (int ox = 0; ox < side; ++ox) {
                    const int x = ox * sketchW_ / side, y = oy * sketchH_ / side;
                    const uint8_t lv = lvAt(x, y);
                    uint32_t col = palette_[lv];
                    if (lvAt(x + 1, y) != lv || lvAt(x, y + 1) != lv) {  // (an edge: darker)
                        const uint32_t r = (col >> 16 & 255) * 3 / 5, g = (col >> 8 & 255) * 3 / 5, bl = (col & 255) * 3 / 5;
                        col = r << 16 | g << 8 | bl;
                    }
                    px[size_t(oy) * size_t(side) + size_t(ox)] = col;
                }
            newpage::toBitmap(px, side, side, sketchBmp_);
            sketchBmpVersion_ = sketchVersion_, sketchBmpSide_ = side;
        }
        c.bitmap(sketchBmp_, {0, 0, side, side}, {pv.left, pv.top, pv.left + side, pv.top + side}, true);
    }
    c.roundBox(pv, draw::kNone, kBorder, float(scale(2)));
    if (L.width <= 0) {
        if (!liveOn_ && tilesW > 0)  // (the terrain types: Shapes' start locations, one on each base)
            for (const MeleeResult::Dot& d : result.dots) {
                const float k = float(std::min(pv.width(), pv.height())) / float(tilesW);
                const draw::Point p{pv.left + int(std::lround(d.x / 32 * k)), pv.top + int(std::lround(d.y / 32 * k))};
                const int r = std::max(2, int(k * 1.6f));
                c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(d.player, 0, 7)], RGB(255, 255, 255));
            }
        c.text(pv, running_ && settings.kind != 3 ? tr(L"Generating the preview\x2026") : L"", kDim, draw::kCenter | draw::kMiddle);  // (Remix: its bar)
        return;
    }
    const float k = float(std::min(pv.width(), pv.height())) / float(L.width);
    auto toScreen = [&](float x, float y) { return draw::Point{pv.left + int(std::lround(x * k)), pv.top + int(std::lround(y * k))}; };
    // The resources and the starts (from the last preview; while the live layout shows, the starts at the mains).
    if (liveOn_) {
        for (const MeleeNode& n : L.nodes)
            if (n.kind == MeleeNode::Main) {
                const draw::Point p = toScreen(n.x, n.y);
                const int r = std::max(2, int(k * 1.6f));
                c.ellipse({p.x - r, p.y - r, p.x + r, p.y + r}, genpage::kPlayerColor[std::clamp(n.player, 0, 7)], RGB(255, 255, 255));
            }
    }
    for (const MeleeResult::Dot& d : liveOn_ ? std::vector<MeleeResult::Dot>{} : result.dots) {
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
    if (L.symmetry != MeleeSymmetry::None) c.ellipse({mid.x - scale(6), mid.y - scale(6), mid.x + scale(6), mid.y + scale(6)}, RGB(30, 30, 30), axis);
    // The links: the main's ramp and the natural's choke (a diamond and a bar), with their width.
    for (size_t i = 0; i < L.links.size(); ++i) {
        const MeleeLink& l = L.links[i];
        if (l.kind == MeleeLink::Path) continue;
        const draw::Point p = toScreen(l.x, l.y);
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
    // The features that the user added: a ring as large as each, with its picture.
    for (int lake = 0; lake < 2; ++lake)
        for (const MeleePlateau& q : lake ? L.lakes : L.plateaus) {
            if (q.feature < 0) continue;
            const draw::Point p = toScreen(q.x, q.y);
            const int r = std::max(scale(6), int(q.radius * k));
            const COLORREF col = lake ? RGB(110, 180, 255) : RGB(225, 190, 120);
            c.ring({p.x - r, p.y - r, p.x + r, p.y + r}, col, std::max(1, scale(2)), draw::LineStyle::Solid);
            c.icon({p.x - scale(8), p.y - scale(8), p.x + scale(8), p.y + scale(8)}, int(lake ? UiIcon::GenLake : UiIcon::GenPlateau), col, scale(16));
        }
    // The bases: a ring as large as their open ground, in the player's color; a main has a size handle.
    for (size_t i = 0; i < L.nodes.size(); ++i) {
        const MeleeNode& n = L.nodes[i];
        const draw::Point p = toScreen(n.x, n.y);
        const int r = std::max(scale(6), int(n.radius * k));
        const COLORREF col = genpage::nodeColor(L, n);
        c.ring({p.x - r, p.y - r, p.x + r, p.y + r}, col, std::max(1, scale(2)), n.kind == MeleeNode::Base || n.kind == MeleeNode::Area ? draw::LineStyle::Dash : draw::LineStyle::Solid);
        if (n.pinned) c.icon({p.x - scale(6), p.y - scale(6), p.x + scale(6), p.y + scale(6)}, int(UiIcon::Pin), RGB(255, 255, 255), scale(12));
        if (n.kind == MeleeNode::Main) {  // (the size handle: on the ring at the right)
            const draw::Point h{p.x + r, p.y};
            c.fill({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, RGB(255, 255, 255));
            c.frame({h.x - scale(4), h.y - scale(4), h.x + scale(4), h.y + scale(4)}, col, 1);
        }
    }
}

// Remix (TER-116): while the remix is made, a bar at the bottom of the preview: the part of the map's tiles that have
// their value (the tiles show in the preview as they come), the try after the first, the time, and Stop (its tiles so
// far stay). As the Remix brush's bar on the map (core/remix_tool.inc).
void GenPageView::paintRemixProgress(draw::Canvas& c, draw::Rect pv) {
    if (!running_ || settings.kind != 3 || userStop_) return;
    if (draw::Host* h = host(); h && !progressTimer_)  // (the time goes on when no new tiles come)
        progressTimer_ = h->timer(250, [this] {
            progressTimer_ = 0;
            invalidate();
        });
    const int bh = scale(40), pad = scale(5), w = std::min(pv.width() - scale(32), scale(440));
    if (w < scale(220)) return;
    const int x = (pv.left + pv.right - w) / 2, y = pv.bottom - scale(16) - bh;
    const draw::Rect bar{x, y, x + w, y + bh};
    c.roundBox(bar, kPanel, kBorderStrong, float(bh / 2));
    const int done = remixProgress_.done.load(std::memory_order_relaxed), total = remixProgress_.total.load(std::memory_order_relaxed);
    const int attempt = remixProgress_.attempt.load(std::memory_order_relaxed);
    wchar_t m[160];
    if (total <= 0) std::swprintf(m, 160, L"%ls", tr(L"Reading the map\x2026"));
    else if (attempt > 1) std::swprintf(m, 160, tr(L"Remixing\x2026 %d%%, try %d"), std::clamp(int(int64_t(done) * 100 / total), 0, 100), attempt);
    else std::swprintf(m, 160, tr(L"Remixing\x2026 %d%%"), std::clamp(int(int64_t(done) * 100 / total), 0, 100));
    const draw::Rect stop{bar.right - pad - scale(76), y + pad, bar.right - pad, bar.bottom - pad};
    const draw::Rect text{x + scale(18), y, stop.left - scale(10), bar.bottom - scale(4)};
    wchar_t t[32];
    const int secs = int(std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart_).count());
    if (secs >= 1) std::swprintf(t, 32, L"%d s", secs);
    else t[0] = 0;  // (the first second: no time)
    const int tw = c.measure(t);
    c.text({text.left, text.top, text.right - tw - scale(8), text.bottom}, m, kText, draw::kMiddle | draw::kEllipsis);
    c.text(text, t, kDim, draw::kMiddle | draw::kRight);
    const draw::Rect track{x + bh / 2, bar.bottom - scale(6), bar.right - bh / 2, bar.bottom - scale(3)};
    const float rr = float((track.bottom - track.top) / 2);
    c.roundBox(track, kBorder, draw::kNone, rr);
    const int fill = track.left + int(int64_t(track.right - track.left) * std::clamp(done, 0, std::max(1, total)) / std::max(1, total));
    if (total > 0 && fill > track.left) c.roundBox({track.left, track.top, fill, track.bottom}, kAccent, draw::kNone, rr);
    const bool over = hot(stop);
    c.roundBox(stop, over ? kCtlHot : kCtl, draw::kNone, float(stop.height() / 2));
    const std::wstring label = tr(L"Stop");
    const int iw = scale(16), gap = scale(6), lw = iw + gap + c.measure(label), lx = (stop.left + stop.right - lw) / 2;
    c.icon({lx, stop.top, lx + iw, stop.bottom}, int(UiIcon::Stop), kText, iw);
    c.text({lx + iw + gap, stop.top, stop.right, stop.bottom}, label, kText, draw::kMiddle);
    hitAdd(stop, [this] { stopRemix(); }, L"Stop the remix. Its tiles so far stay in the preview.");
    hits_.back().name = L"Stop";
}

void GenPageView::paint(draw::Canvas& c) {
    loadTileset();
    if (!resultFor && !running_ && !userStop_ && (previews == 0 || stopped_)) request();  // (the first preview, or one that a close stopped)
    hits_.clear();
    const int W = width(), H = height();
    c.fill({0, 0, W, H}, kBg);
    const int pad = scale(stardraft::kit::kDialogPad), gap = scale(28), rowH = scale(stardraft::kit::kFormRowH);
    const int bh = scale(stardraft::kit::kButtonH), fieldH = scale(stardraft::kit::kFieldH);
    int y = pad - scroll;
    const int x0 = pad, right = W - pad - (bar_.visible() ? scale(stardraft::kit::kScrollBarW) : 0);
    {
        const std::wstring sub = std::wstring(tr(kTilesetNames[settings.era & 7])) + L"  \x00B7  " + std::to_wstring(settings.size) + L" x " +
                                 std::to_wstring(settings.size) + L"  \x00B7  " +
                                 tr(settings.kind == 5   ? L"From an image"
                                    : settings.kind == 3 ? L"From other maps"
                                    : settings.blank     ? (settings.kind == 4 ? L"Blank" : settings.kind == 2 ? L"Blank: RPG" : settings.kind ? L"Blank: Scenario" : L"Blank: Melee")
                                    : settings.kind == 4 ? L"Noise"
                                    : settings.kind == 2 ? L"Noise: RPG"
                                    : settings.kind      ? L"Noise: Scenario"
                                                         : L"Noise: Melee");
        y = kitpaint::drawTitle(c, x0, y, right, {}, true, UiIcon::Map, L"Generate map", sub, false).next + scale(8);
    }
    const int top = y;
    // The preview at the left, as large as the page's height lets it be (a line or two of text under it), and the
    // controls at the right in the width that is left (at least 440, at most 640: the rest stays empty at the right).
    const int ctrlMin = scale(440), ctrlMax = scale(640);
    const int side = std::max(scale(280), std::min(right - x0 - ctrlMin - gap, H - (top + scroll) - pad - 3 * rowH));
    const int ctrlW = std::clamp(right - x0 - side - gap, ctrlMin, ctrlMax);
    const draw::Rect pv{x0, top, x0 + side, top + side};
    previewRect = pv;
    paintPreview(c, pv);
    paintRemixProgress(c, pv);
    int ly = pv.bottom + scale(8);
    {  // Add a feature: a button for each, then a click on the preview places it (Esc: none)
        struct AddButton {
            int what;
            UiIcon icon;
            const wchar_t* label;
            const wchar_t* tip;
        };
        std::vector<AddButton> adds = {
            {0, UiIcon::GenBase, settings.kind == 2 ? L"Town" : L"Base",
             settings.kind == 2 ? L"Add a town: click the place on the preview" : L"Add a base: click the place on the preview (each player gets one)"},
            {1, UiIcon::GenPlateau, L"High ground", L"Add high ground with a ramp: click the place on the preview"},
            {2, UiIcon::GenLake, L"Lake", L"Add a lake: click the place on the preview"}};
        if (settings.kind == 2) adds.push_back({3, UiIcon::GenArea, L"Area", L"Add an area (a field): click the place on the preview"});
        if (settings.kind >= 3) adds.clear();  // (the terrain types: no layout to add to)
        int bx = x0;
        for (const AddButton& a : adds) {
            const std::wstring label = tr(a.label);
            const int w = scale(34) + c.measure(label);
            const draw::Rect r{bx, ly, bx + w, ly + bh};
            const bool on = placing_ == a.what;
            kitpaint::drawButtonFace(c, r, L"", on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
            c.icon({r.left + scale(8), r.top + (bh - scale(16)) / 2, r.left + scale(24), r.top + (bh + scale(16)) / 2}, int(a.icon), on ? kAccent : kText, scale(16));
            c.text({r.left + scale(28), r.top, r.right - scale(6), r.bottom}, label, kText, draw::kMiddle);
            const int what = a.what;
            hitAdd(r, [this, what] { placing_ = placing_ == what ? -1 : what, invalidate(); }, a.tip);
            hits_.back().name = std::wstring(L"Add: ") + a.label;
            shownWidgets.push_back({"add" + std::to_string(what), r});
            bx = r.right + scale(6);
        }
        if (placing_ >= 0)
            c.text({bx + scale(6), ly, x0 + side, ly + bh}, tr(L"Click the place on the preview (Esc: none)"), kDim, draw::kMiddle | draw::kEllipsis);
        ly += bh + scale(8);
    }
    // The numbers under the preview (in tiles) and the check's problem.
    {
        std::wstring line;
        if (settings.kind == 3) {  // (Remix: the map; the isometric terrain that its tiles gave)
            if (resultFor && result.learnedMaps > 0 && !settings.learnFrom.empty()) {
                line = std::wstring(tr(L"Remix of")) + L" " + settings.learnFrom.front().stem().wstring();
                if (settings.remixIsom && result.remixRebuilt > 0)
                    line += L"  \x00B7  " + std::wstring(tr(L"Isometric terrain rebuilt in")) + L" " + std::to_wstring(result.remixRebuilt) + L" " + tr(L"places");
                if (lastRunMs_ > 0) {  // (how long it took, and the tries after the first)
                    wchar_t t[64];
                    std::swprintf(t, 64, L"%.1f s", lastRunMs_ / 1000);
                    line += std::wstring(L"  \x00B7  ") + tr(L"Made in") + L" " + t;
                    if (result.remixTries > 1) line += L", " + std::to_wstring(result.remixTries) + L" " + tr(L"tries");
                }
            }
            if (userStop_ && !running_) line = tr(L"Stopped. Select Generate again or change a setting.");
        } else if (settings.kind >= 4) {  // (Shapes: the bases; Image: the water)
            if (resultFor && settings.kind == 4 && result.bases > 0) line = std::to_wstring(result.bases) + L" " + tr(L"bases");
            if (resultFor && settings.kind == 5 && !settings.imageTiles && result.problem.empty())  // (tiles: no water as such)
                line = std::wstring(tr(L"Water")) + L" " + std::to_wstring(int(std::lround(result.water * 100))) + L"%";
            if (running_) line += std::wstring(line.empty() ? L"" : L"  \x00B7  ") + tr(L"Generating\x2026");
        } else if (result.layout.width > 0) {
            // (an RPG: no rush distance, the players start together)
            line = (settings.kind == 2 ? std::wstring()
                                       : std::wstring(tr(L"Rush")) + L" " + std::to_wstring(int(std::lround(result.rushTiles))) + L" " + tr(L"tiles") + L"  \x00B7  ") +
                   (result.naturalTiles > 0 ? std::wstring(tr(L"Natural")) + L" " + std::to_wstring(int(std::lround(result.naturalTiles))) + L" " + tr(L"tiles") +
                                                  L"  \x00B7  "
                                            : std::wstring()) +
                   std::to_wstring(result.bases) + L" " +
                   tr(L"bases") + L"  \x00B7  " + std::to_wstring(result.ramps) + L" " + tr(L"ramps") + L"  \x00B7  " + tr(L"Water") + L" " +
                   std::to_wstring(int(std::lround(result.water * 100))) + L"%";
            if (running_) line += L"  \x00B7  " + std::wstring(tr(L"Generating\x2026"));
        }
        c.text({x0, ly, x0 + side, ly + rowH}, line, kText, draw::kMiddle | draw::kEllipsis);
        ly += rowH;
        std::wstring warn;
        if (settings.kind == 3 && resultFor && result.learnedMaps == 0)
            warn = tr(settings.learnFrom.empty() ? L"Add a map to remix." : L"Could not read the map. Add another map.");
        else if (settings.kind == 3 && resultFor && !result.ok) warn = tr(L"Some tiles do not fit their neighbors. Select Generate again.");
        else if (settings.kind == 5 && resultFor && result.problem == "no image") warn = tr(L"Select an image.");
        else if (settings.kind == 5 && resultFor && result.problem == "unreadable image") warn = tr(L"Could not read the image. Select a PNG, BMP, GIF or JPEG image.");
        else if (result.layout.width > 0 && !result.ok) warn = tr(L"The check found a problem in every try. Generate again, or move a base, a ramp or a choke.");
        else if (result.tries > 0) warn = tr(L"Seed ") + std::to_wstring(seed) + L", " + tr(L"try ") + std::to_wstring(result.tries + 1);
        if (resultFor && !result.featuresLost.empty() && result.ok)
            warn = tr(L"Added high ground was left out: it covers a base, a path or a choke, or no ramp fits. Drag it to open ground.");
        if (!snapMessage.empty()) warn = snapMessage;
        if (!warn.empty()) {
            c.icon({x0, ly + scale(2), x0 + scale(16), ly + scale(18)}, int(UiIcon::Warning), kWarn, scale(16));
            c.text({x0 + scale(22), ly, x0 + side, ly + rowH}, warn, kWarn, draw::kMiddle | draw::kEllipsis);
            ly += rowH;
        }
    }
    // The controls.
    const int cx = pv.right + gap, cr = std::min(right, cx + ctrlW), labelW = std::min(scale(170), (cr - cx) * 2 / 5);
    int cy = top;
    auto setter = [this](int MeleeSettings::*m) { return [this, m](int v) { settings.*m = v, changed(); }; };
    // The rows that more than one type has (the same row, the same tip in each).
    const MeleeSettings& s0 = settings;
    auto doodadsRow = [&] {
        cy = numberRow(c, cx, cy, labelW, cr, "doodads", L"Doodads", s0.doodads, 0, 100, 1, nullptr, setter(&MeleeSettings::doodads), L"",
                       L"0 none, 67 about 1 doodad for each 100 tiles (most ladder maps), 100 about 2. Doodads go on the map that Create makes, not on the preview.");
    };
    auto highWaterRows = [&](const wchar_t* highTip, bool water) {
        cy = numberRow(c, cx, cy, labelW, cr, "height", L"High ground", s0.height, 0, 100, 1,
                       [](int v) { return int(std::lround(meleeHighShare(v) * 100)); }, setter(&MeleeSettings::height), L"%", highTip);
        if (water)
            cy = numberRow(c, cx, cy, labelW, cr, "water", L"Water", s0.water, 0, 25, 1, nullptr, setter(&MeleeSettings::water), L"%",
                           L"The share of the map that is water");
    };
    auto landShapeRows = [&] {
        cy = sectionRow(c, cx, cr, cy, L"Land shape");
        cy = numberRow(c, cx, cy, labelW, cr, "scale", L"Land scale", s0.landScale, 50, 200, 5, nullptr, setter(&MeleeSettings::landScale), L"%",
                       L"The size of the high ground's shapes and of the water");
        cy = numberRow(c, cx, cy, labelW, cr, "edges", L"Uneven edges", s0.edges, 0, 100, 1, nullptr, setter(&MeleeSettings::edges), L"",
                       L"How uneven the edges of the high ground and of the coast are");
    };
    auto symmetryRows = [&](int value, auto set) {  // (Symmetry: None, Mirror (then its way), Turn 180°)
        const bool mirror = value >= 1 && value <= 3;
        cy = stepsRow(c, cx, cy, labelW, cr, L"Symmetry", genpage::kShapeSymmetry, mirror ? 1 : value, [set, mirror](int v) {
            if (v == 1 && mirror) return;
            set(v);
        });
        if (mirror) cy = stepsRow(c, cx, cy, labelW, cr, L"Mirror", genpage::kMirrors, value, set);
    };
    // (a new kind: the pins and the seeds' list are of the other kind's places)
    auto setKind = [this](int v) {
        if (settings.kind == v) return;
        if (genpage::wayOf(v) == 0) layoutKind_ = v;
        if (v == 3) settings.learnRemix = true;  // (Remix: always the Remix method, TER-110)
        settings.kind = v, pins = {}, snapMessage.clear(), placing_ = -1;
        history = {{seed, pins}}, historySettings = {settings}, historyAt = 0;
        setSeedField();
        changed();
    };
    if (genpage::wayOf(settings.kind) == 0)  // (Noise and Blank: the features)
        cy = stepsRow(c, cx, cy, labelW, cr, L"Features", genpage::kLayouts, settings.kind, setKind);
    if (!(settings.kind == 3 && !settings.learnFrom.empty())) {  // the tileset (Remix: its map's)
        c.text({cx, cy, cx + labelW, cy + rowH}, L"Tileset", kDim, draw::kMiddle);
        if (tileset_.value() != settings.era) tileset_.setValue(settings.era);
        const draw::Rect tr0{cx + labelW, cy + (rowH - fieldH) / 2, cr, cy + (rowH - fieldH) / 2 + fieldH};
        const bool show = tr0.top >= 0 && tr0.bottom <= H;
        if (show) tileset_.setFrame(tr0);
        if (tileset_.visible() != show) tileset_.setVisible(show);
        cy += rowH;
    } else if (tileset_.visible())
        tileset_.setVisible(false);
    MeleeSettings& s = settings;
    placed_.clear();
    {  // the base of the map, beside the title (Noise, Image, Remix, Blank): a segment each, with its icon
        const int ty = top - scale(8) - rowH - scale(4);
        const int by = ty + (rowH - bh) / 2, x1 = cx + labelW, w = cr - x1, n = int(std::size(genpage::kBases));
        c.text({cx, ty, x1 - scale(8), ty + rowH}, L"Make from", kDim, draw::kMiddle | draw::kEllipsis);
        const int value = genpage::wayOf(s.kind, s.blank);
        for (int k = 0; k < n; ++k) {
            const genpage::Step& st = genpage::kBases[k];
            const draw::Rect r{x1 + w * k / n - (k ? 1 : 0), by, x1 + w * (k + 1) / n, by + bh};
            const bool on = st.value == value;
            kitpaint::drawButtonFace(c, r, L"", on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
            const std::wstring label = tr(st.label);
            const int is = scale(16), tw = c.measure(label), gx = (r.left + r.right - is - scale(6) - tw) / 2;
            c.icon({gx, r.top + (bh - is) / 2, gx + is, r.top + (bh + is) / 2}, int(genpage::kBaseIcons[k]), on ? kAccent : kText, is);
            c.text({gx + is + scale(6), r.top, r.right - scale(4), r.bottom}, label, kText, draw::kMiddle | draw::kEllipsis);
            const int v = st.value;
            hitAdd(r, [this, setKind, v] {
                if (v == 0 || v == 6) {  // (Noise and Blank: the features used last)
                    const bool blank = v == 6;
                    if (genpage::wayOf(settings.kind) != 0) return settings.blank = blank, setKind(layoutKind_);
                    if (settings.blank == blank) return;
                    // (another base, the same features: as another kind, the pins go and the seeds' list starts again)
                    settings.blank = blank, pins = {}, snapMessage.clear(), placing_ = -1;
                    history = {{seed, pins}}, historySettings = {settings}, historyAt = 0;
                    setSeedField();
                    return changed();
                }
                settings.blank = false;  // (Image and Remix: no Blank, the layers are used)
                if (v == 3 && settings.kind == 3) return;
                setKind(v);
            }, st.tip);
            hits_.back().name = std::wstring(L"Base: ") + st.label;
        }
    }
    const bool scen = s.kind != 0;
    if (!scen)
    cy = numberRow(c, cx, cy, labelW, cr, "players", L"Players", s.players, 2, 4, 1, nullptr, [this](int v) {
        settings.players = v;
        settings.symmetry = meleeSymmetries(v).front();
        changed();
    }, L"", L"The players of the map: 2 to 4");
    if (!scen) {  // the symmetry: the choices for the players
        const std::vector<MeleeSymmetry> syms = meleeSymmetries(s.players);
        c.text({cx, cy, cx + labelW, cy + rowH}, L"Symmetry", kDim, draw::kMiddle);
        const int x1 = cx + labelW, w = cr - x1, n = int(syms.size()), by = cy + (rowH - bh) / 2;
        for (int k = 0; k < n; ++k) {  // (joined segments)
            const draw::Rect r{x1 + w * k / n - (k ? 1 : 0), by, x1 + w * (k + 1) / n, by + bh};
            const bool on = syms[size_t(k)] == s.symmetry;
            const std::wstring label = syms[size_t(k)] == MeleeSymmetry::Rotate180         ? L"Turn 180\x00B0"
                                       : syms[size_t(k)] == MeleeSymmetry::MirrorBoth      ? L"Mirror both"
                                       : syms[size_t(k)] == MeleeSymmetry::MirrorLeftRight ? L"Left-right"
                                       : syms[size_t(k)] == MeleeSymmetry::MirrorTopBottom ? L"Top-bottom"
                                                                                           : L"Turn";
            kitpaint::drawButtonFace(c, r, label, on ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            if (on) c.roundBox(r, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)), std::max(1, scale(2)));
            const MeleeSymmetry sym = syms[size_t(k)];
            hitAdd(r, [this, sym] { settings.symmetry = sym, changed(); },
                   sym == MeleeSymmetry::Turn              ? L"The players' parts are turned round the middle (the terrain is not exactly the same)"
                   : sym == MeleeSymmetry::MirrorLeftRight ? L"Mirror left and right: each player's part is the same, exactly"
                   : sym == MeleeSymmetry::MirrorTopBottom ? L"Mirror top and bottom: each player's part is the same, exactly"
                                                           : L"Each player's part is the same, exactly");
            hits_.back().name = L"Symmetry: " + label;
        }
        cy += rowH;
    }
    cy = numberRow(c, cx, cy, labelW, cr, "size", L"Map size", s.size, 96, 256, 16, nullptr, setter(&MeleeSettings::size), L"tiles",
                   L"The map's side: 128 as most ladder maps");
    placedDrops_.clear();
    if (s.kind == 4 && !s.blank) cy = layerRows(c, cx, cy, labelW, cr);  // (Noise alone: the layers first)
    if (s.kind == 3) {  // Remix: the map to remix (the first that the user adds)
        cy = sectionRow(c, cx, cr, cy, L"Remix of");
        if (s.learnFrom.empty()) {
            mapsStrip_ = {};
        } else {
            cy = mapCards(c, cx, cy, cr) + scale(8);
        }
        const std::wstring at = tr(L"Add map\x2026");
        const draw::Rect ar = kitpaint::smallButtonRect(c, cx, cy, rowH, at);
        kitpaint::drawButtonFace(c, ar, at, kitpaint::Tone::Normal, hot(ar) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hitAdd(ar, [this] { addLearnMap(); }, L"Select the map to remix. Its tileset is the tileset of the new map.");
        hits_.back().name = L"Add map";
        {
            cy += rowH;
            cy = sectionRow(c, cx, cr, cy, L"Terrain");
            cy = stepsRow(c, cx, cy, labelW, cr, L"Tiles", genpage::kRemixTerrain, s.remixIsom ? 0 : 1,
                          [this](int v) { settings.remixIsom = v == 0, changed(); });
            if (s.remixIsom) {
                symmetryRows(s.remixSymmetry, [this](int v) { settings.remixSymmetry = v, changed(); });
                cy = checkRow(c, cx, cy, labelW, cr, L"Upside-down parts", s.remixFlip, [this](bool v) { settings.remixFlip = v, changed(); },
                              L"Parts of the map can also show top to bottom: more variety, less like the map");
            } else {  // (the map's own tiles: keep the map's layout or mix its parts)
                cy = stepsRow(c, cx, cy, labelW, cr, L"Layout", genpage::kRemixLayouts, s.remixKeepLayout ? 1 : 0,
                              [this](int v) { settings.remixKeepLayout = v == 1, changed(); });
                cy = checkRow(c, cx, cy, labelW, cr, L"Tiles of other maps", s.remixCorpus, [this](bool v) { settings.remixCorpus = v, changed(); },
                              L"Tile pairs from the game's maps of this tileset are used too: fewer tiles do not fit, and the result is a little less like the map");
            }
            {  // Contradictions (when no tile fits: TER-117, TER-119): folded, as their default values suit most maps
                const draw::Rect mr{cx, cy + scale(6), cr, cy + scale(6) + rowH};
                const bool over = hot(mr);
                c.icon({mr.left, mr.top, mr.left + scale(16), mr.bottom}, int(remixMore_ ? UiIcon::ChevronDown : UiIcon::ChevronRight), over ? kText : kDim, scale(14));
                const std::wstring more = tr(L"Contradictions");
                c.text({mr.left + scale(22), mr.top, mr.right, mr.bottom}, more, over ? kText : kDim, draw::kMiddle);
                const int lx = mr.left + scale(30) + c.measure(more);
                c.fill({lx, (mr.top + mr.bottom) / 2, mr.right, (mr.top + mr.bottom) / 2 + 1}, kBorder);
                hitAdd(mr, [this] { remixMore_ = !remixMore_, invalidate(); }, remixMore_ ? L"Hide the settings for tiles that do not fit" : L"Show the settings for tiles that do not fit");
                hits_.back().name = L"Contradictions";
                cy = mr.bottom + scale(6);
            }
            if (s.remixIsom && remixMore_) {  // (when no tile fits: how hard it tries before it starts the map again, TER-117)
                cy = numberRow(c, cx, cy, labelW, cr, "rattempts", L"Attempts before restarting", s.remixAttempts, 0, 10000, 50, nullptr,
                               [this](int v) { settings.remixAttempts = v, changed(); }, L"",
                               L"When no tile fits, the remix goes back a little and tries again. After this many attempts it starts the map again. 0 starts again at once.");
                cy = numberRow(c, cx, cy, labelW, cr, "rgoback", L"Go back", s.remixGoBack, 1, 10, 1, [](int v) { return v * 4; },
                               [this](int v) { settings.remixGoBack = v, changed(); }, L"%",
                               L"How far back an attempt can go, in parts of the map. Further back helps on hard maps, but takes longer.");
                cy = numberRow(c, cx, cy, labelW, cr, "rrestarts", L"Restarts", s.remixRestarts, 1, 1000, 10, nullptr,
                               [this](int v) { settings.remixRestarts = v, changed(); }, L"",
                               L"How many times the remix starts the map again before it stops. Stop ends it at any time.");
            } else if (remixMore_) {  // (the map's own tiles: it repairs in place, and does not start again: TER-119)
                cy = numberRow(c, cx, cy, labelW, cr, "rtrepairs", L"Repairs before forcing a tile", s.remixTileRepairs, 1, 1000, 4, nullptr,
                               [this](int v) { settings.remixTileRepairs = v, changed(); }, L"",
                               L"When no tile fits, the remix makes the area round it again. After this many repairs at one place, it puts a tile there that does not fit.");
                cy = numberRow(c, cx, cy, labelW, cr, "rtfixes", L"Fix passes", s.remixTileFixes, 0, 50, 1, nullptr,
                               [this](int v) { settings.remixTileFixes = v, changed(); }, L"",
                               L"After the map is filled, how many times the remix makes the areas with tiles that do not fit again.");
                cy = numberRow(c, cx, cy, labelW, cr, "rttries", L"Tries", s.remixTileTries, 1, 100, 1, nullptr,
                               [this](int v) { settings.remixTileTries = v, changed(); }, L"",
                               L"When the result's terrain is far from the source map's, the remix makes the map again, up to this many times, and keeps the best.");
            }
        }
    }
    if (s.kind == 4) {  // Shapes: the symmetry, the bases, the terrain and the land's shape
        symmetryRows(s.shapeSymmetry, [this](int v) { settings.shapeSymmetry = v, changed(); });
        cy = sectionRow(c, cx, cr, cy, L"Bases");
        cy = numberRow(c, cx, cy, labelW, cr, "sbases", L"Bases", s.shapeBases, 0, 8, 1, nullptr,
                       [this](int v) {  // (0 or 2 to 8: one base alone is not round the map)
                           if (v == 1) v = settings.shapeBases == 0 ? 2 : 0;
                           settings.shapeBases = v, changed();
                       },
                       L"", L"0, or 2 to 8 bases round the map, each with a start location (a symmetry keeps a number that it can copy)");
        if (s.shapeBases > 0) {
            cy = checkRow(c, cx, cy, labelW, cr, L"Paths", s.shapePaths, [this](bool v) { settings.shapePaths = v, changed(); },
                          L"On: ground with no water or cliffs joins each base to the next");
            cy = stepsRow(c, cx, cy, labelW, cr, L"Bases on", genpage::kBasesOn, s.shapeBasesHigh ? 1 : 0,
                          [this](int v) { settings.shapeBasesHigh = v == 1, changed(); });
        }
        cy = sectionRow(c, cx, cr, cy, L"Terrain");
        doodadsRow();
        cy = stepsRow(c, cx, cy, labelW, cr, L"Smallest shape", genpage::kSmallest, s.shapeHalf ? 1 : 0, [this](int v) { settings.shapeHalf = v == 1, changed(); });
    }
    if (s.kind == 5) {  // Image: the image, how it is read, the terrain
        cy = sectionRow(c, cx, cr, cy, L"Image");
        c.text({cx, cy, cr, cy + rowH}, s.image.empty() ? std::wstring(tr(L"No image")) : s.image.filename().wstring(), s.image.empty() ? kDim : kText,
               draw::kMiddle | draw::kEllipsis);
        cy += rowH;
        const std::wstring ct = tr(L"Select image\x2026");
        const draw::Rect ir = kitpaint::smallButtonRect(c, cx, cy, rowH, ct);
        kitpaint::drawButtonFace(c, ir, ct, kitpaint::Tone::Normal, hot(ir) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
        hitAdd(ir, [this] { chooseImage(); }, L"A PNG, BMP, GIF or JPEG image: a drawing, a photo or a height map");
        hits_.back().name = L"Select image";
        cy += rowH;
        if (!s.image.empty()) {  // (the image's choices: once there is an image)
            cy = stepsRow(c, cx, cy, labelW, cr, L"Fit", genpage::kImageFit, s.imageCrop ? 1 : 0, [this](int v) { settings.imageCrop = v == 1, changed(); });
            cy = stepsRow(c, cx, cy, labelW, cr, L"Make as", genpage::kImageMake, s.imageTiles ? 1 : 0, [this](int v) { settings.imageTiles = v == 1, changed(); });
            if (s.imageTiles)
                cy = stepsRow(c, cx, cy, labelW, cr, L"Match", genpage::kImageMatch, s.imageMatchLight ? 1 : 0,
                              [this](int v) { settings.imageMatchLight = v == 1, changed(); });
            else
            cy = stepsRow(c, cx, cy, labelW, cr, L"Read as", genpage::kImageRead, s.imageColors ? 1 : 0, [this](int v) { settings.imageColors = v == 1, changed(); });
            if (!s.imageTiles && !s.imageColors) {
                cy = numberRow(c, cx, cy, labelW, cr, "iwater", L"Water below", s.imageWater, 0, 100, 1, nullptr,
                               [this](int v) { settings.imageWater = v, settings.imageHigh = std::max(settings.imageHigh, v), changed(); }, L"%",
                               L"Parts darker than this are water (0: no water)");
                cy = numberRow(c, cx, cy, labelW, cr, "ihigh", L"High ground above", s.imageHigh, 0, 100, 1, nullptr,
                               [this](int v) { settings.imageHigh = v, settings.imageWater = std::min(settings.imageWater, v), changed(); }, L"%",
                               L"Parts lighter than this are high ground (100: no high ground)");
                cy = checkRow(c, cx, cy, labelW, cr, L"Invert", s.imageInvert, [this](bool v) { settings.imageInvert = v, changed(); },
                              L"On: dark parts are high ground and light parts are water");
            }
        }
        if (!s.imageTiles) {  // (tiles: no doodads, no patches)
            cy = sectionRow(c, cx, cr, cy, L"Terrain");
            doodadsRow();
            cy = layerRows(c, cx, cy, labelW, cr);
        }
    }
    if (s.kind <= 2) {  // (the layout types: the bases or areas, the terrain and the land's shape)
    cy = sectionRow(c, cx, cr, cy, s.kind == 2 ? L"Areas" : L"Bases");
    if (s.kind == 2) {
        cy = stepsRow(c, cx, cy, labelW, cr, L"World", genpage::kWorlds, s.world, [this](int v) { settings.world = v, changed(); });
        cy = numberRow(c, cx, cy, labelW, cr, "rstarts", L"Start locations", s.starts, 1, kScenarioMaxStarts, 1, nullptr, setter(&MeleeSettings::starts), L"",
                       L"The players' start locations, together in the first town");
        cy = numberRow(c, cx, cy, labelW, cr, "areas", L"Areas", s.areas, 3, 24, 1, nullptr,
                       [this](int v) { settings.areas = v, settings.towns = std::min(settings.towns, std::min(8, v)), changed(); }, L"",
                       L"Fields, highlands and lakes (Fields) or islands (Islands), each with its middle");
        cy = numberRow(c, cx, cy, labelW, cr, "towns", L"Towns", s.towns, 1, 8, 1, nullptr,
                       [this](int v) { settings.towns = std::min(v, settings.areas), changed(); }, L"", L"Areas with a town's flat ground, the farthest apart");
        cy = numberRow(c, cx, cy, labelW, cr, "corr", L"Corridor width", s.corridor, 3, 8, 1, nullptr, setter(&MeleeSettings::corridor), L"tiles",
                       L"Tiles across the ways between the areas");
        cy = checkRow(c, cx, cy, labelW, cr, L"Resources", s.resources, [this](bool v) { settings.resources = v, changed(); },
                      L"Each town has minerals and gas");
    } else if (scen) {
        cy = numberRow(c, cx, cy, labelW, cr, "starts", L"Start locations", s.starts, 1, kScenarioMaxStarts, 1, nullptr,
                       [this](int v) { settings.starts = v, settings.bases = std::max(settings.bases, v), changed(); }, L"",
                       L"The players' start locations: the bases farthest apart");
        cy = numberRow(c, cx, cy, labelW, cr, "total", L"Bases", s.bases, 2, kScenarioMaxBases, 1, nullptr,
                       [this](int v) { settings.bases = v, settings.starts = std::min(settings.starts, v), changed(); }, L"",
                       L"All the bases, with the start locations");
        cy = numberRow(c, cx, cy, labelW, cr, "schoke", L"Choke width", s.chokeWidth, 2, 8, 1, nullptr, setter(&MeleeSettings::chokeWidth), L"tiles",
                       L"Tiles between the two plateaus that make a choke on a long path");
    } else {
        cy = numberRow(c, cx, cy, labelW, cr, "bases", L"Bases per player", s.basesPerPlayer, 2, 8, 1, nullptr, setter(&MeleeSettings::basesPerPlayer),
                       L"", L"With the main and the natural; most ladder maps have 4 or 5");
        cy = numberRow(c, cx, cy, labelW, cr, "rush", L"Rush distance", s.rush, 0, 100, 1,
                       [this](int v) { return meleeRushTarget(settings.players, v) * settings.size / 128; }, setter(&MeleeSettings::rush), L"tiles",
                       L"Start to start by ground, close positions");
    }
    cy = sectionRow(c, cx, cr, cy, L"Terrain");
    cy = numberRow(c, cx, cy, labelW, cr, "open", L"Openness", s.openness, 0, 100, 1, nullptr, setter(&MeleeSettings::openness), L"",
                   L"Path width: 6 tiles at 0, 8 at 50 (most ladder maps), 10 at 100");
    highWaterRows(L"The share of the walkable ground that is high ground; 42% as most ladder maps", !(s.kind == 2 && s.world == 1));  // (an RPG of islands: the sea is the World's)
    if (s.water > 0 && s.kind != 2)
        cy = stepsRow(c, cx, cy, labelW, cr, L"Water place", genpage::kWaterPlace, s.waterCoast ? 1 : 0,
                      [this](int v) { settings.waterCoast = v == 1, changed(); });
    doodadsRow();
    landShapeRows();
    if (!s.blank) cy = layerRows(c, cx, cy, labelW, cr);  // (the features put the water and the high ground: the layers add the patches)
    }
    cy += scale(8);
    {  // the seed row: the code, then Unpin all (only when something is pinned) and Random settings at its right (on a
       // row of their own under the buttons when the code would get less than 200 wide); then Copy, Generate again,
       // Back, Forward
        c.text({cx, cy, cx + labelW, cy + rowH}, L"Seed", kDim, draw::kMiddle);
        const int gapB = scale(stardraft::kit::kButtonGap);
        const int n = int(pins.nodes.size() + pins.links.size());
        const std::wstring rt = tr(L"Random settings");
        const std::wstring ut = n ? tr(L"Unpin all") + std::wstring(L" (") + std::to_wstring(n) + L")" : std::wstring();
        draw::Rect rr0 = kitpaint::smallButtonRect(c, 0, 0, rowH, rt);
        rr0.right += scale(22);  // (room for the dice)
        const draw::Rect ur0 = n ? kitpaint::smallButtonRect(c, 0, 0, rowH, ut) : draw::Rect{};
        const int extrasW = (rr0.right - rr0.left) + gapB + (n ? (ur0.right - ur0.left) + gapB : 0);
        const bool inRow = cr - extrasW - (cx + labelW) >= scale(200);
        auto extras = [&](int y) {  // (Random settings at the right end, Unpin all at its left)
            const draw::Rect rr{cr - (rr0.right - rr0.left), y + (rowH - (rr0.bottom - rr0.top)) / 2, cr, y + (rowH - (rr0.bottom - rr0.top)) / 2 + (rr0.bottom - rr0.top)};
            kitpaint::drawButtonFace(c, rr, L"", kitpaint::Tone::Normal, hot(rr) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            {  // (the dice, then the text)
                const int is = scale(16), tw = c.measure(rt), gx = (rr.left + rr.right - is - scale(6) - tw) / 2;
                c.icon({gx, (rr.top + rr.bottom - is) / 2, gx + is, (rr.top + rr.bottom + is) / 2}, int(UiIcon::Shuffle), hot(rr) ? kAccent : kText, is);
                c.text({gx + is + scale(6), rr.top, rr.right, rr.bottom}, rt, kText, draw::kMiddle);
            }
            hitAdd(rr, [this] { randomSettings(); }, L"Random values for the settings and a new seed (the tileset and the map size stay; the pins go)");
            hits_.back().name = L"Random settings";
            if (n) {
                const int w = ur0.right - ur0.left;
                const draw::Rect r{rr.left - gapB - w, rr.top, rr.left - gapB, rr.bottom};
                kitpaint::drawButtonFace(c, r, ut, kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                hitAdd(r, [this] { unpinAll(); }, L"The bases, ramps and chokes that you moved or set go back to the seed");
                hits_.back().name = L"Unpin all";
            }
        };
        if (inRow) extras(cy);
        const draw::Rect fr{cx + labelW, cy + (rowH - fieldH) / 2, inRow ? cr - extrasW : cr, cy + (rowH - fieldH) / 2 + fieldH};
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
                   {L"Generate again", L"A new seed: the settings and the pins stay (Space)", [this] { generateAgain(); }, true},
                   {L"Back", L"The try before (Alt+Left)", [this] { historyStep(-1); }, historyAt > 0},
                   {L"Forward", L"The try after (Alt+Right)", [this] { historyStep(1); }, historyAt + 1 < int(history.size())}};
        const int widths[4] = {2, 4, 2, 2};
        int at = x1;
        for (int k = 0; k < 4; ++k) {
            const int bw = w * widths[k] / 10;
            const draw::Rect r{at, by, at + bw - (k < 3 ? bgap : 0), by + bh};
            button(c, r, bs[k].label, k == 1, bs[k].run, bs[k].tip, bs[k].enabled);
            at += bw;
        }
        cy += rowH;
        if (!inRow) {
            cy += scale(4);
            extras(cy);
            cy += rowH;
        }
    }
    cy += scale(8);
    if (s.kind <= 2) {  // Advanced (closed by default; the features' bases and resources)
        const draw::Rect hr{cx, cy, cr, cy + rowH};
        c.icon({cx, cy + (rowH - scale(16)) / 2, cx + scale(16), cy + (rowH + scale(16)) / 2}, int(advancedOpen ? UiIcon::ChevronDown : UiIcon::ChevronRight),
               kText, scale(16));
        c.text({cx + scale(22), cy, cr, cy + rowH}, L"Advanced", hot(hr) ? kAccent : kText, draw::kMiddle);
        hitAdd(hr, [this] { advancedOpen = !advancedOpen, invalidate(); }, advancedOpen ? L"Hide the advanced settings" : L"Show the advanced settings");
        cy += rowH;
        if (advancedOpen) {
            if (!scen) {
                cy = numberRow(c, cx, cy, labelW, cr, "mainsize", L"Main size", s.mainSize, 500, 1200, 50, nullptr, setter(&MeleeSettings::mainSize),
                               L"tiles", L"Tiles of the main's high ground; 800 as most ladder maps");
                cy = numberRow(c, cx, cy, labelW, cr, "ramp", L"Ramp width", s.rampWidth, 1, 4, 1, nullptr, setter(&MeleeSettings::rampWidth), L"slopes",
                               L"Slopes of the main's ramp, where the cliff takes them");
                cy = numberRow(c, cx, cy, labelW, cr, "choke", L"Choke width", s.chokeWidth, 2, 8, 1, nullptr, setter(&MeleeSettings::chokeWidth), L"tiles",
                               L"Tiles across the natural's way out");
            }
            cy = numberRow(c, cx, cy, labelW, cr, "mainf", scen ? L"Start fields" : L"Main fields", s.mainFields, 5, 10, 1, nullptr,
                           setter(&MeleeSettings::mainFields), L"", L"");
            cy = checkRow(c, cx, cy, labelW, cr, scen ? L"Start geyser" : L"Main geyser", s.mainGeysers > 0,
                          [this](bool v) { settings.mainGeysers = v ? 1 : 0, changed(); });
            if (!scen) {
                cy = numberRow(c, cx, cy, labelW, cr, "natf", L"Natural fields", s.naturalFields, 5, 10, 1, nullptr, setter(&MeleeSettings::naturalFields),
                               L"", L"");
                cy = checkRow(c, cx, cy, labelW, cr, L"Natural geyser", s.naturalGeysers > 0,
                              [this](bool v) { settings.naturalGeysers = v ? 1 : 0, changed(); });
            }
            cy = numberRow(c, cx, cy, labelW, cr, "othf", L"Other fields", s.otherFields, 5, 10, 1, nullptr, setter(&MeleeSettings::otherFields), L"", L"");
            cy = checkRow(c, cx, cy, labelW, cr, L"Other geyser", s.otherGeysers > 0, [this](bool v) { settings.otherGeysers = v ? 1 : 0, changed(); });
        }
    }
    for (auto& [i, dd] : layerDrops_) {  // (the layers' dropdowns not shown now: hidden)
        const bool show = placedDrops_.count(i) > 0;
        if (dd->visible() != show) dd->setVisible(show);
    }
    for (auto& [id, box] : boxes_) {  // (the boxes of rows not shown now: hidden)
        const bool show = placed_.count(id) > 0;
        if (!show && box->hasFocus())
            if (draw::Host* h = box->host()) h->focus(*this);
        if (box->visible() != show) box->setVisible(show);
    }
    // Create and Cancel: under the controls, at the right (the preview's column may go lower: its text rows).
    const int bottom = cy + scale(16);
    const int cw = kitpaint::buttonWidth(c, L"Cancel"), crw = kitpaint::buttonWidth(c, L"Create"), bgap = scale(stardraft::kit::kButtonGap);
    button(c, {cr - cw, bottom, cr, bottom + bh}, L"Cancel", false, [this] { cancelPage(); }, fromMenu ? L"Close the page" : L"Back to the New page");
    button(c, {cr - cw - bgap - crw, bottom, cr - cw - bgap, bottom + bh}, L"Create", true, [this] { create(); },
           L"Make this map in a tab of its own, with its doodads");
    footer = {cr - cw - bgap - crw, bottom, cr, bottom + bh};
    height_ = std::max(bottom + bh, ly) + pad + scroll;
    const bool bar = height_ > H;
    if (bar) {
        const int bw2 = scale(stardraft::kit::kScrollBarW);
        bar_.setFrame({W - bw2, 0, W, H});
        bar_.setRange(height_, H);
        bar_.setPos(scroll);
    }
    if (bar_.visible() != bar) bar_.setVisible(bar), invalidate();
}

// The pins with the open drag's widget at its place (in player 0's part), snapped to the rules.
MeleePins GenPageView::dragPins(std::wstring* why) const {
    MeleePins pins = this->pins;
    std::wstring snapMessage;
    const MeleeLayout& L = drag_.base;
    const Widget& w = drag_.w;
    auto finish = [&] {
        if (why) *why = snapMessage;
        return pins;
    };
    if (w.kind == Widget::Node || w.kind == Widget::Size) {
        if (w.index < 0 || size_t(w.index) >= L.nodes.size()) return finish();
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
                if (const int at = slotNode(after, n.slot); at >= 0) pins.node(n.slot)->x = after.nodes[size_t(at)].x, pins.node(n.slot)->y = after.nodes[size_t(at)].y;
            }
    } else if (w.kind == Widget::Feature) {
        if (w.index < 0 || size_t(w.index) >= pins.features.size()) return finish();
        float x0, y0;
        L.fromPlayer(w.player, drag_.x, drag_.y, x0, y0);  // (player 0's place of the copy)
        MeleePins::Feature& f = pins.features[size_t(w.index)];
        f.x = std::clamp(x0, 0.0f, float(L.width)), f.y = std::clamp(y0, 0.0f, float(L.height));
    } else if (w.kind == Widget::Ramp || w.kind == Widget::Choke) {
        if (w.index < 0 || size_t(w.index) >= L.links.size()) return finish();
        const MeleeLink& l = L.links[size_t(w.index)];
        // (the place round the main's edge or round the natural, in player 0's part: the angle from the default way)
        const int p0 = l.player;
        float mx, my;
        L.fromPlayer(p0, drag_.x, drag_.y, mx, my);
        const int a0 = L.nodeOf(0, w.kind == Widget::Ramp ? 0 : 1), n0 = L.nodeOf(0, 1);
        int src = -1;
        for (size_t i = 0; i < L.links.size(); ++i)
            if (L.links[i].player == 0 && L.links[i].kind == l.kind) src = int(i);
        if (a0 < 0 || n0 < 0 || src < 0) return finish();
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
    return finish();
}

// A feature at (x, y) (tiles, any player's part): a base, a town or an area (pinned, snapped to the rules), or high
// ground or a lake (in player 0's part: each player gets one).
void GenPageView::placeAt(int what, float x, float y) {
    const MeleeLayout& L = shownLayout();
    float x0, y0;
    int best = 0;  // (the player whose part it is: the nearest main)
    float bd = 1e9f;
    for (const MeleeNode& n : L.nodes)
        if (n.kind == MeleeNode::Main && genpageDist(x, y, n.x, n.y) < bd) bd = genpageDist(x, y, n.x, n.y), best = n.player;
    L.fromPlayer(best, x, y, x0, y0);
    snapMessage.clear();
    if (what == 1 || what == 2) {
        if (pins.features.size() >= 32) return host_.message(tr(L"At most 32 added features"));
        pins.features.push_back({what == 2 ? MeleePins::Feature::Lake : MeleePins::Feature::HighGround, x0, y0, what == 2 ? 7.0f : 8.0f});
        pinsChanged();
        return;
    }
    int slot = 100;
    for (const MeleePins::Node& p : pins.nodes) slot = std::max(slot, p.slot + 1);
    MeleePins::Node pn{slot, x0, y0, 0, false};
    pn.area = what == 3;
    pins.nodes.push_back(pn);
    std::vector<std::pair<int, MeleeSnap>> snaps;
    const MeleeLayout after = meleeLayout(settings, seed, pins, &snaps);
    for (const auto& [sl, sn] : snaps)
        if (sl == slot && sn.moved) {
            snapMessage = tr(L"Moved: the new base went to the nearest free place");
            if (const int at = slotNode(after, slot); at >= 0) pins.node(slot)->x = after.nodes[size_t(at)].x, pins.node(slot)->y = after.nodes[size_t(at)].y;
        }
    pinsChanged();
}

// The end of a widget's drag: its pin, snapped to the rules.
void GenPageView::dropWidget() {
    std::wstring why;
    pins = dragPins(&why);
    snapMessage = why;
    pinsChanged();
}

bool GenPageView::mouse(const draw::MouseEvent& e) {
    if (!drag_.on) rebuildWidgets();  // (a preview or a live layout that came after the last paint)
    const MeleeLayout& L = shownLayout();
    const float k = previewRect.width() > 0 && L.width > 0 ? float(std::min(previewRect.width(), previewRect.height())) / float(L.width) : 1.0f;
    auto toTiles = [&](draw::Point p, float& x, float& y) { x = float(p.x - previewRect.left) / k, y = float(p.y - previewRect.top) / k; };
    switch (e.kind) {
    case draw::MouseKind::Move:
    case draw::MouseKind::Leave:
        if (drag_.on && e.kind == draw::MouseKind::Move) {
            toTiles(e.pt, drag_.x, drag_.y);
            drag_.moved |= std::abs(e.pt.x - drag_.from.x) + std::abs(e.pt.y - drag_.from.y) > scale(3);
            if (drag_.moved) dragMoved();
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
        if (e.button == 1 && drag_.on) return true;  // (not while a drag is open: its widget's index stays)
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
                } else if (n.slot >= 2 && n.kind != MeleeNode::Main) {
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
            if (w.kind == Widget::Feature && w.index >= 0 && size_t(w.index) < pins.features.size()) {
                pins.features.erase(pins.features.begin() + w.index);
                snapMessage.clear();
                pinsChanged();
                return true;
            }
            return false;
        }
        if (e.button != 0) return false;
        // A feature waiting for its place: here.
        if (placing_ >= 0 && previewRect.contains(e.pt) && L.width > 0) {
            float x, y;
            toTiles(e.pt, x, y);
            const int what = placing_;
            placing_ = -1;
            placeAt(what, x, y);
            return true;
        }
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
            drag_.on = true, drag_.w = w, drag_.from = e.pt, drag_.base = L;
            toTiles(e.pt, drag_.x, drag_.y);
            if (host()) host()->capture(*this, true);
            return true;
        }
        // A double click on the preview's ground: a base there (pinned).
        if (e.kind == draw::MouseKind::DoubleClick && previewRect.contains(e.pt) && L.width > 0) {
            float x, y;
            toTiles(e.pt, x, y);
            placeAt(0, x, y);
            return true;
        }
        const int hi = hitAt(e.pt);
        if (hi < 0) return false;
        for (auto& [id, box] : boxes_)  // (a box being typed in: its number first, then the arrows, the slider ... set theirs)
            if (box->hasFocus())
                if (draw::Host* fh = box->host()) {
                    fh->focus(*this);
                    if (box->hasFocus()) commitBox(id);
                }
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
            if (timer_)
                if (draw::Host* h = host()) h->cancelTimer(timer_), timer_ = 0;
            if (moved) dropWidget();  // (before the capture goes: captureLost ends the drag)
            drag_ = {};
            if (resultFor) liveOn_ = false;  // (the drag's preview came already: it is for the pins)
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
        if (const int wi = widgetAt(e.pt); wi >= 0 && !e.exact) {  // the width of a ramp or a choke; a feature's size
            const Widget& w = widgets_[size_t(wi)];
            if (w.kind == Widget::Feature && w.index >= 0 && size_t(w.index) < pins.features.size()) {
                float& r = pins.features[size_t(w.index)].radius;
                r = std::clamp(r + float(notches), 4.0f, 24.0f);
                pinsChanged();
                return true;
            }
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
        if (mapsMax_ > 0 && mapsStrip_.contains(e.pt)) {  // (the added maps' row: to the side)
            const bool across = e.horizontal || (e.mods & draw::kShift);
            const int d = e.exact ? -int(std::lround(across ? e.panX : e.panY)) : int(std::lround(e.wheel * scale(96))) * (e.horizontal ? 1 : -1);
            mapsScroll_ = std::clamp(mapsScroll_ + d, 0, mapsMax_);
            invalidate();
            return true;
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
