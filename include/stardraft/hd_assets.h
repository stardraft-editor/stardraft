#pragma once

// StarCraft: Remastered HD assets, decoded to GPU-ready (still compressed) data. GPU-free.

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;
class UnitSprites;
struct Sprite;

enum class GraphicsQuality { SD, HD2, HD };
const char* qualityName(GraphicsQuality q);

// One mip level of a block-compressed DDS texture.
struct DdsTexture {
    enum Format { BC1, BC3 } format = BC1;
    int width = 0, height = 0;
    Bytes data;  // top mip level only

    bool parse(std::span<const uint8_t> dds);
    bool parseMask(std::span<const uint8_t> bytes, int width, int height);  // an SD file's team color mask
    size_t blockBytes() const { return format == BC1 ? 8 : 16; }
};

// One images.dat image from an HD/HD2 .anim file.
struct AnimImage {
    struct Frame {
        uint16_t x = 0, y = 0;    // in the texture (full-HD pixels; multiply by texScale)
        int16_t xOff = 0, yOff = 0;  // inside the frame box (full-HD pixels)
        uint16_t width = 0, height = 0;  // full-HD pixels
    };
    int boxWidth = 0, boxHeight = 0;  // frame box, full-HD pixels; the image origin is its center
    bool boxGuessed = false;          // the file declares none: the box is the frames' extent
    float texScale = 1;               // texture pixels per full-HD pixel (1 for HD, 0.5 for HD2)
    DdsTexture diffuse, teamColor;    // teamColor may be empty
    std::vector<Frame> frames;
};

// Load images.dat image `image` ("anim\main_NNN.anim", or "HD2\anim\..." for HD2).
// `carbot`: the Cartooned (Carbot) skin, anim\Carbot\ and Carbot\TileSet\; images it does not
// cover fall back to the normal art.
// A mod's own art first (UnitDataLoader::ownArt), also in SD, where it alone has a file (the game's SD art is its .grp files).
// `offThread`: a worker reads (GameData::readFileOffThread).
bool loadAnimImage(const GameData& data, int image, GraphicsQuality quality, AnimImage& out, std::string& error, bool carbot = false,
                   bool offThread = false);
// The image that the game shows for an image without art of its own (SD\\mainSD.anim); -1: it has its own.
int shownImage(const GameData& data, int image);
// One image of an .anim file's bytes: its only one, or image `image` of a file with many (SD\\mainSD.anim). `name`: for errors.
bool readAnimImage(std::span<const uint8_t> file, const std::string& name, int image, AnimImage& out, std::string& error);

// HD megatile graphics ("TileSet\<name>.dds.vr4" or "HD2\..."): one texture per megatile, indexed like
// the SD megatiles (VX4EX).
struct HdTiles {
    int tileSize = 0;  // 128 (HD) or 64 (HD2)
    DdsTexture::Format format = DdsTexture::BC1;
    std::vector<Bytes> tiles;  // compressed blocks of each megatile
};
// `offThread`: a worker reads them (GameData::readFileOffThread).
bool loadHdTiles(const GameData& data, uint16_t era, GraphicsQuality quality, HdTiles& out, std::string& error, bool carbot = false,
                 bool offThread = false);
// The same, read once for all who use them (the renderer's atlas, the palette, the Tiles grid, the pictures): they
// stay while one holds them, and the last ones read stay for the next (a map of the same tileset). nullptr: not there.
// `busy` (not nullptr): no wait while another thread reads them (the renderer's worker); *busy is true, and nullptr back.
std::shared_ptr<const HdTiles> sharedHdTiles(const GameData& data, uint16_t era, GraphicsQuality quality, bool carbot = false,
                                             std::string* error = nullptr, bool* busy = nullptr, bool offThread = false);
// The last ones read go (no map is open): only the holders keep theirs.
void releaseSharedHdTiles();

// What moves water and lava in HD art: the game bends its picture of the terrain (docs/dev/notes/moving-water.md).
struct TerrainEffect {
    enum Kind { None, Water, Heat } kind = None;
    // "TileSet\<name>.tmsk": the mask of each megatile with a liquid (an index into `masks`; kNoMask: none).
    static constexpr uint16_t kNoMask = 0xFFFF;
    std::vector<uint16_t> maskOf;
    int maskSize = 0;           // texels a side: 128 (HD) or 64 (HD2)
    std::vector<Bytes> masks;   // BC1 blocks ("<name>_mask.dds.grp"), white where the liquid is
    // Water: the ripples' normal maps, BC1 ("effect\water_normal_2.dds.grp", the large ones, and "..._1").
    struct Ripples {
        int size = 0;  // texels a side
        std::vector<Bytes> frames;
    } large, fine;
    // Heat: "effect\noise.DDS", RGBA.
    int noiseSize = 0;
    Bytes noise;
    bool has(size_t megatile) const { return megatile < maskOf.size() && maskOf[megatile] != kNoMask; }
};
// False (kind None): the tileset has none (Space Platform, Installation), or a file is missing.
bool loadTerrainEffect(const GameData& data, uint16_t era, GraphicsQuality quality, TerrainEffect& out, std::string& error,
                       bool carbot = false, bool offThread = false);

