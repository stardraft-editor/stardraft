#include "stardraft/anim_file.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <unordered_map>

#include "byteio.h"
#include "stardraft/hd_assets.h"
#include "stardraft/media.h"
#include "stardraft/sprites.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {
constexpr size_t kHeader = 12 + 10 * 32, kTable = 999;
constexpr int kMaxTexture = 16384;

void put16(Bytes& b, size_t at, uint32_t v) { b[at] = uint8_t(v), b[at + 1] = uint8_t(v >> 8); }
void put32(Bytes& b, size_t at, uint32_t v) { put16(b, at, v), put16(b, at + 2, v >> 16); }
int unitOf(int scale) { return scale == 2 ? 2 : 1; }  // (a file's coordinate units to a pixel of its pictures)
}  // namespace

// --- .anim ---------------------------------------------------------------------------------------------------------------

bool AnimFile::read(std::span<const uint8_t> d, std::string& error) {
    *this = {};
    if (d.size() < kHeader || std::memcmp(d.data(), "ANIM", 4) != 0) return error = "not an .anim file", false;
    scale = d[4], type = d[5], unknown = readU16(d, 6);
    const size_t layers = readU16(d, 8), entries = readU16(d, 10);
    if ((scale != 1 && scale != 2 && scale != 4) || (type != 1 && type != 2) || (type == 1 && scale != 1) || layers > 10 || (type == 2 && entries != 1))
        return error = "an .anim file of an unknown kind", false;
    for (size_t i = 0; i < layers; ++i) {
        const char* s = reinterpret_cast<const char*>(d.data()) + 12 + 32 * i;
        layerNames.emplace_back(s, strnlen(s, 32));
    }
    size_t e = kHeader + (type == 1 ? kTable * 4 : 0);
    const auto bad = [&](size_t i) { return error = "image " + std::to_string(i) + " of the .anim file is damaged", images.clear(), false; };
    for (size_t i = 0; i < entries; ++i) {
        if (type == 1 && i < kTable && kHeader + i * 4 + 4 <= d.size()) e = readU32(d, kHeader + i * 4);
        if (e > d.size() || d.size() - e < 12) return bad(i);
        Image im;
        const size_t frames = readU16(d, e);
        const uint16_t ref = readU16(d, e + 2);
        im.boxWidth = readU16(d, e + 4), im.boxHeight = readU16(d, e + 6);
        const size_t table = readU32(d, e + 8);
        if (ref != 0xFFFF) {
            if (ref >= entries) return bad(i);
            im.ref = ref, e += 12;
            images.push_back(std::move(im));
            continue;
        }
        if (d.size() - e < 12 + 12 * layers || table > d.size() || d.size() - table < frames * 16) return bad(i);
        im.layers.resize(layers);
        for (size_t l = 0; l < layers; ++l) {
            const size_t at = e + 12 + 12 * l, off = readU32(d, at), size = readU32(d, at + 4);
            if (!off) continue;
            if (off > d.size() || size > d.size() - off) return bad(i);
            im.layers[l].width = readU16(d, at + 8), im.layers[l].height = readU16(d, at + 10);
            im.layers[l].file.assign(d.begin() + long(off), d.begin() + long(off + size));
        }
        im.frames.resize(frames);
        for (size_t f = 0; f < frames; ++f) {
            const size_t o = table + f * 16;
            im.frames[f] = {readU16(d, o), readU16(d, o + 2), int16_t(readU16(d, o + 4)), int16_t(readU16(d, o + 6)), readU16(d, o + 8), readU16(d, o + 10), readU32(d, o + 12)};
        }
        e = table + frames * 16;
        images.push_back(std::move(im));
    }
    return true;
}

Bytes AnimFile::write() const {
    size_t size = kHeader + (type == 1 ? kTable * 4 : 0);
    for (const Image& im : images) {
        size += 12 + (im.ref < 0 ? 12 * layerNames.size() + 16 * im.frames.size() : 0);
        for (const Layer& l : im.layers) size += l.file.size();
    }
    Bytes b;
    b.reserve(size);
    b.assign({'A', 'N', 'I', 'M', uint8_t(scale), type});
    appendU16(b, unknown), appendU16(b, uint16_t(layerNames.size())), appendU16(b, uint16_t(images.size()));
    for (size_t i = 0; i < 10; ++i) {
        const std::string n = i < layerNames.size() ? layerNames[i].substr(0, 32) : std::string();
        b.insert(b.end(), n.begin(), n.end()), b.insert(b.end(), 32 - n.size(), 0);
    }
    if (type == 1) b.insert(b.end(), kTable * 4, 0xFF);
    for (size_t i = 0; i < images.size(); ++i) {
        const Image& im = images[i];
        const size_t e = b.size();
        if (type == 1 && i < kTable) put32(b, kHeader + i * 4, uint32_t(e));
        appendU16(b, im.ref < 0 ? uint16_t(im.frames.size()) : 0), appendU16(b, im.ref < 0 ? 0xFFFF : uint16_t(im.ref));
        appendU16(b, im.boxWidth), appendU16(b, im.boxHeight), appendU32(b, 0);
        if (im.ref >= 0) continue;
        b.insert(b.end(), 12 * layerNames.size(), 0);
        for (size_t l = 0; l < layerNames.size() && l < im.layers.size(); ++l) {
            const Layer& la = im.layers[l];
            if (la.file.empty()) continue;
            const size_t at = e + 12 + 12 * l;
            put32(b, at, uint32_t(b.size())), put32(b, at + 4, uint32_t(la.file.size())), put16(b, at + 8, la.width), put16(b, at + 10, la.height);
            b.insert(b.end(), la.file.begin(), la.file.end());
        }
        put32(b, e + 8, uint32_t(b.size()));
        for (const Frame& f : im.frames) {
            for (const uint16_t v : {f.x, f.y, uint16_t(f.xOff), uint16_t(f.yOff), f.width, f.height}) appendU16(b, v);
            appendU32(b, f.unknown);
        }
    }
    return b;
}

