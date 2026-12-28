#pragma once
// The game's own campaigns in a mod of StarCraft: Remastered (docs/spec/game-mods.md SCR-90): the missions, the map of each, and the
// story texts that the game shows before a mission and at the end of a campaign.
// A mission's map is `<folder>\staredit\scenario.chk` with its sounds in `<folder>\staredit\wav`; arr\mapdata.dat and
// arr\mapdata.tbl give the folder. The texts are `rez\est*.txt` and `rez\epilog*.txt`. HD graphics use the file `*_hd.txt` where there is one:
// the same text on more pages. Each call reads the disk again, so a worker can do it.
// `language` (stardraft/mod_languages.h): "koKR", kAllLanguages, or kEnglishFirst. A change for one language needs the mod's file for all languages.

#include <filesystem>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/map_file.h"
#include "stardraft/mission_map.h"
#include "stardraft/mission_story.h"
#include "stardraft/mod_files.h"
#include "stardraft/mod_languages.h"
#include "stardraft/ui_screen.h"

namespace stardraft {

struct CampaignListLine {  // a line of the mod's own list as it was read: a change is refused when the file has another one there
    int line = -1;
    std::string text;
};
struct CampaignStory {  // a file with the text of a mission: the one for HD graphics, or the one for SD (or for both, when there is one only)
    std::string name;            // the game's name of it
    std::string alsoHd;          // a change goes into this file too: the mod has a text for SD only, and the game has one for HD
    Bytes bytes;
    bool mod = false, old = false;  // it is the mod's; the mod has a version before
    std::string before;             // the mission's own text (`pre_mission.txt`) that Reset took out: the version before is that one
    std::string language = kEnglishFirst, place;  // it was read for these players; the mod's file (empty: the game's)
    bool own = false;            // the mod has it for this language alone
    bool none = false;           // nobody has a file yet: `bytes` is an empty page to start with
};
struct CampaignMission {
    int campaign = 0;                // 0 to 5, in the game's order (campaignTitle); 6: not in the mod's own list
    int home = 0;                    // its campaign in the game, or the one that it was in when it left the mod's list
    std::string number;              // "1", "5a"; empty: the tutorial, the bonus mission, the epilogue
    enum class Kind { Mission, Tutorial, Bonus, Epilogue, Cinematic } kind = Kind::Mission;
    std::string map;                 // the map's name for the game (empty: an epilogue)
    std::string texts;               // the text file's
    std::string name;                // from the text ("WASTELAND")
    std::vector<std::string> pages;  // the story text, a page each, lines by \n
    std::vector<CampaignStory> stories;  // the file for HD, then the one for SD
    bool modMap = false, modTexts = false;  // the mod has its own
    bool ownMap = false;             // the map is for the language that was asked for alone
    bool modChoices = false;         // it has choices in the briefing room (stardraft/mission_choices.h)
    bool modSettings = false;        // it has settings of its own for the plugin mtl (mod_plugins::missionSettingsName)
    // In the mod's own list (campaignListFile): its line, from 0 (-1: no list, or not in it).
    CampaignListLine at;
    bool hidden = false;             // the menu does not show it until the player gets there
    int race = -1;                   // the briefing room's: 0 Zerg, 1 Terran, 2 Protoss (-1: a cinematic, or no list)
    int id = 0;                      // its number in the game, an entry of arr\mapdata.dat (0: none)
    int menuText = 0;                // in the list of the mod or the game, or when it left it: the number of its name in the game's menu (campaignMenuText; 0: none)
    bool modFiles = false;           // the mod has something of it: a file in the folder of its map, or a story text, in any language
    bool gameMap = false;            // the game has a map at this place
    int cinematic = 0;               // a cinematic's number
    bool canReset = false;           // the text of the mod can go: the game has one, or the mod has another for all languages
    bool alone = false;              // missionMapAlone, of a map of the mod
    MissionMapFit fit = MissionMapFit::Fits;  // whether its campaign can start the map (looked at for a map of the mod, or of another campaign)
    std::string misfit;              // missionMapFit's `what`
};
const char* campaignTitle(int campaign);
// With the mod's own list, its order; then the missions that are not in it. `problem`: why the list cannot be read (the game's order then).
std::vector<CampaignMission> campaignMissions(const GameData& game, const ModFolderFiles& files, std::string* problem = nullptr, const std::string& language = kEnglishFirst);

// The mod's own list of missions, samase\mtl_campaign.ini, which the plugin mtl reads: a section for each campaign, a line for each
// mission or cinematic. The changes keep every other line. False: `error`. `at` is the line after it.
extern const char* const campaignListFile;
bool campaignListMove(const ModFolderFiles& files, CampaignListLine& at, int by, std::string& error);  // up (-1) or down (1) in its campaign
bool campaignListHide(const ModFolderFiles& files, CampaignListLine& at, bool hidden, std::string& error);
bool campaignListRace(const ModFolderFiles& files, CampaignListLine& at, int race, std::string& error);
// A list with the game's own order, for a mod that has none.
bool campaignListCreate(const ModFolderFiles& files, std::string& error);
// A mission's line leaves the list, or all lines of a campaign do. The map and the texts stay in the mod. The line stays as a comment, so that
// campaignListAgain can put the mission back at its place with its name in the menu (the line of a cinematic goes: campaignAddFilm makes a new one).
bool campaignListRemove(const ModFolderFiles& files, const CampaignListLine& at, std::string& error);
bool campaignListClear(const ModFolderFiles& files, int campaign, std::string& error);
// The mission `id` goes into the list: after the line `after`, or at the end of the campaign (after.line -1). `added` is its line.
struct CampaignListEntry {
    int campaign = 0, id = 0, menuText = 0, race = 1;
    int film = 0;  // not 0: a cinematic with this video (`race` does not count, and `id` comes from the missions beside it)
};
bool campaignListInsert(const ModFolderFiles& files, const CampaignListEntry& e, const CampaignListLine& after, CampaignListLine& added, std::string& error);

// The names in the game's menu, rez\gluHist.json: the plugin's list has them by number, from 1.
constexpr int kCampaignMenuTexts = 87;
std::string campaignMenuText(const GameData& game, const ModFolderFiles& files, int number);
bool campaignSetMenuText(const ModFolderFiles& files, int number, const std::string& text, std::string& error);
int campaignFreeMenuTexts(const std::vector<CampaignMission>& missions);  // how many the list has not
int campaignFreeMenuText(const std::vector<CampaignMission>& missions);  // a number that the list has not (0: none)

// The videos that a cinematic of the list can play: the ones of the game's own lists, whose numbers and names are known from them.
struct CampaignFilm {
    int number = 0, menuText = 0, campaign = 0;
};
const std::vector<CampaignFilm>& campaignFilms();
std::vector<std::string> campaignFilmNames(const GameData& game, const std::string& language = kEnglishFirst);  // one for each: "The Dream"
// A new cinematic in the list, with the name of its video in the menu, after the line `after` or at the end of the campaign.
bool campaignAddFilm(const GameData& game, const ModFolderFiles& files, const std::vector<CampaignMission>& missions, int campaign, int film, const CampaignListLine& after,
                     CampaignListLine& added, std::string& error);
// Another video. The name in the menu changes with it when it is the name of the video before.
bool campaignSetFilm(const GameData& game, const ModFolderFiles& files, const std::vector<CampaignMission>& missions, CampaignListLine& at, int film, std::string& error);

// A new mission in a mod with a list of its own. It takes the number of one that is not in the list and that the mod has nothing of (`missions` is
// the list as it was read), else a new number: one more entry in arr\mapdata.dat, which must be in the extended format then. It gets an empty map, a
// story text with `name` and a name in the menu. Nothing of the mod is overwritten. All files or none: a change that fails leaves the mod as it was.
bool campaignRoom(const std::vector<CampaignMission>& missions, int count = 1);  // false: `count` new missions need a new number
// A mission that is not in the list goes back into it, with its own map and texts. In a StarCraft campaign its map is converted (campaignConvertMap).
bool campaignListAgain(const ModFolderFiles& files, const std::vector<CampaignMission>& missions, const CampaignMission& m, int campaign, const CampaignListLine& after,
                       CampaignListLine& added, std::string& error);
bool campaignAddMission(const GameData& game, const ModFolderFiles& files, const std::vector<CampaignMission>& missions, int campaign, const std::string& name,
                        const CampaignListLine& after, CampaignListLine& added, std::string& error, bool tryOnly = false);
// `tryOnly`: only whether it can, and nothing is written. A classic mapdata.dat is no error then: ask this before the mod's data gets the extended format.
// The folder of the mission `id` ("campaign\custom\mission01") in arr\mapdata.dat and arr\mapdata.tbl.
bool campaignSetFolder(const ModFolderFiles& files, int id, const std::string& folder, std::string& error);

// Where a change of the game's file goes in the mod (languageTarget).
std::string campaignPlace(const ModFolderFiles& files, const std::string& name, const std::string& language = kEnglishFirst);
// The mod's file, else the game's (in English when the language is not installed).
bool campaignRead(const GameData& game, const ModFolderFiles& files, const std::string& name, Bytes& out, bool& mod, std::string& error, const std::string& language = kEnglishFirst);
bool campaignReadGame(const GameData& game, const std::string& name, Bytes& out, std::string& error, const std::string& language = kEnglishFirst);

// The map file `from` (.scx, .scm or .chk) in the place of a mission's: the scenario, and its sounds. `sounds`: how many;
// `left`: the sounds that cannot be a file beside the map (campaignSoundFits). `campaign`: whose mission it is; a StarCraft campaign (0 to 2) gets the
// map converted, when it has nothing of Brood War.
bool campaignReplaceMap(const ModFolderFiles& files, const std::string& map, const std::filesystem::path& from, int& sounds, int& left, std::string& error, const std::string& language = kEnglishFirst, int campaign = -1);
// Another name for a mission: the first line of its text's last page, in the file for HD and in the one for SD, and its name in the game's menu.
bool campaignRename(const GameData& game, const ModFolderFiles& files, const CampaignMission& m, const std::string& name, std::string& error, const std::string& language = kEnglishFirst);
// The mission's map with its sounds as one map file in `folder`, which the loader can start (it takes no .chk). `out`: the file.
bool campaignPackMap(const GameData& game, const ModFolderFiles& files, const std::string& map, const std::filesystem::path& folder, std::filesystem::path& out, std::string& error,
                     const std::string& language = kEnglishFirst);
// The mission's map as a StarCraft campaign can start it (missionMapConvert), in the mod.
bool campaignConvertMap(const ModFolderFiles& files, const std::string& map, std::string& error, const std::string& language = kEnglishFirst);
constexpr bool campaignIsBroodWar(int campaign) { return campaign > 2; }  // (campaignTitle)
// A map's file `name` is a sound that can be beside a mission's map: in staredit\wav, with a name that a folder can have.
bool campaignSoundFits(const std::string& name);
// The game's map and sounds again.
bool campaignResetMap(const ModFolderFiles& files, const std::string& map, std::string& error, const std::string& language = kEnglishFirst);
// A mission's map saved as a .chk: true for its path. The sounds that the open map has go beside it.
bool campaignMapPath(const std::filesystem::path& path);
bool campaignSaveSounds(const std::filesystem::path& path, const std::vector<ArchiveFile>& files, std::string& error);

// What a page shows (docs/spec/game-mods.md SCR-203). A command names a picture as .pcx, and the file is a .dds: for HD at the plain path, with
// half of the size in HD2\, and for SD in SD\. `sd`: the one for SD graphics first.
// The file with the picture, or with the video or the sound: the mod's, else the game's. False: there is none.
struct StoryFile {
    std::string name;  // where it is, in the mod or the game
    bool mod = false;
};
bool storyFile(const GameData& game, const ModFolderFiles& files, const std::string& value, bool sd, StoryFile& out, const std::string& language = kEnglishFirst);
// The part that a screen of 4:3 shows, `width` pixels wide: the full height, and the middle of a wider picture (as the game's own SD pictures
// are of its HD ones). A narrower picture has black at its sides.
ArtPicture storyView(const ArtPicture& p, int width);
// The color of the text (0xRRGGBB): the letter's face in the first color of the FONTCOLOR picture.
bool storyFontColor(const Bytes& pcx, uint32_t& rgb);
// The places of the text on the screen, 640 x 480: the rectangles of rez\credits.ui.json. False: not a command for a place.
bool storyPlace(const GameData& game, const ModFolderFiles& files, const std::string& command, UiRect& out, const std::string& language = kEnglishFirst);
// What a page can have: the pictures, font colors, videos and sounds of the game's own story texts, and those of the mod. As the commands name them.
struct StoryChoices {
    struct Item {
        std::string value;
        bool mod = false;
    };
    std::vector<Item> pictures, fonts, videos, sounds;
};
StoryChoices storyChoices(const ModFolderFiles& files, const std::vector<std::string>& gameNames, const std::vector<CampaignMission>& missions);
// A picture in the mod for a page, at the game's three sizes, or a file as it is (a video or a sound, by `extension`). It gets a name that no file
// has yet, from `stem`; `value`: for the command.
bool storyAddPicture(const GameData& game, const ModFolderFiles& files, const std::string& stem, const ArtPicture& picture, std::string& value, std::string& error);
bool storyAddFile(const GameData& game, const ModFolderFiles& files, const std::string& stem, const std::string& extension, const Bytes& bytes, std::string& value, std::string& error);

// One page of a story text, in the mod: in the file for HD and in the one for SD.
bool campaignSetPage(const GameData& game, const ModFolderFiles& files, const std::string& texts, size_t page, const std::string& text, std::string& error, const std::string& language = kEnglishFirst);
bool campaignResetTexts(const ModFolderFiles& files, const std::string& texts, std::string& error, const std::string& language = kEnglishFirst);

// The files with the text `texts`, as they are now. The calls after it change the file for the language of `s`. Fresh: nobody changed `s` since it was read (else `error`).
std::vector<CampaignStory> campaignStories(const GameData& game, const ModFolderFiles& files, const std::string& texts, const std::string& language = kEnglishFirst);
bool campaignStoryFresh(const ModFolderFiles& files, const CampaignStory& s, std::string& error);
bool campaignSetStory(const ModFolderFiles& files, CampaignStory& s, const Bytes& bytes, std::string& error);  // `s` is the new file then
bool campaignStoryBack(const ModFolderFiles& files, const CampaignStory& s, std::string& error);               // the files before the last change: all that it wrote

// A story text file's pages, and a page's new text: the rest of the file stays byte for byte.
std::vector<std::string> storyPages(const Bytes& file);
bool storySetPage(Bytes& file, size_t page, const std::string& text, std::string* why = nullptr);  // false: `why`

}  // namespace stardraft
