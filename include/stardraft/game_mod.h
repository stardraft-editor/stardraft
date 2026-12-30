#pragma once

// A StarCraft: Remastered mod: a folder of files at the paths that the game asks for, as the Samase mod loader takes it
// ("samase.exe <folder>"). A file in the folder takes the place of the game's file with that path.
//
//   <mod>/
//     arr/units.dat      the .dat files that the mod changes, in the game's own format or Samase's extended one
//     rez/, scripts/, anim/, SD/, HD2/, ...   other files of the game that the mod changes
//     firegraft/*.fgp    buttons and requirements
//     samase/plugins     the list of the plugins, with their files beside it
//
//     .stardraft/        StarDraft's own: the AI scripts as blocks, the list of the maps, its name (not in an exported mod)
//
// The folder is the mod: StarDraft changes only the files that the user edits.

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

struct LanguageList;
struct DatSchema;
class DatTable;
class Firegraft;
class ButtonSets;
class GameData;
class StatTxt;
class ModFolderFiles;

class GameMod {
public:
    // A new mod in `folder`, which must be empty or not there yet: it gets an empty arr folder.
    static bool create(const std::filesystem::path& folder, GameMod& out, std::string& error);
    // Whether a folder looks like a mod: it has one of the folders that a mod's files go in, and no EUD project.
    static bool isMod(const std::filesystem::path& folder);
    bool open(const std::filesystem::path& folder, std::string& error);

    const std::filesystem::path& folder() const { return folder_; }
    // The mod's name (.stardraft/mod.json), else the folder's. Build program gives it to the program. An empty one: the folder's again.
    const std::string& name() const { return name_; }
    static std::string nameOf(const std::filesystem::path& folder);
    bool setName(const std::string& name, std::string& error);
    // What is wrong with a name (empty: nothing): it is a file's name too, the program's.
    static std::string nameProblem(const std::string& name);
    // arr/<name>.dat: the mod's file as it is written there (in any case of letters), else the path a new one gets.
    std::filesystem::path datFile(const std::string& dat) const;

    // Whether the mod has the file (a folder and a name in lower case; the mod's in any case of letters).
    bool has(const std::string& folder, const std::string& name) const;

    // Samase takes extended .dat files only as a whole set (tried with version 0.10.28): with an extended weapons.dat it stops when
    // one of the others is missing or classic, and with a classic one it does not read the others as extended.
    static const std::vector<std::string>& extendedSet();
    // When the mod has an extended file: the files of the set that are missing or not extended. Empty: the set is whole, or the
    // mod has no extended file (`any` says which).
    std::vector<std::string> extendedGaps(bool* any = nullptr) const;
    std::vector<std::string> startGaps() const;  // the ones that keep the mod from starting

    // The whole set from the mod's classic files and the game's: a mod must have it to take new entries. `tables`: the mod's,
    // loaded with loadTable; each is extended and saved. False: `error` says why, and the files and the tables are as before.
    // The requirements and buttons of a .fgp file go into the new files, when it counts (firegraftCounts). The .fgp file stays.
    bool extend(const std::vector<DatTable*>& tables, std::string& error);

    enum class DatKind {
        Classic,   // the game's own format: every array at its place, the size of the game's file
        Extended,  // Samase's extended format ("Dat+"): more entries and fields (DatTable::setExtended)
        Unknown    // neither
    };
    static DatKind datKind(const Bytes& file, const DatSchema& schema);

    // The mod's values into a table that has the game's (DatTable::load). No file: the game's values. False: the file is
    // in neither format or cannot be read, and saveTable refuses until a load succeeds.
    bool loadTable(DatTable& table, std::string& error);
    // Writes the table's file when its bytes differ from the file's. A table with the game's values gets no new file, and
    // a file that the mod did not have before goes again; a file that the mod had stays. False when the file changed on
    // the disk since it was read (another program saved it): nothing is written over it.
    bool saveTable(const DatTable& table, std::string& error);
    // The same for the button sets (arr/buttons.dat, Samase's extended format only). No file: Samase's default sets.
    bool loadButtons(ButtonSets& sets, std::string& error);
    // The mod's game text (stardraft/mod_languages.h): rez\stat_txt.json, or the English one in locales when the mod has that one only
    // (no file: the game's texts, and the first change makes it); with a `language` ("koKR"), what its players see and the file of that language.
    // `all`: the text for all languages then. saveTexts writes what loadTexts read; `data`: the game's own texts of the languages.
    std::filesystem::path textFile() const;
    bool loadTexts(StatTxt& texts, const GameData& data, std::string& error, const std::string& language = {}, StatTxt* all = nullptr);
    bool saveTexts(const StatTxt& texts, std::string& error, const GameData* data = nullptr);
    // Whether a stat_txt.xml has the texts for the players of `language`: loadTexts does not read it. And each stat_txt.xml of the mod as a
    // stat_txt.json in its place (StatTxt::fromXml), all or none. The .xml, and a .json that was beside it, go to .stardraft\old\files.
    bool textsInXml(const std::string& language) const;
    static bool textsFromXml(const GameData& data, const ModFolderFiles& files, std::string& error);
    bool saveButtons(const ButtonSets& sets, std::string& error);
    // The mod's .fgp file, which has its requirements and buttons in Firegraft's format (relative to the folder; empty: none).
    std::filesystem::path firegraftFile() const;
    // Whether its requirements and buttons count: extended .dat files have their own, which go first.
    bool firegraftCounts() const;
    bool loadFiregraft(Firegraft& out, std::string& error) const;

    // The maps of the mod: the ones in its folder, and the ones in .stardraft/maps.json, which can be anywhere (their paths are
    // from the mod's folder when they are on its drive, so that the list works for each person who has the same folders).
    struct Map {
        std::filesystem::path path;  // absolute
        bool inFolder = false;       // in the mod's folder (removeMap does not take it out)
        bool there = true;           // the file exists
    };
    std::vector<Map> maps() const;  // by name
    bool addMap(const std::filesystem::path& map, std::string& error) const;  // (one that is there already: nothing changes)
    bool removeMap(const std::filesystem::path& map, std::string& error) const;  // off the list; the file stays

    struct ExportReport {
        int files = 0;
        std::vector<std::string> notes;  // what the game or the loader cannot use (a .dat of a wrong size)
    };
    // A copy of the mod for others, byte for byte, in `to`: an empty folder, or one that is not there yet, outside the mod.
    // Without files and folders whose name starts with a dot (.git) and links. A copy that fails leaves the files that it
    // made: `error` names the file.
    bool exportTo(const std::filesystem::path& to, ExportReport& report, std::string& error) const;

    // Whether the loader takes the mod's files (extendedGaps).
    bool canStart(std::string& why) const;
    // The mod as one program, through the loader (stardraft/mod_loader.h): from a copy as exportTo makes it, in a new
    // temporary folder that goes again, so that .git and other dot files are not in it.
    bool pack(const std::filesystem::path& loader, const std::filesystem::path& program, std::string& error,
              const std::function<void(const std::string&)>& onLine = {}) const;

private:
    struct Seen {
        std::optional<Bytes> bytes;  // the file as last read or written (none: no file)
        bool own = false;            // the mod had the file before StarDraft wrote it
        bool loaded = false;
    };
    std::filesystem::path folder_;
    std::string name_;
    std::map<std::string, Seen> seen_;
    std::shared_ptr<LanguageList> texts_;  // the game text as last read or written (none: it did not load)
    bool textsOwn_ = false;                // the mod had the file before StarDraft wrote it
};

}  // namespace stardraft
