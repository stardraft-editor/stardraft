#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/pathing_regions.h"

#include <StormLib.h>
#include <algorithm>
#include <bit>
#include <climits>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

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
    if (!readMapChk(path, raw, error)) throw std::runtime_error(error);
    ParseReport report;
    Map m{};
    m.chk = Chk::parse(raw, &report);
    ensure(!report.negativeSize && !report.truncatedSection && !report.trailingBytes,
           "expected ordinary CHK sections");
    const auto dim = m.chk.effective("DIM ");
    const auto era = m.chk.effective("ERA ");
    m.terrain.width = u16(dim, 0);
    m.terrain.height = u16(dim, 2);
    m.era = u16(era, 0) & 7;
    const auto tiles = m.chk.effective("MTXM");
    ensure(m.terrain.width && m.terrain.height &&
           tiles.size() == size_t(m.terrain.width) * m.terrain.height * 2, "invalid MTXM dimensions");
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

Scores measure(const Map& map, const Bytes& unitData, const PathingRegions& regions) {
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
        for (auto object : local) {
            const auto gather = approach(regions, worker, collision(unitData, object), start.center, occupied);
            const auto deliver = approach(regions, worker, hall, object.center, occupied);
            const int region = regionAt(regions, gather);
            if (region >= 0 && region == regionAt(regions, deliver)) {
                ++count.paired;
                count.common = std::max(count.common, ++regionTotals[region]);
            }
        }
    }
    return scores;
}

struct Edit {
    int x, y, expected, replacement;
    std::string kind;
    auto key() const { return std::tie(y, x, expected, replacement, kind); }
    bool operator<(const Edit& other) const { return key() < other.key(); }
};

std::vector<Edit> loadEdits(const fs::path& path) {
    std::ifstream input(path);
    ensure(input.good(), "could not open candidate or plan file");
    std::vector<Edit> edits;
    std::string line;
    int number = 0;
    while (std::getline(input, line)) {
        ++number;
        std::istringstream fields(line.substr(0, line.find('#')));
        fields >> std::ws;
        if (fields.eof()) continue;
        Edit edit{};
        std::string extra;
        ensure(bool(fields >> edit.x >> edit.y >> edit.expected >> edit.replacement >> edit.kind) &&
               !(fields >> extra), "invalid edit at line " + std::to_string(number));
        edits.push_back(std::move(edit));
    }
    return edits;
}

int walkMask(const Tileset& tileset, int value) {
    if (value < 0 || value > 65535) return -1;
    const int mega = tileset.megatileFor(uint16_t(value));
    if (mega < 0 || size_t(mega) >= tileset.minitileFlags.size()) return -1;
    int mask = 0;
    for (size_t i = 0; i < 16; ++i)
        if (tileset.minitileFlags[mega][i] & Tileset::kWalkable) mask |= 1 << i;
    return mask;
}

int mineralTargetMask(const Map& map, int x, int y) {
    int mask = 0;
    for (const auto& resource : map.resources) {
        const auto [rx, ry] = resource.center;
        if (resource.id < 176 || resource.id > 178 || rx / kTilePixels != x || ry / kTilePixels != y)
            continue;
        const int col = (rx % kTilePixels) / kWalkPixels;
        const int row = (ry % kTilePixels) / kWalkPixels;
        mask |= 1 << (4 * row + col);
    }
    return mask;
}

int heightLevel(uint16_t flags) {
    return (flags & 4) ? 2 : (flags & 2) ? 1 : 0;
}

