#include "stardraft/hd_assets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

#include "byteio.h"
#include "stardraft/game_data.h"
#include "stardraft/sprites.h"
#include "stardraft/tileset.h"

namespace stardraft {

const char* qualityName(GraphicsQuality q) {
    switch (q) {
    case GraphicsQuality::SD: return "SD";
    case GraphicsQuality::HD2: return "HD2";
    case GraphicsQuality::HD: return "HD";
    }
    return "?";
}

static constexpr uint32_t kMaxDds = 16384;  // (the largest texture of a graphics card)
bool DdsTexture::parse(std::span<const uint8_t> d) {
    if (d.size() < 128 || std::memcmp(d.data(), "DDS ", 4) != 0) return false;
    const uint32_t h = readU32(d, 12), w = readU32(d, 16);
    if (!w || !h || w > kMaxDds || h > kMaxDds) return false;  // (a damaged file)
    height = int(h), width = int(w);
    if (std::memcmp(d.data() + 84, "DXT1", 4) == 0) format = BC1;
    else if (std::memcmp(d.data() + 84, "DXT5", 4) == 0) format = BC3;
    else return false;
    const size_t bytes = size_t((width + 3) / 4) * size_t((height + 3) / 4) * blockBytes();
    if (d.size() < 128 + bytes) return false;
    data.assign(d.begin() + 128, d.begin() + 128 + bytes);
    return true;
}

// A mask of one byte for each pixel ("BMP " and the bytes, 0 or 255: the team colors of an SD file), as a BC1 texture.
bool DdsTexture::parseMask(std::span<const uint8_t> d, int w, int h) {
    if (d.size() < 4 || std::memcmp(d.data(), "BMP ", 4) != 0 || w <= 0 || h <= 0 || d.size() - 4 < size_t(w) * size_t(h)) return false;
    format = BC1, width = w, height = h;
    data.assign(size_t((w + 3) / 4) * size_t((h + 3) / 4) * 8, 0);
    size_t at = 0;
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4, at += 8) {
            data[at] = data[at + 1] = 0xFF;  // (color 0 white, color 1 black)
            uint32_t bits = 0;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x) {
                    const bool on = bx + x < w && by + y < h && d[4 + size_t(by + y) * size_t(w) + size_t(bx + x)] >= 128;
                    if (!on) bits |= 1u << (2 * (4 * y + x));
                }
            for (int k = 0; k < 4; ++k) data[at + 4 + size_t(k)] = uint8_t(bits >> (8 * k));
        }
    return true;
}

namespace {

// Images without their own graphics are zero-frame entries in SD\mainSD.anim whose next u16 names
// the image they reuse. Read once per GameData.
int animReference(const GameData& data, int image) {
    static std::map<uint64_t, std::vector<int>> all;  // (by GameData::generation: the game's and a mod's tabs take turns)
    static std::mutex lock;  // (the renderer's worker asks too)
    std::lock_guard<std::mutex> guard(lock);
    std::vector<int>& refs = all[data.generation()];
    if (refs.empty()) {
        refs.assign(999, -1);
        Bytes d;
        std::string err;
        if (data.readFileOffThread("SD\\mainSD.anim", d, err) && d.size() >= 332 + 999 * 4)
            for (int i = 0; i < 999; ++i) {
                size_t o = readU32(d, 332 + i * 4);
                if (o + 4 <= d.size() && readU16(d, o) == 0) refs[i] = readU16(d, o + 2);
            }
    }
    return image >= 0 && image < int(refs.size()) ? refs[image] : -1;
}

}  // namespace

int shownImage(const GameData& data, int image) { return animReference(data, image); }

