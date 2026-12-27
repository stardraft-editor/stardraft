#pragma once
// The mouse cursors, the resource icons and the player colors of a mod of StarCraft: Remastered.
//
// The files that the game reads:
//   cursor\<name>.dds.grp and game\icons.dds.grp in three sizes: at this path (HD), in HD2\ and in SD\. The cursors are 32-bit pictures
//     (BC1 in SD), the icons BC1. The game does not read the classic cursor\*.grp and game\icons.grp.
//   game\tunit.pcx: for each player color the eight shades of its units, and game\tminimap.pcx: its color on the minimap (a mod can have more
//     than one row). Both have numbers of palette colors and not the colors, and only some numbers are the same color in all tilesets.
//
// A change gives the files to write: a name and its bytes, no bytes when the mod's file goes and the game's shows again. A file of the mod
// at the plain path hides the game's other sizes, so a change of a picture makes all three.
#include <array>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/anim_file.h"
#include "stardraft/game_data.h"

namespace stardraft {

using ModFileChanges = std::vector<std::pair<std::string, Bytes>>;

struct InterfacePicture {
    const char* name;
    const char* file;  // "cursor\arrow", "game\icons"
    int frame;         // its one frame in the file; -1: all the frames are its (a cursor)
};
const std::vector<InterfacePicture>& interfacePictures();  // the cursors, then the icons
int interfaceCursors();                                    // how many of them are cursors

class ModInterface {
public:
    ModInterface(const GameData& game, std::filesystem::path folder) : game_(game), folder_(std::move(folder)) {}

    // `scale` 4 is HD, 2 HD2, 1 SD.
    static std::string fileName(const std::string& file, int scale);
    // The file as the game shows it: the mod's; a size that the mod does not have: the game's, with the mod's pictures of another size,
    // and as many of them.
    bool read(const std::string& file, int scale, DdsGrp& out, std::string& error) const;
    ArtPicture picture(const DdsGrp& file, int frame) const;
    // The frames with a picture of the mod.
    bool changed(const std::string& file, std::set<int>& frames, std::string& error) const;

    // The picture goes into these frames (none given: all of them, in each size), as large as it fits: a frame keeps its size.
    bool set(const std::string& file, const std::vector<int>& frames, const ArtPicture& picture, ModFileChanges& out, std::string& error) const;
    // The game's frames again (none given: the whole file). A frame that the game does not have goes.
    bool reset(const std::string& file, const std::vector<int>& frames, ModFileChanges& out, std::string& error) const;

private:
    bool gameFile(const std::string& file, int scale, DdsGrp& out, std::string& error) const;
    bool finish(const std::string& file, const std::array<DdsGrp, 3>& now, ModFileChanges& out, std::string& error) const;
    const GameData& game_;
    std::filesystem::path folder_;
};

// A picture in the middle of a frame, or at its top left corner, as large as it fits.
ArtPicture fittedPicture(const ArtPicture& picture, int width, int height, bool corner);

// The palette numbers of a .pcx file with 256 colors, and the same file with others (its size and its palette stay).
bool readPcxNumbers(const Bytes& file, std::vector<uint8_t>& numbers, int& width, int& height);
bool writePcxNumbers(Bytes& file, const std::vector<uint8_t>& numbers);

class PlayerColors {
public:
    static constexpr const char* kUnits = "game\\tunit.pcx";
    static constexpr const char* kMinimap = "game\\tminimap.pcx";
    static constexpr int kShades = 8;

    bool load(const GameData& game, const std::filesystem::path& folder, std::string& error);
    int count() const { return int(units_.size()) / kShades; }
    int gameCount() const { return int(gameUnits_.size()) / kShades; }
    // Color `color`, as palette numbers: the first shade of its units, and the minimap's (-1: the file ends before it).
    int unit(int color, int shade = 0) const;
    int minimap(int color) const;
    bool unitChanged(int color) const;
    bool minimapChanged(int color) const;
    bool changed(int color) const { return unitChanged(color) || minimapChanged(color); }
    uint32_t rgb(int number) const;  // 0x00RRGGBB

    // The palette numbers that are the same color in all tilesets.
    static const std::vector<uint8_t>& choices();
    // The color's units in palette color `number` and darker shades of it, or its minimap color.
    bool setUnit(int color, int number, ModFileChanges& out, std::string& error) const;
    bool setMinimap(int color, int number, ModFileChanges& out, std::string& error) const;
    bool reset(const std::vector<int>& colors, ModFileChanges& out, std::string& error) const;
    std::array<uint8_t, kShades> shades(int number) const;

private:
    bool put(bool units, std::vector<uint8_t> numbers, ModFileChanges& out, std::string& error) const;
    Bytes unitFile_, minimapFile_, gameUnitFile_, gameMinimapFile_;
    std::vector<uint8_t> units_, minimap_, gameUnits_, gameMinimap_;
    int minimapWidth_ = 0, minimapRows_ = 0, gameMinimapWidth_ = 0;
    std::array<uint8_t, 768> palette_{};
};

}  // namespace stardraft