std::optional<std::string> terrainSafetyError(const Tileset& tileset, const Edit& edit, int keepWalkable) {
    const auto& original = tileset.minitileFlags.at(tileset.megatileFor(uint16_t(edit.expected)));
    const auto& replacement = tileset.minitileFlags.at(tileset.megatileFor(uint16_t(edit.replacement)));
    if (keepWalkable & ~walkMask(tileset, edit.replacement))
        return "replacement blocks a protected minitile such as a mineral target";
    for (size_t i = 0; i < original.size(); ++i)
        if (heightLevel(original[i]) != heightLevel(replacement[i]))
            return "replacement changes minitile elevation";
    return {};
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

int visualDifference(const Tileset& tileset, int oldTile, int newTile, int visible) {
    const auto& original = tileset.megatiles.at(tileset.megatileFor(uint16_t(oldTile)));
    const auto& replacement = tileset.megatiles.at(tileset.megatileFor(uint16_t(newTile)));
    int difference = 0;
    for (int i = 0; i < 16; ++i) {
        if (!(visible & (1 << i)) || original[i] == replacement[i]) continue;
        const auto a = original[i], b = replacement[i];
        const auto& before = tileset.minitiles.at(a >> 1);
        const auto& after = tileset.minitiles.at(b >> 1);
        for (int pixel = 0; pixel < 64; ++pixel) {
            const auto c = tileset.palette[before[pixel ^ ((a & 1) ? 7 : 0)]];
            const auto d = tileset.palette[after[pixel ^ ((b & 1) ? 7 : 0)]];
            difference += std::abs(int(c.r) - d.r) + std::abs(int(c.g) - d.g) + std::abs(int(c.b) - d.b);
        }
    }
    return difference;
}

void printTileFits(const Map& map, const Tileset& tileset, const Bytes& unitData,
                   int x, int y, const std::string& kind, int extraKeep) {
    ensure(x >= 0 && x < map.terrain.width && y >= 0 && y < map.terrain.height, "tile is outside the map");
    ensure(kind == "covered" || kind == "exposed", "tile-fit kind must be covered or exposed");
    ensure(extraKeep >= 0 && extraKeep <= 0xffff, "keep-walkable mask must be a 16-bit value");
    const int original = map.terrain.tiles[y * map.terrain.width + x];
    const int oldMask = walkMask(tileset, original);
    ensure(oldMask >= 0 && std::popcount(unsigned(oldMask)) > 12, "use the original walkable tile as the baseline");
    const int required = mineralTargetMask(map, x, y) | extraKeep;
    std::map<int, std::pair<int, int>> byMask;
    for (int value = 0; value < int(std::min<size_t>(65536, 16 * tileset.groups.size())); ++value) {
        const int mega = tileset.megatileFor(uint16_t(value));
        if (mega <= 0 || size_t(mega) >= tileset.megatiles.size()) continue;
        const int mask = walkMask(tileset, value);
        if (mask < 0 || std::popcount(unsigned(mask)) > 12 || (required & ~mask) || (mask & ~oldMask)) continue;
        const Edit edit{x, y, original, value, kind};
        if (terrainSafetyError(tileset, edit, required) || placementError(map, tileset, unitData, edit, false)) continue;
        const int visible = kind == "covered" ? mask | (~oldMask & 0xffff) : 0xffff;
        const auto score = std::pair{visualDifference(tileset, original, value, visible), value};
        const auto existing = byMask.find(mask);
        if (existing == byMask.end() || score < existing->second) byMask[mask] = score;
    }
    std::vector<std::tuple<int, int, int, int>> ranked;
    for (const auto& [mask, score] : byMask)
        ranked.emplace_back(std::popcount(unsigned(oldMask & ~mask)), score.first, score.second, mask);
    std::sort(ranked.begin(), ranked.end());
    std::cout << "x,y,expected,replacement,kind,walkable_minitiles,walk_mask,keep_walkable_mask\n";
    for (const auto& [blocked, difference, value, mask] : ranked)
        std::cout << x << ',' << y << ',' << original << ',' << value << ',' << kind << ','
                  << std::popcount(unsigned(mask)) << ',' << mask << ',' << required << '\n';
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

struct Archive {
    HANDLE value = nullptr;
    ~Archive() { if (value) SFileCloseArchive(value); }
};

void saveCopy(const Map& map, const fs::path& input, const fs::path& output, const std::vector<Edit>& edits) {
    ensure(!fs::exists(output), "output already exists");
    Chk chk = map.chk;
    auto* mtxm = chk.find("MTXM");
    auto* tile = chk.find("TILE");
    ensure(mtxm && tile && mtxm->data.size() == tile->data.size(), "expected existing MTXM and TILE sections");
    for (const auto& edit : edits) {
        const size_t offset = 2 * size_t(edit.y * map.terrain.width + edit.x);
        for (auto* section : {mtxm, tile}) {
            section->data[offset] = uint8_t(edit.replacement);
            section->data[offset + 1] = uint8_t(edit.replacement >> 8);
        }
    }
    const auto expected = chk.serialize();
    ensure(fs::copy_file(input, output), "could not copy the source map");
    try {
        {
            Archive archive;
            ensure(SFileOpenArchive(output.c_str(), 0, 0, &archive.value), "could not open the map copy for writing");
            HANDLE file = nullptr;
            ensure(SFileCreateFile(archive.value, kChkArchivePath, 0, DWORD(expected.size()), 0,
                                   MPQ_FILE_COMPRESS | MPQ_FILE_REPLACEEXISTING, &file),
                   "could not replace scenario.chk in the copy");
            const bool written = SFileWriteFile(file, expected.data(), DWORD(expected.size()), MPQ_COMPRESSION_PKWARE);
            const bool finished = SFileFinishFile(file);
            ensure(written && finished, "could not finish scenario.chk");
        }
        Bytes actual;
        std::string error;
        ensure(readMapChk(output, actual, error) && actual == expected, "saved scenario failed read-back verification");
    } catch (...) {
        std::error_code ignored;
        fs::remove(output, ignored);
        throw;
    }
}

void print(const Map& map, const Scores& before, const Scores& after) {
    std::cout << "player,race,resources,paired_before,paired_after,common_before,common_after\n";
    for (size_t i = 0; i < map.starts.size(); ++i) {
        const auto a = before[i], b = after[i];
        std::cout << map.starts[i].player << ",Terran," << a.resources << ','
                  << a.paired << ',' << b.paired << ',' << a.common << ',' << b.common << '\n';
    }
}

bool preserves(const Scores& original, const Scores& baseline, const Scores& proposed, size_t focus) {
    for (size_t i = 0; i < baseline.size(); ++i) {
        const auto old = (i == focus ? original : baseline)[i], current = proposed[i];
        if (current.paired < old.paired || (i != focus && current.common < old.common)) return false;
    }
    return true;
}

struct Trial {
    std::vector<Edit> edits;
    Scores scores;
};

auto resultKey(const Trial& trial, size_t focus) {
    const auto count = trial.scores[focus];
    return std::tuple{count.paired, count.common, -int(trial.edits.size())};
}

Trial search(const Map& map, const Bytes& unitData, const Tileset& tileset, const Scores& original,
             const std::vector<Edit>& options, const Trial& seed, size_t focus, int maxEdits) {
    Trial best = seed;
    std::vector<Trial> beam{seed};
    constexpr size_t kBeamWidth = 6;
    auto better = [focus](const Trial& a, const Trial& b) {
        if (resultKey(a, focus) != resultKey(b, focus)) return resultKey(a, focus) > resultKey(b, focus);
        return a.edits < b.edits;
    };
    for (int step = 0; step < maxEdits; ++step) {
        const auto count = best.scores[focus];
        if (count.common == count.resources) break;
        std::vector<Trial> next;
        std::set<std::vector<Edit>> visited;
        for (const auto& state : beam) {
            for (const auto& edit : options) {
                if (std::ranges::any_of(state.edits, [&](const Edit& p) { return p.x == edit.x && p.y == edit.y; }))
                    continue;
                auto edits = state.edits;
                edits.push_back(edit);
                std::ranges::sort(edits, [](const Edit& a, const Edit& b) { return a < b; });
                if (!visited.insert(edits).second) continue;
                const auto regions = computePathingRegions(editedTerrain(map, edits), tileset);
                if (regions.tooMany) continue;
                Trial candidate{std::move(edits), measure(map, unitData, regions)};
                if (!preserves(original, seed.scores, candidate.scores, focus)) continue;
                // A pair of edits can improve the focus base even if the first
                // replacement temporarily loses a match from the seed plan.
                if (preserves(seed.scores, seed.scores, candidate.scores, focus) && better(candidate, best))
                    best = candidate;
                if (next.size() < kBeamWidth || better(candidate, next.back())) {
                    next.push_back(std::move(candidate));
                    std::sort(next.begin(), next.end(), better);
                    if (next.size() > kBeamWidth) next.pop_back();
                }
            }
        }
        if (next.empty()) break;
        beam = std::move(next);
    }
    return best;
}

int run(const std::vector<fs::path>& args) {
    const auto mode = args.size() < 2 ? std::string{} : args[1].string();
    const bool searching = mode == "search" || mode == "wall-search";
    const bool replaying = mode == "replay" || mode == "wall-replay";
    const bool fitting = mode == "tile-fit";
    const bool auditing = mode == "audit-tiles";
    ensure((replaying && args.size() == 6) || (searching && (args.size() == 8 || args.size() == 9)) ||
           (fitting && (args.size() == 7 || args.size() == 8)) || (auditing && args.size() == 5),
        "usage:\n"
        "  stardraft-pathing-repair replay GAME MAP PLAN OUTPUT_MAP\n"
        "  stardraft-pathing-repair search GAME MAP CANDIDATES OUTPUT_PLAN PLAYER MAX_ADDITIONS [SEED_PLAN]\n"
        "  stardraft-pathing-repair tile-fit GAME ORIGINAL_MAP X Y covered|exposed [KEEP_WALKABLE_MASK]\n"
        "  stardraft-pathing-repair audit-tiles GAME ORIGINAL_MAP PLAN\n"
        "  use wall-search or wall-replay for reviewed inner-wall candidates");
    const bool allowWall = mode.starts_with("wall-");
    const Map map = loadMap(args[3]);
    GameData game;
    std::string error;
    Bytes unitData;
    Tileset tileset;
    if (!game.open(args[2], error) || !game.readFile("arr\\units.dat", unitData, error) ||
        !tileset.load(game, map.era, error)) throw std::runtime_error(error);
    ensure(unitData.size() == 19876, "expected standard Brood War units.dat");
    if (fitting) {
        const int keep = args.size() == 8 ? std::stoi(args[7].string(), nullptr, 0) : 0;
        printTileFits(map, tileset, unitData, std::stoi(args[4].string()), std::stoi(args[5].string()), args[6].string(), keep);
        return 0;
    }
    auto review = [&](const Edit& edit) {
        const auto invalid = placementError(map, tileset, unitData, edit, allowWall || auditing);
        if (invalid) return invalid;
        return terrainSafetyError(tileset, edit, mineralTargetMask(map, edit.x, edit.y));
    };
    if (auditing) {
        const auto edits = loadEdits(args[4]);
        int failures = 0;
        for (const auto& edit : edits) {
            const auto invalid = review(edit);
            if (!invalid) continue;
            ++failures;
            std::cerr << "Tile (" << edit.x << ", " << edit.y << "): " << *invalid << '\n';
        }
        std::cout << "Checked " << edits.size() << " tile edits. Failures: " << failures << '\n';
        return failures ? 1 : 0;
    }
    const auto sourceRegions = computePathingRegions(map.terrain, tileset);
    ensure(!sourceRegions.tooMany, "source map exceeds the region limit");
    const auto before = measure(map, unitData, sourceRegions);
    auto validate = [&](const Edit& edit) {
        const auto invalid = searching ? review(edit) : placementError(map, tileset, unitData, edit, allowWall);
        ensure(!invalid, "tile (" + std::to_string(edit.x) + ", " + std::to_string(edit.y) + "): " +
              invalid.value_or(""));
    };
    auto assessPlan = [&](const std::vector<Edit>& plan) {
        const auto regions = computePathingRegions(editedTerrain(map, plan), tileset);
        ensure(!regions.tooMany, "plan exceeds the region limit");
        return measure(map, unitData, regions);
    };

    if (replaying) {
        const auto edits = loadEdits(args[4]);
        for (const auto& edit : edits) validate(edit);
        const auto after = assessPlan(edits);
        saveCopy(map, args[3], args[5], edits);
        print(map, before, after);
        return 0;
    }

    ensure(!fs::exists(args[5]), "output plan already exists");
    const int player = std::stoi(args[6].string());
    const auto target = std::ranges::find(map.starts, player, &Object::player);
    ensure(target != map.starts.end(), "focus player has no start location");
    const size_t focus = size_t(target - map.starts.begin());
    const int maxAdditions = std::stoi(args[7].string());
    ensure(maxAdditions > 0, "max additions must be positive");
    auto seed = args.size() == 9 ? loadEdits(args[8]) : std::vector<Edit>{};
    for (const auto& edit : seed) validate(edit);
    const auto baseline = seed.empty() ? before : assessPlan(seed);
    auto options = loadEdits(args[4]);
    std::erase_if(options, [&](const Edit& edit) {
        const auto invalid = review(edit);
        if (invalid) std::cerr << "Excluded (" << edit.x << ", " << edit.y << "): " << *invalid << '\n';
        return bool(invalid);
    });
    const Trial best = search(map, unitData, tileset, before, options, {std::move(seed), baseline}, focus, maxAdditions);
    std::ofstream output(args[5]);
    ensure(output.good(), "could not create output plan");
    output << "# x y expected replacement kind\n";
    for (const auto& edit : best.edits)
        output << edit.x << ' ' << edit.y << ' ' << edit.expected << ' ' << edit.replacement << ' ' << edit.kind << '\n';
    output.close();
    ensure(output.good(), "could not save output plan");
    print(map, before, best.scores);
    return 0;
}
}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        return run(std::vector<fs::path>(argv, argv + argc));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
