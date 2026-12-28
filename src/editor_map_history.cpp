// The map's history in the editor (stardraft/map_history.h): which parts of the map it covers, an entry for each undo
// step, an earlier state back on the map or in a file of its own.

#include <algorithm>
#include <array>
#include <cctype>
#include <ctime>
#include <map>
#include <utility>

#include "stardraft/editor.h"
#include "stardraft/isom_lay.h"

namespace stardraft {

namespace {

// The sections that the map editor's tools change: the size and the tileset, the terrain, the doodads, the sprites, the
// units, the locations and the fog. The triggers, the map's properties and the strings are not in it.
constexpr std::array<SectionName, 10> kCovered{SectionName("DIM "), SectionName("ERA "), SectionName("ISOM"), SectionName("MTXM"), SectionName("TILE"),
                                               SectionName("DD2 "), SectionName("THG2"), SectionName("UNIT"), SectionName("MRGN"), SectionName("MASK")};
constexpr const char* kCoversPart = "map:covers";        // the names of the sections that the state covers
constexpr const char* kProtectedPart = "map:protected";  // a byte for each tile (Editor::protectedTiles; none: no part)
constexpr const char* kNamesPart = "map:names";          // the locations' names: u16 the location, u16 the length, the text
constexpr const char* kOrderPart = "map:locations";      // Editor::locationOrder (none: no location moved)
constexpr const char* kLayerFiles[] = {kLayersFile, kLayersBaseFile};

bool coveredBy(const Bytes& covers, SectionName n) {
    for (size_t i = 0; i + 4 <= covers.size(); i += 4)
        if (std::equal(n.c.begin(), n.c.end(), covers.begin() + long(i), [](char a, uint8_t b) { return uint8_t(a) == b; })) return true;
    return false;
}

void put16(Bytes& b, size_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }

// The sections of the state in the map, in their places: as they stand when the map has the same ones, else each one
// after as many of the other sections as it had before it then.
void putSections(Chk& chk, const HistoryState& s) {
    const Bytes* covers = s.find(kCoversPart);
    if (!covers) return;
    std::vector<const HistoryPart*> parts;
    std::vector<SectionName> names;
    for (const HistoryPart& p : s.parts)
        if (p.key.rfind("chk:", 0) == 0 && p.key.size() >= 8) {
            SectionName n;
            std::copy_n(p.key.begin() + 4, 4, n.c.begin());
            parts.push_back(&p), names.push_back(n);
        }
    std::vector<Section*> here;
    for (Section& sec : chk.sections)
        if (coveredBy(*covers, sec.name)) here.push_back(&sec);
    if (std::equal(here.begin(), here.end(), names.begin(), names.end(), [](const Section* a, SectionName b) { return a->name == b; })) {
        for (size_t i = 0; i < here.size(); ++i)
            if (here[i]->data != parts[i]->data) here[i]->data = parts[i]->data;
        return;
    }
    std::vector<Section> others, out;
    for (Section& sec : chk.sections)
        if (!coveredBy(*covers, sec.name)) others.push_back(std::move(sec));
    size_t next = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        for (uint32_t k = 0; k < parts[i]->gap && next < others.size(); ++k) out.push_back(std::move(others[next++]));
        out.push_back({names[i], parts[i]->data});
    }
    while (next < others.size()) out.push_back(std::move(others[next++]));
    chk.sections = std::move(out);
}

}  // namespace

HistoryState Editor::historyState(const Chk& chk) const {
    HistoryState s;
    Bytes covers;
    for (const SectionName n : kCovered) covers.insert(covers.end(), n.c.begin(), n.c.end());
    uint32_t gap = 0;
    std::map<std::string, int> before;  // (the sections with this name)
    for (const Section& sec : chk.sections) {
        if (!coveredBy(covers, sec.name)) {
            ++gap;
            continue;
        }
        std::string key = "chk:" + sec.name.str();
        if (const int n = before[key]++) key += "#" + std::to_string(n);
        s.parts.push_back({std::move(key), sec.data, gap});
        gap = 0;
    }
    s.parts.push_back({kCoversPart, std::move(covers)});
    if (!protected_.empty()) s.parts.push_back({kProtectedPart, protected_});
    Bytes names;
    const StringTable strings = StringTable::read(chk);
    const std::vector<Location> locations = readLocations(chk);
    for (size_t i = 0; i < locations.size(); ++i)
        if (const uint16_t id = locations[i].nameString) {
            const std::string& text = strings.get(id);
            const size_t n = std::min<size_t>(text.size(), 0xFFFF);
            put16(names, i), put16(names, n);
            names.insert(names.end(), text.begin(), text.begin() + long(n));
        }
    if (!names.empty()) s.parts.push_back({kNamesPart, std::move(names)});
    if (!locationOrder_.empty()) s.parts.push_back({kOrderPart, locationOrder_});
    for (const char* name : kLayerFiles)
        if (const ArchiveFile* f = archiveFile(name)) s.parts.push_back({std::string("file:") + name, f->data});
    return s;
}

