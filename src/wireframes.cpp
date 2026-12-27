// Unit wireframes (roadmap R13): the status panel's pictures of a selected unit, decoded for previews.
// The files and their colors are as the game draws them; what is in a frame of a .dds.grp is in mod_wires.h.

#include "stardraft/wireframes.h"

#include <algorithm>
#include <cstring>

#include "byteio.h"
#include "mod_disk.h"
#include "stardraft/game_data.h"
#include "stardraft/mod_wires.h"

namespace stardraft {

namespace {

// game\twire.pcx: 8-bit RLE PCX, 24 x 1 pixels, with a 256-color palette at its end.
bool readTwire(const Bytes& pcx, uint8_t (&colors)[WireColors::kColors], uint8_t (&palette)[768]) {
    if (pcx.size() < 128 + 769 || pcx[pcx.size() - 769] != 12) return false;
    const int w = readU16(pcx, 8) - readU16(pcx, 4) + 1, bytesPerLine = readU16(pcx, 66);
    if (w < WireColors::kColors || bytesPerLine < w) return false;
    std::vector<uint8_t> row;
    for (size_t p = 128; row.size() < size_t(w) && p < pcx.size() - 769;) {
        const uint8_t c = pcx[p++];
        if ((c & 0xC0) == 0xC0 && p < pcx.size()) row.insert(row.end(), c & 0x3F, pcx[p++]);
        else row.push_back(c);
    }
    if (row.size() < size_t(WireColors::kColors)) return false;
    std::copy_n(row.begin(), WireColors::kColors, colors);
    std::memcpy(palette, pcx.data() + pcx.size() - 768, 768);
    return true;
}

void put(uint8_t* o, const uint8_t* rgb, uint8_t a = 255) { o[0] = rgb[0], o[1] = rgb[1], o[2] = rgb[2], o[3] = a; }

bool readGame(const GameData& data, const std::string& file, Bytes& out, std::string& error, bool offThread) {
    return offThread ? data.readFileOffThread(file, out, error) : data.readFile(file, out, error);
}

}  // namespace

bool WireColors::load(const GameData& data, const std::filesystem::path& mod, std::string& error, bool offThread) {
    Bytes pcx;
    bool ok = false;
    if (!mod.empty()) {
        const std::filesystem::path own = moddisk::findPath(mod, {"game", "twire.pcx"});
        std::error_code ec;
        std::string bad;
        ok = std::filesystem::exists(own, ec) && moddisk::readDisk(own, pcx, bad) && readTwire(pcx, index, palette);
    }
    if (!ok) {
        if (!readGame(data, "game\\twire.pcx", pcx, error, offThread)) return false;
        if (!readTwire(pcx, index, palette)) return error = "game\\twire.pcx: not a 24-color palette strip", false;
    }
    const auto color = [&](int i) { return Rgb{palette[i * 3], palette[i * 3 + 1], palette[i * 3 + 2]}; };
    full = color(index[kFull]), medium = color(index[kMedium]), low = color(index[kLow]), shields = color(index[kShields]);
    outline = color(193), dark = color(192);
    return true;
}

const char* Wireframes::fileName(WireKind kind) {
    return kind == WireKind::Single ? "wirefram" : kind == WireKind::Group ? "grpwire" : "tranwire";
}

bool Wireframes::load(const GameData& data, WireKind kind, bool hd, bool carbot, std::string& error, const std::filesystem::path& mod, bool offThread) {
    *this = {};
    kind_ = kind, hd_ = hd;
    if (!colors_.load(data, mod, error, offThread)) return false;
    const std::string name = fileName(kind);
    Bytes d;
    if (!mod.empty() && !carbot) {
        const std::filesystem::path own = moddisk::findPath(mod, {hd ? "HD2" : "SD", "unit", "wirefram", name + ".dds.grp"});
        std::error_code ec;
        if (std::filesystem::exists(own, ec)) return (moddisk::readDisk(own, d, error) && dds_.read(d, error)) || (error = moddisk::utf8(own) + ": " + error, false);
    }
    if (!hd) {
        const std::string file = "unit\\wirefram\\" + name + ".grp";
        if (!readGame(data, file, d, error, offThread)) return false;
        if (!grp_.parse(d) || grp_.frames.empty()) {
            error = file + ": not a GRP";
            return false;
        }
        return true;
    }
    const std::string file = std::string("HD2\\") + (carbot ? "Carbot\\" : "") + "unit\\wirefram\\" + name + ".dds.grp";
    if (!readGame(data, file, d, error, offThread)) return false;
    return dds_.read(d, error) || (error = file + ": " + error, false);
}

const Sprite* Wireframes::picture(int f, bool shields) {
    if (f < 0 || f >= count()) return nullptr;
    auto& slot = pictures_[f * 2 + (shields ? 1 : 0)];
    if (!slot) slot = std::make_unique<Sprite>(dds_.frames.empty() ? decodeSd(f, shields) : decodeDdsFrame(f, shields));
    return slot->width ? slot.get() : nullptr;
}

// SD: palette indices. 208-211 (or 216-219) are the four parts of the unit, each in the color of its health (one
// stray pixel has 215); 192 and 193 are the outlines. The other indices show in the palette's colors.
Sprite Wireframes::decodeSd(int f, bool shields) const {
    Sprite s;
    const Grp::Frame& fr = grp_.frames[size_t(f)];
    if (fr.pixels.empty()) return s;
    s.width = grp_.width, s.height = grp_.height, s.originX = s.width / 2, s.originY = s.height / 2;
    s.rgba.assign(size_t(s.width) * s.height * 4, 0);
    for (int y = 0; y < fr.height; ++y)
        for (int x = 0; x < fr.width; ++x) {
            const uint8_t v = fr.pixels[size_t(y) * fr.width + x];
            const int px = fr.x + x, py = fr.y + y;
            if (!v || px >= s.width || py >= s.height) continue;
            uint8_t* o = &s.rgba[(size_t(py) * s.width + px) * 4];
            if (v >= 208 && v <= 219) put(o, colors_.full.data());
            else if (shields && (v == 192 || v == 193)) put(o, colors_.shields.data());
            else put(o, &colors_.palette[v * 3]);
        }
    return s;
}

Sprite Wireframes::decodeDdsFrame(int f, bool shields) const {
    Sprite s;
    const ArtPicture p = dds_.picture(f);
    if (p.empty() || p.width > 4096 || p.height > 4096) return s;
    const WireStrip strip = wireStrip(kind_, hd_ ? 2 : 1, p, nullptr);
    if (strip.cells() < 6) return s;
    ArtPicture shown = wireShown(strip, colors_.full, shields, colors_);
    s.width = shown.width, s.height = shown.height, s.originX = s.width / 2, s.originY = s.height / 2;
    s.rgba = std::move(shown.rgba);
    return s;
}

}  // namespace stardraft