bool loadAnimImage(const GameData& data, int image, GraphicsQuality quality, AnimImage& out, std::string& error, bool carbot, bool offThread) {
    char name[64];
    Bytes d;
    const auto read = [&](const std::string& n) { return offThread ? data.readFileOffThread(n, d, error) : data.readFile(n, d, error); };
    std::string file;
    const UnitDataLoader* mod = data.unitDataLoader();
    // (SD\\mainSD.anim has all images: kept for the next one)
    const auto own = [&] {
        if (file.find("mainSD") == std::string::npos) return read(file) && readAnimImage(d, file, image, out, error);
        static std::mutex lock;
        static std::shared_ptr<const Bytes> last;
        static uint64_t lastOf = 0;
        std::shared_ptr<const Bytes> all;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (!last || lastOf != data.generation()) {
                if (!read(file)) return false;
                last = std::make_shared<const Bytes>(std::move(d)), lastOf = data.generation();
            }
            all = last;
        }
        return readAnimImage(*all, file, image, out, error);
    };
    if (mod && mod->ownArt && mod->ownArt(data, image, int(quality), carbot, file)) return own();
    if (quality == GraphicsQuality::SD) return error = "SD art is in the .grp files", false;
    for (int hops = 0; hops < 4; ++hops) {
        int ref = animReference(data, image);
        if (ref < 0 || ref == image) break;
        image = ref;
        // (the mod's art of the image that this one shows)
        if (mod && mod->ownArt && mod->ownArt(data, image, int(quality), carbot, file)) return own();
    }
    const char* hd2 = quality == GraphicsQuality::HD2 ? "HD2\\" : "";
    std::snprintf(name, sizeof name, "%sanim\\Carbot\\main_%03d.anim", hd2, image);
    if (!carbot || !read(name)) {
        std::snprintf(name, sizeof name, "%sanim\\main_%03d.anim", hd2, image);
        if (!read(name)) return false;
    }
    return readAnimImage(d, name, image, out, error);
}

bool readAnimImage(std::span<const uint8_t> d, const std::string& name, int image, AnimImage& out, std::string& error) {
    out = {};
    if (d.size() < 332 + 12 || std::memcmp(d.data(), "ANIM", 4) != 0) {
        error = name + ": not an ANIM file";
        return false;
    }
    // u8 scale (1 SD, 2 HD2, 4 HD), u8 type (1: many images, their places in a table of 999 and after them the rest; 2: one)
    const int scale = d[4] == 1 || d[4] == 2 ? d[4] : 4;
    const bool many = d[5] == 1;
    const uint16_t layers = readU16(d, 8), entries = readU16(d, 10);
    size_t e = 12 + 320;
    if (many) {
        for (int hops = 0; hops < 4; ++hops) {
            e = 0;
            if (image >= 0 && image < 999 && image < entries && 332 + size_t(image) * 4 + 4 <= d.size()) e = readU32(d, 332 + size_t(image) * 4);
            if (!e || e == 0xFFFFFFFF || e + 12 > d.size()) return error = name + ": no image " + std::to_string(image), false;
            if (readU16(d, e) || readU16(d, e + 2) == image) break;
            image = readU16(d, e + 2);  // (it shows another image)
        }
    }
    const uint16_t frames = readU16(d, e);
    if (!frames) {
        error = name + ": entry without frames";
        return false;
    }
    out.boxWidth = readU16(d, e + 4);
    out.boxHeight = readU16(d, e + 6);
    size_t frameTable = readU32(d, e + 8);
    // Layer order: diffuse, bright, teamcolor, emissive, normal, specular, ao_depth.
    auto layer = [&](int i, DdsTexture& tex) {
        const size_t at = e + 12 + 12 * size_t(i);
        if (i >= layers || at + 12 > d.size()) return false;
        const size_t off = readU32(d, at), size = readU32(d, at + 4);
        if (!off || off > d.size() || size > d.size() - off) return false;
        const auto bytes = d.subspan(off, size);
        return tex.parse(bytes) || tex.parseMask(bytes, readU16(d, at + 8), readU16(d, at + 10));
    };
    if (!layer(0, out.diffuse)) {
        error = name + ": no diffuse layer";
        return false;
    }
    // (an SD file has only these two layers: each layer's name is in the header)
    int team = 2;
    for (int i = 0; i < std::min<int>(layers, 10); ++i)
        if (std::strncmp(reinterpret_cast<const char*>(d.data()) + 12 + 32 * i, "teamcolor", 32) == 0) team = i;
    layer(team, out.teamColor);
    // (the numbers of HD and HD2 files are in full-HD pixels, a map pixel is 4 of them; an SD file's are map pixels)
    const int grow = scale == 1 ? 4 : 1;
    out.texScale = float(scale) / 4.0f;
    out.boxWidth *= grow, out.boxHeight *= grow;
    out.frames.resize(frames);
    if (frameTable > d.size() || size_t(frames) * 16 > d.size() - frameTable) {
        error = name + ": frame table out of range";
        return false;
    }
    for (uint16_t f = 0; f < frames; ++f) {
        size_t o = frameTable + size_t(f) * 16;
        auto& fr = out.frames[f];
        fr.x = uint16_t(readU16(d, o) * grow);
        fr.y = uint16_t(readU16(d, o + 2) * grow);
        fr.xOff = int16_t(int16_t(readU16(d, o + 4)) * grow);
        fr.yOff = int16_t(int16_t(readU16(d, o + 6)) * grow);
        fr.width = uint16_t(readU16(d, o + 8) * grow);
        fr.height = uint16_t(readU16(d, o + 10) * grow);
    }
    // No frame box declared (the start location): the smallest box the frames sit centered in.
    if (!out.boxWidth || !out.boxHeight)
        out.boxGuessed = true;
    if (out.boxGuessed)
        for (const auto& fr : out.frames)
            out.boxWidth = std::max(out.boxWidth, 2 * fr.xOff + fr.width), out.boxHeight = std::max(out.boxHeight, 2 * fr.yOff + fr.height);
    return true;
}

