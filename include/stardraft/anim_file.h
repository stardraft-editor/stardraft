#pragma once
// The graphics files of StarCraft: Remastered, read and written: .anim (anim\main_NNN.anim, HD2\anim\..., SD\mainSD.anim)
// and .dds.grp (the command icons). hd_assets.h reads them for the renderer; this is what an editor of them needs.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

struct Grp;

// An RGBA picture (straight alpha).
struct ArtPicture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    bool empty() const { return width <= 0 || height <= 0; }
    bool operator==(const ArtPicture&) const = default;
    uint8_t* at(int x, int y) { return &rgba[(size_t(y) * size_t(width) + size_t(x)) * 4]; }
    const uint8_t* at(int x, int y) const { return &rgba[(size_t(y) * size_t(width) + size_t(x)) * 4]; }
    static ArtPicture blank(int w, int h) { return {w, h, std::vector<uint8_t>(size_t(w) * size_t(h) * 4)}; }
};

// A .anim file: one image (HD, HD2), or all of them (SD). A file that is read and written with no change has the same bytes.
struct AnimFile {
    struct Frame {  // full-HD pixels in HD and HD2 files (HD2's pictures have half of them), map pixels in SD
        uint16_t x = 0, y = 0;       // in the texture
        int16_t xOff = 0, yOff = 0;  // in the image's box
        uint16_t width = 0, height = 0;
        uint32_t unknown = 0;
    };
    struct Layer {
        uint16_t width = 0, height = 0;  // the texture's
        Bytes file;                      // a DDS, or "BMP " and one byte a pixel (empty: the image does not have this layer)
    };
    struct Image {
        int ref = -1;  // it shows another image
        uint16_t boxWidth = 0, boxHeight = 0;
        std::vector<Layer> layers;
        std::vector<Frame> frames;
    };
    int scale = 4;  // 4: HD, 2: HD2, 1: SD
    uint8_t type = 2;
    uint16_t unknown = 0;
    std::vector<std::string> layerNames;
    std::vector<Image> images;

    bool read(std::span<const uint8_t> file, std::string& error);
    Bytes write() const;
    int layer(const std::string& name) const;  // -1: none
    const Image* shown(int image) const;       // the image, or the one it shows (nullptr: none)
    // A file with no image yet, with the layers that the game's files of this scale have.
    static AnimFile blank(int scale);
};

// An image's art as pictures, one canvas for all: its middle is the image's place on the map. In the file's own pixels.
// The layers have their names as files: diffuse, bright, teamcolor, emissive, normal (as a normal map), specular, ao, depth.
struct AnimArt {
    int scale = 4;
    int width = 0, height = 0;        // the canvas
    int boxWidth = 0, boxHeight = 0;  // the image's box, in the middle of the canvas
    bool declared = true;             // the file has the box (an SD image leaves it to its .grp)
    int frames = 0;
    struct Frame {
        int x = 0, y = 0;  // the picture's place on the canvas
        ArtPicture picture;
    };
    std::map<std::string, std::vector<Frame>> layers;  // a layer's frames
    ArtPicture whole(const std::string& layer, int frame) const;  // on the canvas
    void grow(int w, int h);                                      // a canvas of at least this size, with the same middle
};
const std::vector<std::string>& animArtLayers();

// `boxWidth`, `boxHeight`: the box of an SD image that has none (its .grp's; 0: around its frames).
bool readAnimArt(const AnimFile& file, int image, int boxWidth, int boxHeight, AnimArt& out, std::string& error);
// One frame of one layer (a preview): the canvas as in readAnimArt.
bool readAnimPicture(const AnimFile& file, int image, int boxWidth, int boxHeight, const std::string& layer, int frame, ArtPicture& out);
// Makes image `image` of `file` from the pictures (`file.scale` is `art.scale`). Frames with the same pictures have one place.
bool writeAnimArt(AnimFile& file, int image, const AnimArt& art, std::string& error);
// The same for the art of one image in several sizes: their files get one list of frames, and textures with the same places.
// The game needs that of HD and HD2: it can use the frames of one file with the texture of the other.
struct AnimPart {
    AnimFile* file;
    const AnimArt* art;
};
bool writeAnimArts(const std::vector<AnimPart>& parts, int image, std::string& error);
// The art for a file of another scale (HD to HD2 or SD).
AnimArt scaledArt(const AnimArt& art, int scale);
// A classic .grp file as art of this scale. Its player colors (8 to 15) are the team color layer too. `palette`: 256 x RGBA.
AnimArt grpArt(const Grp& grp, std::span<const uint8_t> palette, int scale);

// A picture becomes frame `frame` of a layer (one after the last makes the image longer). A picture of another size keeps its middle.
void setArtPicture(AnimArt& art, const std::string& layer, int frame, const ArtPicture& picture);

// Art as PNG files in a folder: "<layer>_<frame>.png" (the files that Animosity makes have a text before it).
bool exportArt(const AnimArt& art, const std::filesystem::path& folder, int& files, std::string& error);
// The pictures in the folder go into `art`: the other pictures stay. A picture of another size keeps its middle. `files`: how many it took.
bool importArt(const std::filesystem::path& folder, AnimArt& art, int& files, std::string& error);

// A .dds.grp file: pictures of any size, one DDS each.
struct DdsGrp {
    struct Frame {
        uint32_t unknown = 0;
        uint16_t width = 0, height = 0;
        Bytes dds;
    };
    Bytes header;  // its first 8 bytes
    std::vector<Frame> frames;
    bool read(std::span<const uint8_t> file, std::string& error);
    Bytes write() const;
    ArtPicture picture(int frame) const;
    void set(int frame, const ArtPicture& picture);  // (frame == frames.size(): a new one)
};

// A picture as a DDS file. BC1 with `cutout`: a pixel is there or not. `data`: the alpha is a value, not how much of the pixel is there.
Bytes encodeDds(const ArtPicture& p, bool bc3, bool cutout, bool data);
ArtPicture resizedPicture(const ArtPicture& p, int width, int height, bool data = false);

}  // namespace stardraft
