// The editor's locations, players and forces, and classic settings (stardraft/editor.h; split from editor.cpp).

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "stardraft/editor.h"
#include "stardraft/dynamic_triggers.h"
#include "stardraft/game_data.h"
#include "stardraft/mods/terrain_rules.h"
#include "byteio.h"
#include "text_util.h"

namespace stardraft {

// --- Locations -------------------------------------------------------------------------------------

bool Editor::locationUsed(int i) const {
    return i >= 0 && i < int(locations_.size()) && i != kAnywhereLocation && locations_[i].used();
}

std::string Editor::locationName(int i) const {
    if (i < 0 || i >= int(locations_.size())) return {};
    if (locations_[i].nameString && !strings_.get(locations_[i].nameString).empty()) return strings_.get(locations_[i].nameString);
    return i == kAnywhereLocation ? "Anywhere" : "Location " + std::to_string(i + 1);
}

Rect Editor::locationRect(int i) const {
    const Location& l = locations_[i];
    return Rect{int(l.left), int(l.top), int(l.right), int(l.bottom)}.normalized();
}

Rect Editor::locationEdges(int i) const {
    if (i < 0 || i >= int(locations_.size())) return {};
    const Location& l = locations_[size_t(i)];
    return Rect{int(l.left), int(l.top), int(l.right), int(l.bottom)};
}

int Editor::locationAt(int x, int y) const {
    int best = -1;
    long long bestArea = 1LL << 62;
    for (int i = 0; i < int(locations_.size()); ++i) {
        if (!locationUsed(i)) continue;
        Rect r = locationRect(i);
        if (!r.contains(x, y)) continue;
        long long area = 1LL * (r.right - r.left) * (r.bottom - r.top);
        if (area < bestArea) best = i, bestArea = area;
    }
    return best;
}

std::vector<int> Editor::locationsAt(int x, int y) const {
    std::vector<std::pair<long long, int>> found;  // (the area, the location)
    for (int i = 0; i < int(locations_.size()); ++i) {
        if (!locationUsed(i)) continue;
        const Rect r = locationRect(i);
        if (r.contains(x, y)) found.push_back({1LL * (r.right - r.left) * (r.bottom - r.top), i});
    }
    std::sort(found.begin(), found.end());
    std::vector<int> out;
    for (const auto& f : found) out.push_back(f.second);
    return out;
}

bool Editor::locationInverted(int i) const { return locationInvertedAxes(i) != 0; }
int Editor::locationInvertedAxes(int i) const {
    if (i < 0 || i >= int(locations_.size())) return 0;
    const Location& l = locations_[size_t(i)];
    return (l.left > l.right ? 1 : 0) | (l.top > l.bottom ? 2 : 0);
}

// In a shared map, a member's new names take free strings from the end of the table (each member every sharedOf_th one),
// away from the first free ones, which the host's editor takes for all its texts.
uint32_t Editor::addLocationName(const std::string& text) {
    if (!sharedMine_) return strings_.add(text);
    const uint32_t end = uint32_t(std::max<size_t>(strings_.size(), 1024));  // (StringTable::write makes 1024 at least)
    uint32_t id = 0;
    for (uint32_t k = end; k >= 1 && !id; --k)
        if (k % sharedOf_ == sharedMine_ && strings_.get(k).empty()) id = k;
    for (uint32_t k = end + 1; !id; ++k)
        if (k % sharedOf_ == sharedMine_) id = k;
    strings_.set(id, text);
    return id;
}

int Editor::createLocation(const Rect& rect, bool inverted, int axes, const std::string& name, uint16_t excluded) {
    Rect r = rect.normalized();
    int at = -1;  // the first free slot (in a shared map: the first one of this editor's numbers, setSharedNumbers)
    for (int i = 0; i < int(locations_.size()); ++i) {
        if (i == kAnywhereLocation || locations_[i].used()) continue;
        const bool own = uint32_t(i) % sharedOf_ == sharedMine_;
        if (at < 0 || own) at = i;
        if (own) break;
    }
    if (const int i = at; i >= 0) {
        beginEdit();
        Location& l = locations_[i];
        l = Location{};
        l.left = uint32_t(std::max(r.left, 0));
        l.top = uint32_t(std::max(r.top, 0));
        l.right = uint32_t(std::max(r.right, r.left + 1));
        l.bottom = uint32_t(std::max(r.bottom, r.top + 1));
        if (inverted && (axes & 1)) std::swap(l.left, l.right);
        if (inverted && (axes & 2)) std::swap(l.top, l.bottom);
        l.nameString = uint16_t(addLocationName(name.empty() ? "Location " + std::to_string(i + 1) : name));
        l.elevation = uint16_t(excluded & LocationElevation::All);
        strings_.write(chk_);
        writeLocations(chk_, locations_);
        selectLocation(i);
        commit(false);
        return i;
    }
    return -1;
}

void Editor::setLocationRect(int i, const Rect& rect) {
    if (!locationUsed(i)) return;
    Rect r = rect.normalized();
    const int inverted = locationInvertedAxes(i);  // moved or resized: it stays inverted (on the same axes)
    beginEdit();
    Location& l = locations_[i];
    l.left = uint32_t(std::max(r.left, 0));
    l.top = uint32_t(std::max(r.top, 0));
    l.right = uint32_t(std::max(r.right, int(l.left) + 1));
    l.bottom = uint32_t(std::max(r.bottom, int(l.top) + 1));
    if (inverted & 1) std::swap(l.left, l.right);
    if (inverted & 2) std::swap(l.top, l.bottom);
    writeLocations(chk_, locations_);
    commit(false);
}

// --- Players and forces -----------------------------------------------------------------------------

namespace {
Bytes sectionOr(const Chk& chk, SectionName name, size_t size, uint8_t fill) {
    Bytes b;
    if (const auto* s = chk.find(name)) b = s->data;
    if (b.size() < size) b.resize(size, fill);
    return b;
}
}  // namespace

namespace {
// The game's player colors (COLR 0-11; Remastered's CRGB adds 12-21). scenario.chk wiki.
constexpr uint32_t kColorRgb[Editor::kColorIds] = {0xF40404, 0x0C48CC, 0x2CB494, 0x88409C, 0xF88C14, 0x703014, 0xCCE0D0, 0xFCFC38,
                                                   0x088008, 0xFCFC7C, 0xECC4B0, 0x4068D4, 0x74A47C, 0x7290B8, 0x00E4FC, 0xFFC4E4,
                                                   0x808000, 0xD2F53C, 0x000080, 0xF032E6, 0x808080, 0x3C3C3C};
constexpr const char* kColorNames[Editor::kColorIds] = {"Red",   "Blue",  "Teal",        "Purple",       "Orange", "Brown",
                                                        "White", "Yellow", "Green",      "Pale yellow",  "Tan",    "Azure",
                                                        "Pale green", "Blueish grey", "Cyan", "Pink", "Olive", "Lime",
                                                        "Navy",  "Magenta", "Grey",      "Black"};
// COLR, or each player's own color when the map has none.
Bytes colorSection(const Chk& chk) {
    if (const Section* s = chk.find("COLR"); s && s->data.size() >= 8) return Bytes(s->data.begin(), s->data.begin() + 8);
    return Bytes{0, 1, 2, 3, 4, 5, 6, 7};
}
}  // namespace

uint32_t Editor::colorIdRgb(int id) { return id >= 0 && id < kColorIds ? kColorRgb[id] : 0x808080; }
const char* Editor::colorIdName(int id) { return id >= 0 && id < kColorIds ? kColorNames[id] : "Random"; }

int Editor::colorCount() const {
    const UnitDataLoader* mod = data_.unitDataLoader();
    return mod && mod->colorNames ? std::min<int>(int(mod->colorNames().size()), 256) : kColorIds;
}

std::string Editor::colorName(int id) const {
    const UnitDataLoader* mod = data_.unitDataLoader();
    if (mod && mod->colorNames) {
        const auto& names = mod->colorNames();
        return id >= 0 && size_t(id) < names.size() ? names[size_t(id)] : "Color " + std::to_string(id);
    }
    return colorIdName(id);
}

uint32_t Editor::colorRgb(int id) const {
    const UnitDataLoader* mod = data_.unitDataLoader();
    if (mod && mod->colorNames) {
        const int i = unitSprites_.minimapColor(id, era_ & 7);
        if (i >= 0 && size_t(i) < tileset_.palette.size()) {
            const Rgb& c = tileset_.palette[size_t(i)];
            return uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b;
        }
    }
    return colorIdRgb(id);
}

uint32_t Editor::playerRgb(int p) const {
    if (p < 0 || p >= 8) return colorIdRgb(p >= 12 ? 11 : p);  // (an owner past the 12 players: the neutral color)
    const PlayerColor c = player(p).color;
    if (c.kind == PlayerColor::Custom) return c.rgb;
    if (c.kind == PlayerColor::Id && c.id < colorCount()) return colorRgb(c.id);
    const uint8_t id = colorSection(chk_)[size_t(p)];
    return colorRgb(id < 12 || id < colorCount() ? id : p);
}

void Editor::syncColorRows() {
    if (colorRowsRevision_ == revision_) return;
    colorRowsRevision_ = revision_;
    std::array<uint8_t, 12> rows{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    const int count = unitSprites_.colorRowCount();
    for (int p = 0; p < 8 && isOpen(); ++p) {
        const PlayerColor c = player(p).color;
        const int id = c.kind == PlayerColor::Id ? c.id : colorSection(chk_)[size_t(p)];  // (random, choice, RGB: COLR's)
        rows[size_t(p)] = uint8_t(id < count ? id : p);
    }
    unitSprites_.setColorRows(rows);
}

Editor::Player Editor::player(int p) const {
    Player out;
    if (p < 0 || p >= 12) return out;
    const Bytes ownr = editorSlots();
    const Bytes side = sectionOr(chk_, "SIDE", 12, 5);
    out.controller = Controller(ownr[size_t(p)]);
    out.race = Race(side[size_t(p)]);
    if (p >= 8) {  // (players 9-12: no force, no color; the game's color of their number)
        out.color = {PlayerColor::Id, uint8_t(p), 0};
        return out;
    }
    const Bytes forc = sectionOr(chk_, "FORC", 20, 0);
    out.force = std::min<int>(forc[size_t(p)], 3);
    if (const Section* crgb = chk_.find("CRGB"); crgb && crgb->data.size() >= 32) {
        const uint8_t* d = crgb->data.data();
        const uint8_t kind = d[24 + p];
        out.color.kind = kind <= 3 ? PlayerColor::Kind(kind) : PlayerColor::Random;
        out.color.rgb = uint32_t(d[3 * p]) << 16 | uint32_t(d[3 * p + 1]) << 8 | d[3 * p + 2];
        out.color.id = d[3 * p + 2];
        if (out.color.kind != PlayerColor::Custom) out.color.rgb = 0;
        if (out.color.kind != PlayerColor::Id) out.color.id = 0;
    } else {
        out.color.kind = PlayerColor::Id;
        out.color.id = colorSection(chk_)[size_t(p)];
    }
    return out;
}

std::array<uint8_t, 32> Editor::colorTable() const {
    std::array<uint8_t, 32> out{};
    if (const Section* s = chk_.find("CRGB"); s && s->data.size() >= 32) std::copy_n(s->data.begin(), 32, out.begin());
    else {
        const Bytes colr = colorSection(chk_);
        for (size_t p = 0; p < 8; ++p) out[3 * p + 2] = colr[p], out[24 + p] = PlayerColor::Id;
    }
    return out;
}

Editor::Force Editor::force(int f) const {
    Force out;
    if (f < 0 || f >= 4) return out;
    const Bytes forc = sectionOr(chk_, "FORC", 20, 0);
    const uint16_t str = uint16_t(forc[8 + 2 * size_t(f)] | forc[9 + 2 * size_t(f)] << 8);
    out.name = str ? strings_.get(str) : "";
    if (out.name.empty()) out.name = "Force " + std::to_string(f + 1);
    out.flags = forc[16 + size_t(f)];
    return out;
}

void Editor::setPlayersAndForces(const std::vector<Player>& players, const std::vector<Force>& forces) {
    // Colors: COLR and CRGB change only when a color changes (a map saved unchanged keeps its bytes); CRGB is there
    // only when a color needs it (random, the player's choice, RGB, or ids 12 and up): else it goes, and the lobby has
    // the map's colors again.
    // (a mod's colors, more than 12 by number: COLR holds them, the game it runs on reads COLR only)
    // An id past the named colors (colorCount: a byte typed as a number, as an old map's black) goes into COLR as it is.
    const bool modColors = data_.unitDataLoader() && data_.unitDataLoader()->colorNames;
    const int colrIds = modColors ? colorCount() : 12, named = colorCount();
    auto inColr = [&](const PlayerColor& c) { return c.kind == PlayerColor::Id && (c.id < colrIds || c.id >= named); };
    bool colorsChanged = false, needCrgb = players.size() < 8 && chk_.find("CRGB");  // (a player not given keeps its color)
    for (size_t p = 0; p < std::min<size_t>(players.size(), 8); ++p) {
        const PlayerColor& c = players[p].color;
        colorsChanged |= !(c == player(int(p)).color);
        needCrgb |= !inColr(c);
    }
    Bytes colr, crgb;
    if (colorsChanged) {
        colr = colorSection(chk_);
        const Section* s = chk_.find("CRGB");
        if (needCrgb && s && s->data.size() >= 32) crgb.assign(s->data.begin(), s->data.begin() + 32);
        else if (needCrgb) {  // made from COLR: each player its COLR color by id
            crgb.assign(32, 0);
            for (size_t p = 0; p < 8; ++p) crgb[3 * p + 2] = colr[p], crgb[24 + p] = PlayerColor::Id;
        }
        for (size_t p = 0; p < std::min<size_t>(players.size(), 8); ++p) {
            const PlayerColor& c = players[p].color;
            if (inColr(c)) colr[p] = c.id;  // the leaderboard's color too
            if (crgb.empty()) continue;
            crgb[24 + p] = c.kind;
            if (c.kind == PlayerColor::Custom)
                crgb[3 * p] = uint8_t(c.rgb >> 16), crgb[3 * p + 1] = uint8_t(c.rgb >> 8), crgb[3 * p + 2] = uint8_t(c.rgb);
            else if (c.kind == PlayerColor::Id)
                crgb[3 * p] = 0, crgb[3 * p + 1] = 0, crgb[3 * p + 2] = c.id;
        }
    }
    beginEdit();
    if (colorsChanged) {
        chk_.set("COLR", std::move(colr));
        if (!crgb.empty()) chk_.set("CRGB", std::move(crgb));
        else chk_.remove("CRGB");
    }
    const Bytes slotsBefore = editorSlots();
    Bytes ownr = slotsBefore;
    Bytes side = sectionOr(chk_, "SIDE", 12, 5), forc = sectionOr(chk_, "FORC", 20, 0);
    for (size_t p = 0; p < std::min<size_t>(players.size(), 12); ++p) {
        ownr[p] = uint8_t(players[p].controller);
        side[p] = uint8_t(players[p].race);
        if (p < 8) forc[p] = uint8_t(std::clamp(players[p].force, 0, 3));
    }
    auto uses = stringUseCounts();
    for (size_t f = 0; f < std::min<size_t>(forces.size(), 4); ++f) {
        const uint16_t str = uint16_t(putString(uint32_t(forc[8 + 2 * f] | forc[9 + 2 * f] << 8), forces[f].name, uses));
        forc[8 + 2 * f] = uint8_t(str), forc[9 + 2 * f] = uint8_t(str >> 8);
        forc[16 + f] = forces[f].flags;
    }
    strings_.write(chk_);
    Bytes iown = ownr;  // (IOWN keeps its type for a player whose slot did not change: editorSlots)
    if (const Section* s = chk_.find("IOWN"); s && s->data.size() >= 12) {
        iown.assign(s->data.begin(), s->data.begin() + 12);
        for (size_t p = 0; p < 12; ++p)
            if (ownr[p] != slotsBefore[p]) iown[p] = ownr[p];
    }
    chk_.set("IOWN", std::move(iown));
    chk_.set("OWNR", std::move(ownr));
    chk_.set("SIDE", std::move(side));
    chk_.set("FORC", std::move(forc));
    commit(false);
}

void Editor::setPlayer(int p, const Player& pl) {
    if (p < 0 || p >= 12) return;
    std::vector<Player> players;
    std::vector<Force> forces;
    for (int i = 0; i < 12; ++i) players.push_back(i == p ? pl : player(i));
    for (int i = 0; i < 4; ++i) forces.push_back(force(i));
    setPlayersAndForces(players, forces);
}

void Editor::setForce(int f, const Force& fo) {
    if (f < 0 || f >= 4) return;
    std::vector<Player> players;
    std::vector<Force> forces;
    for (int i = 0; i < 8; ++i) players.push_back(player(i));
    for (int i = 0; i < 4; ++i) forces.push_back(i == f ? fo : force(i));
    setPlayersAndForces(players, forces);
}

// --- Classic settings -------------------------------------------------------------------------------------------

const SettingDefaults* Editor::settingDefaults() const {
    if (!settingDefaultsTried_) {
        settingDefaultsTried_ = true;
        auto d = std::make_unique<SettingDefaults>();
        std::string err;
        if (d->load(data_, err)) settingDefaults_ = std::move(d);
    }
    return settingDefaults_.get();
}

UnitSettings Editor::unitSettings() const {
    const SettingDefaults* d = settingDefaults();
    return d ? readUnitSettings(chk_, *d) : UnitSettings{};
}
UpgradeSettings Editor::upgradeSettings() const {
    const SettingDefaults* d = settingDefaults();
    return d ? readUpgradeSettings(chk_, *d) : UpgradeSettings{};
}
TechSettings Editor::techSettings() const {
    const SettingDefaults* d = settingDefaults();
    return d ? readTechSettings(chk_, *d) : TechSettings{};
}

std::string Editor::unitSettingName(int unit) const {
    if (unit < 0 || unit >= kSettingUnits) return {};
    const uint16_t id = unitSettings().units[size_t(unit)].nameString;
    return id ? strings_.get(id) : std::string();
}

bool Editor::setUnitSettings(const UnitSettings& settings, const std::vector<std::pair<int, std::string>>& names) {
    const SettingDefaults* d = settingDefaults();
    if (!d) return false;
    const UnitSettings from = readUnitSettings(chk_, *d);
    UnitSettings to = settings;
    std::vector<std::pair<int, std::string>> renamed;
    for (const auto& [u, text] : names) {
        if (u < 0 || u >= kSettingUnits) continue;
        const uint16_t id = to.units[size_t(u)].nameString;
        if (text != (id ? strings_.get(id) : std::string())) renamed.emplace_back(u, text);
    }
    if (from == to && renamed.empty()) return false;
    beginEdit();
    if (!renamed.empty()) {
        for (const auto& [u, text] : renamed) {
            uint16_t& id = to.units[size_t(u)].nameString;
            if (text.empty()) id = 0;
            else if (id) strings_.set(id, text);
            else id = uint16_t(strings_.add(text));
        }
        strings_.write(chk_);
    }
    writeUnitSettings(chk_, from, to);
    commit(false);
    return true;
}

bool Editor::setUpgradeSettings(const UpgradeSettings& settings) {
    const SettingDefaults* d = settingDefaults();
    if (!d) return false;
    const UpgradeSettings from = readUpgradeSettings(chk_, *d);
    if (from == settings) return false;
    beginEdit();
    writeUpgradeSettings(chk_, from, settings);
    commit(false);
    return true;
}

bool Editor::setTechSettings(const TechSettings& settings) {
    const SettingDefaults* d = settingDefaults();
    if (!d) return false;
    const TechSettings from = readTechSettings(chk_, *d);
    if (from == settings) return false;
    beginEdit();
    writeTechSettings(chk_, from, settings);
    commit(false);
    return true;
}

}  // namespace stardraft
