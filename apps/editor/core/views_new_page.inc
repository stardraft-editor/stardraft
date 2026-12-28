// The New map page (portable, core.inc; docs/dev/new-map-page-plan.md; docs/spec/terrain.md TER-85 to TER-96, TER-122): one
// page makes a map. The start page's card selected its kind (a classic map, an EUD project, a Cosmonarchy BW map). Left:
// Start from (Blank, Noise, Image, Remix, Copy a map) and, for Blank and Noise, Features (None, Melee, Scenario, RPG).
// Middle: a large live preview, made again after each change (the generator's on a worker thread), with widgets for the
// layout's large features: each player's main (drag; its size handle), the natural and the other bases (drag; a
// double-click on the preview adds one, a right-click removes one), the main's ramp and the natural's choke (drag round
// their edge; the wheel sets their width), and the symmetry's middle (a click: the next symmetry). A moved or set widget
// is pinned: New seed keeps it (a right-click unpins it; Unpin all). Under the preview: Back, Forward, New seed and
// Random settings. Right: the shared settings (an EUD project's name and folder, the tileset, the size, the players, the
// format), the source's main settings, the features' settings, and Advanced (closed) with the rest, the terrain layers
// and the seed code. Bottom: Cancel and Create (the same map, with doodads, in a tab of its own).
// This file: the page's choices and its class. views_new_page_rows.inc: the rows and the preview.
// views_new_page_paint.inc: the page's layout and its input. The host (sdl_new_page.inc) makes the map, picks the files
// and closes the page.

#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <thread>


// The program's part of the New map page (sdl_new_page.inc).
class NewPageHost {
public:
    virtual ~NewPageHost() = default;
    // The folder that new projects go into (the default of the Location field).
    virtual std::filesystem::path defaultFolder() = 0;
    // A folder chosen by the user ("": none).
    virtual std::wstring pickFolder(const std::wstring& title) = 0;
    // Map files chosen by the user (a mod's maps).
    virtual std::vector<std::filesystem::path> pickMaps() = 0;
    // An output file's name chosen by the user, starting from `name` ("": none).
    virtual std::wstring pickOutputFile(const std::wstring& name) = 0;
    // A map file chosen by the user ("": none): Copy a map's map, Remix's Add map.
    virtual std::wstring pickMapFile() = 0;
    // An image file chosen by the user ("": none): Image's Select image.
    virtual std::wstring pickImageFile() = 0;
    // Cancel: the page closes (the open map or the start page shows again).
    virtual void cancel() = 0;
    // Makes the map (or the project) with the page's choices (NewPageView's members).
    virtual bool make() = 0;
    // Shows a message in the status bar (what is wrong with the choices, what was made).
    virtual void message(const std::wstring& text) = 0;
    virtual void copyText(const std::wstring& text) = 0;
    // The page's height or its place changed: the host repaints.
    virtual void pageChanged() {}
    // A map file's small picture (as the start page's recent maps; nullptr until it is made) and its details.
    virtual draw::Bitmap* mapPicture(const std::filesystem::path&) { return nullptr; }
    virtual std::wstring mapDetails(const std::filesystem::path&) { return {}; }
};

namespace newpage {

// The average color of each minitile of each megatile (4 x 4 per megatile), 0x00RRGGBB, for the previews.
std::vector<uint32_t> megaColors(const Tileset& ts) {
    std::vector<uint32_t> out(ts.megatiles.size() * 16, 0);
    for (size_t m = 0; m < ts.megatiles.size(); ++m)
        for (int k = 0; k < 16; ++k) {
            const size_t mini = ts.megatiles[m][k] >> 1;
            if (mini >= ts.minitiles.size()) continue;
            uint32_t sum[3] = {0, 0, 0};
            for (uint8_t idx : ts.minitiles[mini]) {
                const Rgb& c = ts.palette[idx];
                sum[0] += c.r, sum[1] += c.g, sum[2] += c.b;
            }
            out[m * 16 + k] = (sum[0] / 64) << 16 | (sum[1] / 64) << 8 | (sum[2] / 64);
        }
    return out;
}

// The average color of each megatile (from the averages of its minitiles).
std::vector<uint32_t> tileColors(const std::vector<uint32_t>& mega) {
    std::vector<uint32_t> out(mega.size() / 16, 0);
    for (size_t m = 0; m < out.size(); ++m) {
        uint32_t sum[3] = {0, 0, 0};
        for (int k = 0; k < 16; ++k) {
            const uint32_t c = mega[m * 16 + size_t(k)];
            sum[0] += c >> 16 & 255, sum[1] += c >> 8 & 255, sum[2] += c & 255;
        }
        out[m] = (sum[0] / 16) << 16 | (sum[1] / 16) << 8 | (sum[2] / 16);
    }
    return out;
}

// The map's tiles: a blank map filled with `terrain`, or (`generate`) terrain generated with `p`.
bool makeTiles(const Tileset& ts, const TerrainGenParams& p, bool generate, uint16_t terrain, std::vector<uint16_t>& tiles, int& tw, int& th) {
    Chk chk;
    IsomGrid grid;
    std::string err;
    if (!grid.create(chk, p.width, p.height, p.era, generate ? uint16_t(1) : terrain, ts, err)) return false;
    if (generate && !generateTerrain(chk, ts, p, err)) return false;
    TerrainLayer t = readTerrain(chk);
    tiles = std::move(t.tiles), tw = t.width, th = t.height;
    return true;
}

// A picture of the tiles, `pw` x `ph` pixels (made at that size, not stretched): the tiles' own pixels when a tile has
// 8 pixels or more, the average colors of its minitiles from 3, else the average color of each tile.
void paintTiles(const Tileset& ts, const std::vector<uint32_t>& mega, const std::vector<uint32_t>& tileAvg, const std::vector<uint16_t>& tiles, int tw,
                int th, int pw, int ph, std::vector<uint32_t>& px) {
    px.assign(size_t(std::max(0, pw)) * std::max(0, ph), 0);
    if (tw <= 0 || th <= 0 || pw <= 0 || ph <= 0 || tiles.size() < size_t(tw) * th) return;
    const int perTile = pw / tw;
    std::vector<int> megaOf(tiles.size());
    for (size_t i = 0; i < tiles.size(); ++i) megaOf[i] = ts.megatileFor(tiles[i]);
    for (int oy = 0; oy < ph; ++oy) {
        const int my = int((int64_t(oy) * 2 + 1) * th * 32 / (int64_t(ph) * 2));  // the map pixel at the middle of this one
        for (int ox = 0; ox < pw; ++ox) {
            const int mx = int((int64_t(ox) * 2 + 1) * tw * 32 / (int64_t(pw) * 2));
            const int m = megaOf[size_t(my / 32) * tw + mx / 32];
            if (m < 0 || size_t(m) >= ts.megatiles.size()) continue;
            const int k = (my % 32 / 8) * 4 + mx % 32 / 8;  // the minitile
            uint32_t c = 0;
            if (perTile >= 8) {
                const uint32_t e = ts.megatiles[size_t(m)][size_t(k)];
                const size_t mini = e >> 1;
                if (mini >= ts.minitiles.size()) continue;
                const int x = e & 1 ? 7 - mx % 8 : mx % 8;
                const Rgb& rgb = ts.palette[ts.minitiles[mini][size_t(my % 8 * 8 + x)]];
                c = uint32_t(rgb.r) << 16 | uint32_t(rgb.g) << 8 | rgb.b;
            } else if (perTile >= 3) {
                if (size_t(m) * 16 + size_t(k) < mega.size()) c = mega[size_t(m) * 16 + size_t(k)];
            } else if (size_t(m) < tileAvg.size()) {
                c = tileAvg[size_t(m)];
            }
            px[size_t(oy) * pw + ox] = c;
        }
    }
}

// A 0x00RRGGBB picture as the canvas's bitmap (0xAABBGGRR, opaque).
void toBitmap(const std::vector<uint32_t>& px, int w, int h, draw::Bitmap& out) {
    out.resize(std::max(0, w), std::max(0, h));
    out.opaque = true;
    uint32_t* d = out.pixels();
    for (size_t i = 0; i < px.size() && i < size_t(std::max(0, w)) * size_t(std::max(0, h)); ++i) {
        const uint32_t p = px[i];
        d[i] = 0xFF000000u | (p & 0xFF) << 16 | (p >> 8 & 0xFF) << 8 | (p >> 16 & 0xFF);
    }
    out.changed();
}

// The page's sizes of the field's name column (the Start section's labels and the generator's).
int scaled(int v) { return scale(v); }

}  // namespace newpage