// The HD or HD2 art of a GRP that no images.dat entry names (UnitSprites::extraImage: "tileset\<name>.grp", the creep
// edges): "<path>.dds.grp" (or "HD2\..."; with `carbot`, the Carbot skin's first), one DDS a frame, its frames put into
// one texture as an AnimImage. The file gives no frame offsets: each frame sits where the SD frame of `sd` (the same
// GRP) sits, kept inside the box.
struct Grp;
bool loadHdGrp(const GameData& data, const std::string& sdPath, const Grp& sd, GraphicsQuality quality, AnimImage& out,
               std::string& error, bool carbot = false, bool offThread = false);

// The stars behind space (Space Platform), as the game has them: "parallax\star.spk" (SD\, HD2\, the HD's own, and
// Carbot\) with its pictures in "star.dds.grp". The .spk: u32 layers, u32 the records' start, then each layer's u32
// star count and u16 tile width and height (the layer repeats: 648 x 488 map pixels); then the stars, 12 bytes each:
// u16 x, y in the tile, then the star's picture: x, y, width, height in that layer's frame of the .dds.grp. Pixels of
// the files: pxPerMap a map pixel (SD 1, HD2 2, HD 4).
struct StarField {
    struct Star {
        uint16_t x = 0, y = 0;  // in the tile (the file's pixels)
        uint16_t frame = 0;     // the picture: an index into the layer's rects
    };
    struct Layer {
        int tileW = 0, tileH = 0;  // the file's pixels
        std::vector<Star> stars;
        std::vector<std::array<uint16_t, 4>> rects;  // each picture's x, y, width, height in the layer's frame (once each)
    };
    std::vector<Layer> layers;  // as the file has them
    int pxPerMap = 1;
    std::string base;  // the files' path without ".spk" / ".dds.grp" (the art that was found)
};
bool readStarField(const GameData& data, GraphicsQuality quality, bool carbot, StarField& out, std::string& error, bool offThread = false);
// Layer `layer`'s pictures as an image (each star picture a frame, its origin the frame's middle), for the renderer.
bool loadStarImage(const GameData& data, int layer, GraphicsQuality quality, bool carbot, AnimImage& out, std::string& error,
                   bool offThread = false);

// Previews drawn without the GPU (src/hd_preview.cpp).
// Decodes the region (x0, y0, w, h) of a block-compressed texture to RGBA (straight alpha).
void decodeDds(const DdsTexture& tex, int x0, int y0, int w, int h, std::vector<uint8_t>& rgba);
// A map's terrain from the HD tiles, box-filtered by `downscale` (1, 2, 4 ...: hd.tileSize / downscale pixels a tile),
// as the editor shows it. Tiles that do not resolve are magenta.
struct Image;
struct Tileset;
struct TerrainLayer;
Image renderHdTerrain(const Tileset& ts, const HdTiles& hd, const TerrainLayer& terrain, int downscale);
// The HD2 command-card icons of units 0..227 (HD2\unit\cmdicons\cmdicons.dds.grp, or the Carbot
// skin's), decoded; units without an icon (the game's placeholder) get an empty Sprite.
bool loadHdCommandIcons(const GameData& data, bool carbot, std::vector<Sprite>& icons, std::string& error, bool offThread = false);
// A unit in HD2 (or Carbot) art: its image and subunit in their default frames, centered on the
// largest frame box, team color applied as the renderer does. Texture pixels.
bool hdUnitPicture(const GameData& data, const UnitSprites& sprites, uint16_t unitType, uint32_t teamRgb, bool carbot, Sprite& out,
                   std::string& error);
// The same in two parts, for a worker: what the unit's sprites say (its images, their default frames, the turret's place:
// on the thread that owns `sprites`), then the picture from the game data only (offThread: through its handle for workers,
// GameData::readFileOffThread).
struct HdUnitPictureJob {
    struct Part {
        int image = -1, frame = 0;
        bool flip = false;
    };
    std::vector<Part> parts;  // the unit's image, then its subunit's
    int turretX = 0, turretY = 0;  // the subunit's place: the base's special-overlay offset for the base's frame (map pixels)
    int turret0X = 0, turret0Y = 0;  // the same for the base's frame 0 (the HD art has fewer frames: the base draws frame 0)
};
HdUnitPictureJob hdUnitPictureJob(const UnitSprites& sprites, uint16_t unitType);
bool hdUnitPictureFrom(const GameData& data, const HdUnitPictureJob& job, uint32_t teamRgb, bool carbot, Sprite& out, std::string& error,
                       bool offThread = false);

}  // namespace stardraft
