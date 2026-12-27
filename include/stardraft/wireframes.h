#pragma once

// Unit wireframes: the pictures of a selected unit in the status panel (roadmap R13). Three sets:
//   single (unit\wirefram\wirefram.grp, 228 frames): one unit selected;
//   group (grpwire.grp, 131 frames): one of up to 12 selected units;
//   transport (tranwire.grp, 106 frames): a unit inside a transport.
// The frame a unit shows is a table of the game's code (by default the unit's own number), which eudplib's
// SetWirefram, SetGrpWire and SetTranWire change (UnitLooks in dat_extras.h).

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "stardraft/anim_file.h"
#include "stardraft/chk.h"
#include "stardraft/hd_assets.h"
#include "stardraft/sprites.h"

namespace stardraft {

class GameData;

enum class WireKind { Single, Group, Transport };

// The colors of the wireframes, from game\\twire.pcx: 24 palette indices and the palette.
struct WireColors {
    using Rgb = std::array<uint8_t, 3>;
    static constexpr int kColors = 24;
    static constexpr int kMedium = 0, kFull = 1, kShields = 3, kLow = 10;  // the yellow, the green, the blue of full shields and the red
    uint8_t index[kColors] = {};
    uint8_t palette[768] = {};
    Rgb full{}, medium{}, low{}, shields{};
    Rgb outline{}, dark{};  // the outlines of a unit with no shields: palette colors 193 and 192
    // `mod`: a mod's folder, whose file comes first (empty: none). `offThread`: a worker reads.
    bool load(const GameData& data, const std::filesystem::path& mod, std::string& error, bool offThread = false);
};

class Wireframes {
public:
    // The file of a set: "wirefram", "grpwire" or "tranwire".
    static const char* fileName(WireKind kind);
    // SD: unit\wirefram\<name>.grp with the colors of game\twire.pcx. HD2: HD2\unit\wirefram\<name>.dds.grp
    // (`carbot`: HD2\Carbot\...). `mod`: a mod's folder, whose own files come first (HD2\ or SD\unit\wirefram\<name>.dds.grp).
    bool load(const GameData& data, WireKind kind, bool hd, bool carbot, std::string& error, const std::filesystem::path& mod = {}, bool offThread = false);
    int count() const { return dds_.frames.empty() ? int(grp_.frames.size()) : int(dds_.frames.size()); }
    bool hd() const { return hd_; }
    // Frame `f` as the status panel shows it at full health: the parts of the unit in the green of twire.pcx,
    // the outlines in their own colors, or (`shields`: the unit has shields, all of them) in twire.pcx's blue (HD: the outside one).
    // nullptr when there is no such frame.
    const Sprite* picture(int f, bool shields);

private:
    WireKind kind_ = WireKind::Single;
    bool hd_ = false;
    Grp grp_;      // SD
    DdsGrp dds_;   // HD2, or a mod's SD
    WireColors colors_;
    std::map<int, std::unique_ptr<Sprite>> pictures_;
    Sprite decodeSd(int f, bool shields) const;
    Sprite decodeDdsFrame(int f, bool shields) const;
};

}  // namespace stardraft