int AnimFile::layer(const std::string& name) const {
    const auto it = std::find(layerNames.begin(), layerNames.end(), name);
    return it == layerNames.end() ? -1 : int(it - layerNames.begin());
}

const AnimFile::Image* AnimFile::shown(int image) const {
    for (int hops = 0; hops < 4 && image >= 0 && image < int(images.size()); ++hops) {
        const Image& im = images[size_t(image)];
        if (im.ref < 0) return im.frames.empty() ? nullptr : &im;
        image = im.ref;
    }
    return nullptr;
}

AnimFile AnimFile::blank(int scale) {
    AnimFile f;
    f.scale = scale, f.type = scale == 1 ? 1 : 2;
    f.layerNames = {"diffuse", "teamcolor"};
    if (scale > 1) f.layerNames = {"diffuse", "bright", "teamcolor", "emissive", "normal", "specular", "ao_depth"};
    if (scale > 1) f.images.resize(1);
    return f;
}

// --- Textures ------------------------------------------------------------------------------------------------------------

namespace {
using Px = std::array<float, 3>;

struct Block {
    uint16_t c0 = 0, c1 = 0;
    uint32_t bits = 0;
    float error = 1e30f;
};
uint16_t to565(const Px& c) {
    const auto q = [](float v, int top) { return uint16_t(std::clamp(int(std::lround(v * float(top) / 255.0f)), 0, top)); };
    return uint16_t(q(c[0], 31) << 11 | q(c[1], 63) << 5 | q(c[2], 31));
}
Px from565(uint16_t c) { return {float(c >> 11) * 255.0f / 31.0f, float(c >> 5 & 63) * 255.0f / 63.0f, float(c & 31) * 255.0f / 31.0f}; }

// The block's bits for two colors. `three`: the mode with three colors and none (a pixel with weight 0 is none).
Block fitted(const std::array<Px, 16>& px, const std::array<float, 16>& w, uint16_t a, uint16_t b, bool three) {
    Block k;
    if (three ? a > b : a < b) std::swap(a, b);
    k.c0 = a, k.c1 = b, k.error = 0;
    const Px p0 = from565(a), p1 = from565(b);
    std::array<Px, 4> t{p0, p1, p0, p1};
    for (size_t c = 0; c < 3; ++c) {
        t[2][c] = three ? (p0[c] + p1[c]) / 2 : (2 * p0[c] + p1[c]) / 3;
        t[3][c] = three ? 0 : (p0[c] + 2 * p1[c]) / 3;
    }
    const int colors = a == b ? 1 : three ? 3 : 4;
    for (size_t i = 0; i < 16; ++i) {
        uint32_t best = three && w[i] <= 0 ? 3 : 0;
        if (w[i] > 0) {
            float least = 1e30f;
            for (int j = 0; j < colors; ++j) {
                float d = 0;
                for (size_t c = 0; c < 3; ++c) d += (px[i][c] - t[size_t(j)][c]) * (px[i][c] - t[size_t(j)][c]);
                if (d < least) least = d, best = uint32_t(j);
            }
            k.error += least * w[i];
        }
        k.bits |= best << (2 * i);
    }
    return k;
}

Block colorBlock(const std::array<Px, 16>& px, const std::array<float, 16>& w, bool three) {
    Px mean{};
    float sum = 0;
    for (size_t i = 0; i < 16; ++i) {
        sum += w[i];
        for (size_t c = 0; c < 3; ++c) mean[c] += px[i][c] * w[i];
    }
    if (sum <= 0) return fitted(px, w, 0, 0, three);
    for (float& m : mean) m /= sum;
    float cov[3][3] = {};
    for (size_t i = 0; i < 16; ++i)
        for (size_t r = 0; r < 3; ++r)
            for (size_t c = 0; c < 3; ++c) cov[r][c] += w[i] * (px[i][r] - mean[r]) * (px[i][c] - mean[c]);
    Px axis{1, 1, 1};
    if (const float m = std::max({cov[0][0], cov[1][1], cov[2][2]}); m > 0) axis = m == cov[0][0] ? Px{1, 0.1f, 0.1f} : m == cov[1][1] ? Px{0.1f, 1, 0.1f} : Px{0.1f, 0.1f, 1};
    for (int n = 0; n < 8; ++n) {
        Px next{};
        for (size_t r = 0; r < 3; ++r)
            for (size_t c = 0; c < 3; ++c) next[r] += cov[r][c] * axis[c];
        const float len = std::sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
        if (len < 1e-6f) break;
        for (size_t c = 0; c < 3; ++c) axis[c] = next[c] / len;
    }
    float lo = 1e30f, hi = -1e30f;
    for (size_t i = 0; i < 16; ++i) {
        if (w[i] <= 0) continue;
        float d = 0;
        for (size_t c = 0; c < 3; ++c) d += (px[i][c] - mean[c]) * axis[c];
        lo = std::min(lo, d), hi = std::max(hi, d);
    }
    Px a, b;
    for (size_t c = 0; c < 3; ++c) a[c] = mean[c] + axis[c] * hi, b[c] = mean[c] + axis[c] * lo;
    Block best = fitted(px, w, to565(a), to565(b), three);
    for (int n = 0; n < 3 && best.error > 0; ++n) {  // the two colors that suit these bits best
        float aa = 0, ab = 0, bb = 0;
        Px ax{}, bx{};
        for (size_t i = 0; i < 16; ++i) {
            if (w[i] <= 0) continue;
            const uint32_t j = best.bits >> (2 * i) & 3;
            const float f = j == 0 ? 1.0f : j == 1 ? 0.0f : three ? 0.5f : j == 2 ? 2.0f / 3 : 1.0f / 3;
            aa += w[i] * f * f, ab += w[i] * f * (1 - f), bb += w[i] * (1 - f) * (1 - f);
            for (size_t c = 0; c < 3; ++c) ax[c] += w[i] * f * px[i][c], bx[c] += w[i] * (1 - f) * px[i][c];
        }
        const float det = aa * bb - ab * ab;
        if (std::fabs(det) < 1e-4f) break;
        for (size_t c = 0; c < 3; ++c) a[c] = (ax[c] * bb - bx[c] * ab) / det, b[c] = (bx[c] * aa - ax[c] * ab) / det;
        const Block next = fitted(px, w, to565(a), to565(b), three);
        if (next.error >= best.error) break;
        best = next;
    }
    return best;
}

uint64_t alphaBlock(const std::array<uint8_t, 16>& a) {
    const auto tryIt = [&](uint8_t a0, uint8_t a1, uint64_t& out) {
        int t[8] = {a0, a1};
        if (a0 > a1)
            for (int j = 1; j < 7; ++j) t[j + 1] = ((7 - j) * a0 + j * a1) / 7;
        else {
            for (int j = 1; j < 5; ++j) t[j + 1] = ((5 - j) * a0 + j * a1) / 5;
            t[6] = 0, t[7] = 255;
        }
        out = uint64_t(a0) | uint64_t(a1) << 8;
        long error = 0;
        for (size_t i = 0; i < 16; ++i) {
            int best = 0, least = INT_MAX;
            for (int j = 0; j < 8; ++j)
                if (const int d = (t[j] - a[i]) * (t[j] - a[i]); d < least) least = d, best = j;
            error += least, out |= uint64_t(best) << (16 + 3 * i);
        }
        return error;
    };
    const auto [lo, hi] = std::minmax_element(a.begin(), a.end());
    uint8_t in = 255, top = 0;  // (without 0 and 255, which the other mode has of its own)
    for (const uint8_t v : a)
        if (v != 0 && v != 255) in = std::min(in, v), top = std::max(top, v);
    if (in > top) in = top = 0;
    uint64_t x = 0, y = 0;
    const long ex = tryIt(*hi, *lo, x), ey = tryIt(in, top, y);
    return ey < ex ? y : x;
}
}  // namespace