// The page's dropdowns (the tileset): the kit's, whose wheel steps only when the wheel's gesture allows it
// (draw::wheelMayStep), so that a scroll of the page past one changes nothing.
using NewPageDropdown = stardraft::kit::Dropdown;

// The Format row's choices (NewPageView::format): the game that the map is saved for. Cosmonarchy BW: with the mod
// installed, for a map (not an EUD project); the map is made with the mod's data.
const wchar_t* const kNewFormatNames[] = {L"StarCraft: Remastered", L"StarCraft 1.16.1", L"Cosmonarchy BW"};  // (3: a mod of StarCraft: Remastered, by its folder's name)
bool cmbwInstalled();  // (core/cmbw.inc)
bool cmbwMode();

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
// Start from (the left column; TER-114, TER-122): Blank (6: one terrain, or with features the ground alone), Noise (0:
// terrain layers), Image (5), Remix (3: another map) or Copy a map (7: a map's terrain). Blank and Noise take features.
const Step kBases[] = {{L"Blank", 6, L"One terrain on the whole map"},
                       {L"Noise", 0, L"Terrain fields of random shapes"},
                       {L"Image", 5, L"The light and dark parts, or the colors, of an image"},
                       {L"Remix", 3, L"A new map that looks like another map"},
                       {L"Copy a map", 7, L"The size, tileset, terrain and doodads of a map that you have"}};
const UiIcon kBaseIcons[] = {UiIcon::New, UiIcon::Terrain, UiIcon::DatImages, UiIcon::Remix, UiIcon::Copy};  // (Remix: the Remix brush's icon)
// The base of a kind: Noise (0) or Blank (6) for the features' kinds, else the kind.
inline int wayOf(int kind, bool blank = false) { return kind == 3 || kind == 5 ? kind : blank ? 6 : 0; }
// A layer's sizes (MeleeSettings::Layer::size): the tips; the page draws them as dots of growing size.
const wchar_t* const kLayerSizeTips[5] = {L"Tiny shapes (about 6 tiles)", L"Small shapes (about 12 tiles)", L"Medium shapes (about 24 tiles)",
                                          L"Large shapes (about 48 tiles)", L"Huge shapes (about 96 tiles)"};
const Step kSmallest[] = {{L"Diamond", 0, L"Shapes of whole diamonds, as the smallest brush of the isometric tool paints"},
                          {L"Half diamond", 1, L"Thin ridges and spurs and one-step rims are possible"}};
const Step kImageRead[] = {{L"Light and dark", 0, L"Dark parts are water, light parts are high ground, the rest is ground"},  // (Colors: the image's main colors, each with what it makes)
                           {L"Colors", 1, L"The colors are water, ground and high ground (Colors as: the way to read them)"}};
const Step kImageMake[] = {{L"Isometric terrain", 0, L"Water, ground and high ground with their edges: the map can be edited as usual"},
                           {L"Tiles", 1, L"Each tile is the tileset's tile with the nearest colors: no edges, no isometric terrain"}};
const Step kImageMatch[] = {{L"Colors", 0, L"The tiles nearest to the image's colors"},
                            {L"Light and saturation", 1, L"The tiles as light and as gray or colorful as the image, in any hue"}};
const Step kImageRules[] = {{L"Own colors", 4, L"The image's three main color groups are water, ground and high ground (Color order: which is which)"},
                            {L"Map", 0, L"Blue is water, white and light gray are high ground, the rest is ground"},
                            {L"Satellite", 1, L"Blue is water, green is ground; brown, gray and white are high ground"},
                            {L"Heat map", 2, L"Cold colors (blue, violet) are water, green is ground, warm colors (yellow, red) are high ground"},
                            {L"RGB", 3, L"The strongest of red, green and blue: red is high ground, green is ground, blue is water"}};
const Step kImageClear[] = {{L"Ground", 0, L"The image's transparent parts are ground"}, {L"Null", 1, L"The image's transparent parts are null tiles (no terrain)"}};
const Step kImageFit[] = {{L"Stretch", 0, L"All of the image, stretched to the map"}, {L"Crop", 1, L"The middle square of the image"}};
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

class NewPageView final : public draw::View {
public:
    explicit NewPageView(NewPageHost& host) : host_(host) {
        add(seed_, {0, 0, 0, 0}), seed_.setVisible(false), seed_.setTabStop(true);
        for (stardraft::kit::TextField* f : {&name_, &location_, &output_, &fromMap_, &fromMod_}) {
            add(*f, {0, 0, 0, 0}), f->setVisible(false), f->setTabStop(true);
            f->onChange = [this] { invalidate(); };
        }
        output_.setPlaceholder(L"MyMap_EUD.scx");
        fromMap_.setPlaceholder(L"Map (.scm or .scx)");
        fromMod_.setPlaceholder(tr(L"Mod folder"));
        add(tileset_, {0, 0, 0, 0}), tileset_.setVisible(false);
        add(terrain_, {0, 0, 0, 0}), terrain_.setVisible(false);
        add(format_, {0, 0, 0, 0}), format_.setVisible(false);
        terrain_.onChange = [this](int i) {  // Blank: the terrain on the whole map
            if (i >= 0 && size_t(i) < terrainIds_.size()) terrain = terrainIds_[size_t(i)], changed();
        };
        format_.onChange = [this](int i) {
            const std::vector<int> offered = formatsOffered();
            if (i >= 0 && size_t(i) < offered.size()) setFormat(offered[size_t(i)]);
        };
        add(bar_, {0, 0, 0, 0}), bar_.setVisible(false);
        bar_.onScroll = [this](int pos) {
            scroll = std::clamp(pos, 0, std::max(0, height_ - bodyH_));
            invalidate();
        };
        std::vector<stardraft::kit::DropdownItem> eras;
        for (int e = 0; e < 8; ++e) eras.push_back({kTilesetNames[e], -1, -1});
        tileset_.setItems(std::move(eras));
        tileset_.onChange = [this](int i) {
            settings.era = uint16_t(i), terrain = 0;
            loadTileset(), changed();
        };
        // The seed field: a seed, or a seed code with pins (Copy gives one); a typed one is used at Enter or when the
        // field is left.
        seed_.setMaxLength(2000);
        seed_.onEnter = seed_.onFocusLost = [this] { useSeedText(); };
    }
    ~NewPageView() override {
        cancel_ = true;
        if (worker_.joinable()) worker_.join();
        if (timer_)
            if (draw::Host* h = host()) h->cancelTimer(timer_);
        if (progressTimer_)
            if (draw::Host* h = host()) h->cancelTimer(progressTimer_);
    }