bool Editor::canKeepHistory() const {
    std::string ext = path_.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return mapHistoryOn && open_ && !isProtectedMap() && ext != ".chk" && chk_.sections.size() < HistoryState::kMaxParts - 16;
}

void Editor::setKeepHistory(bool on) {
    if (!open_ || on == keepsHistory() || (on && !canKeepHistory())) return;
    history_.reset(), historyAt_.clear(), historyDraws_ = editDraws_ = seedDraws_, historyProblem_.clear();
    if (on) {
        finishFiles();
        if (!mapSeed_) mapSeed_ = historyState(chk_).hash64() | 1;  // (no program gave one: a test, the command line)
        history_ = std::make_unique<MapHistory>();
        history_->start(historyState(chk_));
        historyAt_[state_] = 0;
    }
    modified_ = true, savedState_ = 0;  // (the file has the old setting until the next save, also after an undo)
    revision_ = nextRevision();
}

bool Editor::nameSnapshot(size_t n, const std::string& name) {
    if (!history_ || inStroke_) return false;
    recordHistory(chk_);
    if (!history_->setLabel(n, name)) return false;
    modified_ = true, savedState_ = 0;
    revision_ = nextRevision();
    return true;
}

const MapHistory* Editor::history() {
    recordHistory(chk_);
    return history_.get();
}

void Editor::recordHistory(const Chk& chk) {
    if (!history_ || inStroke_ || looking_) return;
    if (const auto it = historyAt_.find(state_); it != historyAt_.end() && it->second == history_->size()) return;
    addHistory({}, chk);
}

void Editor::beginLaying() {
    layFrom_.clear();
    if (history_) layFrom_ = terrain_.tiles, laySteps_.assign(layFrom_.size(), 0), layStep_ = 0;
}

void Editor::layTiles() {
    if (!inStroke_ || layFrom_.empty() || layFrom_.size() != terrain_.tiles.size()) return;
    bool any = false;
    for (size_t i = 0; i < layFrom_.size(); ++i)
        if (!laySteps_[i] && terrain_.tiles[i] != layFrom_[i]) laySteps_[i] = layStep_ + 1, any = true;
    layStep_ += any;
}

void Editor::endLaying() {
    laid_.clear();
    if (layFrom_.size() == terrain_.tiles.size() && layStep_ > 1) {  // (a stroke of one step says nothing)
        std::vector<uint32_t> steps;
        for (size_t i = 0; i < layFrom_.size(); ++i)
            if (terrain_.tiles[i] != layFrom_[i]) steps.push_back(laySteps_[i] ? laySteps_[i] - 1 : layStep_ - 1);
        if (!steps.empty()) laid_ = packHistorySteps(steps);
    }
    laidState_ = laid_.empty() ? 0 : state_;
    layFrom_.clear();
}

void Editor::addHistory(HistoryEntry e, const Chk& chk) {
    HistoryState now = historyState(chk);
    if (e.name.empty()) {
        const StepName n = historyStepName(history_->tip(), now);
        e.name = n.text, e.count = n.count;
    }
    e.time = int64_t(std::time(nullptr));
    if (e.kind == HistoryEntry::Kind::Edit && laidState_ == state_) e.laid = laid_;
    e.seedFrom = historyDraws_, e.seedTo = std::max(historyDraws_, editDraws_);
    if (history_->add(std::move(e), std::move(now))) {
        historyDraws_ = std::max(historyDraws_, editDraws_);
        std::erase_if(historyAt_, [&](const auto& at) { return at.second >= history_->size(); });  // (what an undo left)
    }
    historyAt_[state_] = history_->size();
}

// What the history covers changed with no edit (layers that another program's save made stale go at the open): that is how
// the map is after the newest entry.
void Editor::amendHistory() {
    if (!history_ || inStroke_ || looking_) return;
    history_->amend(historyState(chk_));
    historyAt_[state_] = history_->size();
}