namespace {
using HdTilesKey = std::tuple<const GameData*, uint16_t, int, bool>;
std::mutex gHdTilesLock;
std::vector<std::pair<HdTilesKey, std::weak_ptr<const HdTiles>>> gHdTilesHeld;  // (each set someone holds)
std::pair<HdTilesKey, std::shared_ptr<const HdTiles>> gHdTilesLast;             // (the last set read: kept for the next)
}  // namespace

void releaseSharedHdTiles() {
    std::lock_guard<std::mutex> guard(gHdTilesLock);
    gHdTilesLast = {};
}

std::shared_ptr<const HdTiles> sharedHdTiles(const GameData& data, uint16_t era, GraphicsQuality quality, bool carbot, std::string* error, bool* busy,
                                             bool offThread) {
    using Key = HdTilesKey;
    auto& lock = gHdTilesLock;
    auto& held = gHdTilesHeld;
    auto& last = gHdTilesLast;
    const Key key{&data, era, int(quality), carbot};
    std::unique_lock<std::mutex> guard(lock, std::defer_lock);
    if (!busy) guard.lock();
    else if (!guard.try_lock()) return *busy = true, nullptr;
    if (last.second && last.first == key) return last.second;
    std::erase_if(held, [](const auto& h) { return h.second.expired(); });
    for (const auto& [k, w] : held)
        if (k == key)
            if (auto s = w.lock()) return last = {key, s}, s;
    auto tiles = std::make_shared<HdTiles>();
    std::string err;
    if (!loadHdTiles(data, era, quality, *tiles, err, carbot, offThread)) {
        if (error) *error = err;
        return nullptr;
    }
    std::shared_ptr<const HdTiles> s = std::move(tiles);
    held.push_back({key, s}), last = {key, s};
    return s;
}

bool loadHdTiles(const GameData& data, uint16_t era, GraphicsQuality quality, HdTiles& out, std::string& error, bool carbot, bool offThread) {
    const std::string hd2 = quality == GraphicsQuality::HD2 ? "HD2\\" : "";
    std::string name = hd2 + "Carbot\\TileSet\\" + tilesetName(era) + ".dds.vr4";
    Bytes d;
    const auto read = [&](const std::string& n) { return offThread ? data.readFileOffThread(n, d, error) : data.readFile(n, d, error); };
    if (!carbot || !read(name)) {
        name = hd2 + "TileSet\\" + tilesetName(era) + ".dds.vr4";
        if (!read(name)) return false;
    }
    if (d.size() < 8) {
        error = name + ": too small";
        return false;
    }
    uint16_t count = readU16(d, 4);
    out.tiles.clear();
    out.tiles.reserve(count);
    size_t p = 8;
    for (uint16_t i = 0; i < count && p + 12 <= d.size(); ++i) {
        size_t size = readU32(d, p + 8);
        DdsTexture tex;
        if (p + 12 + size > d.size() || !tex.parse(std::span(d).subspan(p + 12, size))) {
            error = name + ": bad entry " + std::to_string(i);
            return false;
        }
        if (i == 0) out.tileSize = tex.width, out.format = tex.format;
        if (tex.width != out.tileSize || tex.format != out.format) {
            error = name + ": mixed tile sizes/formats";
            return false;
        }
        out.tiles.push_back(std::move(tex.data));
        p += 12 + size;
    }
    return true;
}

