#pragma once
// The build of a campaign (docs/dev/campaign-outcomes.md): the source maps into the output folder, one copy of a map
// for each combination of the outcomes that it carries and that a map before it goes to (a map that no map goes to gets
// all its combinations).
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
#include <set>
#include <string>
#include <vector>

#include "stardraft/campaign.h"

namespace stardraft {

class GameData;
struct ClassicTrigger;

// The checks (before a file is written; each message once):
//   errors, for every target: a Set next scenario that names no map of the campaign or no copy that the build writes (no
//     or a wrong letter for a decision that the next map carries, or a decision set after this map), a next map name of more than
//     Campaign::kMaxNextName bytes, EUD conditions or actions (the game does not go on after an EUD map), the map of an
//     EUD project, a Cosmonarchy BW map (no mod campaigns yet);
//   errors, Classic: strings that do not fit STR (65535 bytes), a player color that only Remastered has (CRGB ids 12-21);
//   warnings: a map before the last with no Set next scenario, a decision that no map reads or an outcome that no map
//     goes to, a map that no map goes to, a trigger with two next maps, a map that sets a decision's counter itself or
//     that reads a decision and has units of its counter's type; Classic: a CRGB color that is random, the player's choice or
//     an RGB value (1.16.1 shows the COLR color), an Ogg Vorbis sound (1.16.1 plays WAV only).
struct CampaignBuildReport {
    std::vector<std::filesystem::path> written;  // the files in the output folder, in the order of the build
    std::vector<std::string> errors;             // the checks that stop the build: no file is written
    std::vector<std::string> warnings;           // checker messages: the build goes on
    std::vector<int> copies;                     // of each map: the number of its copies (1: the map itself, or one copy)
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

// The values of a decision (0-based) with which a trigger's conditions on its counter can hold. Value 0 is also the counter
// at 0 (no value set yet).
std::set<int> campaignValuesIn(const CampaignDecision& d, const ClassicTrigger& t);

// The file name of a copy ("Mission 3_B_A.scx").
std::string campaignVariantName(const Campaign& c, const CampaignVariant& v);

// Builds the campaign into its output folder for its target, or only the copy `only` (then only the checks of its map).
// False with `error` when a map does not open, a map needs more than Campaign::kMaxVariants copies, a decision has fewer
// than 2 or more than Campaign::kMaxOutcomes outcomes or a counter that is not a unit type (0-227) and player (1-12) of
// the game, two decisions have one counter, two files of the build have one
// name, a check stops the build (report.errors; no file is written), or a file cannot be written.
bool buildCampaign(const GameData& data, const Campaign& c, CampaignBuildReport& report, std::string& error,
                   const CampaignVariant* only = nullptr);

// The checks of the build only: report.errors and report.warnings, no file written. False with `error` only when the
// build cannot start (a map does not open, the limit of copies, the output folder).
bool checkCampaign(const GameData& data, const Campaign& c, CampaignBuildReport& report, std::string& error);

// How the maps go to each other, for a picture of the campaign: from the map files as they are saved, without the game's
// files. A map that does not open has its cause in `error`, and the others show.
struct CampaignFlowMap {
    std::string error;                 // why the map does not open; empty: it opens
    std::string title;                 // the scenario's name
    int width = 0, height = 0, era = 0;
    std::vector<int> sets, reads, carries;  // decisions: its triggers set the value, read it, or its copies are made for it
    std::vector<std::string> lost;     // the next map texts that name no map of the campaign
    int copies = 1;                    // the copies that the build writes
};
// A way from one map (or copy) to the next. `values`: for each decision the values with which the game goes this way;
// empty: with any value.
struct CampaignLink {
    int from = -1, to = -1;
    std::vector<std::set<int>> values;
};
struct CampaignFlow {
    std::vector<CampaignFlowMap> maps;
    std::vector<CampaignLink> links;       // from and to: indexes in Campaign::maps
    std::vector<CampaignVariant> copies;   // all copies that the build writes, in the order of the maps
    std::vector<CampaignLink> copyLinks;   // from and to: indexes in `copies`
    std::string error;                     // why there are no copies (a map needs too many)
};
CampaignFlow campaignFlow(const Campaign& c);

// The unit types that the maps of the campaign use (a placed unit, or a trigger's condition or action): a new decision's
// counter is none of them (Campaign::addDecision, `avoid`). A map that does not open is left out.
std::set<uint16_t> campaignUsedUnits(const Campaign& c);

// Renames map i to `name` (no extension) in its folder, and each Set next scenario of the campaign's maps that names it.
// `changed`: the map files that were written or renamed (as they are named now). Saves campaign.json. False with `error`
// for a name that is not a file name or that another map has, or a file that cannot be read or written.
bool renameCampaignMap(Campaign& c, size_t i, const std::string& name, std::vector<std::filesystem::path>& changed, std::string& error);

// Removes decision i. The Set next scenario texts of the map that sets it lose its letter (the letters of the map's other
// decisions stay theirs). `changed` and `error` as above; saves campaign.json.
bool removeCampaignDecision(Campaign& c, size_t i, std::vector<std::filesystem::path>& changed, std::string& error);

}  // namespace stardraft
