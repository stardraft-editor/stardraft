#pragma once

// Effect pictures: a PNG or a GIF shown in the game with the game's own effects (the Assets workspace's Effect pictures).
// A picture is up to 2400 dots. A dot is a sprite with one frame of a stock image, in one of a few looks, or in a
// player's color. In an animation, each dot moves from frame to frame. The art of the dots is read from the game's
// files; StarDraft has only their numbers (src/data/picture_dots.inc).
//
//   decodePictureFrames   the frames of a PNG, GIF, BMP or JPEG file
//   preparePicture        cropped, resized, without its background and with its colors changed
//   convertPicture        the search for the dots (seconds; for a worker thread), or the square pixels
//   drawEffectPicture     the picture as the game shows it, in HD2 or SD art
//   effectPictureCode     the map's code (epScript)

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace stardraft {

class GameData;

// What a picture is made to look good in. The player can switch between HD and SD at any time (F5), and a map cannot
// tell which of them is on.
enum class PictureFor : uint8_t { Both, Hd, Sd };

inline constexpr int kEffectPictureDots = 2400;  // of all pictures of a map: the game has 2500 sprites
inline constexpr int kEffectPictureFrames = 120;
inline constexpr int kEffectPictureMinSize = 32, kEffectPictureMaxSize = 240;  // the longer side (map pixels)
inline constexpr int kEffectPictureColors = 8;

struct EffectPictureSettings {
    int cropX = 0, cropY = 0, cropWidth = 0, cropHeight = 0;  // pixels of the file (width 0: all of it)
    bool pixels = false;                                      // made of square pixels, not of dots of many shapes
    int size = 192;                                           // the longer side in the game, map pixels
    PictureFor look = PictureFor::Both;
    int balance = 50;                                         // Both: 0 only SD counts, 100 only HD
    int brightness = 0, contrast = 0, saturation = 0;         // -100 to 100
    int hue = 0;                                              // -180 to 180 degrees
    bool background = false;                                  // a plain background shows too
    int dots = 1200;                                          // the most dots
    int frames = 36;                                          // the most frames
    int speed = 100;                                          // percent
    bool operator==(const EffectPictureSettings&) const = default;
};
void fixEffectPictureSettings(EffectPictureSettings& s);

struct PictureFrames {
    int width = 0, height = 0;
    std::vector<std::vector<uint8_t>> rgba;
    std::vector<int> ms;  // each frame's time
    int block = 0;        // preparePicture: each pixel of a small file is this large (0: not so)
};
bool decodePictureFrames(const std::string& bytes, PictureFrames& out, std::string& why);
// The frames that the conversion gets: size x size at most. The frames that `settings.frames` leaves out are left out evenly.
// `cycles`: the game frames of each picture frame.
PictureFrames preparePicture(const PictureFrames& source, const EffectPictureSettings& settings, int& cycles);

struct EffectPictureDot {
    uint16_t image = 0;
    uint8_t frame = 0;
    uint8_t look = 0;      // 0 own colors, 6 half see-through, 10 shadow, 16 blue, 17 white, 100 flat red, 101 flat black, 102 flat yellow, 103 flat green (any frame)
    int8_t color = -1;     // an index into EffectPicture::colors (the dot's player color)
    bool mirrored = false;
    uint8_t below = 0;     // not 0: a second pixel in the same sprite, right below, with this draw function (image 953 only)
    bool operator==(const EffectPictureDot&) const = default;
};
struct EffectPictureMove {
    static constexpr int16_t kHidden = -32768;
    uint16_t dot = 0;
    int16_t x = kHidden, y = kHidden;  // from the picture's middle, map pixels
    bool operator==(const EffectPictureMove&) const = default;
};
struct EffectPicture {
    int width = 0, height = 0;
    int cycles = 2;                    // the game frames of each frame
    std::vector<uint32_t> colors;      // the player colors that it needs, 0xRRGGBB
    std::vector<EffectPictureDot> dots;  // the lowest first
    std::vector<std::vector<EffectPictureMove>> frames;  // the moves to each frame; the last list goes back to frame 0 (one frame: none)
    float errorHd = 0, errorSd = 0;    // the mean color difference (0 to 1)
    bool empty() const { return dots.empty() || frames.empty(); }
    size_t moves() const;
    // As the project keeps it (a text file). False: it is not such a file.
    std::string text() const;
    bool parse(const std::string& text, std::string& why);
    bool operator==(const EffectPicture&) const = default;
};

// The art of the dots, read once from the game.
class PictureKit {
public:
    PictureKit();
    ~PictureKit();
    // On a worker: GameData::readFileOffThread. False: the game's files do not have the art.
    bool load(const GameData& data, std::string& error, const std::atomic<bool>* stop = nullptr);  // (`stop`: true ends it early)
    bool loaded() const;
    struct Impl;
    const Impl& impl() const { return *impl_; }

private:
    std::unique_ptr<Impl> impl_;
};

// `given`: player colors that the picture can use (other pictures have them), `freeColors`: how many it can add to them. `progress`: 0 to 1, with the picture so far; false: stop.
using PictureProgress = std::function<bool(float, const EffectPicture&)>;
bool convertPicture(const PictureKit& kit, const PictureFrames& prepared, int cycles, const EffectPictureSettings& settings, const std::vector<uint32_t>& given, int freeColors,
                    const PictureProgress& progress, EffectPicture& out, std::string& why);

// The picture's frame over nothing (straight alpha), `margin` map pixels larger on each side. HD: 2 pixels a map pixel.
void drawEffectPicture(const PictureKit& kit, const EffectPicture& picture, int frame, bool hd, int margin, int& width, int& height, std::vector<uint8_t>& rgba);

// --- Build -------------------------------------------------------------------------------------------------------------

struct EffectPictureUse {
    const EffectPicture* picture = nullptr;
    std::string name;
    std::vector<int> slots;  // for each of the picture's colors: the player who has it (0 to 7)
    bool pixels = false;     // it has the black edge of the square pixels
    std::vector<std::array<int, 2>> places;  // where the map shows it (its middle, map pixels), as far as Build knows
};
// A dot that the map makes at its place and never moves. It takes one of the units' sprites (moreSpritesCode), which no trigger can find again.
struct EffectPictureFixed {
    EffectPictureDot dot;
    int x = 0, y = 0;  // map pixels
};
// The order to make the pictures in: the game draws what was made first over the others. A picture of square pixels has a
// black edge at the right and below, so a picture that is there is made before it.
std::vector<size_t> effectPictureOrder(const std::vector<EffectPictureUse>& pictures);
// Gives colors to players: for each color its player. More colors than players: a color gets the player with the most
// similar one. `used`: the colors that `players` get, in their order.
std::vector<int> effectPictureColorSlots(const std::vector<uint32_t>& colors, const std::vector<int>& players, std::vector<uint32_t>& used);
// generated/sdpictures.eps. `player`: 0 to 7, who owns the units that make the
// dots (triggerEffectPlayer; on some maps the game makes no units for player 12). The one that moves them is given to player 12. `pool`: dots that the map makes
// before the pictures' dots, for the drawings (drawing.h). `fixed`: the drawings' dots that never move (drawFixed), made when
// sd_pcMoreNow ran; `more`: the map has longer lists (moreSpritesCode); `width`, `height`: the map in pixels (a fixed dot outside it is left out); `stay`: the room for
// fixed dots that blocks add in the game (sd_pcStayBegin, sd_pcStayDot, sd_pcStayEnd).
std::string effectPictureCode(const std::vector<EffectPictureUse>& pictures, int player, const std::vector<EffectPictureDot>& pool = {}, const std::vector<EffectPictureFixed>& fixed = {},
                              int width = 8192, int height = 8192, bool more = false, int stay = 0);
// With longer lists, a trigger cannot read the sprite of a unit that is made again (the one that moves the dots, when a trigger removed it). So
// the map keeps up to 40 sprites from before, one for each time: sd_<name>SaveSome(now), sd_<name>SaveDone(how many), sd_<name>Saved. `make`: the call that makes the unit.
// The unit that moves the dots (`name` pc) or the images of the effects (fx): its owner, and whether it is there.
std::string carrierCode(const std::string& name);
std::string savedSpritesCode(const std::string& name, const std::string& make);
// The triggers' code that gives the game longer lists of free sprites and images, as euddraft's unlimiter does, but after the map has made
// the pixels that it moves: a trigger finds a unit's sprite only in the game's own list. sd_moreCycle() runs in each frame; `ready`
// is a condition: the pixels and effects are made. `after`: a statement for the frame after the next. `all`: bullets and orders too.
std::string moreSpritesCode(int fixed, const std::string& ready, const std::string& after, bool all);

}  // namespace stardraft
