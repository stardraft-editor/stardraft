#pragma once
// The wireframes of a mod of StarCraft: Remastered: the pictures of a selected unit in the status panel.
//
// The files: unit\wirefram\<wirefram, grpwire, tranwire>.dds.grp (HD), HD2\..., SD\..., and the classic .grp files. What is in a
// frame, worked out from the game's own files (all of its frames fit):
//   wirefram, HD and HD2: square cells side by side. Cells 0 to 3 are the four parts of the unit (white and grays), 4 the outline
//     outside, 5 the outline inside, 6 the whole drawing; cell 7 is empty but for a few stray pixels.
//   SD, all three: cells 0 to 5 of these, white, a pixel there or not, no pixel in two cells. A cell is 64 x 64 in wirefram, 32 x 32
//     in grpwire, and 32 x 32, 32 x 64 or 64 x 64 in tranwire.
//   grpwire and tranwire, HD and HD2: one picture, cut to what is in it, with one color for each cell: the colors of twire.pcx's palette
//     at the indices of the classic file.
//   The classic files: palette index 208, 211, 209, 210 for the parts, or 216, 217, 218, 219 when they are four shades and not four
//     places; 193 and 192 for the outlines. A pixel has the place that it has in SD's cell.
// Many frames have no outlines in the small pictures and in SD, among them nearly all whose parts are shades.
//
// Each call reads the files again and keeps nothing, so a worker can do it.
#include <array>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "stardraft/anim_file.h"
#include "stardraft/mod_art.h"
#include "stardraft/wireframes.h"

namespace stardraft {

// A wireframe as its cells side by side: what the program shows, exports and imports.
struct WireStrip {
    ArtPicture picture;
    int cellW = 0, cellH = 0;
    bool fine = false;    // a single wireframe in HD or HD2: full shields color its outside outline only, and both outlines of the others
    bool shades = false;  // the parts are four shades of the picture (0: the brightest), not four places
    int cells() const { return cellW > 0 ? picture.width / cellW : 0; }
    bool drawn(int cell) const;  // it has a pixel
    bool outlined() const { return drawn(4) || drawn(5); }
    ArtPicture cell(int i) const;
};

// One picture of a set in one size, as the strip. `sd`: the same frame in SD, which tells the cell and the place in it (nullptr: in the middle).
WireStrip wireStrip(WireKind kind, int scale, const ArtPicture& picture, const WireStrip* sd);
// The strip as the file's picture (grpwire and tranwire in HD and HD2: cut and colored).
ArtPicture wireFilePicture(WireKind kind, int scale, const WireStrip& strip);
// The strip as the status panel shows it: the parts in `part`, the outline in the color of full shields or its own.
ArtPicture wireShown(const WireStrip& strip, const std::array<uint8_t, 3>& part, bool shields, const WireColors& colors);
// An ordinary picture as a strip with `cells` cells: scaled to fit, split into four parts or four shades, with outlines around it.
bool wireFromPicture(const ArtPicture& picture, WireKind kind, int scale, int cellW, int cellH, int cells, bool shades, bool outlines, WireStrip& out, std::string& error);

class ModWires {
public:
    ModWires(const GameData& game, std::filesystem::path folder) : game_(game), folder_(std::move(folder)) {}

    static const char* name(WireKind kind) { return Wireframes::fileName(kind); }
    // `scale` 4 is HD, 2 HD2, 1 SD, 0 the classic .grp.
    std::filesystem::path file(WireKind kind, int scale) const;
    bool there(WireKind kind, int scale) const;  // the mod has this file
    bool read(WireKind kind, int scale, DdsGrp& out, ModArt::From& from, std::string& error) const;
    // One frame. `from`: Mod when the mod's file has another picture than the game's.
    bool frame(WireKind kind, int scale, int frame, WireStrip& out, ModArt::From& from, std::string& error) const;
    // The frames that there are in the size that has the most, and those with a picture of the mod that looks different from the game's.
    bool survey(WireKind kind, int& count, std::set<int>& changed, std::string& error) const;

    // A picture as frame `frame`. With the size of the frame's strip in the largest size that has the frame, it is a strip for that size
    // and the smaller ones; with the size of a smaller one's strip, for that size only; else it is an ordinary picture for all sizes.
    // Cells that did not change stay as they are in each file. One after the last: a new frame, which is made as `like` is.
    // A size whose file has too few frames is left out; `scales` gets the sizes that changed. The classic .grp file changes when the mod has it.
    bool set(WireKind kind, int frame, const ArtPicture& picture, int like, std::vector<int>& scales, std::string& error) const;
    // Frame `from` again as frame `to`, which is the next one: in the files that end there.
    bool copy(WireKind kind, int from, int to, std::vector<int>& scales, std::string& error) const;
    bool reset(WireKind kind, int frame, std::string& error) const;  // the game's again (files with only the game's frames go)

private:
    bool sdStrip(WireKind kind, int frame, const DdsGrp* sd, WireStrip& out) const;
    bool keepOld(WireKind kind, int frame, int scale, const WireStrip& strip, std::string& error) const;
    const GameData& game_;
    std::filesystem::path folder_;
};

// A frame of a classic .grp file with other pixels (palette indices, `width` x `height` from the box's top left corner), or a new one after
// the last. The other frames keep their bytes. False: the file is not one, or the frame does not fit.
bool setGrpFrame(Bytes& file, int frame, int width, int height, const std::vector<uint8_t>& pixels, std::string& error);

}  // namespace stardraft
