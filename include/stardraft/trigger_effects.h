#pragma once

// The epScript of the triggers' effects (a variable of the kind Effect): images of the game, blended in layers and shown
// at a place. It knows nothing of blocks or files, so a test can use it alone.
//
// A picture of an effect (a "piece") is a sprite with no unit. At map start a unit is made with the layer's image, its sprite
// is taken, and the unit dies with a spare one. Nothing updates the sprite again, so its frame and its color stay, no command
// of an animation script runs, and no trigger finds it. One unit, the carrier, has a piece's sprite for the moment of a Move
// Unit, and so moves it. Hidden pieces wait in the map's bottom left corner, behind the minimap.
//
// Two scripts of the game are used, never the image's own: an attack or death script deals damage, makes sprites or deletes
// its image. Both have only the animations Init and Death, so the image must not play others: "Use Full Iscript" is off
// while the piece is made. The .dat values that a piece needs are put back before anything else runs.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace stardraft {

// How a layer is drawn: with a draw function of images.dat, or in one flat color.
enum class EffectLook { Original, Half, Shadow, Blue, White, Yellow, Red, Black };
struct EffectLookInfo {
    EffectLook look;
    const char* key;    // in triggers.json
    const char* label;  // in the editor
    int draw;           // the draw function (-1: the image's own)
    int color;          // a flat color's number: the frames its script runs (-1: no flat color)
    uint32_t rgb;       // a flat color, 0xRRGGBB
};
// In the order of the enum. The flat colors and their numbers are as Remastered 1.23.10 draws them, in HD and in SD
// (docs/dev/in-game-checks.md): colors of the palette that all tilesets have (166, 98, 0). Number 3 is not the
// same in each game, 4 and 5 are black, and from 6 on it is gold in one game and dark green in another.
const std::vector<EffectLookInfo>& effectLooks();
const EffectLookInfo& effectLook(EffectLook look);

// Copies of a layer in a shape round its place.
enum class EffectPattern { None, Ring, Cross, Fan, Spiral, Trail, Area };
struct EffectPatternInfo {
    EffectPattern pattern;
    const char* key;    // in triggers.json
    const char* label;  // in the editor
    int copies, delay;  // what the editor starts with
};
const std::vector<EffectPatternInfo>& effectPatterns();  // in the order of the enum

struct EffectLayer {
    int image = 213;          // images.dat
    int first = 0, last = 0;  // its frames: one, or an animation that goes on again while the layer shows
    int step = 2;             // how many game frames each of them shows
    EffectLook look = EffectLook::Original;
    int x = 0, y = 0;            // from the effect's place, in pixels
    int moveX = 0, moveY = 0;    // how far it moves while it shows
    int start = 0, length = 24;  // when it shows, in game frames
    bool visible = true;
    EffectPattern pattern = EffectPattern::None;
    int copies = 1;            // 2 to kEffectCopies with a pattern (a cross: a multiple of 4)
    int size = 64, angle = 0;  // how far the pattern reaches in pixels, and its direction in degrees (0 up, 90 right)
    int delay = 0;             // game frames from a copy to the next one
    bool operator==(const EffectLayer&) const = default;
};
inline constexpr int kEffectLayers = 8;        // at most: each has a height of its own above the ground
inline constexpr int kEffectCopies = 32;       // of one layer
inline constexpr int kEffectSize = 1024;       // of a pattern, in pixels (an area: from its middle to a side)
inline constexpr int kEffectDelay = 60;        // from a copy to the next one
inline constexpr int kEffectFlatFrames = 17;   // a flat color shows the frames 0 to 16 (the frame is the unit's direction)
inline constexpr int kEffectMaxFrames = 2400;  // an effect's length, about 100 seconds
inline constexpr int kEffectSprites = 2500;  // what the game has for the whole map

// A sound that plays at a time of the effect.
struct EffectSound {
    std::string sound;  // a file of the map or a sound of the game
    int start = 0;      // in game frames
    bool operator==(const EffectSound&) const = default;
};
inline constexpr int kEffectSounds = 8;  // at most

// An effect that shows in a direction (Show an effect in a direction): it is made as it looks upward, and turns round its
// place. There are 32 directions, clockwise from up. A layer's image turns with it when it is one that the game turns (a
// unit: 17 frames from up to down, the others mirrored); any other image only changes its place and its movement.
inline constexpr int kEffectDirections = 32;
void effectTurn(int direction, int& x, int& y);  // a place or a way, exactly as the epScript turns it
struct EffectFrame {
    int frame = 0;
    bool mirrored = false;
};
// How many frames an image has when it turns, else 0 (empty: none turns).
using EffectTurns = std::function<int(int image)>;
EffectFrame effectFrameTurned(int frame, int direction);

// The layer once for each copy of its pattern, each with its own place and start, and no pattern.
std::vector<EffectLayer> effectCopies(const EffectLayer& l);
void fixEffectPattern(EffectLayer& l);  // values out of range become the nearest ones
// Whether a layer's image turns with the effect: all of its frames are in whole turns.
bool effectLayerTurns(const EffectLayer& l, const EffectTurns& turns);
// In game frames, visible layers only. `repeat`: the effect repeats.
int effectLength(const std::vector<EffectLayer>& layers, const std::vector<EffectSound>& sounds = {}, bool repeat = false);
// In an effect that repeats, an area has a cycle of its own, whatever the effect's length is, so rain never stops: how many
// game frames it takes (0: `l` has none).
int effectCycle(const EffectLayer& l, bool repeat);
// The time to give to effectFrameAt and effectPlaceAt for a copy of `l`. `since`: the frames since an effect that repeats was
// shown, over all of its repeats (-1: it does not repeat).
int effectCopyTime(const EffectLayer& l, const EffectLayer& copy, int time, int since);
// The sprites it takes. `turns`: it shows in a direction, so an image that turns needs all of its directions.
int effectPieces(const std::vector<EffectLayer>& layers, const EffectTurns& turns = {});
// The frame at a time of the effect (-1: it does not show) and the place, of a layer or of one copy.
int effectFrameAt(const EffectLayer& l, int time);
void effectPlaceAt(const EffectLayer& l, int time, int& x, int& y);

struct EffectDecl {
    std::string name;     // "bigBlast": the constant v_bigBlast
    std::string comment;  // lines before its constant, each with its end
    bool repeat = false;
    std::vector<EffectLayer> layers;
    std::vector<EffectSound> sounds;
    bool turned = false;  // a trigger shows it in a direction
    bool placed = false;  // it is on the map from map start (ElementPlace)
};
struct EffectCode {
    std::string declarations;  // empty without effects
    std::string cycle;         // in afterTriggerExec
};
// `player`: who the units are made for, 0 to 7 (Create Unit makes no unit for Player 12; the carrier is then given to Player 12).
EffectCode effectCode(const std::vector<EffectDecl>& effects, int player, const EffectTurns& turns = {}, bool more = false);  // (more: moreSpritesCode)

struct EffectTemplate {
    const char* name;
    bool repeat;
    std::vector<EffectLayer> layers;
};
const std::vector<EffectTemplate>& effectTemplates();

}  // namespace stardraft
