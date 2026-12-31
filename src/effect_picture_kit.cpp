#include "effect_picture_kit.h"

#include <algorithm>
#include <cmath>

#include "byteio.h"
#include "stardraft/game_data.h"
#include "stardraft/hd_assets.h"

namespace stardraft {

namespace {

struct PictureDotKey {
    uint16_t image;
    uint8_t frame, look;
};
#include "data/picture_dots.inc"

template <size_t N>
void addKeys(const PictureDotKey (&keys)[N], std::vector<EffectPictureDot>& out) {
    for (const auto& k : keys) out.push_back({k.image, k.frame, k.look, -1, false});
}

int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// One frame of an .anim file's image. `boxW`, `boxH`: the image's box in full-HD pixels.
bool readSource(const AnimImage& a, int frame, int boxW, int boxH, DotSource& out) {
    if (frame < 0 || size_t(frame) >= a.frames.size()) return false;
    const auto& f = a.frames[size_t(frame)];
    const float ts = a.texScale;
    const int x0 = int(f.x * ts), y0 = int(f.y * ts), w = int(f.width * ts), h = int(f.height * ts), grow = int(std::lround(1 / ts));
    if (w <= 0 || h <= 0 || w > 512 || h > 512 || x0 + w > a.diffuse.width || y0 + h > a.diffuse.height) return false;
    std::vector<uint8_t> color, mask;
    decodeDds(a.diffuse, x0, y0, w, h, color);
    if (a.teamColor.width == a.diffuse.width && a.teamColor.height == a.diffuse.height && !a.teamColor.data.empty()) decodeDds(a.teamColor, x0, y0, w, h, mask);
    if (color.size() < size_t(w) * h * 4) return false;
    out.x = floorDiv(f.xOff, grow) - boxW / grow / 2, out.y = floorDiv(f.yOff, grow) - boxH / grow / 2;
    out.width = w, out.height = h;
    out.px.resize(size_t(w) * h);
    for (size_t i = 0; i < out.px.size(); ++i) {
        auto& p = out.px[i];
        p.r = color[4 * i] / 255.0f, p.g = color[4 * i + 1] / 255.0f, p.b = color[4 * i + 2] / 255.0f, p.a = color[4 * i + 3] / 255.0f;
        p.team = mask.size() >= size_t(w) * h * 4 ? mask[4 * i] / 255.0f : 0.0f;
    }
    return true;
}

}  // namespace

std::vector<EffectPictureDot> pictureDotList(PictureFor look) {
    std::vector<EffectPictureDot> out;
    if (look == PictureFor::Hd) addKeys(kHdDots, out);
    else if (look == PictureFor::Sd) addKeys(kSdDots, out);
    else addKeys(kBothDots, out);
    return out;
}

PictureKit::PictureKit() : impl_(std::make_unique<Impl>()) {}
PictureKit::~PictureKit() = default;
bool PictureKit::loaded() const { return !impl_->frames.empty(); }

bool PictureKit::load(const GameData& data, std::string& error, const std::atomic<bool>* stop) {
    std::vector<std::pair<int, int>> want;
    for (const PictureFor look : {PictureFor::Both, PictureFor::Hd, PictureFor::Sd})
        for (const auto& d : pictureDotList(look)) want.push_back({d.image, d.frame});
    for (int f = 0; f < kColorDotFrames; ++f) want.push_back({kColorDotImage, f});
    want.push_back({kPixelImage, kPixelFrame});
    for (const int f : kPixelTextures) want.push_back({kPixelTexture, f});
    std::sort(want.begin(), want.end());
    want.erase(std::unique(want.begin(), want.end()), want.end());
    Bytes all;
    if (!data.readFileOffThread("SD\\mainSD.anim", all, error)) return error = "pictures need the game files of StarCraft: Remastered", false;
    // An SD image has no box: its .grp has it, and for some images it is not the HD file's.
    Bytes images, names;
    if (!data.readFileOffThread("arr\\images.dat", images, error) || !data.readFileOffThread("arr\\images.tbl", names, error)) return false;
    const auto grpBox = [&](int image, int& w, int& h) {
        if (images.size() < size_t(image) * 4 + 4) return false;
        const size_t entry = size_t(readU32(images, size_t(image) * 4)) * 2;
        const size_t at = entry && entry + 2 <= names.size() ? readU16(names, entry) : 0;
        std::string file = "unit\\", why;
        for (size_t i = at; at && i < names.size() && names[i]; ++i) file += char(names[i]);
        Bytes grp;
        if (!at || !data.readFileOffThread(file, grp, why) || grp.size() < 6) return false;
        w = readU16(grp, 2), h = readU16(grp, 4);
        return w > 0 && h > 0;
    };
    std::vector<Impl::Frame> frames;
    int boxW = 0, boxH = 0;
    AnimImage hd, sd;
    int read = -1;
    bool hasHd = false, hasSd = false;
    for (const auto& [image, frame] : want) {
        if (stop && *stop) return error = "stopped", false;
        if (image != read) {
            std::string why;
            read = image;
            hasHd = loadAnimImage(data, image, GraphicsQuality::HD2, hd, why, false, true);
            hasSd = readAnimImage(all, "SD\\mainSD.anim", image, sd, why) && grpBox(image, boxW, boxH);
        }
        if (!hasHd && !hasSd) continue;
        Impl::Frame f;
        f.image = uint16_t(image), f.frame = uint8_t(frame);
        if (hasHd) readSource(hd, frame, hd.boxWidth, hd.boxHeight, f.hd);
        if (hasSd) readSource(sd, frame, boxW * 4, boxH * 4, f.sd);
        frames.push_back(std::move(f));
    }
    if (frames.empty()) return error = "the game's files do not have the effects", false;
    impl_->frames = std::move(frames);
    return true;
}

const PictureKit::Impl::Frame* PictureKit::Impl::find(int image, int frame) const {
    const auto at = std::lower_bound(frames.begin(), frames.end(), std::pair{image, frame}, [](const Frame& f, const std::pair<int, int>& k) { return std::pair{int(f.image), int(f.frame)} < k; });
    return at != frames.end() && at->image == image && at->frame == frame ? &*at : nullptr;
}

DotArt PictureKit::Impl::art(const EffectPictureDot& dot, int64_t rgb, DotSize size) const {
    DotArt out;
    const Frame* f = find(dot.image, dot.frame);
    if (!f) return out;
    const DotSource& s = size == kDotSd ? f->sd : f->hd;
    if (s.px.empty()) return out;
    // A picture's own color, else a player's: a stock image that is not a colored dot has almost no player color.
    const float tr = rgb < 0 ? 0.0f : float((rgb >> 16) & 255) / 255, tg = rgb < 0 ? 0.0f : float((rgb >> 8) & 255) / 255, tb = rgb < 0 ? 0.0f : float(rgb & 255) / 255;
    out.width = s.width, out.height = s.height, out.x = dot.mirrored ? -(s.x + s.width) : s.x, out.y = s.y;
    out.px.resize(s.px.size());
    for (int y = 0; y < s.height; ++y)
        for (int x = 0; x < s.width; ++x) {
            const auto& p = s.px[size_t(y) * s.width + (dot.mirrored ? s.width - 1 - x : x)];
            float r = p.r, g = p.g, b = p.b, a = p.a;
            const float team = rgb < 0 ? 0.0f : p.team;
            r += (r * tr - r) * team, g += (g * tg - g) * team, b += (b * tb - b) * team;
            switch (dot.look) {
            case 6: a *= 0.5f; break;
            case 10: a *= 0.5f, r = g = b = 0; break;
            case 16: {
                const float l = r * 0.30196f + g * 0.59216f + b * 0.10980f;
                r = std::min(1.0f, l * 0.75f), g = std::min(1.0f, l * 1.125f), b = std::min(1.0f, l * 2.65f);
                break;
            }
            case 17: r = g = b = 1; break;
            case 100: r = 130 / 255.0f, g = b = 0; break;
            case 101: r = g = b = 0; break;
            case 102: r = 188 / 255.0f, g = 184 / 255.0f, b = 52 / 255.0f; break;
            case 103: r = 36 / 255.0f, g = 152 / 255.0f, b = 36 / 255.0f; break;
            default: break;
            }
            out.px[size_t(y) * s.width + x] = {r * a, g * a, b * a, a};
        }
    if (size == kDotHdSmall) {
        const int x0 = floorDiv(out.x, 2), y0 = floorDiv(out.y, 2), x1 = floorDiv(out.x + out.width + 1, 2), y1 = floorDiv(out.y + out.height + 1, 2);
        DotArt small;
        small.x = x0, small.y = y0, small.width = x1 - x0, small.height = y1 - y0;
        small.px.resize(size_t(small.width) * small.height);
        for (int y = 0; y < out.height; ++y)
            for (int x = 0; x < out.width; ++x) {
                const DotPixel& p = out.px[size_t(y) * out.width + x];
                DotPixel& q = small.px[size_t(floorDiv(out.y + y, 2) - y0) * small.width + size_t(floorDiv(out.x + x, 2) - x0)];
                q.r += p.r / 4, q.g += p.g / 4, q.b += p.b / 4, q.a += p.a / 4;
            }
        out = std::move(small);
    }
    // Without the empty edges.
    int l = out.width, t = out.height, r = 0, b = 0;
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x)
            if (out.px[size_t(y) * out.width + x].a > 0.008f) l = std::min(l, x), t = std::min(t, y), r = std::max(r, x + 1), b = std::max(b, y + 1);
    if (r <= l) return {};
    DotArt cut;
    cut.x = out.x + l, cut.y = out.y + t, cut.width = r - l, cut.height = b - t;
    for (int y = t; y < b; ++y) cut.px.insert(cut.px.end(), out.px.begin() + y * out.width + l, out.px.begin() + y * out.width + r);
    return cut;
}

}  // namespace stardraft