    // The start page covers the page (its window is over this one): nothing is painted or made under it.
    bool covered = false;
    // The page's kind (the start page's card): 0 a classic map, 1 an EUD project, 2 a Cosmonarchy BW map, 3 a mod (setKind).
    int kind = 0;
    bool project = false;      // an EUD project: Create makes the project's folder round the map
    bool gameMod = false;      // a mod of StarCraft: Remastered: Create makes its folder, with the maps in modMaps on its list
    bool copyMod = false;      // (a mod: it starts as a copy of the mod in fromModText)
    std::vector<fs::path> modMaps;
    bool cosmonarchy = false;  // a Cosmonarchy BW map: made with the mod's data (the generators use the game's terrains of its tilesets)
    // The Format row: 0 StarCraft: Remastered, 1 StarCraft 1.16.1, 2 Cosmonarchy BW (the same as cosmonarchy).
    // 3 a mod of StarCraft: Remastered: `mod`, the folder of the tab that the page opened from (core/mod_maps.inc).
    int format = 0;
    fs::path mod, modOffered;
    std::wstring formatName(int f) const { return f == 3 ? modFolderName(modOffered) : std::wstring(kNewFormatNames[std::clamp(f, 0, 2)]); }
    // The game data that the map is made with; nullptr: `err`.
    const GameData* mapData(std::string& err) const { return cosmonarchy ? cmbwGameData(err) : !mod.empty() ? modGameData(mod, err) : &appState().data; }
    // Copy a map: the new map has the size, tileset, terrain and doodads of the map in fromMapText().
    bool copyMap = false;
    // Blank with no features: the terrain on the whole map (0: the tileset's base ground) and the map's size.
    uint16_t terrain = 0, w = 128, h = 128;
    int flatMaps = 0;  // the flat previews made (the self-tests read it)
    // The page's choices (the host reads them to make the map; the self-tests read them).
    MeleeSettings settings;
    uint32_t seed = 12345;
    MeleePins pins;
    bool advancedOpen = false;
    bool basesOpen = false;  // the Bases section shows its settings (TER-123)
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
    // Advanced > Retry with new seeds: a generation that fails (an error, or a Melee map whose check found a problem in
    // every attempt) is made again with a new seed, up to kSeedRetries times in a row. Not for Image (no seed in it).
    bool retrySeeds = false;
    int seedRetries = 0;     // the retries in a row now (the self-tests read it)
    static constexpr int kSeedRetries = 5;
    std::wstring snapMessage;  // why the last drag snapped ("" none)
    // What the last paint showed (the self-tests read these).
    draw::Rect previewRect{}, footer{}, seedRect{};
    std::vector<std::pair<std::string, draw::Rect>> shownWidgets;  // the widgets' names and boxes (window pixels of the page)
    int scroll = 0;  // of the right column (the settings)
    draw::Rect createRect{}, cancelRect{}, advancedRect{}, formatRect{}, terrainRect{}, randomRect{};
    std::vector<std::pair<std::string, draw::Rect>> shownChoices;  // the left column's rows: "from <name>", "features <name>"
    bool createEnabled = true;
    std::wstring warning;  // why Create cannot make the map ("": it can)

    // The source (genpage::kBases' values): 6 Blank, 0 Noise, 5 Image, 3 Remix, 7 Copy a map.
    int source() const { return copyMap ? 7 : genpage::wayOf(settings.kind, settings.blank); }
    // Blank with no features: one terrain on a map of any size; no generator.
    // Blank's Width and Height become the generator's map size (multiples of 16, 64 to 256).
    void sizeFromFlat() {
        settings.size = std::clamp((w + 8) / 16 * 16, 64, 256), settings.sizeH = std::clamp((h + 8) / 16 * 16, 64, 256);
    }
    bool flat() const { return !gameMod && !copyMap && settings.kind == 4 && settings.blank && !settings.addBases; }
    // The source has a seed: New seed, Back, Forward and Random settings apply.
    bool seeded() const { return !gameMod && !copyMap && !flat(); }

    // Fresh choices for a page of `k` (0 a classic map, 1 an EUD project, 2 a Cosmonarchy BW map): the tileset `era`,
    // Blank with no features, 128 x 128, seed 12345.
    void reset(int k, uint16_t era) {
        stopPreview();
        settings = MeleeSettings{};
        settings.era = era;
        settings.symmetry = meleeSymmetries(settings.players).front();
        settings.kind = 4, settings.blank = true;
        copyMap = false, terrain = 0, w = h = 128;
        seed = 12345, pins = {};
        advancedOpen = false, basesOpen = false, scroll = 0, snapMessage.clear(), placing_ = -1;
        setSeedField();
        loadedEra_ = 0xFFFF;
        setKind(k);
        loadTileset();
        history = {{seed, pins}}, historySettings = {settings}, historyAt = 0;
        resultFor = false, userStop_ = false;
        tiles.clear(), tilesW = tilesH = 0, ++tilesVersion;
        result = {}, resultKey_.clear(), resultChk_.reset(), liveOn_ = false;
        resetProjectFields();
        setFromMapText(L"");
    }
    // The page opens again: the choices of the last time stay; a project's name and folder are new.
    void resetProjectFields() {
        setNameText(newFreeName(gameMod ? tr(L"My mod") : L"MyMap", host_.defaultFolder()));
        setLocationText(host_.defaultFolder().make_preferred().wstring());
        setOutputText(L"");
        copyMod = false, modMaps.clear(), setFieldText(fromMod_, L"");
        scroll = 0;
    }
    // The page's kind and its default format: StarCraft: Remastered; Cosmonarchy BW for a Cosmonarchy map, and for a
    // classic map while a Cosmonarchy map's tab is active; StarCraft 1.16.1 for a classic map when the game data is 1.16.1's.
    void setKind(int k) {
        kind = k, project = k == 1;
        if (gameMod != (k == 3)) gameMod = k == 3, stopPreview(), resetProjectFields();
        setFormat(k == 0 && !modOffered.empty() ? 3 : k == 2 || (k == 0 && cmbwMode() && cmbwInstalled()) ? 2 : k == 0 && shellState().data.isClassic() ? 1 : 0);
    }
    // The formats that the Format row offers: Cosmonarchy BW too for a map, with the mod installed; only Cosmonarchy BW on
    // a Cosmonarchy map's page when the game's data is not open.
    std::vector<int> formatsOffered() const {
        extern bool gDataOk;  // (sdl_main_view.inc)
        if (cosmonarchy && !gDataOk) return {2};
        std::vector<int> out{0, 1};
        if (!project && (cmbwInstalled() || cosmonarchy)) out.push_back(2);
        if (!project && !modOffered.empty()) out.push_back(3);
        return out;
    }
    void setFormat(int f) {
        format = std::clamp(f, 0, 3);
        const bool cm = format == 2;
        const fs::path with = format == 3 ? modOffered : fs::path();
        if (cm != cosmonarchy || with != mod) {  // (the tilesets of the other data)
            stopPreview();
            cosmonarchy = cm, mod = with, loadedEra_ = 0xFFFF, terrain = 0;
            previewEd_.reset(), wantKey_.clear(), resultKey_.clear(), resultFor = false;  // (the worker's map: of the other data)
            loadTileset(), changed();
        }
        invalidate();
    }
    // Start from: `v` of genpage::kBases. The pins and the seeds' list are of the other source's places.
    void setSource(int v) {
        if (v == source()) return;
        const bool wasFlat = flat();
        copyMap = v == 7;
        if (v == 7) return placing_ = -1, snapMessage.clear(), changed();
        if (v == 0 || v == 6) {  // (Noise and Blank: the terrain; the Bases section adds the bases)
            settings.blank = v == 6;
            settings.kind = 4;
        } else {
            settings.blank = false;  // (Image and Remix: no features)
            if (v == 3) settings.learnRemix = true;  // (Remix: always the Remix method, TER-110)
            settings.kind = v;
        }
        if (wasFlat && !flat()) sizeFromFlat();  // (the size goes with it)
        newTries();
    }
    // Noise with bases, the Bases section open, from any choices (the self-tests' first page).
    void startNoiseMelee() {
        copyMap = false, settings.blank = false, settings.kind = 4, settings.addBases = true, settings.shapeSymmetry = 3, basesOpen = true;
        newTries();
    }
    // Another source or other features: the pins go and the seeds' list starts again.
    void newTries() {
        pins = {}, snapMessage.clear(), placing_ = -1;
        history = {{seed, pins}}, historySettings = {settings}, historyAt = 0;
        setSeedField();
        changed();
    }