Bytes encodeDds(const ArtPicture& p, bool bc3, bool cutout, bool data) {
    const int bw = (p.width + 3) / 4, bh = (p.height + 3) / 4;
    const size_t bytes = size_t(bw) * size_t(bh) * (bc3 ? 16 : 8);
    Bytes b(128, 0);
    std::memcpy(b.data(), "DDS ", 4);
    put32(b, 4, 124), put32(b, 8, 0x81007), put32(b, 12, uint32_t(p.height)), put32(b, 16, uint32_t(p.width)), put32(b, 20, uint32_t(bytes));
    put32(b, 76, 32), put32(b, 80, 5), std::memcpy(b.data() + 84, bc3 ? "DXT5" : "DXT1", 4), put32(b, 108, 0x1000);
    b.reserve(128 + bytes);
    for (int by = 0; by < bh; ++by)
        for (int bx = 0; bx < bw; ++bx) {
            std::array<Px, 16> px{};
            std::array<float, 16> w{};
            std::array<uint8_t, 16> a{};
            bool holes = false;
            for (int i = 0; i < 16; ++i) {
                const int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                if (x >= p.width || y >= p.height) continue;
                const uint8_t* q = p.at(x, y);
                px[size_t(i)] = {float(q[0]), float(q[1]), float(q[2])}, a[size_t(i)] = q[3];
                w[size_t(i)] = data || !(bc3 || cutout) ? 1.0f : bc3 ? float(q[3]) / 255.0f : q[3] >= 128 ? 1.0f : 0.0f;
            }
            if (cutout && !bc3)
                for (const float v : w) holes |= v <= 0;
            if (bc3) {
                const uint64_t v = alphaBlock(a);
                appendU32(b, uint32_t(v)), appendU32(b, uint32_t(v >> 32));
            }
            const Block k = colorBlock(px, w, holes);
            appendU16(b, k.c0), appendU16(b, k.c1), appendU32(b, k.bits);
        }
    return b;
}

ArtPicture resizedPicture(const ArtPicture& p, int width, int height, bool data) {
    if (p.empty() || width <= 0 || height <= 0 || (p.width == width && p.height == height)) return p;
    ArtPicture o = ArtPicture::blank(width, height);
    // Each pixel is the mean of the area that it covers.
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const double x0 = double(x) * p.width / width, x1 = double(x + 1) * p.width / width, y0 = double(y) * p.height / height, y1 = double(y + 1) * p.height / height;
            double sum[4] = {}, area = 0, shown = 0;
            for (int sy = int(y0); sy < p.height && sy < y1; ++sy)
                for (int sx = int(x0); sx < p.width && sx < x1; ++sx) {
                    const double part = (std::min(x1, sx + 1.0) - std::max(x0, double(sx))) * (std::min(y1, sy + 1.0) - std::max(y0, double(sy)));
                    if (part <= 0) continue;
                    const uint8_t* q = p.at(sx, sy);
                    const double seen = data ? part : part * q[3] / 255.0;
                    for (int c = 0; c < 3; ++c) sum[c] += q[c] * seen;
                    sum[3] += q[3] * part, area += part, shown += seen;
                }
            uint8_t* t = o.at(x, y);
            for (int c = 0; c < 3; ++c) t[c] = shown > 0 ? uint8_t(std::lround(sum[c] / shown)) : 0;
            t[3] = area > 0 ? uint8_t(std::lround(sum[3] / area)) : 0;
        }
    return o;
}

// --- An image as pictures --------------------------------------------------------------------------------------------------

const std::vector<std::string>& animArtLayers() {
    static const std::vector<std::string> names = {"diffuse", "bright", "teamcolor", "emissive", "normal", "specular", "ao", "depth"};
    return names;
}

