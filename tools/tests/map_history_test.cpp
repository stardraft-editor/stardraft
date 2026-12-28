// The map's history (stardraft/map_history.h, src/editor_map_history.cpp): random edits with every tool of the map
// editor, back to each entry and forward again byte for byte, saved and opened in between, changed by another program;
// the names of the snapshots; the timeline's walk to and fro (stardraft/history_walk.h) and its look (HistoryLook); the
// seeds: the same map seed gives the same edits; and that Build's map has no history.
//
// usage: map_history_test <install dir> <scratch dir> [edits [round]]   (round: 0 to 3, the random edits of that one alone)

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>

#include <zstd.h>

#include "stardraft/editor.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_data.h"
#include "stardraft/history_walk.h"
#include "stardraft/isom_lay.h"
#include "stardraft/map_file.h"
#include "stardraft/map_history.h"
#include "stardraft/map_notes.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

static HistoryState nowOf(const Editor& ed) { return ed.historyState(ed.chk()); }

// The editor's reads while the state shows are the state's, and the map's again after it.
static bool looksRight(Editor& ed, HistoryLook& look, const HistoryState& s, bool edit, std::string& err) {
    const HistoryState map = nowOf(ed);
    const uint64_t revision = ed.revision(), terrain = ed.terrainRevision(), mark = ed.loadMark();
    if (!look.set(ed, s, edit, err)) return false;
    bool ok = true;
    {
        const HistoryLook::On on(ed, &look);
        const HistoryState shown = nowOf(ed);
        for (const HistoryPart& p : s.parts)
            if (p.key.rfind("file:", 0) != 0 && p.key != "map:names") ok = ok && shown.find(p.key) && *shown.find(p.key) == p.data;
        const Bytes* dim = s.find("chk:DIM ");
        ok = ok && dim && ed.width() == ((*dim)[0] | (*dim)[1] << 8) && ed.terrain().tiles.size() == size_t(ed.width()) * ed.height();
        ok = ok && ed.units().size() == readUnits(ed.chk()).size() && ed.tileset().era == ed.era() && ed.looking() && ed.selection().empty();
        ok = ok && ed.hasProtectedTiles() == (s.find("map:protected") != nullptr) && ed.revision() != revision && ed.stateId();
        std::vector<std::string> names(ed.locations().size());
        if (const Bytes* b = s.find("map:names"))
            for (size_t at = 0; at + 4 <= b->size();) {
                const size_t i = (*b)[at] | (*b)[at + 1] << 8, n = (*b)[at + 2] | (*b)[at + 3] << 8;
                if (i < names.size()) names[i].assign(b->begin() + long(at + 4), b->begin() + long(at + 4 + n));
                at += 4 + n;
            }
        for (size_t i = 0; i < names.size(); ++i) ok = ok && ed.strings().get(ed.locations()[i].nameString) == names[i];
        ok = ok && ed.history() && ed.keepsHistory();
    }
    return ok && !ed.looking() && nowOf(ed).sameContent(map) && ed.revision() == revision && ed.terrainRevision() == terrain && ed.loadMark() == mark;
}

