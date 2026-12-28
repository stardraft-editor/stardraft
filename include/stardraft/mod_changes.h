#pragma once
// What a mod changes of the game, and what a map uses of the game's data (docs/spec/game-mods.md SCR-263 to SCR-267): so that a mission of the
// Campaign page can show the changes that its players see. The data itself stays one for the whole mod.
//
// A worker can do all of it: load reads the files, and nothing of the program.

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/mission_choices.h"

namespace stardraft {

class GameData;
struct CampaignMission;

// An entry of the mod's data: a .dat ("units"), "strings" (from 1), "buttons", "iscript", "icons", "wireframes" (`field` "Group" or
// "Transport": of these small ones), "interface" (interfacePictures), "colors" (of the players).
using DataEntry = std::pair<std::string, int>;

struct ModChange {
    enum class Kind {
        Value,         // a field of a .dat: was, now
        New,           // an entry that the game does not have
        Text,          // a game text: wasText, nowText
        Sound,         // the file of a sound: wasText, nowText
        Other,         // another part of the entry: `field` ("Requirements"), or all of it (buttons, a script)
        File,          // a file with no entry
        EntryFile      // a file of the entry: its graphics, sound or portrait
    } kind = Kind::Value;
    DataEntry at;
    std::string field, file;
    uint32_t was = 0, now = 0;
    std::string wasText, nowText;
};

// Who has which units in a map, and what they can make: from the map's own sections, triggers and settings.
struct MapUnits {
    static constexpr int kPlayers = 12;
    std::array<std::set<int>, kPlayers> units;
    std::array<std::set<int>, kPlayers> noUnits, noUpgrades, noTechs;  // what a player cannot make, research or use
};
// `choices`: the file beside the map (null: none). What one of the choices gives counts.
MapUnits mapUnits(const GameData& game, const Chk& chk, const MissionChoices* choices = nullptr);

class ModChanges {
public:
    // What cannot be read is left out, and `notes` has a line for each; its file is one with no entry then. `language` (mod_languages.h): the texts
    // and the sounds are the ones of its players, and the files for the other languages have no entry.
    void load(const GameData& game, const std::filesystem::path& folder, const std::string& language = {});
    const std::vector<ModChange>& changes() const { return changes_; }  // by .dat, entry and field; the files last
    const std::vector<std::string>& notes() const { return notes_; }

    // The data that a map uses: its players' units, what they can build, train and research, and from these the weapons, graphics, sounds, texts
    // and icons that they lead to. Not followed: what a script or an AI script makes, and requirements.
    std::set<DataEntry> uses(const MapUnits& map) const;

private:
    struct Tables;
    std::shared_ptr<const Tables> tables_;
    std::vector<ModChange> changes_;
    std::vector<std::string> notes_;
};

// The file of the mod is one of this mission's own: its map, a file in the map's folders, or its story text, in any language.
bool missionOwns(const CampaignMission& m, const std::string& file);

}  // namespace stardraft