namespace {
const std::string& fileLayer(const std::string& artLayer) {
    static const std::string both = "ao_depth";
    return artLayer == "ao" || artLayer == "depth" ? both : artLayer;
}

// A layer's pixels as its picture has them. The file has a normal's x and y in red and alpha, ao in green, depth in alpha.
void toPicture(const std::string& layer, ArtPicture& p) {
    if (layer != "normal" && layer != "ao" && layer != "depth") return;
    for (size_t i = 0; i + 3 < p.rgba.size(); i += 4) {
        uint8_t* q = &p.rgba[i];
        if (layer == "normal") {
            const float x = float(q[0]) / 127.5f - 1, y = float(q[3]) / 127.5f - 1, zz = 1 - x * x - y * y;
            q[1] = q[3], q[2] = uint8_t(std::lround((std::sqrt(std::max(0.0f, zz)) + 1) * 127.5f));
        } else {
            q[0] = q[2] = q[1] = layer == "ao" ? q[1] : q[3];
        }
        q[3] = 255;
    }
}

struct Box {
    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
    bool empty() const { return x0 >= x1 || y0 >= y1; }
    void add(int x, int y) { x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1); }
};

// The canvas of an image: its box, or a larger one around the same middle when its frames leave it.
void setCanvas(const AnimFile& file, const AnimFile::Image& im, int boxWidth, int boxHeight, AnimArt& art) {
    const int u = unitOf(file.scale);
    art.scale = file.scale, art.frames = int(im.frames.size());
    art.declared = im.boxWidth && im.boxHeight;
    art.boxWidth = art.declared ? (im.boxWidth + u - 1) / u : boxWidth, art.boxHeight = art.declared ? (im.boxHeight + u - 1) / u : boxHeight;
    if (!art.boxWidth || !art.boxHeight)
        for (const AnimFile::Frame& f : im.frames)
            art.boxWidth = std::max(art.boxWidth, (2 * f.xOff + f.width) / u), art.boxHeight = std::max(art.boxHeight, (2 * f.yOff + f.height) / u);
    int gx = 0, gy = 0;
    for (const AnimFile::Frame& f : im.frames) {
        if (!f.width || !f.height) continue;
        gx = std::max({gx, -int(f.xOff) / u, (f.xOff + f.width) / u - art.boxWidth}), gy = std::max({gy, -int(f.yOff) / u, (f.yOff + f.height) / u - art.boxHeight});
    }
    art.width = art.boxWidth + 2 * gx, art.height = art.boxHeight + 2 * gy;
}

// A damaged file can ask for more memory than there is.
bool tooLarge(const AnimArt& art, const AnimFile::Frame& f) {
    constexpr int64_t kMost = 64 * 1024 * 1024;
    return int64_t(art.width) * art.height > kMost || int64_t(f.width) * f.height > kMost;
}

bool layerPicture(const AnimFile::Layer& l, const AnimFile::Frame& f, int unit, ArtPicture& out) {
    out = ArtPicture::blank(f.width / unit, f.height / unit);
    if (out.empty()) return true;
    const int x0 = f.x / unit, y0 = f.y / unit;
    if (l.file.size() >= 4 && std::memcmp(l.file.data(), "BMP ", 4) == 0) {  // a mask: white where it is on
        if (l.file.size() - 4 < size_t(l.width) * size_t(l.height)) return false;
        for (int y = 0; y < out.height; ++y)
            for (int x = 0; x < out.width; ++x) {
                uint8_t* q = out.at(x, y);
                if (x0 + x < l.width && y0 + y < l.height) q[0] = q[1] = q[2] = l.file[4 + size_t(y0 + y) * l.width + size_t(x0 + x)];
                q[3] = 255;
            }
        return true;
    }
    DdsTexture t;
    if (!t.parse(l.file)) return false;
    decodeDds(t, x0, y0, out.width, out.height, out.rgba);
    return out.rgba.size() == size_t(out.width) * size_t(out.height) * 4;
}
}  // namespace

ArtPicture AnimArt::whole(const std::string& layer, int frame) const {
    ArtPicture o = ArtPicture::blank(width, height);
    const auto it = layers.find(layer);
    if (it == layers.end() || frame < 0 || frame >= int(it->second.size())) return o;
    const Frame& f = it->second[size_t(frame)];
    for (int y = std::max(0, -f.y); y < f.picture.height && f.y + y < height; ++y)
        for (int x = std::max(0, -f.x); x < f.picture.width && f.x + x < width; ++x) std::memcpy(o.at(f.x + x, f.y + y), f.picture.at(x, y), 4);
    return o;
}

void AnimArt::grow(int w, int h) {
    const int dx = std::max(0, (w - width + 1) / 2), dy = std::max(0, (h - height + 1) / 2);
    width += 2 * dx, height += 2 * dy;
    for (auto& [name, list] : layers)
        for (Frame& f : list) f.x += dx, f.y += dy;
}

bool readAnimArt(const AnimFile& file, int image, int boxWidth, int boxHeight, AnimArt& out, std::string& error) {
    out = {};
    const AnimFile::Image* im = file.shown(image);
    if (!im) return error = "the file has no image " + std::to_string(image), false;
    setCanvas(file, *im, boxWidth, boxHeight, out);
    const int u = unitOf(file.scale), cx = (out.width - out.boxWidth) / 2, cy = (out.height - out.boxHeight) / 2;
    for (const std::string& name : animArtLayers()) {
        const int l = file.layer(fileLayer(name));
        if (l < 0 || l >= int(im->layers.size()) || im->layers[size_t(l)].file.empty()) continue;
        std::vector<AnimArt::Frame>& list = out.layers[name];
        for (const AnimFile::Frame& f : im->frames) {
            if (tooLarge(out, f)) return error = "a frame is too large", false;
            AnimArt::Frame a;
            a.x = cx + (f.xOff >= 0 ? f.xOff / u : -((-f.xOff) / u)), a.y = cy + (f.yOff >= 0 ? f.yOff / u : -((-f.yOff) / u));
            if (!layerPicture(im->layers[size_t(l)], f, u, a.picture)) return error = "the layer " + name + " has a kind of texture that StarDraft 2 cannot read", false;
            toPicture(name, a.picture);
            list.push_back(std::move(a));
        }
    }
    return out.layers.contains("diffuse") || (error = "the image has no picture", false);
}