// One random edit with the tool that `rng` picks; the numbers of its own come from the map's seeds, as in the program.
static const char* randomEdit(Editor& ed, std::mt19937& rng) {
    const int w = ed.width() * 32, h = ed.height() * 32;
    const int x = int(rng() % unsigned(w)), y = int(rng() % unsigned(h));
    const uint16_t t = uint16_t(1 + rng() % 3);
    const Brush brush{Brush::Diamond, float(1 + rng() % 5)};
    switch (rng() % 20) {
    case 0: return ed.beginTerrainStroke(), ed.paintBrush(x, y, t, brush), ed.paintBrush(x + 90, y + 30, t, brush), ed.endTerrainStroke(), "brush";
    case 1: return ed.sprayTerrainPart(x, y, {1, 2, 3}, brush, 30, ed.nextSeed()), "terrain spray";
    case 2: return ed.rerollTerrain(x, y, brush, ed.nextSeed()), "new variants";
    case 3: return ed.jumbleTerrain(x, y, brush, ed.nextSeed()), "jumble";
    case 4: return rng() % 4 ? (void)0 : (void)ed.fillTerrainMix(x, y, {1, 2, 3}, 4, ed.nextSeed()), "fill mix";
    case 5: {
        std::vector<Editor::TileAt> tiles;
        for (int k = 0; k < 6; ++k) tiles.push_back({x / 32 + k % 3, y / 32 + k / 3, uint16_t(16 * (1 + rng() % 20))});
        return ed.placeTileValues(tiles), "tiles";
    }
    case 6: return ed.sprayUnits({0, 7, 37, 176}, uint8_t(rng() % 8), x, y, 200, 6, ed.nextSeed()), "unit spray";
    case 7: return ed.placeUnit(uint16_t(rng() % 100), uint8_t(rng() % 8), x, y), "unit";
    case 8: return ed.placeUnit(214, uint8_t(rng() % 8), x, y), "start location";
    case 9: {
        std::vector<uint16_t> ids;
        for (const DoodadType& d : ed.doodadTypes().all()) ids.push_back(d.id);
        return ed.decorate(ids, {0, 0, w, h}, 8, ed.nextSeed()), "decorate";
    }
    case 10: {
        std::vector<uint16_t> ids;
        for (const DoodadType& d : ed.doodadTypes().all()) ids.push_back(d.id);
        return ed.sprayDoodads(ids, x, y, 300, 8, ed.nextSeed()), "doodad spray";
    }
    case 11: return ed.spraySprites({5, 60, 130}, 3, float(x), float(y), 200, 9, ed.nextSeed(), 0, 0, 0, 0), "sprite spray";
    case 12: return ed.createLocation({x, y, x + 64, y + 64}, false, 3, "Place " + std::to_string(rng() % 50)), "location";
    case 13:
        if (ed.locations().size() > 1 && ed.locations()[1].used()) ed.renameLocation(1, "Renamed " + std::to_string(rng() % 99));
        return "location name";
    case 14:
        for (size_t i = 0; i < ed.locations().size(); ++i)
            if (int(i) != kAnywhereLocation && ed.locations()[i].used() && rng() % 3 == 0) return ed.deleteLocation(int(i)), "location gone";
        return "no location";
    case 15: return ed.setFog({{x / 32, y / 32}, {x / 32 + 1, y / 32}, {3, 3}}, uint8_t(1 << rng() % 8), rng() % 2), "fog";
    case 16: return ed.protectTiles({{x / 32, y / 32}, {x / 32, y / 32 + 1}}, rng() % 3 != 0), "protected tiles";
    case 17:
        if (!ed.units().empty()) ed.selectUnitsOfType(ed.units()[rng() % ed.units().size()].type);
        return rng() % 2 ? (void)ed.moveSelection(int(rng() % 200) - 100, int(rng() % 200) - 100) : ed.deleteSelection(), "units moved or gone";
    case 18:
        if (ed.copyTerrain({x, y, x + 400, y + 300}, true, true)) ed.pasteTerrain(int(rng() % unsigned(w)), int(rng() % unsigned(h)), true);
        return "terrain paste";
    default:
        if (!ed.doodads().empty()) ed.deleteDoodads({int(rng() % ed.doodads().size())});
        return "doodad gone";
    }
}

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "usage: map_history_test <install dir> <scratch dir> [edits [round]]\n"), 2;
    const int edits = argc > 3 ? std::atoi(argv[3]) : 200, only = argc > 4 ? std::atoi(argv[4]) : -1;
    const fs::path dir = argv[2];
    fs::create_directories(dir);
    std::string err;

    // The changes of made up states: lists and grids, parts that come and go, their order.
    {
        std::mt19937 rng(7);
        bool same = true, small = true;
        for (int k = 0; k < 2000; ++k) {
            const auto make = [&](std::mt19937& r) {
                HistoryState s;
                for (const char* key : {"chk:UNIT", "chk:MTXM", "chk:THG2", "chk:MRGN", "map:names", "file:a"}) {
                    if (r() % 5 == 0) continue;
                    const size_t rec = std::string(key) == "chk:UNIT" ? 36 : std::string(key) == "chk:THG2" ? 10 : 2;
                    Bytes b(rec * (r() % 40) + (r() % 9 == 0));
                    for (size_t i = 0; i < b.size(); ++i) b[i] = uint8_t(i / rec % 5 * (1 + r() % 2));
                    s.parts.insert(s.parts.begin() + long(r() % (s.parts.size() + 1)), {key, b, uint32_t(r() % 3)});
                }
                return s;
            };
            const HistoryState a = make(rng), b = make(rng);
            HistoryState c = a;
            same = same && applyHistoryChange(c, historyChange(a, b)) && c.parts == b.parts;
        }
        check(same, "a change makes the other state, with its order");
        HistoryState a, b;
        Bytes units(36 * 1000);
        for (size_t i = 0; i < units.size(); ++i) units[i] = uint8_t(rng());
        a.parts.push_back({"chk:UNIT", units, 0});
        units.erase(units.begin() + 36 * 500, units.begin() + 36 * 501);
        std::rotate(units.begin() + 360, units.begin() + 396, units.end());
        b.parts.push_back({"chk:UNIT", units, 0});
        small = historyChange(b, a).size() < 100;
        check(small, "one unit gone and one moved to the end: a small change");
        Bytes change = historyChange(a, b);
        bool safe = true;
        for (int k = 0; k < 5000; ++k) {  // (a damaged change does no harm: it is refused, or it makes another state)
            Bytes bad = change;
            for (int m = 0; m < 3; ++m) bad[rng() % bad.size()] = uint8_t(rng());
            HistoryState c = a;
            applyHistoryChange(c, bad);
            safe = safe && c.parts.size() < 100;
        }
        check(safe, "damaged changes");
    }

    // Files made to take the time or the memory: refused, and at once.
    {
        const auto t0 = std::chrono::steady_clock::now();
        const auto num = [](Bytes& b, uint64_t v) {
            for (; v >= 0x80; v >>= 7) b.push_back(uint8_t(v) | 0x80);
            b.push_back(uint8_t(v));
        };
        const auto key = [&](Bytes& b, const std::string& s) { num(b, s.size()), b.insert(b.end(), s.begin(), s.end()); };
        MapHistory h, back;
        HistoryState s;
        for (int k = 0; k < 300000; ++k) s.parts.push_back({"file:" + std::to_string(k), {}, 0});
        h.start(s);
        check(!MapHistory::parse(h.serialize(), back, err), "a history with too many parts");
        s.parts.assign(1, {"chk:MTXM", Bytes(1 << 20, 7), 0});
        h.start(s);
        const Bytes file = h.serialize();
        check(MapHistory::parse(file, back, err) && back.tip().sameContent(s), "a history " + err);
        // (a file is 6 bytes and one zstd frame with the chunks)
        const auto framed = [&](const Bytes& chunks) {
            Bytes f(file.begin(), file.begin() + 6), z(ZSTD_compressBound(chunks.size()));
            z.resize(ZSTD_compress(z.data(), z.size(), chunks.data(), chunks.size(), 1));
            f.insert(f.end(), z.begin(), z.end());
            return f;
        };
        Bytes chunks((1 << 20) + 4096);
        chunks.resize(ZSTD_decompress(chunks.data(), chunks.size(), file.data() + 6, file.size() - 6));
        check(MapHistory::parse(framed(chunks), back, err), "its chunks in another frame " + err);
        Bytes twice = chunks;
        twice.insert(twice.end(), chunks.begin() + 8 + 12, chunks.end());  // (after the seeds: the newest state)
        check(!MapHistory::parse(framed(twice), back, err), "a history with two newest states");
        Bytes liar = chunks;
        liar[8 + 12 + 4 + 3] = 0x0F;  // (the newest state's size: 240 MB that do not come)
        check(!MapHistory::parse(framed(liar), back, err), "a size that is not there");
        bool refused = true;
        for (size_t at : {size_t(8), file.size() / 2, file.size() - 2}) {
            Bytes bad = file;
            bad[at] ^= 0x55;
            refused = refused && !MapHistory::parse(bad, back, err);
        }
        check(refused && !MapHistory::parse(Bytes(file.begin(), file.end() - 5), back, err), "a damaged file, and one that is cut");
        Bytes old = file;
        old[4] = 1;
        check(!MapHistory::parse(old, back, err), "a file of the first version");
        Bytes grow{0}, again{0};  // (0: not packed)
        s.parts.clear();
        for (int k = 0; k < 8; ++k) s.parts.push_back({"file:" + std::to_string(k), Bytes(1 << 20, 7), 0});
        num(grow, 8), num(again, 2000);
        for (int k = 0; k < 2000; ++k) {
            Bytes d;  // (the part 60 times: 60 MB)
            for (int m = 0; m < 60; ++m) num(d, 2u << 20), num(d, m ? (2u << 20) - 1 : 0);
            for (Bytes* b : {&grow, &again}) {
                if (b == &grow && k >= 8) continue;
                key(*b, "file:" + std::to_string(b == &grow ? k : 0)), b->push_back(1), num(*b, d.size()), b->insert(b->end(), d.begin(), d.end());
            }
        }
        grow.push_back(0), again.push_back(0);
        HistoryState a = s, b = s;
        check(!applyHistoryChange(a, grow), "a change to more than a state can have");
        check(!applyHistoryChange(b, again), "a change that makes the same part again and again");
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        check(ms < 5000, "and at once: " + std::to_string(int(ms)) + " ms");
    }

    GameData data;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;

    // The same map seed: the same map after the same tools (each random tool, the terrain core's tile variants too).
    {
        const auto run = [&](uint64_t seed, unsigned other) {
            Editor ed(data);
            seedTileRandom(1);  // (a new map's own tiles are no edit)
            ed.newMap(64, 64, 0, 1, err);
            ed.setMapSeed(seed);
            std::mt19937 tools(99);
            std::vector<std::pair<const char*, HistoryState>> out;
            for (int k = 0; k < 120; ++k) {
                if (other) seedTileRandom(other + unsigned(k));  // (what else runs on the thread does not matter)
                const char* tool = randomEdit(ed, tools);
                out.push_back({tool, nowOf(ed)});
            }
            return out;
        };
        const auto a = run(1234, 0), b = run(1234, 77), c = run(1235, 0);
        std::string differs;
        for (size_t k = 0; k < a.size() && differs.empty(); ++k)
            if (!a[k].second.sameContent(b[k].second)) differs = std::string(" (not after edit ") + std::to_string(k) + ", " + a[k].first + ")";
        check(differs.empty(), "the same seed gives the same map" + differs);
        check(!a.back().second.sameContent(c.back().second), "another seed gives another one");
        Editor ed(data);
        ed.setMapSeed(5);
        std::set<uint32_t> seeds;
        for (int k = 0; k < 10000; ++k) seeds.insert(ed.nextSeed());
        check(seeds.size() > 9990, "each edit has another seed");
    }

    // Off by default; no entry, no file.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.placeUnit(0, 0, 500, 500);
        check(!ed.keepsHistory() && !ed.history() && ed.save(dir / "off.scx", err), "off by default");
        Bytes b;
        check(!readMapFile(dir / "off.scx", b, err, kHistoryFile), "no history file");
    }

    // Random edits: after each one the state the history must give back; undos and redos between, a save and an open.
    for (unsigned round = 0; round < 4; ++round) {
        if (only >= 0 && only != int(round)) continue;
        std::mt19937 rng(100 + round);
        auto ed = std::make_unique<Editor>(data);
        ed->newMap(round == 1 ? 96 : 64, 64, uint16_t(round == 2 ? 4 : 0), 1, err);
        ed->setMapSeed(1000 + round);
        ed->setKeepHistory(true);
        std::vector<HistoryState> want{nowOf(*ed)};
        std::vector<std::string> labels{""};
        size_t undos = 0, saves = 0;
        bool names = true, counts = true, labelled = true, walked = true, looked = true;
        HistoryWalk walk;
        HistoryLook look;
        std::mt19937 seeks(300 + round);  // (of their own: the edits stay the same ones)
        const auto labelsAgree = [&] {
            const MapHistory* h = ed->history();
            bool same = h->size() + 1 == labels.size();
            for (size_t n = 0; same && n < labels.size(); ++n) same = h->label(n) == labels[n];
            return same;
        };
        const fs::path file = dir / ("history-" + std::to_string(round) + ".scx");
        for (int k = 0; k < edits; ++k) {
            // The timeline: some places at random, one after the other, or none for a while; a name for one of them.
            if (seeks() % 6 == 0) {
                const MapHistory* h = ed->history();
                size_t at = seeks() % (h->size() + 1);
                for (int m = 0; m < 4; ++m) {
                    const HistoryState* s = walk.at(*h, at, err);
                    walked = walked && s && s->sameContent(want[at]);
                    if (s && m < 2) looked = looked && looksRight(*ed, look, *s, m == 1, err);
                    if (seeks() % 2) walk.prepare(*h, 0.2);
                    at = seeks() % 3 ? std::min(at + 1, h->size()) : seeks() % (h->size() + 1);
                }
                if (seeks() % 2) {
                    const std::string name = seeks() % 4 ? "Snapshot " + std::to_string(k) : std::string();
                    const bool changes = labels[at] != name;
                    const size_t steps = ed->undoSteps();
                    labelled = labelled && ed->nameSnapshot(at, name) == changes && ed->undoSteps() == steps && (!changes || ed->modified());
                    labels[at] = name;
                }
            }
            const unsigned what = rng() % 20;
            if (what == 0 && ed->canUndo()) {
                const size_t n = 1 + rng() % 4, from = ed->history()->size();
                const size_t can = ed->undoSteps();
                ed->undo(n);
                const size_t now = ed->history()->size();
                counts = counts && now <= from && from - now <= std::min(n, can);
                undos += from - now;
                if (rng() % 2) {
                    ed->redo(std::min(n, can));  // (not the steps that an undo before this one left)
                    counts = counts && ed->history()->size() == from;
                    labelled = labelled && labelsAgree();  // (a name comes back with its entry)
                }
                want.resize(ed->history()->size() + 1), labels.resize(want.size());
                counts = counts && want.back().sameContent(nowOf(*ed));
            } else if (what == 1) {
                check(ed->save(file, err), "a save after edit " + std::to_string(k) + " " + err);
                const uint32_t draws = ed->seedDraws();
                ed = std::make_unique<Editor>(data);
                check(ed->open(file, err) && ed->keepsHistory(), "opens with its history " + err);
                counts = counts && ed->history()->size() + 1 == want.size() && !ed->modified() && ed->seedDraws() == draws && ed->mapSeed() == 1000 + round;
                labelled = labelled && labelsAgree();
                look.clear();
                ++saves;
            } else if (what == 2) {  // (an edit of the map's texts: no entry, and the history does not take it back)
                const size_t before = ed->history()->size();
                ed->setScenarioText("Title " + std::to_string(k), "Text " + std::to_string(rng() % 7));
                counts = counts && ed->history()->size() == before;
            } else if (what == 3 && round == 3) {
                if (ed->resizeMap(uint16_t(rng() % 2 ? 96 : 64), 64, ed->era(), 0, 0, 1, err)) {
                    if (!want.back().sameContent(nowOf(*ed))) want.push_back(nowOf(*ed));
                }
            } else {
                const char* tool = randomEdit(*ed, rng);
                const HistoryState now = nowOf(*ed);
                const bool changed = !want.back().sameContent(now);
                if (changed) want.push_back(now);
                const MapHistory* h = ed->history();
                if (h->size() + 1 != want.size()) {
                    check(false, std::string("one entry for one edit: ") + tool);
                    want.resize(h->size() + 1, now), want.back() = now;
                }
                if (changed) names = names && !h->entry(h->size()).name.empty() && h->entry(h->size()).name != "Change the map";
            }
            labels.resize(want.size());
        }
        const std::string r = "round " + std::to_string(round) + ": ";
        check(counts, r + "the entries go with the undos and redos, and stay through saves");
        check(names, r + "each entry has a name");
        check(labelled && labelsAgree(), r + "the snapshots' names stay with their entries");
        check(walked, r + "the timeline's states are the ones of then " + err);
        check(looked, r + "the map shows them, and is as before after it " + err);
        check(ed->save(file, err), r + "the save");
        ed = std::make_unique<Editor>(data);
        check(ed->open(file, err) && ed->history() && ed->history()->size() + 1 == want.size(), r + "the file has every entry");
        const MapHistory* h = ed->history();
        std::printf("      %zu entries, %zu undone, %zu saves, the history has %zu bytes (the map file %llu)\n", h->size(), undos, saves,
                    ed->archiveFile(kHistoryFile)->data.size(), static_cast<unsigned long long>(fs::file_size(file)));
        // Back one entry at a time to the start; forward: each from the newest one.
        bool back = true, forward = true, all = true;
        HistoryState at = h->tip();
        for (size_t n = h->size() + 1; n-- > 0;) back = back && h->stateAt(n, at, err, &at, std::min(n + 1, h->size())) && at.sameContent(want[n]);
        for (size_t n = 0; n <= h->size(); n += 1 + h->size() / 40) forward = forward && h->stateAt(n, at, err) && at.sameContent(want[n]);
        // The timeline over all of it: ready first, then from the start to the end and to random places.
        {
            HistoryWalk all2;
            int parts = 0;
            while (all2.prepare(*h, 1) && parts < 100000) ++parts;
            bool ok = parts < 100000;
            for (size_t n = 0; n <= h->size(); ++n) {
                const HistoryState* s = all2.at(*h, n, err);
                ok = ok && s && s->sameContent(want[n]);
            }
            for (int k = 0; k < 40; ++k) {
                const size_t n = rng() % (h->size() + 1);
                const HistoryState* s = all2.at(*h, n, err);
                ok = ok && s && s->sameContent(want[n]);
            }
            check(ok && !all2.at(*h, h->size() + 1, err) && all2.held() < 32 + 3 + h->size() / 32, r + "the timeline from the start to the end and to random places");
        }
        // The first way back in short parts: each comes to a state of then, nearer to the start.
        {
            HistoryWalk way;
            size_t at = h->size() + 1, parts = 0;
            bool ok = true;
            while (ok && at) {
                const size_t n = way.quick(*h, 0);
                const HistoryState* s = way.at(*h, n, err);
                ok = n < at && s && s->sameContent(want[n]), at = n, ++parts;
            }
            check(ok && parts <= h->size() / 128 + 1 && way.quick(*h, h->size() / 2) == h->size() / 2 && way.quick(*h, h->size() + 5) == h->size(),
                  r + "the way back to the start in " + std::to_string(parts) + " parts");
        }
        check(back, r + "back step by step to the start, byte for byte " + err);
        check(forward, r + "forward again to the newest state");
        // The map itself: restore the start, a middle one and the newest again.
        const size_t newest = h->size();
        for (const size_t n : {size_t(0), newest / 2, newest}) {
            if (n == ed->history()->size()) continue;
            const bool ok = ed->restoreHistory(n, err);
            HistoryState now = nowOf(*ed);
            // (a location's name that another text took the string of: the name is right, its id is another one)
            all = all && ok && (now.find("map:names") == nullptr) == (want[n].find("map:names") == nullptr);
            for (const HistoryPart& p : want[n].parts) {
                const Bytes* b = now.find(p.key);
                if (p.key != "chk:MRGN") {
                    if (!b || *b != p.data) all = false, std::printf("      entry %zu: %s differs\n", n, p.key.c_str());
                } else if (b && *b != p.data) {
                    std::printf("      entry %zu: a location's name has another string\n", n);
                }
            }
            all = all && ed->history()->entry(ed->history()->size()).kind == HistoryEntry::Kind::Restore;
        }
        check(all, r + "the map goes back to the start, to the middle and to the newest state " + err);
        check(ed->history()->size() >= newest + 2, r + "each restore is an entry; the others stay");
        const HistoryState last = nowOf(*ed);
        ed->undo();
        const size_t n1 = ed->history()->size();
        ed->redo();
        check(ed->history()->size() == n1 + 1 && nowOf(*ed).sameContent(last), r + "a restore is one undo step");
        // An entry as a map of its own.
        const size_t n = newest / 3;
        const fs::path out = dir / ("export-" + std::to_string(round) + ".scx");
        check(ed->exportHistory(n, out, err) && nowOf(*ed).sameContent(last), r + "exports an entry, the open map stays " + err);
        Editor ex(data);
        Bytes none;
        check(ex.open(out, err) && !ex.keepsHistory() && !readMapFile(out, none, err, kHistoryFile), r + "the exported map has no history");
        const HistoryState got = nowOf(ex);
        bool same = true;
        for (const HistoryPart& p : want[n].parts)
            if (p.key.rfind("chk:", 0) == 0 && p.key != "chk:MRGN") same = same && got.find(p.key) && *got.find(p.key) == p.data;
        check(same, r + "the exported map is that entry's");
        const fs::path plain = dir / "plain.scx";
        check(ed->exportFlattened(plain, err) && !readMapFile(plain, none, err, kHistoryFile), r + "File > Export leaves the history out");
    }

    // Another program changes the map and keeps the files: one more entry, and the way back goes on past it.
    {
        const fs::path file = dir / "outside.scx";
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.setKeepHistory(true);
        ed.placeUnit(0, 0, 500, 500);
        ed.placeUnit(7, 1, 900, 900);
        const HistoryState mine = nowOf(ed);
        check(ed.save(file, err), "a map with two entries");
        Bytes raw;
        std::vector<ArchiveFile> files;
        readMapChk(file, raw, err), readMapFiles(file, files, err);
        std::erase_if(files, [](const ArchiveFile& f) { return f.name == kChkArchivePath; });
        Chk chk = Chk::parse(raw);
        chk.sections.insert(chk.sections.begin(), Section{SectionName("XTRA"), Bytes{1, 2, 3}});
        check(writeMap(file, chk.serialize(), files, err), "another program writes it with one more section");
        Editor same(data);
        check(same.open(file, err) && same.history()->size() == 2, "nothing that the history covers changed: no entry");
        std::vector<Unit> units = readUnits(chk);
        units.pop_back();
        writeUnits(chk, units);
        check(writeMap(file, chk.serialize(), files, err), "it takes a unit away");
        Editor back(data);
        check(back.open(file, err) && back.history()->size() == 3 && back.history()->entry(3).kind == HistoryEntry::Kind::Outside, "an entry says so");
        check(back.restoreHistory(2, err) && nowOf(back).sameContent(mine), "and the map goes back to before it");
        check(back.chk().sections.front().name == SectionName("XTRA"), "the sections that the history does not cover stay");
        // It writes the open map's file again with no history: the map read again takes the open one's.
        std::vector<ArchiveFile> without = files;
        std::erase_if(without, [](const ArchiveFile& f) { return f.name == kHistoryFile; });
        check(writeMap(file, chk.serialize(), without, err), "it leaves the history out");
        Editor again(data);
        check(again.open(file, err) && !again.keepsHistory(), "the file has none");
        again.takeHistory(ed.historyFile());
        check(again.keepsHistory() && again.modified() && again.history()->size() == 3 && again.history()->entry(3).kind == HistoryEntry::Kind::Outside,
              "the open map's history goes on");
        check(again.onlyHistoryTaken() && !ed.onlyHistoryTaken(), "it is the only change");
        check(again.restoreHistory(2, err) && nowOf(again).sameContent(mine), "back to before that program");
        check(!again.onlyHistoryTaken(), "an edit is one more");
        const uint64_t marks = again.history()->revision();
        again.takeHistory(ed.historyFile());
        check(again.history()->revision() == marks, "a map with a history keeps its own");
        Editor off(data);
        off.newMap(64, 64, 0, 1, err);
        check(off.historyFile().empty(), "no history: nothing to take");
        // Damaged, and of a newer version: the map opens with no history, and the file stays.
        for (ArchiveFile& f : files)
            if (f.name == kHistoryFile) f.data[4] = 99;
        check(writeMap(file, chk.serialize(), files, err), "a history of a newer version");
        Editor newer(data);
        check(newer.open(file, err) && !newer.keepsHistory() && !newer.historyProblem().empty(), "the map opens: " + newer.historyProblem());
        newer.placeUnit(0, 0, 300, 300);
        Bytes kept;
        check(newer.save(file, err) && readMapFile(file, kept, err, kHistoryFile) && kept[4] == 99, "a save leaves that history as it is");
        // A build without the feature (Editor::mapHistoryOn): the same for a history that reads, and a build that has the
        // feature finds what the other one changed as an entry.
        const fs::path off2 = dir / "history_off.scx";
        Editor on(data);
        on.newMap(64, 64, 0, 1, err);
        check(on.save(off2, err), "a map for a build without the feature");
        on.setKeepHistory(true);
        on.placeUnit(0, 0, 300, 300);
        check(on.save(off2, err), "its history");
        Bytes before, after;
        check(readMapFile(off2, before, err, kHistoryFile), "the history is in the file");
        Editor::mapHistoryOn = false;
        Editor none(data);
        check(none.open(off2, err) && !none.keepsHistory() && !none.canKeepHistory(), "no history without the feature");
        none.setKeepHistory(true);
        none.placeUnit(0, 0, 500, 300);
        check(!none.keepsHistory() && none.save(off2, err) && readMapFile(off2, after, err, kHistoryFile) && after == before, "its save leaves the history as it is");
        Editor::mapHistoryOn = true;
        Editor reopened(data);
        check(reopened.open(off2, err) && reopened.history() && reopened.history()->size() == 2 && reopened.history()->entry(2).kind == HistoryEntry::Kind::Outside, "the feature again: the change is an entry");
    }

    // A state of another tileset and size shows with that tileset; a damaged entry stops the way back there.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.setKeepHistory(true);
        ed.placeUnit(0, 0, 500, 500);
        const HistoryState then = nowOf(ed);
        check(ed.resizeMap(96, 64, 4, 0, 0, 1, err) && ed.era() == 4, "another tileset and size " + err);
        HistoryLook look;
        check(looksRight(ed, look, then, false, err) && look.terrain().width == 64 && ed.tileset().era == 4, "the state of before shows in its own tileset " + err);
        for (int k = 0; k < 80; ++k) ed.placeUnit(uint16_t(k % 5), 0, 100 + 20 * k, 900);
        MapHistory bad;
        const size_t size = ed.history()->size();
        bad = *ed.history();
        Bytes& back = const_cast<Bytes&>(bad.entry(size / 2).back);  // (an entry in the middle: a byte of its change)
        back[back.size() / 2] ^= 0x55;
        HistoryWalk walk;
        std::string why;
        check(walk.at(bad, size / 2 + 3, why), "a damaged entry: the states after it");
        check(!walk.at(bad, size / 2 - 3, why) && !why.empty(), "not the ones before it: " + why);
        int parts = 0;
        while (walk.prepare(bad, 1) && parts < 10000) ++parts;
        check(parts < 10000 && walk.at(bad, size, why), "and the walk goes on");
    }

    // Another way to the same newest state: the walk does not keep the state between them.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.setKeepHistory(true);
        ed.placeUnit(0, 0, 500, 500), ed.history();
        HistoryWalk walk;
        const auto move = [&](int dx, int dy) { ed.select(0, false), ed.moveSelection(dx, dy), ed.history(); };
        const auto right = [&] {
            const MapHistory& h = *ed.history();
            bool ok = h.size() == 3;
            for (size_t n = 1; ok && n <= 3; ++n) {
                HistoryState s;
                const HistoryState* w = nullptr;
                ok = h.stateAt(n, s, err) && (w = walk.at(h, n, err)) && w->sameContent(s);
            }
            return ok;
        };
        move(32, 0), move(0, 32);
        bool ok = right();
        ed.undo(2), move(0, 32), move(32, 0);
        ok = ok && right();
        check(ok, "another way to the same newest state " + err);
    }

    // An earlier state's tiles that are not from its isometric terrain (not the map's of now), and its number: another one
    // when its last tile comes, not with each.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.setKeepHistory(true);
        ed.paintTerrain(1000, 1000, 2, 6);
        const HistoryState then = nowOf(ed);
        const std::vector<uint8_t> was = ed.tilesNotFromIsom();
        ed.placeTileValues({{20, 20, 16 * 9}, {21, 20, 16 * 9 + 1}, {40, 44, 16 * 12}});
        const std::vector<uint8_t> now = ed.tilesNotFromIsom();
        HistoryLook look;
        bool ok = was != now && look.set(ed, then, false, err);
        const std::vector<uint16_t> whole = look.terrain().tiles;
        std::vector<uint16_t> part = whole;
        if (ok) part[70] = 0;
        std::vector<uint64_t> states;
        for (int k = 0; ok && k < 3; ++k) {
            if (k) look.setTiles(k == 1 ? part : whole, k == 2);
            const HistoryLook::On on(ed, &look);
            ok = ed.tilesNotFromIsom() == was, states.push_back(ed.stateId());
        }
        check(ok && ed.tilesNotFromIsom() == now, "an earlier state's isometric terrain " + err);
        check(ok && states[0] == states[1] && states[1] != states[2], "its number when its last tile comes");
    }

    // On and off.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.placeUnit(0, 0, 500, 500);
        ed.setKeepHistory(true);
        check(ed.history()->size() == 0 && ed.modified(), "on: it starts with the map as it is");
        ed.undo();
        check(ed.history()->size() == 1, "an undo of a step from before it is a change");
        ed.redo();
        ed.placeUnit(1, 0, 700, 700);
        const fs::path file = dir / "onoff.scx";
        check(ed.save(file, err) && !ed.modified(), "saved");
        ed.setKeepHistory(false);
        Bytes b;
        check(ed.modified() && ed.save(file, err) && !readMapFile(file, b, err, kHistoryFile), "off: the next save has no history");
    }

    // A location that moved to another number: the triggers are not in the history, so they get the numbers of the entry.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        const int a = ed.createLocation({0, 0, 64, 64}, false, 3, "A"), b = ed.createLocation({64, 0, 128, 64}, false, 3, "B");
        ClassicTriggers t = ed.classicTriggers();
        ClassicTrigger c;
        c.actions[0].type = 44, c.actions[0].location = uint32_t(b + 1);  // (Create units at B)
        t.triggers.push_back(c);
        ed.setClassicTriggers(t);
        ed.setKeepHistory(true);
        const auto used = [](const Editor& e) { return e.locationName(int(e.classicTriggers().triggers.back().actions[0].location) - 1); };
        const bool went = ed.moveLocation(b, a, &err);
        check(went && used(ed) == "B" && ed.locationName(a) == "B" && ed.history()->size() == 1, "a location's move is an entry: " + ed.history()->entry(1).name);
        check(ed.restoreHistory(0, err) && ed.locationName(a) == "A" && used(ed) == "B", "back: the trigger still uses B " + err);
        check(ed.restoreHistory(1, err) && ed.locationName(a) == "B" && used(ed) == "B", "forward: the trigger still uses B " + err);
        ed.undo();
        check(ed.locationName(a) == "A" && used(ed) == "B", "undo of a restore: the trigger still uses B");
        ed.redo();
        const fs::path file = dir / "moved.scx";
        check(ed.save(file, err), "saved " + err);
        Editor o(data);
        check(o.open(file, err) && o.locationName(a) == "B" && o.restoreHistory(0, err) && o.locationName(a) == "A" && used(o) == "B", "also after the map opened again " + err);
    }

    // The layers are in it.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        LayerStack s;
        s.add("One", 0);
        ed.setKeepHistory(true);
        ed.beginLayerEdit();
        ed.endLayerEdit(true, {{kLayersFile, s.serialize()}, {kLayersBaseFile, ed.layerBaseNow()}});
        check(ed.history()->size() == 1 && ed.history()->entry(1).name == "Change the layers", "an edit of the layers is an entry");
        check(ed.restoreHistory(0, err) && !ed.archiveFile(kLayersFile), "back: no layers");
        check(ed.restoreHistory(1, err) && ed.archiveFile(kLayersFile) && ed.archiveFile(kLayersFile)->data == s.serialize(), "and forward: the layers");
        // The open takes layers of an older state of the map away with no undo step: the newest state has none then.
        const fs::path file = dir / "layers.scx";
        const size_t size = ed.history()->size();
        check(ed.save(file, err), "a map with layers and its history " + err);
        for (const bool first : {false, true}) {  // (first: the map's history has no entry yet)
            Editor o(data);
            check(o.open(file, err) && o.history()->size() == size, "it opens " + err);
            if (first) o.setKeepHistory(false), o.setKeepHistory(true);
            const size_t entries = o.history()->size(), steps = o.undoSteps();
            o.removeQuietArchiveFiles({kLayersFile, kLayersBaseFile});
            check(o.history()->size() == entries && o.undoSteps() == steps && !o.history()->tip().find(std::string("file:") + kLayersFile),
                  "the layers go with no entry, from the newest state too");
            o.placeUnit(0, 0, 300, 300);
            check(o.history()->size() == entries + 1 && o.history()->entry(entries + 1).name != "Change the map", "the next edit is its own entry only");
            o.undo();
            check(o.history()->size() == entries, "its undo takes that one out");
            const fs::path saved = dir / "layers-gone.scx";
            check(o.save(saved, err), "a save " + err);
            Editor again(data);
            check(again.open(saved, err) && again.history()->size() == entries, "and nothing of it is another program's change");
            again.placeUnit(1, 0, 400, 400);
            check(again.restoreHistory(entries, err) && !again.archiveFile(kLayersFile), "back to that state: no layers");
            if (!first) check(again.restoreHistory(size - 1, err) && !again.archiveFile(kLayersFile) && again.restoreHistory(1, err) && again.archiveFile(kLayersFile), "the earlier ones as they were");
        }
    }

    // Two locations with one string for their names, and another text that takes the string when they are gone.
    {
        Editor made(data);
        made.newMap(64, 64, 0, 1, err);
        const int a = made.createLocation({64, 64, 128, 128}, false, 3, "Twin"), b = made.createLocation({256, 64, 320, 128}, false, 3, "Other");
        Chk chk = made.chk();
        std::vector<Location> places = readLocations(chk);
        places[size_t(b)].nameString = places[size_t(a)].nameString;
        writeLocations(chk, places);
        Editor ed(data);
        check(ed.openChk(chk, err), "a map with two locations of one string");
        ed.setKeepHistory(true);
        const HistoryState then = nowOf(ed);
        const uint16_t id = ed.locations()[size_t(a)].nameString;
        ed.deleteLocation(a), ed.deleteLocation(b);
        ed.setScenarioText("", "");
        for (int k = 0; k < 20; ++k) {  // (the title takes the first free string: other names take those before it)
            uint32_t first = 1;
            while (first <= ed.strings().size() && !ed.strings().get(first).empty()) ++first;
            if (first >= id) break;
            ed.createLocation({64, 400, 128, 464}, false, 3, "Fill " + std::to_string(k));
        }
        ed.setScenarioText("Text", "Text more");
        const std::string title = ed.scenarioName(), text = ed.scenarioDescription(), taken = ed.strings().get(id);
        check(taken.rfind("Text", 0) == 0, "another text has their string: " + taken);
        check(ed.restoreHistory(0, err), "the start again " + err);
        const uint16_t na = ed.locations()[size_t(a)].nameString, nb = ed.locations()[size_t(b)].nameString;
        check(ed.strings().get(na) == "Twin" && na == nb && na != id, "both have their name, in one string");
        check(ed.scenarioName() == title && ed.scenarioDescription() == text && ed.strings().get(id) == taken, "and the other text stays");
        check(*nowOf(ed).find("map:names") == *then.find("map:names"), "the names of then");
    }

    // A .chk and a protected map have no history.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        check(ed.canKeepHistory(), "a new map can keep one");
        check(ed.save(dir / "plain.chk", err) && !ed.canKeepHistory(), "a .chk cannot: it has no other files");
        ed.setKeepHistory(true);
        check(!ed.keepsHistory(), "and it stays off");
        Editor other(data);
        other.newMap(64, 64, 0, 1, err);
        other.setKeepHistory(true);
        other.placeUnit(0, 0, 500, 500);
        const fs::path file = dir / "protected.scx";
        check(other.save(file, err), "a map with a history");
        Bytes raw;
        std::vector<ArchiveFile> files;
        readMapChk(file, raw, err), readMapFiles(file, files, err);
        std::erase_if(files, [](const ArchiveFile& f) { return f.name == kChkArchivePath; });
        raw.push_back('X');
        check(writeMap(file, raw, files, err), "protected by another program");
        Editor closed(data);
        check(closed.open(file, err) && closed.isProtectedMap() && !closed.keepsHistory() && !closed.exportHistory(0, dir / "no.scx", err), "it opens with no history to export");
        // Many sections, with a history in the file.
        Chk many = other.chk();
        for (int k = 0; k < 60000; ++k) many.sections.push_back(Section{SectionName("MASK"), Bytes{}});
        check(writeMap(file, many.serialize(), files, err), "a map with 60,000 sections of one name");
        const auto t0 = std::chrono::steady_clock::now();
        Editor slow(data);
        const bool opened = slow.open(file, err);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        check(opened && !slow.keepsHistory() && ms < 5000, "opens with no history: " + std::to_string(int(ms)) + " ms");
    }

    // The order that a brush lays the tiles of a change in (the timeline's playback with Immersive mode).
    {
        constexpr int W = 96, H = 64;
        const std::vector<uint16_t> before(size_t(W) * H, 7);
        std::vector<uint16_t> after = before;
        const auto dab = [&](int cx, int cy, int r) {
            for (int y = std::max(0, cy - r); y <= std::min(H - 1, cy + r); ++y)
                for (int x = std::max(0, cx - r); x <= std::min(W - 1, cx + r); ++x) after[size_t(y) * W + size_t(x)] = 9;
        };
        const auto all = [&](const std::vector<uint32_t>& order) {
            std::vector<int> seen(after.size(), 0);
            for (uint32_t i : order) ++seen[i];
            for (size_t i = 0; i < after.size(); ++i)
                if (seen[i] != int(before[i] != after[i])) return false;
            return true;
        };
        for (int x = 10; x <= 80; ++x) dab(x, 10 + x / 4, 1);  // a stroke to the right
        std::vector<uint32_t> order = brushOrder(before, after, W, 0).tiles;
        check(all(order), "a stroke: each of its tiles once");
        check(order.front() % W <= 10 && order.back() % W >= 80, "from the end that is near the last edit to the other one");
        int back = 0;
        for (size_t i = 1; i < order.size(); ++i) back = std::max(back, int(order[i - 1] % W) - int(order[i] % W));
        check(back <= 4, "without a jump back: " + std::to_string(back));
        order = brushOrder(before, after, W, W * H - 1).tiles;
        check(all(order) && order.front() % W >= 80, "the last edit at its other end: the other way");
        dab(20, 50, 2);  // a second part
        order = brushOrder(before, after, W, 0).tiles;
        size_t turns = 0;
        for (size_t i = 1; i < order.size(); ++i) turns += (order[i - 1] / W >= 48) != (order[i] / W >= 48);
        check(all(order) && turns == 1, "two parts: one after the other");
        after = before;
        for (int y = 0; y < H; y += 4)
            for (int x = 0; x < W; x += 4) after[size_t(y) * W + size_t(x)] = 9;
        check(all(brushOrder(before, after, W, 0).tiles), "many small parts: each tile once");
        std::fill(after.begin(), after.end(), uint16_t(9));
        const auto t0 = std::chrono::steady_clock::now();
        const std::vector<uint16_t> large(256 * 256, 1), larger(256 * 256, 2);
        check(brushOrder(large, larger, 256, 0).tiles.size() == large.size() && std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(500), "a whole map of 256 x 256");
        check(brushOrder(before, before, W, 0).tiles.empty() && brushOrder(before, large, W, 0).tiles.empty(), "no change, or two sizes: none");
        // A thick stroke: its front is a diamond's, so the tiles of its middle come before those of its edges.
        after = before;
        for (int x = 10; x <= 80; ++x) dab(x, 30, 6);
        const LayOrder thick = brushOrder(before, after, W, 30 * W);
        std::vector<size_t> place(after.size(), 0);
        for (size_t k = 0; k < thick.tiles.size(); ++k) place[thick.tiles[k]] = k;
        check(all(thick.tiles) && place[30 * W + 50] < place[25 * W + 50] && place[30 * W + 50] < place[35 * W + 50], "a thick stroke: the middle first");
        check(thick.ends.size() > 10 && thick.ends.back() == thick.tiles.size() && std::is_sorted(thick.ends.begin(), thick.ends.end()), "in steps");
    }

    // The way that the brush went is in the entry of a stroke, and in the file.
    {
        std::vector<uint32_t> steps{0, 0, 5, 4, 70000, 1}, read;
        check(unpackHistorySteps(packHistorySteps(steps), read) && read == steps, "steps, packed and read");
        Editor ed(data);
        ed.newMap(64, 64, 0, 2, err);
        ed.setKeepHistory(true);
        const std::vector<uint16_t> start = ed.terrain().tiles;
        const auto stroke = [&](const std::vector<int>& xs, int y, uint16_t t) {
            ed.beginTerrainStroke();
            for (int x : xs) ed.paintTerrain(x * 32, y * 32, t, 2);
            ed.endTerrainStroke();
        };
        stroke({50, 44, 38, 32, 26, 20, 14}, 20, 3);  // to the left
        const std::vector<uint16_t> one = ed.terrain().tiles;
        const fs::path file = dir / "laid.scx";
        check(ed.save(file, err), "saved " + err);
        Editor again(data);
        check(again.open(file, err) && again.history() && again.history()->size() == 1, "and opened");
        const LayOrder o = strokeOrder(start, one, again.history()->entry(1).laid);
        check(o.ends.size() >= 5 && o.ends.size() <= 7 && o.tiles.front() % 64 > 40 && o.tiles.back() % 64 < 24, "a stroke to the left comes to the left");
        check(o.tiles.size() == size_t(std::count_if(start.begin(), start.end(), [&, i = size_t(0)](uint16_t t) mutable { return t != one[i++]; })), "all of its tiles");
        check(strokeOrder(one, start, {}).tiles.empty() && strokeOrder(start, start, again.history()->entry(1).laid).tiles.empty(), "none, or another change: not known");
        ed.placeUnit(0, 0, 500, 1500);
        check(ed.history()->entry(2).laid.empty(), "an edit after it has none");
        ed.undo(), ed.undo(), ed.redo();
        check(ed.history()->size() == 1 && !ed.history()->entry(1).laid.empty(), "undo and redo: it stays");
        ed.paintTerrain(20 * 32, 50 * 32, 3, 2);
        check(ed.history()->size() == 2 && ed.history()->entry(2).laid.empty(), "one dab: none");
    }

    // A stroke of the isometric brush that comes in steps: each step looks as the brush made it, the last one is the edit.
    for (const int size : {64, 256}) {
        Editor ed(data), half(data);
        ed.newMap(size, size, 0, 2, err), half.newMap(size, size, 0, 2, err);
        ed.setKeepHistory(true);
        const Chk from = ed.chk();
        const std::vector<int> xs{50, 44, 38, 32, 26, 20, 14};
        ed.beginTerrainStroke();
        for (int x : xs) ed.paintTerrain(x * 32, 20 * 32, 3, 2);
        ed.endTerrainStroke();
        half.beginTerrainStroke();
        for (int x : {50, 44, 38, 32}) half.paintTerrain(x * 32, 20 * 32, 3, 2);
        half.endTerrainStroke();
        const std::vector<uint16_t> start = readTerrain(from, "MTXM").tiles, one = ed.terrain().tiles, part = half.terrain().tiles;
        const LayOrder o = strokeOrder(start, one, ed.history()->entry(1).laid);
        auto lay = ed.isomLay(from, ed.chk(), o);
        check(lay != nullptr, "an isometric stroke");
        if (!lay) continue;
        const auto t0 = std::chrono::steady_clock::now();
        size_t near = 0, all = 0;
        bool kept = true;
        for (size_t k = 0; k <= o.ends.size(); ++k) {
            const std::vector<uint16_t> now = lay->at(k);
            for (size_t i = 0; i < now.size(); ++i) {
                kept = kept && (start[i] != one[i] || now[i] == one[i]);
                if (k == 4 && part[i] / 16 != start[i] / 16) ++all, near += now[i] / 16 == part[i] / 16;
            }
            if (!k) check(now == start, "no step: the map of before");
            if (k == o.ends.size()) check(now == one, "all steps: the edit's own tiles");
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / double(o.ends.size());
        std::printf("isometric steps, %d x %d: %zu of %zu tiles as the brush at the middle, %.1f ms a step\n", size, size, near, all, ms);
        check(kept, "no other tiles");
        check(all && near * 10 >= all * 8, "the middle is near what the brush had made");
        check(ms < 60, "in time");
        check(!ed.isomLay(ed.chk(), ed.chk(), o), "no change of the corners: none");
    }

    // Build: euddraft gets a map without the history (and StarDraft's other files).
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, 1, err);
        ed.placeUnit(214, 0, 500, 500);
        const fs::path file = dir / "build.scx";
        check(ed.save(file, err), "a map for a project");
        std::random_device rd;
        const fs::path parent = dir / ("project-" + std::to_string(rd()));  // (a new folder: a project's must not be there)
        fs::create_directories(parent);
        EudProject pr;
        check(EudProject::create(parent, "history", file, pr, err), "the project " + err);
        check(pr.writeBuildMap({}, err) && !fs::exists(pr.buildMap()), "no history: euddraft reads the project's map");
        Editor own(data);
        check(own.open(pr.inputMap(), err), "the project's map " + err);
        own.setKeepHistory(true);
        own.placeUnit(0, 0, 700, 700);
        check(own.save(pr.inputMap(), err), "with a history");
        Bytes b, chk, same;
        check(pr.writeBuildMap({}, err) && fs::exists(pr.buildMap()) && !readMapFile(pr.buildMap(), b, err, kHistoryFile), "euddraft's map has none");
        check(readMapChk(pr.buildMap(), chk, err) && readMapChk(pr.inputMap(), same, err) && chk == same, "and it is the same scenario");
        check(readMapFile(pr.inputMap(), b, err, kHistoryFile), "the project's map keeps it");
        own.setKeepHistory(false);
        check(own.save(pr.inputMap(), err) && pr.writeBuildMap({}, err) && !fs::exists(pr.buildMap()), "off again: the project's map");
        // The notes and the layers are not for the players either, with no history too.
        std::vector<ArchiveFile> files;
        const auto ownFiles = [&](const fs::path& map) {
            files.clear();
            readMapFiles(map, files, err);
            return std::count_if(files.begin(), files.end(), [](const ArchiveFile& f) { return f.name.rfind("stardraft\\", 0) == 0; });
        };
        own.setNotes("a plan");
        own.setArchiveFiles({{kMapNotesFile, Bytes{'{', '}'}}, {"staredit\\wav\\a.wav", Bytes{1, 2, 3}}});
        check(own.save(pr.inputMap(), err) && !readMapFile(pr.inputMap(), b, err, kHistoryFile) && ownFiles(pr.inputMap()) >= 2, "a map with notes and no history");
        check(pr.writeBuildMap({}, err) && fs::exists(pr.buildMap()) && ownFiles(pr.buildMap()) == 0, "euddraft's map has none of StarDraft's files");
        check(readMapFile(pr.buildMap(), b, err, "staredit\\wav\\a.wav") && b == Bytes({1, 2, 3}), "and it keeps the map's sound");
        check(ownFiles(pr.inputMap()) >= 2, "the project's map keeps its notes");
    }

    std::printf(failures ? "%d FAILED\n" : "all ok\n", failures);
    return failures ? 1 : 0;
}
