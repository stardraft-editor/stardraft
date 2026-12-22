#include "stardraft/editor.h"
#include "stardraft/media.h"
#include "stardraft/isom_core.h"
#include "stardraft/mods/terrain_rules.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <tuple>
#include "byteio.h"
#include "file_write.h"

#include <atomic>
#include <chrono>
#include <stdexcept>

#include <algorithm>
#include <map>
#include <random>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <map>
#include <set>

#include "stardraft/dynamic_triggers.h"
#include "stardraft/game_data.h"
#include "stardraft/map_protection.h"
#include "stardraft/new_map.h"
#include "stardraft/ramps.h"  // (a terrain stroke's end fits the ramps again)
#include "stardraft/terrain_gen.h"

namespace stardraft {

namespace {
// Undo history limits: many steps, bounded by the section data they hold (a step shares unchanged
// sections with the step before, so most cost little: a unit move stores only UNIT).
constexpr size_t kUndoSteps = 100000;
constexpr size_t kUndoBytes = size_t(2) << 30;  // 2 GB

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

Rect Rect::normalized() const {
    return {std::min(left, right), std::min(top, bottom), std::max(left, right), std::max(top, bottom)};
}

// --- Map format -----------------------------------------------------------------------------------------------------

namespace {
int chkVersion(const Chk& chk) {
    const Section* ver = chk.find("VER ");
    return ver && ver->data.size() >= 2 ? ver->data[0] | (ver->data[1] << 8) : -1;
}
const char* const kClassicStrError =
    "The map needs more than 65535 bytes of strings in STR. The 1.16.1 game reads no more. Make the texts shorter or save as a StarCraft: "
    "Remastered map";
}  // namespace

MapFormat mapFormatOf(const Chk& chk) {
    const int v = chkVersion(chk);
    return v == 205 || v == 63 || v == 59 || v == 57 ? MapFormat::Classic : MapFormat::Remastered;
}

void setMapFormatVersion(Chk& chk, MapFormat format) {
    const int v = chkVersion(chk);
    int to = v;
    if (format == MapFormat::Classic) to = v == 206 ? 205 : v == 64 ? 63 : v;
    else to = v == 205 ? 206 : v == 63 ? 64 : v;  // (59 and 57 stay: Remastered reads them)
    if (to != v) chk.set("VER ", Bytes{uint8_t(to & 0xFF), uint8_t(to >> 8)});
}

bool setMapFormatStrings(Chk& chk, MapFormat format) {
    if (format != MapFormat::Classic || !chk.find("STRx")) return true;  // (STR always fits the 1.16.1 game)
    StringTable strings = StringTable::read(chk);
    strings.setExtended(false);
    if (strings.strBytes() > kClassicStrMax) return false;
    strings.write(chk);
    return true;
}

Editor::Editor(const GameData& data) : data_(data) {}
Editor::~Editor() = default;

// --- File --------------------------------------------------------------------------------------

bool Editor::open(const std::filesystem::path& path, std::string& error) {
    clearMasks();
    openSteps_.clear();
    auto t0 = std::chrono::steady_clock::now();
    auto step = [&](const char* what) {
        const auto now = std::chrono::steady_clock::now();
        openSteps_.push_back({what, std::chrono::duration<double, std::milli>(now - t0).count()});
        if (onOpenStep) onOpenStep(what, openSteps_.back().second);
        t0 = std::chrono::steady_clock::now();  // (the callback's own time, a paint, is no step's)
    };
    finishFiles();  // a map still being read: done with it first
    Bytes raw;
    bool otherLocale = false;  // (the scenario of another locale: a protected map)
    bool archive = lower(path.extension().string()) != ".chk";
    if (archive) {
        // The scenario now; the other files (sounds can be megabytes) on a thread, ready when something needs them.
        if (!readMapChk(path, raw, error, &otherLocale)) return false;
        step("read the scenario");
    } else {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            error = "cannot open " + path.string();
            return false;
        }
        raw.assign(std::istreambuf_iterator<char>(in), {});
    }
    ParseReport report;
    Chk chk = Chk::parse(raw, &report);
    const std::string protection = stardraft::mapProtection(chk, report, otherLocale);
    step("parse the scenario");
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h) || !w || !h) {
        error = "map has no valid DIM section";
        return false;
    }
    if (!unitDataLoaded_) {
        if (!types_.load(data_, error) || !unitSprites_.load(data_, error)) return false;
        unitDataLoaded_ = true;
    }
    step("unit types and sprites");

    chk_ = std::move(chk);
    format_ = mapFormatOf(chk_);
    files_.clear();
    filesError_.clear();
    unreadable_.clear();
    pendingUnreadable_ = std::make_shared<std::vector<std::string>>();
    if (archive)
        pendingFiles_ = std::async(std::launch::async, [path, unreadable = pendingUnreadable_] {
            std::vector<ArchiveFile> files;
            std::string err;
            if (!readMapFiles(path, files, err, {}, unreadable.get())) throw std::runtime_error(err);
            return files;
        });
    asArchive_ = archive;
    path_ = path;
    dyn_ = {}, staleCount_ = 0;
    if (archive && protection.empty()) dynamicOpen(path);  // (the generated triggers go out of the map in memory)
    undo_.clear();
    redo_.clear();
    protected_.clear();  // (the map's data has them: read below)
    openMapData_.clear();
    mapProtection_.clear();  // (open() sets it again)
    protectedChanged();
    selection_.clear();
    selectLocation(-1);
    reload();
    step("terrain, tileset, units");
    if (tileset_.groups.empty()) {
        error = "could not load tileset " + std::string(tilesetName(era_));
        if (!tilesetError_.empty()) error += ": " + tilesetError_;
        return false;
    }
    mapProtection_ = protection;
    // The map's data now (its protected tiles are there before the first edit), not with the other files.
    if (std::string err; archive && readMapFile(path, openMapData_, err, kMapSettingsFile)) {
        std::vector<uint8_t> mask;
        if (const auto v = mapValue("ProtectedTerrain"))
            if (const std::string* text = std::get_if<std::string>(&*v); text && protectedTilesFromText(*text, width(), height(), mask))
                setProtectedTiles(std::move(mask));
    } else {
        openMapData_.clear();
    }
    open_ = true;
    modified_ = false;
    state_ = savedState_ = nextRevision();
    loadMark_ = openMark_ = nextRevision();
    openCheck_ = terrainCheck();
    return true;
}

bool Editor::openChk(const Chk& chk, std::string& error) {
    clearMasks();
    finishFiles();
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h) || !w || !h) return error = "map has no valid DIM section", false;
    if (!unitDataLoaded_) {
        if (!types_.load(data_, error) || !unitSprites_.load(data_, error)) return false;
        unitDataLoaded_ = true;
    }
    chk_ = chk;
    format_ = mapFormatOf(chk_);
    files_.clear();
    filesError_.clear();
    asArchive_ = true;
    path_.clear();
    dyn_ = {}, staleCount_ = 0;
    undo_.clear();
    redo_.clear();
    protected_.clear();
    openMapData_.clear();
    mapProtection_.clear();  // (open() sets it again)
    protectedChanged();
    selection_.clear();
    selectLocation(-1);
    reload();
    if (tileset_.groups.empty()) {
        error = "could not load tileset " + std::string(tilesetName(era_));
        if (!tilesetError_.empty()) error += ": " + tilesetError_;
        return open_ = false;
    }
    open_ = true;
    modified_ = false;
    state_ = savedState_ = nextRevision();
    loadMark_ = openMark_ = nextRevision();
    openCheck_ = terrainCheck();
    return true;
}

bool Editor::takeScenario(const Editor& edited, int shiftX, int shiftY) {
    if (!edited.open_ || &edited == this) return false;
    beginEdit();
    const uint16_t oldW = width_, oldH = height_, oldEra = era_;
    const std::optional<ProtectedBefore> kept = protectedBefore();
    chk_ = edited.chk_;
    selection_.clear();
    selectLocation(-1);
    reload();
    if (era_ != oldEra) setProtectedTiles({});
    else keepProtectedMoved(kept, oldW, oldH, shiftX, shiftY);
    commit(true);
    return true;
}

bool Editor::takeBatchEdit(const Editor& edited) {
    if (!open_ || !edited.open_ || inStroke_ || isProtectedMap() || &edited == this) return false;
    beginEdit();
    const std::vector<Unit> before = units_;
    chk_ = edited.chk_;
    reload();
    selection_ = selectionAfterRestore(before);
    setProtectedTiles(edited.protected_);
    commit(true);
    return true;
}

void Editor::finishFiles() const {
    if (!pendingFiles_.valid()) return;
    try {
        files_ = pendingFiles_.get();
        if (pendingUnreadable_) unreadable_ = *pendingUnreadable_;
        // The archive holds the scenario too: the editor has its own.
        files_.erase(std::remove_if(files_.begin(), files_.end(), [](const ArchiveFile& f) { return lower(f.name) == lower(kChkArchivePath); }), files_.end());
    } catch (const std::exception& e) {
        filesError_ = std::string("cannot read the map's other files: ") + e.what();
    }
}

bool Editor::newMap(uint16_t width, uint16_t height, uint16_t era, uint16_t terrain, std::string& error) {
    clearMasks();
    finishFiles();
    Chk chk;
    if (!createNewScenario(chk, data_, width, height, era, terrain, error)) return false;
    if (!unitDataLoaded_ && !terrainOnly_) {
        if (!types_.load(data_, error) || !unitSprites_.load(data_, error)) return false;
        unitDataLoaded_ = true;
    }
    chk_ = std::move(chk);
    format_ = mapFormatOf(chk_);
    files_.clear();
    asArchive_ = true;
    path_.clear();
    dyn_ = {}, staleCount_ = 0;
    undo_.clear();
    redo_.clear();
    protected_.clear();
    openMapData_.clear();
    mapProtection_.clear();  // (open() sets it again)
    protectedChanged();
    selection_.clear();
    selectLocation(-1);
    reload();
    open_ = !tileset_.groups.empty();
    // The terrain core makes the tiles as StarEdit's new map does (unless a rect no tile fits: then they stay).
    if (open_ && useCore() && core_.load(chk_, tileset_, error) && core_.fill(terrain) && !core_.untileable()) {
        core_.store(chk_);
        reload();
    }
    error.clear();
    modified_ = false;
    state_ = savedState_ = nextRevision();
    loadMark_ = openMark_ = nextRevision();
    openCheck_ = terrainCheck();
    if (!open_) {
        error = "could not load tileset " + std::string(tilesetName(era_));
        if (!tilesetError_.empty()) error += ": " + tilesetError_;
    }
    return open_;
}

bool Editor::newMapFromTerrain(const std::filesystem::path& path, std::string& error) {
    Editor src(data_);
    if (!src.open(path, error)) return false;
    if (src.isProtectedMap()) return error = "The map is protected: its terrain cannot be copied", false;
    if (!newMap(src.width(), src.height(), src.era(), 1, error)) return false;
    for (const SectionName name : {SectionName("ISOM"), SectionName("TILE"), SectionName("MTXM"), SectionName("DD2 ")})
        if (const Section* s = src.chk_.find(name)) chk_.set(name, s->data);
        else if (name == SectionName("TILE")) {  // StarEdit's copy of the tiles: the tiles
            if (const Section* m = src.chk_.find("MTXM")) chk_.set(name, m->data);
        } else if (name == SectionName("ISOM")) chk_.remove(name);  // no ISOM (a protected map): none, not the blank map's
    std::vector<MapSprite> overlays;  // the doodads' overlay sprites: part of their look
    for (const MapSprite& s : src.sprites_)
        for (const Doodad& d : src.doodads_)
            if (const DoodadType* t = src.doodadTypes_.find(d.id);
                t && t->overlayIs(s) && d.x == s.x && d.y == s.y) {
                overlays.push_back(s);
                break;
            }
    writeSprites(chk_, overlays);
    reload();
    modified_ = true;
    state_ = nextRevision();
    return true;
}

// Revisions are unique across all editors, so a cache keyed on one (renderer, minimap) can never
// mistake a new document for the one it replaced.
uint64_t Editor::nextRevision() {
    static std::atomic<uint64_t> counter{1};
    return ++counter;
}

bool Editor::generateMap(const TerrainGenParams& params, std::string& error) {
    // A blank map of the chosen tileset (terrain 1 exists in every tileset; the generator repaints it all).
    if (!newMap(params.width, params.height, params.era, 1, error)) return false;
    if (!generateTerrain(chk_, tileset_, params, error)) return false;
    reload();
    modified_ = true;
    state_ = nextRevision();
    return true;
}

bool Editor::newMapFromTiles(uint16_t width, uint16_t height, uint16_t era, const std::vector<uint16_t>& tiles, std::string& error) {
    if (tiles.size() != size_t(width) * size_t(height)) return error = "The tiles do not fit the map's size", false;
    if (!newMap(width, height, era, 1, error)) return false;
    Bytes data(tiles.size() * 2);
    for (size_t i = 0; i < tiles.size(); ++i) data[2 * i] = uint8_t(tiles[i] & 0xFF), data[2 * i + 1] = uint8_t(tiles[i] >> 8);
    chk_.set("MTXM", data);
    chk_.set("TILE", std::move(data));
    chk_.remove("ISOM");
    reload();
    modified_ = true;
    state_ = nextRevision();
    return true;
}

void Editor::finishGenerated(const std::vector<Unit>& units) {
    writeUnits(chk_, units);
    reload();
    undo_.clear(), redo_.clear();
    modified_ = true;
    state_ = nextRevision();
}

// The slots the Players page shows: the ones the game reads (OWNR), with a start location or not (the checks warn about
// a player with units and no start location); IOWN's when the map has no OWNR.
// A slot that OWNR has as Inactive and IOWN as a type (StarEdit's way for a player with no start location) has IOWN's
// type when the player has a start location, when OWNR has no player at all, or when that type is Computer (the pick
// stays on the page: gameSlots).
Bytes Editor::editorSlots() const {
    const Section* iown = chk_.find("IOWN");
    const Section* ownr = chk_.find("OWNR");
    const bool hasI = iown && iown->data.size() >= 12, hasO = ownr && ownr->data.size() >= 12;
    if (!hasO) return hasI ? Bytes(iown->data.begin(), iown->data.begin() + 12) : Bytes(12, 6);
    Bytes out(ownr->data.begin(), ownr->data.begin() + 12);
    if (!hasI) return out;
    const bool none = std::all_of(out.begin(), out.begin() + 8, [](uint8_t v) { return v == 0; });
    bool starts[8] = {};
    for (const Unit& u : units_)
        if (u.type == 214 /* Start Location */ && u.owner < 8) starts[u.owner] = true;
    for (size_t p = 0; p < 8; ++p)
        if (!out[p] && (none || starts[p] || iown->data[p] == uint8_t(Controller::Computer))) out[p] = iown->data[p];
    return out;
}

Bytes Editor::gameSlots() const {
    if (!chk_.find("IOWN") && !chk_.find("OWNR")) return Bytes(12, 0);
    Bytes out = editorSlots();
    bool used[8] = {};  // (a Computer player with no units, a start location being one, is Inactive for the game)
    for (const Unit& u : units_)
        if (u.owner < 8) used[u.owner] = true;
    for (size_t p = 0; p < 8; ++p)
        if (out[p] == uint8_t(Controller::Computer) && !used[p]) out[p] = 0;
    return out;
}

bool Editor::slotsSaved() const {
    const Section* ownr = chk_.find("OWNR");
    const Bytes slots = gameSlots();
    return (ownr && ownr->data.size() >= 12 && std::equal(slots.begin(), slots.end(), ownr->data.begin())) ||
           (state_ == savedState_ && savedSlots_ == slots);  // (the file has them)
}

Bytes Editor::savedChk() const {
    const Bytes game = gameSlots(), shown = editorSlots();
    // The version and the strings of the map's format (mapFormat): changed in the copy that is written only.
    // A mod's save (setModSaves): VER 206 -> 205 only, the strings as they are.
    Chk version;
    if (const Section* ver = chk_.find("VER ")) version.set("VER ", ver->data);
    if (!modSaves_) setMapFormatVersion(version, format_);
    else if (version.find("VER ") && version.find("VER ")->data == Bytes{206, 0}) version.set("VER ", Bytes{205, 0});
    const Section* ver = chk_.find("VER ");
    const bool newVersion = ver && version.find("VER ")->data != ver->data;
    const bool newStrings = format_ == MapFormat::Classic && !modSaves_ && chk_.find("STRx");
    // (not slotsSaved: the file may have the slots while the working copy has the page's)
    const Section* ownr = chk_.find("OWNR");
    const bool slotsThere = ownr && ownr->data.size() >= 12 && std::equal(game.begin(), game.end(), ownr->data.begin());
    if (slotsThere && !newVersion && !newStrings) return chk_.serialize();
    Chk out = chk_;
    if (newVersion) out.set("VER ", version.find("VER ")->data);
    if (newStrings) setMapFormatStrings(out, format_);  // (strings that do not fit STR stay in STRx)
    if (slotsThere) return out.serialize();
    out.set("OWNR", game);
    Bytes iown = shown;  // (IOWN has the type that the game's slot does not have: the page shows it after a reopen)
    if (const Section* s = chk_.find("IOWN"); s && s->data.size() >= 12) {
        iown.assign(s->data.begin(), s->data.begin() + 12);
        for (size_t p = 0; p < 12; ++p)
            if (game[p] != shown[p]) iown[p] = shown[p];
    }
    out.set("IOWN", std::move(iown));
    return out.serialize();
}

bool Editor::save(const std::filesystem::path& path, std::string& error) {
    if (isProtectedMap()) return error = "The map is protected: StarDraft does not save it", false;
    if (format_ == MapFormat::Classic && classicStringsRequired_ && !modSaves_)  // (the strings in STR, as the 1.16.1 game reads them)
        if (const Section* s = chk_.find("STRx")) {
            Chk strings;
            strings.set("STRx", s->data);
            if (!setMapFormatStrings(strings, format_)) return error = kClassicStrError, false;
        }
    finishFiles();
    // An EUD project's map has no dynamic triggers (TRG-112). A map that becomes one now (a project made from the open
    // map) keeps the generated triggers that the open took out: they go into the map as classic triggers (one undo
    // step), built once more from the blocks or the last text that built. When they do not build, the save is refused.
    const bool dynamicFiles = archiveFile(kDynamicBlocksFile) || archiveFile(kDynamicTriggersSourceFile) || archiveFile(kDynamicTriggersFile);
    bool madeClassic = false, missing = false;
    const bool toProject = dynamicFiles && dynamicTriggersEudProjectMap(path);
    if (toProject && dynamicBuilds()) {
        Bytes r = chk_.serialize();
        std::vector<ArchiveFile> tmp = files_;
        DynamicState s = dyn_;
        dynamicSave(r, files_, tmp, true, false, s);
        if (!s.built && !s.inMap && !s.error.empty())
            return error = "The dynamic triggers could not be kept as classic triggers in the project's map: " + s.error, false;
        if (s.built) {
            beginEdit();
            chk_ = Chk::parse(r);
            reload();
            commit(false);
            // The fingerprint of the triggers as they are now in the map (quiet), and no more builds into it, also when the
            // write below fails (a second try must not add them again).
            for (const char* n : {kDynamicTriggersFile, kDynamicTriggersSourceFile})
                for (const ArchiveFile& f : tmp)
                    if (f.name == n) setQuietArchiveFile(n, f.data);
            madeClassic = true;
        }
        dyn_.eudProject = true;
    } else if (toProject && dyn_.eudProject && archiveFile(kDynamicTriggersFile)) {
        missing = !dynamicTriggersInMap(true);  // (an undo took the triggers that became classic out: say so)
    }
    Bytes raw = savedChk();
    const Bytes slots = gameSlots();
    bool archive = lower(path.extension().string()) != ".chk";
    finishFiles();
    if (archive && !filesError_.empty()) {
        error = filesError_ + " (saving would lose them)";
        return false;
    }
    if (archive) {  // the protected tiles as they are now, in the map's data
        const std::string text = protectedTilesText(saveProtected_ ? *saveProtected_ : protected_, width(), height());
        setMapValue("ProtectedTerrain", text.empty() ? std::nullopt : std::optional<Settings::Value>(text), false);
    }
    if (filesError_.empty() && archiveFile(kLayersFile)) {  // (what the layers made: another editor's save differs)
        const std::string check = terrainCheck();
        setQuietArchiveFile(kLayersCheckFile, Bytes(check.begin(), check.end()));
        openCheck_ = check;  // (the map as this save left it: the layers' check compares with it from now on)
    }
    // The dynamic triggers: built after the classic triggers; the text and the fingerprint into the map's files. Not into
    // an EUD project's map (TRG-112), also when the map becomes one now (a project made from the open map).
    DynamicState state = dyn_;
    state.saved = state.built = state.usedLast = state.inMap = false, state.triggers = 0, state.error.clear();
    state.madeClassic = madeClassic, state.missing = missing;
    const bool dynamic = dynamicFiles;
    std::vector<ArchiveFile> files;
    if (dynamic) {
        files = files_;  // (a copy only then: a map's sounds can be large)
        if (toProject) state.eudProject = true, state.saved = true;
        else dynamicSave(raw, files_, files, archive, false, state);
    }
    if (format_ == MapFormat::Classic && !modSaves_ && (dynamic || madeClassic)) {  // (the generated triggers' strings: in STR too)
        Chk c = Chk::parse(raw);
        if (c.find("STRx")) {
            if (setMapFormatStrings(c, format_)) raw = c.serialize();
            else if (classicStringsRequired_) return error = kClassicStrError, false;
        }
    }
    if (archive) {
        if (!writeMap(path, raw, dynamic ? files : files_, error)) return false;
    } else if (!writeFile(path, std::string_view(reinterpret_cast<const char*>(raw.data()), raw.size()), error)) {
        return false;
    }
    if (archive && dynamic) files_ = std::move(files);  // (quiet: the text and the fingerprint are no edit)
    dyn_ = state;
    path_ = path;
    modified_ = false;
    savedState_ = state_;
    savedSlots_ = slots;
    return true;
}

void Editor::reloadTerrain() {
    terrain_ = readTerrain(chk_, "MTXM");
    terrainRevision_ = nextRevision();
}

// The mod's terrains as ISOM terrains: each takes 15 shapes past the game's (the map file's ISOM has them).
void Editor::buildModTable() {
    modTable_.reset();
    const IsomTerrainTable* game = IsomTerrainTable::forEra(era_);
    const IsomTiles* tiles = tileset_.modTerrains.empty() || tileset_.groups.empty() ? nullptr : IsomTiles::forTileset(tileset_);
    if (game && tiles) {
        std::vector<IsomTerrainTable::Extra> extras;
        auto on = [&](const Tileset::ModTerrain& m, uint16_t id) {  // (m stands on id: a level above it, maybe)
            uint16_t g = m.ground;
            for (int n = 0; n < 16 && g; ++n) {
                if (g == id) return true;
                const Tileset::ModTerrain* o = tileset_.modTerrain(g);
                g = o ? o->ground : 0;
            }
            return false;
        };
        for (size_t i = 0; i < tileset_.modTerrains.size(); ++i) {
            const Tileset::ModTerrain& m = tileset_.modTerrains[i];
            extras.push_back({m.id, m.standIn, m.ground, uint16_t(i + 1), m.name, m.groundTemplate});
            if (m.foreign()) continue;  // (another tileset's template: no twins; its stand-in only paints the map's own pass)
            const Tileset::ModTerrain* g = tileset_.modTerrain(m.ground);
            // (its ground's twins: each terrain with the ground's tiles inside and its template (the same game terrain
            // in the template and on the same one there: a rect where a twin meets its own ground is one game tile), at
            // any height (the tiles where they meet are the same ones, so the step up or down is the same): Caution on
            // Substructure on Dirt or on Jungle; not one on the terrain itself)
            const uint32_t key = g ? g->fillKey : 0xFFFF0000u | m.ground;
            if (!key) continue;
            const uint16_t templ = g ? g->standIn : m.ground, templGround = g ? (g->groundTemplate ? g->groundTemplate : g->ground) : 0;
            for (const Tileset::ModTerrain& o : tileset_.modTerrains)
                if (o.id != m.ground && o.id != m.id && o.fillKey == key && o.standIn == templ && !on(o, m.id) &&
                    (!g || (o.groundTemplate ? o.groundTemplate : o.ground) == templGround))
                    extras.back().twins.push_back(o.id);
        }
        modTable_ = IsomTerrainTable::withExtras(*game, extras, std::max<uint16_t>(game->shapeEnd(), uint16_t(tiles->shapeCount())));
    }
}

const Tileset* Editor::templateTileset(uint8_t era) {
    auto [it, fresh] = templateTilesets_.try_emplace(uint8_t(era & 7));
    if (fresh) {
        auto ts = std::make_unique<Tileset>();
        std::string err;
        if (ts->load(data_, uint16_t(era & 7), err) && !ts->groups.empty()) {
            if (const UnitDataLoader* mod = data_.unitDataLoader(); mod && mod->gameTileGroups)  // (the game's groups: a mod's own have the same edges)
                if (const size_t n = mod->gameTileGroups(era & 7); n && n < ts->groups.size()) ts->groups.resize(n);
            ts->modTerrains.clear();
            it->second = std::move(ts);
        }
    }
    return it->second.get();
}

void Editor::useModTerrains(std::vector<Tileset::ModTerrain> terrains) {
    clearMasks();  // (its ids are others)
    modTerrainsOverride_ = std::move(terrains);
    if (loadedEra_ == era_ && !tileset_.groups.empty()) {  // (the tileset is loaded: only its mod terrains change)
        tileset_.modTerrains = *modTerrainsOverride_;
        buildModTable();
    } else {
        loadedEra_ = 0xFFFF;
    }
    reload();
}

void Editor::reload() {
    readDimensions(chk_, width_, height_);
    era_ = readEra(chk_);
    if (era_ != loadedEra_) {
        clearMasks();  // (another tileset: the ids mean other terrains and tiles)
        std::string err;
        if (tileset_.load(data_, era_, err)) {
            if (modTerrainsOverride_) tileset_.modTerrains = *modTerrainsOverride_;
            if (groupLimit_ && tileset_.groups.size() > groupLimit_) tileset_.groups.resize(groupLimit_);  // (limitGroups)
            doodadTypes_.load(data_, tileset_, era_, err);
            tilesetError_.clear();
            loadedEra_ = era_;
            buildModTable();
        } else {
            tilesetError_ = err;
            loadedEra_ = 0xFFFF;  // the next reload tries again
            modTable_.reset();
        }
    }
    reloadTerrain();
    std::string err;
    isom_.setTileset(tileset_.groups.empty() ? nullptr : &tileset_);  // (its tiles: StarEdit's, through the terrain core)
    isom_.setTable(modTable_.get());
    isom_.setTemplateTilesets([this](uint8_t e) { return templateTileset(e); });
    isomOk_ = isom_.load(chk_, err);
    isomRebuilt_ = false;
    if (!isomOk_ && (!chk_.find("ISOM") || chk_.find("ISOM")->data.empty()))  // no ISOM: made from the tiles, so isometric painting works
        isomOk_ = isomRebuilt_ = isom_.rebuildFromTiles(chk_, err);
    units_ = readUnits(chk_);
    locations_ = readLocations(chk_);
    if (locations_.empty()) {
        // No MRGN yet: Brood War / Remastered maps have 255 locations, originals 64.
        const Section* ver = chk_.find("VER ");
        bool bw = ver && ver->data.size() >= 2 && (ver->data[0] | (ver->data[1] << 8)) >= 63;
        locations_.resize(bw ? 255 : 64);
    }
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    strings_ = StringTable::read(chk_);
    std::erase_if(selection_, [&](int i) { return i < 0 || i >= int(units_.size()); });
    if (selectedLocation_ >= int(locations_.size())) selectedLocation_ = -1;
    revision_ = nextRevision();
}

Editor::Snapshot Editor::snapshot(const Chk& chk, const std::deque<Snapshot>& stack) {
    Snapshot s;
    const Snapshot* prev = stack.empty() ? nullptr : &stack.back();
    for (size_t i = 0; i < chk.sections.size(); ++i) {
        const Section& sec = chk.sections[i];
        // Share the previous snapshot's copy of a section that has not changed since.
        if (prev && i < prev->parts.size() && prev->parts[i].name.c == sec.name.c && *prev->parts[i].data == sec.data) {
            s.parts.push_back(prev->parts[i]);
        } else {
            s.parts.push_back({sec.name, std::make_shared<const Bytes>(sec.data)});
            s.ownBytes += sec.data.size();
        }
    }
    return s;
}

Chk Editor::restore(const Snapshot& s) {
    Chk c;
    for (const auto& p : s.parts) c.sections.push_back({p.name, *p.data});
    return c;
}

std::vector<Editor::Snapshot::File> Editor::fileStates(const std::vector<std::string>& names) const {
    if (names.empty()) return {};  // (a map edit: no wait for the files still being read)
    finishFiles();
    std::vector<Snapshot::File> out;
    for (const std::string& n : names) {
        if (std::any_of(out.begin(), out.end(), [&](const Snapshot::File& f) { return f.name == n; })) continue;
        Snapshot::File f{n};
        for (size_t i = 0; i < files_.size(); ++i)
            if (files_[i].name == n) f.present = true, f.index = i, f.data = files_[i].data;
        out.push_back(std::move(f));
    }
    return out;
}

std::vector<Editor::Snapshot::File> Editor::fileStates(const std::vector<Snapshot::File>& like) const {
    std::vector<std::string> names;
    for (const auto& f : like) names.push_back(f.name);
    return fileStates(names);
}

void Editor::restoreFiles(const std::vector<Snapshot::File>& files) {
    if (files.empty()) return;
    finishFiles();
    for (const auto& f : files)
        std::erase_if(files_, [&](const ArchiveFile& a) { return a.name == f.name; });
    // Back in their places, the first place first, so each index is the one it had.
    std::vector<const Snapshot::File*> back;
    for (const auto& f : files)
        if (f.present) back.push_back(&f);
    std::sort(back.begin(), back.end(), [](const Snapshot::File* a, const Snapshot::File* b) { return a->index < b->index; });
    for (const Snapshot::File* f : back) files_.insert(files_.begin() + long(std::min(f->index, files_.size())), {f->name, f->data});
}

void Editor::pushUndo(const Chk& chk, const std::vector<std::string>& files) {
    undo_.push_back(snapshot(chk, undo_));
    undo_.back().state = state_;
    undo_.back().protect = protectedSnapshot(undo_.size() > 1 ? &undo_[undo_.size() - 2] : nullptr);
    undo_.back().files = fileStates(files);
    for (const auto& f : undo_.back().files) undo_.back().ownBytes += f.data.size();
    undoBytes_ += undo_.back().ownBytes;
    while (undo_.size() > 1 && (undo_.size() > std::min(kUndoSteps, undoLimit_) || undoBytes_ > kUndoBytes)) {
        undoBytes_ -= std::min(undoBytes_, undo_.front().ownBytes);
        undo_.pop_front();
    }
    lastRedo_ = std::move(redo_);
    redo_.clear();
}

void Editor::dropLastUndo() {
    if (fillStep_ || undo_.empty()) return;  // (withHandTiles holds the fill's step: it drops it itself)
    undoBytes_ -= std::min(undoBytes_, undo_.back().ownBytes);
    undo_.pop_back();
    redo_ = std::move(lastRedo_);
    lastRedo_.clear();
}

void Editor::endStrokeStep() {
    const bool took = inStroke_ && strokeStep_;
    inStroke_ = strokeStep_ = false;
    strokeTilesBefore_.clear();  // (a terrain stroke's: endTerrainStroke used them)
    if (!took || undo_.empty()) return;
    // The map as at the stroke's start (every section the same): the stroke placed or painted nothing.
    const Snapshot& s = undo_.back();
    bool same = s.parts.size() == chk_.sections.size();
    for (size_t i = 0; same && i < s.parts.size(); ++i)
        same = s.parts[i].name == chk_.sections[i].name && *s.parts[i].data == chk_.sections[i].data;
    if (same) dropLastUndo();
}

void Editor::beginEdit() {
    if (inStroke_ || fillStep_) return;  // part of a stroke (its first edit took the snapshot), or of a fill (withHandTiles)
    pushUndo(chk_);
}

int Editor::repairIsomFromTiles(std::string& error) {
    const Section* old = chk_.find("ISOM");
    const Bytes before = old ? old->data : Bytes{};
    const Chk backup = chk_;
    beginEdit();
    if (!isom_.rebuildFromTiles(chk_, error)) {  // (as it was: the map, its ISOM, no undo step)
        chk_ = backup;
        std::string ignored;
        isomOk_ = isom_.load(chk_, ignored);
        dropLastUndo();
        return -1;
    }
    isomOk_ = true;
    const Bytes& after = chk_.find("ISOM")->data;
    int changed = 0;
    for (size_t i = 0; i + 1 < std::max(before.size(), after.size()); i += 2)
        if (i + 1 >= before.size() || i + 1 >= after.size() || before[i] != after[i] || before[i + 1] != after[i + 1]) ++changed;
    if (!changed) {
        dropLastUndo();
        return 0;
    }
    commit(true);
    return changed;
}

bool Editor::editTerrainSections(const std::function<void(Chk&)>& edit) {
    if (!open_ || inStroke_) return false;
    edit(chk_);
    reloadTerrain();
    std::string err;
    isomOk_ = isom_.load(chk_, err);
    modified_ = true;
    state_ = nextRevision();
    revision_ = nextRevision();
    return true;
}

bool Editor::editSections(const std::function<void(Chk&)>& edit) {
    if (!open_ || inStroke_) return false;
    const std::vector<Unit> before = units_;
    edit(chk_);
    reload();
    selection_ = selectionAfterRestore(before);  // (the same units stay selected: by serial, not by their places in the list)
    modified_ = true;
    state_ = nextRevision();
    revision_ = nextRevision();
    return true;
}

void Editor::commit(bool terrain) {
    lastRedo_.clear();  // a change: the cleared redo steps are gone for good
    modified_ = true;
    state_ = nextRevision();
    revision_ = nextRevision();
    if (terrain) reloadTerrain();
}

// --- Protected terrain ---------------------------------------------------------------------------

void Editor::protectedChanged() {
    protectedCount_ = size_t(std::count(protected_.begin(), protected_.end(), uint8_t(1)));
    if (!protectedCount_) protected_.clear();
    protectedRevision_ = nextRevision();
}

void Editor::setProtectedTiles(std::vector<uint8_t> mask) {
    protected_ = mask.size() == size_t(width_) * height_ ? std::move(mask) : std::vector<uint8_t>{};
    for (uint8_t& v : protected_) v = v ? 1 : 0;
    protectedChanged();
}

int Editor::protectTiles(const std::vector<std::pair<int, int>>& cells, bool on) {
    if (!open_) return 0;
    std::vector<uint8_t> mask = protected_;
    if (mask.size() != size_t(width_) * height_) mask.assign(size_t(width_) * height_, 0);
    int changed = 0;
    for (auto [x, y] : cells) {
        if (x < 0 || y < 0 || x >= int(width_) || y >= int(height_)) continue;
        uint8_t& v = mask[size_t(y) * width_ + size_t(x)];
        if (v != (on ? 1 : 0)) v = on ? 1 : 0, ++changed;
    }
    if (!changed) return 0;
    beginEdit();
    protected_ = std::move(mask);
    protectedChanged();
    commit(false);
    return changed;
}

std::string Editor::protectedTilesText(const std::vector<uint8_t>& mask, int width, int height) {
    if (mask.empty() || mask.size() != size_t(width) * size_t(height)) return {};
    std::string out = std::to_string(width) + "," + std::to_string(height) + ":";
    bool first = true;
    for (size_t i = 0; i < mask.size();) {
        if (!mask[i]) {
            ++i;
            continue;
        }
        size_t e = i;
        while (e < mask.size() && mask[e]) ++e;
        out += (first ? "" : ",") + std::to_string(i) + "+" + std::to_string(e - i);
        first = false;
        i = e;
    }
    return first ? std::string() : out;
}

bool Editor::protectedTilesFromText(const std::string& text, int width, int height, std::vector<uint8_t>& mask) {
    int w = 0, h = 0, used = 0;
    if (std::sscanf(text.c_str(), "%d,%d:%n", &w, &h, &used) < 2 || w != width || h != height || !used || w <= 0 || h <= 0) return false;
    mask.assign(size_t(w) * size_t(h), 0);
    size_t at = size_t(used);
    while (at < text.size()) {
        size_t end = text.find(',', at);
        if (end == std::string::npos) end = text.size();
        unsigned long long from = 0, n = 0;
        if (std::sscanf(text.substr(at, end - at).c_str(), "%llu+%llu", &from, &n) != 2 || from > mask.size() || n > mask.size() - from) return false;
        std::fill(mask.begin() + long(from), mask.begin() + long(from + n), uint8_t(1));
        at = end + 1;
    }
    return true;
}

// --- The map's data ------------------------------------------------------------------------------

namespace {
std::map<std::string, Settings::Value> mapDataOf(const Bytes* data, std::map<std::string, std::string>* foreign = nullptr) {
    std::map<std::string, Settings::Value> values;
    if (data && !Settings::fromText(std::string(data->begin(), data->end()), values, foreign)) values.clear();
    return values;
}
}  // namespace

std::optional<Settings::Value> Editor::mapValue(const std::string& name) const {
    // (an open's other files not read yet: the map's data as the open read it; no wait)
    const bool read = filesRead();
    const ArchiveFile* f = read ? archiveFile(kMapSettingsFile) : nullptr;
    const std::map<std::string, Settings::Value> values = mapDataOf(f ? &f->data : read || openMapData_.empty() ? nullptr : &openMapData_);
    const auto it = values.find(name);
    if (it == values.end()) return std::nullopt;
    return it->second;
}

void Editor::setMapValue(const std::string& name, std::optional<Settings::Value> value, bool undoStep) {
    finishFiles();
    std::map<std::string, std::string> foreign;
    const ArchiveFile* f = archiveFile(kMapSettingsFile);
    std::map<std::string, Settings::Value> values = mapDataOf(f ? &f->data : nullptr, &foreign);
    bool changed = false;
    for (const char* old : {"Panels", "SidePanels"})  // (an older save copied the program's palette panels in here)
        changed |= values.erase(old) + foreign.erase(old) > 0;
    const auto it = values.find(name);
    if (!changed && (value ? it != values.end() && it->second == *value : it == values.end())) return;
    if (value) values[name] = std::move(*value);
    else values.erase(name);
    foreign.erase(name);
    const bool none = values.empty() && foreign.empty();
    const std::string text = Settings::toText(values, &foreign);
    if (undoStep) {
        if (none) removeArchiveFile(kMapSettingsFile);
        else setArchiveFiles({{kMapSettingsFile, Bytes(text.begin(), text.end())}});
    } else if (none) {
        removeQuietArchiveFiles({kMapSettingsFile});
    } else {
        setQuietArchiveFile(kMapSettingsFile, Bytes(text.begin(), text.end()));
    }
}

std::vector<uint8_t> Editor::fogMask() const {
    std::vector<uint8_t> mask(size_t(width_) * height_, 0xFF);
    if (const Section* s = chk_.find("MASK")) std::copy_n(s->data.begin(), std::min(s->data.size(), mask.size()), mask.begin());
    return mask;
}

int Editor::setFog(const std::vector<std::pair<int, int>>& cells, uint8_t players, bool on) {
    if (!open_ || !players) return 0;
    std::vector<uint8_t> mask = fogMask();
    int changed = 0;
    for (auto [x, y] : cells) {
        if (x < 0 || y < 0 || x >= int(width_) || y >= int(height_)) continue;
        uint8_t& v = mask[size_t(y) * width_ + size_t(x)];
        const uint8_t to = on ? uint8_t(v | players) : uint8_t(v & ~players);
        if (v != to) v = to, ++changed;
    }
    if (!changed) return 0;
    beginEdit();
    chk_.set("MASK", Bytes(mask.begin(), mask.end()));
    commit(false);
    return changed;
}

void Editor::shiftProtected(int oldWidth, int oldHeight, int dx, int dy) {
    const std::vector<uint8_t> old = std::move(protected_);
    protected_.clear();
    if (old.size() == size_t(oldWidth) * size_t(oldHeight)) {
        protected_.assign(size_t(width_) * height_, 0);
        for (int y = 0; y < oldHeight; ++y)
            for (int x = 0; x < oldWidth; ++x)
                if (const int nx = x + dx, ny = y + dy; old[size_t(y) * oldWidth + x] && nx >= 0 && ny >= 0 && nx < int(width_) && ny < int(height_))
                    protected_[size_t(ny) * width_ + size_t(nx)] = 1;
    }
    protectedChanged();
}

void Editor::keepProtectedMoved(const std::optional<ProtectedBefore>& before, int oldWidth, int oldHeight, int dx, int dy) {
    shiftProtected(oldWidth, oldHeight, dx, dy);
    if (!before || !protectedCount_ || before->mtxm.tiles.size() != size_t(oldWidth) * size_t(oldHeight) ||
        before->tile.tiles.size() != before->mtxm.tiles.size())
        return;
    // (the tiles before, where they are now: the other tiles as they are now, restoreProtected does not write them)
    std::optional<ProtectedBefore> moved = protectedBefore();
    if (!moved || moved->mtxm.tiles.size() != protected_.size() || moved->tile.tiles.size() != protected_.size()) return;
    for (int y = 0; y < oldHeight; ++y)
        for (int x = 0; x < oldWidth; ++x)
            if (const int nx = x + dx, ny = y + dy; nx >= 0 && ny >= 0 && nx < int(width_) && ny < int(height_)) {
                const size_t from = size_t(y) * size_t(oldWidth) + size_t(x), to = size_t(ny) * width_ + size_t(nx);
                moved->mtxm.tiles[to] = before->mtxm.tiles[from], moved->tile.tiles[to] = before->tile.tiles[from];
            }
    restoreProtected(moved, false);
}

std::shared_ptr<const std::vector<uint8_t>> Editor::protectedSnapshot(const Snapshot* prev) const {
    if (protected_.empty()) return nullptr;
    if (prev && prev->protect && *prev->protect == protected_) return prev->protect;
    return std::make_shared<const std::vector<uint8_t>>(protected_);
}

void Editor::restoreProtectedSnapshot(const std::shared_ptr<const std::vector<uint8_t>>& mask) {
    if ((mask ? *mask : std::vector<uint8_t>{}) == protected_) return;
    protected_ = mask ? *mask : std::vector<uint8_t>{};
    protectedChanged();
}

bool Editor::doodadOnProtected(const Doodad& d) const {
    const DoodadType* t = protectedCount_ ? doodadTypes_.find(d.id) : nullptr;
    if (!t) return false;
    const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
    for (int y = ty; y < ty + int(t->height); ++y)
        for (int x = tx; x < tx + int(t->width); ++x)
            if (tileProtected(x, y)) return true;
    return false;
}

bool Editor::protectedNear(int x0, int y0, int x1, int y1, int margin) const {
    if (!protectedCount_ || protected_.size() != size_t(width_) * height_) return false;
    // (grid corners to tiles: corner x is 2 tiles across, corner y 1 tile down; a corner touches the rects x - 1 to x)
    const int tx0 = std::max(0, (x0 - margin - 1) * 2), tx1 = std::min(int(width_) - 1, (x1 + margin) * 2 + 1);
    const int ty0 = std::max(0, y0 - margin - 1), ty1 = std::min(int(height_) - 1, y1 + margin);
    for (int ty = ty0; ty <= ty1; ++ty)
        for (int tx = tx0; tx <= tx1; ++tx)
            if (protected_[size_t(ty) * width_ + size_t(tx)]) return true;
    return false;
}

int Editor::pinProtected(std::vector<CornerValue>& corners, int margin) const {
    if (corners.empty() || !protectedCount_) return -1;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (const auto& c : corners) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    if (!protectedNear(x0, y0, x1, y1, margin)) return -1;
    std::erase_if(corners, [&](const CornerValue& c) { return cornerProtected(c.x, c.y); });
    const int kept = int(corners.size());
    std::set<std::pair<int, int>> pinned;
    const IsomTerrainTable* table = modTable_ ? modTable_.get() : IsomTerrainTable::forEra(era_);
    for (int ry = std::max(0, y0 - margin - 1); ry <= std::min(isom_.rectRows() - 1, y1 + margin); ++ry)
        for (int rx = std::max(0, x0 - margin - 1); rx <= std::min(isom_.rectCols() - 1, x1 + margin); ++rx)
            if (rectProtected(rx, ry))
                for (int cy = ry; cy <= ry + 1; ++cy)
                    for (int cx = rx; cx <= rx + 1; ++cx)
                        if (const uint16_t t = isom_.terrainAt(cx, cy); isom_.isCorner(cx, cy) && (!table || table->isTerrain(t)) &&
                                                                         pinned.insert({cx, cy}).second)
                            corners.push_back({cx, cy, t});
    return kept;
}

std::optional<Editor::ProtectedBefore> Editor::protectedBefore() const {
    if (!protectedCount_) return std::nullopt;
    ProtectedBefore b;
    b.mtxm = readTerrain(chk_, "MTXM");
    b.tile = chk_.has("TILE") ? readTerrain(chk_, "TILE") : b.mtxm;
    return b;
}

bool Editor::restoreProtected(const std::optional<ProtectedBefore>& before, bool doodads) {
    if (!before || protected_.size() != size_t(width_) * height_) return false;
    TerrainLayer mtxm = readTerrain(chk_, "MTXM"), tile = chk_.has("TILE") ? readTerrain(chk_, "TILE") : mtxm;
    const size_t n = protected_.size();
    if (mtxm.tiles.size() != n || tile.tiles.size() != n || before->mtxm.tiles.size() != n || before->tile.tiles.size() != n) return false;
    // (and every tile of a doodad on protected tiles: the doodad stays whole, so the edit does not take it away and put
    // the terrain under it on the protected tiles)
    std::vector<uint8_t> keep = protected_;
    for (const Doodad& d : doodads ? doodads_ : std::vector<Doodad>{}) {
        if (!doodadOnProtected(d)) continue;
        const DoodadType* t = doodadTypes_.find(d.id);
        const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
        for (int y = std::max(0, ty); y < std::min(int(height_), ty + int(t->height)); ++y)
            for (int x = std::max(0, tx); x < std::min(int(width_), tx + int(t->width)); ++x) keep[size_t(y) * width_ + size_t(x)] = 1;
    }
    bool back = false, tileBack = false;
    for (size_t i = 0; i < n; ++i) {
        if (!keep[i]) continue;
        if (mtxm.tiles[i] != before->mtxm.tiles[i]) mtxm.tiles[i] = before->mtxm.tiles[i], back = true;
        if (tile.tiles[i] != before->tile.tiles[i]) tile.tiles[i] = before->tile.tiles[i], tileBack = true;
    }
    auto pack = [](const TerrainLayer& t) {
        Bytes out;
        out.reserve(t.tiles.size() * 2);
        for (uint16_t v : t.tiles) appendU16(out, v);
        return out;
    };
    if (back) chk_.set("MTXM", pack(mtxm));
    if (tileBack && chk_.has("TILE")) chk_.set("TILE", pack(tile));
    return back || tileBack;
}

// After an undo or redo: the units that were selected stay selected where they are now (by their serial; a unit that
// is not on the map now is no longer selected), so a selection never points to another unit.
std::vector<int> Editor::selectionAfterRestore(const std::vector<Unit>& before) const {
    std::vector<int> out;
    for (int i : selection_) {
        if (i < 0 || size_t(i) >= before.size()) continue;
        const Unit& was = before[size_t(i)];
        int at = -1;
        if (size_t(i) < units_.size() && units_[size_t(i)].serial == was.serial) at = i;
        for (size_t j = 0; at < 0 && j < units_.size(); ++j)
            if (units_[j].serial == was.serial) at = int(j);
        if (at >= 0 && std::find(out.begin(), out.end(), at) == out.end()) out.push_back(at);
    }
    return out;
}

void Editor::undo(size_t steps) {
    if (undo_.empty() || inStroke_ || !steps) return;  // (a stroke that the mouse still holds: its end comes first)
    const std::vector<Unit> before = units_;
    for (size_t i = 0; i < steps && !undo_.empty(); ++i) undoOne();
    reload();
    loadMark_ = nextRevision();
    selection_ = selectionAfterRestore(before);
    modified_ = state_ != savedState_;
}

void Editor::undoWithoutRedo() {
    if (undo_.empty() || inStroke_) return;
    std::deque<Snapshot> keep = std::move(lastRedo_);  // (the redo steps that the step's pushUndo put aside)
    lastRedo_.clear();
    undo(1);
    redo_ = std::move(keep);
}

void Editor::undoOne() {
    lastRedo_.clear();
    redo_.push_back(snapshot(chk_, redo_));
    redo_.back().state = state_;
    redo_.back().protect = protectedSnapshot(redo_.size() > 1 ? &redo_[redo_.size() - 2] : nullptr);
    redo_.back().files = fileStates(undo_.back().files);
    for (const auto& f : redo_.back().files) redo_.back().ownBytes += f.data.size();
    restoreFiles(undo_.back().files);
    chk_ = restore(undo_.back());
    state_ = undo_.back().state;
    restoreProtectedSnapshot(undo_.back().protect);
    undoBytes_ -= std::min(undoBytes_, undo_.back().ownBytes);
    undo_.pop_back();
}

void Editor::redo(size_t steps) {
    if (redo_.empty() || inStroke_ || !steps) return;
    const std::vector<Unit> before = units_;
    for (size_t i = 0; i < steps && !redo_.empty(); ++i) redoOne();
    reload();
    loadMark_ = nextRevision();
    selection_ = selectionAfterRestore(before);
    modified_ = state_ != savedState_;
}

void Editor::redoOne() {
    lastRedo_.clear();
    undo_.push_back(snapshot(chk_, undo_));
    undo_.back().state = state_;
    undo_.back().protect = protectedSnapshot(undo_.size() > 1 ? &undo_[undo_.size() - 2] : nullptr);
    undo_.back().files = fileStates(redo_.back().files);
    for (const auto& f : undo_.back().files) undo_.back().ownBytes += f.data.size();
    undoBytes_ += undo_.back().ownBytes;
    restoreFiles(redo_.back().files);
    chk_ = restore(redo_.back());
    state_ = redo_.back().state;
    restoreProtectedSnapshot(redo_.back().protect);
    redo_.pop_back();
}

// --- Terrain -------------------------------------------------------------------------------------

void Editor::beginTerrainStroke() {
    if (!isomOk_ || inStroke_) return;
    beginEdit();
    inStroke_ = strokeStep_ = true;
    strokeAsked_ = strokeVariant_ = 0;
    isom_.beginStroke();
    strokeTilesBefore_ = terrain_.tiles;
    if (!terrainMask_.empty()) maskGround_ = isom_;
}

uint16_t Editor::brushTerrain(int px, int py, uint16_t terrain) {
    if (inStroke_ && strokeAsked_ == terrain && strokeVariant_) return strokeVariant_;
    // (it, the terrains with its set (its pieces and fill: High Floor on High Asphalt for Floor on Asphalt), and their variants)
    std::vector<uint16_t> each{terrain};
    if (const Tileset::ModTerrain* own = tileset_.modTerrain(terrain); own && !own->pieces.empty())
        for (const Tileset::ModTerrain& m : tileset_.modTerrains)
            if (m.id != terrain && !m.pieces.empty() && m.pieces[0] == own->pieces[0] && m.fillKey == own->fillKey) each.push_back(m.id);
    uint16_t best = terrain;
    if (each.size() > 1 && modTable_) {
        // (the one already there, else the one nearest to the terrain there: the one whose ground or a twin of it is there)
        const uint16_t under = terrainAt(px, py);
        int bestD = 1 << 20;
        for (uint16_t t : each)
            if (const int d = t == under ? -1 : modTable_->distance(t, under); d < bestD) bestD = d, best = t;
    }
    if (inStroke_) strokeAsked_ = terrain, strokeVariant_ = best;
    return best;
}

void Editor::paintTerrain(int px, int py, uint16_t terrain, int brushSize) {
    if (!isomOk_) return;
    if (protectedCount_ || !terrainMask_.empty() || copyOptions_.terrain >= 0 ||
        std::any_of(copyOptions_.choices.begin(), copyOptions_.choices.end(), [](const CopyChoice& c) { return c.terrain >= 0; })) {
        // The common brush path resolves each copy's terrain and keeps protected tiles.
        paintBrush(px, py, terrain, Brush{Brush::Diamond, float(std::max(1, brushSize))});
        return;
    }
    bool own = !inStroke_;
    if (own) beginTerrainStroke();
    terrain = brushTerrain(px, py, terrain);
    const int reach = brushSize * 64 + 256;
    const std::vector<int> watch = placeableUnitsIn({px - reach, py - reach, px + reach, py + reach});
    const std::vector<uint8_t> intact = doodadsIntact();
    const TerrainLayer before = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    if (isom_.paintAtPixel(px, py, terrain, brushSize)) {
        // Tiles under the brush that the ISOM does not give (null tiles and other tiles placed in Rectangle mode) get
        // the terrain's tiles, also where the ISOM terrain is the painted one already (GitHub feedback #118, #143).
        // Only the tiles in the painted diamond (brushSize diamonds of 64 x 32 px), not a box around it.
        const float hw = brushSize * 32.0f, hh = brushSize * 16.0f;
        for (int ty = std::max(0, int(py - hh) / 32); ty <= std::min(int(height_) - 1, int(py + hh) / 32); ++ty)
            for (int tx = std::max(0, int(px - hw) / 32); tx <= std::min(int(width_) - 1, int(px + hw) / 32); ++tx) {
                const float dx = std::abs(tx * 32 + 16 - float(px)) / hw, dy = std::abs(ty * 32 + 16 - float(py)) / hh;
                if (dx + dy <= 1.0f && size_t(ty) * width_ + tx < before.tiles.size() && !isom_.tileFromIsom(chk_, before, tx, ty))
                    isom_.markRectDirty(tx / 2, ty);
            }
        std::string err;
        isom_.store(chk_, err);
        if (!tileset_.groupTerrains.empty()) sprinkleModTiles(before);
        commit(true);
        pruneDoodads(intact, true);
        pruneUnits(watch);
    }
    if (own) endTerrainStroke();
}

void Editor::endTerrainStroke() {
    if (inStroke_ && !strokeTilesBefore_.empty()) refitRamps(*this, strokeTilesBefore_);  // (in the stroke's undo step)
    strokeTilesBefore_.clear();
    maskGround_.reset();
    endStrokeStep();
    isom_.beginStroke();  // (a paste or fill after it chooses its own ground)
}

void Editor::beginStroke() {
    if (inStroke_) return;
    beginEdit();
    inStroke_ = strokeStep_ = true;
}

// A stroke that placed or painted nothing leaves no undo step (issue #29).
void Editor::endStroke() { endStrokeStep(); }

// --- Symmetry ------------------------------------------------------------------------------------

std::pair<int, int> Editor::anchorOnGrid(int px, int py) const {
    return {std::clamp(int(std::lround(px / 64.0)), 0, width_ / 2) * 64,  // (an odd width: its last grid point inside)
            std::clamp(int(std::lround(py / 32.0)), 0, int(height_)) * 32};
}

void Editor::setSymmetryCenter(int px, int py) {
    if (px < 0 || py < 0) return void(symmetryX_ = symmetryY_ = -1);
    std::tie(symmetryX_, symmetryY_) = anchorOnGrid(px, py);
}

std::vector<std::pair<int, int>> Editor::symmetryAnchors() const {
    std::vector<std::pair<int, int>> out{symmetryCenter()};
    const int W = width_ * 32, H = height_ * 32;
    for (const auto& a : moreAnchors_)  // (another map's size: those outside do nothing)
        if (a.first <= W && a.second <= H) out.push_back(a);
    return out;
}

int Editor::addSymmetryAnchor(int px, int py) {
    const auto at = anchorOnGrid(px, py);
    const auto now = symmetryAnchors();
    if (int(now.size()) >= kMaxSymmetryAnchors || std::find(now.begin(), now.end(), at) != now.end()) return -1;
    moreAnchors_.push_back(at);
    return int(moreAnchors_.size());
}

// The place in moreAnchors_ of symmetryAnchors()'s index (those on this map), or -1.
int Editor::moreAnchorOf(int index) const {
    const int W = width_ * 32, H = height_ * 32;
    for (int i = 0, on = 0; i < int(moreAnchors_.size()); ++i)
        if (moreAnchors_[size_t(i)].first <= W && moreAnchors_[size_t(i)].second <= H && ++on == index) return i;
    return -1;
}

void Editor::setSymmetryAnchor(int index, int px, int py) {
    if (index == 0) return setSymmetryCenter(px, py);
    if (const int at = moreAnchorOf(index); at >= 0) moreAnchors_[size_t(at)] = anchorOnGrid(px, py);
}

void Editor::removeSymmetryAnchor(int index) {
    const int at = moreAnchorOf(index == 0 ? 1 : index);
    if (index < 0 || at < 0) return;
    if (index == 0) std::tie(symmetryX_, symmetryY_) = moreAnchors_[size_t(at)];  // (the next one is the center now)
    moreAnchors_.erase(moreAnchors_.begin() + at);
}

// The map's middle for the anchor: the center's as symmetryCenter gives it, another one's on the grid.
std::pair<int, int> Editor::anchorMiddle(int index) const {
    return index == 0 ? std::pair(width_ * 16, height_ * 16) : anchorOnGrid(width_ * 16, height_ * 16);
}

bool Editor::canCenterSymmetryAnchor(int index) const {
    const auto now = symmetryAnchors();
    return index >= 0 && index < int(now.size()) && now[size_t(index)] != anchorMiddle(index);
}

bool Editor::centerSymmetryAnchor(int index) {
    if (!canCenterSymmetryAnchor(index)) return false;
    if (index == 0) symmetryX_ = symmetryY_ = -1;
    else moreAnchors_[size_t(moreAnchorOf(index))] = anchorMiddle(index);
    mergeSymmetryAnchors();
    return true;
}

int Editor::mergeSymmetryAnchors() {
    std::vector<std::pair<int, int>> seen{symmetryCenter()};
    const size_t before = moreAnchors_.size();
    std::erase_if(moreAnchors_, [&](const std::pair<int, int>& a) {
        if (std::find(seen.begin(), seen.end(), a) != seen.end()) return true;
        seen.push_back(a);
        return false;
    });
    return int(before - moreAnchors_.size());
}

std::pair<int, int> Editor::symmetryCenter() const {
    const int W = width_ * 32, H = height_ * 32;
    if (symmetryX_ < 0 || symmetryX_ > W || symmetryY_ < 0 || symmetryY_ > H) return {W / 2, H / 2};  // (another map's size: the middle)
    return {symmetryX_, symmetryY_};
}

std::pair<int, int> Editor::mirror(int px, int py, int which, std::pair<int, int> center) const {
    const double W = width_ * 32.0, H = height_ * 32.0;
    const auto [cx, cy] = center;
    const double u = (px - cx) / W, v = (py - cy) / H;  // (the diagonals: in the map's proportions)
    switch (which) {
    case 0: return {2 * cx - px, py};  // left/right
    case 1: return {px, 2 * cy - py};  // top/bottom
    case 3: return {int(std::lround(cx + v * W)), int(std::lround(cy + u * H))};  // diagonal
    case 4: return {int(std::lround(cx - v * W)), int(std::lround(cy - u * H))};  // other diagonal
    case 5: return {int(std::lround(cx + 2.0 * (py - cy))), int(std::lround(cy + (px - cx) / 2.0))};  // 2:1, down to the right
    case 6: return {int(std::lround(cx - 2.0 * (py - cy))), int(std::lround(cy - (px - cx) / 2.0))};  // 2:1, up to the right
    }
    return {px, py};
}

std::pair<int, int> Editor::turnPoint(int px, int py, int k, std::pair<int, int> center) const {
    constexpr double kTau = 6.283185307179586;
    const double W = width_ * 32.0, H = height_ * 32.0;
    const double a = kTau * k / turns_, c = std::cos(a), s = std::sin(a);
    const auto [cx, cy] = center;
    if (turnScale_ != TurnMap) {  // Isometric: the height counts twice (a diamond turns to a diamond); Tile: 1:1
        const double k2 = turnScale_ == TurnIsometric ? 2.0 : 1.0, u = px - cx, v = k2 * (py - cy);
        return {int(std::lround(cx + u * c - v * s)), int(std::lround(cy + (u * s + v * c) / k2))};
    }
    const double u = (px - cx) / W, v = (py - cy) / H;  // from the center, in the map's proportions
    return {int(std::lround(cx + (u * c - v * s) * W)), int(std::lround(cy + (u * s + v * c) * H))};
}

void Editor::turnMatrix(int k, double m[4]) const {
    constexpr double kTau = 6.283185307179586;
    const double a = kTau * k / turns_, c = std::cos(a), s = std::sin(a), r = double(width_) / height_;
    if (turnScale_ == TurnIsometric) m[0] = c, m[1] = -2 * s, m[2] = s / 2, m[3] = c;
    else if (turnScale_ == TurnTile) m[0] = c, m[1] = -s, m[2] = s, m[3] = c;
    else m[0] = c, m[1] = -s * r, m[2] = s / r, m[3] = c;
}

void Editor::mirrorMatrix(int which, double m[4]) const {
    const double r = double(width_) / height_;
    m[0] = 1, m[1] = 0, m[2] = 0, m[3] = 1;
    switch (which) {
    case 0: m[0] = -1; break;
    case 1: m[3] = -1; break;
    case 3: m[0] = 0, m[1] = r, m[2] = 1 / r, m[3] = 0; break;
    case 4: m[0] = 0, m[1] = -r, m[2] = -1 / r, m[3] = 0; break;
    case 5: m[0] = 0, m[1] = 2, m[2] = 0.5, m[3] = 0; break;
    case 6: m[0] = 0, m[1] = -2, m[2] = -0.5, m[3] = 0; break;
    }
}

std::pair<int, int> Editor::cellMiddle(int px, int py, SymmetryCell cell) {
    const auto fl = [](int v, int d) { return int(std::floor(double(v) / d)); };
    switch (cell) {
    case SymmetryCell::Tile: return {fl(px, 32) * 32 + 16, fl(py, 32) * 32 + 16};
    case SymmetryCell::TilePair: return {fl(px, 64) * 64 + 32, fl(py, 32) * 32 + 16};
    case SymmetryCell::Isom: {  // (the diamond round a corner: |x/64 - X| + |y/32 - Y| <= 1, so u and v round to odd numbers)
        const double u = px / 64.0 + py / 32.0, v = px / 64.0 - py / 32.0;
        const int U = 2 * int(std::floor(u / 2)) + 1, V = 2 * int(std::floor(v / 2)) + 1;
        return {(U + V) / 2 * 64, (U - V) / 2 * 32};
    }
    default: return {px, py};
    }
}

void Editor::setSymmetry(Symmetry s) {
    static const int masks[] = {0, Mirror::LeftRight, Mirror::TopBottom, Mirror::LeftRight | Mirror::TopBottom, 0,
                                Mirror::Diagonal, Mirror::AntiDiagonal, 0};
    static const int turns[] = {1, 1, 1, 1, 2, 1, 1, 4};
    mirrors_ = masks[int(s)];
    turns_ = turns[int(s)];
    copyOptions_.opposite = copyOptions_.mirroredRotations = false;
}

Symmetry Editor::symmetry() const {
    if (!mirrors_ && turns_ == 1 && copyOptions_.opposite) return Symmetry::Rotate180;
    if (!mirrors_ && turns_ == 2) return Symmetry::Rotate180;
    if (!mirrors_ && turns_ == 4) return Symmetry::Rotate4;
    switch (mirrors_) {
    case 0: return Symmetry::None;
    case Mirror::LeftRight: return Symmetry::Horizontal;
    case Mirror::TopBottom: return Symmetry::Vertical;
    case Mirror::Diagonal: return Symmetry::Diagonal;
    case Mirror::AntiDiagonal: return Symmetry::AntiDiagonal;
    default: return Symmetry::Both;  // a mix
    }
}

// The places a point repeats at: the point, then every place the chosen mirrors and turns reach from it and from
// each other (their group) round the main anchor (the center), then that whole pattern again at each other anchor,
// moved by the anchor's offset from the main one; at most kMaxSymmetricPlaces. A place outside the map is left out.
// Each carries whether it is mirrored across a vertical or horizontal axis (a copy turned half way is turned both ways).
std::vector<Editor::SymmetricPlace> Editor::symmetricPlaces(int px, int py, int margin, SymmetryCell cell) const {
    std::vector<SymmetricPlace> out;
    const double w = width_ * 32.0, h = height_ * 32.0;
    if (!w || !h) return out;
    const auto transforms = symmetrySuppressed_ ? std::vector<CopyTransform>{{}} : availableCopies();
    if (transforms.size() == 1) return {{px, py}};
    const auto anchors = symmetryAnchors();
    const auto [cx, cy] = anchors.front();
    const auto [sx, sy] = stableTurns_ && turns_ > 1 ? cellMiddle(px, py, cell) : std::pair{px, py};
    std::vector<SymmetricPlace> pattern;
    for (size_t k = 0; k < transforms.size(); ++k) {
        const auto t = transforms[k];
        int terrain = k ? copyOptions_.terrain : -1;
        int rawTile = k ? copyOptions_.rawTile : -1;
        if (k) {
            const auto key = t.key();
            const auto it =
                std::find_if(copyOptions_.choices.begin(), copyOptions_.choices.end(), [&](const CopyChoice& c) { return c.key == key; });
            if (it != copyOptions_.choices.end()) {
                if (!it->enabled) continue;
                if (it->terrain >= 0) terrain = it->terrain;
                if (it->rawTile >= 0) rawTile = it->rawTile;
            }
        }
        const double u = ((k ? sx : px) - cx) / w, v = ((k ? sy : py) - cy) / h;
        const int x = int(std::lround(cx + (t.a * u + t.b * v) * w));
        const int y = int(std::lround(cy + (t.c * u + t.d * v) * h));
        const bool axial = std::abs(t.b) < 1e-6 && std::abs(t.c) < 1e-6;
        pattern.push_back({x, y, t, terrain, axial && t.a < 0, axial && t.d < 0, rawTile, {t.a, t.b * w / h, t.c * h / w, t.d}});
    }
    for (const auto& [ax, ay] : anchors) {
        for (auto p : pattern) {
            p.x += ax - cx;
            p.y += ay - cy;
            if (!out.empty() || ax != cx || ay != cy) {
                if (p.x < -margin || p.y < -margin || p.x > w + margin || p.y > h + margin) continue;
                if (std::any_of(out.begin(), out.end(), [&](const SymmetricPlace& existing) {
                        return std::abs(existing.x - p.x) <= 1 && std::abs(existing.y - p.y) <= 1;
                    })) continue;
            }
            out.push_back(p);
            if (out.size() == kMaxSymmetricPlaces) return out;
        }
    }
    return out;
}

// A shape's copies (the tile tools' Line and shapes): its points turned and mirrored as the symmetry has them (Isometric
// or the map's proportions stretch them), the shape itself first, each copy with its own terrain and tile (copy options);
// each anchor repeats them. No point is left out (the shape is drawn again from its points: a copy reaches as it reaches).
std::vector<Editor::SymmetricShape> Editor::symmetricShapes(const std::vector<std::pair<int, int>>& pts) const {
    const auto anchors = symmetryAnchors();
    const auto [cx, cy] = anchors.front();
    std::vector<SymmetricShape> out{{pts, -1, -1, cx, cy}};
    const double w = width_ * 32.0, h = height_ * 32.0;
    if (!w || !h || symmetrySuppressed_) return out;
    const auto transforms = availableCopies();
    if (transforms.size() == 1) return out;
    for (const auto& [ax, ay] : anchors)
        for (size_t k = 0; k < transforms.size(); ++k) {
            if (k == 0 && ax == cx && ay == cy) continue;  // (the shape itself)
            const auto& t = transforms[k];
            int terrain = k ? copyOptions_.terrain : -1, rawTile = k ? copyOptions_.rawTile : -1;
            if (k) {
                const auto key = t.key();
                const auto it = std::find_if(copyOptions_.choices.begin(), copyOptions_.choices.end(), [&](const CopyChoice& c) { return c.key == key; });
                if (it != copyOptions_.choices.end()) {
                    if (!it->enabled) continue;
                    if (it->terrain >= 0) terrain = it->terrain;
                    if (it->rawTile >= 0) rawTile = it->rawTile;
                }
            }
            SymmetricShape copy{{}, terrain, rawTile, ax, ay};
            for (const auto& [px, py] : pts) {
                const double u = (px - cx) / w, v = (py - cy) / h;
                copy.pts.push_back({int(std::lround(cx + (t.a * u + t.b * v) * w)) + ax - cx, int(std::lround(cy + (t.c * u + t.d * v) * h)) + ay - cy});
            }
            out.push_back(std::move(copy));
        }
    return out;
}

std::vector<std::pair<int, int>> Editor::symmetricPoints(int px, int py, SymmetryCell cell) const {
    std::vector<std::pair<int, int>> out;
    for (const SymmetricPlace& p : symmetricPlaces(px, py, 0, cell)) out.push_back({p.x, p.y});
    return out;
}

std::vector<Editor::SymmetryTarget> Editor::symmetryTargets(int px, int py) const {
    std::vector<SymmetryTarget> out;
    for (const auto& p : symmetricPlaces(px, py)) out.push_back({p.x, p.y, p.terrain, p.rawTile});
    return out;
}

std::vector<Editor::TileAt> Editor::symmetricRawTiles(int tx, int ty, uint16_t value) const {
    std::vector<TileAt> out;
    for (const auto& p : symmetricPlaces(tx * 32 + 16, ty * 32 + 16)) {
        const int x = int(std::floor(p.x / 32.0)), y = int(std::floor(p.y / 32.0));
        if (x >= 0 && y >= 0 && x < width_ && y < height_) out.push_back({x, y, uint16_t(p.rawTile < 0 ? value : p.rawTile)});
    }
    return out;
}

// The points a terrain brush paints at: the brush's own place first (brushPlaces), then its copies'.
std::vector<std::pair<int, int>> Editor::terrainSymmetricPoints(int px, int py, const Brush& brush) const {
    std::vector<std::pair<int, int>> out;
    for (const SymmetricPlace& p : brushPlaces(px, py, brush)) out.push_back({p.x, p.y});
    return out;
}

// The Isometric brush's corners at the brush and at each of its copies (each copy: the brush as it is; the brush keeps its
// shape, as the diamonds' 2:1 grid has no turned diamond of the same shape). places: the places, as the corner sets.
std::vector<std::vector<std::pair<int, int>>> Editor::symmetricBrushCornerSets(int px, int py, const Brush& brush, std::vector<SymmetricPlace>* placesOut) const {
    std::vector<std::vector<std::pair<int, int>>> out;
    if (!isomOk_) return out;
    auto places = brushPlaces(px, py, brush);
    for (const SymmetricPlace& p : places) out.push_back(isom_.brushCorners(p.x, p.y, brush));
    if (placesOut) *placesOut = std::move(places);
    return out;
}

std::vector<std::pair<int, int>> Editor::symmetricBrushCorners(int px, int py, const Brush& brush) const {
    std::vector<std::pair<int, int>> out;
    for (const auto& set : symmetricBrushCornerSets(px, py, brush, nullptr)) out.insert(out.end(), set.begin(), set.end());
    return out;
}

// A copy's place exactly where StarEdit's brush has no one nearest middle (a corner for an odd size, a diamond's middle
// for an even one: four are as near; Tile or Map rotation): 1 pixel away from the anchor along the copy's main axis, so
// both sides of the anchor take the one further out, each other's mirror image (it took the one above: feedback).
void Editor::tieAwayFromAnchor(std::vector<SymmetricPlace>& places, const Brush& brush) const {
    // (StarEdit's brush: an odd size needs a diamond's middle, an even one a corner; a brush of one corner needs a corner)
    const bool oneCorner = !brush.starEdit() && std::max(brush.size, brush.height()) < 1;
    if ((!brush.starEdit() && !oneCorner) || places.size() < 2) return;
    const bool odd = brush.starEdit() && int(brush.size) % 2 == 1;
    const auto [cx, cy] = symmetryAnchors().front();
    const int ax = places[0].x, ay = places[0].y;  // (the brush's own place)
    for (size_t i = 1; i < places.size(); ++i) {
        SymmetricPlace& p = places[i];
        if (((p.x % 64) + 64) % 64 || ((p.y % 32) + 32) % 32) continue;
        const bool corner = ((p.x / 64 + p.y / 32) & 1) != 0;
        if (corner != odd) continue;
        // (away from this place's own anchor: an extra anchor's copy goes as its main copy does)
        const double* m = p.m;
        const int ox = int(p.x - std::lround(cx + m[0] * (ax - cx) + m[1] * (ay - cy)));
        const int oy = int(p.y - std::lround(cy + m[2] * (ax - cx) + m[3] * (ay - cy)));
        const int dx = p.x - ox - cx, dy = p.y - oy - cy;
        if (std::abs(dx) * 32 >= std::abs(dy) * 64) {
            if (dx) p.x += dx > 0 ? 1 : -1;
        } else {
            p.y += dy > 0 ? 1 : -1;
        }
    }
}

// The grid point nearest v, the grid measured from the anchor c: cell edges (edge) or cell middles (step apart). A value
// halfway goes away from the anchor, so a point and its mirror image round the same way.
static double snapFromAnchor(double v, double c, int step, bool edge) {
    const double d = v - c, a = std::abs(d), sign = d < 0 ? -1.0 : 1.0;
    if (edge) return c + sign * std::floor(a / step + 0.5) * step;
    return c + sign * (std::floor(a / step) * step + step / 2.0);
}

// The Isometric brush's place and its copies' (each place: the brush's middle there; the brush's own first). StarEdit's
// brush first goes to its own grid point (a diamond or a corner; with turns, only with Stable), so its copies copy it
// exactly. Another brush with Stable turns goes to the nearest point of the 64 x 32 grid (a corner or a diamond's middle,
// halves away from the anchor): the brush and its copies are made round the same kind of point, so each copy is the
// brush's shape (it painted at the pointer and its copies round the corner nearest it: feedback). Precise: the pointer.
// A place where StarEdit's brush has no one nearest point goes out from the anchor (tieAwayFromAnchor).
std::vector<Editor::SymmetricPlace> Editor::brushPlaces(int px, int py, const Brush& brush) const {
    if (brush.starEdit() && (stableTurns_ || turns_ <= 1)) {
        const auto [x, y] = starEditCenter(px, py, int(brush.size));
        px = x * 64, py = y * 32;
    } else if (stableTurns_ && turns_ > 1 && !symmetrySuppressed_) {  // (suppressed: one copy painted on its own, as it is)
        const auto [ax, ay] = symmetryAnchors().front();
        const int ox = px, oy = py;
        px = int(snapFromAnchor(px, ax, 64, true)), py = int(snapFromAnchor(py, ay, 32, true));
        // A brush of one corner (smaller than 1): a corner, never a diamond's middle (four corners as near there: the copies
        // would not pick alike). The corner nearest the pointer; one as near: away from the anchor along the main axis.
        if (std::max(brush.size, brush.height()) < 1 && !(((px / 64 + py / 32) & 1))) {
            const double fx = (ox - px) / 64.0, fy = (oy - py) / 32.0;
            if (std::abs(fx) > std::abs(fy) || (std::abs(fx) == std::abs(fy) && std::abs(px - ax) * 32 >= std::abs(py - ay) * 64))
                px += (fx > 0 || (fx == 0 && px >= ax)) ? 64 : -64;
            else
                py += (fy > 0 || (fy == 0 && py >= ay)) ? 32 : -32;
        }
    }
    auto places = symmetricPlaces(px, py, int(std::max(brush.size, brush.height())) * 64, SymmetryCell::None);
    tieAwayFromAnchor(places, brush);
    return places;
}

// Rotate brush (see editor.h). For each copy: its place (the brush's middle turned and mirrored as the symmetry has it,
// with Isometric or the map's proportions), the copy's shape (the brush turned or mirrored with no stretch: the plain turn
// or mirror nearest the copy's own), its middle snapped to the grid from the anchor. A quarter turn or a mirror reads
// each cell from the brush cell it comes from; another angle keeps the cells that the turned brush covers most, as many
// as the brush has.
std::vector<Editor::TileAt> Editor::symmetryCells(const std::vector<TileAt>& cells, int cw, int ch, int cols, int rows, bool rotate, SymmetryCell,
                                                  std::vector<int>* sources, std::vector<int>* terrains, std::vector<int>* copies) const {
    std::vector<TileAt> out;
    if (sources) sources->clear();
    if (terrains) terrains->clear();
    if (copies) copies->clear();
    if (cells.empty() || (!mirrors_ && turns_ <= 1 && !copyOptions_.opposite)) return out;
    std::map<std::pair<int, int>, int> src;  // (each cell's index in cells)
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (size_t i = 0; i < cells.size(); ++i) {
        const TileAt& c = cells[i];
        src.emplace(std::pair{c.x, c.y}, int(i));
        x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    }
    const double W = double(x1 - x0 + 1) * cw, H = double(y1 - y0 + 1) * ch;
    const bool full = cells.size() == size_t(x1 - x0 + 1) * size_t(y1 - y0 + 1);
    // The point that turns: the middle of the brush (on the grid already: a cell's middle or edge, by its size).
    const int ax = (x0 + x1 + 1) * cw / 2, ay = (y0 + y1 + 1) * ch / 2;
    const int margin = int(std::max(W, H));
    const auto places = symmetricPlaces(ax, ay, margin, SymmetryCell::None);
    const auto [cx, cy] = symmetryAnchors().front();
    const bool precise = !stableTurns_ && symmetryPointer_.has_value();
    std::set<std::pair<int, int>> taken;
    for (const TileAt& c : cells) taken.insert({c.x, c.y});
    auto clean =[](double v) { return std::abs(v) < 1e-9 ? 0.0 : std::abs(v - 1) < 1e-9 ? 1.0 : std::abs(v + 1) < 1e-9 ? -1.0 : v; };
    struct Pick {
        int cover;
        double dist, fromX, fromY;
        int x, y;
    };
    std::vector<Pick> picks;
    for (size_t k = 1; k < places.size(); ++k) {  // (place 0: the cells themselves)
        const SymmetricPlace& p = places[k];
        const int rawTile = cw == 32 && ch == 32 ? p.rawTile : -1;
        // This place's anchor: its offset from the main one (whole cells: the anchors are on the diamonds' grid). The copy
        // is made round the main anchor, then moved by it as it is: each extra anchor repeats the main pattern exactly.
        const double* m = p.m;
        const int moveX = int(p.x - std::lround(cx + m[0] * (ax - cx) + m[1] * (ay - cy))) / cw;
        const int moveY = int(p.y - std::lround(cy + m[2] * (ax - cx) + m[3] * (ay - cy))) / ch;
        auto put = [&](int x, int y, int from) {
            x += moveX, y += moveY;
            if (x < 0 || y < 0 || x >= cols || y >= rows || !taken.insert({x, y}).second) return;
            out.push_back({x, y, rawTile >= 0 ? uint16_t(rawTile) : cells[size_t(from)].value});
            if (sources) sources->push_back(from);
            if (terrains) terrains->push_back(p.terrain);
            if (copies) copies->push_back(int(k));
        };
        // The copy's shape: the plain turn (or mirror) nearest the place's own, which may be stretched 2:1 or to the map.
        double r[4] = {1, 0, 0, 1};
        if (rotate) {
            const double* m = p.m;
            if (m[0] * m[3] - m[1] * m[2] >= 0) {
                const double a = std::atan2(m[2] - m[1], m[0] + m[3]);
                r[0] = clean(std::cos(a)), r[1] = clean(-std::sin(a)), r[2] = clean(std::sin(a)), r[3] = clean(std::cos(a));
            } else {
                const double a = std::atan2(m[1] + m[2], m[0] - m[3]);
                r[0] = clean(std::cos(a)), r[1] = clean(std::sin(a)), r[2] = clean(std::sin(a)), r[3] = clean(-std::cos(a));
            }
        }
        // (r is orthogonal: its inverse is its transpose)
        const double bw = std::abs(r[0]) * W + std::abs(r[1]) * H, bh = std::abs(r[2]) * W + std::abs(r[3]) * H;
        const bool evenX = std::lround(bw / cw) % 2 == 0, evenY = std::lround(bh / ch) % 2 == 0;
        // The copy's middle. Stable: the brush's middle's place, on the grid (it changes only when the brush moves).
        // Precise: the pointer's exact place (scaled as the symmetry turns it), and the brush's middle at its own offset from
        // the pointer, turned with the copy (no stretch). With Tile rotation that is the brush's middle's place (a turn is
        // the same round any point); Isometric and Map stretch the place, so the pointer's spot can move the copy.
        // The exact place of a point (no rounding to whole pixels: a place a third of a pixel past a cell's edge stays past
        // it), round the main anchor (put moves it to this place's anchor).
        auto place = [&](double x, double y) {
            const auto fine = [](double v) { return std::round(v * 1e6) / 1e6; };  // (the turn's last bits: not a side of an edge)
            return std::pair{fine(cx + m[0] * (x - cx) + m[1] * (y - cy)), fine(cy + m[2] * (x - cx) + m[3] * (y - cy))};
        };
        // Stable: the brush's middle (on the grid) turns, then the copy snaps: it changes only when the brush moves.
        // Precise: the pointer turns as it is (the brush as if exactly on it), then the copy snaps: where the pointer is in
        // its cell can move a copy (not at a quarter turn: the grid turns onto itself there).
        auto [qx, qy] = place(ax, ay);
        if (precise) {
            const double px = std::clamp(symmetryPointer_->first, double(x0 * cw), double((x1 + 1) * cw));
            const double py = std::clamp(symmetryPointer_->second, double(y0 * ch), double((y1 + 1) * ch));
            std::tie(qx, qy) = place(px, py);
        }
        qx = snapFromAnchor(qx, cx, cw, evenX), qy = snapFromAnchor(qy, cy, ch, evenY);
        const int tx0 = int(std::floor((qx - bw / 2) / cw)) - 1, tx1 = int(std::floor((qx + bw / 2) / cw)) + 1;
        const int ty0 = int(std::floor((qy - bh / 2) / ch)) - 1, ty1 = int(std::floor((qy + bh / 2) / ch)) + 1;
        auto back = [&](double px, double py) {  // (a point of the copy, in the brush)
            const double dx = px - qx, dy = py - qy;
            return std::pair{ax + r[0] * dx + r[2] * dy, ay + r[1] * dx + r[3] * dy};
        };
        auto cellAt = [&](double bx, double by) {
            const auto it = src.find({int(std::floor(bx / cw)), int(std::floor(by / ch))});
            return it == src.end() ? -1 : it->second;
        };
        const bool quarter = cw == ch && (r[0] == 0 || r[1] == 0);
        if (quarter) {  // each cell reads the brush cell its middle comes from (exact)
            for (int ty = ty0; ty <= ty1; ++ty)
                for (int tx = tx0; tx <= tx1; ++tx) {
                    const auto [bx, by] = back(tx * cw + cw / 2.0, ty * ch + ch / 2.0);
                    if (const int from = cellAt(bx, by); from >= 0) put(tx, ty, from);
                }
            continue;
        }
        // Another angle: each cell's cover (of 64 points), the cells covered most, as many as the brush has. A cell whose
        // four corners are all in the (full) brush is covered; one whose corners are all past one of its edges is not.
        picks.clear();
        for (int ty = ty0; ty <= ty1; ++ty)
            for (int tx = tx0; tx <= tx1; ++tx) {
                int cover = -1;
                if (full) {
                    int in = 0, left = 0, right = 0, top = 0, bottom = 0;
                    for (const auto& [ox, oy] : {std::pair{0, 0}, {cw, 0}, {0, ch}, {cw, ch}}) {
                        const auto [bx, by] = back(tx * cw + ox, ty * ch + oy);
                        const double lx = bx - x0 * cw, ly = by - y0 * ch;
                        in += lx >= 0 && lx <= W && ly >= 0 && ly <= H;
                        left += lx <= 0, right += lx >= W, top += ly <= 0, bottom += ly >= H;
                    }
                    if (in == 4) cover = 64;
                    else if (left == 4 || right == 4 || top == 4 || bottom == 4) cover = 0;
                }
                if (cover < 0) {
                    cover = 0;
                    for (int sy = 0; sy < 8; ++sy)
                        for (int sx = 0; sx < 8; ++sx) {
                            const auto [bx, by] = back(tx * cw + (sx + 0.5) * cw / 8, ty * ch + (sy + 0.5) * ch / 8);
                            cover += cellAt(bx, by) >= 0;
                        }
                }
                if (!cover) continue;
                const double mx = tx * cw + cw / 2.0, my = ty * ch + ch / 2.0;
                picks.push_back({cover, std::hypot(mx - qx, my - qy), std::abs(mx - cx), std::abs(my - cy), tx, ty});
            }
        const size_t n = std::min(picks.size(), cells.size());
        std::nth_element(picks.begin(), picks.begin() + ptrdiff_t(n), picks.end(), [](const Pick& a, const Pick& b) {
            if (a.cover != b.cover) return a.cover > b.cover;
            if (std::abs(a.dist - b.dist) > 1e-6) return a.dist < b.dist;
            if (std::abs(a.fromX - b.fromX) > 1e-6) return a.fromX < b.fromX;
            if (std::abs(a.fromY - b.fromY) > 1e-6) return a.fromY < b.fromY;
            return std::pair{a.y, a.x} < std::pair{b.y, b.x};
        });
        for (size_t i = 0; i < n; ++i) {  // each cell takes the brush cell under its middle (else the nearest one)
            const Pick& c = picks[i];
            const auto [bx, by] = back(c.x * cw + cw / 2.0, c.y * ch + ch / 2.0);
            int from = cellAt(std::clamp(bx, x0 * cw + 0.5, (x1 + 1) * cw - 0.5), std::clamp(by, y0 * ch + 0.5, (y1 + 1) * ch - 0.5));
            if (from < 0) {
                double best = 1e300;
                for (size_t j = 0; j < cells.size(); ++j) {
                    const double d = std::hypot(cells[j].x * cw + cw / 2.0 - bx, cells[j].y * ch + ch / 2.0 - by);
                    if (d < best) best = d, from = int(j);
                }
            }
            put(c.x, c.y, from);
        }
    }
    return out;
}

// --- Terrain tools -------------------------------------------------------------------------------

// Units in `area` (pixels) that are placeable now; a terrain edit there removes the ones it rules out
// (see pruneUnits). Empty when illegal placement is allowed.
// The units whose places are in `area` grown by `grow` pixels (each side), with their indices in `all` (in order). A
// placement check of a unit sees only the units within twice UnitTypes::boxReach and the resource distance of it
// (checkPlacement): the units near the ones checked are all it needs.
struct NearUnits {
    std::vector<Unit> units;
    std::vector<int> index;
    int self(int i) const {  // (a unit's index among them; -1: not one of them)
        const auto it = std::lower_bound(index.begin(), index.end(), i);
        return it != index.end() && *it == i ? int(it - index.begin()) : -1;
    }
};
static NearUnits unitsNear(const std::vector<Unit>& all, const Rect& area, int grow) {
    NearUnits n;
    for (int i = 0; i < int(all.size()); ++i) {
        const Unit& u = all[size_t(i)];
        if (u.x >= area.left - grow && u.x <= area.right + grow && u.y >= area.top - grow && u.y <= area.bottom + grow)
            n.units.push_back(u), n.index.push_back(i);
    }
    return n;
}

std::vector<int> Editor::placeableUnitsIn(const Rect& area) const {
    std::vector<int> out;
    if (allowIllegalUnits_ || units_.empty()) return out;
    // (a unit whose box is in the area has its place within boxReach of it; the units that can block it are within twice
    // boxReach and the resource distance of that: units farther away are not checked)
    const int reach = std::max(types_.boxReach(), 8);  // (8: the box of a unit of no type, unitBox)
    const NearUnits near = unitsNear(units_, area, 3 * reach + 96 + 2);
    PlacementContext ctx = placementContext();
    ctx.units = &near.units;
    for (int i = 0; i < int(units_.size()); ++i)
        if (unitBox(units_[i]).intersects(area) && checkPlacement(ctx, units_[i], near.self(i)).empty()) out.push_back(i);
    return out;
}

void Editor::pruneUnits(const std::vector<int>& wasPlaceable) {
    if (wasPlaceable.empty()) return;
    // (only the units near the ones checked can block them, as in placeableUnitsIn)
    Rect around{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
    for (int i : wasPlaceable) {
        const Unit& u = units_[size_t(i)];
        around = {std::min(around.left, int(u.x)), std::min(around.top, int(u.y)), std::max(around.right, int(u.x)), std::max(around.bottom, int(u.y))};
    }
    const NearUnits near = unitsNear(units_, around, 2 * types_.boxReach() + 96 + 2);
    PlacementContext ctx = placementContext();
    ctx.units = &near.units;
    std::vector<int> gone;
    for (int i : wasPlaceable)
        if (!checkPlacement(ctx, units_[i], near.self(i)).empty()) gone.push_back(i);
    if (gone.empty()) return;
    for (auto it = gone.rbegin(); it != gone.rend(); ++it) units_.erase(units_.begin() + *it);
    selection_.clear();
    fixAddonLinks();  // an add-on whose building went (or the other way): no link
    writeUnits(chk_, units_);
    removedByTerrain_ += int(gone.size());
    commit(false);
}

void Editor::removeDoodads(const std::vector<int>& indices) {
    if (indices.empty()) return;
    TerrainLayer mtxm = readTerrain(chk_, "MTXM"), tile = readTerrain(chk_, "TILE");
    const bool hasTile = chk_.has("TILE");
    std::vector<size_t> fromIsom;  // (tiles with no terrain of their own under the doodad: the ISOM's)
    std::vector<int> order = indices;
    std::sort(order.rbegin(), order.rend());
    for (int i : order) {
        if (i < 0 || i >= int(doodads_.size())) continue;
        const Doodad d = doodads_[size_t(i)];
        if (const DoodadType* t = doodadTypes_.find(d.id)) {
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            // Its tiles give way to the terrain underneath (TILE keeps it). A map whose TILE has the doodad's tiles too
            // (another editor wrote them there) or has no TILE: the ISOM's tiles (feedback: a deleted doodad left its
            // tiles, or null tiles, and other editors showed them).
            for (int r = 0; r < t->height; ++r)
                for (int c = 0; c < t->width; ++c) {
                    const int x = tx + c, y = ty + r;
                    if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
                    const size_t k = size_t(y) * width_ + x;
                    if ((mtxm.tiles[k] >> 4) != t->firstGroup + r || k >= tile.tiles.size()) continue;
                    if (hasTile && (tile.tiles[k] >> 4) != t->firstGroup + r) mtxm.tiles[k] = tile.tiles[k];
                    else fromIsom.push_back(k);
                }
            // Its overlay sprite: same sprite at the same spot.
            if (t->overlaySprite)
                for (size_t s = 0; s < sprites_.size(); ++s)
                    if (t->overlayIs(sprites_[s]) && sprites_[s].x == d.x && sprites_[s].y == d.y) {
                        sprites_.erase(sprites_.begin() + long(s));
                        break;
                    }
        }
        doodads_.erase(doodads_.begin() + i);
    }
    if (!fromIsom.empty() && isomOk_) {  // (on a copy: the map's ISOM and its other tiles stay as they are)
        Chk scratch = chk_;
        IsomGrid grid = isom_;
        for (size_t k : fromIsom) grid.markRectDirty(int(k % size_t(width_)) / 2, int(k / size_t(width_)));
        std::string err;
        if (grid.store(scratch, err)) {
            const TerrainLayer made = readTerrain(scratch, "TILE");
            for (size_t k : fromIsom)
                if (k < made.tiles.size() && made.tiles[k]) {
                    mtxm.tiles[k] = made.tiles[k];
                    if (hasTile) tile.tiles[k] = made.tiles[k];
                }
            if (hasTile) {
                Bytes t;
                for (uint16_t v : tile.tiles) appendU16(t, v);
                chk_.set("TILE", std::move(t));
            }
        }
    }
    Bytes packed;
    for (uint16_t v : mtxm.tiles) appendU16(packed, v);
    chk_.set("MTXM", std::move(packed));
    writeDoodads(chk_, doodads_);
    writeSprites(chk_, sprites_);
}

std::vector<uint8_t> Editor::doodadsIntact() const {
    std::vector<uint8_t> out(doodads_.size(), 0);
    for (size_t i = 0; i < doodads_.size(); ++i) {
        const Doodad& d = doodads_[i];
        const DoodadType* t = doodadTypes_.find(d.id);
        if (!t) continue;
        const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
        bool intact = true;
        for (int r = 0; r < t->height && intact; ++r) {
            const size_t g = size_t(t->firstGroup) + r;
            if (g >= tileset_.groups.size()) break;
            for (int c = 0; c < t->width && intact; ++c) {
                const int x = tx + c, y = ty + r;
                if (!tileset_.groups[g].megatiles[size_t(c)] || x < 0 || y < 0 || x >= width_ || y >= height_) continue;
                intact = (terrain_.tiles[size_t(y) * width_ + x] >> 4) == g;
            }
        }
        // (2: intact, but it does not fit the terrain under it: placed so on purpose, it is kept as before)
        out[i] = intact ? (doodadFits(chk_, *t, tx, ty, true) ? 1 : 2) : 0;
    }
    return out;
}

int Editor::pruneDoodads(const std::vector<uint8_t>& intactBefore, bool keep) {
    const std::vector<uint8_t> now = doodadsIntact();
    std::vector<int> gone, back;
    for (size_t i = 0; i < now.size() && i < intactBefore.size(); ++i)
        if (intactBefore[i] && !now[i]) {
            // A doodad that fitted the terrain under it stays only where the new terrain still fits it (a tree in a
            // painted lake goes).
            bool stays = keep && keepDoodads_;
            if (stays && intactBefore[i] == 1)
                if (const DoodadType* t = doodadTypes_.find(doodads_[i].id))
                    stays = doodadFits(chk_, *t, doodadTileStart(int(doodads_[i].x), t->width),
                                       doodadTileStart(int(doodads_[i].y), t->height), true);
            (stays ? back : gone).push_back(int(i));
        }
    if (gone.empty() && back.empty()) return 0;
    if (!back.empty()) {  // their tiles go back over the new terrain
        TerrainLayer mtxm = readTerrain(chk_, "MTXM");
        for (int i : back) {
            const Doodad& d = doodads_[size_t(i)];
            const DoodadType* t = doodadTypes_.find(d.id);
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            for (int r = 0; r < t->height; ++r) {
                const size_t g = size_t(t->firstGroup) + r;
                if (g >= tileset_.groups.size()) break;
                for (int c = 0; c < t->width; ++c) {
                    const int x = tx + c, y = ty + r;
                    if (!tileset_.groups[g].megatiles[size_t(c)] || x < 0 || y < 0 || x >= width_ || y >= height_) continue;
                    if (const size_t k = size_t(y) * width_ + x; k < mtxm.tiles.size()) mtxm.tiles[k] = uint16_t(g << 4 | c);
                }
            }
        }
        Bytes packed;
        for (uint16_t v : mtxm.tiles) appendU16(packed, v);
        chk_.set("MTXM", std::move(packed));
    }
    removeDoodads(gone);
    doodadsRemovedByTerrain_ += int(gone.size());
    commit(true);
    return int(gone.size());
}

int Editor::doodadAt(int x, int y) const {
    for (int i = int(doodads_.size()) - 1; i >= 0; --i) {
        const Doodad& d = doodads_[size_t(i)];
        const DoodadType* t = doodadTypes_.find(d.id);
        if (!t) continue;
        const auto [tx, ty] = doodadTileOrigin(d, t->width, t->height);
        const int left = tx * 32, top = ty * 32;
        if (x < left || y < top || x >= left + t->width * 32 || y >= top + t->height * 32) continue;
        // Only where the doodad has a tile (big doodads have holes).
        const size_t g = size_t(t->firstGroup) + size_t((y - top) / 32);
        if (g < tileset_.groups.size() && tileset_.groups[g].megatiles[size_t((x - left) / 32)]) return i;
    }
    return -1;
}

bool Editor::placeSprite(uint16_t id, int x, int y, uint8_t owner, uint16_t flags) {
    if (x < 0 || y < 0 || x >= int(width_) * 32 || y >= int(height_) * 32) return false;
    beginEdit();  // one undo step (or part of a stroke: a drag that places many)
    // The sprite and its mirror images and turned copies (as units and doodads: the point itself first).
    for (auto [px, py] : symmetricPoints(x, y))
        if (px >= 0 && py >= 0 && px < int(width_) * 32 && py < int(height_) * 32)
            sprites_.push_back({id, uint16_t(px), uint16_t(py), owner, 0, flags});
    writeSprites(chk_, sprites_);
    sprites_ = readSprites(chk_);
    commit(false);
    return true;
}

std::vector<int> Editor::doodadsOfType(uint16_t id) const {
    std::vector<int> out;
    for (int i = 0; i < int(doodads_.size()); ++i)
        if (doodads_[size_t(i)].id == id) out.push_back(i);
    return out;
}

bool Editor::spriteIsDoodadOverlay(int index) const {
    if (index < 0 || index >= int(sprites_.size())) return false;
    const MapSprite& s = sprites_[size_t(index)];
    for (const Doodad& d : doodads_)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlayIs(s) && d.x == s.x && d.y == s.y) return true;
    return false;
}

std::vector<int> Editor::spritesOfType(int index) const {
    std::vector<int> out;
    if (index < 0 || index >= int(sprites_.size())) return out;
    const MapSprite like = sprites_[size_t(index)];
    for (int i = 0; i < int(sprites_.size()); ++i) {
        const MapSprite& s = sprites_[size_t(i)];
        if (s.id == like.id && (s.flags & SpriteFlag::DrawAsSprite) == (like.flags & SpriteFlag::DrawAsSprite) && !spriteIsDoodadOverlay(i))
            out.push_back(i);
    }
    return out;
}

int Editor::spriteAt(int x, int y, int radius) const {
    int best = -1, bestD = radius * radius + 1;
    for (size_t i = 0; i < sprites_.size(); ++i) {
        const MapSprite& s = sprites_[i];
        // A doodad's overlay goes with its doodad: not a sprite of its own here.
        bool overlay = false;
        for (const Doodad& d : doodads_)
            if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlayIs(s) && d.x == s.x && d.y == s.y) overlay = true;
        if (overlay) continue;
        const int dx = int(s.x) - x, dy = int(s.y) - y, d2 = dx * dx + dy * dy;
        if (d2 < bestD) bestD = d2, best = int(i);
    }
    return best;
}

bool Editor::deleteSprite(int index) {
    if (index < 0 || index >= int(sprites_.size())) return false;
    const Chk before = chk_;
    sprites_.erase(sprites_.begin() + index);
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return true;
}

int Editor::updateSprites(const std::vector<std::pair<int, MapSprite>>& changes) {
    const Chk before = chk_;
    int n = 0;
    for (const auto& [i, v] : changes) {
        if (i < 0 || i >= int(sprites_.size())) continue;
        MapSprite& s = sprites_[size_t(i)];
        MapSprite next = v;
        if (next.x >= width_ * 32 || next.y >= height_ * 32) next.x = s.x, next.y = s.y;  // (off the map: the place stays)
        if (next.id == s.id && next.x == s.x && next.y == s.y && next.owner == s.owner && next.flags == s.flags) continue;
        s = next, ++n;
    }
    if (!n) return 0;
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return n;
}

bool Editor::moveSprite(int index, int x, int y) {
    if (index < 0 || index >= int(sprites_.size()) || x < 0 || y < 0 || x >= int(width_) * 32 || y >= int(height_) * 32) return false;
    const Chk before = chk_;
    sprites_[size_t(index)].x = uint16_t(x), sprites_[size_t(index)].y = uint16_t(y);
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return true;
}

namespace {
// A doodad was just placed where its overlay sprite was removed before: placeDoodad's sprite (the last one) goes again.
void dropPlacedOverlay(Chk& chk) {
    std::vector<MapSprite> sprites = readSprites(chk);
    if (!sprites.empty()) sprites.pop_back();
    writeSprites(chk, sprites);
}
}  // namespace

bool Editor::moveDoodad(int index, int x, int y, bool checkTerrain, std::string* reason) {
    if (index < 0 || index >= int(doodads_.size())) return false;
    const Doodad d = layerDoodads()[size_t(index)];
    const DoodadType* t = doodadTypes_.find(d.id);
    if (!t) return false;
    const Chk before = chk_;
    const std::vector<Doodad> doodadsBefore = doodads_;
    const std::vector<MapSprite> spritesBefore = sprites_;
    removeDoodads({index});
    int tx, ty;
    doodadOrigin(*t, x, y, tx, ty);
    std::string why;
    if (doodadOverlaps(*t, tx, ty)) why = "overlaps another doodad";
    else if (!stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, d.owner, checkTerrain, &why) && why.empty()) why = "does not fit here";
    if (!why.empty()) {  // back as it was
        chk_ = before, doodads_ = doodadsBefore, sprites_ = spritesBefore;
        if (reason) *reason = why;
        return false;
    }
    if (d.noOverlay) dropPlacedOverlay(chk_);
    pushUndo(before);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return true;
}

bool Editor::moveDoodads(const std::vector<int>& indices, int dx, int dy, bool checkTerrain, std::string* reason) {
    return moveDoodadsBy(indices, [dx, dy](const Doodad&) { return std::pair(dx, dy); }, checkTerrain, reason);
}

int Editor::snapDoodads(const std::vector<int>& indices, int gw, int gh, int ox, int oy, bool checkTerrain, std::string* reason) {
    if (gw <= 0 || gh <= 0) return 0;
    // (on the tiles, as doodads are; only when that brings the edge nearer to a line: a grid between the tiles has no place for it)
    auto axis = [](int edge, int g, int o, int size) {
        const int to = int(std::lround(gridCrossing(edge, g, o, size) / 32.0)) * 32;
        return gridDistance(to, g, o) < gridDistance(edge, g, o) ? to - edge : 0;
    };
    auto delta = [&](const Doodad& d) {
        const DoodadType* t = doodadTypes_.find(d.id);
        if (!t) return std::pair(0, 0);
        return std::pair(axis(int(d.x) - t->width * 16, gw, ox, width_ * 32), axis(int(d.y) - t->height * 16, gh, oy, height_ * 32));
    };
    int count = 0;
    for (int i : indices)
        if (i >= 0 && i < int(doodads_.size())) count += delta(doodads_[size_t(i)]) != std::pair(0, 0);
    if (!count || !moveDoodadsBy(indices, delta, checkTerrain, reason)) return 0;
    return count;
}

bool Editor::moveDoodadsBy(const std::vector<int>& indices, const std::function<std::pair<int, int>(const Doodad&)>& delta, bool checkTerrain, std::string* reason) {
    std::vector<int> idx;
    for (int i : indices)
        if (i >= 0 && i < int(doodads_.size())) idx.push_back(i);
    if (idx.empty()) return false;
    std::vector<Doodad> moving;
    const std::vector<Doodad> withFlags = layerDoodads();
    for (int i : idx) moving.push_back(withFlags[size_t(i)]);
    const Chk before = chk_;
    const std::vector<Doodad> doodadsBefore = doodads_;
    const std::vector<MapSprite> spritesBefore = sprites_;
    removeDoodads(idx);
    std::string why;
    for (const Doodad& d : moving) {
        const DoodadType* t = doodadTypes_.find(d.id);
        if (!t) continue;
        const auto [dx, dy] = delta(d);
        int tx, ty;
        doodadOrigin(*t, int(d.x) + dx, int(d.y) + dy, tx, ty);
        if (doodadOverlaps(*t, tx, ty)) why = "overlaps another doodad";
        else if (!stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, d.owner, checkTerrain, &why) && why.empty()) why = "does not fit here";
        if (!why.empty()) break;
        if (d.noOverlay) dropPlacedOverlay(chk_);
        doodads_ = readDoodads(chk_);
    }
    if (!why.empty()) {  // all or none: back as it was
        chk_ = before, doodads_ = doodadsBefore, sprites_ = spritesBefore;
        if (reason) *reason = why;
        return false;
    }
    pushUndo(before);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return true;
}

bool Editor::deleteDoodads(const std::vector<int>& indices) {
    if (indices.empty()) return false;
    beginEdit();
    removeDoodads(indices);
    commit(true);
    return true;
}

int Editor::convertDoodadsToTerrain(const std::vector<int>& indices) {
    std::vector<int> order;
    for (int i : indices)
        if (i >= 0 && i < int(doodads_.size()) && std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
    if (order.empty()) return 0;
    beginEdit();
    TerrainLayer mtxm = readTerrain(chk_, "MTXM"), tile = readTerrain(chk_, "TILE");
    if (!chk_.has("TILE") || tile.tiles.size() != mtxm.tiles.size()) tile = mtxm;  // a map without StarEdit's copy gets one
    std::sort(order.rbegin(), order.rend());
    for (int i : order) {
        const Doodad d = doodads_[size_t(i)];
        if (const DoodadType* t = doodadTypes_.find(d.id)) {
            // Its tiles (the ones that are still the doodad's) go into TILE too: placed tiles, as placeTiles does.
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            for (int r = 0; r < t->height; ++r)
                for (int c = 0; c < t->width; ++c) {
                    const int x = tx + c, y = ty + r;
                    if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
                    const size_t k = size_t(y) * width_ + x;
                    if ((mtxm.tiles[k] >> 4) == t->firstGroup + r) tile.tiles[k] = mtxm.tiles[k];
                }
            // Its overlay sprite stays, as a sprite of its own (a lamp's light, a fire): Sprites can move or delete it
            // later (feedback #53).
        }
        doodads_.erase(doodads_.begin() + i);
    }
    Bytes packed;
    for (uint16_t v : tile.tiles) appendU16(packed, v);
    chk_.set("TILE", std::move(packed));
    writeDoodads(chk_, doodads_);
    writeSprites(chk_, sprites_);
    commit(true);
    return int(order.size());
}

int Editor::placeDoodads(const std::vector<ItemAt>& items, bool checkTerrain, bool nearest) {
    const Chk before = chk_;
    int n = 0;
    for (const ItemAt& it : items) {
        const DoodadType* t = doodadTypes_.find(it.id);
        if (!t) continue;
        int tx, ty;
        doodadOrigin(*t, it.x, it.y, tx, ty);
        if (nearest && (doodadOverlaps(*t, tx, ty) || !doodadFits(chk_, *t, tx, ty, checkTerrain)))
            if (const auto at = nearestDoodadFit(it.id, it.x, it.y, checkTerrain)) doodadOrigin(*t, at->first, at->second, tx, ty);
        if (doodadOverlaps(*t, tx, ty) || !stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, it.owner, checkTerrain)) continue;
        doodads_ = readDoodads(chk_);
        ++n;
    }
    if (!n) return 0;
    pushUndo(before);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return n;
}

int Editor::replaceDoodads(const std::vector<int>& indices, uint16_t id, bool checkTerrain) {
    const DoodadType* nt = doodadTypes_.find(id);
    if (!nt) return 0;
    std::vector<int> idx;
    for (int i : indices)
        if (i >= 0 && i < int(doodads_.size()) && doodads_[size_t(i)].id != id) idx.push_back(i);
    if (idx.empty()) return 0;
    std::vector<Doodad> old;
    const std::vector<Doodad> withFlags = layerDoodads();
    for (int i : idx) old.push_back(withFlags[size_t(i)]);
    const Chk before = chk_;
    removeDoodads(idx);
    int n = 0;
    for (const Doodad& d : old) {
        int tx, ty;
        doodadOrigin(*nt, d.x, d.y, tx, ty);
        if (!doodadOverlaps(*nt, tx, ty) && stardraft::placeDoodad(chk_, *nt, tileset_, tx, ty, d.owner, checkTerrain)) {
            ++n;
        } else if (const DoodadType* ot = doodadTypes_.find(d.id)) {  // the new one does not fit: the old one again
            const int ox = doodadTileStart(int(d.x), ot->width), oy = doodadTileStart(int(d.y), ot->height);
            if (stardraft::placeDoodad(chk_, *ot, tileset_, ox, oy, d.owner, false) && d.noOverlay) dropPlacedOverlay(chk_);
        }
        doodads_ = readDoodads(chk_);
    }
    pushUndo(before);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return n;
}

int Editor::replaceSprites(const std::vector<int>& indices, uint16_t id, int flags) {
    const Chk before = chk_;
    int n = 0;
    for (int i : indices) {
        if (i < 0 || i >= int(sprites_.size())) continue;
        MapSprite& s = sprites_[size_t(i)];
        const uint16_t f = flags < 0 ? s.flags : uint16_t((s.flags & ~SpriteFlag::DrawAsSprite) | (flags & SpriteFlag::DrawAsSprite));
        if (s.id != id || s.flags != f) s.id = id, s.flags = f, ++n;
    }
    if (!n) return 0;
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return n;
}

bool Editor::moveSprites(const std::vector<int>& indices, int dx, int dy) {
    const Chk before = chk_;
    bool any = false;
    for (int i : indices) {
        if (i < 0 || i >= int(sprites_.size())) continue;
        const int x = int(sprites_[size_t(i)].x) + dx, y = int(sprites_[size_t(i)].y) + dy;
        if (x < 0 || y < 0 || x >= int(width_) * 32 || y >= int(height_) * 32) continue;
        sprites_[size_t(i)].x = uint16_t(x), sprites_[size_t(i)].y = uint16_t(y), any = true;
    }
    if (!any) return false;
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return true;
}

int Editor::snapSprites(const std::vector<int>& indices, int gw, int gh, int ox, int oy) {
    if (gw <= 0 || gh <= 0) return 0;
    const Chk before = chk_;
    int count = 0;
    for (int i : indices) {
        if (i < 0 || i >= int(sprites_.size())) continue;
        MapSprite& sp = sprites_[size_t(i)];
        const int x = gridCrossing(sp.x, gw, ox, width_ * 32), y = gridCrossing(sp.y, gh, oy, height_ * 32);
        if (x == sp.x && y == sp.y) continue;
        sp.x = uint16_t(x), sp.y = uint16_t(y), ++count;
    }
    if (!count) return 0;
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return count;
}

bool Editor::deleteSprites(const std::vector<int>& indices) {
    std::vector<int> idx;
    for (int i : indices)
        if (i >= 0 && i < int(sprites_.size())) idx.push_back(i);
    if (idx.empty()) return false;
    std::sort(idx.rbegin(), idx.rend());
    beginEdit();  // (in a stroke: the stroke's own snapshot, one undo step for all of it)
    for (int i : idx) sprites_.erase(sprites_.begin() + i);
    writeSprites(chk_, sprites_);
    sprites_ = readSprites(chk_);
    commit(false);
    return true;
}

std::vector<Editor::ItemAt> Editor::symmetricItems(const std::vector<ItemAt>& items) const {
    std::vector<ItemAt> out, copies;
    for (const ItemAt& it : items) {
        const auto pts = symmetricPoints(it.x, it.y);
        out.push_back(it);
        for (size_t k = 1; k < pts.size(); ++k) {
            ItemAt c = it;
            c.x = pts[k].first, c.y = pts[k].second;
            copies.push_back(c);
        }
    }
    out.insert(out.end(), copies.begin(), copies.end());
    return out;
}

int Editor::placeSprites(const std::vector<ItemAt>& items) {
    const Chk before = chk_;
    int n = 0;
    for (const ItemAt& it : items)
        if (it.x >= 0 && it.y >= 0 && it.x < int(width_) * 32 && it.y < int(height_) * 32)
            sprites_.push_back({it.id, uint16_t(it.x), uint16_t(it.y), it.owner, 0, it.flags}), ++n;
    if (!n) return 0;
    writeSprites(chk_, sprites_);
    pushUndo(before);
    sprites_ = readSprites(chk_);
    commit(false);
    return n;
}

bool Editor::deleteDoodad(int index) {
    if (index < 0 || index >= int(doodads_.size())) return false;
    beginEdit();
    removeDoodads({index});
    commit(true);
    return true;
}

// The diamonds whose four corners `corners` sets, when they are all one terrain and those diamonds hold every corner
// (the terrain core paints diamonds); else empty (a corner alone, as a half-size brush sets: the old engine paints it).
static std::vector<std::pair<int, int>> wholeDiamonds(const IsomGrid& grid, const std::vector<CornerValue>& corners) {
    std::set<std::pair<int, int>> set;
    for (const auto& c : corners) {
        if (c.terrain != corners.front().terrain) return {};
        if (grid.isCorner(c.x, c.y)) set.insert({c.x, c.y});
    }
    auto whole = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < grid.rectCols() && y < grid.rectRows() && set.count({x - 1, y}) && set.count({x + 1, y}) &&
               set.count({x, y - 1}) && set.count({x, y + 1});
    };
    std::set<std::pair<int, int>> diamonds;
    for (auto [x, y] : set) {
        bool held = false;
        for (auto [dx, dy] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}})
            if (whole(dx, dy)) diamonds.insert({dx, dy}), held = true;
        if (!held) return {};
    }
    return {diamonds.begin(), diamonds.end()};
}

bool Editor::applyCore(const std::function<bool()>& paint, const std::function<bool()>& repair, int x0, int y0, int x1, int y1) {
    std::string err;
    if (!core_.load(chk_, tileset_, err)) return repair();
    const std::vector<int> watch = placeableUnitsIn({x0 * 64 - 256, y0 * 32 - 256, x1 * 64 + 256, y1 * 32 + 256});
    const std::vector<uint8_t> intact = doodadsIntact();
    const TerrainLayer before = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    const std::optional<ProtectedBefore> kept = protectedBefore();
    // (The core makes the tiles of each diamond it paints again, also where its terrain does not change: the tiles
    // placed in Rectangle mode there are replaced as StarEdit replaces them, GitHub #143.)
    if (!paint()) return false;
    // A rect that no tile group fits (StarEdit's rule leaves the null tile there; on maps whose ISOM StarEdit would not
    // make): the old engine makes this edit instead, as it keeps every rect tileable. The map is still as it was.
    if (core_.untileable()) return repair();
    core_.store(chk_);
    if (!tileset_.groupTerrains.empty()) sprinkleModTiles(before);
    restoreProtected(kept);
    if (!isom_.load(chk_, err)) isomOk_ = false;  // (the core writes a full ISOM: this does not fail)
    commit(true);
    // The core does not check doodads: a doodad stays, with its tiles, over the new terrain.
    pruneDoodads(intact, true);
    pruneUnits(watch);
    return true;
}

// A mod's tileset with its own tiles (Cosmonarchy's new groups, learned from its maps): where the brush made a border
// rect with a game piece that the mod has pieces for too (Tileset::groupPieces: subtile pairs), the rect gets one of the
// mod's (the game's piece stays only where none of them looks like it). Tiles of one terrain alone stay the game's: the
// mod's maps also put its other grounds and pieces on a terrain (Ash World's mud and a plated floor's edges on its Dirt),
// so the groups they give a terrain (Tileset::groupTerrains) are not its variants. A doodad's tiles stay.
void Editor::sprinkleModTiles(const TerrainLayer& before) {
    // (what the tileset gives, made once per tileset: each stroke calls this; each thread its own: a window paints its
    // examples on a worker thread)
    struct Tables {
        std::tuple<uint16_t, size_t, size_t, size_t, size_t, uint64_t> key{};
        std::vector<std::array<uint16_t, 2>> terrains;
        std::map<uint16_t, std::vector<std::pair<uint16_t, uint16_t>>> pieces;  // the game's left group -> the mod's pieces for its rect
    };
    thread_local Tables tables;
    uint64_t piecesHash = 1469598103934665603ull;  // (the mod terrains' pieces: another set of rules is another table)
    for (const auto& m : tileset_.modTerrains)
        for (const auto& q : m.pieces) piecesHash = (piecesHash ^ (uint64_t(q[0]) << 32 | uint64_t(q[1]) << 16 | q[2])) * 1099511628211ull;
    const auto key = std::make_tuple(uint16_t(era_ & 7), tileset_.groups.size(), tileset_.megatiles.size(), tileset_.modTerrains.size(),
                                     tileset_.groupTerrains.size(), piecesHash);
    if (tables.key != key || tables.terrains.empty()) {
        tables = Tables{key, tileGroupTerrains(tileset_), {}};
        for (const auto& [left, right, game] : tileset_.groupPieces) tables.pieces[game].push_back({left, right});
    }
    const auto& terrains = tables.terrains;
    const auto& pieces = tables.pieces;
    if (pieces.empty()) return;
    TerrainLayer tile = readTerrain(chk_, "TILE"), mtxm = readTerrain(chk_, "MTXM");
    // The doodads' tiles stay as they are (the core writes MTXM too: a mod tile there would take the doodad away).
    std::vector<uint8_t> underDoodad(size_t(width_) * height_, 0);
    for (const Doodad& d : doodads_)
        if (const DoodadType* t = doodadTypes_.find(d.id)) {
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            for (int r = 0; r < t->height; ++r)
                for (int c = 0; c < t->width; ++c)
                    if (tx + c >= 0 && ty + r >= 0 && tx + c < width_ && ty + r < height_) underDoodad[size_t(ty + r) * width_ + tx + c] = 1;
        }
    bool changed = false;
    auto hashAt = [](int x, int y) {
        uint32_t h = uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u;
        h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
        return h;
    };
    // Which of the mod's tiles look like the game's tile they would replace (the maps' data also has tiles placed over
    // another terrain's diamonds): the mean color within 12 (RGB) and the contrast (the brightness's spread) within a quarter.
    // (kept between edits for the tileset: its era and its number of groups; a mod has one tileset of each era)
    thread_local std::map<std::tuple<uint16_t, size_t, uint16_t>, std::array<float, 4>> looks;  // -> mean R, G, B, brightness spread
    auto lookOf = [&](uint16_t value) -> const std::array<float, 4>& {
        auto [it, fresh] = looks.try_emplace({uint16_t(tileset_.era & 7), tileset_.groups.size(), value}, std::array<float, 4>{-1, -1, -1, -1});
        if (!fresh) return it->second;
        const int m = tileset_.megatileFor(value);
        if (m < 0) return it->second;
        double r = 0, g = 0, b = 0, l = 0, l2 = 0;
        int n = 0;
        for (uint32_t e : tileset_.megatiles[size_t(m)]) {
            if ((e >> 1) >= tileset_.minitiles.size()) continue;
            for (uint8_t p : tileset_.minitiles[e >> 1]) {
                const Rgb& c = tileset_.palette[p];
                const double lum = 0.3 * c.r + 0.59 * c.g + 0.11 * c.b;
                r += c.r, g += c.g, b += c.b, l += lum, l2 += lum * lum, ++n;
            }
        }
        if (n) it->second = {float(r / n), float(g / n), float(b / n), float(std::sqrt(std::max(0.0, l2 / n - (l / n) * (l / n))))};
        return it->second;
    };
    // (and buildable as the game's tile is: a group of the mod's maps that is mostly dirt but unbuildable is a structure's
    // edge, not dirt: CV5 2661 and 2311 in Badlands, a gray piece in the dirt)
    auto alike = [&](uint16_t a, uint16_t b) {
        if ((a >> 4) >= tileset_.groups.size() || (b >> 4) >= tileset_.groups.size() ||
            ((tileset_.groups[a >> 4].buildability ^ tileset_.groups[b >> 4].buildability) & Tileset::kUnbuildable))
            return false;
        const auto& x = lookOf(a);
        const auto& y = lookOf(b);
        if (x[0] < 0 || y[0] < 0) return false;
        const float dr = x[0] - y[0], dg = x[1] - y[1], db = x[2] - y[2];
        return dr * dr + dg * dg + db * db < 12.0f * 12.0f && std::abs(x[3] - y[3]) < 0.25f * std::max(x[3], y[3]);
    };
    // The edges of a tile (its outer rows and columns of pixels: left, right, top, bottom): a mod's tile goes in only
    // where its edges are near the game tile's that it replaces, so that it joins the tiles around it as that one does
    // (the game's tiles of a border or cliff join only where their edges match).
    thread_local std::map<std::tuple<uint16_t, size_t, uint16_t>, std::array<std::array<Rgb, 32>, 4>> edgesKept;
    auto edgesOf = [&](uint16_t value) -> const std::array<std::array<Rgb, 32>, 4>* {
        auto [it, fresh] = edgesKept.try_emplace({uint16_t(tileset_.era & 7), tileset_.groups.size(), value});
        const int m = tileset_.megatileFor(value);
        if (m < 0 || size_t(m) >= tileset_.megatiles.size()) return nullptr;
        if (fresh) {
            auto pixel = [&](int px, int py) {
                const uint32_t e = tileset_.megatiles[size_t(m)][size_t(py / 8 * 4 + px / 8)];
                if ((e >> 1) >= tileset_.minitiles.size()) return Rgb{};
                const int mx = (e & 1) ? 7 - px % 8 : px % 8;
                return tileset_.palette[tileset_.minitiles[e >> 1][size_t(py % 8 * 8 + mx)]];
            };
            for (int i = 0; i < 32; ++i)
                it->second[0][size_t(i)] = pixel(0, i), it->second[1][size_t(i)] = pixel(31, i), it->second[2][size_t(i)] = pixel(i, 0),
                it->second[3][size_t(i)] = pixel(i, 31);
        }
        return &it->second;
    };
    // sides: bit 0 left, 1 right, 2 top, 3 bottom. Near: the mean difference of the pixels (R, G and B) within 16.
    auto edgesFit = [&](uint16_t mine, uint16_t game, int sides) {
        const auto* a = edgesOf(mine);
        const auto* b = edgesOf(game);
        if (!a || !b) return false;
        int sum = 0, n = 0;
        for (int s = 0; s < 4; ++s)
            if (sides >> s & 1)
                for (int i = 0; i < 32; ++i) {
                    const Rgb &p = (*a)[size_t(s)][size_t(i)], &q = (*b)[size_t(s)][size_t(i)];
                    sum += std::abs(int(p.r) - q.r) + std::abs(int(p.g) - q.g) + std::abs(int(p.b) - q.b), n += 3;
                }
        return n && sum < 16 * n;
    };
    // The pieces: a rect's two tiles (the left one at an even column) as the brush made them.
    for (int y = 0; y < height_ && !pieces.empty(); ++y)
        for (int x = 0; x + 1 < width_; x += 2) {
            const size_t k = size_t(y) * width_ + x;
            if (k + 1 >= tile.tiles.size() || k + 1 >= mtxm.tiles.size() || underDoodad[k] || underDoodad[k + 1]) continue;
            if (k + 1 < before.tiles.size() && before.tiles[k] == tile.tiles[k] && before.tiles[k + 1] == tile.tiles[k + 1]) continue;
            const uint16_t g = uint16_t(tile.tiles[k] >> 4);
            if (uint16_t(tile.tiles[k + 1] >> 4) != g + 1) continue;
            // (borders only: the mod's pieces for a rect of one terrain alone stand out as blocks in it)
            if (g >= terrains.size() || !terrains[g][1]) continue;
            auto it = pieces.find(g);
            if (it == pieces.end()) continue;
            // The mod's pieces that look like the game's piece there.
            std::vector<std::pair<uint16_t, uint16_t>> fit;
            for (const auto& [left, right] : it->second)
                if (alike(left, tile.tiles[k]) && alike(right, tile.tiles[k + 1]) && edgesFit(left, tile.tiles[k], 0b1101) &&
                    edgesFit(right, tile.tiles[k + 1], 0b1110))
                    fit.push_back({left, right});
            if (fit.empty()) continue;  // (the game's piece: the mod has none that looks like it)
            const auto [left, right] = fit[hashAt(x, y) % uint32_t(fit.size())];
            tile.tiles[k] = mtxm.tiles[k] = left;
            tile.tiles[k + 1] = mtxm.tiles[k + 1] = right;
            changed = true;
        }
    if (!changed) return;
    Bytes t, m;
    for (uint16_t v : tile.tiles) appendU16(t, v);
    for (uint16_t v : mtxm.tiles) appendU16(m, v);
    chk_.set("TILE", std::move(t)), chk_.set("MTXM", std::move(m));
}

void Editor::clearMasks() {
    terrainMask_.clear(), terrainMaskIds_.clear(), tileMask_.clear();
    maskGround_.reset();
}

void Editor::setTerrainMask(std::vector<uint16_t> terrains) {
    terrainMask_ = std::move(terrains);
    terrainMaskIds_ = terrainMask_;
    // (as brushTerrain: a mod terrain's brush can paint the terrains with its set)
    for (uint16_t t : terrainMask_)
        if (const Tileset::ModTerrain* own = tileset_.modTerrain(t); own && !own->pieces.empty())
            for (const Tileset::ModTerrain& m : tileset_.modTerrains)
                if (m.id != t && !m.pieces.empty() && m.pieces[0] == own->pieces[0] && m.fillKey == own->fillKey) terrainMaskIds_.push_back(m.id);
}

bool Editor::terrainMaskAllows(uint16_t terrain) const {
    return terrainMaskIds_.empty() || std::find(terrainMaskIds_.begin(), terrainMaskIds_.end(), terrain) != terrainMaskIds_.end();
}

void Editor::maskCorners(std::vector<CornerValue>& corners) const {
    if (terrainMask_.empty()) return;
    const IsomGrid& ground = maskGround_ ? *maskGround_ : isom_;
    // (the terrain it paints with stays in: without its corners, the edges would leave thin stripes along it)
    const IsomTerrainTable* table = modTable_ ? modTable_.get() : IsomTerrainTable::forEra(era_);
    const int reach = table ? std::min(table->diameter(), int(kProtectMargin)) : 0;
    std::erase_if(corners, [&](const CornerValue& c) {
        const uint16_t t = ground.terrainAt(c.x, c.y);
        if (t != c.terrain && !terrainMaskAllows(t)) return true;
        // (and room for its edge: a terrain the mask keeps, nearer than the borders between the two need, would be a hard seam)
        for (int dy = -2 * reach; dy <= 2 * reach; ++dy)
            for (int dx = -2 * reach; dx <= 2 * reach; ++dx) {
                const int x = c.x + dx, y = c.y + dy;
                if (!isom_.isCorner(x, y)) continue;
                const uint16_t kept = ground.terrainAt(x, y);
                if (kept != c.terrain && !terrainMaskAllows(kept) && table->isTerrain(kept) && table->distance(c.terrain, kept) > (std::abs(dx) + std::abs(dy) + 1) / 2) return true;
            }
        return false;
    });
}

void Editor::holdMasked(const std::vector<CornerValue>& corners) {
    if (terrainMask_.empty() || corners.empty()) return;
    const IsomGrid& ground = maskGround_ ? *maskGround_ : isom_;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    std::set<std::pair<int, int>> listed;
    for (const auto& c : corners) {
        listed.insert({c.x, c.y});
        x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    }
    const uint16_t painted = corners.front().terrain;  // (the edit's own come first: pinProtected)
    std::vector<std::pair<int, int>> hold;
    for (int cy = std::max(-1, y0 - kProtectMargin); cy <= std::min(isom_.rectRows() + 1, y1 + kProtectMargin); ++cy)
        for (int cx = std::max(-1, x0 - kProtectMargin); cx <= std::min(isom_.rectCols() + 1, x1 + kProtectMargin); ++cx) {
            if (!isom_.isCorner(cx, cy) || listed.contains({cx, cy})) continue;
            if (const uint16_t was = ground.terrainAt(cx, cy); was != painted && !terrainMaskAllows(was)) hold.push_back({cx, cy});
        }
    isom_.holdNextApply(std::move(hold));
}

bool Editor::applyTerrain(const std::vector<CornerValue>& asked, bool overPlaced) {
    if (!isomOk_ || asked.empty()) return false;
    // Protected tiles near the edit: their rects' corners stay as they are (the old engine locks them, and the repair
    // fits the terrain around them); the edit's corners on them go.
    std::vector<CornerValue> corners = asked;
    maskCorners(corners);
    if (corners.empty()) return false;
    noteCorners(corners);
    if (const int kept = pinProtected(corners, kProtectMargin); kept >= 0) {
        if (!kept) return false;
        int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
        for (size_t i = 0; i < size_t(kept); ++i)
            x0 = std::min(x0, corners[i].x), y0 = std::min(y0, corners[i].y), x1 = std::max(x1, corners[i].x), y1 = std::max(y1, corners[i].y);
        return applyOld(corners, x0, y0, x1, y1, overPlaced, size_t(kept));
    }
    // The repair around an edit stays within a few tiles of it.
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (const auto& c : corners) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    // Whole diamonds of one terrain: the terrain core paints them as StarEdit's brush would.
    // The core makes the tiles of each diamond it paints again: other edits than the brush's (fill, replace) give it only
    // the diamonds whose terrain changes, so that the tiles placed in Rectangle mode stay where the terrain stays.
    // (the core paints one terrain: an edit of several, as a Remix fill's, goes to the engine)
    const bool oneTerrain = std::all_of(corners.begin(), corners.end(), [&](const CornerValue& c) { return c.terrain == corners.front().terrain; });
    if (useCore() && terrainMask_.empty() && oneTerrain) {
        auto diamonds = wholeDiamonds(isom_, corners);
        const uint16_t terrain = corners.front().terrain;
        if (!overPlaced)
            std::erase_if(diamonds, [&](const std::pair<int, int>& d) {
                auto [x, y] = d;
                return isom_.terrainAt(x - 1, y) == terrain && isom_.terrainAt(x + 1, y) == terrain && isom_.terrainAt(x, y - 1) == terrain &&
                       isom_.terrainAt(x, y + 1) == terrain;
            });
        if (!diamonds.empty())
            return applyCore([&] { return core_.paintDiamonds(diamonds, terrain); },
                             [&] { return applyOld(corners, x0, y0, x1, y1, overPlaced); }, x0, y0, x1, y1);
    }
    return applyOld(corners, x0, y0, x1, y1, overPlaced);
}

bool Editor::applyOld(const std::vector<CornerValue>& corners, int x0, int y0, int x1, int y1, bool overPlaced, size_t own) {
    const std::vector<int> watch = placeableUnitsIn({x0 * 64 - 256, y0 * 32 - 256, x1 * 64 + 256, y1 * 32 + 256});
    const std::vector<uint8_t> intact = doodadsIntact();
    const TerrainLayer before = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    const std::optional<ProtectedBefore> kept = protectedBefore();
    holdMasked(corners);  // (the mask: the repair changes only what it lets change)
    if (!isom_.apply(corners)) return false;
    if (overPlaced)  // (the edit's own corners: not the protected ones it keeps)
        markPlacedTilesDirty(own < corners.size() ? std::vector<CornerValue>(corners.begin(), corners.begin() + long(own)) : corners);
    std::string err;
    isom_.store(chk_, err);
    if (!tileset_.groupTerrains.empty()) sprinkleModTiles(before);
    restoreProtected(kept);
    commit(true);
    pruneDoodads(intact, true);
    pruneUnits(watch);
    return true;
}

std::vector<uint8_t> Editor::tilesNotFromIsom() const {
    std::vector<uint8_t> out(size_t(width_) * height_, 1);
    if (!isomOk_) return out;
    const TerrainLayer tile = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    for (int ty = 0; ty < int(height_); ++ty)
        for (int tx = 0; tx < int(width_); ++tx)
            if (size_t(ty) * width_ + tx < tile.tiles.size()) out[size_t(ty) * width_ + tx] = !isom_.tileFromIsom(chk_, tile, tx, ty);
    return out;
}

int Editor::remakeTilesFromIsom(const std::vector<std::pair<int, int>>& tiles) {
    if (!isomOk_ || tiles.empty()) return 0;
    // (the ISOM corners of the tiles' rects, as they are: the edit changes no corner; its rects whose tiles are not the
    // ISOM's are made again)
    std::set<std::pair<int, int>> points;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (const auto& [tx, ty] : tiles) {
        if (tx < 0 || ty < 0 || tx >= int(width_) || ty >= int(height_)) continue;
        const int rx = tx / 2;
        for (const auto& [cx, cy] : {std::pair{rx, ty}, {rx + 1, ty}, {rx, ty + 1}, {rx + 1, ty + 1}})
            if ((cx + cy) & 1) points.insert({cx, cy}), x0 = std::min(x0, cx), y0 = std::min(y0, cy), x1 = std::max(x1, cx), y1 = std::max(y1, cy);
    }
    std::vector<CornerValue> corners;
    for (const auto& [cx, cy] : points)
        if (const uint16_t t = isom_.terrainAt(cx, cy)) corners.push_back({cx, cy, t});
    if (corners.empty()) return 0;
    const std::vector<uint16_t> before = readTerrain(chk_, "MTXM").tiles;
    if (!applyOld(corners, x0, y0, x1, y1, true)) return 0;
    const std::vector<uint16_t> after = readTerrain(chk_, "MTXM").tiles;
    int changed = 0;
    for (size_t i = 0; i < before.size() && i < after.size(); ++i) changed += before[i] != after[i];
    return changed;
}

void Editor::markPlacedTilesDirty(const std::vector<CornerValue>& corners) {
    const TerrainLayer tiles = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    std::set<std::pair<int, int>> rects;
    for (const auto& c : corners)  // a corner gives the ISOM of the four rects around it
        for (int ry = c.y - 1; ry <= c.y; ++ry)
            for (int rx = c.x - 1; rx <= c.x; ++rx)
                if (rx >= 0 && ry >= 0 && rx * 2 < int(width_) && ry < int(height_)) rects.insert({rx, ry});
    for (auto [rx, ry] : rects)
        for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_) && !rectProtected(rx, ry); ++tx)
            if (!isom_.tileFromIsom(chk_, tiles, tx, ry)) {
                isom_.markRectDirty(rx, ry);
                break;
            }
}

uint16_t Editor::terrainAt(int px, int py) const {
    if (!isomOk_) return 0;  // (an ISOM that did not load has no corners)
    int x, y;
    isom_.cornerAtPixel(px, py, x, y);
    return isom_.terrainAt(x, y);
}

uint16_t Editor::paletteTerrainAt(int px, int py) const {
    const uint16_t t = terrainAt(px, py);
    if (tileset_.modTerrains.empty() || px < 0 || py < 0 || px >= width_ * 32 || py >= height_ * 32) return t;
    // The TILE value of the one tile (as readTerrain reads it: 0 past the section's end); the whole layer only for the
    // ISOM's tile below.
    const size_t k = size_t(py / 32) * width_ + size_t(px / 32);
    uint16_t dw = 0, dh = 0;
    readDimensions(chk_, dw, dh);
    if (k >= size_t(dw) * size_t(dh)) return t;
    uint16_t value = 0;
    for (const auto& s : chk_.sections)
        if (s.name == "TILE" && s.data.size() >= 2 * k + 2) value = uint16_t(s.data[2 * k] | s.data[2 * k + 1] << 8);
    // The ISOM: a mod terrain at the nearest corner, else at a corner of the tile's rect (on an edge the nearest corner may
    // be the ground); among those, one whose pieces the tile is (mod terrains may share tiles: the game's asphalt is the
    // fill of several). No ISOM of a mod terrain there: the first whose pieces the tile is (placed in Rectangle mode).
    if (tileset_.modTerrain(t)) return t;
    const int rx = px / 64, ry = py / 32;
    std::vector<uint16_t> near;
    for (int y = ry; y <= ry + 1; ++y)
        for (int x = rx; x <= rx + 1; ++x)
            for (int dx = -1; dx <= 1; dx += 2) {  // (the corners of the rect's two diamonds)
                const int cx = ((x + y) & 1) ? x : x + dx;
                if (const uint16_t c = isom_.terrainAt(cx, y); tileset_.modTerrain(c)) near.push_back(c);
            }
    auto isPiece = [&](const Tileset::ModTerrain& m) {
        for (const auto& p : m.pieces)
            if (p[1] == value || p[2] == value) return true;
        return false;
    };
    for (uint16_t c : near)
        if (isPiece(*tileset_.modTerrain(c))) return c;
    // (a tile the ISOM's own terrain gives there, as the game's asphalt in plain Asphalt: that terrain, not a mod terrain
    // whose fill it is too)
    if (isom_.tileFromIsom(chk_, readTerrain(chk_, "TILE"), px / 32, py / 32)) return t;
    if (value < 2) return t;  // (the null tile, black: a mod terrain's fill (Chasm) only where its corners say so)
    for (const Tileset::ModTerrain& m : tileset_.modTerrains)
        if (isPiece(m)) return m.id;
    return t;
}

bool Editor::terrainCoreOn() {
    static const bool on = [] {
        const char* v = std::getenv("STARDRAFT_TERRAIN_CORE");
        return !(v && std::string(v) == "0");
    }();
    return on;
}

bool Editor::applyCoreBrush(int px, int py, uint16_t terrain, int extent) {
    // Each symmetric point's block of diamonds (starEditBrushAt).
    std::vector<std::vector<std::pair<int, int>>> blocks;
    for (auto [x, y] : terrainSymmetricPoints(px, py, Brush{Brush::Diamond, float(extent)})) {
        auto block = starEditBrushAt(x, y, extent);
        if (block.empty()) return false;
        if (std::find(blocks.begin(), blocks.end(), block) == blocks.end()) blocks.push_back(std::move(block));
    }
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (const auto& b : blocks)
        for (auto [dx, dy] : b) x0 = std::min(x0, dx), y0 = std::min(y0, dy), x1 = std::max(x1, dx), y1 = std::max(y1, dy);
    const int reach = 1;  // (in grid steps: the diamonds around the blocks)
    return applyCore(
        [&] {
            bool painted = false;
            for (const auto& b : blocks) painted = core_.paintDiamonds(b, terrain) || painted;
            return painted;
        },
        [&] {  // (the old engine: the same diamonds' corners; the brush's tiles replace the placed tiles, GitHub #143)
            std::vector<CornerValue> corners;
            for (auto [x, y] : terrainSymmetricPoints(px, py, Brush{Brush::Diamond, float(extent)}))
                for (auto [cx, cy] : isom_.brushCorners(x, y, Brush{Brush::Diamond, float(extent)})) corners.push_back({cx, cy, terrain});
            return applyOld(corners, x0 - reach, y0 - reach, x1 + reach, y1 + reach, true);
        },
        x0 - reach, y0 - reach, x1 + reach, y1 + reach);
}

bool Editor::paintBrush(int px, int py, uint16_t terrain, const Brush& brush, bool useCopyTerrain) {
    if (!useCopyTerrain) {
        struct Restore { CopyOptions& target; CopyOptions saved; ~Restore() { target = std::move(saved); } } restore{copyOptions_, copyOptions_};
        copyOptions_.terrain = copyOptions_.rawTile = -1;
        for (auto& c : copyOptions_.choices) c.terrain = c.rawTile = -1;
        return paintBrush(px, py, terrain, brush);
    }
    if (!isomOk_) return false;
    if (!symmetrySuppressed_ && (copyOptions_.terrain >= 0 || std::any_of(copyOptions_.choices.begin(), copyOptions_.choices.end(),
                                                                          [](const CopyChoice& c) { return c.terrain >= 0; }))) {
        const bool ownStroke = !inStroke_;
        if (ownStroke) beginTerrainStroke();
        auto places = brushPlaces(px, py, brush);
        if (!places.empty()) px = places[0].x, py = places[0].y;  // (the brush's own place: Stable's grid point)
        struct Suppress {
            bool& flag;
            Suppress(bool& f) : flag(f) { flag = true; }
            ~Suppress() { flag = false; }
        } suppress(symmetrySuppressed_);
        bool changed = false, overlap = false;
        for (size_t i = 0; i < places.size(); ++i) {
            const auto& p = places[i];
            auto at = std::pair{p.x, p.y};
            if (i && std::abs(p.x - px) < (brush.size + 2) * 128 && std::abs(p.y - py) < (brush.height() + 2) * 64) overlap = true;
            changed = paintBrush(at.first, at.second, uint16_t(p.terrain < 0 ? terrain : p.terrain), brush) || changed;
        }
        if (overlap && !places.empty()) changed = paintBrush(px, py, terrain, brush) || changed;
        if (ownStroke) endTerrainStroke();
        return changed;
    }
    bool own = !inStroke_;
    if (own) beginTerrainStroke();
    terrain = brushTerrain(px, py, terrain);
    bool ok;
    // The brush's tiles replace the tiles placed in Rectangle mode where it paints (GitHub #143): overPlaced.
    // StarEdit's own brush (a diamond of whole diamonds, as wide as high): the terrain core paints it as StarEdit does.
    // Near protected tiles: the corner path, which keeps them (applyTerrain).
    std::vector<CornerValue> corners;
    for (auto [cx, cy] : symmetricBrushCorners(px, py, brush)) corners.push_back({cx, cy, terrain});
    bool nearProtected = false;
    if (protectedCount_ && !corners.empty()) {
        int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
        for (const auto& c : corners) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
        nearProtected = protectedNear(x0, y0, x1, y1, kProtectMargin);
    }
    const bool coreBrush = useCore() && brush.starEdit() && !nearProtected && terrainMask_.empty();
    if (coreBrush) noteCorners(corners);
    if (coreBrush) ok = applyCoreBrush(px, py, terrain, int(brush.size));
    else ok = applyTerrain(corners, true);
    if (own) endTerrainStroke();
    return ok;
}

bool Editor::brushAllTerrain(int px, int py, const Brush& brush, uint16_t terrain) const {
    if (!isomOk_) return false;
    std::vector<SymmetricPlace> places;
    const auto sets = symmetricBrushCornerSets(px, py, brush, &places);
    for (size_t i = 0; i < sets.size() && i < places.size(); ++i)
        for (auto [cx, cy] : sets[i])
            if (isom_.isCorner(cx, cy) && !sameBrushTerrain(isom_.terrainAt(cx, cy), uint16_t(places[i].terrain < 0 ? terrain : places[i].terrain)))
                return false;
    return true;
}

bool Editor::sameBrushTerrain(uint16_t a, uint16_t b) const {
    if (a == b) return true;
    const Tileset::ModTerrain *x = tileset_.modTerrain(a), *y = tileset_.modTerrain(b);
    return x && y && !x->pieces.empty() && !y->pieces.empty() && x->pieces[0] == y->pieces[0] && x->fillKey == y->fillKey;
}

int Editor::rerollTerrain(int px, int py, const Brush& brush, uint32_t seed) {
    TerrainLayer tile = readTerrain(chk_, "TILE"), mtxm = readTerrain(chk_, "MTXM");
    if (tile.tiles.empty()) return 0;
    const int w = tile.width, h = tile.height;
    auto group = [&](int tx, int ty) -> const TileGroup* {
        if (tx < 0 || ty < 0 || tx >= w || ty >= h) return nullptr;
        return tileset_.groupFor(tile.tiles[size_t(ty) * w + tx]);
    };
    // A terrain group: below 1024 in the game's tilesets (doodads after); a mod's terrains have groups after 1024 too
    // (Temple (Ruins)), so there the ISOM's own tile counts (tileFromIsom, below), not the group's number (GitHub #234).
    const bool mod = !tileset_.groupTerrains.empty();
    auto terrainGroup = [&](uint16_t v) {  // (SC:R's newer doodads are before 1024: type 1)
        const TileGroup* g = tileset_.groupFor(v);
        return mod || ((v >> 4) < 1024 && !(g && g->type == 1));
    };
    // CV5 field 8 (extra[1]) is a tile's top stack connection, field 10 (extra[3]) its bottom one.
    auto stacked = [&](int tx, int ty) {  // does (tx, ty) sit in a stack under (tx, ty - 1)?
        const TileGroup *up = group(tx, ty - 1), *me = group(tx, ty);
        return up && me && terrainGroup(tile.tiles[size_t(ty - 1) * w + tx]) && up->extra[3] && me->extra[1];
    };
    auto hasSub = [&](int tx, int ty, int sub) {
        const TileGroup* g = group(tx, ty);
        return g && (sub == 0 || g->megatiles[size_t(sub)] != 0);
    };
    // Rects under the brush (a corner touches the rects around it).
    std::set<std::pair<int, int>> rects;
    for (auto [cx, cy] : symmetricBrushCorners(px, py, brush))
            for (int ry = cy - 1; ry <= cy; ++ry)
                for (int rx = cx - 1; rx <= cx; ++rx)
                    if (rx >= 0 && ry >= 0 && rx * 2 < w && ry < h) rects.insert({rx, ry});
    std::mt19937 rng(seed);
    std::set<std::pair<int, int>> done;  // stack tops already re-rolled
    int changed = 0;
    std::vector<std::pair<int, int>> modRects;  // (a mod terrain's rects: its pieces placed again, below)
    for (auto [rx, ry] : rects) {
        // A mod terrain's rect: its variants are the pieces of its set (a pair of tiles each; a group can have the halves
        // of two rects), and the rows of a wall keep one: the pieces as the brush places them, from another seed.
        if (mod && rx * 2 + 1 < w && isom_.modRect(rx, ry, tile.tiles[size_t(ry) * w + rx * 2], tile.tiles[size_t(ry) * w + rx * 2 + 1])) {
            modRects.push_back({rx, ry});
            continue;
        }
        // Climb to the top of a cliff stack: its variant is what the pieces below repeat.
        int top = ry;
        while (top > 0 && stacked(rx * 2, top)) --top;
        if (!done.insert({rx, top}).second) continue;
        const TileGroup* g = group(rx * 2, top);
        if (rectProtected(rx, top)) continue;  // (a protected stack top: the stack keeps its variant)
        // Doodads keep their tiles: a doodad's tile is in MTXM (TILE has the terrain under it).
        const size_t at = size_t(top) * w + rx * 2;
        if (!g || !terrainGroup(tile.tiles[at]) || !terrainGroup(mtxm.tiles[at]) || (mod && mtxm.tiles[at] != tile.tiles[at])) continue;
        if (!isom_.tileFromIsom(chk_, tile, rx * 2, top)) continue;                       // and placed tiles theirs
        // (the new variant as the brush picks one (IsomTerrain's getRandomSubtile, as StarEdit): a common one (before the
        // group's first empty megatile) most of the time, a rare one (after it) as detailedTileRoll picks; not the one there now. Each
        // pass over the same ground draws again: an even pick of all of them filled the ground with the rare ones)
        int common = 0, rare = 0;
        while (common < 16 && g->megatiles[size_t(common)]) ++common;
        while (common + rare + 1 < 16 && g->megatiles[size_t(common + rare + 1)]) ++rare;
        const bool pickRare = rare > 0 && detailedTileRoll(uint32_t(rng()));
        const int from = pickRare ? common + 1 : 0, to = pickRare ? common + 1 + rare : common;
        std::vector<int> subs;
        const int cur = tile.tiles[size_t(top) * w + rx * 2] & 15;
        for (int s = from; s < to; ++s)
            if (hasSub(rx * 2, top, s) && hasSub(rx * 2 + 1, top, s) && s != cur) subs.push_back(s);
        if (subs.empty()) continue;
        const int sub = subs[rng() % subs.size()];
        // Both tiles of the rect, then down the stack while pieces stack and have the variant.
        for (int ty = top; ty < h; ++ty) {
            if (ty > top && !(stacked(rx * 2, ty) && hasSub(rx * 2, ty, sub))) break;
            for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < w; ++tx) {
                if (ty > top && !stacked(tx, ty)) continue;
                if (!hasSub(tx, ty, sub)) continue;
                if ((tx != rx * 2 || ty != top) && !isom_.tileFromIsom(chk_, tile, tx, ty)) continue;  // placed tiles stay
                size_t i = size_t(ty) * w + tx;
                if (!terrainGroup(mtxm.tiles[i]) || (mod && mtxm.tiles[i] != tile.tiles[i])) continue;  // under a doodad: the doodad's tile stays
                if (tileProtected(tx, ty)) continue;
                uint16_t v = uint16_t((tile.tiles[i] & 0xFFF0) | sub);
                if (tile.tiles[i] != v) tile.tiles[i] = mtxm.tiles[i] = v, ++changed;
            }
        }
    }
    auto pack = [](const TerrainLayer& t) {
        Bytes out;
        for (uint16_t v : t.tiles) appendU16(out, v);
        return out;
    };
    if (!modRects.empty()) {  // (on a copy of the tiles: no undo step when nothing changes)
        Chk part;
        for (SectionName n : {SectionName("DIM "), SectionName("ERA ")})
            if (const Section* sec = chk_.find(n)) part.set(n, sec->data);
        part.set("TILE", pack(tile)), part.set("MTXM", pack(mtxm));
        isom_.rerollPieces(part, modRects, uint32_t(rng()));
        const TerrainLayer nt = readTerrain(part, "TILE"), nm = readTerrain(part, "MTXM");
        // (a protected tile or one under a doodad stays, and so does its rect column: the rows of a block keep one variant)
        const size_t n = std::min({tile.tiles.size(), nt.tiles.size(), nm.tiles.size()});
        std::set<int> kept;
        for (size_t i = 0; i < n; ++i)
            if ((nt.tiles[i] != tile.tiles[i] || nm.tiles[i] != mtxm.tiles[i]) &&
                (tileProtected(int(i % size_t(w)), int(i / size_t(w))) || mtxm.tiles[i] != tile.tiles[i]))
                kept.insert(int(i % size_t(w)) / 2);
        for (size_t i = 0; i < n; ++i) {
            if (nt.tiles[i] == tile.tiles[i] && nm.tiles[i] == mtxm.tiles[i]) continue;
            if (kept.count(int(i % size_t(w)) / 2)) continue;
            tile.tiles[i] = nt.tiles[i], mtxm.tiles[i] = nm.tiles[i], ++changed;
        }
    }
    if (!changed) return 0;  // no undo step
    beginEdit();             // in a stroke (a brush drag): the stroke's one step
    chk_.set("TILE", pack(tile));
    chk_.set("MTXM", pack(mtxm));
    commit(true);
    return changed;
}

// --- Tiles (rectangular terrain) -----------------------------------------------------------------

const std::vector<Editor::TileGroupEntry>& Editor::tileGroups() const {
    if (tileGroupsEra_ == int(era_) && !tileGroups_.empty()) return tileGroups_;
    tileGroups_.clear();
    tileGroupsEra_ = era_;
    const auto terrains = tileGroupTerrains(tileset_);
    // The doodad (and its row) that uses each group.
    std::vector<std::pair<int, int>> doodadOf(tileset_.groups.size(), {-1, 0});
    for (const auto& d : doodadTypes_.all())
        for (int r = 0; r < d.height; ++r)
            if (size_t(d.firstGroup) + r < doodadOf.size() && doodadOf[size_t(d.firstGroup) + r].first < 0)
                doodadOf[size_t(d.firstGroup) + r] = {d.id, r};
    for (size_t g = 0; g < tileset_.groups.size() && g < 4096; ++g) {
        TileGroupEntry e;
        e.group = uint16_t(g);
        for (int s = 0; s < 16; ++s) {
            const uint16_t m = tileset_.groups[g].megatiles[size_t(s)];
            if (m && m < tileset_.megatiles.size()) e.subtiles |= uint16_t(1u << s);
        }
        if (!e.subtiles) continue;  // an empty group: nothing to place
        e.terrains = terrains[g];
        e.doodad = doodadOf[g].first, e.doodadRow = doodadOf[g].second;
        tileGroups_.push_back(e);
    }
    return tileGroups_;
}

int Editor::placeTiles(int tx0, int ty0, int tx1, int ty1, uint16_t value) {
    if (tx0 > tx1) std::swap(tx0, tx1);
    if (ty0 > ty1) std::swap(ty0, ty1);
    std::vector<std::pair<int, int>> cells;
    for (int y = std::max(ty0, 0); y <= std::min(ty1, int(height_) - 1); ++y)
        for (int x = std::max(tx0, 0); x <= std::min(tx1, int(width_) - 1); ++x) cells.push_back({x, y});
    return placeTileCells(cells, value);
}

int Editor::placeTileCells(const std::vector<std::pair<int, int>>& cells, uint16_t value) {
    std::vector<TileAt> v;
    v.reserve(cells.size());
    for (auto [x, y] : cells) v.push_back({x, y, value});
    return placeTileValues(v);
}

int Editor::placeTileValues(const std::vector<TileAt>& cells, bool modTiles, bool keepDoodads) {
    if (!open_) return 0;
    TerrainLayer mtxm = readTerrain(chk_, "MTXM"), tile = readTerrain(chk_, "TILE");
    if (!chk_.has("TILE")) tile = mtxm;  // a map without StarEdit's copy gets one
    const TerrainLayer before = tile;
    std::vector<std::pair<size_t, uint16_t>> todo;
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (const TileAt& c : cells) {
        if (c.x < 0 || c.y < 0 || c.x >= int(width_) || c.y >= int(height_)) continue;
        if (!tileset_.groupFor(c.value) || tileset_.megatileFor(c.value) < 0) continue;
        if (tileProtected(c.x, c.y)) continue;
        const size_t i = size_t(c.y) * width_ + c.x;
        if (mtxm.tiles[i] == c.value && tile.tiles[i] == c.value) continue;
        todo.push_back({i, c.value});
        x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    }
    if (todo.empty()) return 0;
    beginEdit();
    const std::vector<int> watch = placeableUnitsIn({x0 * 32 - 64, y0 * 32 - 64, (x1 + 1) * 32 + 64, (y1 + 1) * 32 + 64});
    const std::vector<uint8_t> intact = doodadsIntact();
    std::vector<uint8_t> seen(mtxm.tiles.size(), 0);
    int changed = 0;
    for (auto [i, v] : todo) {
        mtxm.tiles[i] = tile.tiles[i] = v;
        if (!seen[i]) seen[i] = 1, ++changed;
    }
    auto pack = [](const TerrainLayer& t) {
        Bytes out;
        out.reserve(t.tiles.size() * 2);
        for (uint16_t v : t.tiles) appendU16(out, v);
        return out;
    };
    // Both sections, so StarEdit (which reads TILE) and the game (MTXM) show the same; the ISOM stays as it is.
    chk_.set("MTXM", pack(mtxm));
    chk_.set("TILE", pack(tile));
    if (modTiles && !tileset_.groupTerrains.empty()) sprinkleModTiles(before);
    commit(true);
    pruneDoodads(intact, keepDoodads);
    pruneUnits(watch);
    return changed;
}

bool Editor::copyTiles(int tx0, int ty0, int tx1, int ty1, SelectShape shape) {
    if (!open_) return false;
    if (tx0 > tx1) std::swap(tx0, tx1);
    if (ty0 > ty1) std::swap(ty0, ty1);
    tx0 = std::max(tx0, 0), ty0 = std::max(ty0, 0), tx1 = std::min(tx1, int(width_) - 1), ty1 = std::min(ty1, int(height_) - 1);
    if (tx0 > tx1 || ty0 > ty1) return false;
    const TerrainLayer mtxm = readTerrain(chk_, "MTXM");
    tileClip_.width = tx1 - tx0 + 1, tileClip_.height = ty1 - ty0 + 1;
    tileClip_.values.clear();
    const Rect box{tx0 * 32, ty0 * 32, (tx1 + 1) * 32, (ty1 + 1) * 32};
    for (int y = ty0; y <= ty1; ++y)
        for (int x = tx0; x <= tx1; ++x)  // a tile outside the shape: 0xFFFF, not pasted
            tileClip_.values.push_back(inSelectShape(box, shape, x * 32 + 16, y * 32 + 16) ? mtxm.tiles[size_t(y) * width_ + x] : uint16_t(0xFFFF));
    return true;
}

int Editor::pasteTiles(int tx, int ty) {
    std::vector<TileAt> cells;
    cells.reserve(tileClip_.values.size());
    for (int y = 0; y < tileClip_.height; ++y)
        for (int x = 0; x < tileClip_.width; ++x)
            if (const uint16_t v = tileClip_.values[size_t(y) * tileClip_.width + x]; v != 0xFFFF) cells.push_back({tx + x, ty + y, v});
    return placeTileValues(cells);
}

void Editor::sprayTerrain(int px, int py, uint16_t terrain, const Brush& brush, int dabs, uint32_t seed) {
    if (!isomOk_) return;
    bool own = !inStroke_;
    if (own) beginTerrainStroke();
    terrain = brushTerrain(px, py, terrain);
    std::mt19937 rng(seed);
    const double w = std::max(0.5, double(brush.size)) * 64, h = std::max(0.5, double(brush.height())) * 32;
    std::uniform_real_distribution<double> unit(-1, 1);
    std::vector<std::pair<int, int>> offsets;  // (each dab from the brush's middle)
    for (int i = 0; i < dabs; ++i) {
        // Random point inside the brush shape, then a single-corner dab there.
        double dx, dy;
        do dx = unit(rng), dy = unit(rng);
        while (brush.shape == Brush::Diamond ? std::abs(dx) + std::abs(dy) > 1 : brush.shape == Brush::Circle && dx * dx + dy * dy > 1);
        offsets.push_back({int(dx * w), int(dy * h)});
    }
    // The dabs round the brush's middle and round each copy's (moved, not turned: the Isometric brush keeps its shape).
    // Every source dab first, including overlaps between different dabs.
    const auto places = brushPlaces(px, py, brush);
    std::set<std::pair<int, int>> taken;
    std::vector<CornerValue> corners;
    for (size_t i = 0; i < places.size(); ++i) {
        const auto& p = places[i];
        const uint16_t t = i == 0 || p.terrain < 0 ? terrain : brushTerrain(p.x, p.y, uint16_t(p.terrain));
        for (auto [ox, oy] : offsets)
            for (auto [cx, cy] : isom_.brushCorners(p.x + ox, p.y + oy, Brush{Brush::Diamond, 0.5f}))
                if (taken.insert({cx, cy}).second) corners.push_back({cx, cy, t});
    }
    applyTerrain(corners);
    if (own) endTerrainStroke();
}

void Editor::sprayTerrainPart(int px, int py, const std::vector<uint16_t>& terrains, const Brush& brush, int percent, uint32_t seed) {
    if (!isomOk_ || terrains.empty()) return;
    bool own = !inStroke_;
    if (own) beginTerrainStroke();
    const auto places = brushPlaces(px, py, brush);  // (each spot repeats round each copy's middle: moved, not turned)
    if (places.empty()) return;
    std::vector<std::pair<int, int>> all = isom_.brushCorners(places[0].x, places[0].y, brush);
    std::mt19937 rng(seed);
    std::shuffle(all.begin(), all.end(), rng);
    const size_t n = std::min(all.size(), size_t(std::max(1, int(std::ceil(double(all.size()) * std::clamp(percent, 1, 100) / 100.0)))));
    // (a corner that is the image of one sprayed already: not again, so that a brush on a mirror's line keeps the share;
    // each terrain's corners by themselves, as Fill's mix: an edit fits the ground around one terrain)
    std::vector<std::vector<CornerValue>> each(terrains.size());
    std::set<std::pair<int, int>> taken;
    size_t done = 0;
    for (const auto& [ax, ay] : all) {
        if (done >= n) break;
        if (taken.count({ax, ay})) continue;
        const size_t k = done % terrains.size();
        const uint16_t t = brushTerrain(px, py, terrains[k]);
        for (const auto& p : places)
            for (auto [cx, cy] : isom_.brushCorners(p.x + ax * 64 - places[0].x, p.y + ay * 32 - places[0].y, Brush{Brush::Diamond, 0.5f}))
                if (taken.insert({cx, cy}).second) each[k].push_back({cx, cy, t});
        ++done;
    }
    for (const std::vector<CornerValue>& corners : each)
        if (!corners.empty()) applyTerrain(corners);
    if (own) endTerrainStroke();
}

int Editor::adoptHandTiles(int px, int py) {
    if (!isomOk_ || !IsomTerrainTable::forEra(era_)) return 0;
    const int w = width_, h = height_;
    // The tiles under the area that the fill reaches by the ISOM (and its symmetric copies): those that the ISOM did
    // not give are tiles placed by hand.
    int bx0 = w, by0 = h, bx1 = -1, by1 = -1;
    for (const auto& p : symmetricPlaces(px, py, 0, SymmetryCell::Isom))
        for (auto [cx, cy] : isom_.floodCorners(p.x, p.y))
            bx0 = std::min(bx0, 2 * cx - 2), bx1 = std::max(bx1, 2 * cx + 1), by0 = std::min(by0, cy - 1), by1 = std::max(by1, cy);
    bx0 = std::max(bx0, 0), by0 = std::max(by0, 0), bx1 = std::min(bx1, w - 1), by1 = std::min(by1, h - 1);
    if (bx1 < bx0 || by1 < by0) return 0;
    TerrainLayer layer = chk_.has("TILE") ? readTerrain(chk_, "TILE") : readTerrain(chk_, "MTXM");
    layer.width = uint16_t(w), layer.height = uint16_t(h);
    layer.tiles.resize(size_t(w) * h, 0);
    std::vector<uint8_t> hand(size_t(w) * h, 0);
    int hx0 = w, hy0 = h, hx1 = -1, hy1 = -1;
    for (int ty = by0; ty <= by1; ++ty)
        for (int tx = bx0; tx <= bx1; ++tx)
            if (!isom_.tileFromIsom(chk_, layer, tx, ty))
                hand[size_t(ty) * w + tx] = 1, hx0 = std::min(hx0, tx), hx1 = std::max(hx1, tx), hy0 = std::min(hy0, ty), hy1 = std::max(hy1, ty);
    if (hx1 < 0) return 0;
    // The ISOM made from the tiles of parts of the map round them (IsomGrid::rebuildFromTiles; the whole map takes too
    // long for a click): the hand tiles in cells of 32 x 32 tiles, each cell's with 4 tiles more on each side; a part's
    // corners have the map's parity (a column of rects is 2 tiles).
    constexpr int kCell = 32;
    const int cellsX = (w + kCell - 1) / kCell, cellsY = (h + kCell - 1) / kCell;
    std::vector<std::array<int, 4>> boxes(size_t(cellsX) * cellsY, std::array<int, 4>{w, h, -1, -1});
    for (int ty = hy0; ty <= hy1; ++ty)
        for (int tx = hx0; tx <= hx1; ++tx)
            if (hand[size_t(ty) * w + tx]) {
                auto& b = boxes[size_t(ty / kCell) * cellsX + tx / kCell];
                b[0] = std::min(b[0], tx), b[1] = std::min(b[1], ty), b[2] = std::max(b[2], tx), b[3] = std::max(b[3], ty);
            }
    // A mod's map: its terrains' pieces as the game's tiles that they take the place of (rebuildFromTiles knows the game's
    // tiles only), and the mod terrains whose pieces they are (tags: modTerrains' index + 1; a set can share pieces with
    // another). Not the pieces of a template of another tileset, nor a gap's null tiles (as IsomGrid::load).
    struct Piece {
        uint16_t game = 0;
        std::vector<uint16_t> tags;
    };
    std::unordered_map<uint16_t, Piece> piece;
    std::unordered_map<uint16_t, size_t> modOf;  // (a mod terrain's id -> its set)
    const IsomTiles* gameTiles = modTable_ ? IsomTiles::forTileset(tileset_) : nullptr;
    if (modTable_)
        for (size_t k = 0; k < tileset_.modTerrains.size(); ++k) {
            const Tileset::ModTerrain& m = tileset_.modTerrains[k];
            modOf.emplace(m.id, k);
            if (m.foreign()) continue;
            for (size_t i = 0; i + m.gapPieces < m.pieces.size(); ++i) {
                const auto& [g, l, r] = m.pieces[i];
                for (const auto& [v, game] : {std::pair<uint16_t, int>{l, g}, std::pair<uint16_t, int>{r, g + 1}}) {
                    // (a tile of a group that the game's ISOM places is the game's terrain, also in a set)
                    if (v <= 1 || (v >> 4) == game || (gameTiles && !gameTiles->rectsOf(uint16_t((v >> 4) & ~1)).empty())) continue;
                    Piece& pc = piece[v];
                    if (pc.tags.empty()) pc.game = uint16_t(game << 4);
                    if (std::find(pc.tags.begin(), pc.tags.end(), uint16_t(k + 1)) == pc.tags.end()) pc.tags.push_back(uint16_t(k + 1));
                }
            }
        }
    Chk part;  // (only what rebuildFromTiles reads: the tileset, the size and the tiles)
    if (const Section* era = chk_.find("ERA ")) part.set("ERA ", Bytes(era->data));
    std::vector<CornerValue> adopt;
    for (const auto& box : boxes) {
        if (box[2] < 0) continue;
        int tx0 = std::max(0, box[0] - 4) & ~1, ty0 = std::max(0, box[1] - 4);
        if (((tx0 / 2) + ty0) & 1) {
            if (ty0 > 0) --ty0;
            else tx0 -= 2;
        }
        int tx1 = std::min(w, box[2] + 5), ty1 = std::min(h, box[3] + 5);
        if ((tx1 - tx0) & 1) tx1 = tx1 < w ? tx1 + 1 : tx1 - 1;
        const int cw = tx1 - tx0, ch = ty1 - ty0;
        if (cw < 2 || ch < 2) continue;
        Bytes dim;
        for (int v : {cw, ch}) dim.push_back(uint8_t(v & 255)), dim.push_back(uint8_t(v >> 8));
        part.set("DIM ", std::move(dim));
        Bytes tiles;
        tiles.reserve(size_t(cw) * ch * 2);
        for (int ty = ty0; ty < ty1; ++ty)
            for (int tx = tx0; tx < tx1; ++tx) {
                uint16_t t = layer.tiles[size_t(ty) * w + tx];
                if (const auto it = piece.find(t); it != piece.end()) t = it->second.game;
                tiles.push_back(uint8_t(t & 255)), tiles.push_back(uint8_t(t >> 8));
            }
        part.set("TILE", std::move(tiles));
        IsomGrid made;
        made.setTileset(&tileset_);
        std::string err;
        if (!made.rebuildFromTiles(part, err)) continue;
        // (a corner where the tiles' terrain is another than the ISOM's: only next to a tile placed by hand, so that a
        // corner that the tiles only guess keeps its terrain)
        std::map<std::pair<int, int>, uint16_t> got;  // (a mod's map: the corners that pieces touch, as read)
        std::vector<CornerValue> wait;                // (a mod's map: the corners that no piece touches)
        for (int y = 0; y <= ch; ++y)
            for (int x = 0; x <= cw / 2; ++x) {
                const int mx = x + tx0 / 2, my = y + ty0;
                if (!isom_.isCorner(mx, my) || !made.isCorner(x, y)) continue;
                uint16_t t = made.terrainAt(x, y);
                if (!t) continue;
                bool near = false;  // (the tiles that touch the corner's diamonds: 4 across, 2 down)
                std::map<uint16_t, int> tags;  // (a mod's map: the mod terrains of those tiles' pieces)
                for (int ty = my - 1; ty <= my; ++ty)
                    for (int tx = 2 * mx - 2; tx <= 2 * mx + 1; ++tx) {
                        if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
                        near |= hand[size_t(ty) * w + tx] != 0;
                        if (const auto it = piece.find(layer.tiles[size_t(ty) * w + tx]); it != piece.end())
                            for (uint16_t tag : it->second.tags) ++tags[tag];
                    }
                if (!near) continue;
                const uint16_t was = isom_.terrainAt(mx, my);
                if (!tags.empty()) {
                    // (the game terrain that the pieces stand for: the stand-in of a set is its mod terrain, the ground
                    // of its template its ground; another game terrain stays. Sets can share pieces (variants, twins):
                    // the ISOM's terrain when it is one of them, else the set of the most pieces here)
                    std::vector<std::pair<int, uint16_t>> by;
                    for (const auto& [k, n] : tags) by.push_back({-n, k});
                    std::sort(by.begin(), by.end());
                    uint16_t mod = 0, ground = 0;
                    bool keep = false;
                    for (const auto& [n, k] : by) {
                        const Tileset::ModTerrain& m = tileset_.modTerrains[k - 1u];
                        if (t == m.standIn) {
                            keep |= was == m.id;
                            if (!mod) mod = m.id;
                        } else if (t == terrainrules::templateOf(tileset_, m).first) {  // (a mod ground: its template's game terrain)
                            keep |= was == m.ground;
                            if (!ground) ground = m.ground;
                        }
                    }
                    t = keep ? was : mod ? mod : ground ? ground : t;
                    got[{mx, my}] = t;
                } else if (modTable_) {
                    wait.push_back({mx, my, t});
                    continue;
                }
                if (t != was) adopt.push_back({mx, my, t});
            }
        // (a mod's map: a mod terrain with its stand-in's tiles inside has no pieces there: the corners of its stand-in
        // joined to it are it; the others keep the game terrain that the tiles show)
        for (bool more = true; more && !wait.empty();) {
            more = false;
            for (auto it = wait.begin(); it != wait.end();) {
                uint16_t to = 0;
                for (const auto& [dx, dy] : {std::pair{-1, -1}, std::pair{1, -1}, std::pair{-1, 1}, std::pair{1, 1}})
                    if (const auto g = got.find({it->x + dx, it->y + dy}); g != got.end())
                        if (const auto m = modOf.find(g->second); m != modOf.end() && tileset_.modTerrains[m->second].standIn == it->terrain)
                            to = g->second;
                if (!to) {
                    ++it;
                    continue;
                }
                got[{it->x, it->y}] = to;
                if (to != isom_.terrainAt(it->x, it->y)) adopt.push_back({it->x, it->y, to});
                it = wait.erase(it), more = true;
            }
        }
        for (const CornerValue& c : wait) {  // (the ISOM's mod terrain whose stand-in the tiles show stays)
            const uint16_t was = isom_.terrainAt(c.x, c.y);
            const auto m = modOf.find(was);
            if (c.terrain != was && (m == modOf.end() || tileset_.modTerrains[m->second].standIn != c.terrain)) adopt.push_back(c);
        }
    }
    return adopt.empty() ? 0 : isom_.adoptCorners(chk_, adopt);
}

bool Editor::withHandTiles(int px, int py, const std::function<bool()>& f) {
    if (inStroke_ || fillStep_ || !isomOk_) return f();
    const Bytes isomBefore = chk_.has("ISOM") ? chk_.find("ISOM")->data : Bytes{};
    const IsomGrid gridBefore = isom_;
    beginEdit();  // (one undo step: the ISOM made to show the tiles, and the fill)
    fillStep_ = true;
    const bool adopted = adoptHandTiles(px, py) > 0;
    const bool done = f();
    fillStep_ = false;
    if (!done) {  // (nothing filled: no step, the ISOM as it was)
        dropLastUndo();
        if (adopted) chk_.set("ISOM", Bytes(isomBefore)), isom_ = gridBefore;
    }
    return done;
}

bool Editor::fillTerrain(int px, int py, uint16_t terrain) {
    return withHandTiles(px, py, [&] { return fillTerrainIsom(px, py, terrain); });
}

bool Editor::fillTerrainIsom(int px, int py, uint16_t terrain) {
    if (!isomOk_) return false;
    if (protectedCount_) {  // (a fill that starts on protected terrain: nothing)
        int cx, cy;
        isom_.cornerAtPixel(px, py, cx, cy);
        if (cornerProtected(cx, cy)) return false;
    }
    terrain = brushTerrain(px, py, terrain);
    std::vector<CornerValue> corners;
    std::set<std::pair<int, int>> taken;
    for (const auto& p : symmetricPlaces(px, py, 0, SymmetryCell::Isom))
        for (auto [cx, cy] : isom_.floodCorners(p.x, p.y))
            if (taken.insert({cx, cy}).second) corners.push_back({cx, cy, uint16_t(p.terrain < 0 ? terrain : p.terrain)});
    if (corners.empty()) return false;
    beginEdit();
    if (!applyTerrain(corners)) {
        dropLastUndo();  // nothing changed
        return false;
    }
    return true;
}

bool Editor::fillTerrainPolygon(const std::vector<std::pair<int, int>>& points, uint16_t terrain) {
    if (!isomOk_ || points.size() < 3) return false;
    // The corners inside a polygon (even-odd).
    auto inside = [](const std::vector<std::pair<int, int>>& poly, double px, double py) {
        bool in = false;
        for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
            const double xi = poly[i].first, yi = poly[i].second, xj = poly[j].first, yj = poly[j].second;
            if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) in = !in;
        }
        return in;
    };
    auto cornersIn = [&](const std::vector<std::pair<int, int>>& poly) {
        int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
        for (const auto& [x, y] : poly) left = std::min(left, x), top = std::min(top, y), right = std::max(right, x), bottom = std::max(bottom, y);
        std::vector<std::pair<int, int>> out;
        for (int y = int(std::floor(top / 32.0)); y <= int(std::ceil(bottom / 32.0)); ++y)
            for (int x = int(std::floor(left / 64.0)); x <= int(std::ceil(right / 64.0)); ++x)
                if (isom_.isCorner(x, y) && inside(poly, x * 64.0, y * 32.0)) out.push_back({x, y});
        return out;
    };
    double sx = 0, sy = 0;
    for (const auto& [x, y] : points) sx += x, sy += y;
    terrain = brushTerrain(int(sx / double(points.size())), int(sy / double(points.size())), terrain);
    // The shape, then each copy filled again from its own points turned and mirrored (each corner turned alone left
    // stripes at slanted angles: feedback), in the copy's own terrain.
    std::set<std::pair<int, int>> taken;
    std::vector<CornerValue> corners;
    const auto shapes = symmetricShapes(points);
    for (size_t k = 0; k < shapes.size(); ++k) {
        const uint16_t t = k == 0 || shapes[k].terrain < 0 ? terrain : uint16_t(shapes[k].terrain);
        for (auto [x, y] : cornersIn(shapes[k].pts))
            if (taken.insert({x, y}).second) corners.push_back({x, y, t});
    }
    if (corners.empty()) return false;
    const bool own = !inStroke_;
    if (own) beginEdit();
    if (!applyTerrain(corners, true)) {
        if (own) dropLastUndo();  // nothing changed
        return false;
    }
    return true;
}

int Editor::jumbleTerrain(int px, int py, const Brush& brush, uint32_t seed) {
    if (!isomOk_) return 0;
    // The brush and each copy (moved, not turned) jumble their own area: about a sixth of its corners, each a dab of
    // another terrain than its own, from the terrains under that area only (not the copies' terrain options: Jumble mixes
    // what is there). An area with fewer than two terrains: nothing there.
    const IsomTerrainTable* table = modTable_ ? modTable_.get() : IsomTerrainTable::forEra(era_);
    std::mt19937 rng(seed);
    std::vector<std::vector<CornerValue>> dabs;
    bool any = false;
    for (const auto& p : brushPlaces(px, py, brush)) {
        std::vector<std::pair<int, int>> spots;
        std::vector<uint16_t> terrains;
        for (auto [cx, cy] : isom_.brushCorners(p.x, p.y, brush)) {
            // (corners on the map only: the ring of corners round it keeps terrain that Erase did not change: feedback)
            if (!isom_.isCorner(cx, cy) || cx < 0 || cy < 0 || cx > int(width_) / 2 || cy > int(height_)) continue;
            spots.push_back({cx, cy});
            if (const uint16_t t = isom_.terrainAt(cx, cy); (!table || table->isTerrain(t)) && std::find(terrains.begin(), terrains.end(), t) == terrains.end())
                terrains.push_back(t);
        }
        if (terrains.size() < 2 || spots.empty()) continue;
        any = true;
        std::shuffle(spots.begin(), spots.end(), rng);
        spots.resize(std::max<size_t>(1, spots.size() / 6));
        for (auto [cx, cy] : spots) {
            std::vector<uint16_t> other = terrains;  // (another terrain than the one at the spot: each dab changes something)
            std::erase(other, isom_.terrainAt(cx, cy));
            const uint16_t t = other.empty() ? terrains[0] : other[rng() % other.size()];
            std::vector<CornerValue> dab;
            for (auto [dx, dy] : isom_.brushCorners(cx * 64, cy * 32, Brush{Brush::Diamond, 2.0f})) dab.push_back({dx, dy, t});
            dabs.push_back(std::move(dab));
        }
    }
    if (!any) return -1;
    const bool own = !inStroke_;
    if (own) beginEdit();
    const int changed = applyDabs(dabs);
    if (!changed && own) dropLastUndo();  // nothing changed
    return changed;
}

bool Editor::fillTerrainMix(int px, int py, const std::vector<uint16_t>& terrains, int patch, uint32_t seed) {
    return withHandTiles(px, py, [&] { return fillTerrainMixIsom(px, py, terrains, patch, seed); });
}

bool Editor::fillTerrainMixIsom(int px, int py, const std::vector<uint16_t>& terrains, int patch, uint32_t seed) {
    if (terrains.size() < 2) return !terrains.empty() && fillTerrainIsom(px, py, terrains[0]);
    if (!isomOk_) return false;
    // (the mask's ground: as before the fill, also for the patches on what the fill's first pass paints)
    struct MaskGround {
        std::optional<IsomGrid>& ground;
        bool own;
        ~MaskGround() {
            if (own) ground.reset();
        }
    } maskGround{maskGround_, !maskGround_ && !terrainMask_.empty()};
    if (maskGround.own) maskGround_ = isom_;
    if (protectedCount_) {  // (a fill that starts on protected terrain: nothing)
        int cx, cy;
        isom_.cornerAtPixel(px, py, cx, cy);
        if (cornerProtected(cx, cy)) return false;
    }
    // The area (its corners at the point itself: the patches' places; each patch repeats at the symmetric positions),
    // and all of it at every symmetric position (a patch stays in it).
    const std::vector<std::pair<int, int>> spots = isom_.floodCorners(px, py);
    std::set<std::pair<int, int>> area;
    std::map<std::pair<int, int>, uint16_t> overrides;
    area.insert(spots.begin(), spots.end()); // source patches keep priority at overlaps
    for (const auto& p : symmetricPlaces(px, py, 0, SymmetryCell::Isom))
        for (const auto& c : isom_.floodCorners(p.x, p.y))
            if (area.insert(c).second && p.terrain >= 0) overrides[c] = brushTerrain(p.x, p.y, uint16_t(p.terrain));
    if (spots.empty()) return false;
    std::vector<uint16_t> ts;
    for (uint16_t t : terrains) ts.push_back(brushTerrain(px, py, t));
    beginEdit();
    std::vector<CornerValue> base;
    for (const auto& [cx, cy] : area) {
        const auto at = overrides.find({cx, cy});
        base.push_back({cx, cy, at == overrides.end() ? ts[0] : at->second});
    }
    bool any = applyTerrain(base);
    // The patches: enough to cover the area about twice, each of a terrain at random (the first too). Each terrain's
    // patches go in together, one correction for all of them (a correction for each patch is slow on a large area);
    // the terrains in random order, a later one's patches over an earlier one's.
    std::mt19937 rng(seed);
    const float size = std::max(2.0f, float(patch));
    const size_t perPatch = size_t(size * size);
    std::vector<std::pair<int, int>> order = spots;
    std::shuffle(order.begin(), order.end(), rng);
    order.resize(std::min(order.size(), std::max<size_t>(1, 2 * spots.size() / perPatch)));
    std::vector<std::vector<CornerValue>> byTerrain(ts.size());
    std::vector<std::set<std::pair<int, int>>> seen(ts.size());
    for (auto [cx, cy] : order) {
        const size_t k = rng() % ts.size();
        for (auto [x, y] : symmetricPoints(cx * 64, cy * 32))
            for (auto [dx, dy] : isom_.brushCorners(x, y, Brush{Brush::Diamond, size}))
                if (area.count({dx, dy}) && !overrides.count({dx, dy}) && seen[k].insert({dx, dy}).second)
                    byTerrain[k].push_back({dx, dy, ts[k]});
    }
    std::vector<size_t> terrainOrder(ts.size());
    std::iota(terrainOrder.begin(), terrainOrder.end(), size_t(0));
    std::shuffle(terrainOrder.begin(), terrainOrder.end(), rng);
    for (size_t k : terrainOrder)
        if (!byTerrain[k].empty()) any = applyTerrain(byTerrain[k]) || any;
    if (!any) dropLastUndo();  // nothing changed
    return any;
}

int Editor::applyDabs(const std::vector<std::vector<CornerValue>>& dabs) {
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    for (const auto& dab : dabs)
        for (const auto& c : dab) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    if (dabs.empty() || x0 > x1) return 0;
    const std::vector<int> watch = placeableUnitsIn({x0 * 64 - 256, y0 * 32 - 256, x1 * 64 + 256, y1 * 32 + 256});
    const std::vector<uint8_t> intact = doodadsIntact();
    const TerrainLayer before = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    const std::optional<ProtectedBefore> kept = protectedBefore();
    int changed = 0;
    for (std::vector<CornerValue> dab : dabs) {
        maskCorners(dab);
        if (dab.empty()) continue;
        noteCorners(dab);
        bool same = true;
        for (const auto& c : dab) same = same && isom_.terrainAt(c.x, c.y) == c.terrain;
        if (same) continue;
        const int mine = pinProtected(dab, kProtectMargin);  // (near protected tiles: their corners stay; -1: none near)
        if (mine == 0) continue;
        holdMasked(dab);
        if (!isom_.apply(dab)) continue;
        markPlacedTilesDirty(std::vector<CornerValue>(dab.begin(), mine > 0 ? dab.begin() + mine : dab.end()));
        std::string err;
        isom_.store(chk_, err);
        ++changed;
    }
    if (!changed) return 0;
    if (!tileset_.groupTerrains.empty()) sprinkleModTiles(before);
    restoreProtected(kept);
    commit(true);
    pruneDoodads(intact, true);
    pruneUnits(watch);
    return changed;
}

bool Editor::paintTerrainLine(int x0, int y0, int x1, int y1, uint16_t terrain, const Brush& brush) {
    return paintTerrainPath({{x0, y0}, {x1, y1}}, false, terrain, brush);
}

bool Editor::paintTerrainPath(const std::vector<std::pair<int, int>>& pts, bool closed, uint16_t terrain, const Brush& brush) {
    if (!isomOk_ || pts.empty()) return false;
    const float step = std::max(8.0f, std::min(brush.size, brush.height()) * 16);
    const size_t lines = pts.size() < 2 ? 0 : closed ? pts.size() : pts.size() - 1;
    // StarEdit's brush sits only on its own grid points (diamond middles for an odd size, corners for an even one): a step
    // between them goes to the one nearest it, and of points as near, the one on the line (else each step took the one on
    // its left or above, and a straight edge zigzagged: feedback), then the one further along it.
    auto onLine = [&](double sx, double sy, double ax, double ay, double bx, double by) -> std::pair<int, int> {
        if (!brush.starEdit()) return {int(sx), int(sy)};
        const int parity = int(brush.size) % 2 ? 0 : 1;  // ((x + y) & 1 of its points)
        const double lx = (bx - ax) / 64, ly = (by - ay) / 32, len = std::hypot(lx, ly);
        const int X = int(std::floor(sx / 64)), Y = int(std::floor(sy / 32));
        double bestNear = 1e18, bestOff = 1e18, bestAlong = -1e18;
        std::pair<int, int> out{int(sx), int(sy)};
        for (int y = Y - 1; y <= Y + 2; ++y)
            for (int x = X - 1; x <= X + 2; ++x) {
                if (((x + y) & 1) != parity) continue;
                const double u = x - ax / 64, v = y - ay / 32;
                const double near = std::round((std::abs(x * 64 - sx) / 64 + std::abs(y * 32 - sy) / 32) * 1e6);
                const double off = len > 0 ? std::round(std::abs(u * ly - v * lx) / len * 1e6) : 0, along = len > 0 ? (u * lx + v * ly) / len : 0;
                if (near < bestNear || (near == bestNear && (off < bestOff || (off == bestOff && along > bestAlong))))
                    bestNear = near, bestOff = off, bestAlong = along, out = {x * 64, y * 32};
            }
        return out;
    };
    // A box (or a straight line across or down) of StarEdit's brush on the brush's own grid points first, as one: its sides
    // on rows and columns of them and its corners on points of them, the least move, of moves as small the one away from
    // the shape's anchor (a copy and its mirror image move alike). A shape with Precise is off them, and a quarter turn with
    // Tile or Map rotation puts a copy's sides between the brush's columns or its corners on no point of them: each step
    // went to its own nearest point, a side went from column to column (teeth), and a step past a corner made a flag
    // (feedback). Each corner alone could put the two ends of a side on different rows. Other shapes: as they are.
    auto onGrid = [&](const SymmetricShape& s) {
        const auto& p = s.pts;
        if (!brush.starEdit() || p.size() != (closed ? 4u : 2u)) return p;
        const bool across = p[0].second == p[1].second;  // (the first side: across, else down)
        if (closed ? !(across ? p[1].first == p[2].first && p[2].second == p[3].second && p[3].first == p[0].first
                              : p[0].first == p[1].first && p[1].second == p[2].second && p[2].first == p[3].first && p[3].second == p[0].second)
                   : !(across || p[0].first == p[1].first))
            return p;
        const int parity = int(brush.size) % 2 ? 0 : 1;  // ((x + y) & 1 of the brush's points)
        const double xa = p[0].first / 64.0, xb = p[closed ? 2 : 1].first / 64.0, ya = p[0].second / 32.0, yb = p[closed ? 2 : 1].second / 32.0;
        double bestCost = 1e18, bestAway = -1;  // (then the larger box: a mirror image or a half turn keeps it too)
        int bestSize = -1, X[2] = {0, 0}, Y[2] = {0, 0};
        for (int i = int(std::floor(xa)) - 1; i <= int(std::floor(xa)) + 2; ++i)
            for (int j = int(std::floor(xb)) - 1; j <= int(std::floor(xb)) + 2; ++j) {
                if (xa == xb && i != j) continue;
                for (int u = int(std::floor(ya)) - 1; u <= int(std::floor(ya)) + 2; ++u)
                    for (int v = int(std::floor(yb)) - 1; v <= int(std::floor(yb)) + 2; ++v) {
                        if (ya == yb && u != v) continue;
                        if (((i + u) & 1) != parity || ((i + v) & 1) != parity || ((j + u) & 1) != parity || ((j + v) & 1) != parity) continue;
                        const double cost = std::round((64 * (std::abs(i - xa) + std::abs(j - xb)) + 32 * (std::abs(u - ya) + std::abs(v - yb))) * 1e6);
                        const double away = std::abs(i * 64 - s.ax) + std::abs(j * 64 - s.ax) + std::abs(u * 32 - s.ay) + std::abs(v * 32 - s.ay);
                        const int size = std::abs(j - i) * 64 + std::abs(v - u) * 32;
                        if (cost < bestCost || (cost == bestCost && (away > bestAway || (away == bestAway && size > bestSize))))
                            bestCost = cost, bestAway = away, bestSize = size, X[0] = i, X[1] = j, Y[0] = u, Y[1] = v;
                    }
            }
        if (bestCost == 1e18) return p;
        std::vector<std::pair<int, int>> out;
        for (const auto& [x, y] : p) out.push_back({X[x == p[0].first ? 0 : 1] * 64, Y[y == p[0].second ? 0 : 1] * 32});
        return out;
    };
    // The steps of a path through these points: along each line, at most `step` apart (a line's last point is the next one's
    // first), each on the brush's own grid point (onLine).
    auto stepsOf = [&](const std::vector<std::pair<int, int>>& p) {
        std::vector<std::pair<int, int>> out;
        for (size_t i = 0; i < std::max<size_t>(lines, 1); ++i) {
            const auto [x0, y0] = p[i];
            const auto [x1, y1] = lines ? p[(i + 1) % p.size()] : p[i];
            const float dx = float(x1 - x0), dy = float(y1 - y0);
            const int n = int(std::ceil(std::hypot(dx, dy) / step));
            for (int k = i ? 1 : 0; k <= n; ++k) out.push_back(onLine(x0 + (n ? dx * k / n : 0), y0 + (n ? dy * k / n : 0), x0, y0, x1, y1));
        }
        return out;
    };
    // The path's steps, and each copy's: the path drawn again from its points turned and mirrored, with its own steps (each
    // step turned alone fell between the brush's points with Tile or Map rotation, and a copy's edges zigzagged: feedback).
    // A copy's steps far off the map: none.
    const double reach = std::max(brush.size, brush.height()) * 64.0 + 64, mapW = width_ * 32.0, mapH = height_ * 32.0;
    struct Run {
        std::vector<std::pair<int, int>> spots;
        int terrain;
    };
    std::vector<Run> runs;
    for (const auto& shape : symmetricShapes(pts)) {
        Run r{stepsOf(onGrid(shape)), shape.terrain};
        std::erase_if(r.spots, [&](const std::pair<int, int>& q) { return q.first < -reach || q.second < -reach || q.first > mapW + reach || q.second > mapH + reach; });
        runs.push_back(std::move(r));
    }
    const bool own = !inStroke_;
    if (copyOptions_.terrain >= 0 ||
        std::any_of(copyOptions_.choices.begin(), copyOptions_.choices.end(), [](const CopyChoice& c) { return c.terrain >= 0; })) {
        // Copies with their own terrain: every step's corners, each copy's in its terrain, in one pass of the terrain
        // correction (a pass for each step and copy took most of a second: feedback). The path itself wins where a copy
        // meets it: its corners first.
        if (own) beginTerrainStroke();
        const uint16_t base = brushTerrain(pts.front().first, pts.front().second, terrain);
        std::set<std::pair<int, int>> taken, once;
        std::vector<CornerValue> corners;
        for (size_t i = 0; i < runs.size(); ++i) {
            const uint16_t t = i == 0 || runs[i].terrain < 0 ? base : uint16_t(runs[i].terrain);
            for (const auto& [x, y] : runs[i].spots)
                for (auto [cx, cy] : isom_.brushCorners(x, y, brush))
                    if (i == 0 ? taken.insert({cx, cy}).second : !taken.count({cx, cy}) && once.insert({cx, cy}).second) corners.push_back({cx, cy, t});
        }
        const bool changed = !corners.empty() && applyTerrain(corners, true);
        if (own) endTerrainStroke();
        return changed;
    }
    if (own) isom_.beginStroke();  // (the line chooses its own ground, as a new stroke of the brush)
    terrain = brushTerrain(pts.front().first, pts.front().second, terrain);
    // The corners of each step; with StarEdit's brush, also each step's block of diamonds for the terrain core. The core
    // paints the line (as the brush paints each step: applyCoreBrush) unless a step is near protected tiles or has no
    // block (at the map's edge); then the corner path paints all of it (applyTerrain).
    const bool core = useCore() && brush.starEdit() && terrainMask_.empty();
    bool coreOk = core;
    std::set<std::pair<int, int>> taken, takenDiamonds;
    std::vector<CornerValue> corners;
    std::vector<std::pair<int, int>> diamonds;
    for (const Run& run : runs)
        for (const auto& [px, py] : run.spots) {
            int bx0 = INT_MAX, by0 = INT_MAX, bx1 = INT_MIN, by1 = INT_MIN;
            for (auto [cx, cy] : isom_.brushCorners(px, py, brush)) {
                bx0 = std::min(bx0, cx), by0 = std::min(by0, cy), bx1 = std::max(bx1, cx), by1 = std::max(by1, cy);
                if (taken.insert({cx, cy}).second) corners.push_back({cx, cy, terrain});
            }
            if (coreOk) {
                const auto block = starEditBrushAt(px, py, int(brush.size));
                if (block.empty()) coreOk = false;
                for (const auto& d : block)
                    if (takenDiamonds.insert(d).second) diamonds.push_back(d);
            }
            if (coreOk && protectedCount_ && bx0 <= bx1 && protectedNear(bx0, by0, bx1, by1, kProtectMargin)) coreOk = false;
        }
    if (corners.empty()) return false;
    if (own) beginEdit();
    bool ok;
    if (coreOk && !diamonds.empty()) {
        int dx0 = INT_MAX, dy0 = INT_MAX, dx1 = INT_MIN, dy1 = INT_MIN;
        for (auto [x, y] : diamonds) dx0 = std::min(dx0, x), dy0 = std::min(dy0, y), dx1 = std::max(dx1, x), dy1 = std::max(dy1, y);
        const int reach = 1;  // (in grid steps: the diamonds around the blocks)
        ok = applyCore([&] { return core_.paintDiamonds(diamonds, terrain); },
                       [&] { return applyOld(corners, dx0 - reach, dy0 - reach, dx1 + reach, dy1 + reach, true); }, dx0 - reach, dy0 - reach,
                       dx1 + reach, dy1 + reach);
    } else {
        ok = applyTerrain(corners, true);
    }
    if (!ok) {
        if (own) dropLastUndo();  // nothing changed
        return false;
    }
    return true;
}

int Editor::replaceTerrain(uint16_t from, uint16_t to, const Rect* area, int areaShape, const std::function<bool(int, int)>& tileIn) {
    if (!isomOk_ || from == to) return 0;
    Rect r = area ? area->normalized() : Rect{-64, -32, width_ * 32 + 64, height_ * 32 + 64};
    std::vector<CornerValue> corners;
    for (auto [x, y] : isom_.cornersInRect(r.left, r.top, r.right, r.bottom))
        if (isom_.terrainAt(x, y) == from && (!area || inSelectShape(r, SelectShape(areaShape), x * 64, y * 32))) corners.push_back({x, y, to});
    if (tileIn)
        std::erase_if(corners, [&](const CornerValue& c) {
            for (int y = c.y - 1; y <= c.y; ++y)
                for (int x = 2 * c.x - 2; x <= 2 * c.x + 1; ++x)
                    if (x >= 0 && y >= 0 && x < width_ && y < height_ && !tileIn(x, y)) return true;
            return false;
        });
    if (corners.empty()) return 0;
    beginEdit();
    if (!applyTerrain(corners)) {
        dropLastUndo();  // nothing changed
        return 0;
    }
    return int(corners.size());
}

bool Editor::inSelectShape(const Rect& box, SelectShape shape, int px, int py) {
    const Rect r = box.normalized();
    if (shape == SelectShape::Rect) return r.contains(px, py);
    if (shape == SelectShape::TileDiamond) {  // (the tile of the point, in the box's tiles)
        if (!r.contains(px, py)) return false;
        const int w = std::max(1, (r.right - r.left + 31) / 32), h = std::max(1, (r.bottom - r.top + 31) / 32);
        const int col = (px - r.left) / 32, inset = tileDiamondInset(w, h, (py - r.top) / 32);
        return col >= inset && col < w - inset;
    }
    const double hw = std::max(1.0, (r.right - r.left) / 2.0), hh = std::max(1.0, (r.bottom - r.top) / 2.0);
    const double dx = (px - (r.left + r.right) / 2.0) / hw, dy = (py - (r.top + r.bottom) / 2.0) / hh;
    return shape == SelectShape::Diamond ? std::abs(dx) + std::abs(dy) <= 1.0 : dx * dx + dy * dy <= 1.0;
}

int Editor::tileDiamondInset(int w, int h, int row) {
    const int most = std::max(0, (w - 1) / 2);  // (the row keeps 1 tile, or 2 when w is even)
    const int half = (h - 1) / 2;               // the rows above the middle row (or the two middle rows)
    if (row < 0 || row >= h) return 0;
    // 2 tiles a row from the top and the bottom row in: a box wider than that fills has its top and bottom rows wider
    // (the top row's inset: 2 a row to the middle); a box taller has middle rows of the full width (the top row's inset:
    // the most, so it is the narrowest)
    return std::max(0, std::min(2 * half, most) - 2 * std::min(row, h - 1 - row));
}

std::vector<std::pair<int, int>> Editor::cornersInShape(const Rect& area, SelectShape shape) const {
    if (!isomOk_) return {};
    const Rect r = area.normalized();
    auto cs = isom_.cornersInRect(r.left, r.top, r.right, r.bottom);
    std::erase_if(cs, [&](const auto& c) { return !inSelectShape(r, shape, c.first * 64, c.second * 32); });
    return cs;
}

std::vector<std::pair<int, int>> Editor::copyCorners(const Rect& area, SelectShape shape, const std::function<bool(int, int)>& tileIn) const {
    auto cs = cornersInShape(area, shape);
    if (tileIn)  // (a corner: the tiles of the four rects round it, those on the map)
        std::erase_if(cs, [&](const std::pair<int, int>& c) {
            for (int y = c.second - 1; y <= c.second; ++y)
                for (int x = 2 * c.first - 2; x <= 2 * c.first + 1; ++x)
                    if (x >= 0 && y >= 0 && x < width_ && y < height_ && !tileIn(x, y)) return true;
            return false;
        });
    return cs;
}

bool Editor::copyTerrain(const Rect& area, bool withUnits, bool withDoodads, SelectShape shape, const std::function<bool(int, int)>& tileIn) {
    if (!isomOk_) return false;
    Rect r = area.normalized();
    auto cs = copyCorners(r, shape, tileIn);
    if (cs.empty()) return false;
    // Origin: the top-left-most corner; offsets keep the corner lattice parity.
    int ox = cs.front().first, oy = cs.front().second;
    for (auto [x, y] : cs)
        if (y < oy || (y == oy && x < ox)) ox = x, oy = y;
    terrainCopyOrigin_ = {ox, oy};
    TerrainClip clip;
    for (auto [x, y] : cs) clip.corners.push_back({x - ox, y - oy, isom_.terrainAt(x, y)});
    clip.width = r.right - r.left, clip.height = r.bottom - r.top;
    const int opx = ox * 64, opy = oy * 32;
    if (withUnits)
        for (Unit u : units_)
            if (inSelectShape(r, shape, u.x, u.y) && (!tileIn || tileIn(u.x / 32, u.y / 32))) {
                u.x = uint16_t(int(u.x) - opx), u.y = uint16_t(int(u.y) - opy);  // signed offsets
                u.relatedSerial = 0, u.links = 0;
                clip.units.push_back(u);
            }
    if (withDoodads)
        for (Doodad d : doodads_)
            if (inSelectShape(r, shape, d.x, d.y) && (!tileIn || tileIn(d.x / 32, d.y / 32))) {
                d.x = uint16_t(int(d.x) - opx), d.y = uint16_t(int(d.y) - opy);
                clip.doodads.push_back(d);
            }
    terrainClip_ = std::move(clip);
    return true;
}

int Editor::rotateTerrainClipboard() {
    TerrainClip& c = terrainClip_;
    if (c.corners.empty()) return 0;
    // In rect-grid coordinates a quarter turn is (x, y) -> (-y, x); x + y keeps its parity, so corners
    // stay corners. Then shift so the top-left-most corner is the origin again (an even offset).
    for (auto& v : c.corners) std::tie(v.x, v.y) = std::pair{-v.y, v.x};
    int ox = c.corners.front().x, oy = c.corners.front().y;
    for (const auto& v : c.corners)
        if (v.y < oy || (v.y == oy && v.x < ox)) ox = v.x, oy = v.y;
    for (auto& v : c.corners) v.x -= ox, v.y -= oy;
    // Units: pixel offsets (px, py) are rect-grid (px / 64, py / 32); turned and shifted the same way.
    for (Unit& u : c.units) {
        const int px = int16_t(u.x), py = int16_t(u.y);
        const int nx = -py * 2 - ox * 64, ny = px / 2 - oy * 32;
        u.x = uint16_t(int16_t(nx)), u.y = uint16_t(int16_t(ny));
    }
    const int dropped = int(c.doodads.size());
    c.doodads.clear();
    std::swap(c.width, c.height);
    c.width *= 2, c.height /= 2;  // 64 x 32 px per rect-grid step: the turned box is twice as wide per height
    return dropped;
}

int Editor::mirrorTerrainClipboard(bool upDown) {
    TerrainClip& c = terrainClip_;
    if (c.corners.empty()) return 0;
    for (auto& v : c.corners) (upDown ? v.y : v.x) = -(upDown ? v.y : v.x);
    int ox = c.corners.front().x, oy = c.corners.front().y;  // (the top-left-most corner: the origin again, as rotate)
    for (const auto& v : c.corners)
        if (v.y < oy || (v.y == oy && v.x < ox)) ox = v.x, oy = v.y;
    for (auto& v : c.corners) v.x -= ox, v.y -= oy;
    for (Unit& u : c.units) {  // (pixel offsets from the origin: mirrored and shifted the same way)
        const int px = int16_t(u.x), py = int16_t(u.y);
        const int nx = (upDown ? px : -px) - ox * 64, ny = (upDown ? -py : py) - oy * 32;
        u.x = uint16_t(int16_t(nx)), u.y = uint16_t(int16_t(ny));
    }
    const int dropped = int(c.doodads.size());
    c.doodads.clear();
    return dropped;
}

std::vector<std::pair<int, int>> Editor::terrainPasteCorners(int px, int py) const {
    std::vector<std::pair<int, int>> out;
    if (!isomOk_) return out;
    int x, y;
    isom_.cornerAtPixel(px, py, x, y);
    for (const auto& c : terrainClip_.corners) {
        int cx = x + c.x, cy = y + c.y;
        if ((cx + cy) & 1) out.push_back({cx, cy});
    }
    return out;
}

// The paste's places at (px, py): the corner-lattice origin of the paste and of each copy, and whether each is flipped
// (flipX, flipY), the paste's first.
void Editor::pastePlaces(int px, int py, std::vector<std::pair<int, int>>& origins, std::vector<std::pair<int, int>>& flips) const {
    const auto places = symmetricPlaces(px, py, std::max(terrainClip_.width, terrainClip_.height), SymmetryCell::Isom);  // (off the map: what reaches it)
    for (const auto& p : places) {
        // Mirror the clipboard for mirror images across a vertical or horizontal axis; diagonals and quarter turns
        // only move it.
        int x, y;
        isom_.cornerAtPixel(p.x, p.y, x, y);
        origins.push_back({x, y});
        flips.push_back({p.flipX ? 1 : 0, p.flipY ? 1 : 0});
    }
}

// A clipboard corner in the copy with this origin and flip (corners have x + y odd; a flip can break that).
static std::pair<int, int> pastedCorner(int cx, int cy, std::pair<int, int> origin, std::pair<int, int> flip) {
    int x = origin.first + (flip.first ? -cx : cx), y = origin.second + (flip.second ? -cy : cy);
    if (!((x + y) & 1)) ++x;
    return {x, y};
}

std::vector<std::vector<std::pair<int, int>>> Editor::terrainPasteCornerSets(int px, int py) const {
    std::vector<std::vector<std::pair<int, int>>> out;
    if (!isomOk_) return out;
    std::vector<std::pair<int, int>> origins, flips;
    pastePlaces(px, py, origins, flips);
    for (size_t k = 0; k < origins.size(); ++k) {
        auto& set = out.emplace_back();
        for (const auto& c : terrainClip_.corners) set.push_back(pastedCorner(c.x, c.y, origins[k], flips[k]));
    }
    return out;
}

bool Editor::pasteTerrain(int px, int py, bool correct) {
    if (!isomOk_ || terrainClip_.corners.empty()) return false;
    beginEdit();
    std::vector<std::pair<int, int>> origins;  // corner-lattice origin of each (mirrored) copy
    std::vector<std::pair<int, int>> flips;    // (flipX, flipY) per copy
    pastePlaces(px, py, origins, flips);
    std::vector<CornerValue> corners;
    for (size_t k = 0; k < origins.size(); ++k)
        for (const auto& c : terrainClip_.corners) {
            const auto [x, y] = pastedCorner(c.x, c.y, origins[k], flips[k]);  // (from the image of the mouse)
            corners.push_back({x, y, c.terrain});
        }
    // Protected tiles: their rects' corners stay (applyTerrain), and they keep their tiles.
    if (pinProtected(corners, kProtectMargin) == 0) {
        if (!inStroke_) dropLastUndo();  // nothing to paste: all of it is on protected tiles (a stroke keeps its step)
        return false;
    }
    const std::optional<ProtectedBefore> kept = protectedBefore();
    if (!isom_.apply(corners)) {
        if (!inStroke_) dropLastUndo();  // nothing changed (a stroke keeps its step)
        return false;
    }
    noteCorners(corners);
    std::string err;
    isom_.store(chk_, err);
    restoreProtected(kept);
    // Doodads and units after the terrain (tile regeneration rewrites MTXM).
    for (size_t k = 0; k < origins.size(); ++k) {
        const int opx = origins[k].first * 64, opy = origins[k].second * 32;
        for (const Doodad& d : terrainClip_.doodads)
            if (const DoodadType* t = doodadTypes_.find(d.id)) {
                int cx = opx + (flips[k].first ? -int16_t(d.x) : int16_t(d.x)), cy = opy + (flips[k].second ? -int16_t(d.y) : int16_t(d.y));
                if (cx < 0 || cy < 0 || cx >= width_ * 32 || cy >= height_ * 32) continue;
                int tx, ty;
                doodadOrigin(*t, cx, cy, tx, ty);
                bool onProtected = false;  // (a doodad's tiles go into MTXM: not over protected tiles)
                for (int y = ty; y < ty + int(t->height) && !onProtected; ++y)
                    for (int x = tx; x < tx + int(t->width) && !onProtected; ++x) onProtected = tileProtected(x, y);
                if (!onProtected) stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, d.owner, false);
            }
    }
    reloadTerrain();  // the unit check reads terrain_; the store and the doodads changed MTXM
    for (size_t k = 0; k < origins.size(); ++k) {
        const int opx = origins[k].first * 64, opy = origins[k].second * 32;
        for (Unit u : terrainClip_.units) {
            if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) break;
            int ux = opx + (flips[k].first ? -int16_t(u.x) : int16_t(u.x)), uy = opy + (flips[k].second ? -int16_t(u.y) : int16_t(u.y));
            if (ux < 0 || uy < 0 || ux >= width_ * 32 || uy >= height_ * 32) continue;
            u.x = uint16_t(ux), u.y = uint16_t(uy);
            std::optional<Unit> f = fitted(u, correct, units_);
            if (!f) continue;  // no spot where it fits: not pasted, as placing refuses
            f->serial = nextFreeSerial(units_);
            units_.push_back(*f);
        }
    }
    writeUnits(chk_, units_);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return true;
}

// --- Map properties --------------------------------------------------------------------------------

namespace {
uint16_t sprpString(const Chk& chk, int which) {
    const Section* s = chk.find("SPRP");
    return s && s->data.size() >= 4 ? uint16_t(s->data[size_t(which) * 2] | s->data[size_t(which) * 2 + 1] << 8) : 0;
}
}  // namespace

std::string Editor::scenarioName() const {
    const uint16_t id = sprpString(chk_, 0);
    return id ? strings_.get(id) : std::string();
}
std::string Editor::scenarioDescription() const {
    const uint16_t id = sprpString(chk_, 1);
    return id ? strings_.get(id) : std::string();
}

void Editor::setScenarioText(const std::string& name, const std::string& description) {
    if (name == scenarioName() && description == scenarioDescription()) return;
    beginEdit();
    uint16_t ids[2] = {sprpString(chk_, 0), sprpString(chk_, 1)};
    const std::string* texts[2] = {&name, &description};
    for (int i = 0; i < 2; ++i) {
        if (ids[i]) strings_.set(ids[i], *texts[i]);
        else if (!texts[i]->empty()) ids[i] = uint16_t(strings_.add(*texts[i]));
    }
    strings_.write(chk_);
    Bytes d;
    appendU16(d, ids[0]), appendU16(d, ids[1]);
    chk_.set("SPRP", std::move(d));
    commit(false);
}

// What a terrain is, the same in every tileset, for a change of tileset (Map properties): each terrain gets a role,
// and a terrain with no terrain of the same name in the new tileset goes to the new tileset's terrain of its role.
//   L  the lowest, not walkable: water, space, magma, tar, bottomless pit
//   G  ground: dirt, snow, platform, floor          H  high ground: high dirt, high snow, high platform, roof
//   V  ground cover: grass, jungle, sand dunes      W  high cover: high grass, high jungle, ...
//   R  rough: rocky ground, crevices, broken rock   P  paved: asphalt, ruins, crags, flagstones, plating
//   S  buildings: structure, temple, compound       T  high buildings: high temple, high compound, ...
//   M  mud: mud, dried mud, ice
// A role the new tileset does not have goes on down: T > W > H, W > H, S > P > G, and V, R, M > G.
// The roles are a first pass by name and look; tune them here. Index: the tileset (era & 7), then the terrain id - 1.
static char terrainRole(uint16_t era, uint16_t t) {
    static const char* const roles[8] = {
        "GHLVPRWSM",       // badlands: Dirt, High Dirt, Water, Grass, Asphalt, Rocky Ground, High Grass, Structure, Mud
        "LG-H---SMRPWSV",  // platform: Space, Platform, -, High Platform, -, -, -, Solar Array, Low Platform, Rusty Pit, Plating,
                           // High Plating, Elevated Catwalk, Dark Platform
        "RGHPPSL",         // installation: Substructure, Floor, Roof, Substructure Plating, Plating, Substructure Panels, Bottomless Pit
        "LGVPHWWR",        // ashworld: Magma, Dirt, Lava, Shale, High Dirt, High Lava, High Shale, Broken Rock
        "GHLVVRPSWWWTM",   // jungle: Dirt, High Dirt, Water, Jungle, Raised Jungle, Rocky Ground, Ruins, Temple, High Jungle,
                           // High Ruins, High Raised Jungle, High Temple, Mud
        "GHLVVRPSWWWTM",   // desert: Dirt, High Dirt, Tar, Sand Dunes, Sandy Sunken Pit, Rocky Ground, Crags, Compound, ...
        "GHMGLRVSHWLTR",   // ice: Snow, High Snow, Ice, Dirt, Water, Rocky Snow, Grass, Outpost, High Dirt, High Grass, High Water,
                           // High Outpost, Moguls
        "GHLVVRPSWWWTM",   // twilight: Dirt, High Dirt, Water, Crushed Rock, Sunken Ground, Crevices, Flagstones, Basilica, ...
    };
    const char* r = roles[era & 7];
    return t >= 1 && t <= std::strlen(r) ? r[t - 1] : '-';
}
// The terrain of `era` for an old terrain: the same name, else the first of its role (or of the roles under it).
static uint16_t migrateTerrain(const IsomTerrainTable& from, uint16_t fromEra, uint16_t t, const IsomTerrainTable& to, uint16_t toEra, uint16_t fill) {
    for (uint16_t n = 1; n <= to.terrainCount(); ++n)
        if (to.isTerrain(n) && std::strcmp(from.terrainName(t), to.terrainName(n)) == 0) return n;
    static const std::map<char, const char*> down = {{'T', "TWH"}, {'W', "WH"}, {'S', "SPG"}, {'P', "PG"}, {'V', "VG"}, {'R', "RG"},
                                                      {'M', "MG"}, {'H', "H"},  {'G', "G"},   {'L', "L"}};
    const auto it = down.find(terrainRole(fromEra, t));
    if (it == down.end()) return fill;
    for (const char* role = it->second; *role; ++role)
        for (uint16_t n = 1; n <= to.terrainCount(); ++n)
            if (to.isTerrain(n) && terrainRole(toEra, n) == *role) return n;
    return fill;
}

std::vector<uint16_t> Editor::tilesetTerrainMap(uint16_t from, uint16_t to, uint16_t fill) {
    const IsomTerrainTable *a = IsomTerrainTable::forEra(from), *b = IsomTerrainTable::forEra(to);
    std::vector<uint16_t> out;
    if (!a || !b) return out;
    out.assign(a->terrainCount() + 1u, 0);
    for (uint16_t t = 1; t <= a->terrainCount(); ++t)
        if (a->isTerrain(t)) out[t] = migrateTerrain(*a, from, t, *b, to, fill);
    return out;
}

void Editor::resizeShift(int& shiftX, int& shiftY) {
    const int dx = shiftX >= 0 ? shiftX / 2 : -((-shiftX + 1) / 2);
    if ((dx + shiftY) & 1) shiftY -= 1;
    shiftX = dx * 2;
}

bool Editor::resizeMap(uint16_t width, uint16_t height, uint16_t era, int shiftX, int shiftY, uint16_t fill, std::string& error) {
    if (!isomOk_) return error = "the map's terrain has no ISOM data, so the size and tileset cannot change", false;
    if (width < 16 || height < 16 || width > 1024 || height > 1024) return error = "the size must be 16 to 1024 tiles", false;
    const IsomTerrainTable* oldTable = IsomTerrainTable::forEra(era_);
    const IsomTerrainTable* newTable = IsomTerrainTable::forEra(era);
    if (!oldTable || !newTable) return error = "unknown tileset", false;
    if (!newTable->isTerrain(fill)) return error = "the fill terrain is not one of the tileset's", false;
    // The shift in corners: x in 64 px steps, y in 32 px steps, and x + y even so corners stay corners.
    resizeShift(shiftX, shiftY);
    const int dx = shiftX / 2, dy = shiftY;
    const int px = dx * 64, py = dy * 32;
    // Each old terrain: the new tileset's terrain of the same name, else of the same role (terrainRole), else the fill.
    std::vector<uint16_t> mapTo(oldTable->terrainCount() + 1u, fill);
    for (uint16_t t = 1; t <= oldTable->terrainCount(); ++t)
        if (oldTable->isTerrain(t)) mapTo[t] = migrateTerrain(*oldTable, era_, t, *newTable, era, fill);
    std::vector<CornerValue> corners;
    for (int y = -1; y <= isom_.rectRows() + 1; ++y)
        for (int x = -1; x <= isom_.rectCols() + 1; ++x)
            if (isom_.isCorner(x, y)) {
                const uint16_t t = isom_.terrainAt(x, y);
                // (a mod's terrain: itself in the same tileset)
                const bool own = era == era_ && modTable_ && modTable_->isTerrain(t) && t >= mapTo.size();
                corners.push_back({x + dx, y + dy, own ? t : t < mapTo.size() ? mapTo[t] : fill});
            }
    const std::vector<Doodad> oldDoodads = doodads_;
    const bool keepDoodads = era == era_;  // before reload() changes era_
    const int oldWidth = width_, oldHeight = height_;
    const std::optional<ProtectedBefore> kept = protectedBefore();
    const std::vector<uint8_t> oldFog = fogMask();
    std::vector<MapSprite> sprites;  // the sprites that are not doodads' (the doodads bring theirs again)
    for (const MapSprite& s : sprites_) {
        bool overlay = false;
        for (const Doodad& d : oldDoodads)
            if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlayIs(s) && d.x == s.x && d.y == s.y) overlay = true;
        if (!overlay) sprites.push_back(s);
    }
    const int maxX = width * 32, maxY = height * 32;
    auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < maxX && y < maxY; };

    beginEdit();
    std::string err;
    // The same tileset: the terrain core resizes as ScmDraft does (the terrain moved, the new ground filled, the edges
    // between them made; the tiles that stay keep theirs). MTXM is TILE again: the doodads are placed again below.
    // Else (a new tileset, or a rect no tile fits): the terrain is made again from its corners (below).
    bool viaCore = useCore() && era == era_ && core_.load(chk_, tileset_, err) && core_.resize(width, height, dx * 2, dy, fill) &&
                   !core_.untileable();
    if (viaCore) {
        core_.store(chk_);
        chk_.set("MTXM", chk_.effective("TILE"));
    }
    IsomGrid fresh;
    Tileset otherTileset;  // (a new tileset's tiles: its CV5)
    const bool tilesetReady = viaCore || era == era_ || otherTileset.load(data_, era, err);
    if (!viaCore && (!tilesetReady || !fresh.create(chk_, width, height, era, fill, era == era_ ? tileset_ : otherTileset, err))) {
        {
            chk_ = restore(undo_.back());  // as before (inside a stroke: as before the stroke)
            if (!inStroke_) dropLastUndo();
            reload();
        }
        return error = err, false;
    }
    {
        // The fog of war moves with the terrain; the new tiles are unexplored for all players.
        Bytes mask(size_t(width) * height, 0xFF);
        for (int y = 0; y < oldHeight; ++y)
            for (int x = 0; x < oldWidth; ++x)
                if (const int nx = x + dx * 2, ny = y + dy; nx >= 0 && ny >= 0 && nx < int(width) && ny < int(height))
                    mask[size_t(ny) * width + size_t(nx)] = oldFog[size_t(y) * size_t(oldWidth) + size_t(x)];
        chk_.set("MASK", std::move(mask));
    }
    std::vector<Unit> units;
    for (Unit u : units_)
        if (inside(u.x + px, u.y + py)) u.x = uint16_t(u.x + px), u.y = uint16_t(u.y + py), units.push_back(u);
    writeUnits(chk_, units);
    std::vector<MapSprite> keptSprites;
    for (MapSprite s : sprites)
        if (inside(s.x + px, s.y + py)) s.x = uint16_t(s.x + px), s.y = uint16_t(s.y + py), keptSprites.push_back(s);
    writeSprites(chk_, keptSprites);
    writeDoodads(chk_, {});
    // Locations move too and stay on the map; the last one ("Anywhere") is the whole map.
    std::vector<Location> locs = locations_;
    auto clampX = [&](int v) { return uint32_t(std::clamp(v, 0, maxX)); };
    auto clampY = [&](int v) { return uint32_t(std::clamp(v, 0, maxY)); };
    for (size_t i = 0; i < locs.size(); ++i) {
        Location& l = locs[i];
        if (!l.used()) continue;
        if (i == 63) {
            l.left = l.top = 0, l.right = uint32_t(maxX), l.bottom = uint32_t(maxY);
            continue;
        }
        l.left = clampX(int(l.left) + px), l.right = clampX(int(l.right) + px), l.top = clampY(int(l.top) + py), l.bottom = clampY(int(l.bottom) + py);
    }
    writeLocations(chk_, locs);
    reload();  // the new tileset, terrain and doodad types
    std::erase_if(corners, [&](const CornerValue& c) { return !isom_.isCorner(c.x, c.y); });
    if (!viaCore && (!isom_.apply(corners) || !isom_.store(chk_, err))) {
        {
            chk_ = restore(undo_.back());  // as before (inside a stroke: as before the stroke)
            if (!inStroke_) dropLastUndo();
            reload();
        }
        return error = err.empty() ? "the terrain does not fit the new tileset" : err, false;
    }
    // The doodads again, moved with the map, only when the tileset stays: a doodad id is another doodad (or none) in
    // another tileset, so a change of tileset leaves the map without doodads.
    if (keepDoodads)
        for (const Doodad& d : oldDoodads)
            if (const DoodadType* t = doodadTypes_.find(d.id)) {
                int tx, ty;
                doodadOrigin(*t, d.x + px, d.y + py, tx, ty);
                stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, d.owner, false);
            }
    selection_.clear();
    selectLocation(-1);
    reload();
    // The protected tiles move with the terrain; a new tileset has other tiles: none stays protected.
    if (keepDoodads) keepProtectedMoved(kept, oldWidth, oldHeight, dx * 2, dy);
    else setProtectedTiles({});
    commit(true);
    return true;
}

// --- Units -----------------------------------------------------------------------------------------

PlacementContext Editor::placementContext(const std::vector<Unit>* units) const {
    return PlacementContext{width_, height_, &terrain_, &tileset_, &types_, units ? units : &units_, allowStacking_, resourceDistance_};
}

Rect Editor::unitBox(const Unit& u) const {
    if (u.type >= types_.size()) return {u.x - 8, u.y - 8, u.x + 8, u.y + 8};
    const UnitType& t = types_[u.type];
    if (t.is(UnitFlag::Building))
        return {u.x - t.placementWidth / 2, u.y - t.placementHeight / 2, u.x - t.placementWidth / 2 + t.placementWidth,
                u.y - t.placementHeight / 2 + t.placementHeight};
    return {u.x - t.sizeLeft, u.y - t.sizeUp, u.x + t.sizeRight + 1, u.y + t.sizeDown + 1};
}

std::optional<std::pair<uint16_t, uint16_t>> Editor::findValidPosition(const Unit& unit, int radius,
                                                                        const std::vector<Unit>* units) const {
    if (unit.type >= types_.size()) return std::nullopt;
    const UnitType& t = types_[unit.type];
    const bool building = t.is(UnitFlag::Building);
    const int step = building ? 32 : 8;
    Unit u = unit;
    uint16_t sx = unit.x, sy = unit.y;
    snapToGrid(t, sx, sy);
    // (only the units near the spots tried can block them: within the radius, a step and the reach of a check of each)
    const NearUnits near = unitsNear(units ? *units : units_, Rect{sx, sy, sx, sy}, radius + step + 32 + 2 * types_.boxReach() + 96 + 2);
    PlacementContext ctx = placementContext(&near.units);
    const int maxX = width_ * 32 - 1, maxY = height_ * 32 - 1;
    // Rings of increasing Chebyshev radius; within a ring, nearest first.
    for (int r = 0; r * step <= radius; ++r) {
        std::vector<std::pair<int, std::pair<int, int>>> ring;
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                int x = sx + dx * step, y = sy + dy * step;
                if (x < 0 || y < 0 || x > maxX || y > maxY) continue;
                ring.push_back({dx * dx + dy * dy, {x, y}});
            }
        std::sort(ring.begin(), ring.end());
        for (const auto& [d, p] : ring) {
            u.x = uint16_t(p.first);
            u.y = uint16_t(p.second);
            snapToGrid(t, u.x, u.y);  // (a building, while building snap is on)
            if (placementOk(ctx, u)) return std::make_pair(u.x, u.y);
        }
    }
    return std::nullopt;
}

uint32_t Editor::nextFreeSerial(const std::vector<Unit>& units) const { return nextSerial(units); }

Unit Editor::correctedOrSame(Unit u, bool correct, const std::vector<Unit>& against) const {
    if (!correct || allowIllegalUnits_) return u;
    if (placementOk(placementContext(&against), u)) return u;
    if (auto p = findValidPosition(u, 320, &against)) u.x = p->first, u.y = p->second;
    return u;
}

std::optional<Unit> Editor::fitted(Unit u, bool correct, const std::vector<Unit>& against) const {
    if (allowIllegalUnits_ || placementOk(placementContext(&against), u)) return u;
    if (!correct) return std::nullopt;
    auto p = findValidPosition(u, 320, &against);
    if (!p) return std::nullopt;
    u.x = p->first, u.y = p->second;
    return u;
}

bool Editor::staysNeutral(uint16_t type) const {
    if (type >= types_.size()) return true;
    const UnitType& t = types_[type];
    if (t.availability & UnitAvail::NonNeutral) return false;
    const bool race = (t.groupFlags & (UnitGroup::Zerg | UnitGroup::Terran | UnitGroup::Protoss)) != 0;
    return t.is(UnitFlag::ResourceContainer) || ((t.groupFlags & UnitGroup::Neutral) && !race);
}

int Editor::setClipboardOwner(uint8_t owner) {
    int n = 0;
    for (Unit& u : clipboard_)
        if (u.owner != owner && !staysNeutral(u.type)) u.owner = owner, u.validProps = uint16_t(u.validProps | UnitProp::Owner), ++n;
    return n;
}

int Editor::setSelectionOwner(uint8_t owner) {
    std::vector<int> targets;
    for (int i : selection_)
        if (i >= 0 && i < int(units_.size()) && units_[i].owner != owner && !staysNeutral(units_[i].type)) targets.push_back(i);
    if (targets.empty()) return 0;
    beginEdit();
    for (int i : targets) units_[i].owner = owner, units_[i].validProps = uint16_t(units_[i].validProps | UnitProp::Owner);
    writeUnits(chk_, units_);
    commit(false);
    return int(targets.size());
}

int Editor::updateUnits(const std::vector<int>& indices, const std::function<void(Unit&)>& change) {
    std::vector<std::pair<int, Unit>> changed;
    for (int i : indices) {
        if (i < 0 || i >= int(units_.size())) continue;
        Unit u = units_[i];
        change(u);
        Bytes a, b;
        u.encode(a), units_[i].encode(b);
        if (a != b) changed.push_back({i, u});
    }
    if (changed.empty()) return 0;
    beginEdit();
    for (const auto& [i, u] : changed) units_[i] = u;
    fixAddonLinks();  // a building moved or replaced by a type that takes no such add-on: no link
    writeUnits(chk_, units_);
    commit(false);
    return int(changed.size());
}

int Editor::randomizeMineralFields(uint32_t seed) {
    std::vector<int> targets;
    for (int i : selection_)
        if (i >= 0 && i < int(units_.size()) && units_[size_t(i)].type >= 176 && units_[size_t(i)].type <= 178 && size_t(178) < types_.size()) targets.push_back(i);
    if (targets.empty()) return 0;
    beginEdit();
    uint32_t s = seed ? seed : 1;
    for (int i : targets) {
        s = s * 1664525u + 1013904223u;
        units_[size_t(i)].type = uint16_t(176 + (s >> 16) % 3);
    }
    writeUnits(chk_, units_);
    commit(false);
    return int(targets.size());
}

int Editor::replaceUnits(uint16_t from, uint16_t to, bool selectionOnly) {
    if (from >= types_.size() || to >= types_.size() || from == to) return 0;
    std::vector<int> targets;
    for (int i = 0; i < int(units_.size()); ++i)
        if (units_[i].type == from && (!selectionOnly || isSelected(i))) targets.push_back(i);
    if (targets.empty()) return 0;
    beginEdit();
    const UnitType& t = types_[to];
    std::vector<bool> isTarget(units_.size(), false);
    for (int i : targets) isTarget[i] = true;
    std::vector<Unit> against;
    for (size_t i = 0; i < units_.size(); ++i)
        if (!isTarget[i]) against.push_back(units_[i]);
    for (int i : targets) {
        const Unit& old = units_[i];
        Unit u = makeUnit(t, (t.availability & UnitAvail::NonNeutral) ? old.owner : uint8_t(11), old.x, old.y);
        u.serial = old.serial;
        u.hitPoints = old.hitPoints, u.shields = old.shields, u.energy = old.energy;
        u.state = old.state & u.validState;
        if (t.is(UnitFlag::ResourceContainer) && old.resources) u.resources = old.resources;
        snapToGrid(t, u.x, u.y);
        u = correctedOrSame(u, true, against);
        units_[i] = u;
        against.push_back(u);
    }
    fixAddonLinks();  // a building moved or replaced by a type that takes no such add-on: no link
    writeUnits(chk_, units_);
    commit(false);
    return int(targets.size());
}

int Editor::spraySprites(const std::vector<uint16_t>& ids, uint8_t owner, float x, float y, int radius, int count, uint32_t seed, int gw, int gh, int ox, int oy,
                          const std::vector<uint16_t>& flags) {
    if (ids.empty() || count <= 0) return 0;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    const float r = float(radius);
    std::vector<ItemAt> items;  // (one write of the list for the spray: a large brush places hundreds)
    for (int k = 0; k < count; ++k) {
        const float a = unit(rng) * 6.2831853f, d = r * std::sqrt(unit(rng));
        const size_t pick = size_t(rng() % ids.size());
        const uint16_t id = ids[pick], f = pick < flags.size() ? flags[pick] : SpriteFlag::DrawAsSprite;
        for (auto [px, py] : symmetricPoints(snapOnMap(x + d * std::cos(a), gw, ox, width_ * 32), snapOnMap(y + d * std::sin(a), gh, oy, height_ * 32)))
            items.push_back({id, px, py, owner, f});
    }
    return placeSprites(items);
}

int Editor::sprayUnits(const std::vector<uint16_t>& types, uint8_t owner, int x, int y, int radius, int count, uint32_t seed) {
    if (types.empty() || count <= 0) return 0;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> unit(-1, 1);
    std::vector<std::pair<int, int>> points;
    std::vector<uint16_t> kinds;  // (each point's type, drawn before it, as the spray always did: a seed gives the same units)
    for (int i = 0; i < count; ++i) {
        const uint16_t type = types[rng() % types.size()];
        if (type >= types_.size()) continue;
        double dx, dy;
        do dx = unit(rng), dy = unit(rng);
        while (dx * dx + dy * dy > 1);
        points.push_back({int(x + dx * radius), int(y + dy * radius)}), kinds.push_back(type);
    }
    return sprayUnitsAt(types, owner, points, seed, &kinds);
}

int Editor::sprayUnitsAt(const std::vector<uint16_t>& types, uint8_t owner, const std::vector<std::pair<int, int>>& points, uint32_t seed,
                         const std::vector<uint16_t>* typeOfPoint) {
    if (types.empty() || points.empty()) return 0;
    std::mt19937 rng(seed);
    std::vector<Unit> added;
    std::vector<Unit> all = units_;
    SerialCounter serials(all);
    for (size_t i = 0; i < points.size(); ++i) {
        const auto [x, y] = points[i];
        uint16_t type = typeOfPoint && i < typeOfPoint->size() ? (*typeOfPoint)[i] : types[rng() % types.size()];
        if (type >= types_.size()) continue;
        const UnitType& t = types_[type];
        for (auto [px, py] : symmetricPoints(x, y)) {
            if (unitLimit_ > 0 && int(all.size()) >= unitLimit_) break;
            if (px < 0 || py < 0 || px >= width_ * 32 || py >= height_ * 32) continue;
            uint16_t ux = uint16_t(px), uy = uint16_t(py);
            snapToGrid(t, ux, uy);
            uint8_t who = (t.availability & UnitAvail::NonNeutral) ? owner : uint8_t(11);
            Unit u = makeUnit(t, who, ux, uy);
            if (!allowIllegalUnits_ && !placementOk(placementContext(&all), u)) continue;  // only valid spots
            u.serial = serials.take();
            all.push_back(u);
            added.push_back(u);
        }
    }
    if (added.empty()) return 0;
    beginEdit();
    selection_.clear();
    for (const Unit& u : added) {
        units_.push_back(u);
        selection_.push_back(int(units_.size()) - 1);
    }
    writeUnits(chk_, units_);
    commit(false);
    return int(added.size());
}

int Editor::placeMapRevealers(const std::vector<uint8_t>& owners, int spacingTiles) {
    if (spacingTiles < 1 || owners.empty() || kMapRevealerUnit >= types_.size()) return 0;
    const UnitType& t = types_[kMapRevealerUnit];
    // The middle of each square of the grid, the last one clamped to the map's edge (the revealer's sight is 10 tiles, so
    // squares of 8 tiles leave no gap: the farthest point of a square is 5.7 tiles from its middle).
    const int cell = spacingTiles * 32;
    auto centers = [cell](int tiles) {
        std::vector<int> out;
        for (int c = 0; c < tiles * 32; c += cell) out.push_back(std::min(c + cell / 2, tiles * 32 - 1));
        return out;
    };
    const std::vector<int> xs = centers(width_), ys = centers(height_);
    // The revealers the map has: a player's place that has one is skipped (the key: owner, x, y).
    auto key = [](int owner, int x, int y) { return (uint64_t(owner) << 32) | (uint64_t(uint16_t(x)) << 16) | uint16_t(y); };
    std::set<uint64_t> have;
    for (const Unit& u : units_)
        if (u.type == kMapRevealerUnit) have.insert(key(u.owner, u.x, u.y));
    std::vector<Unit> all = units_;
    SerialCounter serials(all);
    std::vector<Unit> added;
    for (uint8_t owner : owners) {
        if (owner > 7) continue;  // Player 1 to Player 8
        for (int y : ys)
            for (int x : xs) {
                if (unitLimit_ > 0 && int(all.size()) >= unitLimit_) break;
                if (!have.insert(key(owner, x, y)).second) continue;
                Unit u = makeUnit(t, owner, uint16_t(x), uint16_t(y));
                u.serial = serials.take();
                all.push_back(u);
                added.push_back(u);
            }
    }
    if (added.empty()) return 0;
    beginEdit();
    units_.insert(units_.end(), added.begin(), added.end());
    writeUnits(chk_, units_);
    commit(false);
    return int(added.size());
}

void Editor::setStartLocationsHidden(bool hidden) {
    if (startsHidden_ == hidden) return;
    startsHidden_ = hidden;
    if (hidden) selection_.erase(std::remove_if(selection_.begin(), selection_.end(), [this](int i) { return !pickable(i); }), selection_.end());
    revision_ = nextRevision();
}

void Editor::setMapRevealersHidden(bool hidden) {
    if (revealersHidden_ == hidden) return;
    revealersHidden_ = hidden;
    if (hidden) selection_.erase(std::remove_if(selection_.begin(), selection_.end(), [this](int i) { return !pickable(i); }), selection_.end());
    revision_ = nextRevision();
}

namespace {
constexpr uint16_t kNydusCanalUnit = 134;  // units.dat id of Zerg Nydus Canal
}

bool Editor::canLinkUnits(int a, int b) const {
    const int n = int(units_.size());
    if (a == b || a < 0 || b < 0 || a >= n || b >= n) return false;
    const Unit& ua = units_[size_t(a)];
    const Unit& ub = units_[size_t(b)];
    if (ua.relatedSerial || ub.relatedSerial) return false;  // linked already
    if (ua.type == kNydusCanalUnit && ub.type == kNydusCanalUnit) return true;
    auto addonOf = [&](const Unit& add, const Unit& bld) {
        const int pt = addonParent(add.type);
        return pt >= 0 && pt == int(bld.type) && bld.owner == add.owner;
    };
    return addonOf(ua, ub) || addonOf(ub, ua);
}

bool Editor::linkUnits(int a, int b) {
    if (!canLinkUnits(a, b)) return false;
    const uint16_t bit = units_[size_t(a)].type == kNydusCanalUnit ? UnitLink::Nydus : UnitLink::Addon;
    beginEdit();
    // (A serial of 0 means "no link" to the links: such a unit gets a serial first.)
    if (!units_[size_t(a)].serial) units_[size_t(a)].serial = nextFreeSerial(units_);
    if (!units_[size_t(b)].serial) units_[size_t(b)].serial = nextFreeSerial(units_);
    Unit& ua = units_[size_t(a)];
    Unit& ub = units_[size_t(b)];
    ua.links |= bit, ua.relatedSerial = ub.serial;
    ub.links |= bit, ub.relatedSerial = ua.serial;
    writeUnits(chk_, units_);
    commit(false);
    return true;
}

int Editor::linkedUnit(int unit) const {
    if (unit < 0 || unit >= int(units_.size()) || !units_[size_t(unit)].relatedSerial) return -1;
    const uint32_t serial = units_[size_t(unit)].relatedSerial;
    for (int i = 0; i < int(units_.size()); ++i)
        if (units_[size_t(i)].serial == serial) return i;
    return -1;
}

int Editor::moveUnits(const std::vector<int>& indices, int target) {
    const int n = int(units_.size());
    std::vector<bool> moved(size_t(n), false);
    int count = 0;
    for (int i : indices)
        if (i >= 0 && i < n && !moved[size_t(i)]) moved[size_t(i)] = true, ++count;
    if (!count) return 0;
    target = std::clamp(target, 0, n);
    // The new newOrder: the others in their newOrder, the moved ones (in their newOrder) where `target` was.
    std::vector<int> newOrder;
    newOrder.reserve(size_t(n));
    for (int i = 0; i <= n; ++i) {
        if (i == target)
            for (int k = 0; k < n; ++k)
                if (moved[size_t(k)]) newOrder.push_back(k);
        if (i < n && !moved[size_t(i)]) newOrder.push_back(i);
    }
    if (std::is_sorted(newOrder.begin(), newOrder.end())) return 0;  // the order stays
    std::vector<int> newIndex(size_t(n), 0);
    for (int k = 0; k < n; ++k) newIndex[size_t(newOrder[size_t(k)])] = k;
    beginEdit();
    std::vector<Unit> out;
    out.reserve(size_t(n));
    for (int k = 0; k < n; ++k) out.push_back(units_[size_t(newOrder[size_t(k)])]);
    units_ = std::move(out);
    for (int& s : selection_)
        if (s >= 0 && s < n) s = newIndex[size_t(s)];
    writeUnits(chk_, units_);
    commit(false);
    return count;
}

int Editor::removeMapRevealers() {
    std::vector<int> newIndex(units_.size(), -1);  // each unit's index after the removal (-1: removed)
    int kept = 0, removed = 0;
    for (size_t i = 0; i < units_.size(); ++i) {
        if (units_[i].type == kMapRevealerUnit) ++removed;
        else newIndex[i] = kept++;
    }
    if (!removed) return 0;
    beginEdit();
    std::vector<Unit> out;
    out.reserve(size_t(kept));
    for (size_t i = 0; i < units_.size(); ++i)
        if (newIndex[i] >= 0) out.push_back(units_[i]);
    units_ = std::move(out);
    std::vector<int> sel;  // the selection stays on the units that are left
    for (int i : selection_)
        if (i >= 0 && i < int(newIndex.size()) && newIndex[size_t(i)] >= 0) sel.push_back(newIndex[size_t(i)]);
    selection_ = std::move(sel);
    writeUnits(chk_, units_);
    commit(false);
    return removed;
}

PlaceResult Editor::placeUnit(uint16_t type, uint8_t owner, int x, int y, bool correct) {
    PlaceResult r;
    if (type >= types_.size()) {
        r.issues.push_back(PlacementIssue::BadType);
        return r;
    }
    if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) {
        r.issues.push_back(PlacementIssue::UnitLimit);
        return r;
    }
    const UnitType& t = types_[type];
    // One start location for each player (setManyStartLocations off): the player's start location moves to the new spot.
    // It does not block its new spot, and the symmetry makes no copies (they would move it again).
    const bool oneStart = type == 214 /* Start Location */ && !manyStartLocations_;
    int oldStart = -1;
    for (int i = 0; oneStart && oldStart < 0 && i < int(units_.size()); ++i)
        if (units_[size_t(i)].type == type && units_[size_t(i)].owner == owner) oldStart = i;
    std::vector<Unit> others;
    if (oldStart >= 0) others = units_, others.erase(others.begin() + oldStart);
    const std::vector<Unit>* against = oldStart >= 0 ? &others : nullptr;
    uint16_t ux = uint16_t(std::clamp(x, 0, width_ * 32 - 1)), uy = uint16_t(std::clamp(y, 0, height_ * 32 - 1));
    snapToGrid(t, ux, uy);
    // A Terran add-on near its building (same owner, no add-on yet) goes on it, linked to it (GitHub #129).
    int parent = -1;
    if (const int pt = addonParent(type); pt >= 0) {
        int best = 96 * 96 + 1;  // within 3 tiles of the click
        for (int i = 0; i < int(units_.size()); ++i) {
            const Unit& b = units_[size_t(i)];
            if (b.type != pt || b.owner != owner || (b.state & UnitState::InTransit)) continue;
            const bool taken = std::any_of(units_.begin(), units_.end(), [&](const Unit& o) {
                return o.relatedSerial == b.serial && (o.links & UnitLink::Addon) && addonParent(o.type) >= 0;
            });
            if (taken) continue;
            const auto [sx, sy] = addonSpot(types_[pt], b, t);
            const int d = (sx - x) * (sx - x) + (sy - y) * (sy - y);
            if (d < best && sx >= 0 && sy >= 0 && sx < width_ * 32 && sy < height_ * 32) best = d, parent = i, ux = uint16_t(sx), uy = uint16_t(sy);
        }
    }
    r.unit = makeUnit(t, owner, ux, uy);
    r.unit.serial = nextFreeSerial(units_);
    if (!allowIllegalUnits_) r.issues = checkPlacement(placementContext(against), r.unit);
    if (!r.issues.empty()) {
        if (!correct) return r;
        auto p = findValidPosition(r.unit, 320, against);
        if (!p) return r;  // nowhere valid nearby: refuse with the original issues
        r.unit.x = p->first, r.unit.y = p->second;
        parent = -1;  // moved off the building's add-on spot: not linked
    }
    beginEdit();
    if (parent >= 0) {  // both point at each other, as StarEdit writes them
        Unit& b = units_[size_t(parent)];
        r.unit.links |= UnitLink::Addon, r.unit.relatedSerial = b.serial;
        b.links |= UnitLink::Addon, b.relatedSerial = r.unit.serial;
    }
    if (oldStart >= 0) units_.erase(units_.begin() + oldStart), r.movedStart = true;
    units_.push_back(r.unit);
    r.index = int(units_.size()) - 1;
    r.placed = true;
    selection_ = {r.index};
    // Mirror images (symmetry), each corrected or skipped if there is no valid spot.
    auto pts = oneStart ? std::vector<std::pair<int, int>>{} : symmetricPoints(x, y);
    for (size_t k = 1; k < pts.size(); ++k) {
        if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) break;
        uint16_t mx = uint16_t(std::clamp(pts[k].first, 0, width_ * 32 - 1)), my = uint16_t(std::clamp(pts[k].second, 0, height_ * 32 - 1));
        snapToGrid(t, mx, my);
        Unit m = makeUnit(t, owner, mx, my);
        if (!allowIllegalUnits_ && !checkPlacement(placementContext(), m).empty()) {
            if (!correct) continue;
            auto p = findValidPosition(m);
            if (!p) continue;
            m.x = p->first, m.y = p->second;
        }
        m.serial = nextFreeSerial(units_);
        units_.push_back(m);
        selection_.push_back(int(units_.size()) - 1);
    }
    writeUnits(chk_, units_);
    commit(false);
    return r;
}

int Editor::unitAt(int x, int y) const {
    int best = -1;
    int bestArea = 1 << 30;
    for (int i = int(units_.size()) - 1; i >= 0; --i) {
        if (!pickable(i)) continue;
        Rect b = unitBox(units_[i]);
        if (!b.contains(x, y)) continue;
        int area = (b.right - b.left) * (b.bottom - b.top);  // prefer the smallest (unit on top of a building)
        if (area < bestArea) best = i, bestArea = area;
    }
    return best;
}

std::vector<int> Editor::unitsAt(int x, int y) const {
    std::vector<std::pair<int, int>> hits;  // (the box's area, the unit)
    for (int i = int(units_.size()) - 1; i >= 0; --i) {
        if (!pickable(i)) continue;
        const Rect b = unitBox(units_[size_t(i)]);
        if (b.contains(x, y)) hits.push_back({(b.right - b.left) * (b.bottom - b.top), i});
    }
    // The smallest box first (a unit on top of a building), then the unit placed last (as unitAt).
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<int> out;
    out.reserve(hits.size());
    for (const auto& h : hits) out.push_back(h.second);
    return out;
}

// --- Doodads ---------------------------------------------------------------------------------------

void Editor::doodadOrigin(const DoodadType& t, int x, int y, int& tileX, int& tileY) const {
    tileX = int(std::lround((x - t.width * 16) / 32.0));
    tileY = int(std::lround((y - t.height * 16) / 32.0));
}

// Two doodads overlap only where both have a tile: the empty corners of a ramp or cliff piece take the next piece (a
// test of the rectangles refused the next segment of a ramp, Discord 2026-10-14). A doodad with no tile at all (only
// its sprite) takes its whole rectangle.
bool Editor::doodadOverlaps(const DoodadType& t, int tileX, int tileY) const {
    auto tile = [&](const DoodadType& k, int c, int r) {
        const size_t g = size_t(k.firstGroup) + size_t(r);
        return g < tileset_.groups.size() && size_t(c) < tileset_.groups[g].megatiles.size() && tileset_.groups[g].megatiles[size_t(c)] != 0;
    };
    auto hasTiles = [&](const DoodadType& k) {
        for (int r = 0; r < k.height; ++r)
            for (int c = 0; c < k.width; ++c)
                if (tile(k, c, r)) return true;
        return false;
    };
    const bool tTiles = hasTiles(t);
    auto solid = [&](const DoodadType& k, bool kTiles, int c, int r) { return !kTiles || tile(k, c, r); };
    for (const Doodad& d : doodads_) {
        const DoodadType* o = doodadTypes_.find(d.id);
        if (!o) continue;
        int ox = doodadTileStart(int(d.x), o->width), oy = doodadTileStart(int(d.y), o->height);
        const int x0 = std::max(tileX, ox), x1 = std::min(tileX + int(t.width), ox + int(o->width));
        const int y0 = std::max(tileY, oy), y1 = std::min(tileY + int(t.height), oy + int(o->height));
        if (x0 >= x1 || y0 >= y1) continue;
        const bool oTiles = hasTiles(*o);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (solid(t, tTiles, x - tileX, y - tileY) && solid(*o, oTiles, x - ox, y - oy)) return true;
    }
    return false;
}

std::optional<std::pair<int, int>> Editor::nearestDoodadFit(uint16_t id, int x, int y, bool checkTerrain, int radiusTiles) const {
    const DoodadType* t = doodadTypes_.find(id);
    if (!t) return std::nullopt;
    int tx, ty;
    doodadOrigin(*t, x, y, tx, ty);
    std::vector<std::pair<int, int>> offsets;  // nearest first
    for (int dy = -radiusTiles; dy <= radiusTiles; ++dy)
        for (int dx = -radiusTiles; dx <= radiusTiles; ++dx)
            if (dx * dx + dy * dy <= radiusTiles * radiusTiles) offsets.push_back({dx, dy});
    std::stable_sort(offsets.begin(), offsets.end(),
                     [](const auto& a, const auto& b) { return a.first * a.first + a.second * a.second < b.first * b.first + b.second * b.second; });
    for (auto [dx, dy] : offsets)
        if (!doodadOverlaps(*t, tx + dx, ty + dy) && doodadFits(chk_, *t, tx + dx, ty + dy, checkTerrain))
            return std::pair<int, int>{(tx + dx) * 32 + t->width * 16, (ty + dy) * 32 + t->height * 16};
    return std::nullopt;
}

bool Editor::doodadScatterFits(const DoodadType& t, int tx, int ty, const std::vector<std::array<uint16_t, 2>>& terrains,
                               const TerrainLayer& under) const {
    auto terrainsOf = [&](uint16_t g) { return g < terrains.size() ? terrains[g] : std::array<uint16_t, 2>{0, 0}; };
    // The doodad's own terrains: those of the groups its cells need.
    std::vector<uint16_t> home;
    for (uint16_t need : t.required)
        if (need)
            for (uint16_t k : terrainsOf(need))
                if (k && std::find(home.begin(), home.end(), k) == home.end()) home.push_back(k);
    const bool needsNone = std::all_of(t.required.begin(), t.required.end(), [](uint16_t g) { return g == 0; });
    if (!needsNone && home.empty()) return true;  // (groups of no known terrain: dddata.bin alone decides)
    // A doodad that needs no group: the terrain that its palette group is named after, when there is one (Jungle's
    // "Jungle" grass on Jungle, not on Water); else the terrain under its first cell.
    if (needsNone && t.groupString)
        if (const IsomTerrainTable* table = IsomTerrainTable::forEra(era_)) {
            const std::string& group = types_.statText(t.groupString - 1);
            for (uint16_t i = 1; i <= table->terrainCount() && home.empty(); ++i)
                if (table->isTerrain(i) && group == table->terrainName(i)) home.push_back(i);
        }
    for (int r = 0; r < t.height; ++r)
        for (int c = 0; c < t.width; ++c) {
            const size_t cell = size_t(r) * t.width + size_t(c);
            if (cell < t.required.size() && t.required[cell] && (r > 0 || t.height == 1)) continue;  // (doodadFits checks it)
            const int x = tx + c, y = ty + r;
            if (x < 0 || y < 0 || x >= under.width || y >= under.height) return false;
            const std::array<uint16_t, 2> k = terrainsOf(uint16_t(under.tiles[size_t(y) * under.width + size_t(x)] >> 4));
            if (!k[0]) return false;  // a tile of no terrain (a doodad's, or one that Isometric never places)
            if (needsNone) {  // one terrain under all of it: that of its first cell, and no edge
                if (k[1]) return false;
                if (home.empty()) home.push_back(k[0]);
                else if (k[0] != home[0]) return false;
                continue;
            }
            for (uint16_t one : k)
                if (one && std::find(home.begin(), home.end(), one) == home.end()) return false;
        }
    return true;
}

int Editor::sprayDoodads(const std::vector<uint16_t>& ids, int x, int y, int radius, int count, uint32_t seed, bool checkTerrain) {
    if (ids.empty() || count <= 0) return 0;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> unit(-1, 1);
    std::vector<std::pair<int, int>> points;
    std::vector<uint16_t> kinds;  // (each point's doodad, drawn before it, as the spray always did: a seed gives the same doodads)
    for (int i = 0; i < count; ++i) {
        const uint16_t id = ids[rng() % ids.size()];
        if (!doodadTypes_.find(id)) continue;
        double dx, dy;
        do dx = unit(rng), dy = unit(rng);
        while (dx * dx + dy * dy > 1);
        points.push_back({int(x + dx * radius), int(y + dy * radius)}), kinds.push_back(id);
    }
    return sprayDoodadsAt(ids, points, seed, checkTerrain, &kinds);
}

int Editor::sprayDoodadsAt(const std::vector<uint16_t>& ids, const std::vector<std::pair<int, int>>& points, uint32_t seed, bool checkTerrain,
                           const std::vector<uint16_t>* idOfPoint) {
    if (ids.empty() || points.empty()) return 0;
    std::mt19937 rng(seed);
    Chk before = chk_;
    int placed = 0;
    const auto terrains = checkTerrain ? tileGroupTerrains(tileset_) : std::vector<std::array<uint16_t, 2>>{};
    const TerrainLayer under = checkTerrain ? readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM") : TerrainLayer{};
    // The tiles the doodads take, as doodadOverlaps counts them (a doodad's tiles; all of its rect when it has none),
    // made once and kept as doodads go in: each check looks at its own cells, not at every doodad of the map.
    std::vector<uint8_t> taken(size_t(width_) * height_, 0);
    auto eachCell = [&](const DoodadType& k, int ox, int oy, const std::function<bool(size_t)>& each) {
        auto tile = [&](int c, int r) {
            const size_t g = size_t(k.firstGroup) + size_t(r);
            return g < tileset_.groups.size() && size_t(c) < tileset_.groups[g].megatiles.size() && tileset_.groups[g].megatiles[size_t(c)] != 0;
        };
        bool any = false;
        for (int r = 0; r < k.height && !any; ++r)
            for (int c = 0; c < k.width && !any; ++c) any = tile(c, r);
        for (int r = 0; r < k.height; ++r)
            for (int c = 0; c < k.width; ++c)
                if ((!any || tile(c, r)) && ox + c >= 0 && oy + r >= 0 && ox + c < width_ && oy + r < height_ &&
                    each(size_t(oy + r) * width_ + size_t(ox + c)))
                    return true;
        return false;
    };
    auto mark = [&](const DoodadType& k, int ox, int oy) { eachCell(k, ox, oy, [&](size_t i) { return taken[i] = 1, false; }); };
    for (const Doodad& d : doodads_)
        if (const DoodadType* o = doodadTypes_.find(d.id)) mark(*o, doodadTileStart(int(d.x), o->width), doodadTileStart(int(d.y), o->height));
    for (size_t i = 0; i < points.size(); ++i) {
        const auto [x, y] = points[i];
        const DoodadType* t = doodadTypes_.find(idOfPoint && i < idOfPoint->size() ? (*idOfPoint)[i] : ids[rng() % ids.size()]);
        if (!t) continue;
        for (auto [px, py] : symmetricPoints(x, y)) {
            int tx, ty;
            doodadOrigin(*t, px, py, tx, ty);
            if (!doodadFits(chk_, *t, tx, ty, checkTerrain) || eachCell(*t, tx, ty, [&](size_t i) { return taken[i] != 0; })) continue;
            if (checkTerrain && !doodadScatterFits(*t, tx, ty, terrains, under)) continue;
            if (stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, 0, checkTerrain)) {
                // (the new one is DD2's last: read only it, not all of them again)
                if (const Section* s = chk_.find("DD2 "); s && s->data.size() >= 8 && s->data.size() / 8 == doodads_.size() + 1) {
                    const size_t o = s->data.size() - 8;
                    doodads_.push_back({readU16(s->data, o), readU16(s->data, o + 2), readU16(s->data, o + 4), s->data[o + 6], s->data[o + 7]});
                } else {
                    doodads_ = readDoodads(chk_);
                }
                mark(*t, tx, ty);
                ++placed;
            }
        }
    }
    if (!placed) return 0;
    if (!inStroke_) pushUndo(before);  // in a stroke (a held spray): its first edit took the snapshot
    sprites_ = readSprites(chk_);
    commit(true);
    return placed;
}

// The sections of `from` (all of them, or none: removed) into this map, then the state again from the map. One undo step.
static void copySections(Chk& to, const Chk& from, std::initializer_list<SectionName> names) {
    for (const SectionName& n : names) {
        if (from.has(n)) to.set(n, from.effective(n));
        else to.remove(n);
    }
}

bool Editor::copyMapData(const Chk& from, std::string& error) {
    if (!from.has("UNIx") && !from.has("UNIS") && !from.has("UPGx") && !from.has("TECx")) return error = "the map has no unit, upgrade or technology settings", false;
    const SettingDefaults* defaults = settingDefaults();
    if (!defaults) return error = "the game's unit values did not load", false;
    Chk before = chk_;
    const UnitSettings ours = readUnitSettings(chk_, *defaults);  // (the custom unit names: string ids of this map)
    copySections(chk_, from, {"UNIS", "UNIx", "UPGS", "UPGx", "TECS", "TECx", "UPGR", "PUPx", "PTEC", "PTEx", "PUNI"});
    // The custom names stay this map's, in both sections of the pair (the other map's string ids mean nothing here). A
    // named unit that the other map leaves at the game's values takes those values, without "use default" (which
    // would give the game's name too).
    const UnitSettings now = readUnitSettings(chk_, *defaults);
    UnitSettings want = now;
    for (size_t i = 0; i < want.units.size(); ++i) {
        UnitSettings::Unit& u = want.units[i];
        const UnitSettings::Unit& o = ours.units[i];
        if (o.useDefault || !o.nameString) {
            u.nameString = 0;
            continue;
        }
        if (u.useDefault) u = defaults->units.units[i], u.useDefault = false;
        u.nameString = o.nameString;
    }
    writeUnitSettings(chk_, now, want);
    reload();
    pushUndo(before);
    commit(true);
    return true;
}

bool Editor::copyTerrain(const Chk& from, std::string& error) {
    uint16_t w = 0, h = 0;
    readDimensions(from, w, h);
    if (w != width_ || h != height_) return error = "the maps have different sizes", false;
    Chk before = chk_;
    // The doodads' overlay sprites (THG2, drawn as sprites at their doodad's place) go with the doodads: this map's
    // out, the other map's in; the other sprites stay.
    // (anyTypes: the doodads are of a tileset that is not this map's, so a unit at a doodad's place is its overlay)
    auto overlay = [&](const MapSprite& s, const std::vector<Doodad>& dds, bool anyTypes = false) {
        for (const Doodad& d : dds)
            if (d.x == s.x && d.y == s.y) {
                if ((s.flags & SpriteFlag::DrawAsSprite) || anyTypes) return true;
                if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlayIs(s)) return true;  // a unit (a door, a trap)
            }
        return false;
    };
    std::vector<MapSprite> sprites;
    const bool sameTileset = readEra(from) == era_;
    std::vector<Doodad> ours = readDoodads(chk_), theirs = readDoodads(from), gone;
    // Protected terrain (the same tileset): this map's doodads on protected tiles stay (with their tiles and overlays);
    // the other map's doodads on those tiles do not come, and their tiles outside them are the terrain under them (TILE).
    std::vector<Doodad> stay;
    std::vector<uint8_t> taken(size_t(width_) * height_, 0);  // (the protected tiles and the tiles of the doodads that stay)
    auto footprint = [&](const Doodad& d, const std::function<void(int, int)>& each) {
        if (const DoodadType* t = doodadTypes_.find(d.id)) {
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            for (int y = std::max(0, ty); y < std::min(int(height_), ty + int(t->height)); ++y)
                for (int x = std::max(0, tx); x < std::min(int(width_), tx + int(t->width)); ++x) each(x, y);
        }
    };
    if (sameTileset && protectedCount_) {
        for (int y = 0; y < height_; ++y)
            for (int x = 0; x < width_; ++x) taken[size_t(y) * width_ + size_t(x)] = tileProtected(x, y);
        for (const Doodad& d : ours)
            if (doodadOnProtected(d)) stay.push_back(d), footprint(d, [&](int x, int y) { taken[size_t(y) * width_ + size_t(x)] = 1; });
        // (and, in turn, those that share tiles with one that does not come: ramp pieces share their empty corners, and
        // the reset of a dropped doodad's tiles below would take the other one's)
        for (size_t before = SIZE_MAX; before != theirs.size();) {
            before = theirs.size();
            std::erase_if(theirs, [&](const Doodad& d) {
                bool on = false;
                footprint(d, [&](int x, int y) { on = on || taken[size_t(y) * width_ + size_t(x)]; });
                if (on) gone.push_back(d), footprint(d, [&](int x, int y) { taken[size_t(y) * width_ + size_t(x)] = 1; });
                return on;
            });
        }
    }
    for (const MapSprite& s : readSprites(chk_))
        if (!overlay(s, ours) || overlay(s, stay)) sprites.push_back(s);
    for (const MapSprite& s : readSprites(from))
        if (overlay(s, theirs, !sameTileset)) sprites.push_back(s);
    writeSprites(chk_, sprites);
    const std::optional<ProtectedBefore> kept = sameTileset ? protectedBefore() : std::nullopt;
    copySections(chk_, from, {"ERA ", "MTXM", "TILE", "ISOM"});
    if (!gone.empty()) {  // (their tiles off the map: the terrain under them)
        TerrainLayer mtxm = readTerrain(chk_, "MTXM");
        const TerrainLayer tile = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
        for (const Doodad& d : gone)
            footprint(d, [&](int x, int y) {
                if (const size_t i = size_t(y) * width_ + size_t(x); i < mtxm.tiles.size() && i < tile.tiles.size()) mtxm.tiles[i] = tile.tiles[i];
            });
        Bytes packed;
        for (uint16_t v : mtxm.tiles) appendU16(packed, v);
        chk_.set("MTXM", std::move(packed));
    }
    theirs.insert(theirs.end(), stay.begin(), stay.end());
    writeDoodads(chk_, theirs);
    // (another tileset: the protected tiles' values mean other tiles there; the doodads_ that stay keep all their tiles)
    doodads_ = stay;
    restoreProtected(kept, true);
    reload();
    pushUndo(before);
    if (!kept) setProtectedTiles({});
    commit(true);
    return true;
}

const char* decorateWhereName(DecorateWhere w) {
    switch (w) {
        case DecorateWhere::NearEdges: return "near-edges";
        case DecorateWhere::AwayFromEdges: return "away-from-edges";
        case DecorateWhere::Unwalkable: return "unwalkable";
        default: return "anywhere";
    }
}
bool decorateWhereFromName(const std::string& name, DecorateWhere& w) {
    for (DecorateWhere v : {DecorateWhere::Anywhere, DecorateWhere::NearEdges, DecorateWhere::AwayFromEdges, DecorateWhere::Unwalkable})
        if (name == decorateWhereName(v)) return w = v, true;
    return false;
}

int Editor::decorate(const std::vector<uint16_t>& ids, Rect area, int spacingTiles, uint32_t seed, const std::vector<Rect>& avoid, int tryCount) {
    DecorateOptions o;
    o.spacingTiles = spacingTiles, o.seed = seed, o.tries = tryCount;
    return decorate(ids, area, o, avoid);
}

int Editor::decorate(const std::vector<uint16_t>& ids, Rect area, const DecorateOptions& opt, const std::vector<Rect>& avoid) {
    const int spacingTiles = opt.spacingTiles, tryCount = opt.tries;
    const uint32_t seed = opt.seed;
    if (ids.empty() || spacingTiles < 1) return 0;
    area.left = std::max(0, area.left), area.top = std::max(0, area.top);
    area.right = std::min(int(width_) * 32, area.right), area.bottom = std::min(int(height_) * 32, area.bottom);
    std::mt19937 rng(seed);
    const int cell = spacingTiles * 32;
    Chk before = chk_;
    int placed = 0;
    // Tiles that no doodad may cover (the units: a Start Location's 4 x 3 tiles, the tiles round another unit; and
    // `avoid`, in pixels), and tiles that a doodad's box covers (only there the exact test of doodadOverlaps runs: it
    // looks at every doodad of the map).
    const int w = width_, h = height_;
    std::vector<uint8_t> blocked(size_t(w) * h, 0), busy(size_t(w) * h, 0);
    auto mark = [&](std::vector<uint8_t>& m, int x0, int y0, int x1, int y1) {  // tiles [x0, x1) x [y0, y1)
        for (int y = std::max(0, y0); y < std::min(h, y1); ++y)
            for (int x = std::max(0, x0); x < std::min(w, x1); ++x) m[size_t(y) * w + size_t(x)] = 1;
    };
    auto any = [&](const std::vector<uint8_t>& m, int x0, int y0, int x1, int y1) {
        for (int y = std::max(0, y0); y < std::min(h, y1); ++y)
            for (int x = std::max(0, x0); x < std::min(w, x1); ++x)
                if (m[size_t(y) * w + size_t(x)]) return true;
        return false;
    };
    for (const Unit& u : units_) {
        // (the options' clear tiles: round each start location, round each resource)
        const bool resource = u.type < types_.size() && types_[u.type].editorGroup == "Resources";
        const int extra = 32 * std::max(0, u.type == 214 ? opt.clearStarts : resource ? opt.clearResources : 0);
        const int hx = (u.type == 214 ? 64 : 32) + extra, hy = (u.type == 214 ? 48 : 32) + extra;
        mark(blocked, (u.x - hx) / 32, (u.y - hy) / 32, (u.x + hx + 31) / 32, (u.y + hy + 31) / 32);
    }
    for (const Rect& r : avoid) mark(blocked, r.left / 32, r.top / 32, (r.right + 31) / 32, (r.bottom + 31) / 32);
    for (int y = 0; protectedCount_ && y < h; ++y)  // (protected terrain: its tiles stay)
        for (int x = 0; x < w; ++x)
            if (tileProtected(x, y)) blocked[size_t(y) * w + size_t(x)] = 1;
    auto markDoodad = [&](const Doodad& d) {
        if (const DoodadType* o = doodadTypes_.find(d.id)) {
            const int ox = doodadTileStart(int(d.x), o->width), oy = doodadTileStart(int(d.y), o->height);
            mark(busy, ox, oy, ox + o->width, oy + o->height);
        }
    };
    for (const Doodad& d : doodads_) markDoodad(d);
    const auto terrains = tileGroupTerrains(tileset_);
    const TerrainLayer under = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");  // (placeDoodad does not change TILE)
    // The placement (DecorateWhere): each tile's walkability (MTXM before Decorate) and its distance in tiles (8 ways)
    // to the nearest edge tile (a tile with a 4-way neighbor of the other walkability).
    const DecorateWhere where = opt.where;
    std::vector<uint8_t> walk;
    std::vector<int> edgeDist;
    if (where != DecorateWhere::Anywhere) {
        const TerrainLayer mtxm = readTerrain(chk_, "MTXM");
        walk.assign(size_t(w) * h, 0);
        for (int i = 0; i < w * h && size_t(i) < mtxm.tiles.size(); ++i) {
            const int m = tileset_.megatileFor(mtxm.tiles[size_t(i)]);
            int n = 0;
            if (m >= 0 && size_t(m) < tileset_.minitileFlags.size())
                for (uint16_t f : tileset_.minitileFlags[size_t(m)]) n += (f & Tileset::kWalkable) ? 1 : 0;
            walk[size_t(i)] = n >= 8 ? 1 : 0;
        }
        edgeDist.assign(size_t(w) * h, INT_MAX);
        std::vector<int> queue;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint8_t v = walk[size_t(y) * w + x];
                const bool edge = (x > 0 && walk[size_t(y) * w + x - 1] != v) || (x + 1 < w && walk[size_t(y) * w + x + 1] != v) ||
                                  (y > 0 && walk[size_t(y - 1) * w + x] != v) || (y + 1 < h && walk[size_t(y + 1) * w + x] != v);
                if (edge) edgeDist[size_t(y) * w + x] = 0, queue.push_back(y * w + x);
            }
        for (size_t q = 0; q < queue.size(); ++q) {
            const int x = queue[q] % w, y = queue[q] / w, d = edgeDist[size_t(queue[q])] + 1;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h || edgeDist[size_t(ny) * w + nx] <= d) continue;
                    edgeDist[size_t(ny) * w + nx] = d;
                    queue.push_back(ny * w + nx);
                }
        }
    }
    const int edgeTiles = std::max(0, opt.edgeTiles);
    // A place's score for the placement (lower is better), or -1 when the placement refuses it: tiles [tx, tx + tw) x
    // [ty, ty + th).
    auto score = [&](int tx, int ty, int tw, int th) -> int {
        if (where == DecorateWhere::Anywhere) return 0;
        int lo = INT_MAX, allWalk = 1, anyWalk = 0;
        for (int y = std::max(0, ty); y < std::min(h, ty + th); ++y)
            for (int x = std::max(0, tx); x < std::min(w, tx + tw); ++x) {
                const size_t k = size_t(y) * w + x;
                lo = std::min(lo, edgeDist[k]);
                allWalk &= walk[k], anyWalk |= walk[k];
            }
        if (lo == INT_MAX) lo = 1 << 20;  // (no edge on the map: every place is far from one)
        switch (where) {
            case DecorateWhere::NearEdges: return lo <= edgeTiles ? lo : -1;
            case DecorateWhere::AwayFromEdges: return allWalk && lo >= edgeTiles ? (1 << 21) - lo : -1;
            case DecorateWhere::Unwalkable: return anyWalk ? -1 : 0;
            default: return 0;
        }
    };
    const int samples = where == DecorateWhere::Anywhere ? 1 : std::max(1, opt.samples);
    // A cell of the area at a time: random places in it (one; `samples` with a placement), and up to `tries` doodads
    // tried there; for each doodad, the places in the order of their score (DecorateWhere): the first one that fits its
    // tiles (dddata.bin) and overlaps no doodad stays.
    std::vector<std::pair<int, int>> spots;
    std::vector<std::pair<int, std::pair<int, int>>> ranked;  // {score, tile origin}
    for (int cy = area.top; cy < area.bottom; cy += cell)
        for (int cx = area.left; cx < area.right; cx += cell) {
            spots.clear();
            for (int s = 0; s < samples; ++s) {
                const int x = cx + int(rng() % uint32_t(std::max(1, std::min(cell, area.right - cx))));
                const int y = cy + int(rng() % uint32_t(std::max(1, std::min(cell, area.bottom - cy))));
                spots.push_back({x, y});
            }
            bool done = false;
            for (int tries = 0; !done && tries < std::max(1, tryCount); ++tries) {
                const DoodadType* t = doodadTypes_.find(ids[rng() % ids.size()]);
                if (!t) continue;
                ranked.clear();
                for (const auto& [x, y] : spots) {
                    int tx, ty;
                    doodadOrigin(*t, x, y, tx, ty);
                    if (any(blocked, tx, ty, tx + t->width, ty + t->height)) continue;
                    const int sc = score(tx, ty, t->width, t->height);
                    if (sc >= 0) ranked.push_back({sc, {tx, ty}});
                }
                std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& place : ranked) {
                    const auto [tx, ty] = place.second;
                    if (!doodadFits(chk_, *t, tx, ty, true) || !doodadScatterFits(*t, tx, ty, terrains, under)) continue;
                    if (any(busy, tx, ty, tx + t->width, ty + t->height) && doodadOverlaps(*t, tx, ty)) continue;
                    if (stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, 0, true)) {
                        Doodad d;  // (as placeDoodad wrote it: the map is read again once, at the end)
                        d.id = t->id, d.x = uint16_t(tx * 32 + t->width * 16), d.y = uint16_t(ty * 32 + t->height * 16), d.owner = 0;
                        doodads_.push_back(d);
                        markDoodad(d);
                        ++placed;
                        done = true;
                        break;
                    }
                }
            }
        }
    if (!placed) return 0;
    pushUndo(before);  // (one undo step for all of them)
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return placed;
}

bool Editor::placeDoodad(uint16_t id, int x, int y, bool checkTerrain, std::string* reason) {
    const DoodadType* t = doodadTypes_.find(id);
    if (!t) {
        if (reason) *reason = "unknown doodad";
        return false;
    }
    int tx, ty;
    doodadOrigin(*t, x, y, tx, ty);
    if (doodadOverlaps(*t, tx, ty)) {
        if (reason) *reason = "overlaps another doodad";
        return false;
    }
    Chk before = chk_;
    if (!stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, 0, checkTerrain, reason)) {
        chk_ = std::move(before);
        return false;
    }
    doodads_ = readDoodads(chk_);
    // Mirror images where they fit.
    auto pts = symmetricPoints(x, y);
    for (size_t k = 1; k < pts.size(); ++k) {
        int mx, my;
        doodadOrigin(*t, pts[k].first, pts[k].second, mx, my);
        if (!doodadOverlaps(*t, mx, my) && stardraft::placeDoodad(chk_, *t, tileset_, mx, my, 0, checkTerrain))
            doodads_ = readDoodads(chk_);
    }
    if (!inStroke_) pushUndo(before);  // in a stroke (a drag that places many), its start took the undo step
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return true;
}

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

int Editor::createLocation(const Rect& rect, bool inverted, int axes, const std::string& name, uint16_t excluded) {
    Rect r = rect.normalized();
    for (int i = 0; i < int(locations_.size()); ++i) {
        if (i == kAnywhereLocation || locations_[i].used()) continue;
        beginEdit();
        Location& l = locations_[i];
        l = Location{};
        l.left = uint32_t(std::max(r.left, 0));
        l.top = uint32_t(std::max(r.top, 0));
        l.right = uint32_t(std::max(r.right, r.left + 1));
        l.bottom = uint32_t(std::max(r.bottom, r.top + 1));
        if (inverted && (axes & 1)) std::swap(l.left, l.right);
        if (inverted && (axes & 2)) std::swap(l.top, l.bottom);
        l.nameString = uint16_t(strings_.add(name.empty() ? "Location " + std::to_string(i + 1) : name));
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
constexpr uint16_t kStartLocationUnit = 214;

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
    for (size_t f = 0; f < std::min<size_t>(forces.size(), 4); ++f) {
        uint16_t str = uint16_t(forc[8 + 2 * f] | forc[9 + 2 * f] << 8);
        if (str) strings_.set(str, forces[f].name);
        else if (!forces[f].name.empty()) str = uint16_t(strings_.add(forces[f].name));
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

// --- Classic triggers -------------------------------------------------------------------------------------------

ClassicTriggers Editor::classicTriggers() const { return readClassicTriggers(chk_); }

namespace {
bool sameStrings(const StringTable& a, const StringTable& b) {
    if (a.size() != b.size()) return false;
    for (uint32_t i = 1; i <= a.size(); ++i)
        if (a.get(i) != b.get(i)) return false;
    return true;
}
}  // namespace

bool Editor::setClassicTriggers(const ClassicTriggers& triggers, const StringTable* strings) {
    const bool newStrings = strings && !sameStrings(*strings, strings_);
    const Bytes now = chk_.effective("TRIG"), to = encodeClassicTriggers(triggers);
    if (now == to && !newStrings) return false;
    beginEdit();
    if (newStrings) {
        strings_ = *strings;
        strings_.write(chk_);
    }
    writeClassicTriggers(chk_, triggers);
    commit(false);
    return true;
}

bool Editor::setClassicTrigger(int index, const ClassicTrigger& trigger, const StringTable* strings) {
    ClassicTriggers t = classicTriggers();
    if (index < 0 || index >= int(t.triggers.size())) return false;
    t.triggers[size_t(index)] = trigger;
    return setClassicTriggers(t, strings);
}

bool Editor::addClassicTrigger(const ClassicTrigger& trigger, int at, const StringTable* strings) {
    ClassicTriggers t = classicTriggers();
    if (at < 0 || at > int(t.triggers.size())) at = int(t.triggers.size());
    t.triggers.insert(t.triggers.begin() + at, trigger);
    return setClassicTriggers(t, strings);
}

bool Editor::removeClassicTrigger(int index) {
    ClassicTriggers t = classicTriggers();
    if (index < 0 || index >= int(t.triggers.size())) return false;
    t.triggers.erase(t.triggers.begin() + index);
    return setClassicTriggers(t);
}

bool Editor::moveClassicTrigger(int from, int to) {
    ClassicTriggers t = classicTriggers();
    const int n = int(t.triggers.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
    const ClassicTrigger v = t.triggers[size_t(from)];
    t.triggers.erase(t.triggers.begin() + from);
    t.triggers.insert(t.triggers.begin() + to, v);
    return setClassicTriggers(t);
}

std::string Editor::switchName(int index) const {
    const Bytes b = chk_.effective("SWNM");
    const size_t at = size_t(index) * 4;
    if (index < 0 || at + 4 > b.size()) return {};
    const uint32_t id = uint32_t(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | uint32_t(b[at + 3]) << 24);
    return strings_.get(id);
}

bool Editor::setSwitchName(int index, const std::string& text) {
    if (index < 0 || index >= 256 || switchName(index) == text) return false;
    Bytes names = chk_.effective("SWNM");
    names.resize(256 * 4, 0);
    const size_t at = size_t(index) * 4;
    beginEdit();
    // A new string each time: another switch or a trigger may use the old one (its id can be shared).
    const uint32_t id = text.empty() ? 0 : strings_.add(text);
    for (int b = 0; b < 4; ++b) names[at + size_t(b)] = uint8_t(id >> (8 * b));
    strings_.write(chk_);
    chk_.set("SWNM", std::move(names));
    commit(false);
    return true;
}

bool Editor::setMapString(uint32_t id, const std::string& text) {
    if (id < 1 || id > strings_.size() || strings_.get(id) == text) return false;
    beginEdit();
    strings_.set(id, text);
    strings_.write(chk_);
    commit(false);
    return true;
}

std::vector<StringUse> Editor::mapStringUses() const { return stardraft::mapStringUses(chk_); }

uint32_t Editor::addMapString(const std::string& text) {
    if (text.empty()) return 0;
    std::vector<bool> used(strings_.size() + 1, false);
    for (const StringUse& u : mapStringUses())
        if (u.id < used.size()) used[u.id] = true;
    uint32_t id = 0;
    for (uint32_t i = 1; i <= strings_.size() && !id; ++i)
        if (strings_.get(i).empty() && !used[i]) id = i;  // (an empty string that a field holds stays that field's)
    if (!id) id = uint32_t(strings_.size() + 1);
    beginEdit();
    strings_.set(id, text);
    strings_.write(chk_);
    commit(false);
    return id;
}

bool Editor::deleteMapString(uint32_t id) {
    if (id < 1 || id > strings_.size() || strings_.get(id).empty()) return false;
    for (const StringUse& u : mapStringUses())
        if (u.id == id) return false;
    beginEdit();
    strings_.set(id, "");
    strings_.write(chk_);
    commit(false);
    return true;
}

bool Editor::moveMapString(uint32_t from, uint32_t to) {
    const size_t n = strings_.size();
    if (from == to || from < 1 || to < 1 || from > n || to > n) return false;
    std::vector<uint32_t> order;  // order[k]: the string that gets id k + 1
    order.reserve(n);
    for (uint32_t i = 1; i <= n; ++i)
        if (i != from) order.push_back(i);
    order.insert(order.begin() + std::ptrdiff_t(to - 1), from);
    std::vector<uint32_t> newId(n + 1, 0);
    for (size_t k = 0; k < n; ++k) newId[order[k]] = uint32_t(k + 1);
    StringTable moved = strings_;
    if (!moved.reorder(order)) return false;
    if (n > 0xFFFF) {  // (STRx only: a new id may not fit a u16 field; the check on a copy changes nothing)
        Chk trial = chk_;
        if (!renumberMapStrings(trial, newId)) return false;
    }
    beginEdit();
    renumberMapStrings(chk_, newId);
    strings_ = std::move(moved);
    strings_.write(chk_);
    if (chk_.has("MRGN")) locations_ = readLocations(chk_);  // (the names' ids)
    commit(false);
    return true;
}

std::vector<uint32_t> Editor::soundStrings() const {
    std::vector<uint32_t> out;
    const Bytes wav = chk_.effective("WAV ");
    for (size_t i = 0; i + 4 <= wav.size() && i < 512 * 4; i += 4) {
        const uint32_t id = uint32_t(wav[i] | wav[i + 1] << 8 | wav[i + 2] << 16 | uint32_t(wav[i + 3]) << 24);
        if (id && id <= strings_.size() && !strings_.get(id).empty() && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    }
    return out;
}

std::vector<BriefingTrigger> Editor::briefings() const { return readBriefings(chk_, strings_); }

void Editor::setBriefings(const std::vector<BriefingTrigger>& briefings) {
    beginEdit();
    writeBriefings(chk_, strings_, briefings);
    commit(false);
}

const ArchiveFile* Editor::archiveFile(const std::string& name) const {
    finishFiles();
    for (const ArchiveFile& f : files_)
        if (f.name.size() == name.size() && std::equal(f.name.begin(), f.name.end(), name.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            }))
            return &f;
    return nullptr;
}

bool Editor::composeLayers(const Bytes& base, LayerStack& stack, std::vector<std::pair<int, int>>* fitted, bool hold, const std::vector<uint16_t>* keepTiles, int activeLayer) {
    std::vector<std::pair<std::string, Bytes>> sections;
    if (!unpackLayerBase(base, sections)) return false;
    // (the map as it is: where the corners stay, the tiles stay, so that the terrain's random tiles do not change with
    // each edit. TILE: without the doodads' tiles.)
    const IsomGrid lastGrid = layerHeld_ ? layerHeld_->first : isom_;
    const bool hadGrid = isomOk_;
    const TerrainLayer lastTiles = layerHeld_ ? layerHeld_->second : layerTileSection();
    if (hold) layerHeld_ = {lastGrid, lastTiles};
    else layerHeld_.reset();
    const std::optional<ProtectedBefore> kept = protectedBefore();
    for (auto& [name, data] : sections) chk_.set(layerSectionName(name), std::move(data));
    chk_.set("UNIT", {}), chk_.set("DD2 ", {}), chk_.set("THG2", {});
    const std::vector<int> selectedUnits = selection_;
    reload();
    const TerrainLayer baseTiles = readTerrain(chk_, "MTXM");
    const int w = int(width_) * 32, h = int(height_) * 32;
    std::map<std::pair<int, int>, uint16_t> asked;
    const IsomGrid under = isom_;  // (the Background's: the corners that no layer has keep their terrain, but for the edges)
    if (isomOk_) {
        const TerrainLayer before = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
        for (const MapLayer& l : stack.layers) {
            if (!l.visible) continue;
            // (each terrain in turn, fitted to the ones before: two terrains that cannot touch are never both locked)
            std::map<uint16_t, std::vector<CornerValue>> byTerrain;
            for (const auto& [at, terrain] : l.corners)
                if (isom_.isCorner(at.first, at.second)) {
                    byTerrain[terrain].push_back({at.first, at.second, terrain});
                    asked[at] = terrain;
                }
            for (const auto& [terrain, corners] : byTerrain) isom_.apply(corners);
        }
        std::string err;
        isom_.store(chk_, err);
        if (!tileset_.groupTerrains.empty()) sprinkleModTiles(before);
    }
    // A tile of both tile sections.
    const auto setTile = [&](int tx, int ty, uint16_t tile) {
        const size_t at = (size_t(ty) * width_ + size_t(tx)) * 2;
        for (const SectionName name : {SectionName("MTXM"), SectionName("TILE")})
            if (Section* s = chk_.find(name); s && at + 1 < s->data.size()) s->data[at] = uint8_t(tile), s->data[at + 1] = uint8_t(tile >> 8);
    };
    for (const MapLayer& l : stack.layers)  // (also a hidden layer's: they are not the terrain's)
        for (const auto& [at, tile] : l.tiles) layerPlaced_.insert(at);
    if (hadGrid && isomOk_ && lastTiles.tiles.size() == baseTiles.tiles.size())
        for (int ry = 0; ry < int(height_); ++ry)
            for (int rx = 0; rx * 2 < int(width_); ++rx) {
                bool same = true, background = true;
                // (the rect's corners and those around them: an edge's tiles depend on them too)
                for (int cy = ry - 1; same && cy <= ry + 2; ++cy)
                    for (int cx = rx - 1; same && cx <= rx + 2; ++cx) {
                        same = lastGrid.terrainAt(cx, cy) == isom_.terrainAt(cx, cy);
                        background = background && under.terrainAt(cx, cy) == isom_.terrainAt(cx, cy);
                    }
                if (!same || background) continue;  // (where the Background shows: its own tiles)
                for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_); ++tx) {
                    const uint16_t last = lastTiles.tiles[size_t(ry) * width_ + size_t(tx)];
                    if (last && !layerPlaced_.count({tx, ry})) setTile(tx, ry, last);  // (not a null tile: a cut's goes away)
                }
            }
    if (keepTiles && isomOk_ && keepTiles->size() == baseTiles.tiles.size()) {
        // The other layers' tiles as they were, while a rect keeps its shape. A cliff is a stack of rects with one variant:
        // from the top down, a rect takes the tile that fits under the rect above as it is now; when no tile of its shape
        // does, the stack is the new tiles, all of it. (The new tiles fit together: IsomGrid::store.)
        const TerrainLayer now = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
        const IsomTiles* tiles = IsomTiles::forTileset(tileset_);
        const std::map<std::pair<int, int>, uint16_t>* own = activeLayer >= 0 && activeLayer < int(stack.layers.size()) ? &stack.layers[size_t(activeLayer)].corners : nullptr;
        if (tiles && now.tiles.size() == keepTiles->size()) {
            const int tw = int(width_), th = int(height_);
            const auto sameShape = [&](uint16_t a, uint16_t b) {
                if (a == b) return true;
                if (a >= tileset_.groups.size() || b >= tileset_.groups.size()) return false;
                for (const IsomTiles::Rect& x : tiles->rectsOf(a))
                    for (const IsomTiles::Rect& y : tiles->rectsOf(b))
                        if (x.parity == y.parity && x.left == y.left && x.right == y.right) return true;
                return false;
            };
            const auto hasVariant = [&](uint16_t g, uint16_t sub) { return g < tileset_.groups.size() && tileset_.groups[g].megatiles[sub & 15]; };
            std::vector<uint16_t> result = now.tiles;       // left tiles and right tiles
            std::vector<uint8_t> changedHere(result.size(), 0);  // not the new tile
            const auto at = [&](int tx, int ty) { return size_t(ty) * size_t(tw) + size_t(tx); };
            const auto setRect = [&](int rx, int ry, uint16_t left, uint16_t right) {
                const size_t a = at(rx * 2, ry);
                result[a] = left, changedHere[a] = left != now.tiles[a];
                if (rx * 2 + 1 < tw) result[a + 1] = right, changedHere[a + 1] = right != now.tiles[a + 1];
            };
            // Back to the new tiles: this rect and the rects above it in its stack.
            const auto stackBack = [&](int rx, int ry) {
                for (int y = ry; y >= 0; --y) {
                    const size_t a = at(rx * 2, y);
                    const bool was = changedHere[a] != 0;
                    setRect(rx, y, now.tiles[a], rx * 2 + 1 < tw ? now.tiles[a + 1] : uint16_t(0));
                    if (y == 0) break;
                    const uint16_t top = uint16_t(now.tiles[a] >> 4);
                    if (!was && !changedHere[at(rx * 2, y - 1)]) break;
                    if (!tiles->stackTop(top) || tiles->stackTop(top) != tiles->stackBottom(uint16_t(now.tiles[at(rx * 2, y - 1)] >> 4))) break;
                }
            };
            for (int rx = 0; rx * 2 < tw; ++rx)
                for (int ry = 0; ry < th; ++ry) {
                    const size_t a = at(rx * 2, ry);
                    const bool hasRight = rx * 2 + 1 < tw;
                    const uint16_t nowLeft = now.tiles[a], nowRight = hasRight ? now.tiles[a + 1] : uint16_t(0);
                    const uint16_t lastLeft = (*keepTiles)[a], lastRight = hasRight ? (*keepTiles)[a + 1] : uint16_t(0);
                    if (layerPlaced_.count({rx * 2, ry}) || (hasRight && layerPlaced_.count({rx * 2 + 1, ry}))) continue;
                    bool layered = false, mine = false;
                    for (const auto& c : {std::pair{rx, ry}, {rx + 1, ry}, {rx, ry + 1}, {rx + 1, ry + 1}}) {
                        layered = layered || asked.count(c);
                        mine = mine || (own && own->count(c));
                    }
                    const uint16_t above = ry > 0 ? uint16_t(result[at(rx * 2, ry - 1)] >> 4) : uint16_t(0xFFFF);
                    const bool aboveChanged = ry > 0 && changedHere[at(rx * 2, ry - 1)];
                    const auto fits = [&](uint16_t g) { return ry == 0 || above >= tileset_.groups.size() || tiles->stackBottom(above) == tiles->stackTop(g); };
                    const uint16_t nowGroup = uint16_t(nowLeft >> 4), lastGroup = uint16_t(lastLeft >> 4);
                    if (lastLeft && (!hasRight || lastRight) && lastGroup < tileset_.groups.size() && (layered ? !mine : aboveChanged) && sameShape(lastGroup, nowGroup) && fits(lastGroup)) {
                        setRect(rx, ry, lastLeft, lastRight);
                        continue;
                    }
                    if (!aboveChanged || fits(nowGroup)) {
                        // (under a stack that stays: the stack's variant)
                        if (aboveChanged && tiles->stackTop(nowGroup)) {
                            const uint16_t sub = uint16_t(result[at(rx * 2, ry - 1)] & 15);
                            if (hasVariant(nowGroup, sub) && (!hasRight || hasVariant(uint16_t(nowRight >> 4), sub)))
                                setRect(rx, ry, uint16_t((nowLeft & ~15) | sub), uint16_t((nowRight & ~15) | sub));
                        }
                        continue;
                    }
                    // A tile of its shape that fits under the rect above; none: the new tiles.
                    bool found = false;
                    for (const IsomTiles::Rect& r : nowGroup < tileset_.groups.size() ? tiles->rectsOf(nowGroup) : std::vector<IsomTiles::Rect>{}) {
                        for (uint16_t g : tiles->groups(r.parity, r.left, r.right)) {
                            const uint16_t sub = uint16_t(result[at(rx * 2, ry - 1)] & 15);
                            if (!fits(g) || !hasVariant(g, sub) || !hasVariant(uint16_t(g + 1), sub)) continue;
                            setRect(rx, ry, uint16_t(g << 4 | sub), uint16_t((g + 1) << 4 | sub));
                            found = true;
                            break;
                        }
                        if (found) break;
                    }
                    if (!found) stackBack(rx, ry - 1);
                }
            // Rects side by side and stacks that do not fit now: the new tiles there.
            const auto misfits = [&](std::vector<std::pair<int, int>>& where) {
                Chk trial = chk_;
                for (int ty = 0; ty < th; ++ty)
                    for (int tx = 0; tx < tw; ++tx)
                        if (changedHere[at(tx, ty)]) {
                            const size_t o = at(tx, ty) * 2;
                            for (const SectionName name : {SectionName("MTXM"), SectionName("TILE")})
                                if (Section* sec = trial.find(name); sec && o + 1 < sec->data.size()) sec->data[o] = uint8_t(result[at(tx, ty)]), sec->data[o + 1] = uint8_t(result[at(tx, ty)] >> 8);
                        }
                countTileMisfits(trial, tileset_, &where);
            };
            for (int pass = 0; pass < 4; ++pass) {
                std::vector<std::pair<int, int>> where;
                misfits(where);
                bool any = false;
                for (const auto& [tx, ty] : where) {
                    const int rx = tx / 2;
                    for (const auto& [ox, oy] : {std::pair{rx, ty}, {rx, ty - 1}, {(tx - 1) / 2, ty}})
                        if (ox >= 0 && oy >= 0 && ox * 2 < tw && (changedHere[at(ox * 2, oy)] || (ox * 2 + 1 < tw && changedHere[at(ox * 2 + 1, oy)])))
                            stackBack(ox, oy), any = true;
                }
                if (!any) break;
                if (pass == 3) std::fill(changedHere.begin(), changedHere.end(), uint8_t(0));  // (it does not settle: all the new tiles, which fit)
            }
            for (int ty = 0; ty < th; ++ty)
                for (int tx = 0; tx < tw; ++tx)
                    if (changedHere[at(tx, ty)]) setTile(tx, ty, result[at(tx, ty)]);
        }
    }
    if (!stack.background.visible)
        for (int ry = 0; ry < int(height_); ++ry)
            for (int rx = 0; rx * 2 < int(width_); ++rx)
                if (!asked.count({rx, ry}) && !asked.count({rx + 1, ry}) && !asked.count({rx, ry + 1}) && !asked.count({rx + 1, ry + 1}))
                    for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_); ++tx) setTile(tx, ry, 0);
    layerPlaced_.clear();
    for (const MapLayer& l : stack.layers)
        if (l.visible)
            for (const auto& [at, tile] : l.tiles)
                if (at.first >= 0 && at.second >= 0 && at.first < int(width_) && at.second < int(height_)) {
                    setTile(at.first, at.second, tile);
                    layerPlaced_.insert(at);
                }
    restoreProtected(kept, false);
    const auto onMap = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && x <= 0xFFFF && y <= 0xFFFF; };
    units_.clear(), sprites_.clear();
    std::vector<Doodad> doodadList;
    // (the Background's objects come back as they were, also those that are not on the map or do not fit)
    const auto addObjects = [&](MapLayer& l, bool show, bool background) {
        for (auto& o : l.units) {
            o.shown = show && (background || onMap(o.x, o.y));
            if (!o.shown) continue;
            Unit u = o.item;
            u.x = uint16_t(o.x), u.y = uint16_t(o.y);
            units_.push_back(u);
        }
        for (auto& o : l.doodads) {
            const DoodadType* t = doodadTypes_.find(o.item.id);
            o.shown = false;
            if (t && show && onMap(o.x, o.y)) {
                int tx, ty;
                doodadOrigin(*t, o.x, o.y, tx, ty);
                o.shown = stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, o.item.owner, false);
            }
            if (!show || (!o.shown && !background)) continue;
            // (its entry as it is: its place to the pixel, its flags; without its tiles when it does not fit)
            Doodad d = o.item;
            d.x = uint16_t(o.x), d.y = uint16_t(o.y);
            doodadList.push_back(d);
            o.shown = true;
        }
    };
    // (the sprites after all doodads: their own sprites go into THG2 first, in the doodads' order)
    addObjects(stack.background, stack.background.visible, true);
    for (MapLayer& l : stack.layers) addObjects(l, l.visible, false);
    writeDoodads(chk_, doodadList);
    // The doodads' overlay sprites: at the doodad's place to the pixel, also for one that does not fit, so layerSprites finds them.
    std::vector<MapSprite> sprites;
    std::map<std::tuple<uint32_t, uint16_t, uint16_t>, int> withoutOverlay;
    for (const Doodad& d : doodadList)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlaySprite) {
            if (d.noOverlay) ++withoutOverlay[{t->overlayKey(), d.x, d.y}];
            else sprites.push_back(MapSprite{t->overlaySprite, d.x, d.y, d.owner, 0, t->overlayFlags()});
        }
    const auto addSprites = [&](MapLayer& l, bool show, bool background) {
        for (auto& o : l.sprites) {
            o.shown = show && (background || onMap(o.x, o.y));
            if (!o.shown) continue;
            MapSprite s = o.item;
            s.x = uint16_t(o.x), s.y = uint16_t(o.y);
            sprites.push_back(s);
            // (exactly the overlay of a doodad with none: the map reads it as that overlay, so it is not one of the layer's own there)
            if (!withoutOverlay.empty())
                if (const auto it = withoutOverlay.find({mapSpriteKey(s), s.x, s.y}); it != withoutOverlay.end() && it->second > 0) --it->second, o.shown = false;
        }
    };
    addSprites(stack.background, stack.background.visible, true);
    for (MapLayer& l : stack.layers) addSprites(l, l.visible, false);
    writeSprites(chk_, sprites);
    writeUnits(chk_, units_);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    selection_ = selectedUnits;
    std::erase_if(selection_, [&](int i) { return i < 0 || i >= int(units_.size()); });
    commit(true);
    if (fitted) {
        fitted->clear();
        for (int y = -1; isomOk_ && y <= int(height_) + 1; ++y)
            for (int x = -1; x <= int(width_) / 2 + 1; ++x)
                if (isom_.isCorner(x, y)) {
                    const auto it = asked.find({x, y});
                    // (a corner the fit changed, or a NULL corner beside a layer's: the edge is there)
                    const bool beside = it == asked.end() && (asked.count({x - 1, y - 1}) || asked.count({x + 1, y - 1}) ||
                                                              asked.count({x - 1, y + 1}) || asked.count({x + 1, y + 1}));
                    if (beside || (it != asked.end() ? it->second : under.terrainAt(x, y)) != isom_.terrainAt(x, y)) fitted->push_back({x, y});
                }
    }
    return true;
}

Bytes Editor::layerBaseNow() const {
    TerrainLayer mtxm = readTerrain(chk_, "MTXM");
    const TerrainLayer tile = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    // (as removeDoodads: the doodads' tiles give way to the terrain under them)
    for (const Doodad& d : doodads_)
        if (const DoodadType* t = doodadTypes_.find(d.id)) {
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            for (int r = 0; r < t->height; ++r)
                for (int c = 0; c < t->width; ++c) {
                    const int x = tx + c, y = ty + r;
                    if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
                    const size_t k = size_t(y) * width_ + x;
                    if (k < mtxm.tiles.size() && k < tile.tiles.size() && (mtxm.tiles[k] >> 4) == t->firstGroup + r) mtxm.tiles[k] = tile.tiles[k];
                }
        }
    const auto pack = [](const std::vector<uint16_t>& tiles) {
        Bytes out;
        for (uint16_t v : tiles) appendU16(out, v);
        return out;
    };
    std::vector<std::pair<std::string, Bytes>> sections;
    sections.emplace_back("MTXM", pack(mtxm.tiles));
    if (chk_.has("TILE")) sections.emplace_back("TILE", pack(tile.tiles));
    if (chk_.has("ISOM")) sections.emplace_back("ISOM", chk_.effective("ISOM"));
    return packLayerBase(sections);
}

Bytes Editor::layerBaseShown(const Bytes& base, const LayerStack& stack) const {
    std::vector<std::pair<std::string, Bytes>> sections;
    if (!stack.background.visible || !unpackLayerBase(base, sections)) return base;
    const TerrainLayer now = layerTileSection();
    const size_t n = size_t(width_) * height_;
    Bytes* mtxm = nullptr;
    Bytes* tile = nullptr;
    Chk scratch = chk_;
    for (auto& [name, data] : sections) {
        if (name == "MTXM") mtxm = &data;
        if (name == "TILE") tile = &data;
        scratch.set(layerSectionName(name), data);
    }
    if (!mtxm || mtxm->size() < n * 2 || (tile && tile->size() < n * 2) || now.tiles.size() != n) return base;
    IsomGrid under = isom_;
    std::string err;
    if (isomOk_ && !under.load(scratch, err)) return base;
    std::set<std::pair<int, int>> placed;
    for (const MapLayer& l : stack.layers)
        if (l.visible)
            for (const auto& [at, value] : l.tiles) placed.insert(at);
    bool changed = false;
    for (int ry = 0; ry < int(height_); ++ry)
        for (int rx = 0; rx * 2 < int(width_); ++rx)
            for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_); ++tx) {
                const size_t k = size_t(ry) * width_ + size_t(tx);
                const uint16_t v = now.tiles[k];
                const Bytes& from = tile ? *tile : *mtxm;
                if (!v || v == readU16(from, k * 2) || placed.count({tx, ry}) || tileProtected(tx, ry)) continue;  // (a protected tile can be a hidden layer's)
                bool background = true;  // (as composeLayers: the rect's corners and those around them are the Background's)
                for (int cy = ry - 1; isomOk_ && background && cy <= ry + 2; ++cy)
                    for (int cx = rx - 1; background && cx <= rx + 2; ++cx) background = under.terrainAt(cx, cy) == isom_.terrainAt(cx, cy);
                if (!background) continue;
                for (Bytes* to : {mtxm, tile})
                    if (to) (*to)[k * 2] = uint8_t(v), (*to)[k * 2 + 1] = uint8_t(v >> 8);
                changed = true;
            }
    return changed ? packLayerBase(sections) : base;
}

std::vector<MapSprite> Editor::layerSprites() const {
    std::vector<MapSprite> out = sprites_;
    for (const Doodad& d : doodads_)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlaySprite)
            for (size_t s = 0; s < out.size(); ++s)
                if (t->overlayIs(out[s]) && out[s].x == d.x && out[s].y == d.y) {
                    out.erase(out.begin() + long(s));
                    break;
                }
    return out;
}

std::vector<Doodad> Editor::layerDoodads() const {
    std::vector<Doodad> out = doodads_;
    std::vector<MapSprite> left = sprites_;
    for (Doodad& d : out)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlaySprite) {
            const auto it = std::find_if(left.begin(), left.end(), [&](const MapSprite& s) {
                return t->overlayIs(s) && s.x == d.x && s.y == d.y;
            });
            d.noOverlay = it == left.end();
            if (it != left.end()) left.erase(it);
        }
    return out;
}

void Editor::beginLayerEdit() {
    pushUndo(chk_, {kLayersFile, kLayersBaseFile});
    inStroke_ = strokeStep_ = true;
}

void Editor::endLayerEdit(bool changed, std::vector<ArchiveFile> files, const std::vector<std::string>& removed) {
    inStroke_ = strokeStep_ = false;
    if (!changed) {
        dropLastUndo();
        return;
    }
    finishFiles();
    for (const std::string& name : removed) std::erase_if(files_, [&](const ArchiveFile& f) { return f.name == name; });
    for (ArchiveFile& n : files) {
        auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n.name; });
        if (it != files_.end()) it->data = std::move(n.data);
        else files_.push_back(std::move(n));
    }
    commit(false);
}

void Editor::amendLastStep(std::vector<ArchiveFile> files, const std::vector<std::string>& removed) {
    finishFiles();
    if (!undo_.empty()) {
        std::vector<std::string> all = removed, names;
        for (const ArchiveFile& f : files) all.push_back(f.name);
        for (const std::string& name : all)
            if (std::none_of(undo_.back().files.begin(), undo_.back().files.end(), [&](const Snapshot::File& k) { return k.name == name; }))
                names.push_back(name);
        for (Snapshot::File& f : fileStates(names)) {
            undo_.back().ownBytes += f.data.size();
            undoBytes_ += f.data.size();
            undo_.back().files.push_back(std::move(f));
        }
    }
    for (const std::string& name : removed) std::erase_if(files_, [&](const ArchiveFile& f) { return f.name == name; });
    for (ArchiveFile& n : files) {
        auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n.name; });
        if (it != files_.end()) it->data = std::move(n.data);
        else files_.push_back(std::move(n));
    }
    commit(false);
}

bool Editor::exportFlattened(const std::filesystem::path& path, std::string& error, std::vector<std::string>* leftOut, std::vector<std::string>* leftOutInUse) {
    Bytes chk;
    std::vector<ArchiveFile> keep;
    return exportContent(chk, keep, error, leftOut, leftOutInUse) && writeMap(path, chk, keep, error);
}

bool Editor::exportContent(Bytes& chk, std::vector<ArchiveFile>& keep, std::string& error, std::vector<std::string>* leftOut,
                           std::vector<std::string>* leftOutInUse) {
    if (isProtectedMap()) return error = "The map is protected: StarDraft does not export it", false;
    finishFiles();
    if (!filesError_.empty()) {
        error = filesError_ + " (the export would lose them)";
        return false;
    }
    keep.clear();
    for (const ArchiveFile& f : files_) {
        if (keepInExport(f.name)) {
            keep.push_back(f);
            continue;
        }
        if (!canKeepInExport(f.name)) continue;  // (the layers: the export is flat; they are not the user's to count)
        if (leftOut) leftOut->push_back(f.name);
        if (leftOutInUse && namedInMap(f.name)) leftOutInUse->push_back(f.name);
    }
    chk = savedChk();
    DynamicState state = dyn_;
    dynamicSave(chk, files_, keep, true, true, state);  // (the exported map plays its dynamic triggers too)
    return true;
}

namespace {
// The lines of the export list: path -> on or off.
std::map<std::string, bool> readExportList(const ArchiveFile* file) {
    std::map<std::string, bool> out;
    if (!file) return out;
    std::string line;
    const auto take = [&] {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("on ", 0) == 0) out[line.substr(3)] = true;
        else if (line.rfind("off ", 0) == 0) out[line.substr(4)] = false;
        line.clear();
    };
    for (uint8_t b : file->data) {
        if (b == '\n') take();
        else line.push_back(char(b));
    }
    take();
    return out;
}
std::string exportListText(const std::map<std::string, bool>& list) {
    std::string text;
    for (const auto& [path, on] : list) text += (on ? "on " : "off ") + path + "\n";
    return text;
}
// The list as a file of the map, inside an undo step already taken. (No lines: no file.)
void storeExportList(std::vector<ArchiveFile>& files, const std::map<std::string, bool>& list) {
    std::erase_if(files, [](const ArchiveFile& f) { return f.name == kExportListFile; });
    const std::string text = exportListText(list);
    if (!text.empty()) files.push_back({kExportListFile, Bytes(text.begin(), text.end())});
}
bool ownFile(const std::string& name) { return name.rfind("stardraft\\", 0) == 0; }
// The dynamic triggers' files: StarDraft's own, but an export keeps them by default (the source goes with the map).
bool dynamicFile(const std::string& name) {
    return name == kDynamicBlocksFile || name == kDynamicTriggersSourceFile || name == kDynamicTriggersFile;
}
bool keptByDefault(const std::string& name) { return !ownFile(name) || dynamicFile(name); }
}  // namespace

bool Editor::canKeepInExport(const std::string& name) { return name != kLayersFile && name != kLayersBaseFile && name != kLayersCheckFile && name != kExportListFile; }

std::string Editor::terrainCheck() const {
    // (FNV-1a of the terrain, then of the units, doodads and sprites: the layers have those too. A file of an older
    // save has the terrain's only: layersStale compares that part.)
    auto hash = [&](std::initializer_list<SectionName> names) {
        uint32_t h = 2166136261u;
        for (const SectionName n : names)
            for (uint8_t b : chk_.effective(n)) h = (h ^ b) * 16777619u;
        return h;
    };
    char text[24];
    std::snprintf(text, sizeof text, "%08x %08x", hash({"MTXM"}), hash({"UNIT", "DD2 ", "THG2"}));
    return text;
}

Editor::LayerFold Editor::foldEditsIntoLayers(const Editor& before, std::vector<ArchiveFile>& files) {
    const auto find = [&](const char* name) -> ArchiveFile* {
        for (ArchiveFile& f : files)
            if (f.name == name) return &f;
        return nullptr;
    };
    ArchiveFile* stackFile = find(kLayersFile);
    ArchiveFile* baseFile = find(kLayersBaseFile);
    LayerStack stack;
    if (!stackFile || !baseFile || !LayerStack::parse(stackFile->data, stack)) return LayerFold::None;
    const auto flatten = [&] {
        std::erase_if(files, [](const ArchiveFile& f) { return f.name == kLayersFile || f.name == kLayersBaseFile || f.name == kLayersCheckFile; });
        return LayerFold::Flattened;
    };
    // (as the editor's check when a map opens: an older save's file has the terrain's part only)
    if (const ArchiveFile* check = find(kLayersCheckFile)) {
        const std::string was(check->data.begin(), check->data.end()), at = before.openCheck();
        if (was != at && !(was.size() == 8 && at.compare(0, 8, was) == 0)) return flatten();
    }
    if (width_ != before.width_ || height_ != before.height_ || era() != before.era() || !isomOk_ || !before.isomOk_) return flatten();
    // The corners that changed (the terrain asked for: the Background gets them, its edges are fitted again).
    std::map<std::pair<int, int>, uint16_t> changed;
    for (int y = -1; y <= int(height_) + 1; ++y)
        for (int x = -1; x <= int(width_) / 2 + 1; ++x)
            if (const uint16_t t = isom_.terrainAt(x, y); t && t != before.isom_.terrainAt(x, y)) changed[{x, y}] = t;
    // Tiles that changed where no corner did: placed tiles (as the editor's capture). With corners changed too, only those
    // that the terrain does not give: the others can be its other variants.
    std::map<std::pair<int, int>, uint16_t> placed;
    const TerrainLayer nowSection = layerTileSection(), wasSection = before.layerTileSection();
    if (nowSection.tiles.size() == wasSection.tiles.size()) {
        const int tw = int(nowSection.width);
        for (size_t k = 0; k < nowSection.tiles.size(); ++k) {
            if (nowSection.tiles[k] == wasSection.tiles[k]) continue;
            const int tx = int(k) % tw, ty = int(k) / tw, rx = tx / 2;
            bool nearChange = false;
            for (int cy = ty - 3; !nearChange && cy <= ty + 4; ++cy)
                for (int cx = rx - 3; !nearChange && cx <= rx + 4; ++cx) nearChange = changed.count({cx, cy}) > 0;
            if ((!nearChange && (changed.empty() || !tileIsFromIsom(nowSection, tx, ty))) || !nowSection.tiles[k]) placed[{tx, ty}] = nowSection.tiles[k];
        }
    }
    // The objects: each keeps its layer, new ones go to the Background.
    const LayerObjectLists was{before.units(), before.layerDoodads(), before.layerSprites()}, now{units(), layerDoodads(), layerSprites()};
    captureLayerObjects(stack, was, now, stack.owners(), -1);
    // (what the ops made: the layers must make it again, else they flatten. A linked duplicate made again from its
    // original, a layer over the edit, a hidden Background: the layers would not show the ops' work)
    const Chk made = chk_;
    std::vector<uint16_t> madeCorners;
    for (int y = -1; y <= int(height_) + 1; ++y)
        for (int x = -1; x <= int(width_) / 2 + 1; ++x) madeCorners.push_back(isom_.terrainAt(x, y));
    const auto objectKeys = [](const LayerObjectLists& o) {
        std::vector<Bytes> keys;
        for (const Unit& u : o.units) {
            Bytes b{0};
            u.encode(b);
            keys.push_back(std::move(b));
        }
        for (const Doodad& d : o.doodads) {
            Bytes b{1};
            for (uint32_t v : {uint32_t(d.id), uint32_t(d.x), uint32_t(d.y), uint32_t(d.owner), uint32_t(d.disabled), uint32_t(d.noOverlay)}) appendU32(b, v);
            keys.push_back(std::move(b));
        }
        for (const MapSprite& s : o.sprites) {
            Bytes b{2};
            for (uint32_t v : {uint32_t(s.id), uint32_t(s.x), uint32_t(s.y), uint32_t(s.owner), uint32_t(s.flags)}) appendU32(b, v);
            keys.push_back(std::move(b));
        }
        std::sort(keys.begin(), keys.end());
        return keys;
    };
    const std::vector<Bytes> madeObjects = objectKeys(now);
    const auto flattenToMade = [&] {
        chk_ = made;
        reload();
        return flatten();
    };
    // (a layer's placed tiles are not the terrain's: the first composing does not keep them in the Background)
    std::set<std::pair<int, int>> layerTiles;
    for (const MapLayer& l : stack.layers)
        for (const auto& [at, tile] : l.tiles) layerTiles.insert(at);
    noteLayerPlaced(std::move(layerTiles));
    Bytes base = before.layerBaseShown(baseFile->data, stack);
    if (!changed.empty() || !placed.empty()) {
        LayerStack one;
        MapLayer& l = one.add("", 0);
        l.corners = changed, l.tiles = placed;
        if (!composeLayers(base, one, nullptr, true)) return flattenToMade();
        base = layerBaseNow();
    }
    syncLinkedLayers(stack);
    if (!composeLayers(base, stack)) return flattenToMade();
    std::vector<uint16_t> composedCorners;
    for (int y = -1; y <= int(height_) + 1; ++y)
        for (int x = -1; x <= int(width_) / 2 + 1; ++x) composedCorners.push_back(isom_.terrainAt(x, y));
    if (composedCorners != madeCorners || objectKeys({units(), layerDoodads(), layerSprites()}) != madeObjects) return flattenToMade();
    stackFile->data = stack.serialize();
    baseFile->data = base;
    const std::string check = terrainCheck();
    if (ArchiveFile* f = find(kLayersCheckFile)) f->data = Bytes(check.begin(), check.end());
    else files.push_back({kLayersCheckFile, Bytes(check.begin(), check.end())});
    return LayerFold::Kept;
}

bool Editor::keepInExport(const std::string& name) const {
    if (!canKeepInExport(name)) return false;
    const std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    const auto it = list.find(name);
    return it != list.end() ? it->second : keptByDefault(name);
}

void Editor::setKeepInExport(const std::string& name, bool keep) {
    if (!canKeepInExport(name) || keepInExport(name) == keep) return;
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    if (keep == keptByDefault(name)) list.erase(name);  // (the default: no line)
    else list[name] = keep;
    const std::string text = exportListText(list);
    if (text.empty()) removeArchiveFile(kExportListFile);
    else setArchiveFiles({{kExportListFile, Bytes(text.begin(), text.end())}});
}

bool Editor::namedInMap(const std::string& name) const {
    const std::string wanted = lower(name);
    for (const SectionName section : {SectionName("STR "), SectionName("STRx")})
        if (const Section* s = chk_.find(section))
            for (auto it = s->data.begin(); it != s->data.end(); ++it) {
                it = std::search(it, s->data.end(), wanted.begin(), wanted.end(), [](uint8_t a, char b) { return char(std::tolower(a)) == b; });
                if (it == s->data.end()) break;
                const auto end = it + std::ptrdiff_t(wanted.size());
                if ((it == s->data.begin() || !*(it - 1)) && (end == s->data.end() || !*end)) return true;  // (the whole string, not a part of a text)
            }
    return false;
}

void Editor::removeQuietArchiveFiles(const std::vector<std::string>& names) {
    finishFiles();
    std::erase_if(files_, [&](const ArchiveFile& f) { return std::find(names.begin(), names.end(), f.name) != names.end(); });
}

void Editor::setQuietArchiveFile(const std::string& name, Bytes data) {
    finishFiles();
    const auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == name; });
    if (it != files_.end()) it->data = std::move(data);
    else files_.push_back({name, std::move(data)});
}

// --- Dynamic triggers ------------------------------------------------------------------------------------------------

namespace {
std::string fileText(const ArchiveFile* f) { return f ? std::string(f->data.begin(), f->data.end()) : std::string(); }
const ArchiveFile* fileIn(const std::vector<ArchiveFile>& files, const char* name) {
    for (const ArchiveFile& f : files)
        if (f.name == name) return &f;
    return nullptr;
}
}  // namespace

void Editor::dynamicOpen(const std::filesystem::path& path) {
    dyn_.eudProject = dynamicTriggersEudProjectMap(path);
    Bytes fp;
    std::string err;
    if (!readMapFile(path, fp, err, kDynamicTriggersFile)) return;  // no generated triggers
    if (dyn_.eudProject) return;                                    // (they stay as they are: TRG-112)
    const std::string text(fp.begin(), fp.end());
    DynamicTriggerOutput out;
    if (!DynamicTriggerOutput::parse(text, out)) {
        dyn_.stale = true;
        return;
    }
    Bytes source, blocks;
    const bool hasSource = readMapFile(path, source, err, kDynamicTriggersSourceFile);
    const bool hasBlocks = readMapFile(path, blocks, err, kDynamicBlocksFile);
    if (!hasSource && !hasBlocks) {
        dyn_.noSource = true;  // (nothing could build them again: they stay)
        return;
    }
    const uint32_t built = dynamicFingerprintSource(text);
    // (a changed text with no blocks is the source: it builds; with blocks, the blocks would replace it)
    // (no CRC: stardraft-cli wrote the text, not a build of these blocks)
    if (hasSource && hasBlocks && (!built || dynamicTextCrc(std::string(source.begin(), source.end())) != built)) {
        dyn_.textChanged = true;
        return;
    }
    if (!removeDynamicTriggers(chk_, out, err)) {  // (never removes what it cannot prove it made)
        dyn_.stale = true;
        // What is at the fingerprint's place now (another program's changed triggers): Build again waits until it goes.
        const Bytes trig = chk_.effective("TRIG");
        const size_t at = size_t(out.first) * 2400, len = size_t(out.count) * 2400;
        if (out.count && at + len <= trig.size())
            staleCount_ = out.count, staleCrc_ = dynamicBytesCrc(trig.data() + at, len), staleHead_ = dynamicBytesCrc(trig.data() + at, 2400);
    }
}

bool Editor::dynamicProgram(DynProgram& out, std::string& error) const {
    out = {};
    error.clear();
    const ArchiveFile* f = archiveFile(kDynamicBlocksFile);
    if (!f) {  // (a text with no blocks, as stardraft-cli dynamic-compile writes it: one code block)
        if (const ArchiveFile* text = archiveFile(kDynamicTriggersSourceFile)) out.blocks.push_back(dynamicCodeBlock(fileText(text)));
        return true;
    }
    return parseDynamicProgram(fileText(f), out, error);
}

bool Editor::setDynamicProgram(const DynProgram& p) {
    const ArchiveFile* f = archiveFile(kDynamicBlocksFile);
    if (p.blocks.empty()) {  // no dynamic triggers: the blocks, the text and the fingerprint go (one undo step)
        std::vector<std::string> names;
        for (const char* n : {kDynamicBlocksFile, kDynamicTriggersSourceFile, kDynamicTriggersFile})
            if (archiveFile(n)) names.push_back(n);
        return !names.empty() && removeArchiveFiles(names);
    }
    const std::string json = dynamicProgramJson(p);
    if (f && fileText(f) == json) return false;
    setArchiveFiles({{kDynamicBlocksFile, Bytes(json.begin(), json.end())}});
    return true;
}

bool Editor::dynamicBuildAgain() {
    DynamicTriggerOutput out;
    std::string err;
    const ArchiveFile* f = archiveFile(kDynamicTriggersFile);
    const bool fingerprint = f && DynamicTriggerOutput::parse(fileText(f), out);
    if (dyn_.textChanged) {
        // The generated triggers of the changed text go out of the map (one undo step): the blocks build them again.
        Chk work = chk_;
        if (!fingerprint || !removeDynamicTriggers(work, out, err)) return false;
        beginEdit();
        chk_ = std::move(work);
        reload();
        commit(false);
    } else if ((dyn_.stale || dyn_.noSource) && (!fingerprint || dynamicTriggersInMap(true) || staleInMap())) {
        // (the generated triggers are still in the map, as the fingerprint says or as the open found them (another
        // program changed them): a build would add a second copy; a fingerprint that does not read cannot say which)
        return false;
    }
    dyn_.stale = dyn_.textChanged = dyn_.noSource = false;
    return true;
}

// Is a run of `count` 2400-byte records with this CRC in TRIG (from record `from`; `head`: the first record's CRC, 0:
// not known)?
static bool trigHasRun(const Bytes& trig, size_t from, size_t count, uint32_t crc, uint32_t head) {
    constexpr size_t kRecord = 2400;
    const size_t n = trig.size() / kRecord;
    for (size_t i = from; count && i + count <= n; ++i) {
        const uint8_t* at = trig.data() + i * kRecord;
        if (head && dynamicBytesCrc(at, kRecord) != head) continue;
        if (dynamicBytesCrc(at, count * kRecord) == crc) return true;
    }
    return false;
}

bool Editor::staleInMap() const {
    return staleCount_ && trigHasRun(chk_.effective("TRIG"), 0, staleCount_, staleCrc_, staleHead_);
}

bool Editor::dynamicTriggersInMap(bool anywhere) const {
    DynamicTriggerOutput out;
    const ArchiveFile* f = archiveFile(kDynamicTriggersFile);
    const std::string text = fileText(f);
    if (!f || !DynamicTriggerOutput::parse(text, out) || !out.count) return false;
    // (the page asks at each paint: the answer is kept until the map or the fingerprint changes)
    const std::string key = std::to_string(revision_) + " " + std::to_string(dynamicTextCrc(text)) + (anywhere ? " a" : "");
    if (key == inMapKey_) return inMap_;
    inMapKey_ = key, inMap_ = false;
    // At the fingerprint's place and after it; anywhere: from the start (a deleted trigger before them moves them), a
    // window only where its first record is the block's first (when the fingerprint has it).
    return inMap_ = trigHasRun(chk_.effective("TRIG"), anywhere ? 0 : out.first, out.count, out.crc, anywhere ? dynamicFingerprintHead(text) : 0);
}

uint32_t Editor::dynamicSoundLength(const std::string& name) const {
    const ArchiveFile* f = archiveFile("staredit\\wav\\" + name);
    if (f && f->data.size() >= 4 && !std::memcmp(f->data.data(), "OggS", 4)) {  // an OGG file: its last page's position
        uint32_t ms = 0;
        std::string why;
        return stardraft::soundLength(std::string(f->data.begin(), f->data.end()), ".ogg", ms, why) ? ms : 0;
    }
    if (!f || f->data.size() < 12 || std::memcmp(f->data.data(), "RIFF", 4) || std::memcmp(f->data.data() + 8, "WAVE", 4)) return 0;
    uint32_t byteRate = 0, dataSize = 0;
    for (size_t at = 12; at + 8 <= f->data.size();) {  // (the chunks: fmt has the bytes a second, data the samples)
        uint32_t size;
        std::memcpy(&size, f->data.data() + at + 4, 4);
        if (!std::memcmp(f->data.data() + at, "fmt ", 4) && at + 20 <= f->data.size()) std::memcpy(&byteRate, f->data.data() + at + 16, 4);
        if (!std::memcmp(f->data.data() + at, "data", 4)) dataSize = size;
        if (size > f->data.size()) break;
        at += 8 + size + (size & 1);
    }
    return byteRate ? uint32_t(uint64_t(dataSize) * 1000 / byteRate) : 0;
}

void Editor::dynamicSave(Bytes& raw, const std::vector<ArchiveFile>& from, std::vector<ArchiveFile>& to, bool archive, bool exporting,
                         DynamicState& state) const {
    state.saved = true, state.built = state.usedLast = false, state.triggers = 0, state.error.clear();
    if (!dynamicBuilds()) return;  // (the generated triggers, if any, are in the map as classic triggers)
    const ArchiveFile* json = fileIn(from, kDynamicBlocksFile);
    const ArchiveFile* lastText = fileIn(from, kDynamicTriggersSourceFile);
    if (!json && !lastText && !fileIn(from, kDynamicTriggersFile)) return;  // no dynamic triggers: the map as it is
    // The last generated triggers are still in the map (an undo brought them back): a build would add a second copy.
    if (dynamicTriggersInMap(true)) {  // (anywhere: a trigger deleted before them moved them)
        state.inMap = true;
        return;
    }
    const auto put = [&](const char* name, const std::string& text) {
        if (!archive || (exporting && !keepInExport(name))) return;
        for (ArchiveFile& f : to)
            if (f.name == name) return void(f.data = Bytes(text.begin(), text.end()));
        to.push_back({name, Bytes(text.begin(), text.end())});
    };
    const auto drop = [&](const char* name) { std::erase_if(to, [&](const ArchiveFile& f) { return f.name == name; }); };
    if (!json && !lastText) return drop(kDynamicTriggersFile);  // no dynamic triggers: the map as it is
    Chk work = Chk::parse(raw);
    std::string text;
    if (json) {
        DynProgram p;
        std::string err;
        if (!parseDynamicProgram(fileText(json), p, err)) {
            state.error = err;
        } else if (p.blocks.empty()) {
            drop(kDynamicTriggersSourceFile), drop(kDynamicTriggersFile);
            return;
        } else {
            DynText t = generateDynamicText(p, work);
            if (t.hasErrors()) {
                for (const DynIssue& i : t.issues)
                    if (i.error) {
                        state.error = i.message;
                        break;
                    }
            } else {
                text = std::move(t.text);
            }
        }
    } else {
        text = fileText(lastText);
    }
    DynamicTriggerOptions options;
    options.soundLength = [this](const std::string& name) { return dynamicSoundLength(name); };
    DynamicTriggerResult result;
    DynamicTriggerError error;
    bool ok = !text.empty() && compileDynamicTriggers(work, text, nullptr, options, result, error);
    if (!ok && state.error.empty()) state.error = error.message;
    if (!ok && json && lastText && fileText(lastText) != text) {  // the last text that built
        text = fileText(lastText);
        work = Chk::parse(raw);
        ok = compileDynamicTriggers(work, text, nullptr, options, result, error);
        state.usedLast = ok;
    }
    if (!ok) return drop(kDynamicTriggersFile);  // (no generated triggers in the saved map; the text stays)
    raw = work.serialize();
    put(kDynamicTriggersSourceFile, text);
    uint32_t head = 0;  // (the first generated trigger's record: dynamicTriggersInMap finds the block fast with it)
    if (const Section* t = work.find("TRIG"); t && result.output.count && (size_t(result.output.first) + 1) * 2400 <= t->data.size())
        head = dynamicBytesCrc(t->data.data() + size_t(result.output.first) * 2400, 2400);
    put(kDynamicTriggersFile, dynamicFingerprintText(result.output, text, head));
    state.built = true;
    state.triggers = int(result.output.count);
}

Chk Editor::dynamicSavedChk(DynamicState* state) const {
    finishFiles();
    Bytes raw = savedChk();
    std::vector<ArchiveFile> files = files_;
    DynamicState s = dyn_;
    dynamicSave(raw, files_, files, true, false, s);
    if (state) *state = s;
    return Chk::parse(raw);
}

std::string Editor::notes() const {
    const ArchiveFile* f = archiveFile(kNotesFile);
    return f ? std::string(f->data.begin(), f->data.end()) : std::string();
}

void Editor::setNotes(const std::string& text) {
    if (text == notes()) return;
    if (text.empty()) removeArchiveFile(kNotesFile);
    else setArchiveFiles({{kNotesFile, Bytes(text.begin(), text.end())}});
}

void Editor::setArchiveFiles(std::vector<ArchiveFile> files, const std::vector<std::string>& gone) {
    if (files.empty()) return;
    std::vector<std::string> paths;
    for (const auto& f : files) paths.push_back(f.name);
    std::map<std::string, bool> list;
    bool listed = false;
    if (!gone.empty()) {
        finishFiles();
        list = readExportList(archiveFile(kExportListFile));
        for (const std::string& n : gone) paths.push_back(n), listed = list.erase(n) > 0 || listed;
        if (listed) paths.push_back(kExportListFile);
    }
    pushUndo(chk_, paths);
    std::erase_if(files_, [&](const ArchiveFile& f) { return std::find(gone.begin(), gone.end(), f.name) != gone.end(); });
    if (listed) storeExportList(files_, list);
    for (ArchiveFile& n : files) {
        auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n.name; });
        if (it != files_.end()) it->data = std::move(n.data);
        else files_.push_back(std::move(n));
    }
    commit(false);
}

bool Editor::removeArchiveFile(const std::string& name) {
    finishFiles();
    if (std::none_of(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == name; })) return false;
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    const bool listed = list.erase(name) > 0;
    if (listed) pushUndo(chk_, {name, kExportListFile});  // the undo step keeps the file
    else pushUndo(chk_, {name});
    std::erase_if(files_, [&](const ArchiveFile& f) { return f.name == name; });
    if (listed) storeExportList(files_, list);
    commit(false);
    return true;
}

bool Editor::removeArchiveFiles(const std::vector<std::string>& names) {
    finishFiles();
    std::vector<std::string> there;
    for (const std::string& n : names)
        if (std::any_of(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n; })) there.push_back(n);
    if (there.empty()) return false;
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    bool listed = false;
    for (const std::string& n : there) listed = list.erase(n) > 0 || listed;
    std::vector<std::string> kept = there;
    if (listed) kept.push_back(kExportListFile);
    pushUndo(chk_, kept);  // the undo step keeps the files
    std::erase_if(files_, [&](const ArchiveFile& f) { return std::find(there.begin(), there.end(), f.name) != there.end(); });
    if (listed) storeExportList(files_, list);
    commit(false);
    return true;
}

bool Editor::renameArchiveFile(const std::string& from, const std::string& to) {
    if (to.empty() || archiveFile(to)) return false;
    auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == from; });
    if (it == files_.end()) return false;
    // One step: the file's new path, the briefings that play it name the new path, and its export setting goes with it.
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    const auto line = list.find(from);
    const bool listed = line != list.end();
    if (listed) {
        list[to] = line->second;
        list.erase(from);
        pushUndo(chk_, {from, to, kExportListFile});
    } else {
        pushUndo(chk_, {from, to});
    }
    it->name = to;
    if (listed) storeExportList(files_, list);
    std::vector<BriefingTrigger> b = readBriefings(chk_, strings_);
    bool used = false;
    for (auto& t : b)
        for (auto& a : t.actions)
            if (a.wav == from) a.wav = to, used = true;
    if (used) writeBriefings(chk_, strings_, b);
    commit(false);
    return true;
}

std::vector<std::string> Editor::soundReferences() const {
    std::vector<std::string> out;
    const Bytes wav = chk_.effective("WAV ");
    for (size_t i = 0; i + 4 <= wav.size() && i < 512 * 4; i += 4) {
        const uint32_t id = uint32_t(wav[i] | wav[i + 1] << 8 | wav[i + 2] << 16 | uint32_t(wav[i + 3]) << 24);
        if (!id || id > strings_.size()) continue;
        const std::string& path = strings_.get(id);
        if (!path.empty() && !archiveFile(path) && std::find(out.begin(), out.end(), path) == out.end()) out.push_back(path);
    }
    return out;
}

void Editor::addSoundReference(const std::string& path) {
    if (path.empty() || archiveFile(path)) return;
    for (const auto& r : soundReferences())
        if (r == path) return;
    beginEdit();
    uint32_t id = 0;
    for (uint32_t i = 1; i <= strings_.size() && !id; ++i)
        if (strings_.get(i) == path) id = i;
    if (!id) id = strings_.add(path);
    Bytes wav = chk_.effective("WAV ");
    wav.resize(512 * 4, 0);
    for (size_t i = 0; i < 512 * 4; i += 4)
        if (!(wav[i] | wav[i + 1] | wav[i + 2] | wav[i + 3])) {
            for (int b = 0; b < 4; ++b) wav[i + size_t(b)] = uint8_t(id >> (8 * b));
            break;
        }
    strings_.write(chk_);
    chk_.set("WAV ", std::move(wav));
    commit(false);
}

bool Editor::removeSoundReference(const std::string& path) {
    Bytes wav = chk_.effective("WAV ");
    bool found = false;
    for (size_t i = 0; i + 4 <= wav.size(); i += 4) {
        const uint32_t id = uint32_t(wav[i] | wav[i + 1] << 8 | wav[i + 2] << 16 | uint32_t(wav[i + 3]) << 24);
        if (id && id <= strings_.size() && strings_.get(id) == path) std::fill(wav.begin() + long(i), wav.begin() + long(i) + 4, uint8_t(0)), found = true;
    }
    if (!found) return false;
    beginEdit();
    chk_.set("WAV ", std::move(wav));
    commit(false);
    return true;
}

std::vector<std::string> Editor::startLocationProblems() const {
    std::vector<std::string> out;
    bool owns[8] = {}, starts[8] = {};
    int count = 0;
    for (const Unit& u : units_) {
        count += u.type == kStartLocationUnit;
        if (u.owner < 8) (u.type == kStartLocationUnit ? starts : owns)[u.owner] = true;
    }
    for (int p = 0; p < 8; ++p)
        if (owns[p] && !starts[p]) out.push_back("Player " + std::to_string(p + 1) + " owns units but has no start location");
    if (count < 2) out.push_back("At least two start locations must be on the map (" + std::to_string(count) + " now)");
    return out;
}

std::vector<std::string> Editor::playabilityProblems(bool startLocations) const {
    std::vector<std::string> out = startLocations ? startLocationProblems() : std::vector<std::string>{};
    int playing = 0, humans = 0;
    const Bytes slots = gameSlots();
    bool starts[8] = {};
    for (const Unit& u : units_)
        if (u.type == kStartLocationUnit && u.owner < 8) starts[u.owner] = true;
    for (int p = 0; p < 8; ++p) {  // (a player with no start location does not play, whatever the slot's type)
        const Controller c = Controller(slots[size_t(p)]);
        playing += starts[p] && (c == Controller::Human || c == Controller::Computer);
        humans += starts[p] && c == Controller::Human;
    }
    if (playing < 2) out.push_back("At least two players must be human or computer (" + std::to_string(playing) + " now)");
    if (!humans) out.push_back("At least one player must be human");
    return out;
}

int Editor::placeStartLocations() {
    if (!isOpen() || kStartLocationUnit >= types_.size()) return 0;
    const UnitType& t = types_[kStartLocationUnit];
    const int W = width_ * 32, H = height_ * 32;
    const int reach = 64 * 32;  // px: a start location for a player's units goes at most this far from their middle
    auto hasStart = [this](int p) {
        return std::any_of(units_.begin(), units_.end(), [p](const Unit& u) { return u.type == kStartLocationUnit && u.owner == p; });
    };
    auto startCount = [this] { return int(std::count_if(units_.begin(), units_.end(), [](const Unit& u) { return u.type == kStartLocationUnit; })); };
    // Each start location goes straight into the units: no symmetry copies and no selection change, as placeUnit would make.
    int placed = 0;
    auto put = [&](int p, const std::pair<uint16_t, uint16_t>& xy) {
        if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) return;
        Unit u = makeUnit(t, uint8_t(p), xy.first, xy.second);
        u.serial = nextFreeSerial(units_);
        units_.push_back(u);
        ++placed;
    };
    const bool own = !inStroke_;  // (inside a mouse stroke, the stroke is one undo step: it goes on)
    if (own) beginStroke();
    // A player that owns units and has no start location: the nearest spot to the middle of its units where it fits.
    for (int p = 0; p < 8; ++p) {
        int64_t sx = 0, sy = 0, n = 0;
        for (const Unit& u : units_)
            if (u.owner == p && u.type != kStartLocationUnit) sx += u.x, sy += u.y, ++n;
        if (!n || hasStart(p)) continue;
        const Unit probe = makeUnit(t, uint8_t(p), uint16_t(sx / n), uint16_t(sy / n));
        if (const auto spot = findValidPosition(probe, reach)) put(p, *spot);
    }
    // Fewer than two start locations: the next player in the game without one (the humans first, then the computers) gets
    // one where the start locations the map has are farthest; the first one, when there is none, near the middle of the map.
    if (startCount() < 2) {
        std::vector<int> order;
        for (Controller c : {Controller::Human, Controller::Computer})
            for (int p = 0; p < 8; ++p)
                if (player(p).controller == c && !hasStart(p)) order.push_back(p);
        for (int p : order) {
            if (startCount() >= 2) break;
            std::vector<std::pair<int, int>> at;
            for (const Unit& u : units_)
                if (u.type == kStartLocationUnit) at.emplace_back(u.x, u.y);
            std::optional<std::pair<uint16_t, uint16_t>> spot;
            if (at.empty()) {
                spot = findValidPosition(makeUnit(t, uint8_t(p), uint16_t(W / 2), uint16_t(H / 2)), std::max(W, H));
            } else {
                std::vector<std::pair<int64_t, std::pair<int, int>>> cand;  // (the squared distance to the nearest, the spot)
                const int step = 32;  // px: the grid of the candidate spots (a start location is a building: it snaps to 32)
                for (int y = step / 2; y < H; y += step)
                    for (int x = step / 2; x < W; x += step) {
                        int64_t best = std::numeric_limits<int64_t>::max();
                        for (const auto& [ax, ay] : at) best = std::min(best, int64_t(x - ax) * (x - ax) + int64_t(y - ay) * (y - ay));
                        cand.push_back({best, {x, y}});
                    }
                std::stable_sort(cand.begin(), cand.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                for (const auto& [d, xy] : cand) {
                    if (const auto ok = findValidPosition(makeUnit(t, uint8_t(p), uint16_t(xy.first), uint16_t(xy.second)), 0)) {
                        spot = ok;
                        break;
                    }
                }
            }
            if (!spot) break;  // no spot fits: the next player would search as long for nothing
            put(p, *spot);
        }
    }
    if (placed) {
        writeUnits(chk_, units_);
        commit(false);
    }
    if (own) endStroke();
    return placed;
}

bool Editor::makeTriggerRunner(int p) {
    if (!isOpen() || p < 0 || p >= 8 || kStartLocationUnit >= types_.size()) return false;
    const bool owns = std::any_of(units_.begin(), units_.end(), [p](const Unit& u) { return u.owner == p; });
    std::optional<std::pair<uint16_t, uint16_t>> spot;
    if (!owns) {  // (near the top left corner: out of the way of the map's own start locations)
        if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) return false;
        spot = findValidPosition(makeUnit(types_[kStartLocationUnit], uint8_t(p), 64, 48), std::max(width_, height_) * 32);
        if (!spot) return false;
    }
    const bool own = !inStroke_;
    if (own) beginStroke();
    Player pl = player(p);
    if (pl.controller != Controller::Computer) {
        pl.controller = Controller::Computer;
        setPlayer(p, pl);
    }
    if (spot) {
        Unit u = makeUnit(types_[kStartLocationUnit], uint8_t(p), spot->first, spot->second);
        u.serial = nextFreeSerial(units_);
        units_.push_back(u);
        writeUnits(chk_, units_);
        commit(false);
    }
    if (own) endStroke();
    return true;
}

void Editor::renameInComments(int location, const std::string& from, const std::string& to) {
    const UnitDataLoader* mod = data_.unitDataLoader();
    if (!mod || !mod->renameInComment || from.empty() || from == to) return;
    // (another location with the old name or the new one: the lines' name could be either, so they stay as they are)
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    for (int k = 0; k < int(locations_.size()); ++k)
        if (k != location && locationUsed(k) && (lower(locationName(k)) == lower(from) || lower(locationName(k)) == lower(to))) return;
    ClassicTriggers t = readClassicTriggers(chk_);
    // The strings that something other than a Comment uses (a message, a sound, a name): a Comment's new text goes into
    // a new string there, so that the other use keeps its text.
    std::set<uint32_t> others;
    for (const ClassicTrigger& tr : t.triggers)
        for (const ClassicAction& a : tr.actions)
            if (a.type && a.type != 47) others.insert(a.text), others.insert(a.wav);
    for (const Location& l : locations_) others.insert(l.nameString);
    for (int s = 0; s < 256; ++s)
        if (const Bytes& sw = chk_.effective("SWNM"); size_t(s) * 4 + 4 <= sw.size())
            others.insert(uint32_t(sw[size_t(s) * 4] | sw[size_t(s) * 4 + 1] << 8 | sw[size_t(s) * 4 + 2] << 16 | uint32_t(sw[size_t(s) * 4 + 3]) << 24));
    std::map<uint32_t, uint32_t> moved;  // (a shared string: its Comments' new string)
    bool triggersChanged = false;
    for (ClassicTrigger& tr : t.triggers)
        for (ClassicAction& a : tr.actions) {
            if (a.type != 47 || !a.text || a.text > strings_.size()) continue;  // (Comments)
            if (auto m = moved.find(a.text); m != moved.end()) {
                a.text = m->second, triggersChanged = true;
                continue;
            }
            const std::string was = strings_.get(a.text);
            const std::string now = mod->renameInComment(was, from, to);
            if (now == was) continue;
            if (others.count(a.text)) {
                const uint32_t id = uint32_t(strings_.add(now));
                moved[a.text] = id, a.text = id, triggersChanged = true;
            } else {
                strings_.set(a.text, now);
                others.insert(a.text);  // (done: another Comment with it has the new text already)
                moved[a.text] = a.text;
            }
        }
    if (triggersChanged) writeClassicTriggers(chk_, t);
}

void Editor::renameLocation(int i, const std::string& name) {
    if (i < 0 || i >= int(locations_.size()) || name.empty()) return;
    beginEdit();
    renameInComments(i, locationName(i), name);
    Location& l = locations_[i];
    if (l.nameString) strings_.set(l.nameString, name);
    else l.nameString = uint16_t(strings_.add(name));
    strings_.write(chk_);
    writeLocations(chk_, locations_);
    commit(false);
}

uint16_t Editor::locationElevation(int i) const {
    return i >= 0 && i < int(locations_.size()) ? uint16_t(locations_[i].elevation & LocationElevation::All) : 0;
}

bool Editor::setLocationElevation(int i, uint16_t excluded) {
    if (i < 0 || i >= int(locations_.size())) return false;
    Location& l = locations_[i];
    const uint16_t value = uint16_t((l.elevation & ~LocationElevation::All) | (excluded & LocationElevation::All));
    if (value == l.elevation) return false;
    beginEdit();
    l.elevation = value;
    writeLocations(chk_, locations_);
    commit(false);
    return true;
}

bool Editor::editLocation(int i, const LocationEdit& edit, std::string* error) {
    if (i < 0 || i >= int(locations_.size()) || (i != kAnywhereLocation && !locationUsed(i))) {
        if (error) *error = "There is no location " + std::to_string(i + 1);
        return false;
    }
    Location l = locations_[size_t(i)];
    const int axes = edit.invertedAxes >= 0 && i != kAnywhereLocation ? (edit.invertedAxes & 3) : locationInvertedAxes(i);
    if (edit.asTyped) {  // the edges as they are (an inverted location: left more than right, or top more than bottom)
        const Rect& r = edit.rect;
        if (i != kAnywhereLocation) {
            // An edge as the location has it stays (also one of 2^31 or more, which locationEdges gives as less than 0).
            const Rect now = locationEdges(i);
            const int typed[4] = {r.left, r.top, r.right, r.bottom}, had[4] = {now.left, now.top, now.right, now.bottom};
            uint32_t* edges[4] = {&l.left, &l.top, &l.right, &l.bottom};
            for (int k = 0; k < 4; ++k) {
                if (typed[k] == had[k]) continue;
                if (typed[k] == had[(k + 2) % 4]) {  // the other edge of its axis (the edges swapped): its raw value
                    *edges[k] = uint32_t(had[(k + 2) % 4]);
                    continue;
                }
                if (typed[k] < 0) {
                    if (error) *error = "An edge is less than 0";
                    return false;
                }
                *edges[k] = uint32_t(typed[k]);
            }
        }
    } else if (axes != locationInvertedAxes(i)) {  // another inversion: the same edges, from the lower value to the higher
        const Rect n = locationRect(i);
        l.left = uint32_t(n.left), l.top = uint32_t(n.top), l.right = uint32_t(n.right), l.bottom = uint32_t(n.bottom);
        if (axes & 1) std::swap(l.left, l.right);
        if (axes & 2) std::swap(l.top, l.bottom);
    }
    if (!edit.asTyped && i != kAnywhereLocation && !(edit.rect.left == locationRect(i).left && edit.rect.top == locationRect(i).top &&
                                    edit.rect.right == locationRect(i).right && edit.rect.bottom == locationRect(i).bottom)) {
        const Rect& r = edit.rect;
        if (r.right <= r.left || r.bottom <= r.top) {
            if (error) *error = r.right <= r.left ? "Right must be more than left" : "Bottom must be more than top";
            return false;
        }
        const int w = int(width_) * 32, h = int(height_) * 32;
        l.left = uint32_t(std::clamp(r.left, 0, w - 1));
        l.top = uint32_t(std::clamp(r.top, 0, h - 1));
        l.right = uint32_t(std::clamp(r.right, int(l.left) + 1, w));
        l.bottom = uint32_t(std::clamp(r.bottom, int(l.top) + 1, h));
        // new edges: inverted on the axes (as it was, or as the edit sets)
        if (axes & 1) std::swap(l.left, l.right);
        if (axes & 2) std::swap(l.top, l.bottom);
    }
    l.elevation = uint16_t((l.elevation & ~LocationElevation::All) | (edit.excluded & LocationElevation::All));
    const bool rename = !edit.name.empty() && edit.name != locationName(i);
    const Location& was = locations_[size_t(i)];
    if (!rename && l.left == was.left && l.top == was.top && l.right == was.right && l.bottom == was.bottom && l.elevation == was.elevation)
        return false;
    beginEdit();
    if (rename) {
        renameInComments(i, locationName(i), edit.name);
        if (l.nameString) strings_.set(l.nameString, edit.name);
        else l.nameString = uint16_t(strings_.add(edit.name));
        strings_.write(chk_);
    }
    locations_[size_t(i)] = l;
    writeLocations(chk_, locations_);
    commit(false);
    return true;
}

void Editor::deleteLocation(int i) {
    if (!locationUsed(i)) return;
    beginEdit();
    if (locations_[i].nameString) strings_.set(locations_[i].nameString, "");
    locations_[i] = Location{};
    strings_.write(chk_);
    writeLocations(chk_, locations_);
    removeLocationSelection(i);
    commit(false);
}

std::vector<int> Editor::selectedLocations() const {
    std::vector<int> out;
    if (!locationUsed(selectedLocation_)) return out;
    for (int i : selectedLocations_)
        if (locationUsed(i) && std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
    if (std::find(out.begin(), out.end(), selectedLocation_) == out.end()) out.push_back(selectedLocation_);
    return out;
}

bool Editor::locationSelected(int i) const {
    const std::vector<int> sel = selectedLocations();
    return std::find(sel.begin(), sel.end(), i) != sel.end();
}

void Editor::addLocationSelection(int i) {
    if (!locationUsed(i)) return;
    selectedLocations_ = selectedLocations();  // (none while no location is selected)
    if (std::find(selectedLocations_.begin(), selectedLocations_.end(), i) == selectedLocations_.end()) selectedLocations_.push_back(i);
    selectedLocation_ = i;
}

void Editor::removeLocationSelection(int i) {
    std::erase(selectedLocations_, i);
    if (selectedLocation_ != i) return;
    selectedLocation_ = -1;
    for (auto it = selectedLocations_.rbegin(); it != selectedLocations_.rend(); ++it)
        if (locationUsed(*it)) {
            selectedLocation_ = *it;
            break;
        }
}

}  // namespace stardraft