    // The text of the Name, Location, Output file and map fields (kit text fields).
    std::wstring nameText() const { return name_.text(); }
    std::wstring locationText() const { return location_.text(); }
    std::wstring outputText() const { return output_.text(); }
    std::wstring fromMapText() const { return fromMap_.text(); }
    std::wstring fromModText() const { return fromMod_.text(); }
    // A field's text as the program sets it: the caret goes to the start.
    static void setFieldText(stardraft::kit::TextField& f, const std::wstring& t) {
        f.setText(t);
        f.model().setCaret(0);
    }
    void setNameText(const std::wstring& t) { setFieldText(name_, t); }
    void setLocationText(const std::wstring& t) { setFieldText(location_, t); }
    void setFromMapText(const std::wstring& t) { setFieldText(fromMap_, t); }
    void setOutputText(const std::wstring& t) { setFieldText(output_, t); }

    // The page's problem: "" when Create can make the map or project (else what is wrong, shown beside Create).
    std::wstring problem() {
        std::error_code ec;
        if (project || gameMod) {
            const std::wstring name = nameText();
            if (name.empty()) return gameMod ? tr(L"Type name for mod") : L"Type name for project";
            if (name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) return L"The name cannot hold \\ / : * ? \" < > |";
            if (gameMod && (name.front() == L'.' || name.back() == L'.' || name.back() == L' ')) return tr(L"The name cannot start or end with a period, or end with a space");
            if (locationText().empty()) return gameMod ? tr(L"Type folder for mod") : L"Type folder for project";
            const fs::path dir = projectFolder();
            if (fs::exists(dir, ec) && !fs::is_empty(dir, ec))
                return tr(L"There is already a folder ") + fs::path(dir).make_preferred().wstring() + tr(L". Type another name, for example ") +
                       newFreeName(name, fs::path(locationText())) + L".";
        }
        if (gameMod) {
            if (!copyMod) return L"";
            if (fromModText().empty()) return tr(L"Select the mod to copy");
            if (modAsked_ != fromModText()) modAsked_ = fromModText(), modThere_ = stardraft::GameMod::isMod(fs::path(modAsked_));  // (it reads the folder)
            return modThere_ ? L"" : tr(L"There is no mod in ") + modAsked_;
        }
        if (copyMap) {
            const std::wstring map = fromMapText();
            if (map.empty()) return L"Select the map to copy";
            if (!fs::is_regular_file(fs::path(map), ec)) return tr(L"The map ") + map + tr(L" is not found");
        }
        return L"";
    }
    // The project's folder (<location>\<name>).
    fs::path projectFolder() const { return fs::path(locationText()) / fs::path(nameText()); }
    // A project name whose folder in `location` is not there yet (or is empty): `base`, else "base 2", "base 3", ...
    static std::wstring newFreeName(const std::wstring& base, const fs::path& location) {
        std::error_code ec;
        for (int k = 1; k < 1000; ++k) {
            const std::wstring name = k == 1 ? base : base + L" " + std::to_wstring(k);
            const fs::path dir = location / fs::path(name);
            if (!fs::exists(dir, ec) || fs::is_empty(dir, ec)) return name;
        }
        return base;
    }
    // The tileset's terrain that a Blank map is filled with (or the base ground).
    uint16_t terrainId() {
        loadTileset();
        if (terrain) return terrain;
        return roles.empty() ? uint16_t(1) : roles[0].id;
    }
    // Blank with no features: the map's tiles, made at once (the page's own picture of them: no generator).
    void makeFlat() {
        TerrainGenParams p;
        p.width = w, p.height = h, p.era = settings.era;
        flatKey_ = flatKey();
        if (newpage::makeTiles(tileset, p, false, terrainId(), tiles, tilesW, tilesH)) ++tilesVersion, ++flatMaps;
    }
    std::string flatKey() { return std::to_string(w) + "x" + std::to_string(h) + " era " + std::to_string(settings.era) + " terrain " + std::to_string(terrainId()) + (cosmonarchy ? " mod" : mod.empty() ? "" : " mod " + narrow(mod.wstring())); }
    // The preview's zoom (1 to 8 times the fitted map, in small steps as the map view's) and the place of the map that
    // is at its middle (0 to 1).
    float zoom = 1;
    // The picture's size for the zoom: 1, 2 or 4 times the fitted size (made again only when this changes; the canvas
    // makes it larger or smaller between them).
    int zoomTier() const { return zoom > 2.0f ? 4 : zoom > 1.0f ? 2 : 1; }
    // The picture's side for a preview of `base` pixels: the tier's times, at most 4096 (memory, the GPU's textures).
    int pictureSide(int base) const { return std::max(1, std::min(base * zoomTier(), std::max(base, 4096))); }
    float panX = 0.5f, panY = 0.5f;
    // The map's box on the screen for a map of mw x mh tiles: fitted into the preview at zoom 1 (in its middle), `zoom`
    // times as large and moved to the pan's place when zoomed (it always covers the preview).
    draw::Rect mapBox(int mw, int mh) const {
        const draw::Rect pv = previewRect;
        if (mw <= 0 || mh <= 0 || pv.width() <= 0) return pv;
        const float k = float(std::min(pv.width(), pv.height())) / float(std::max(mw, mh)) * zoom;
        const int bw = std::max(1, int(float(mw) * k)), bh = std::max(1, int(float(mh) * k));
        int left = pv.left + (pv.width() - bw) / 2, top = pv.top + (pv.height() - bh) / 2;
        if (bw > pv.width()) left = std::clamp(pv.left + pv.width() / 2 - int(panX * float(bw)), pv.right - bw, pv.left);
        if (bh > pv.height()) top = std::clamp(pv.top + pv.height() / 2 - int(panY * float(bh)), pv.bottom - bh, pv.top);
        return {left, top, left + bw, top + bh};
    }
    // The box of the map that the preview shows now.
    draw::Rect shownBox() const {
        const int lw = shownLayout().width;
        if (seeded() && lw > 0) return mapBox(lw, lw);
        return mapBox(std::max(1, tilesW), std::max(1, tilesH));
    }
    // The preview's zoom, as the map's (VIEW-21 to VIEW-26): `factor` times the zoom's goal (the wheel: 1.2 a notch;
    // the buttons and Ctrl++ and Ctrl+-: 1.25 and 0.8), from 1 to 8, with the map's place under `at` staying there (the
    // preview's middle when not on it). With Smooth zoom on (Program options > Map; not in a test run) the zoom glides
    // to the goal: paint steps it (zoomGlideStep).
    bool smoothZoom = true;
    bool middleDrag = true;  // Program options > Middle button hold: Drag map (else Pan map), for the zoomed preview too
    void zoomBy(float factor, draw::Point at) {
        float z = std::clamp(zoomGoal_ * factor, 1.0f, 8.0f);
        if (z < 1.05f) z = 1;
        zoomTo(z, at);
    }
    void zoomTo(float z, draw::Point at) {
        zoomGoal_ = z, zoomAt_ = at;
        if (!smoothZoom || !gMapMotion) return setZoomAt(z, at);
        zoomLast_ = std::chrono::steady_clock::now();
        invalidate();
    }
    // A frame's step of the glide (about a tenth of a second in all). True: it goes on.
    bool zoomGlideStep() {
        if (zoom == zoomGoal_) return false;
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(now - zoomLast_).count(), 0.0f, 0.1f);
        zoomLast_ = now;
        float z = zoom * std::pow(zoomGoal_ / zoom, 1 - std::exp(-dt / 0.035f));
        if (std::fabs(z - zoomGoal_) < 0.004f * zoomGoal_) z = zoomGoal_;
        setZoomAt(z, zoomAt_);
        return zoom != zoomGoal_;
    }
    void setZoomAt(float z, draw::Point at) {
        if (z == zoom) return;
        const draw::Rect pv = previewRect, mb = shownBox();
        if (!pv.contains(at)) at = {(pv.left + pv.right) / 2, (pv.top + pv.bottom) / 2};
        const float fx = float(at.x - mb.left) / float(std::max(1, mb.width())), fy = float(at.y - mb.top) / float(std::max(1, mb.height()));
        zoom = z;
        // (the middle's place, so that (fx, fy) is at `at` again)
        const draw::Rect nb = shownBox();
        panX = std::clamp(fx - float(at.x - (pv.left + pv.right) / 2) / float(std::max(1, nb.width())), 0.0f, 1.0f);
        panY = std::clamp(fy - float(at.y - (pv.top + pv.bottom) / 2) / float(std::max(1, nb.height())), 0.0f, 1.0f);
        invalidate();
    }

    // The choices as text (the self-tests compare them).
    std::string choicesText() const {
        const MeleeSettings& s = settings;
        if (gameMod) return std::string("mod from ") + (copyMod ? "a mod" : "the game") + ", " + std::to_string(modMaps.size()) + " maps";
        if (copyMap) return "copy of " + (fromMapText().empty() ? std::string("none") : narrow(fs::path(fromMapText()).filename().wstring()));
        if (flat())
            return "blank " + std::to_string(w) + "x" + std::to_string(h) + " era " + std::to_string(s.era) + " terrain " +
                   std::to_string(const_cast<NewPageView*>(this)->terrainId()) + "; " + std::to_string(flatMaps) + " maps made";
        if (s.kind == 4)
            return "shapes " + layersText(s) + " era " + std::to_string(s.era) + " symmetry " + std::to_string(s.shapeSymmetry) + " addbases " + std::to_string(int(s.addBases)) + " players " + std::to_string(s.players) +
                   " perplayer " + std::to_string(s.basesPerPlayer) + " blank " + std::to_string(int(s.blank)) + " bases " + std::to_string(s.shapeBases) +
                   " paths " + std::to_string(int(s.shapePaths)) + " high " + std::to_string(int(s.shapeBasesHigh)) + " half " + std::to_string(int(s.shapeHalf)) +
                   " height " + std::to_string(s.height) + " water " + std::to_string(s.water) + " doodads " + std::to_string(s.doodads) + " land " +
                   std::to_string(s.landScale) + "," + std::to_string(s.edges) + "," + std::to_string(s.detail) + "," + std::to_string(s.roughness) + " size " +
                   std::to_string(s.size) + " tall " + std::to_string(s.sizeH > 0 ? s.sizeH : s.size) + " seed " + meleeSeedCode(seed, pins);
        if (s.kind == 5)
            return "image " + (s.image.empty() ? std::string("none") : narrow(s.image.filename().wstring())) + " era " + std::to_string(s.era) + " colors " +
                   std::to_string(int(s.imageColors)) + " water " + std::to_string(s.imageWater) + " high " + std::to_string(s.imageHigh) + " invert " +
                   std::to_string(int(s.imageInvert)) + " crop " + std::to_string(int(s.imageCrop)) + " tiles " + std::to_string(int(s.imageTiles)) +
                   " light " + std::to_string(int(s.imageMatchLight)) + " rule " + std::to_string(s.imageColorRule) + " order " + std::to_string(s.imageColorOrder) + " contrast " + std::to_string(s.imageContrast) + " hue " + std::to_string(s.imageHue) + " saturation " + std::to_string(s.imageSaturation) +
                   " brightness " + std::to_string(s.imageBrightness) + " clear " +
                   std::to_string(int(s.imageNullClear)) + " doodads " + std::to_string(s.doodads) + " size " +
                   std::to_string(s.size) + " tall " + std::to_string(s.sizeH > 0 ? s.sizeH : s.size) + " seed " + meleeSeedCode(seed, pins);
        if (s.kind == 3)
            return "remix of " + (s.learnFrom.empty() ? std::string("none") : narrow(s.learnFrom.front().filename().wstring())) + " era " +
                   std::to_string(s.era) + " flip " + std::to_string(int(s.remixFlip)) + " symmetry " + std::to_string(s.remixSymmetry) + " isom " +
                   std::to_string(int(s.remixIsom)) + " layout " + std::to_string(int(s.remixKeepLayout)) + " size " + std::to_string(s.size) + " tall " + std::to_string(s.sizeH > 0 ? s.sizeH : s.size) + " seed " +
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
        if (!seeded()) return choicesText();
        return choicesText() + buf + buf2 + "; neutral " + std::to_string(neutral) + (snapMessage.empty() ? "" : "; snapped: " + narrow(snapMessage));
    }
    bool busy() const { return running_; }
    // The page closes or Create makes the map: the preview being made ends first (no other preview after it), so no
    // two threads plan ramps at once.
    // Remix: the preview's map when it is done for the page's choices (Create then makes no new remix, TER-110); else null.
    const Chk* finishedRemix() const {
        return seeded() && settings.kind == 3 && resultChk_ && !running_ && resultKey_ == pageKey(pins) ? &*resultChk_ : nullptr;
    }
    // Remix that Stop ended: the preview keeps the tiles made so far (0: a tile not made). Create makes the map of
    // them, with null tiles where none was made, and runs no new remix.
    bool stoppedRemix() const { return seeded() && settings.kind == 3 && userStop_ && !tiles.empty() && tilesW > 0 && tilesH > 0; }
    // The tileset of the preview's map (Remix: the remixed map's). After stopPreview (the worker is done).
    uint16_t previewEra() const { return previewEd_ && previewEd_->isOpen() ? uint16_t(previewEd_->era()) : settings.era; }
    void stopPreview() {
        stopped_ = true, hasPending_ = false, cancel_ = true;
        if (worker_.joinable()) worker_.join();
    }
    // The Remix bar's Stop: the remix being made ends; its tiles so far stay in the preview. A change or New seed
    // makes a new one.
    void stopRemix() {
        if (!running_) return;
        userStop_ = true, hasPending_ = false, cancel_ = true;
        invalidate();
    }

    // A choice changed: the layout at once (about 1 ms: the bases, ramps and chokes move now), then a new preview (the
    // one being made stops).
    void changed() {
        if (!seeded()) {  // (Blank with no features, Copy a map: no generator; the one being made stops)
            hasPending_ = false, cancel_ = true, liveOn_ = false;
            wantKey_.clear(), resultKey_.clear(), resultFor = false;  // (the tiles are not the generator's: its next preview is made again)
            if (flat() && loadedEra_ == settings.era) makeFlat();
            return invalidate();
        }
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
    // A new seed for the same settings and pins (New seed).
    void generateAgain() {
        if (!seeded()) return;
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
        if (!seeded()) return;
        const int at = std::clamp(historyAt + dir, 0, int(history.size()) - 1);
        if (at == historyAt) return;
        historyAt = at, seed = history[size_t(at)].first, pins = history[size_t(at)].second;
        if (size_t(at) < historySettings.size()) {  // (the try's settings; its tileset's terrains)
            const fs::path image = settings.image;
            settings = historySettings[size_t(at)];
            if (settings.image != image) imageClear_ = imageHasClear(settings.image);  // (the Transparent row is the image's)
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
        if (!seeded()) return;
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
            s.shapeSymmetry = next(s.addBases ? 1 : 0, 4), s.shapeBases = 0,  // (bases need a symmetry, TER-123)
            s.shapeHalf = next(0, 3) == 0;
        if (s.kind == 5) s.imageWater = next(10, 40), s.imageHigh = next(55, 85), s.imageColorRule = next(0, 4), s.imageColorOrder = next(0, 5);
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

    bool create() {
        if (const std::wstring p = problem(); !p.empty()) return host_.message(p), false;
        return host_.make();
    }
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
        // (the map's zoom keys: Ctrl++, Ctrl+-, Ctrl+0)
        if (e.down && (e.mods & draw::kCtrl) && !(e.mods & draw::kAlt) && !copyMap) {
            if (e.key == draw::Key::Plus || e.key == draw::Key::Equals) return zoomBy(1.25f, {-1, -1}), true;
            if (e.key == draw::Key::Minus) return zoomBy(0.8f, {-1, -1}), true;
            if (e.key == draw::Key(int('0'))) return zoomTo(1, {-1, -1}), true;
        }
        // (to experiment: Space, a new seed; Alt+Left and Alt+Right, the try before and after)
        if (e.down && e.key == draw::Key::Space && !(e.mods & (draw::kCtrl | draw::kAlt)) && seeded()) {
            if (!e.repeat) generateAgain();  // (held: one new seed)
            return true;
        }
        if (e.down && (e.mods & draw::kAlt) && (e.key == draw::Key::Left || e.key == draw::Key::Right) && seeded()) {
            const int d = e.key == draw::Key::Left ? -1 : 1;
            if (historyAt + d >= 0 && historyAt + d < int(history.size())) historyStep(d);
            return true;
        }
        return false;
    }
    bool vscroll(int code, int pos, int track, int) override {
        (void)pos;
        int s = scroll;
        if (!kitpaint::scrollRequest(code, s, scale(32), bodyH_, track)) return false;
        const int s2 = std::clamp(s, 0, std::max(0, height_ - bodyH_));
        if (s2 != scroll) scroll = s2, invalidate();
        return true;
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, height_ - 1), page = bodyH_, pos = scroll;
        return true;
    }
    void resized() override { host_.pageChanged(); }
    // The bases of the Bases section (TER-123): the ring under a point (-1: none), or with `handle` the ring whose size
    // handle is there. A drag moves the base or sets its size (a pin).
    int ringAt(draw::Point p, bool handle) {
        if (settings.kind != 4 || !settings.addBases || copyMap || !resultFor || running_ || tilesW <= 0 || !previewRect.contains(p)) return -1;
        const draw::Rect mb = shownBox();
        const float rk = float(mb.width()) / float(tilesW);
        for (size_t i = 0; i < result.rings.size(); ++i) {
            const MeleeResult::Ring& g = result.rings[i];
            const float dx = mb.left + (g.x + 0.5f) * rk + (handle ? g.radius * rk : 0.0f) - p.x, dy = mb.top + (g.y + 0.5f) * rk - p.y;
            const float r = handle ? float(scale(7)) : std::max(float(scale(10)), g.radius * rk * 0.6f);
            if (dx * dx + dy * dy <= r * r) return int(i);
        }
        return -1;
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (baseDrag_ >= 0) return baseDragSize_ ? draw::Cursor::SizeWE : draw::Cursor::SizeAll;
        if (ringAt(pt, true) >= 0) return draw::Cursor::SizeWE;  // (a base's size handle, then the base: a drag moves it)
        if (ringAt(pt, false) >= 0 && hitAt(pt) < 0) return draw::Cursor::SizeAll;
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
        return L"the New map page";
    }
    bool focusable() const override { return false; }
    void captureLost() override {
        panning_ = false;
        if (drag_.on) {
            drag_ = {};
            if (timer_)
                if (draw::Host* h = host()) h->cancelTimer(timer_), timer_ = 0;
            live_ = liveLayout(pins), liveOn_ = true;
            request();  // (the preview of the pins without the drag)
            invalidate();
        }
        dragKey_.clear();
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
        std::string key;  // with `press`: which control it is, so that a drag finds it again after a paint (dragHit)
        draw::Cursor cursor = draw::Cursor::Arrow;
    };
    // The settings that the wheel steps (draw::WheelGesture), and whether their column scrolls.
    draw::Rect wheelTarget(draw::Point p) override {
        if (!previewRect.contains(p))
            for (const Hit& h : hits_)
                if (h.wheel && h.r.contains(p)) return h.r;
        return {};
    }
    int wheelScrolls(draw::Point) override { return height_ > bodyH_; }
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
        // (a Cosmonarchy map: the mod's tilesets, as the map is made with them; the game's data need not be open)
        const GameData* data = mapData(err);
        if (!data || !tileset.load(*data, settings.era, err)) return;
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
        // (Blank's terrain list: the tileset's terrains by name)
        std::vector<stardraft::kit::DropdownItem> items;
        terrainIds_.clear();
        const IsomTerrainTable* t = IsomTerrainTable::forEra(settings.era);
        for (uint16_t k = 1; t && k <= t->terrainCount(); ++k)
            if (t->isTerrain(k)) items.push_back({widen(t->terrainName(k)), -1, -1}), items.back().image = terrainImage(k), terrainIds_.push_back(k);
        terrain_.setItems(std::move(items));
        if (other) settings.shares.clear();
        if (other || flat()) changed();
    }

    // The preview: one job at a time on a worker thread; a change while one runs asks for the next after it.
    struct Job {
        MeleeSettings s;
        uint32_t seed = 0;
        MeleePins pins;
        int id = 0;
        std::string key;  // the choices it is for (jobKey)
    };
    // The page's choices now, with the data that makes the map (the game's or the mod's: a preview of the other
    // data is not for these choices).
    std::string pageKey(const MeleePins& p) const { return jobKey(settings, seed, p) + (cosmonarchy ? ",mod" : mod.empty() ? "" : ",mod " + narrow(mod.wstring())); }
    static std::string jobKey(const MeleeSettings& s, uint32_t seed, const MeleePins& pins) {
        std::string k = std::to_string(s.era) + "," + std::to_string(s.players) + "," + std::to_string(s.size) + "x" + std::to_string(s.sizeH) + "," + std::to_string(s.basesPerPlayer) + "," +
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
             std::to_string(s.remixTileFixes) + "," + std::to_string(s.remixTileTries) + "," +
             (s.learnFrom.empty() ? std::string() : imageTime(s.learnFrom.front()));
        k += "," + std::to_string(int(s.addBases)) + "," + std::to_string(s.shapeSymmetry) + "," + std::to_string(s.shapeBases) + "," + std::to_string(int(s.shapePaths)) + "," +
             std::to_string(int(s.shapeBasesHigh)) + "," + std::to_string(int(s.shapeHalf)) + "," + narrow(s.image.wstring()) + "," +
             imageTime(s.image) + "," +
             std::to_string(int(s.imageColors)) + "," + std::to_string(s.imageWater) + "," + std::to_string(s.imageHigh) + "," +
             std::to_string(int(s.imageInvert)) + "," + std::to_string(int(s.imageCrop)) + "," + std::to_string(int(s.imageTiles)) + "," +
             std::to_string(int(s.imageMatchLight)) + "," + std::to_string(int(s.imageNullClear));
        k += "," + std::to_string(s.imageColorRule) + "," + std::to_string(s.imageColorOrder) + "," + std::to_string(s.imageContrast);
        k += "," + std::to_string(s.imageHue) + "," + std::to_string(s.imageSaturation) + "," + std::to_string(s.imageBrightness);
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
        setImage(std::filesystem::path(picked));
    }
    // The image to start from, and whether it has transparent parts.
    void setImage(const std::filesystem::path& file) {
        settings.image = file;
        imageClear_ = imageHasClear(file);
        if (!imageClear_) settings.imageNullClear = false;
        imageBmpFor_.clear();
        changed();
    }
    // The image's card (as a map's card of Remix): the picture, the file's name and its size. Returns the bottom.
    int imageCard(draw::Canvas& c, int x, int y, int right);
    bool imageClear_ = false;  // the image has transparent parts
    draw::Bitmap imageBmp_;    // the image, 256 pixels at most on its long side
    std::filesystem::path imageBmpFor_;
    int imageW_ = 0, imageH_ = 0;
    // A mod's Add maps, and map files that are dropped on its page.
    void browseModMaps() { addModMaps(host_.pickMaps()); }