// A .dds.grp of BC1 pictures of one size (u32 file size, u16 frames, u16 version, then each frame: u32, u16 width, u16
// height, u32 size, a DDS file): each frame's blocks.
static bool readBc1Frames(const Bytes& d, int& size, std::vector<Bytes>& frames) {
    frames.clear();
    if (d.size() < 8) return false;
    const uint16_t count = readU16(d, 4);
    for (size_t i = 0, p = 8; i < count; ++i) {
        const size_t bytes = p + 12 <= d.size() ? readU32(d, p + 8) : 0;
        DdsTexture t;
        if (!bytes || bytes > d.size() - p - 12 || !t.parse(std::span(d).subspan(p + 12, bytes)) || t.format != DdsTexture::BC1 ||
            t.width != t.height || t.width % 4 || (i && t.width != size) || t.data.size() < size_t(t.width / 4) * size_t(t.width / 4) * 8)
            return false;
        size = t.width;
        frames.push_back(std::move(t.data));
        p += 12 + bytes;
    }
    return !frames.empty();
}

bool loadTerrainEffect(const GameData& data, uint16_t era, GraphicsQuality quality, TerrainEffect& out, std::string& error, bool carbot,
                       bool offThread) {
    out = TerrainEffect{};
    if (quality == GraphicsQuality::SD || Era(era & 7) == Era::Platform || Era(era & 7) == Era::Install) return false;
    // Desert: its files have masks for the tar, but in the game the tar stands still in HD (seen in the game).
    if (Era(era & 7) == Era::Desert) return false;
    const std::string hd2 = quality == GraphicsQuality::HD2 ? "HD2\\" : "";
    Bytes d;
    std::string name;
    const auto read = [&](const std::string& n) {
        name = n;
        return offThread ? data.readFileOffThread(n, d, error) : data.readFile(n, d, error);
    };
    const auto bad = [&] { return out = TerrainEffect{}, error = name + ": not as expected", false; };
    std::string base = hd2 + "Carbot\\TileSet\\" + tilesetName(era);
    if (!carbot || !read(base + ".tmsk")) {
        base = hd2 + "TileSet\\" + tilesetName(era);
        if (!read(base + ".tmsk")) return false;
    }
    // "KSMT", u16 version (1), u16 count, then each: u16 megatile, u16 mask.
    if (d.size() < 8 || std::memcmp(d.data(), "KSMT", 4) != 0 || d.size() < 8 + size_t(readU16(d, 6)) * 4) return bad();
    std::vector<uint16_t> maskOf;
    for (size_t i = 0, n = readU16(d, 6); i < n; ++i) {
        const uint16_t mega = readU16(d, 8 + i * 4);
        if (mega >= maskOf.size()) maskOf.resize(size_t(mega) + 1, TerrainEffect::kNoMask);
        maskOf[mega] = readU16(d, 10 + i * 4);
    }
    if (!read(base + "_mask.dds.grp")) return false;
    if (!readBc1Frames(d, out.maskSize, out.masks)) return bad();
    for (uint16_t& m : maskOf)
        if (m >= out.masks.size()) m = TerrainEffect::kNoMask;
    if (Era(era & 7) == Era::Ashworld) {
        if (!read(hd2 + "effect\\noise.DDS") && !read("effect\\noise.DDS")) return out = TerrainEffect{}, false;
        // (an uncompressed DDS, 32 bits a pixel, red first)
        const size_t side = d.size() >= 128 ? readU32(d, 16) : 0;
        if (!side || side > 4096 || readU32(d, 12) != side || readU32(d, 88) != 32 || d.size() < 128 + side * side * 4) return bad();
        out.noiseSize = int(side), out.noise.assign(d.begin() + 128, d.begin() + std::ptrdiff_t(128 + side * side * 4));
        out.kind = TerrainEffect::Heat;
    } else {
        if (!read(hd2 + "effect\\water_normal_2.dds.grp")) return out = TerrainEffect{}, false;
        if (!readBc1Frames(d, out.large.size, out.large.frames)) return bad();
        if (!read(hd2 + "effect\\water_normal_1.dds.grp")) return out = TerrainEffect{}, false;
        if (!readBc1Frames(d, out.fine.size, out.fine.frames)) return bad();
        out.kind = TerrainEffect::Water;
    }
    out.maskOf = std::move(maskOf);
    return true;
}

