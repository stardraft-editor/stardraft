#pragma once
// Every file of the game with a mod's on top (the Files page of a mod: docs/spec/game-mods.md): which of them the mod has, one
// file out of the game or the mod, another one in its place, and what each kind of file shows.
// A file's name is the game's: "unit\terran\marine.grp", with any case of letters. Each call reads the disk again and
// keeps nothing, so a worker can do it.

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/anim_file.h"
#include "stardraft/sprite_sheet.h"
#include "stardraft/chk.h"

namespace stardraft {

class GameData;

// A file of the mod before and after a change that Undo takes back (no bytes: the mod does not have the file).
struct ModFileChange {
    std::string name;
    Bytes was, now;
};
// What write, reset, change and restore of a mod's folder do on this thread while a Scope lives: the files, as they were before the first change.
class ModFileRecord {
public:
    explicit ModFileRecord(std::filesystem::path folder) : folder_(std::move(folder)) {}
    class Scope {
    public:
        explicit Scope(ModFileRecord& r);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        ModFileRecord* before_;
    };
    std::vector<ModFileChange> changes() const;  // of the files that are not as they were
    // (mod_files.cpp: before a change. False: the file cannot be read, so the change must not happen.)
    static bool touch(const std::filesystem::path& folder, const std::string& name, const std::filesystem::path& file, std::string& error);

private:
    std::filesystem::path folder_;
    std::map<std::string, ModFileChange> files_;  // by the name in lower case
};

class ModFolderFiles {
public:
    ModFolderFiles(const GameData& game, std::filesystem::path folder) : game_(game), folder_(std::move(folder)) {}

    struct Entry {
        std::string name;
        bool mod = false, game = false;  // who has the file
    };
    const std::filesystem::path& folder() const { return folder_; }
    // All files, by name (without the case of letters). The game's list takes a moment: `gameNames` is GameData::listFiles.
    std::vector<Entry> list(const std::vector<std::string>& gameNames) const;

    // The file in the mod's folder, spelled as it is there, else the path that a new one gets. Empty: not a name of a file in the folder.
    std::filesystem::path file(const std::string& name) const;
    bool has(const std::string& name) const;
    bool read(const std::string& name, Bytes& out, bool& mod, std::string& error) const;
    // The strings of a .tbl file (none: no such file).
    std::vector<std::string> strings(const std::string& name) const;
    // Into the mod. The mod's file before it goes to .stardraft\old\files (keepOld).
    bool write(const std::string& name, const Bytes& bytes, std::string& error, bool keepOld = true) const;
    // The file leaves the mod (it goes to .stardraft\old\files): the game's shows again, if it has one.
    bool reset(const std::string& name, std::string& error, bool keepOld = true) const;
    // Several files in one step: all of them, or none (no bytes: the file leaves the mod).
    bool change(const std::vector<std::pair<std::string, Bytes>>& files, std::string& error) const;
    // The files of `step` as they were before it, or (`redo`) after it: all of them, or none. A file that is another one by now: refused.
    bool undo(const std::vector<ModFileChange>& step, bool redo, std::string& error) const;
    // The file that the mod had before the last change, and back again with the next call.
    bool hasOld(const std::string& name) const;
    bool restore(const std::string& name, std::string& error) const;

    const GameData& game() const { return game_; }

    // The same files, but a rez\stat_txt.xml of the mod is there as the stat_txt.json beside it, which the loader does not take then: it reads as
    // one, and what is written goes into the .xml. So only the .xml's own bytes know which form it is.
    ModFolderFiles withXmlTexts() const {
        ModFolderFiles f = *this;
        return f.xmlTexts_ = true, f;
    }
    std::string place(const std::string& name) const;  // the .xml for such a stat_txt.json; else `name`

private:
    bool gameTexts(const std::string& name, Bytes& out, std::string& error) const;  // the game's stat_txt.json for the mod's `name`
    bool xmlTexts_ = false;
    std::filesystem::path oldFile(const std::string& name, int& last, std::vector<int>* all = nullptr) const;
    void thinOld(const std::string& name) const;
    const GameData& game_;
    std::filesystem::path folder_;
};

// What StarDraft can show of a file, by its name.
enum class GameFileKind { Other, Picture, Text, Strings, Sound, Overlay, Video };
GameFileKind gameFileKind(const std::string& name);

// A picture file (.png .jpg .dds .pcx .grp .dds.grp .anim .wpe): `image` and `frame` of those that it has. A .grp has no colors of
// its own: `game` gives them (player 1's, on the Jungle tileset). Off the UI thread it is safe too.
struct GameFilePicture {
    ArtPicture picture;
    int images = 1, frames = 1;
};
bool gameFilePicture(const GameData& game, const std::string& name, const Bytes& bytes, int image, int frame, GameFilePicture& out, std::string& error);
// All frames of a .grp, .dds.grp or .anim file as a sprite sheet (sprite_sheet.h). False: another kind of file, or one frame only.
bool gameFileSheet(const GameData& game, const std::string& name, const Bytes& bytes, int image, ArtPicture& sheet, SheetGrid& grid, std::string& error);
// A .grp or .dds.grp file `was` with the pictures of such a sheet, which has its size. A frame that did not change keeps its pixels.
bool sheetAsFile(const GameData& game, const std::string& name, const Bytes& was, const ArtPicture& sheet, Bytes& out, std::string& error);
// The colors for a new .grp file of a unit: those that are the same in all tilesets, and the white player's.
bool unitGrpColors(const GameData& game, GrpColors& out, std::string& error);
// A text file, a .tbl (a line for each string, with its number) or a .lo? (a line for each frame), as UTF-8 with \n.
// Another kind: its bytes as numbers, the first 4 KB.
std::string gameFileText(const std::string& name, const Bytes& bytes);
// True when the bytes can be the file `name`: a .tbl or the iscript.bin is read in full. (Any other name: true.)
bool gameFileReads(const std::string& name, const Bytes& bytes, std::string& error);
// `picture` as a file of the kind of `was`, a .dds or .png file with that name. False: another kind.
bool pictureAsFile(const std::string& name, const Bytes& was, const ArtPicture& picture, Bytes& out);

// An overlay file (.loa .lob .lod .lof .log .loo .los .lou .lol): where images.dat puts attack flashes, fires, smoke, engine trails and
// the like on an image. For each frame of the image the same number of points, from the image's middle.
struct OverlayFile {
    int points = 0;  // in each frame
    std::vector<std::vector<std::pair<int8_t, int8_t>>> frames;
    bool read(const Bytes& b, std::string& error);
    Bytes write() const;
    bool operator==(const OverlayFile&) const = default;
};

}  // namespace stardraft