// After an undo or a redo: the map is as at an entry it knows, or (a state from before the history) something new.
void Editor::historyMoved() {
    if (!history_) return;
    const auto it = historyAt_.find(state_);
    if (it != historyAt_.end() && (it->second == history_->size() || history_->moveTo(it->second, historyState(chk_)))) return;
    addHistory({}, chk_);
}

void Editor::openHistory(const Bytes& data) {
    if (isProtectedMap()) return;  // (view only: no save, no export)
    if (!mapHistoryOn) return void(historyProblem_ = "This version keeps no history");  // (the file stays, as one that does not read)
    if (!canKeepHistory()) return void(historyProblem_ = "The history is damaged");
    auto h = std::make_unique<MapHistory>();
    bool newer = false;
    if (!MapHistory::parse(data, *h, historyProblem_, &newer)) return;  // (save leaves the file as it is)
    history_ = std::move(h);
    mapSeed_ = history_->mapSeed, seedDraws_ = editDraws_ = historyDraws_ = history_->seedDraws;
    if (!mapSeed_) mapSeed_ = history_->tip().hash64() | 1;
    finishFiles();  // (the layers are a part of it)
    if (const Bytes* order = history_->tip().find(kOrderPart); order && locationOrder_.empty()) locationOrder_ = *order;
    HistoryEntry e;
    e.kind = HistoryEntry::Kind::Outside, e.name = "Changed in another program";
    addHistory(std::move(e), chk_);
}

void Editor::storeHistory() {
    if (!history_) {
        if (historyProblem_.empty()) removeQuietArchiveFiles({kHistoryFile});
        return;
    }
    recordHistory(chk_);
    history_->mapSeed = mapSeed_, history_->seedDraws = seedDraws_;
    setQuietArchiveFile(kHistoryFile, history_->serialize());
}

Bytes Editor::historyFile() {
    if (!history_) return {};
    storeHistory();
    const ArchiveFile* f = archiveFile(kHistoryFile);
    return f ? f->data : Bytes{};
}

void Editor::takeHistory(const Bytes& file) {
    if (file.empty() || history_ || !historyProblem_.empty() || !canKeepHistory()) return;
    const bool saved = !modified_;
    openHistory(file);
    if (!history_) return historyProblem_.clear();
    modified_ = true, savedState_ = 0, revision_ = nextRevision();  // (its file does not have it)
    if (saved) takenRevision_ = revision_;
}

bool Editor::historyChk(const HistoryState& s, Chk& out) const {
    out = chk_;
    putSections(out, s);
    uint16_t w = 0, h = 0;
    if (!readDimensions(out, w, h) || !w || !h) return false;
    // The locations' names: the strings are not in the history, so a name goes back into its string when no other field
    // uses that, else it gets another one.
    std::vector<Location> locations = readLocations(out);
    StringTable strings = StringTable::read(out);
    std::map<uint32_t, int> uses;
    for (const StringUse& u : stardraft::mapStringUses(out)) ++uses[u.id];
    std::vector<std::pair<size_t, std::string>> wanted;
    std::map<std::pair<uint32_t, std::string>, int> together;  // (locations that share a string and its text)
    if (const Bytes* names = s.find(kNamesPart))
        for (size_t at = 0; at + 4 <= names->size();) {
            const size_t i = (*names)[at] | (*names)[at + 1] << 8, n = (*names)[at + 2] | (*names)[at + 3] << 8;
            at += 4;
            if (i >= locations.size() || n > names->size() - at) break;
            wanted.push_back({i, std::string(names->begin() + long(at), names->begin() + long(at + n))});
            ++together[{locations[i].nameString, wanted.back().second}];
            at += n;
        }
    bool changed = false;
    std::map<std::pair<uint32_t, std::string>, uint32_t> now;  // (the string that these locations share now)
    for (const auto& [i, text] : wanted) {
        uint16_t& id = locations[i].nameString;
        if (!id || strings.get(id) == text) continue;
        const std::pair<uint32_t, std::string> group{id, text};
        const auto [it, first] = now.try_emplace(group, id);
        if (first) {
            if (uses[id] > together[group]) {
                uint32_t to = 1;
                while (to <= strings.size() && (!strings.get(to).empty() || uses[to] > 0)) ++to;
                if (to > 0xFFFF) return false;
                uses[id] -= together[group], uses[to] += together[group];
                it->second = to;
            }
            strings.set(it->second, text);
        }
        id = uint16_t(it->second), changed = true;
    }
    if (changed) {
        strings.write(out);
        const Bytes* was = s.find("chk:MRGN");
        writeLocations(out, locations);
        if (was) {  // (only the names' ids are not the state's: the rest stays byte for byte)
            Bytes data = *was;
            for (size_t i = 0; i < locations.size() && i * 20 + 20 <= data.size(); ++i)
                data[i * 20 + 16] = uint8_t(locations[i].nameString), data[i * 20 + 17] = uint8_t(locations[i].nameString >> 8);
            out.set("MRGN", std::move(data));
        }
    }
    return true;
}