public:
    void addModMaps(const std::vector<fs::path>& maps) {
        for (const fs::path& f : maps) {
            if (sampleMapEra(f) < 0) host_.message(tr(L"Could not read the map: ") + f.filename().wstring());
            else if (std::none_of(modMaps.begin(), modMaps.end(), [&](const fs::path& m) { return samePath(m, f); })) modMaps.push_back(f);
        }
        invalidate();
    }
private:
    std::wstring modAsked_;  // the folder that modThere_ is about
    bool modThere_ = false;
    // Copy a map's Browse: the map's file.
    void browseCopyMap() {
        const std::wstring file = host_.pickMapFile();
        if (!file.empty()) setFromMapText(file), changed();
    }
    // Remix's Add map: the first map is the one remixed (it sets the tileset); the next ones are reference maps of the
    // same tileset, whose tile pairs are allowed too (Tiles: Map's tiles). Nothing is read that the user did not add.
    void addLearnMap() {
        const std::wstring picked = host_.pickMapFile();
        if (picked.empty()) return;
        const std::filesystem::path f(picked);
        const int era = sampleMapEra(f);
        if (era < 0) return host_.message(tr(L"Could not read the map: ") + f.filename().wstring());
        auto& v = settings.learnFrom;
        if (std::find(v.begin(), v.end(), f) != v.end()) return;
        v.push_back(f);  // (a reference map of another tileset stays in the list, marked, and is not used)
        if (v.size() == 1) settings.era = uint16_t(era), loadTileset();
        changed();
    }
    // A preview of the choices (or of `p`, the pins of an open drag): the one being made stops, unless it is for them.
    void request() { request(pins); }
    void request(const MeleePins& p) {
        if (!seeded()) return;
        stopped_ = false, userStop_ = false;
        Job j{settings, seed, p, ++jobId_, pageKey(p)};
        j.s.previewDoodads = true;  // (the preview shows the doodads that Create puts on the map)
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
            resultFor = j.key == pageKey(pins);
            if (resultFor && !drag_.on) liveOn_ = false;
            return;
        }
        start(j);
    }
    void start(const Job& j) {
        if (worker_.joinable()) worker_.join();
        // (the game's data is read on this thread: the worker's map has its tileset and unit data loaded)
        std::string err;
        if (!previewEd_) {
            const GameData* data = mapData(err);
            if (!data) return;
            previewEd_ = std::make_unique<Editor>(*data);
        }
        if (previewEd_->era() != j.s.era || !previewEd_->isOpen()) previewEd_->newMap(16, 16, j.s.era, 1, err);
        running_ = true, runningKey_ = j.key, cancel_ = false;
        remixProgress_.done = 0, remixProgress_.total = 0, remixProgress_.attempt = 0;  // (the Remix's bar over the preview)
        runStart_ = std::chrono::steady_clock::now();
        // (the preview's picture is made on the worker too, at the size that the page showed last: the UI thread only
        // copies it; Remix shows its tiles as they come, on the UI thread)
        const bool picture = j.s.kind != 3 && loadedEra_ == j.s.era && wantSide_ > 0;
        worker_ = std::thread([this, j, picture, side = wantSide_, mega = picture ? megaColor_ : std::vector<uint32_t>{},
                               avg = picture ? tileColor_ : std::vector<uint32_t>{}] {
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
            std::vector<uint32_t> px;
            if (ok && picture && !cancel_) newpage::paintTiles(previewEd_->tileset(), mega, avg, t, w, h, side, side, px);
            shellPost([this, j, ok, r = std::move(r), t = std::move(t), w, h, err, px = std::move(px), side]() mutable {
                done(j, ok, std::move(r), std::move(t), w, h, err, std::move(px), side);
            });
        });
    }
    void done(const Job& j, bool ok, MeleeResult r, std::vector<uint16_t> t, int w, int h, std::string err, std::vector<uint32_t> px, int pxSide) {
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
        if (ok && seeded()) {
            // (an open drag goes on: it works on the layout of its start, and the live layout shows it)
            tiles = std::move(t), tilesW = w, tilesH = h, ++tilesVersion;
            if (!px.empty()) pixels_ = std::move(px), pixelsSide_ = pxSide, pixelsFor_ = tilesVersion;
            result = std::move(r);
            resultKey_ = j.key;
            userStop_ = false;  // (a finished result: the line shows it, not Stopped)
            if (j.s.kind == 3 && result.learnedMaps > 0 && previewEd_) resultChk_ = previewEd_->chk();  // (the worker is done; no map to remix: none, Create gives the error)
            else resultChk_.reset();
            resultFor = j.key == pageKey(pins);
            if (resultFor && !drag_.on) liveOn_ = false;
            rebuildWidgets();  // (the new layout's widgets: a press before the next paint finds them)
        } else if (!cancelled && !ok) {
            resultKey_.clear(), sketchKey_.clear();  // (no sketch of a map that could not be made)
            host_.message(tr(L"Could not generate the preview. ") + trMessage(err));
        }
        if (hasPending_ && !stopped_) {
            hasPending_ = false;
            start(pending_);
        } else if (!cancelled && seeded() && j.key == wantKey_) {  // (the choices are still these: Retry with new seeds)
            const bool failed = !ok || (result.layout.width > 0 && !result.ok) || (j.s.kind == 4 && j.s.addBases && !result.ok);
            if (j.key != retryKey_) seedRetries = 0;  // (not a retry's map: the count starts again)
            if (failed && retrySeeds && j.s.kind != 5 && !drag_.on && !stopped_ && !userStop_ && seedRetries < kSeedRetries) {
                ++seedRetries;
                generateAgain();
                retryKey_ = wantKey_;
                host_.message(tr(L"Could not generate the map: a new seed, attempt ") + std::to_wstring(seedRetries + 1));
            }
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
    // The control that is dragged. Each paint makes the hits again, and their number can change while the button is down (a
    // field at 0% has no handle, a new preview has other rows): so a drag has the control's key, not its index.
    const Hit* dragHit() const {
        for (const Hit& h : hits_)
            if (h.press && h.key == dragKey_) return &h;
        return nullptr;
    }
    int widgetAt(draw::Point pt) const {
        if (!previewRect.contains(pt)) return -1;  // (zoomed in: the widgets out of the preview are not there)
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
                  std::function<int(int)> shown, std::function<void(int)> set, const wchar_t* unit, const wchar_t* tip,
                  std::span<const uint16_t> stops = {});
    void commitBox(const std::string& id);
    std::map<std::string, std::unique_ptr<stardraft::kit::TextField>> boxes_;
    std::map<std::string, NumberRow> rows_;
    std::set<std::string> placed_;  // the boxes that the last paint placed (the others hide)
    int sectionRow(draw::Canvas& c, int x, int right, int y, const wchar_t* title) {
        return kitpaint::drawSectionHeader(c, x, right, y + scale(6), scale(stardraft::kit::kRowH), title);
    }
    void paintPreview(draw::Canvas& c, draw::Rect pv);
    void paintProgress(draw::Canvas& c, draw::Rect pv);
    // The added maps (Remix: the first is the one remixed): a card each (its picture, name and details, a remove button
    // on hover), side by side in a row that scrolls to the side (the wheel, Shift+wheel or the bar under it); returns the
    // bottom.
    int mapCards(draw::Canvas& c, int x, int y, int right);
    draw::Rect mapsStrip_{};
    int mapsScroll_ = 0, mapsMax_ = 0;
    // The terrain layers (TER-114): their rows and Add layer; returns the bottom.
    int layerRows(draw::Canvas& c, int x, int y, int labelW, int right);
    // The layers' shares as one bar of the terrains' colors, and the names of the rows' columns; returns the bottom.
    int layerShares(draw::Canvas& c, int x, int y, int right);
    // A terrain's color (its solid tile's), for the layers' swatches.
    COLORREF terrainColor(uint16_t terrain) const {
        const int g = solidTileGroup(tileset, terrain);
        if (g < 0 || size_t(g) >= tileset.groups.size()) return kFaint;
        const size_t m = tileset.groups[size_t(g)].megatiles[0];
        const uint32_t rgb = m < tileColor_.size() ? tileColor_[m] : 0;
        return RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    }
    // A terrain's picture (its solid tile, 32 x 32), for the dropdowns of terrains.
    std::shared_ptr<draw::Bitmap> terrainImage(uint16_t terrain) {
        const uint32_t key = uint32_t(settings.era) << 16 | terrain;
        if (auto at = terrainImages_.find(key); at != terrainImages_.end()) return at->second;
        std::shared_ptr<draw::Bitmap> out;
        const int g = solidTileGroup(tileset, terrain);
        if (g >= 0 && size_t(g) < tileset.groups.size()) {
            const size_t m = tileset.groups[size_t(g)].megatiles[0];
            if (m < tileset.megatiles.size()) {
                std::vector<uint32_t> px(32 * 32, 0);
                for (int k = 0; k < 16; ++k) {
                    const uint32_t ref = tileset.megatiles[m][size_t(k)];
                    const size_t mini = ref >> 1;
                    if (mini >= tileset.minitiles.size()) continue;
                    for (int y = 0; y < 8; ++y)
                        for (int x = 0; x < 8; ++x) {
                            const Rgb& col = tileset.palette[tileset.minitiles[mini][size_t(y * 8 + ((ref & 1) ? 7 - x : x))]];
                            px[size_t((k / 4) * 8 + y) * 32 + size_t((k % 4) * 8 + x)] = uint32_t(col.r) << 16 | uint32_t(col.g) << 8 | col.b;
                        }
                }
                out = std::make_shared<draw::Bitmap>();
                newpage::toBitmap(px, 32, 32, *out);
            }
        }
        return terrainImages_[key] = out;
    }
    std::map<uint32_t, std::shared_ptr<draw::Bitmap>> terrainImages_;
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

    // The right column: its rows are placed from bodyTop_ to bodyBottom_ (window pixels); the fields and dropdowns of
    // rows outside it hide.
    int bodyTop_ = 0, bodyBottom_ = 0, bodyH_ = 0;
    bool rowShows(draw::Rect r) const { return r.top >= bodyTop_ && r.bottom <= bodyBottom_; }
    // A field or a dropdown of the right column at `r` (hidden where its row does not show; a hidden field lets the
    // keyboard go).
    void placeChild(draw::View& f, draw::Rect r, bool show) {
        show = show && rowShows(r);
        if (show) f.setFrame(r);
        if (!show && f.hasFocus())
            if (draw::Host* h = f.host()) h->focus(*this);
        if (f.visible() != show) f.setVisible(show);
    }
    int leftColumn(draw::Canvas& c, int x, int y, int right);
    int modMapCards(draw::Canvas& c, int x, int y, int right);
    void modColumn(draw::Canvas& c, int cx, int cr, int top);
    int fieldRow(draw::Canvas& c, int cx, int cy, int cr, stardraft::kit::TextField& e, const wchar_t* name, std::function<void()> browse, const wchar_t* tip);
    void endColumn(int cy, int top, size_t firstHit);
    void rightColumn(draw::Canvas& c, int cx, int cr, int top);
    void underPreview(draw::Canvas& c, int x0, int right, int y);
    void paintFlat(draw::Canvas& c, draw::Rect pv);
    void paintCopy(draw::Canvas& c, draw::Rect pv);
    draw::Bitmap flatBitmap_;
    std::vector<uint32_t> flatPixels_;
    int flatVersion_ = -1, flatW_ = 0, flatH_ = 0;
    std::string flatKey_;
    std::vector<uint16_t> terrainIds_;  // (the terrain dropdown's items)
    std::vector<int> formatItems_;      // (the format dropdown's items: formatsOffered)

    NewPageHost& host_;
    stardraft::kit::TextField name_, location_, output_, fromMap_, fromMod_;
    NewPageDropdown terrain_, format_;
    stardraft::kit::TextField seed_;
    NewPageDropdown tileset_;
    stardraft::kit::ScrollBar bar_;
    std::vector<Hit> hits_;
    std::vector<Widget> widgets_;
    Drag drag_;
    int baseDrag_ = -1;  // the base (index into result.rings) that a drag moves (TER-123), at baseDragX_, baseDragY_ (tiles)
    float baseDragX_ = 0, baseDragY_ = 0;
    bool baseDragMoved_ = false;
    bool baseDragSize_ = false;  // the drag is of the base's size handle: its radius is baseDragR_ (tiles)
    float baseDragR_ = 9;
    draw::Point baseDragFrom_{};
    bool panning_ = false;  // a drag of the zoomed preview's ground moves it
    int panButton_ = 0;     // the button of that drag (0 left, 2 middle)
    std::string retryKey_;  // the choices of the last retry with a new seed (retrySeeds)
    float zoomGoal_ = 1;    // the zoom that a glide goes to (zoom, when none runs)
    draw::Point zoomAt_{-1, -1};
    std::chrono::steady_clock::time_point zoomLast_{};
    draw::Point panFrom_{};
    // The middle button with Program options > Middle button hold > Pan map: the preview moves toward the mouse, faster
    // the farther the mouse is from where the button went down (as the map view's, middlePanStep).
    bool panGlide_ = false;
    draw::Point panLast_{};
    int panTimer_ = 0;
    void panTick() {
        panTimer_ = 0;
        if (!panning_ || !panGlide_) return;
        const draw::Rect mb = shownBox();
        const float dx = float(panLast_.x - panFrom_.x), dy = float(panLast_.y - panFrom_.y), len = std::sqrt(dx * dx + dy * dy), dead = 8.0f;
        if (len > dead) {
            const float step = (len - dead) * 6.0f * 0.016f;  // (screen pixels in this step)
            panX = std::clamp(panX + dx / len * step / float(std::max(1, mb.width())), 0.0f, 1.0f);
            panY = std::clamp(panY + dy / len * step / float(std::max(1, mb.height())), 0.0f, 1.0f);
            invalidate();
        }
        if (draw::Host* h = host()) panTimer_ = h->timer(16, [this] { panTick(); });
    }
    float panX0_ = 0, panY0_ = 0;
    void zoomButtons(draw::Canvas& c, draw::Rect pv);
    std::string dragKey_;  // the control that is dragged (Hit::key; empty: none)
    int height_ = 0;
    uint16_t loadedEra_ = 0xFFFF;
    std::vector<uint32_t> megaColor_, tileColor_, pixels_;
    int wantSide_ = 0;                      // the preview picture's side at the last paint (the worker makes the next one at it)
    int pixelsSide_ = 0, pixelsFor_ = -1;  // pixels_ from the worker: their side, and the tilesVersion that they show
    draw::Bitmap bitmap_;
    int bitmapVersion_ = -1, bitmapW_ = 0, bitmapH_ = 0;
    uint64_t rng_ = 0x2545F4914F6CDD1Dull;
    std::unique_ptr<Editor> previewEd_;
    std::thread worker_;
    bool running_ = false, hasPending_ = false, stopped_ = false;
    bool userStop_ = false;  // (the Remix bar's Stop: no new preview until a change or New seed)
    bool remixMore_ = false;  // (Remix: the Contradictions settings show)
    RemixProgress remixProgress_;  // (the worker writes, the page reads)
    std::chrono::steady_clock::time_point runStart_{};
    double lastRunMs_ = 0;  // (the last preview that finished: its time)
    int progressTimer_ = 0;  // (a repaint while a remix runs: the time goes on)
    Job pending_;
    int jobId_ = 0;
};