bool readAnimPicture(const AnimFile& file, int image, int boxWidth, int boxHeight, const std::string& layer, int frame, ArtPicture& out) {
    const AnimFile::Image* im = file.shown(image);
    const int l = file.layer(fileLayer(layer));
    if (!im || frame < 0 || frame >= int(im->frames.size()) || l < 0 || l >= int(im->layers.size()) || im->layers[size_t(l)].file.empty()) return false;
    AnimArt art;
    setCanvas(file, *im, boxWidth, boxHeight, art);
    const int u = unitOf(file.scale);
    const AnimFile::Frame& f = im->frames[size_t(frame)];
    if (tooLarge(art, f)) return false;
    AnimArt::Frame a;
    a.x = (art.width - art.boxWidth) / 2 + f.xOff / u, a.y = (art.height - art.boxHeight) / 2 + f.yOff / u;
    if (!layerPicture(im->layers[size_t(l)], f, u, a.picture)) return false;
    toPicture(layer, a.picture);
    art.layers[layer].push_back(std::move(a));
    out = art.whole(layer, 0);
    return true;
}

bool writeAnimArt(AnimFile& file, int image, const AnimArt& art, std::string& error) { return writeAnimArts({{&file, &art}}, image, error); }

bool writeAnimArts(const std::vector<AnimPart>& parts, int image, std::string& error) {
    if (parts.empty() || image < 0) return error = "there are no pictures", false;
    struct Src {
        const std::vector<AnimArt::Frame>* a = nullptr;
        const std::vector<AnimArt::Frame>* b = nullptr;  // (ao_depth: the depth)
        bool any = false;
    };
    // The places below are in the units of the files' frames, from the corner of the first file's box.
    struct Part {
        AnimFile& file;
        const AnimArt& art;
        int u, cx, cy, dx, dy;  // a pixel of the canvas: (x - cx) * u + dx
        std::vector<Src> src;
        const std::vector<AnimArt::Frame>* list(const std::string& n) const { return art.layers.contains(n) ? &art.layers.at(n) : nullptr; }
        int placeX(int x) const { return (x - cx) * u + dx; }
        int placeY(int y) const { return (y - cy) * u + dy; }
    };
    std::vector<Part> all;
    const AnimArt& first = *parts[0].art;
    const int u0 = unitOf(first.scale), count = first.frames, boxW = first.boxWidth * u0, boxH = first.boxHeight * u0;
    int unit = 1;
    for (const AnimPart& p : parts) {
        const AnimArt& art = *p.art;
        if (art.scale != p.file->scale || art.frames <= 0 || art.frames > 0xFFFF || art.frames != count) return error = "there are no pictures", false;
        if (!art.layers.contains("diffuse")) return error = "there are no diffuse pictures", false;
        const int u = unitOf(art.scale);
        if (int64_t(std::max({art.width, art.height, art.boxWidth, art.boxHeight})) * u > 32767) return error = "the pictures are too large", false;
        // (boxes of another size have the same middle; an even distance, so that the pixels of both sizes meet)
        const auto between = [&](int box, int own) { return &art == &first ? 0 : 2 * int(std::lround((box - own * u) / 4.0)); };
        Part q{*p.file, art, u, (art.width - art.boxWidth) / 2, (art.height - art.boxHeight) / 2, between(boxW, art.boxWidth), between(boxH, art.boxHeight), std::vector<Src>(p.file->layerNames.size())};
        for (size_t l = 0; l < q.src.size(); ++l) {
            const std::string& n = q.file.layerNames[l];
            q.src[l].a = q.list(n == "ao_depth" ? "ao" : n), q.src[l].b = n == "ao_depth" ? q.list("depth") : nullptr;
            for (const auto* list : {q.src[l].a, q.src[l].b})
                if (list)
                    for (const AnimArt::Frame& f : *list) q.src[l].any |= !f.picture.empty();
        }
        unit = std::max(unit, u);
        all.push_back(std::move(q));
    }
    const auto pixel = [](const std::vector<AnimArt::Frame>* list, size_t f, int x, int y) -> const uint8_t* {
        if (!list || f >= list->size()) return nullptr;
        const AnimArt::Frame& a = (*list)[f];
        x -= a.x, y -= a.y;
        return x >= 0 && y >= 0 && x < a.picture.width && y < a.picture.height ? a.picture.at(x, y) : nullptr;
    };
    // Each frame's place: its diffuse and bright pictures, and where the player color and the glow are not black. (The same place as before: the texture's blocks then stay the same.)
    std::vector<AnimFile::Frame> frames(static_cast<size_t>(count));
    struct Cell {
        int w = 0, h = 0, x = 0, y = 0;
        std::vector<Bytes> layers;  // RGBA as the file has it: the layers of the first file, then the next one's
    };
    std::vector<Cell> cells;
    std::vector<int> cellOf(frames.size(), -1);
    std::unordered_multimap<uint64_t, int> known;
    for (size_t f = 0; f < frames.size(); ++f) {
        Box box;
        for (const Part& p : all) {
            const auto add = [&](int x0, int y0, int x1, int y1) { box.add(p.placeX(x0), p.placeY(y0)), box.add(p.placeX(x1) - 1, p.placeY(y1) - 1); };
            for (const char* name : {"diffuse", "bright"})
                if (const auto* list = p.list(name); list && f < list->size()) {
                    const AnimArt::Frame& a = (*list)[f];
                    if (!a.picture.empty()) add(a.x, a.y, a.x + a.picture.width, a.y + a.picture.height);
                }
            for (const char* name : {"teamcolor", "emissive"})
                if (const auto* list = p.list(name); list && f < list->size()) {
                    const AnimArt::Frame& a = (*list)[f];
                    for (int y = 0; y < a.picture.height; ++y)
                        for (int x = 0; x < a.picture.width; ++x)
                            if (const uint8_t* q = a.picture.at(x, y); q[3] && (q[0] || q[1] || q[2])) add(a.x + x, a.y + y, a.x + x + 1, a.y + y + 1);
                }
        }
        if (box.empty()) continue;
        if (unit > 1) box.x0 &= ~1, box.y0 &= ~1, box.x1 = (box.x1 + 1) & ~1, box.y1 = (box.y1 + 1) & ~1;
        Cell c;
        c.w = box.x1 - box.x0, c.h = box.y1 - box.y0;
        uint64_t hash = 1469598103934665603ull;
        for (const Part& p : all) {
            const int w = c.w / p.u, h = c.h / p.u, x0 = (box.x0 - p.dx) / p.u + p.cx, y0 = (box.y0 - p.dy) / p.u + p.cy;
            for (size_t l = 0; l < p.src.size(); ++l) {
                Bytes b;
                const std::string& name = p.file.layerNames[l];
                if (p.src[l].any) {
                    b.resize(size_t(w) * size_t(h) * 4);
                    uint8_t* t = b.data();
                    for (int y = y0; y < y0 + h; ++y)
                        for (int x = x0; x < x0 + w; ++x, t += 4) {
                            const uint8_t* q = pixel(p.src[l].a, f, x, y);
                            if (name == "ao_depth") {
                                const uint8_t* d = pixel(p.src[l].b, f, x, y);
                                t[1] = q && q[3] ? q[1] : 255, t[3] = d && d[3] ? d[1] : 0;
                            } else if (name == "normal") {
                                const float nx = q && q[3] ? float(q[0]) / 127.5f - 1 : 0, ny = q && q[3] ? float(q[1]) / 127.5f - 1 : 0, nz = q && q[3] ? float(q[2]) / 127.5f - 1 : 1;
                                const float len = std::max(1e-3f, std::sqrt(nx * nx + ny * ny + nz * nz));
                                t[0] = uint8_t(std::lround((nx / len + 1) * 127.5f)), t[3] = uint8_t(std::lround((ny / len + 1) * 127.5f));
                            } else if (q) {
                                std::memcpy(t, q, 4);
                            }
                        }
                }
                for (const uint8_t v : b) hash = (hash ^ v) * 1099511628211ull;
                c.layers.push_back(std::move(b));
            }
        }
        frames[f].xOff = int16_t(box.x0), frames[f].yOff = int16_t(box.y0);
        for (auto [it, end] = known.equal_range(hash); it != end; ++it)
            if (const Cell& k = cells[size_t(it->second)]; k.w == c.w && k.h == c.h && k.layers == c.layers) cellOf[f] = it->second;
        if (cellOf[f] < 0) cellOf[f] = int(cells.size()), known.emplace(hash, cellOf[f]), cells.push_back(std::move(c));
    }
    // The places in the texture: rows of pictures, the tallest first, at the width that needs the least.
    std::vector<int> order(cells.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return cells[size_t(a)].h > cells[size_t(b)].h; });
    const auto up = [](int v, int n) { return (v + n - 1) / n * n; };
    int tw = 0, th = 0;
    const auto place = [&](int width) {
        int x = 0, y = 0, row = 0, used = 0;
        for (const int i : order) {
            Cell& c = cells[size_t(i)];
            const int w = up(c.w + 2 * unit, 4 * unit), h = up(c.h + 2 * unit, 4 * unit);  // (a gap: the game smooths the edges)
            if (x && x + w > width) x = 0, y += row, row = 0;
            c.x = x, c.y = y, x += w, row = std::max(row, h), used = std::max(used, x);
        }
        tw = std::max(4 * unit, used), th = std::max(4 * unit, y + row);
        return int64_t(tw) * th + int64_t(std::max(tw, th)) * 8;  // (of two the same, the one nearer to a square)
    };
    int bestWidth = 0;
    int64_t least = INT64_MAX;
    for (int w = 64; w <= kMaxTexture; w += w < 1024 ? 32 : 128) {
        const int64_t size = place(w);
        if (tw <= kMaxTexture && th <= kMaxTexture && size < least) least = size, bestWidth = w;
    }
    if (!bestWidth) return error = "the pictures do not fit into one texture (" + std::to_string(kMaxTexture) + " x " + std::to_string(kMaxTexture) + ")", false;
    place(bestWidth);
    for (size_t f = 0; f < frames.size(); ++f) {
        if (cellOf[f] < 0) continue;
        const Cell& c = cells[size_t(cellOf[f])];
        frames[f].x = uint16_t(c.x), frames[f].y = uint16_t(c.y), frames[f].width = uint16_t(c.w), frames[f].height = uint16_t(c.h);
    }
    if (const AnimFile& file = all[0].file; image < int(file.images.size()) && file.images[size_t(image)].ref < 0)
        for (size_t f = 0; f < frames.size() && f < file.images[size_t(image)].frames.size(); ++f) frames[f].unknown = file.images[size_t(image)].frames[f].unknown;
    size_t from = 0;  // (the part's first layer in a cell)
    for (const Part& p : all) {
        AnimFile::Image im;
        im.boxWidth = p.art.declared ? uint16_t(boxW) : 0, im.boxHeight = p.art.declared ? uint16_t(boxH) : 0;
        im.layers.resize(p.src.size());
        for (size_t l = 0; l < p.src.size(); ++l) {
            if (!p.src[l].any) continue;
            const std::string& name = p.file.layerNames[l];
            ArtPicture t = ArtPicture::blank(tw / p.u, th / p.u);
            bool part = false;  // a pixel that is partly there
            for (const Cell& c : cells)
                for (int y = 0; y < c.h / p.u; ++y) std::memcpy(t.at(c.x / p.u, c.y / p.u + y), &c.layers[from + l][size_t(y) * size_t(c.w / p.u) * 4], size_t(c.w / p.u) * 4);
            for (size_t i = 3; i < t.rgba.size() && !part; i += 4) part = t.rgba[i] != 0 && t.rgba[i] != 255;
            AnimFile::Layer& o = im.layers[l];
            o.width = uint16_t(t.width), o.height = uint16_t(t.height);
            if (p.file.scale == 1 && name == "teamcolor") {
                o.file.assign({'B', 'M', 'P', ' '});
                for (size_t i = 0; i < t.rgba.size(); i += 4) o.file.push_back(t.rgba[i + 3] >= 128 && t.rgba[i] >= 128 ? 255 : 0);
            } else if (name == "teamcolor" || name == "specular") {
                o.file = encodeDds(t, false, false, true);
            } else {
                o.file = encodeDds(t, p.file.scale != 1 || part, true, name == "normal" || name == "ao_depth");
            }
        }
        from += p.src.size();
        im.frames = frames;
        if (image >= int(p.file.images.size())) {
            if (p.file.type == 2 || image >= 0xFFFF) return error = "the file has no place for the image", false;
            for (AnimFile::Image none; int(p.file.images.size()) <= image;) none.ref = 0, p.file.images.push_back(none);  // (the ones between show image 0)
        }
        p.file.images[size_t(image)] = std::move(im);
    }
    return true;
}