std::unique_ptr<IsomLay> Editor::isomLay(const Chk& from, const Chk& to, const LayOrder& order) const {
    if (readEra(from) != loadedEra_ || readEra(to) != loadedEra_ || tileset_.groups.empty()) return nullptr;
    return IsomLay::make(from, to, order, tileset_, modTable_.get(), [this](uint8_t e) { return templateTileset(e); });
}

void Editor::swapLook(HistoryLook& l) {
    using std::swap;
    swap(chk_, l.chk_), swap(width_, l.width_), swap(height_, l.height_), swap(era_, l.era_);
    swap(terrain_, l.terrain_), swap(units_, l.units_), swap(locations_, l.locations_), swap(doodads_, l.doodads_);
    swap(sprites_, l.sprites_), swap(strings_, l.strings_);
    swap(selection_, l.selection_), swap(selectedLocations_, l.selectedLocations_), swap(selectedLocation_, l.selectedLocation_);
    swap(locationOrder_, l.locationOrder_);
    swap(protected_, l.protected_), swap(protectedCount_, l.protectedCount_), swap(protectedRevision_, l.protectedRevision_);
    swap(revision_, l.revision_), swap(terrainRevision_, l.terrainRevision_), swap(loadMark_, l.loadMark_), swap(state_, l.state_);
    swap(colorRowsRevision_, l.colorRowsRevision_), swap(isomOk_, l.isomOk_);
    if (l.otherArt_) swap(tileset_, l.art_->tileset), swap(doodadTypes_, l.art_->doodadTypes);
    looking_ = !looking_;
}

bool HistoryLook::set(const Editor& ed, const HistoryState& s, bool edit, std::string& error) {
    if (ed.looking()) return false;
    const bool fresh = !has_ || base_ != ed.revision();
    if (fresh) chk_ = ed.chk(), base_ = ed.revision();
    const Bytes* names = s.find(kNamesPart);
    putSections(chk_, s);
    uint16_t w = 0, h = 0;
    has_ = readDimensions(chk_, w, h) && w && h;
    if (!has_) return error = "The history is damaged", false;
    const uint16_t era = readEra(chk_);
    otherArt_ = era != ed.era();
    if (otherArt_ && (!art_ || art_->era != era)) {
        art_ = std::make_unique<Art>();
        art_->era = era;
        if (!art_->tileset.load(ed.data_, era, error)) return art_.reset(), otherArt_ = has_ = false;
        if (ed.modTerrainsOverride_) art_->tileset.modTerrains = *ed.modTerrainsOverride_;
        if (ed.groupLimit_ && art_->tileset.groups.size() > ed.groupLimit_) art_->tileset.groups.resize(ed.groupLimit_);
        std::string none;
        art_->doodadTypes.load(ed.data_, art_->tileset, era, none);
    }
    TerrainLayer t = readTerrain(chk_, "MTXM");
    if (fresh || era != era_ || t.width != terrain_.width || t.tiles != terrain_.tiles) terrain_ = std::move(t), terrainRevision_ = Editor::nextRevision();
    width_ = w, height_ = h, era_ = era;
    units_ = readUnits(chk_), doodads_ = readDoodads(chk_), sprites_ = readSprites(chk_);
    // The locations with their names of then: a name that is not the string's now is one more string.
    locations_ = readLocations(chk_), strings_ = ed.strings();
    if (names)
        for (size_t at = 0; at + 4 <= names->size();) {
            const size_t i = (*names)[at] | (*names)[at + 1] << 8, n = (*names)[at + 2] | (*names)[at + 3] << 8;
            at += 4;
            if (i >= locations_.size() || n > names->size() - at) break;
            const std::string text(names->begin() + long(at), names->begin() + long(at + n));
            at += n;
            if (strings_.get(locations_[i].nameString) == text || strings_.size() >= 0xFFFF) continue;
            locations_[i].nameString = uint16_t(strings_.size() + 1);
            strings_.set(locations_[i].nameString, text);
        }
    const Bytes* order = s.find(kOrderPart);
    locationOrder_ = order ? *order : std::vector<uint8_t>{};
    const Bytes* mask = s.find(kProtectedPart);
    std::vector<uint8_t> cells = mask && mask->size() == size_t(w) * h ? *mask : std::vector<uint8_t>{};
    if (fresh || cells != protected_) {
        protected_ = std::move(cells), protectedCount_ = size_t(std::count(protected_.begin(), protected_.end(), uint8_t(1)));
        protectedRevision_ = Editor::nextRevision();
    }
    revision_ = Editor::nextRevision(), state_ = Editor::nextRevision();
    if (!edit || !loadMark_) loadMark_ = Editor::nextRevision();
    return true;
}