bool readStarField(const GameData& data, GraphicsQuality quality, bool carbot, StarField& out, std::string& error, bool offThread) {
    out = StarField{};
    const std::string q = quality == GraphicsQuality::SD ? "SD\\" : quality == GraphicsQuality::HD2 ? "HD2\\" : "";
    out.pxPerMap = quality == GraphicsQuality::SD ? 1 : quality == GraphicsQuality::HD2 ? 2 : 4;
    Bytes d;
    const auto read = [&](const std::string& n) { return offThread ? data.readFileOffThread(n, d, error) : data.readFile(n, d, error); };
    out.base = q + "Carbot\\parallax\\star";
    if (!carbot || quality == GraphicsQuality::SD || !read(out.base + ".spk")) {
        out.base = q + "parallax\\star";
        if (!read(out.base + ".spk")) return false;
    }
    if (d.size() < 8) return error = out.base + ".spk: too small", false;
    const uint32_t n = readU32(d, 0), start = readU32(d, 4);
    if (n == 0 || n > 16 || 8 + size_t(n) * 8 > d.size() || start < 8 + n * 8) return error = out.base + ".spk: not a star file", false;
    size_t at = start;
    for (uint32_t k = 0; k < n; ++k) {
        StarField::Layer L;
        const uint32_t count = readU32(d, 8 + k * 8);
        L.tileW = readU16(d, 8 + k * 8 + 4), L.tileH = readU16(d, 8 + k * 8 + 6);
        if (!L.tileW || !L.tileH || at + size_t(count) * 12 > d.size()) return error = out.base + ".spk: short", false;
        std::map<std::array<uint16_t, 4>, uint16_t> index;
        for (uint32_t i = 0; i < count; ++i, at += 12) {
            const std::array<uint16_t, 4> r{readU16(d, at + 4), readU16(d, at + 6), readU16(d, at + 8), readU16(d, at + 10)};
            if (!r[2] || !r[3]) continue;
            auto it = index.find(r);
            if (it == index.end()) it = index.emplace(r, uint16_t(L.rects.size())).first, L.rects.push_back(r);
            L.stars.push_back({readU16(d, at), readU16(d, at + 2), it->second});
        }
        out.layers.push_back(std::move(L));
    }
    return true;
}

bool loadStarImage(const GameData& data, int layer, GraphicsQuality quality, bool carbot, AnimImage& out, std::string& error, bool offThread) {
    StarField f;
    if (!readStarField(data, quality, carbot, f, error, offThread)) return false;
    if (layer < 0 || size_t(layer) >= f.layers.size()) return error = "no star layer " + std::to_string(layer), false;
    Bytes d;
    const std::string name = f.base + ".dds.grp";
    if (!(offThread ? data.readFileOffThread(name, d, error) : data.readFile(name, d, error))) return false;
    // u32 file size, u16 frame count, u16 version, then each frame: u32 0, u16 width, u16 height, u32 size, a DDS file.
    if (d.size() < 8) return error = name + ": too small", false;
    const uint16_t count = readU16(d, 4);
    size_t p = 8;
    for (int i = 0; i < layer && i < count; ++i) p += 12 + (p + 12 <= d.size() ? readU32(d, p + 8) : d.size());
    const size_t size = layer < count && p + 12 <= d.size() ? readU32(d, p + 8) : 0;
    if (!size || p + 12 + size > d.size() || !out.diffuse.parse(std::span(d).subspan(p + 12, size))) return error = name + ": no frame for the layer", false;
    // Full-HD pixels (the image's unit): 4 a map pixel; the file's pixels: pxPerMap a map pixel.
    const float full = 4.0f / float(f.pxPerMap);
    out.texScale = float(f.pxPerMap) / 4.0f;
    out.teamColor = {};
    out.frames.clear();
    const int step = std::max(1, int(full));
    int box = 1;
    for (const auto& r : f.layers[size_t(layer)].rects) box = std::max({box, int(r[2] * full), int(r[3] * full)});
    out.boxWidth = out.boxHeight = box, out.boxGuessed = false;
    for (const auto& r : f.layers[size_t(layer)].rects) {
        AnimImage::Frame fr;
        fr.x = uint16_t(r[0] * full), fr.y = uint16_t(r[1] * full);
        fr.width = uint16_t(r[2] * full), fr.height = uint16_t(r[3] * full);
        // (its middle: the star's place, on a whole pixel of the file, so that each star's pixels are drawn whole)
        fr.xOff = int16_t((box - fr.width) / 2 / step * step), fr.yOff = int16_t((box - fr.height) / 2 / step * step);
        out.frames.push_back(fr);
    }
    return true;
}