// --- Other sizes and other files ---------------------------------------------------------------------------------------------

AnimArt scaledArt(const AnimArt& art, int scale) {
    if (scale == art.scale || scale <= 0) return art;
    AnimArt o;
    o.scale = scale, o.frames = art.frames;
    if (scale > art.scale) {
        const int m = scale / art.scale;
        o.width = art.width * m, o.height = art.height * m, o.boxWidth = art.boxWidth * m, o.boxHeight = art.boxHeight * m;
        for (const auto& [name, list] : art.layers)
            for (const AnimArt::Frame& f : list) {
                AnimArt::Frame n{f.x * m, f.y * m, ArtPicture::blank(f.picture.width * m, f.picture.height * m)};
                for (int y = 0; y < n.picture.height; ++y)
                    for (int x = 0; x < n.picture.width; ++x) std::memcpy(n.picture.at(x, y), f.picture.at(x / m, y / m), 4);
                o.layers[name].push_back(std::move(n));
            }
        return o;
    }
    const int k = art.scale / scale;
    const auto half = [&](int v) { return (v + 2 * k - 1) / (2 * k) * 2; };  // (an even size: the middle stays)
    o.width = half(art.width), o.height = half(art.height), o.boxWidth = half(art.boxWidth), o.boxHeight = half(art.boxHeight);
    const int px = o.width * k / 2 - art.width / 2, py = o.height * k / 2 - art.height / 2;
    for (const auto& [name, list] : art.layers) {
        const bool data = name != "diffuse" && name != "bright" && name != "emissive";
        for (const AnimArt::Frame& f : list) {
            AnimArt::Frame n;
            if (!f.picture.empty()) {
                const int x0 = (f.x + px) / k, y0 = (f.y + py) / k, x1 = (f.x + px + f.picture.width + k - 1) / k, y1 = (f.y + py + f.picture.height + k - 1) / k;
                ArtPicture whole = ArtPicture::blank((x1 - x0) * k, (y1 - y0) * k);
                for (int y = 0; y < f.picture.height; ++y) std::memcpy(whole.at(f.x + px - x0 * k, f.y + py - y0 * k + y), f.picture.at(0, y), size_t(f.picture.width) * 4);
                n = {x0, y0, resizedPicture(whole, x1 - x0, y1 - y0, data)};
                if (scale == 1)  // (a pixel is there or not)
                    for (size_t i = 3; i < n.picture.rgba.size(); i += 4) n.picture.rgba[i] = n.picture.rgba[i] >= 128 ? 255 : 0;
            }
            o.layers[name].push_back(std::move(n));
        }
    }
    return o;
}

