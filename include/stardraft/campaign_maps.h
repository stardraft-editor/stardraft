#pragma once
// Changes of a campaign's maps from the campaign's own window (roadmap R25): one map's settings into another, the way
// from a map to the next one, and a new map after one. Each change of an open map is one undo step; nothing here saves
// the map that it changes (newCampaignMap writes the new file).

#include <filesystem>
#include <string>
#include <vector>

#include "stardraft/campaign_build.h"

namespace stardraft {

class Editor;
class GameData;

// The parts of a map that go into another one.
struct CampaignParts {
    bool settings = false;   // the unit, upgrade and technology settings, and the players' upgrades and technologies
    bool unitNames = false;  // the custom unit names
    bool title = false;      // the scenario's title and description
    bool players = false;    // the owners, races, colors and forces of the players
    bool switches = false;   // the switch names
    bool locations = false;  // the locations with their names (not Anywhere)
    bool terrain = false;    // the terrain with its doodads and the tileset; the maps have the same size
    bool any() const { return settings || unitNames || title || players || switches || locations || terrain; }
};
// The parts by their names in the CLI ("settings", "unit_names", ...). False for a name that is no part.
bool campaignPartFromName(const std::string& name, CampaignParts& parts);

// The parts of `from` into `to`, as one undo step. False with `error`, and `to` is not changed, when a map is protected
// or a part cannot be copied.
bool copyCampaignParts(Editor& to, const Editor& from, const CampaignParts& parts, std::string& error);

// The game goes from map `from` of the campaign, open in `ed`, to map `to`: each of its triggers with Victory gets a Set
// next scenario. A map that has Set next scenario only in triggers without Victory: those triggers change. `decision`: only
// when this decision has the value `value` (0-based), else as the triggers go now; -1: always, in place of the next map
// that they have. A trigger that itself sets the decision, or has a condition on it, changes only for that value; any other
// trigger is split by the value. A map with no such trigger gets a new one (`madeVictory`): Victory when the
// opponents have no buildings. One undo step.
bool linkCampaignMap(Editor& ed, const Campaign& c, int from, int to, int decision, int value, bool& madeVictory, std::string& error);

// Map `from`, open in `ed`, does not go to map `to` any more: its Set next scenario actions for it go. Returns how many.
int unlinkCampaignMap(Editor& ed, const Campaign& c, int from, int to);

// A map of the campaign taken out of its place in the flow and put into another one: the maps that led to it lead to its
// next map, and the maps around the new place lead to it and from it.
struct CampaignMoveStep {
    int map = 0;                          // whose triggers change
    std::vector<std::pair<int, int>> to;  // each way to a map and its new map (-1: no way before; no way now)
};
struct CampaignMove {
    std::vector<CampaignMoveStep> steps;
    int place = 0;  // the map's place in the campaign, after it is taken out
    bool any = false;  // something changes
};
constexpr int kCampaignAllBefore = -2;
// The plan to put map `map` between the maps `from` and `to`, which `flow` has a link between. `from` -1: before `to`, the first
// map; kCampaignAllBefore: before `to`, after every map that leads to it. `to` -1: after `from`, the last map. Both -1: the
// map goes out, and only the maps that led to it change (`place` -1). False with
// `error`: the map has more than one next map.
bool planCampaignMove(const Campaign& c, const CampaignFlow& flow, int map, int from, int to, CampaignMove& plan, std::string& error);
// One step of the plan in its map, open in `ed`, as one undo step. The campaign still has its old order.
bool applyCampaignMoveStep(Editor& ed, const Campaign& c, const CampaignMoveStep& step, std::string& error);
// The campaign's order after the steps (does not save).
void placeCampaignMap(Campaign& c, int map, int place);

// The name for a map after map `from`: its number one higher ("Mission 1" gives "Mission 2"), or a number at its end; no
// map of the campaign and no file in its folder has it.
std::string campaignNextName(const Campaign& c, int from);

// The place in the campaign for a map after map `from`: after it and the maps that it goes to now (`next`).
int campaignPlaceAfter(int from, const std::vector<int>& next);

// A new map file `name` (no extension) in the folder of map `from` (open in `like`), and its place in the campaign: at `at`.
//   copy: a copy of the map, without its ways to the next map and without the values that it sets;
//   else: a map of the same size and tileset with plain ground, the title `name` and the parts `parts`.
// Saves campaign.json. False with `error` for a name that is not a file name or is in use, or a file that cannot be written.
bool newCampaignMap(Campaign& c, const GameData& data, const Editor& like, int from, const std::string& name, bool copy, const CampaignParts& parts,
                    int at, std::string& error);

}  // namespace stardraft
