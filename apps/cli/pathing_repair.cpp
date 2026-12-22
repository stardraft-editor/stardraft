#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/pathing_regions.h"
#include "stardraft/map_protection.h"

#include "stardraft/editor.h"
#include "json.h"
#include <array>
#include <atomic>
#include <thread>
#include <cmath>
#include <algorithm>
#include <bit>
#include <climits>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

#include "pathing_repair.h"

namespace {
using namespace stardraft;
namespace fs = std::filesystem;

constexpr int kTilePixels = 32;
constexpr int kWalkPixels = 8;
constexpr int kSpawnBufferPixels = 15 * kTilePixels;
constexpr int kMainResourceRadius = 350;
constexpr int kMostlyUnwalkableMax = 12;

struct Point { int x, y; };
struct Box { int left, top, right, bottom; };
struct Object { int id, player; Point center; };
constexpr int kCommandCenter = 106;
constexpr int kScv = 7;

struct Map {
    Chk chk;
    TerrainLayer terrain;
    Bytes editorTiles;
    int era;
    std::vector<Object> starts, resources;
};

uint16_t u16(const Bytes& data, size_t i) {
    return uint16_t(data.at(i) | (data.at(i + 1) << 8));
}

void ensure(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

Map loadMap(const fs::path& path) {
    Bytes raw;
    std::string error;
    bool otherLocale = false;
    if (!readMapChk(path, raw, error, &otherLocale)) throw std::runtime_error(error);
    ParseReport report;
    Map m{};
    m.chk = Chk::parse(raw, &report);
    const auto protectedReason = mapProtection(m.chk, report, otherLocale);
    ensure(protectedReason.empty(), protectedReason);
    ensure(!report.negativeSize && !report.truncatedSection && !report.trailingBytes,
           "Expected ordinary CHK sections");
    const auto dim = m.chk.effective("DIM ");
    const auto era = m.chk.effective("ERA ");
    m.terrain.width = u16(dim, 0);
    m.terrain.height = u16(dim, 2);
    m.era = u16(era, 0) & 7;
    const auto tiles = m.chk.effective("MTXM");
    ensure(m.terrain.width && m.terrain.height &&
           tiles.size() == size_t(m.terrain.width) * m.terrain.height * 2, "invalid MTXM dimensions");
    m.editorTiles = m.chk.effective("TILE");
    ensure(m.editorTiles.empty() || m.editorTiles.size() == tiles.size(), "Invalid TILE dimensions");
    for (size_t i = 0; i < tiles.size(); i += 2) m.terrain.tiles.push_back(u16(tiles, i));
    for (const auto& section : m.chk.sections) {
        if (section.name != SectionName("UNIT") || section.data.size() % 36) continue;
        for (size_t i = 0; i < section.data.size(); i += 36) {
            Object object{u16(section.data, i + 8), section.data[i + 16] + 1,
                          {u16(section.data, i + 4), u16(section.data, i + 6)}};
            if (object.id == 214) m.starts.push_back(object);
            if ((object.id >= 176 && object.id <= 178) || object.id == 188) m.resources.push_back(object);
        }
    }
    std::ranges::sort(m.starts, {}, &Object::player);
    ensure(std::adjacent_find(m.starts.begin(), m.starts.end(), [](Object a, Object b) {
        return a.player == b.player;
    }) == m.starts.end(), "Expected one start per player");
    for (const auto& start : m.starts)
        ensure(start.center.x < m.terrain.width * 32 && start.center.y < m.terrain.height * 32,
               "Start location outside map");
    ensure(!m.starts.empty() && !m.resources.empty(), "map needs placed starts and resources");
    return m;
}

Box collision(const Bytes& data, const Object& object) {
    const size_t i = 12580 + 8 * size_t(object.id);
    const auto [x, y] = object.center;
    return {x - u16(data, i), y - u16(data, i + 2), x + u16(data, i + 4), y + u16(data, i + 6)};
}

bool overlaps(Box a, Box b) {
    return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom;
}

bool contains(Box a, Box b) {
    return a.left <= b.left && a.top <= b.top && a.right >= b.right && a.bottom >= b.bottom;
}

int distanceSquared(Point a, Point b) {
    const int dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

bool fitsTerrain(const PathingRegions& regions, Box body) {
    if (body.left < 0 || body.top < 0) return false;
    for (int y = body.top / kWalkPixels; y <= body.bottom / kWalkPixels; ++y)
        for (int x = body.left / kWalkPixels; x <= body.right / kWalkPixels; ++x)
            if (!regions.walkable(x, y)) return false;
    return true;
}

std::optional<Point> approach(const PathingRegions& regions, Box worker, Box target,
                              Point from, const std::vector<Box>& occupied) {
    std::optional<Point> best;
    int bestDistance = INT_MAX;
    for (int y = std::max(0, (target.top - worker.bottom - 12) / kWalkPixels);
         y <= (target.bottom - worker.top + 12) / kWalkPixels; ++y) {
        for (int x = std::max(0, (target.left - worker.right - 12) / kWalkPixels);
             x <= (target.right - worker.left + 12) / kWalkPixels; ++x) {
            const Point point{x * kWalkPixels + 4, y * kWalkPixels + 4};
            const int distance = distanceSquared(from, point);
            if (distance >= bestDistance) continue;
            const Box body{point.x + worker.left, point.y + worker.top,
                           point.x + worker.right, point.y + worker.bottom};
            const int gapX = std::max({0, target.left - body.right - 1, body.left - target.right - 1});
            const int gapY = std::max({0, target.top - body.bottom - 1, body.top - target.bottom - 1});
            if (std::max(gapX, gapY) >= kWalkPixels || !fitsTerrain(regions, body)) continue;
            if (std::ranges::any_of(occupied, [&](Box obstacle) { return overlaps(body, obstacle); })) continue;
            best = point;
            bestDistance = distance;
        }
    }
    return best;
}

struct Counts { int resources = 0, paired = 0, common = 0; };
using Scores = std::vector<Counts>;

int regionAt(const PathingRegions& regions, const std::optional<Point>& point) {
    return point ? regions.regionAt(point->x / kWalkPixels, point->y / kWalkPixels) : -1;
}

Json number(int n);
Json list();
Json fields(std::initializer_list<JsonField> values);
Json numbers(std::initializer_list<int> values);

Scores measure(const Map& map, const Bytes& unitData, const PathingRegions& regions, Json* details = nullptr) {
    Scores scores(map.starts.size());
    for (size_t i = 0; i < map.starts.size(); ++i) {
        const auto start = map.starts[i];
        std::vector<Object> local;
        for (auto object : map.resources)
            if (distanceSquared(object.center, start.center) <= kMainResourceRadius * kMainResourceRadius)
                local.push_back(object);

        const Box hall = collision(unitData, {kCommandCenter, start.player, start.center});
        const Box worker = collision(unitData, {kScv, start.player, {0, 0}});
        std::vector<Box> occupied{hall};
        for (auto object : local) occupied.push_back(collision(unitData, object));

        Counts& count = scores[i];
        count.resources = int(local.size());
        std::map<int, int> regionTotals;
        Json routes = list();
        int commonRegion = -1;
        for (auto object : local) {
            const auto gather = approach(regions, worker, collision(unitData, object), start.center, occupied);
            const auto deliver = approach(regions, worker, hall, object.center, occupied);
            const int region = regionAt(regions, gather);
            if (region >= 0 && region == regionAt(regions, deliver)) {
                ++count.paired;
                const int total = ++regionTotals[region];
                if (total > count.common) {
                    count.common = total;
                    commonRegion = region;
                }
            }
            if (details) {
                routes.items.push_back(numbers({object.id, object.center.x, object.center.y,
                                                gather ? gather->x : 0, gather ? gather->y : 0,
                                                deliver ? deliver->x : 0, deliver ? deliver->y : 0,
                                                region >= 0 && region == regionAt(regions, deliver) ? region : -1}));
            }
        }
        if (details) details->items.push_back(fields({
            {"player", number(start.player)}, {"x", number(start.center.x)}, {"y", number(start.center.y)},
            {"hall", numbers({hall.left, hall.top, hall.right + 1, hall.bottom + 1})},
            {"resources", number(count.resources)}, {"paired", number(count.paired)},
            {"common", number(count.common)}, {"region", number(commonRegion)}, {"routes", std::move(routes)}}));
    }
    return scores;
}

struct Edit {
    int x, y, expected, replacement;
    std::string kind;
    auto key() const { return std::tie(y, x, expected, replacement, kind); }
    bool operator<(const Edit& other) const { return key() < other.key(); }
};

int walkMask(const Tileset& tileset, int value) {
    if (value < 0 || value > 65535) return -1;
    const int mega = tileset.megatileFor(uint16_t(value));
    if (mega < 0 || size_t(mega) >= tileset.minitileFlags.size()) return -1;
    int mask = 0;
    for (size_t i = 0; i < 16; ++i)
        if (tileset.minitileFlags[mega][i] & Tileset::kWalkable) mask |= 1 << i;
    return mask;
}

std::optional<std::string> placementError(const Map& map, const Tileset& tileset, const Bytes& unitData,
                                           const Edit& edit, bool allowWall) {
    if (edit.x < 0 || edit.x >= map.terrain.width || edit.y < 0 || edit.y >= map.terrain.height)
        return "outside map";
    if (map.terrain.tiles[edit.y * map.terrain.width + edit.x] != edit.expected)
        return "original tile differs";
    const int before = walkMask(tileset, edit.expected);
    const int after = walkMask(tileset, edit.replacement);
    if (before < 0 || after < 0 || edit.expected == edit.replacement) return "invalid replacement";
    const int beforeCount = std::popcount(unsigned(before)), afterCount = std::popcount(unsigned(after));
    if (edit.kind == "wall") {
        if (allowWall && beforeCount <= kMostlyUnwalkableMax && afterCount > beforeCount && !(before & ~after))
            return {};
        return "wall fallback must open an existing mostly unwalkable tile and preserve its walkable minitiles";
    }
    if (beforeCount <= kMostlyUnwalkableMax || afterCount > kMostlyUnwalkableMax || (after & ~before))
        return "expected a walkable-to-mostly-unwalkable substitution";
    const int x = edit.x * kTilePixels, y = edit.y * kTilePixels;
    if (edit.kind == "covered") {
        for (int i = 0; i < 16; ++i) {
            if (!((before & ~after) & (1 << i))) continue;
            const int mx = x + (i % 4) * kWalkPixels, my = y + (i / 4) * kWalkPixels;
            const Box cell{mx, my, mx + kWalkPixels - 1, my + kWalkPixels - 1};
            if (!std::ranges::any_of(map.resources, [&](const Object& resource) {
                return contains(collision(unitData, resource), cell);
            })) return "newly blocked minitile lacks resource coverage";
        }
        return {};
    }
    if (edit.kind != "exposed") return "unknown placement kind";
    for (const auto& start : map.starts) {
        const Point nearest{std::clamp(start.center.x, x, x + kTilePixels - 1),
                            std::clamp(start.center.y, y, y + kTilePixels - 1)};
        if (distanceSquared(start.center, nearest) < kSpawnBufferPixels * kSpawnBufferPixels)
            return "inside the 15-tile spawn buffer";
    }
    return {};
}

TerrainLayer editedTerrain(const Map& map, const std::vector<Edit>& edits) {
    auto terrain = map.terrain;
    std::set<int> seen;
    for (const auto& edit : edits) {
        const int index = edit.y * terrain.width + edit.x;
        ensure(seen.insert(index).second, "plan contains overlapping tile substitutions");
        terrain.tiles.at(index) = uint16_t(edit.replacement);
    }
    return terrain;
}

void saveCopy(const Map& map, const fs::path& input, const fs::path& output, const std::vector<Edit>& edits) {
    ensure(!fs::exists(output), "output already exists");
    Chk chk = map.chk;
    auto* mtxm = chk.find("MTXM");
    auto* tile = chk.find("TILE");
    for (const auto& edit : edits) {
        const size_t offset = 2 * size_t(edit.y * map.terrain.width + edit.x);
        for (auto* section : {mtxm, tile}) {
            if (!section || section->data.empty()) continue;
            section->data[offset] = uint8_t(edit.replacement);
            section->data[offset + 1] = uint8_t(edit.replacement >> 8);
        }
    }
    std::string error;
    if (!copyMapWithChk(input, output, chk.serialize(), error)) throw std::runtime_error(error);
}


constexpr size_t kMaxCandidatesPerStart = 320;

bool inArea(Box area, int x, int y) {
    return x >= area.left && x <= area.right && y >= area.top && y <= area.bottom;
}

int integer(const Json& value, int lo, int hi, const char* name) {
    ensure(value.type == Json::Type::Number && value.n >= lo && value.n <= hi &&
           std::floor(value.n) == value.n, std::string("Invalid ") + name);
    return int(value.n);
}

std::vector<Box> areas(const Json* list, const Map& map) {
    if (!list) return {};
    ensure(list->type == Json::Type::Array && list->items.size() <= 64, "Expected up to 64 tile rectangles");
    std::vector<Box> result;
    for (const auto& entry : list->items) {
        ensure(entry.type == Json::Type::Array && entry.items.size() == 4, "Expected [left, top, right, bottom]");
        const auto& a = entry.items;
        const int x = integer(a[0], 0, map.terrain.width - 1, "left tile");
        const int y = integer(a[1], 0, map.terrain.height - 1, "top tile");
        result.push_back({x, y, integer(a[2], x, map.terrain.width - 1, "right tile"),
                               integer(a[3], y, map.terrain.height - 1, "bottom tile")});
    }
    return result;
}

struct TileGraphic {
    int mask = -1;
    std::array<int, 48> colors{};
};

std::vector<TileGraphic> tileGraphics(const Tileset& ts) {
    std::vector<TileGraphic> result(ts.megatiles.size());
    for (size_t i = 0; i < result.size() && i < ts.minitileFlags.size(); ++i) {
        auto& graphic = result[i];
        graphic.mask = 0;
        for (size_t k = 0; k < 16; ++k) {
            if (ts.minitileFlags[i][k] & Tileset::kWalkable) graphic.mask |= 1 << k;
            const size_t mini = ts.megatiles[i][k] >> 1;
            if (mini >= ts.minitiles.size()) continue;
            for (auto index : ts.minitiles[mini]) {
                const auto color = ts.palette[index];
                graphic.colors[k * 3] += color.r;
                graphic.colors[k * 3 + 1] += color.g;
                graphic.colors[k * 3 + 2] += color.b;
            }
        }
    }
    return result;
}

std::vector<std::vector<Edit>> candidates(const Map& map, const Tileset& ts, const Bytes& unitData,
                                         const std::vector<Box>& exposed, const std::vector<Box>& excluded,
                                         const std::vector<uint8_t>& protection) {
    const auto graphics = tileGraphics(ts);
    std::set<std::tuple<size_t, int, int>> seen;
    std::vector<int> replacements;
    for (size_t group = 0; group < ts.groups.size() && group < 4096; ++group) {
        const auto& entry = ts.groups[group];
        for (size_t variant = 0; variant < 16; ++variant) {
            const size_t mega = entry.megatiles[variant];
            if (!mega || mega >= graphics.size() || graphics[mega].mask < 0) continue;
            const int walkable = std::popcount(unsigned(graphics[mega].mask));
            if (walkable >= 8 && walkable <= kMostlyUnwalkableMax &&
                seen.emplace(mega, entry.groundHeight, entry.buildability & Tileset::kUnbuildable).second)
                replacements.push_back(int(group * 16 + variant));
        }
    }
    std::vector<Box> resources;
    for (const auto resource : map.resources) {
        if (std::ranges::any_of(map.starts, [&](Object start) {
            return distanceSquared(start.center, resource.center) <= kMainResourceRadius * kMainResourceRadius;
        })) resources.push_back(collision(unitData, resource));
    }

    using Ranked = std::tuple<int, int, Edit>;
    std::vector<std::vector<Ranked>> ranked(map.starts.size());
    for (int y = 0; y + 1 < map.terrain.height; ++y) {
        for (int x = 0; x < map.terrain.width; ++x) {
            const auto index = size_t(y) * map.terrain.width + x;
            if ((!protection.empty() && protection[index]) ||
                std::ranges::any_of(excluded, [&](Box b) { return inArea(b, x, y); })) continue;
            const Box tile{x * 32, y * 32, x * 32 + 31, y * 32 + 31};
            const bool nearResource = std::ranges::any_of(resources, [&](Box b) { return overlaps(b, tile); });
            if (!nearResource && !std::ranges::any_of(exposed, [&](Box b) { return inArea(b, x, y); })) continue;
            const Point center{x * 32 + 16, y * 32 + 16};
            const auto nearest = std::ranges::min_element(map.starts, {}, [&](Object s) {
                return distanceSquared(center, s.center);
            });
            const auto player = size_t(nearest - map.starts.begin());
            const int old = map.terrain.tiles[index];
            if (!map.editorTiles.empty() && u16(map.editorTiles, index * 2) != old) continue;
            const int mega = ts.megatileFor(uint16_t(old));
            if (mega <= 0 || size_t(mega) >= graphics.size()) continue;
            const auto& before = graphics[mega];
            if (before.mask < 0 || std::popcount(unsigned(before.mask)) <= kMostlyUnwalkableMax) continue;
            const auto* oldGroup = ts.groupFor(uint16_t(old));
            std::vector<std::tuple<int, int, Edit>> options;
            for (int value : replacements) {
                const auto* group = ts.groupFor(uint16_t(value));
                if (group->groundHeight != oldGroup->groundHeight ||
                    ((group->buildability ^ oldGroup->buildability) & Tileset::kUnbuildable)) continue;
                const int next = ts.megatileFor(uint16_t(value));
                const auto& after = graphics[next];
                if (after.mask & ~before.mask) continue;
                bool sameHeight = true;
                for (int k = 0; k < 16; ++k) {
                    if ((before.mask & (1 << k)) && ((ts.minitileFlags[mega][k] ^ ts.minitileFlags[next][k]) & 6))
                        sameHeight = false;
                }
                if (!sameHeight) continue;
                const Edit edit{x, y, old, value, nearResource ? "covered" : "exposed"};
                if (placementError(map, ts, unitData, edit, false)) continue;
                int visual = 0;
                for (size_t d = 0; d < before.colors.size(); ++d)
                    visual += std::abs(before.colors[d] - after.colors[d]);
                visual /= 48 * 64;
                if (visual > (nearResource ? 42 : 25)) continue;
                const int blocked = std::popcount(unsigned(before.mask & ~after.mask));
                options.emplace_back(visual + 3 * blocked, after.mask, edit);
            }
            std::sort(options.begin(), options.end());
            std::set<int> masks;
            for (const auto& [risk, mask, edit] : options) {
                if (!masks.insert(mask).second) continue;
                ranked[player].emplace_back(nearResource ? 0 : 1, risk, edit);
                if (masks.size() == (nearResource ? 2 : 1)) break;
            }
        }
    }
    std::vector<std::vector<Edit>> result(map.starts.size());
    for (size_t i = 0; i < ranked.size(); ++i) {
        auto& entries = ranked[i];
        std::sort(entries.begin(), entries.end());
        if (entries.size() > kMaxCandidatesPerStart) entries.resize(kMaxCandidatesPerStart);
        for (auto& entry : entries) result[i].push_back(std::move(std::get<2>(entry)));
        std::sort(result[i].begin(), result[i].end());
    }
    return result;
}

struct State {
    std::vector<Edit> edits;
    Scores scores;
};

State assess(const Map& map, const Tileset& ts, const Bytes& dat, std::vector<Edit> edits) {
    const auto regions = computePathingRegions(editedTerrain(map, edits), ts);
    return {std::move(edits), regions.tooMany ? Scores{} : measure(map, dat, regions)};
}

bool keepsScores(const Scores& scores, const Scores& floor) {
    if (scores.size() != floor.size()) return false;
    for (size_t i = 0; i < floor.size(); ++i)
        if (scores[i].paired < floor[i].paired || scores[i].common < floor[i].common) return false;
    return true;
}

bool complete(Counts score) {
    return score.common == score.resources;
}

int exposure(const State& state) {
    return int(std::ranges::count(state.edits, std::string("exposed"), &Edit::kind));
}

bool sameTile(const Edit& a, const Edit& b) {
    return a.x == b.x && a.y == b.y;
}

State search(const Map& map, const Tileset& ts, const Bytes& dat, const std::vector<Edit>& options,
             const Scores& floor, const State& seed, size_t focus, int width, int depth, bool commonFirst) {
    if (options.empty() || complete(seed.scores[focus])) return seed;
    auto rank = [&](const State& state) {
        int deficit = 0, total = 0;
        for (size_t i = 0; i < floor.size(); ++i) {
            const Counts score = state.scores[i];
            deficit += std::max(0, floor[i].paired - score.paired) + std::max(0, floor[i].common - score.common);
            total += score.paired + score.common;
        }
        const auto score = state.scores[focus];
        return std::tuple{-deficit, commonFirst ? score.common + score.paired : score.paired,
                          score.common, score.paired, total, -exposure(state), -int(state.edits.size())};
    };
    auto better = [&](const State& a, const State& b) {
        return rank(a) == rank(b) ? a.edits < b.edits : rank(a) > rank(b);
    };
    State best = seed;
    std::vector<State> beam{seed};
    std::set<std::vector<Edit>> visited{seed.edits};
    for (int step = 0; step < depth; ++step) {
        std::vector<State> trials;
        for (const auto& state : beam) {
            for (const auto& option : options) {
                auto edits = state.edits;
                auto existing = std::ranges::find_if(edits, [&](const Edit& e) { return sameTile(e, option); });
                const bool remove = existing != edits.end() && existing->key() == option.key();
                if (existing != edits.end()) edits.erase(existing);
                if (!remove) edits.insert(std::lower_bound(edits.begin(), edits.end(), option), option);
                if (visited.insert(edits).second) trials.push_back({std::move(edits), {}});
            }
        }
        if (trials.empty()) break;
        {
            std::atomic<size_t> next{0};
            const size_t workers = std::min({size_t(8), trials.size(), size_t(std::max(1u, std::thread::hardware_concurrency()))});
            std::vector<std::thread> threads;  // (not jthread: Apple's libc++ has none)
            for (size_t k = 0; k < workers; ++k) threads.emplace_back([&] {
                for (size_t i = next.fetch_add(1); i < trials.size(); i = next.fetch_add(1))
                    trials[i] = assess(map, ts, dat, std::move(trials[i].edits));
            });
            for (auto& t : threads) t.join();
        }
        std::erase_if(trials, [](const State& s) { return s.scores.empty(); });
        if (trials.empty()) break;
        std::sort(trials.begin(), trials.end(), better);
        if (keepsScores(trials.front().scores, floor) && better(trials.front(), best)) best = trials.front();
        if (complete(best.scores[focus])) break;
        beam.clear();
        // Keep distinct tile neighborhoods when many alternatives make the same score.
        std::set<std::vector<std::pair<int, int>>> sites;
        for (auto& trial : trials) {
            std::vector<std::pair<int, int>> cells;
            for (const auto& edit : trial.edits) cells.emplace_back(edit.x / 3, edit.y / 3);
            std::sort(cells.begin(), cells.end());
            if (!sites.insert(std::move(cells)).second) continue;
            beam.push_back(std::move(trial));
            if (int(beam.size()) == width) break;
        }
    }
    return best;
}

State prune(const Map& map, const Tileset& ts, const Bytes& dat, State best) {
    const Scores target = best.scores;
    for (;;) {
        State smaller = best;
        auto rank = [](const State& s) { return std::pair{exposure(s), s.edits.size()}; };
        for (size_t i = 0; i < best.edits.size(); ++i) {
            for (size_t j = i; j < best.edits.size(); ++j) {
                auto edits = best.edits;
                if (i != j) edits.erase(edits.begin() + j);
                edits.erase(edits.begin() + i);
                State test = assess(map, ts, dat, std::move(edits));
                if (keepsScores(test.scores, target) && rank(test) < rank(smaller)) smaller = std::move(test);
            }
        }
        if (rank(smaller) >= rank(best)) return best;
        best = std::move(smaller);
    }
}

Json number(int n) { Json j; j.type = Json::Type::Number; j.n = n; return j; }
Json string(std::string s) { Json j; j.type = Json::Type::String; j.s = std::move(s); return j; }
Json list() { Json j; j.type = Json::Type::Array; return j; }
Json fields(std::initializer_list<JsonField> values) { Json j; j.type = Json::Type::Object; j.fields = values; return j; }
Json numbers(std::initializer_list<int> values) {
    Json j = list();
    for (auto n : values) j.items.push_back(number(n));
    return j;
}

Json diagram(const Map& map, const Bytes& dat, const PathingRegions& regions, const fs::path& gridPath) {
    std::ofstream grid(gridPath, std::ios::binary);
    for (int y = 0; y < regions.walkH(); ++y) for (int x = 0; x < regions.walkW(); ++x) {
        const int encoded = (regions.regionAt(x, y) + 1) | (regions.walkable(x, y) ? 32768 : 0);
        const char cell[]{char(encoded & 255), char(encoded >> 8)};
        grid.write(cell, 2);
    }
    grid.close();
    ensure(grid.good(), "Could not write region grid");
    Json starts = list();
    measure(map, dat, regions, &starts);
    return fields({{"regions", number(int(regions.regions.size()))}, {"starts", std::move(starts)}});
}

}  // namespace

stardraft::Json runPathingRepair(stardraft::GameData& game, const fs::path& source, const fs::path& output,
                                 const stardraft::Json& options) {
    ensure(options.type == Json::Type::Object, "Expected repair options as a JSON object");
    ensure(fs::is_directory(output) && fs::is_empty(output), "Use an empty repair staging directory");
    std::string extension = source.extension().string();
    for (char& ch : extension) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    ensure(extension == ".scx" || extension == ".scm", "Choose a saved .scm or .scx map");
    const auto map = loadMap(source);
    ensure(map.starts.size() <= 8, "At most eight starting bases are supported");
    const auto allowed = areas(options.get("exposed_areas"), map);
    const auto excluded = areas(options.get("protected_areas"), map);
    Editor editor(game);
    std::string error;
    if (!editor.open(source, error)) throw std::runtime_error(error);
    ensure(!editor.mapValue("Mod"), "Use a standard Brood War map");
    ensure(!editor.isProtectedMap(), "Cannot repair a protected scenario");
    const auto& protection = editor.protectedTiles();
    ensure(protection.empty() || protection.size() == map.terrain.tiles.size(), "Invalid terrain protection mask");
    Bytes dat;
    Tileset ts;
    if (!game.readFile("arr\\units.dat", dat, error) || !ts.load(game, uint16_t(map.era), error))
        throw std::runtime_error(error);
    ensure(dat.size() == 19876, "Expected standard Brood War units.dat");
    const auto before = computePathingRegions(map.terrain, ts);
    ensure(!before.tooMany, "Source map exceeds the region limit");
    const auto baseline = measure(map, dat, before);
    ensure(std::ranges::all_of(baseline, [](Counts c) { return c.resources > 0; }),
           "Every starting location needs a nearby resource cluster");
    const auto pool = candidates(map, ts, dat, allowed, excluded, protection);
    State best{{}, baseline};
    const int origins = int(map.starts.size());
    Json candidateCounts = list();
    for (int i = 0; i < origins; ++i) {
        candidateCounts.items.push_back(number(int(pool[i].size())));
        std::vector<Edit> covered;
        for (const auto& edit : pool[i]) if (edit.kind == "covered") covered.push_back(edit);
        best = search(map, ts, dat, covered, best.scores, best, size_t(i), 8, 2, false);
        best = search(map, ts, dat, pool[i], best.scores, best, size_t(i), 12, 3, false);
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < origins; ++i) {
            auto floor = best.scores;
            floor[i] = baseline[i];
            best = search(map, ts, dat, pool[i], floor, best, size_t(i), pass == 0 ? 24 : 48, 5, true);
        }
    }
    for (size_t i = 0; i < pool.size(); ++i) {
        if (complete(best.scores[i]) || pool[i].empty()) continue;
        // A strong partial region can trap a bounded beam. Retry from the current patch
        // with that base's edits removed, keeping the other bases' scores as the acceptance floor.
        auto retained = best.edits;
        std::erase_if(retained, [&](const Edit& edit) {
            return std::binary_search(pool[i].begin(), pool[i].end(), edit);
        });
        if (retained.size() == best.edits.size()) continue;
        auto floor = best.scores;
        floor[i] = baseline[i];
        const State reset = assess(map, ts, dat, std::move(retained));
        if (reset.scores.empty()) continue;
        State alternative = search(map, ts, dat, pool[i], floor, reset, i, 52, 6, true);
        if (keepsScores(alternative.scores, best.scores) && alternative.scores[i].common > best.scores[i].common)
            best = std::move(alternative);
    }
    const size_t beforePrune = best.edits.size();
    best = prune(map, ts, dat, std::move(best));
    const auto after = computePathingRegions(editedTerrain(map, best.edits), ts);
    saveCopy(map, source, output / ("Repaired" + extension), best.edits);
    std::ofstream plan(output / "Pathing repair.plan");
    plan << "# x y expected replacement kind\n";
    Json edits = list();
    for (const auto& e : best.edits) {
        plan << e.x << ' ' << e.y << ' ' << e.expected << ' ' << e.replacement << ' ' << e.kind << '\n';
        edits.items.push_back(fields({{"x", number(e.x)}, {"y", number(e.y)}, {"kind", string(e.kind)},
                                     {"expected", number(e.expected)}, {"replacement", number(e.replacement)}}));
    }
    plan.close();
    ensure(plan.good(), "Could not write the repair plan");
    return fields({{"width", number(map.terrain.width)}, {"height", number(map.terrain.height)},
                   {"before", diagram(map, dat, before, output / "before-regions.dat")},
                   {"after", diagram(map, dat, after, output / "after-regions.dat")},
                   {"edits", std::move(edits)}, {"candidates_per_start", std::move(candidateCounts)},
                   {"pruned_tiles", number(int(beforePrune - best.edits.size()))}});
}
