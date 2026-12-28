#pragma once
// The graphics of a mod of StarCraft: Remastered: each image's .anim art in HD, HD2 and SD, and the command icons.
// The files: anim\main_NNN.anim, HD2\anim\main_NNN.anim, SD\mainSD.anim (all images), unit\cmdicons\cmdicons.dds.grp (HD2\, SD\).
// Each call reads the files again and keeps nothing, so a worker can do it.
#include <filesystem>
#include <functional>
#include <map>
#include <string>

#include "stardraft/anim_file.h"

namespace stardraft {

class GameData;

class ModArt {
public:
    ModArt(const GameData& game, std::filesystem::path folder) : game_(game), folder_(std::move(folder)) {}

    enum class From { None, Game, Mod, ModOther };  // ModOther: this image shows another one, whose art is the mod's
    // The file with the image's art in the mod: `scale` 4 is HD, 2 HD2, 1 SD (spelled as it is there, else the path a new one gets).
    std::filesystem::path file(int scale, int image) const;
    // The image's art as a file of one image: the mod's, else the game's. False with no error text: there is none.
    bool read(int scale, int image, AnimFile& out, From& from, std::string& error) const;
    // HD or HD2: the image whose art of the mod this one shows (itself, or the one that it refers to); -1: the game's art.
    int shownFrom(int scale, int image) const;
    // Puts new art into the mod, a picture list for each size that changes. The mod's art before it goes to .stardraft\old.
    // HD and HD2 always change together (writeAnimArts): the one that is not in `arts` keeps the mod's pictures when it has as
    // many frames, else it is made from the other one. All files are made before the first one is written.
    bool writeArt(int image, const std::map<int, AnimArt>& arts, std::string& error) const;
    // The game's art again (a new image: none), for HD and HD2 together. An SD file with only the game's art goes.
    bool reset(int scale, int image, std::string& error) const;
    // The mod's art before the last change (the newest one in .stardraft\old) goes back into the mod, and the art that the mod
    // has now takes its place there: again, and it is as before. HD and HD2 go together.
    bool hasOld(int scale, int image) const;
    bool restore(int scale, int image, std::string& error) const;

    // The box of an image from its .grp (`grp`: images.dat's GRP File): an SD image has no box of its own. 0, 0: not known.
    void grpBox(int grp, int& width, int& height, int* frames = nullptr) const;

    // The command icons.
    std::filesystem::path iconFile(int scale) const;
    bool hasIcons() const;  // the mod has a file of them
    bool readIcons(int scale, DdsGrp& out, From& from, std::string& error) const;
    // A picture as icon `icon` in the three sizes, each scaled to the size of that file's icons (one after the last: a new icon).
    // The mod's own HD icon before it goes to .stardraft\old as a PNG.
    bool setIcon(int icon, const ArtPicture& picture, std::string& error) const { return setIcons({{icon, picture}}, error); }
    // Several at once (new ones have the numbers after the last): all of them or none.
    bool setIcons(const std::map<int, ArtPicture>& pictures, std::string& error) const;
    bool resetIcon(int icon, std::string& error) const;  // the game's again (files with only the game's icons go)

private:
    bool keepOldIcons(const std::vector<int>& icons, std::string& error) const;
    bool write(int scale, int image, const AnimFile& one, std::string& error) const;
    bool allOrNone(const std::vector<int>& scales, int image, const std::function<bool()>& work) const;
    bool resetOne(int scale, int image, std::string& error) const;
    bool restoreOne(int scale, int image, std::string& error) const;
    std::filesystem::path oldFile(int scale, int image, int& last) const;
    bool keepOld(int scale, int image, std::string& error) const;
    bool put(int scale, int image, const AnimFile& one, std::string& error) const;
    const GameData& game_;
    std::filesystem::path folder_;
};

}  // namespace stardraft