AnimArt grpArt(const Grp& grp, std::span<const uint8_t> palette, int scale) {
    AnimArt a;
    a.scale = 1, a.width = a.boxWidth = grp.width, a.height = a.boxHeight = grp.height, a.frames = int(grp.frames.size());
    bool team = false;
    std::vector<AnimArt::Frame> mask;
    for (const Grp::Frame& f : grp.frames) {
        AnimArt::Frame d{f.x, f.y, ArtPicture::blank(f.width, f.height)}, t = d;
        for (size_t i = 0; i < f.pixels.size() && i * 4 + 3 < d.picture.rgba.size(); ++i) {
            const uint8_t c = f.pixels[i];
            uint8_t *q = &d.picture.rgba[i * 4], *m = &t.picture.rgba[i * 4];
            m[3] = 255;
            if (!c || size_t(c) * 4 + 3 >= palette.size()) continue;
            std::memcpy(q, &palette[size_t(c) * 4], 3), q[3] = 255;
            if (c >= 8 && c < 16) m[0] = m[1] = m[2] = 255, team = true;
        }
        a.layers["diffuse"].push_back(std::move(d)), mask.push_back(std::move(t));
    }
    if (team) a.layers["teamcolor"] = std::move(mask);
    return scaledArt(a, scale);
}

bool exportArt(const AnimArt& art, const fs::path& folder, int& files, std::string& error) {
    std::error_code ec;
    files = 0;
    fs::create_directories(folder, ec);
    for (const auto& [name, list] : art.layers)
        for (int f = 0; f < int(list.size()); ++f) {
            char n[64];
            std::snprintf(n, sizeof n, "%s_%03d.png", name.c_str(), f);
            const ArtPicture p = art.whole(name, f);
            if (!writePngFile(folder / n, p.width, p.height, p.rgba)) return error = std::string("cannot write ") + n, false;
            ++files;
        }
    return true;
}