void HistoryLook::setTiles(std::vector<uint16_t> tiles, bool whole) {
    if (!has_ || tiles.size() != terrain_.tiles.size() || tiles == terrain_.tiles) return;
    terrain_.tiles = std::move(tiles);
    terrainRevision_ = Editor::nextRevision(), revision_ = Editor::nextRevision();
    if (whole) state_ = Editor::nextRevision();  // (what is worked out for a state, the units' sight, waits for the last tile)
}

bool Editor::restoreHistory(size_t n, std::string& error) {
    if (!open_ || inStroke_ || !history_) return false;
    recordHistory(chk_);
    if (n >= history_->size()) return false;  // (the map is there already)
    HistoryState s;
    Chk made;
    if (!history_->stateAt(n, s, error)) return false;
    if (!historyChk(s, made)) return error = "The history is damaged at entry " + std::to_string(n), false;
    // The locations that moved since then: the triggers are not in the history, so they get the numbers of then.
    const Bytes* order = s.find(kOrderPart);
    const std::vector<uint8_t> then = order ? *order : std::vector<uint8_t>{};
    std::optional<Bytes> program;
    if (const auto moves = locationMoves(locationOrder_, then); !moves.empty() && !moveLocationsInTriggers(made, moves, program, error)) return false;
    std::vector<std::string> files{kLayersFile, kLayersBaseFile};
    if (program) files.push_back(kDynamicBlocksFile);
    pushUndo(chk_, files);
    locationOrder_ = then;
    if (program)
        for (ArchiveFile& f : files_)
            if (f.name == kDynamicBlocksFile) f.data = std::move(*program);
    const std::vector<Unit> before = units_;
    chk_ = std::move(made);
    for (const char* name : kLayerFiles) {
        const Bytes* data = s.find(std::string("file:") + name);
        const auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == name; });
        if (!data) {
            if (it != files_.end()) files_.erase(it);
        } else if (it != files_.end()) {
            it->data = *data;
        } else {
            files_.push_back({name, *data});
        }
    }
    reload();
    loadMark_ = nextRevision();
    selection_ = selectionAfterRestore(before);
    const Bytes* mask = s.find(kProtectedPart);
    setProtectedTiles(mask ? *mask : std::vector<uint8_t>{});
    commit(true);
    HistoryEntry e;
    e.kind = HistoryEntry::Kind::Restore, e.name = "Restore entry %d", e.count = int(n), e.restored = uint32_t(n);
    if (!n) e.name = "Restore the start", e.count = -1;
    addHistory(std::move(e), chk_);
    return true;
}

bool Editor::exportHistory(size_t n, const std::filesystem::path& path, std::string& error, std::vector<std::string>* leftOut,
                           std::vector<std::string>* leftOutInUse) {
    if (!open_ || inStroke_ || !history_) return false;
    recordHistory(chk_);
    finishFiles();
    if (!filesError_.empty()) return error = filesError_ + " (the export would lose them)", false;
    HistoryState s;
    Chk made;
    if (!history_->stateAt(n, s, error)) return false;
    if (!historyChk(s, made)) return error = "The history is damaged at entry " + std::to_string(n), false;
    Editor copy(data_);
    copy.modTerrainsOverride_ = modTerrainsOverride_, copy.groupLimit_ = groupLimit_;
    if (!copy.openChk(made, error)) return false;
    copy.files_ = files_;
    copy.format_ = format_, copy.classicStringsRequired_ = classicStringsRequired_, copy.modSaves_ = modSaves_, copy.dyn_ = dyn_;
    return copy.exportFlattened(path, error, leftOut, leftOutInUse);
}

}  // namespace stardraft
