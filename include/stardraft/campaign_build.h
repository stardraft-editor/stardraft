#pragma once
// The build of a campaign (docs/dev/campaign-outcomes.md): the source maps into the output folder, one copy of a map
// for each combination of the outcomes that it carries.
//
// A map carries a decision when the decision is set in a map before it, and this map or a map after it reads it (a
// Deaths condition on the decision's counter). A copy's name is the map's name plus "_<letter>" for each decision that
// it carries, in the order of the decisions: "Mission 3_B_A.scx". A map that carries no decision keeps its name.
//
// In each copy:
//   - a first trigger (All players, Always) sets each carried decision's counter to the copy's outcome (A: 1, B: 2, ...);
//   - each Set next scenario that names a map of the campaign gets the name of the correct copy: the outcomes that this
//     copy carries, plus the letters that the text gives for the decisions set in this map ("Mission 2_B.scx" in the
//     map that sets Weapon: outcome B of Weapon).
// The source maps do not change.

#include <filesystem>
#include <string>
#include <vector>

#include "stardraft/campaign.h"

namespace stardraft {

class GameData;

struct CampaignBuildReport {
    std::vector<std::filesystem::path> written;  // the files in the output folder, in the order of the build
    std::vector<std::string> warnings;           // checker messages: the build went on
};

// One copy: the map (index in Campaign::maps) and, for each decision (index in Campaign::decisions), its outcome
// (0-based), or -1 for a decision that the map does not carry.
struct CampaignVariant {
    int map = -1;
    std::vector<int> outcomes;
};

// The decisions that each map carries (indexes in Campaign::decisions), from the maps' triggers. False with `error`
// when a map does not open.
bool campaignCarried(const GameData& data, const Campaign& c, std::vector<std::vector<int>>& carried, std::string& error);

// The file name of a copy ("Mission 3_B_A.scx").
std::string campaignVariantName(const Campaign& c, const CampaignVariant& v);

// Builds the campaign into its output folder, or only the copy `only`. False with `error` when a map does not open, a
// map needs more than Campaign::kMaxVariants copies, or a file cannot be written.
bool buildCampaign(const GameData& data, const Campaign& c, CampaignBuildReport& report, std::string& error,
                   const CampaignVariant* only = nullptr);

}  // namespace stardraft