void setArtPicture(AnimArt& art, const std::string& layer, int frame, const ArtPicture& pic) {
    if (frame < 0 || pic.empty()) return;
    if (!art.width) art.width = art.boxWidth = pic.width, art.height = art.boxHeight = pic.height;
    if (pic.width > art.width || pic.height > art.height) {
        art.grow(pic.width, pic.height);
        if (art.declared) art.boxWidth = art.width, art.boxHeight = art.height;
    }
    // Only the part that has something (the pictures of a large image take a lot of room).
    Box box;
    for (int y = 0; y < pic.height; ++y)
        for (int x = 0; x < pic.width; ++x)
            if (pic.at(x, y)[3]) box.add(x, y);
    AnimArt::Frame f;
    if (!box.empty()) {
        f.x = (art.width - pic.width) / 2 + box.x0, f.y = (art.height - pic.height) / 2 + box.y0;
        f.picture = ArtPicture::blank(box.x1 - box.x0, box.y1 - box.y0);
        for (int y = 0; y < f.picture.height; ++y) std::memcpy(f.picture.at(0, y), pic.at(box.x0, box.y0 + y), size_t(f.picture.width) * 4);
    }
    art.frames = std::max(art.frames, frame + 1);
    auto& list = art.layers[layer];
    if (int(list.size()) <= frame) list.resize(size_t(frame) + 1);
    list[size_t(frame)] = std::move(f);
}

static std::string utf8Name(const fs::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

bool importArt(const fs::path& folder, AnimArt& art, int& files, std::string& error) {
    struct Found {
        fs::path path;
        std::string layer;
        int frame = 0;
    };
    std::vector<Found> found;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::string ext = utf8Name(it->path().extension());
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".png" || it->path().stem().empty()) continue;
        const auto u8 = it->path().stem().u8string();
        std::string n(u8.begin(), u8.end());
        for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
        const size_t at = n.rfind('_');
        if (at == std::string::npos || at + 1 >= n.size() || n.size() - at > 6 || !std::all_of(n.begin() + long(at) + 1, n.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) continue;
        const int frame = std::atoi(n.c_str() + at + 1);
        n.resize(at);
        const auto is = [&](const std::string& l) { return n == l || (n.size() > l.size() && n.ends_with(l) && n[n.size() - l.size() - 1] == '_'); };
        if (is("ao_depth")) found.push_back({it->path(), "ao_depth", frame});
        else
            for (const std::string& l : animArtLayers())
                if (is(l)) found.push_back({it->path(), l, frame});
    }
    if (ec) return error = "cannot read the folder (" + ec.message() + ")", false;
    files = 0;
    if (found.empty()) return error = "the folder has no pictures with names such as diffuse_000.png", false;
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.frame < b.frame; });
    for (const Found& p : found) {
        if (p.frame > art.frames + 5000) return error = "the frame number of " + utf8Name(p.path.filename()) + " is too high", false;
        std::ifstream in(p.path, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), {});
        ArtPicture pic;
        if (!decodePicture(bytes, pic.width, pic.height, pic.rgba)) return error = "cannot read " + utf8Name(p.path.filename()), false;
        if (p.layer == "ao_depth") {
            ArtPicture ao = pic;
            toPicture("ao", ao), toPicture("depth", pic);
            setArtPicture(art, "ao", p.frame, ao), setArtPicture(art, "depth", p.frame, pic);
        } else {
            setArtPicture(art, p.layer, p.frame, pic);
        }
        ++files;
    }
    return true;
}

// --- .dds.grp ----------------------------------------------------------------------------------------------------------------

bool DdsGrp::read(std::span<const uint8_t> d, std::string& error) {
    *this = {};
    if (d.size() < 8 || d[7] != 16 || (d[6] != 1 && d[6] != 2 && d[6] != 4)) return error = "a .dds.grp file of an unknown kind", false;
    header.assign(d.begin(), d.begin() + 8);
    const int count = readU16(d, 4);
    size_t p = 8;
    for (int i = 0; i < count; ++i) {
        const size_t size = p + 12 <= d.size() ? readU32(d, p + 8) : 0;
        if (p + 12 > d.size() || size > d.size() - p - 12) return error = "the .dds.grp file is damaged", frames.clear(), false;
        frames.push_back({readU32(d, p), readU16(d, p + 4), readU16(d, p + 6), Bytes(d.begin() + long(p + 12), d.begin() + long(p + 12 + size))});
        p += 12 + size;
    }
    return true;
}

Bytes DdsGrp::write() const {
    Bytes b = header;
    b.resize(8);
    for (const Frame& f : frames) {
        appendU32(b, f.unknown), appendU16(b, f.width), appendU16(b, f.height), appendU32(b, uint32_t(f.dds.size()));
        b.insert(b.end(), f.dds.begin(), f.dds.end());
    }
    put32(b, 0, uint32_t(b.size())), put16(b, 4, uint32_t(frames.size()));
    return b;
}

ArtPicture DdsGrp::picture(int frame) const {
    ArtPicture p;
    DdsTexture t;
    if (frame < 0 || frame >= int(frames.size()) || !t.parse(frames[size_t(frame)].dds)) return p;
    p.width = t.width, p.height = t.height;
    decodeDds(t, 0, 0, t.width, t.height, p.rgba);
    return p;
}

void DdsGrp::set(int frame, const ArtPicture& picture) {
    if (frame < 0 || frame > int(frames.size()) || frame >= 0xFFFF || picture.empty()) return;
    DdsTexture t;
    const bool bc3 = frames.empty() || !t.parse(frames[size_t(std::min(frame, int(frames.size()) - 1))].dds) || t.format == DdsTexture::BC3;
    if (frame == int(frames.size())) frames.emplace_back();
    Frame& f = frames[size_t(frame)];
    f.width = uint16_t(picture.width), f.height = uint16_t(picture.height), f.dds = encodeDds(picture, bc3, true, false);
}

}  // namespace stardraft
