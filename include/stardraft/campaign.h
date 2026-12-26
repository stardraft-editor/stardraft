#pragma once
// A campaign project (roadmap R25): the maps of a campaign in their order, in campaign.json in the campaign's folder.
// The maps are files of their own (classic maps); the campaign keeps their paths (relative to its folder when they are
// in it), so a map opens from the campaign, and data and terrain can be copied from one map to another
// (Editor::copyMapData, Editor::copyTerrain).
//
// Outcomes (docs/dev/campaign-outcomes.md): a decision is set in one map and read in the maps after it. The game cannot
// carry a value to the next map, so the build (campaign_build.h) makes one copy of a map for each outcome that it
// reads. In the maps, a decision is a death counter (an unused unit type of one player): outcome A is 1, B is 2, ...
//   map that sets it:  Set next scenario "Mission 2_B.scx" (the next map's name plus the outcome's letter)
//   map that reads it: Deaths: Player 8 has exactly 2 deaths of Cantina
// The build gives each copy a first trigger that sets the counter, and points each Set next scenario at the correct copy.
//
// The target (docs/dev/research-campaign-projects.md) is the game that plays the built maps: StarCraft: Remastered, or
// Classic (the 1.16.1 game and Remastered: Brood War maps with STR strings and no Remastered-only data).

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace stardraft {

struct CampaignDecision {
    std::string name;                   // "Weapon" (unique in the campaign)
    std::filesystem::path map;          // the map that sets it, as in Campaign::maps
    std::vector<std::string> outcomes;  // 2 to kMaxOutcomes names; outcome i has the letter 'A' + i and the value i + 1
    uint16_t unit = 181;                // the death counter: a unit type (default Cantina) ...
    uint8_t player = 7;                 // ... of a player (0-based; default Player 8)
};

// The game that plays the built maps. Remastered: the maps keep their version. Classic: VER 205 (63 for a StarCraft map
// of Remastered), STR strings, and the build stops on data that only Remastered reads.
enum class CampaignTarget : uint8_t { Remastered = 0, Classic = 1 };
const char* campaignTargetKey(CampaignTarget t);  // "remastered", "classic" (the value in campaign.json)

struct Campaign {
    static constexpr const char* kFileName = "campaign.json";
    static constexpr int kVersion = 2;      // the version that save writes; a file with a higher version does not load
    static constexpr int kMaxOutcomes = 8;
    static constexpr int kMaxVariants = 8;  // the copies of one map
    static constexpr size_t kMaxNextName = 31;  // the game keeps the Set next scenario name in 32 bytes (with its end)
    std::filesystem::path folder;              // the campaign's folder (campaign.json is in it)
    std::string name;
    CampaignTarget target = CampaignTarget::Remastered;  // (a file with no target, or an unknown one: Remastered)
    std::vector<std::filesystem::path> maps;   // in the campaign's order; relative to `folder` when inside it
    std::filesystem::path source = "source";   // the source maps (relative to `folder` when inside it)
    std::filesystem::path output = "output";   // the maps that the build writes (relative to `folder` when inside it)
    std::vector<CampaignDecision> decisions;   // in their order (the order of the letters in a copy's name)

    // Makes a new campaign in `folder` (made when it does not exist; it must not hold a campaign already), with its
    // source and output folders.
    bool create(const std::filesystem::path& folder, const std::string& name, std::string& error,
                const std::filesystem::path& source = "source", const std::filesystem::path& output = "output");
    bool load(const std::filesystem::path& folderOrFile, std::string& error);
    bool save(std::string& error) const;
    // The path of map i as a file on the disk.
    std::filesystem::path mapFile(size_t i) const;
    std::filesystem::path sourceFolder() const { return source.is_absolute() ? source : folder / source; }
    std::filesystem::path outputFolder() const { return output.is_absolute() ? output : folder / output; }
    // Adds a map file at the end (relative to the folder when inside it). False when it is in the campaign already.
    bool add(const std::filesystem::path& file);
    // The index of a map in `maps` (the same path, or the same file); -1 when it is not in the campaign.
    int mapIndex(const std::filesystem::path& file) const;
    // A new decision for map `map` with these outcomes: the counter is the first default unit (Cantina, then the game's
    // unused unit types) that no other decision has and that is not in `avoid` (the units that the maps use:
    // campaignUsedUnits). False with `error` for a name in use, a map not in the campaign, fewer than 2 or more than
    // kMaxOutcomes outcomes, or no free default unit.
    bool addDecision(const std::string& name, const std::filesystem::path& map, const std::vector<std::string>& outcomes,
                     std::string& error, const std::set<uint16_t>& avoid = {});
    // Decision i with these names of its outcomes and this counter. The map that sets it stays, and so do the letters:
    // outcomes can be renamed, added at the end and taken off the end. False with `error` as addDecision, or for a
    // counter that is another decision's or not a unit type (0-227) and player (1-12) of the game.
    bool editDecision(size_t i, const CampaignDecision& to, std::string& error);
    // The decision of a death counter (unit, 0-based player); null when none.
    const CampaignDecision* decisionOf(uint32_t unit, uint32_t player) const;
    // The map that a Set next scenario text names, and the outcome letters after its name ("Mission 2_B.scx": the index
    // of Mission 2, "B"). -1 when the text names no map of the campaign.
    int nextMap(const std::string& text, std::string& letters) const;
    // The Set next scenario text that goes to map `to` with these outcomes (0-based) of the decisions that the map with the
    // row sets, in their order: "Mission 2_B.scx".
    std::string nextMapText(int to, const std::vector<int>& outcomes) const;
    // The decisions set in map i (indexes in `decisions`), in their order.
    std::vector<int> decisionsSetIn(int map) const;
};

// The default units of the death counters, in the order that addDecision gives them: Cantina, then the game's unused
// unit types.
const std::vector<uint16_t>& campaignCounterUnits();

// The letter of outcome i: 'A' + i.
inline char campaignOutcomeLetter(int i) { return char('A' + i); }

}  // namespace stardraft