bool loadHdGrp(const GameData& data, const std::string& sdPath, const Grp& sd, GraphicsQuality quality, AnimImage& out,
               std::string& error, bool carbot, bool offThread) {
    if (sdPath.size() < 4 || sd.frames.empty()) return error = sdPath + ": no SD frames", false;
    const std::string base = sdPath.substr(0, sdPath.size() - 4) + ".dds.grp";  // ("tileset\badlands.grp")
    const std::string hd2 = quality == GraphicsQuality::HD2 ? "HD2\\" : "";
    std::string name = hd2 + "Carbot\\" + base;
    Bytes d;
    const auto read = [&](const std::string& n) { return offThread ? data.readFileOffThread(n, d, error) : data.readFile(n, d, error); };
    if (!carbot || !read(name)) {
        name = hd2 + base;
        if (!read(name)) return false;
    }
    // u32 file size, u16 frame count, u16 version, then each frame: u32 0, u16 width, u16 height, u32 size, a DDS file.
    if (d.size() < 8) return error = name + ": too small", false;
    const uint16_t count = readU16(d, 4);
    std::vector<DdsTexture> frames;
    frames.reserve(count);
    for (size_t i = 0, p = 8; i < count; ++i) {
        const size_t size = p + 12 <= d.size() ? readU32(d, p + 8) : 0;
        DdsTexture tex;
        if (!size || p + 12 + size > d.size() || !tex.parse(std::span(d).subspan(p + 12, size)) ||
            (!frames.empty() && tex.format != frames.front().format) || tex.width % 4 || tex.height % 4)
            return error = name + ": bad frame " + std::to_string(i), false;
        frames.push_back(std::move(tex));
        p += 12 + size;
    }
    if (frames.size() < sd.frames.size()) return error = name + ": fewer frames than the SD GRP", false;  // (SD then)
    // One texture: a cell for each frame, in rows; the blocks copied as they are (no decoding).
    int cell = 4;
    for (const DdsTexture& f : frames) cell = std::max({cell, f.width, f.height});
    const int cols = int(std::ceil(std::sqrt(double(frames.size())))), rows = int((frames.size() + size_t(cols) - 1) / size_t(cols));
    DdsTexture& tex = out.diffuse;
    tex.format = frames.front().format;
    tex.width = cols * cell, tex.height = rows * cell;
    const size_t blockBytes = tex.blockBytes(), rowBytes = size_t(tex.width / 4) * blockBytes;
    tex.data.assign(rowBytes * size_t(tex.height / 4), 0);  // (BC3: zero blocks are transparent)
    if (tex.format == DdsTexture::BC1)  // (BC1: transparent blocks, two equal colors and every texel 3)
        for (size_t b = 0; b < tex.data.size(); b += blockBytes) std::memset(&tex.data[b + 4], 0xFF, 4);
    out.texScale = quality == GraphicsQuality::HD2 ? 0.5f : 1.0f;
    const float full = 1.0f / out.texScale;  // full-HD pixels per texel
    out.boxWidth = sd.width * 4, out.boxHeight = sd.height * 4;
    out.boxGuessed = false;
    out.teamColor = {};
    out.frames.clear();
    for (size_t i = 0; i < frames.size(); ++i) {
        const DdsTexture& f = frames[i];
        const int cx = int(i % size_t(cols)) * cell, cy = int(i / size_t(cols)) * cell;
        const size_t frameRow = size_t(f.width / 4) * blockBytes;
        for (int r = 0; r < f.height / 4; ++r)
            std::memcpy(&tex.data[size_t(cy / 4 + r) * rowBytes + size_t(cx / 4) * blockBytes], &f.data[size_t(r) * frameRow], frameRow);
        // A frame has no offset in the file: it sits where the SD frame sits, kept inside the box (an edge at the
        // bottom or the right of a tile is drawn there).
        AnimImage::Frame fr;
        fr.x = uint16_t(cx * full), fr.y = uint16_t(cy * full);
        fr.width = uint16_t(f.width * full), fr.height = uint16_t(f.height * full);
        const Grp::Frame* s = i < sd.frames.size() ? &sd.frames[i] : nullptr;
        fr.xOff = int16_t(std::clamp(s ? s->x * 4 : 0, 0, std::max(0, out.boxWidth - fr.width)));
        fr.yOff = int16_t(std::clamp(s ? s->y * 4 : 0, 0, std::max(0, out.boxHeight - fr.height)));
        out.frames.push_back(fr);
    }
    return true;
}

}  // namespace stardraft
