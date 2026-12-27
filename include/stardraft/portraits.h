#pragma once
// Unit portraits: StarCraft: Remastered keeps them as WebM videos (VP9 for the SD and HD2 art, VP8 for the
// Carbot skin), 10 frames a second. Decoded to RGBA frames here. GPU-free.
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "stardraft/hd_assets.h"

namespace stardraft {

class GameData;

struct PortraitVideo {
    int width = 0, height = 0;
    double fps = 10;
    double fileFps = 0;   // what the file's own times say (0: they say nothing)
    bool whole = true;    // false: only the start of the file, up to `most` bytes of pictures
    std::vector<std::vector<uint8_t>> frames;  // RGBA, width x height each
    uint64_t serial = 0;  // a number no other decoded video has (a cache of its pictures keys on it, not on addresses)
};

// Decodes a WebM file's video track (VP8 or VP9; 4:2:0 YUV or 4:4:4 RGB). It stops after `most` bytes of pictures.
// `alpha`: with the transparent parts, which the videos of the menus have (else every pixel is opaque).
// `width`: the pictures of a wider video are made smaller, to at most so many pixels (0: as they are); not with `alpha`.
// `each` gets each picture as it is read, and `out` keeps none (it has the size and the speed already). It returns false to stop. Not with `alpha`.
bool decodeWebm(std::span<const uint8_t> file, PortraitVideo& out, std::string& error, size_t most = SIZE_MAX, bool alpha = false, int width = 0,
                const std::function<bool(std::vector<uint8_t>)>& each = nullptr);

// Decodes a Smacker video's frames ("SMK2", "SMK4": StarCraft 1.16.1's portraits; no audio).
bool decodeSmacker(std::span<const uint8_t> file, PortraitVideo& out, std::string& error);

// A portrait from the game's files: `path` as portdata.tbl writes it ("tmarine\TMaFid0"), `index` its variant
// (tmafid00, tmafid01, ...). `quality`: SD ("SD\portrait\..."), HD2 ("HD2\portrait\...") or HD ("portrait\...");
// `carbot`: the Carbot skin's (falls back to the normal art). StarCraft 1.16.1's files (a mod's): "portrait\...00.smk".
bool loadPortrait(const GameData& data, const std::string& path, int index, GraphicsQuality quality, bool carbot, PortraitVideo& out,
                  std::string& error);
// The same portrait's file only (not decoded): reading is quick, decoding (decodeWebm) is the slow part and can run on
// another thread.
bool readPortraitFile(const GameData& data, const std::string& path, int index, GraphicsQuality quality, bool carbot, Bytes& out,
                      std::string& error);

}  // namespace stardraft
