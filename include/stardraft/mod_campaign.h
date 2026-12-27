#pragma once
// The game's own campaigns in a mod of StarCraft: Remastered (docs/spec/game-mods.md SCR-90): the missions, the map of each, and the
// story texts that the game shows before a mission and at the end of a campaign.
// A mission's map is `<folder>\staredit\scenario.chk` with its sounds in `<folder>\staredit\wav`; arr\mapdata.dat and
// arr\mapdata.tbl give the folder. The texts are `rez\est*.txt` and `rez\epilog*.txt`. HD graphics use the file `*_hd.txt` where there is one:
// the same text on more pages. Each call reads the disk again, so a worker can do it.

#include <filesystem>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/map_file.h"
#include "stardraft/mod_files.h"

namespace stardraft {

struct CampaignListLine {  // a line of the mod's own list as it was read: a change is refused when the file has another one there
    int line = -1;
    std::string text;
};
struct CampaignMission {
    int campaign = 0;                // 0 to 5, in the game's order (campaignTitle); 6: not in the mod's own list
    int home = 0;                    // its campaign in the game
    std::string number;              // "1", "5a"; empty: the tutorial, the bonus mission, the epilogue
    enum class Kind { Mission, Tutorial, Bonus, Epilogue, Cinematic } kind = Kind::Mission;
    std::string map;                 // the map's name for the game (empty: an epilogue)
    std::string texts;               // the text file's
    std::string name;                // from the text ("WASTELAND")
    std::vector<std::string> pages;  // the story text, a page each, lines by \n
    std::vector<int> silent;         // the pages that have no text in the game: a video alone
    bool modMap = false, modTexts = false;  // the mod has its own
    bool modChoices = false;         // it has choices in the briefing room (stardraft/mission_choices.h)
    // In the mod's own list (campaignListFile): its line, from 0 (-1: no list, or not in it).
    CampaignListLine at;
    bool hidden = false;             // the menu does not show it until the player gets there
    int race = -1;                   // the briefing room's: 0 Zerg, 1 Terran, 2 Protoss (-1: a cinematic, or no list)
    int cinematic = 0;               // a cinematic's number
};
const char* campaignTitle(int campaign);
// With the mod's own list, its order; then the missions that are not in it. `problem`: why the list cannot be read (the game's order then).
std::vector<CampaignMission> campaignMissions(const GameData& game, const ModFolderFiles& files, std::string* problem = nullptr);

// The mod's own list of missions, samase\mtl_campaign.ini, which the plugin mtl reads: a section for each campaign, a line for each
// mission or cinematic. The changes keep every other line. False: `error`. `at` is the line after it.
extern const char* const campaignListFile;
bool campaignListMove(const ModFolderFiles& files, CampaignListLine& at, int by, std::string& error);  // up (-1) or down (1) in its campaign
bool campaignListHide(const ModFolderFiles& files, CampaignListLine& at, bool hidden, std::string& error);
bool campaignListRace(const ModFolderFiles& files, CampaignListLine& at, int race, std::string& error);

// The name that a file of the game's has in the mod: the loader takes a language's own before the plain one, so the mod's file there is the one.
std::string campaignPlace(const ModFolderFiles& files, const std::string& name);
// The mod's file, else the game's in English.
bool campaignRead(const GameData& game, const ModFolderFiles& files, const std::string& name, Bytes& out, bool& mod, std::string& error);
bool campaignReadGame(const GameData& game, const std::string& name, Bytes& out, std::string& error);

// The map file `from` (.scx, .scm or .chk) in the place of a mission's: the scenario, and its sounds. `sounds`: how many;
// `left`: the sounds that cannot be a file beside the map (campaignSoundFits).
bool campaignReplaceMap(const ModFolderFiles& files, const std::string& map, const std::filesystem::path& from, int& sounds, int& left, std::string& error);
// A map's file `name` is a sound that can be beside a mission's map: in staredit\wav, with a name that a folder can have.
bool campaignSoundFits(const std::string& name);
// The game's map and sounds again.
bool campaignResetMap(const ModFolderFiles& files, const std::string& map, std::string& error);
// A mission's map saved as a .chk: true for its path. The sounds that the open map has go beside it.
bool campaignMapPath(const std::filesystem::path& path);
bool campaignSaveSounds(const std::filesystem::path& path, const std::vector<ArchiveFile>& files, std::string& error);

// One page of a story text, in the mod: in the file for HD and in the one for SD.
bool campaignSetPage(const GameData& game, const ModFolderFiles& files, const std::string& texts, size_t page, const std::string& text, std::string& error);
bool campaignResetTexts(const ModFolderFiles& files, const std::string& texts, std::string& error);

// A story text file's pages, and a page's new text: the rest of the file stays byte for byte.
std::vector<std::string> storyPages(const Bytes& file);
bool storySetPage(Bytes& file, size_t page, const std::string& text);

}  // namespace stardraft
