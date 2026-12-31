#include "stardraft/tileset.h"

#include <cstring>

#include "byteio.h"
#include "stardraft/game_data.h"

namespace stardraft {

const char* tilesetName(uint16_t era) {
    static const char* names[8] = {"badlands", "platform", "install", "ashworld",
                                   "jungle",   "desert",   "ice",     "twilight"};
    return names[era & 7];
}

std::span<const PaletteCycle> paletteCycles(uint16_t era) {
    static constexpr PaletteCycle kThree[] = {{1, 6}, {7, 13}, {248, 254}};  // Badlands, Jungle
    static constexpr PaletteCycle kLava[] = {{1, 4}, {5, 8}, {9, 12}};       // Ashworld
    static constexpr PaletteCycle kTwo[] = {{1, 13}, {248, 254}};            // Desert, Ice, Twilight
    switch (Era(era & 7)) {
    case Era::Badlands:
    case Era::Jungle: return kThree;
    case Era::Ashworld: return kLava;
    case Era::Desert:
    case Era::Ice:
    case Era::Twilight: return kTwo;
    default: return {};
    }
}

std::array<Rgb, 256> cycledPalette(const std::array<Rgb, 256>& palette, uint16_t era, uint64_t step) {
    std::array<Rgb, 256> out = palette;
    for (const PaletteCycle& c : paletteCycles(era)) {
        const uint64_t n = uint64_t(c.last - c.first) + 1;
        for (uint64_t i = 0; i < n; ++i) out[c.first + (i + step) % n] = palette[c.first + i];
    }
    return out;
}

// CV5's records.
static std::vector<TileGroup> groupsOf(const Bytes& cv5) {
    std::vector<TileGroup> groups;
    groups.resize(cv5.size() / 52);
    for (size_t i = 0; i < groups.size(); ++i) {
        size_t o = i * 52;
        TileGroup& g = groups[i];
        g.type = readU16(cv5, o);
        g.buildability = cv5[o + 2];
        g.groundHeight = cv5[o + 3];
        for (int k = 0; k < 4; ++k) g.edges[k] = readU16(cv5, o + 4 + 2 * k);
        for (int k = 0; k < 4; ++k) g.extra[k] = readU16(cv5, o + 12 + 2 * k);
        for (int k = 0; k < 16; ++k) g.megatiles[k] = readU16(cv5, o + 20 + 2 * k);
    }
    return groups;
}

bool Tileset::loadGroups(const GameData& data, uint16_t era, std::string& error) {
    *this = {};
    this->era = era;
    const std::string name = std::string("TileSet\\") + tilesetName(era) + ".cv5";
    Bytes cv5;
    if (!data.readFile(name, cv5, error)) return false;
    if (cv5.size() % 52) {
        error = name + " is " + std::to_string(cv5.size()) + " bytes, not a multiple of 52";
        return false;
    }
    groups = groupsOf(cv5);
    return true;
}

bool Tileset::load(const GameData& data, uint16_t era, std::string& error) {
    this->era = era;
    groups.clear();
    megatiles.clear();
    minitiles.clear();
    minitileFlags.clear();
    std::string base = std::string("TileSet\\") + tilesetName(era);
    Bytes cv5, vx4, vr4, wpe, vf4;
    // (.vx4ex: Remastered's megatiles, 32-bit minitile references; .vx4: the 1.16.1 files', 16-bit)
    bool wide = true;
    if (!data.readFile(base + ".cv5", cv5, error)) return false;
    if (!data.readFile(base + ".vx4ex", vx4, error)) {
        std::string narrowError;
        if (!data.readFile(base + ".vx4", vx4, narrowError)) return false;
        wide = false;
    }
    if (!data.readFile(base + ".vr4", vr4, error) || !data.readFile(base + ".wpe", wpe, error) || !data.readFile(base + ".vf4", vf4, error))
        return false;
    if (wpe.size() < 1024) {
        error = base + ".wpe is too small";
        return false;
    }
    // Whole records only: a partial record is a damaged file.
    const struct {
        const Bytes& file;
        const char* ext;
        size_t record;
    } records[] = {{cv5, ".cv5", 52}, {vx4, wide ? ".vx4ex" : ".vx4", size_t(wide ? 64 : 32)}, {vr4, ".vr4", 64}, {vf4, ".vf4", 32}};
    for (const auto& r : records)
        if (r.file.size() % r.record) {
            error = base + r.ext + " is " + std::to_string(r.file.size()) + " bytes, not a multiple of " +
                    std::to_string(r.record);
            return false;
        }

    groups = groupsOf(cv5);

    megatiles.resize(vx4.size() / (wide ? 64 : 32));
    for (size_t i = 0; i < megatiles.size(); ++i)
        for (int k = 0; k < 16; ++k) megatiles[i][k] = wide ? readU32(vx4, i * 64 + 4 * k) : readU16(vx4, i * 32 + 2 * k);

    minitiles.resize(vr4.size() / 64);
    for (size_t i = 0; i < minitiles.size(); ++i) std::memcpy(minitiles[i].data(), vr4.data() + i * 64, 64);

    minitileFlags.resize(vf4.size() / 32);
    for (size_t i = 0; i < minitileFlags.size(); ++i)
        for (int k = 0; k < 16; ++k) minitileFlags[i][k] = readU16(vf4, i * 32 + 2 * k);

    for (int i = 0; i < 256; ++i) palette[i] = {wpe[i * 4], wpe[i * 4 + 1], wpe[i * 4 + 2]};
    groupTerrains.clear(), groupPieces.clear(), modTerrains.clear(), pieceNeighbors.clear(), pieceNeighborTiles.clear();
    if (const UnitDataLoader* mod = data.unitDataLoader(); mod && mod->tileset) mod->tileset(*this);
    return true;
}

std::set<std::pair<uint16_t, uint16_t>> Tileset::detailedPieces(const ModTerrain& m) const {
    auto pastGap = [&](const TerrainPiece& p) {
        const TileGroup* g = (p[1] >> 4) == (p[2] >> 4) ? nullptr : groupFor(p[1]);
        for (size_t k = 0; g && k < size_t(p[1] & 15); ++k)
            if (!g->megatiles[k]) return true;
        return false;
    };
    std::map<uint16_t, int> first;  // (per game group: the lowest variant number of a piece past the gap)
    for (const TerrainPiece& p : m.pieces)
        if (p.variant >= 0 && pastGap(p))
            if (auto [it, fresh] = first.try_emplace(p[0], p.variant); !fresh) it->second = std::min<int>(it->second, p.variant);
    std::set<std::pair<uint16_t, uint16_t>> out;
    for (const TerrainPiece& p : m.pieces)
        if (const auto it = first.find(p[0]); pastGap(p) || (it != first.end() && p.variant >= it->second)) out.insert({p[1], p[2]});
    for (const auto& [tiles, detailed] : m.detailedMarks) {
        if (detailed) out.insert(tiles);
        else out.erase(tiles);
    }
    return out;
}

int Tileset::megatileFor(uint16_t tileValue) const {
    size_t group = tileValue >> 4;
    if (group >= groups.size()) return -1;
    uint16_t mega = groups[group].megatiles[tileValue & 15];
    return mega < megatiles.size() ? mega : -1;
}

const TileGroup* Tileset::groupFor(uint16_t tileValue) const {
    size_t group = tileValue >> 4;
    return group < groups.size() ? &groups[group] : nullptr;
}

}  // namespace stardraft
