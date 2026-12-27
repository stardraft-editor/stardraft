#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;
class UnitTypes;
class UnitSprites;
struct SettingDefaults;
struct Tileset;

// Game files from somewhere other than a CASC storage: a StarCraft 1.16.1 game or a mod (src/mods).
class FileSource {
public:
    virtual ~FileSource() = default;
    virtual bool readFile(const std::string& name, Bytes& out, std::string& error) const = 0;
    virtual bool hasFile(const std::string& name, uint64_t* size) const = 0;
    virtual std::vector<std::string> listFiles() const = 0;
    // More than one thread can read at once: GameData then does not make its reads wait for each other, and a worker's
    // reads come here (else: readFile, one at a time).
    virtual bool threadSafe() const { return false; }
    virtual bool readFileOffThread(const std::string& name, Bytes& out, std::string& error) const { return readFile(name, out, error); }
};

// A game whose unit data is not in the classic .dat files (a mod's .datex) loads it with these: UnitTypes::load and
// UnitSprites::load call them.
struct UnitDataLoader {
    bool (*types)(const GameData& data, UnitTypes& out, std::string& error) = nullptr;
    bool (*sprites)(const GameData& data, UnitSprites& out, std::string& error) = nullptr;
    bool (*settings)(const GameData& data, SettingDefaults& out, std::string& error) = nullptr;  // SettingDefaults::load
    void (*tileset)(Tileset& loaded) = nullptr;  // Tileset::load, after it read the files: what the mod adds
    // The player colors by their number in a map's COLR, when the game has more than StarCraft's (a mod's tunit.pcx rows
    // and their names); nullptr: StarCraft's.
    const std::vector<std::string>& (*colorNames)() = nullptr;
    // A trigger Comment's text with a location's name changed where the game's script in it uses the location (a mod's
    // trigger commands in Comments: Cosmonarchy's CRIG); nullptr: Comments are only text.
    std::string (*renameInComment)(const std::string& text, const std::string& from, const std::string& to) = nullptr;
    // How many of a tileset's tile groups are the game's own (a mod's CV5 has its own after them); nullptr: all of them.
    size_t (*gameTileGroups)(int era) = nullptr;
    // A mod's own art of an image, for GraphicsQuality `quality`: 1 and the name of its .anim file (SD\\mainSD.anim: all
    // images in one file), 0 when it has none: the game's art of `image`, which is another number for a new image of the mod.
    int (*ownArt)(const GameData& data, int& image, int quality, bool carbot, std::string& name) = nullptr;
    // Cosmonarchy BW: its own trigger commands, limits, colors and SD art only. False: a mod of Remastered (stardraft/mod_data.h).
    bool cosmonarchy = false;
};

// Whether `dir` is a StarCraft 1.16.1 folder: StarDat.mpq and BrooDat.mpq in it, no .build.info (Remastered's), and not
// the folder of a mod (Cosmonarchy BW's own files beside the MPQs: mods/cmbw.h opens that one).
bool isClassicInstall(const std::filesystem::path& dir);

// Read-only access to StarCraft: Remastered game files stored in CASC
// (the install folder containing .build.info, e.g. "...\Starcraft Remastered\StarCraft"), or to the files of a
// StarCraft 1.16.1 folder's MPQs (isClassicInstall).
class GameData {
public:
    GameData();
    ~GameData();
    GameData(const GameData&) = delete;
    GameData& operator=(const GameData&) = delete;

    bool open(const std::filesystem::path& installDir, std::string& error);
    // Files from `source` in place of a CASC storage, and the game's own unit data loader (none: the .dat files).
    void open(std::unique_ptr<FileSource> source, const UnitDataLoader* loader = nullptr);
    bool isOpen() const;
    // The files are StarCraft 1.16.1's own (no mod's): SD art only.
    bool isClassic() const;
    // A number that changes at each open (also of another GameData): what a cache of the game's files is for.
    uint64_t generation() const { return generation_; }
    const UnitDataLoader* unitDataLoader() const;
    std::shared_ptr<const FileSource> source() const;  // nullptr: CASC

    // Read a file by its CASC name, e.g. "tileset/badlands.cv5".
    bool readFile(const std::string& name, Bytes& out, std::string& error) const;
    // The same for a worker thread: CASC through a handle of its own (opened at the first read, about 60 ms), so the
    // program's reads do not wait for the worker's. Another source (a mod's files): readFile.
    bool readFileOffThread(const std::string& name, Bytes& out, std::string& error) const;
    // Whether the storage has the file (and its size), without reading it.
    bool hasFile(const std::string& name, uint64_t* size = nullptr) const;

    // All file names in the storage (from its root manifest).
    std::vector<std::string> listFiles() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    uint64_t generation_ = 0;
};

}  // namespace stardraft
