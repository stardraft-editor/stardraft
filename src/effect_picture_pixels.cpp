// A picture of square pixels (effect_picture.h): the game has two images that are full rectangles, the same in HD and in SD
// (docs/dev/in-game-checks.md, E21). A pixel is not a small image: it is the part of a rectangle that the rectangles made
// after it leave free. So the picture is painted from one corner to the other. Each rectangle has its corner at the next
// wrong pixel and covers only pixels that come later. The rectangles that reach past the picture's end get black ones over
// them: the picture has a black edge at the right and below, which nobody sees on null tiles. Another picture there is made
// before it, so it lies over the edge (effectPictureOrder).

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "effect_picture_kit.h"

namespace stardraft {

namespace {

constexpr int kAny = 0;     // no pixel: nothing there, or black
constexpr int kBlack = 1;   // the first color
constexpr int kWrong = -1;  // a color that the palette does not have

struct Base {
    EffectPictureDot dot;
    float r, g, b;  // the mean color
    float uneven;   // how far its pixels are from that, squared
    int w, h;       // map pixels
};
// The rectangles in one color. 210 is the warp texture: its frames go from dark blue to light gray.
std::vector<Base> bases(const PictureKit::Impl& kit) {
    std::vector<Base> out;
    const auto add = [&](int image, int frame, int look) {
        const EffectPictureDot d{uint16_t(image), uint8_t(frame), uint8_t(look), -1, false};
        const DotArt a = kit.art(d, -1, kDotSd);
        if (a.empty()) return;
        double r = 0, g = 0, b = 0;
        for (const auto& p : a.px) r += p.r, g += p.g, b += p.b;
        const double n = double(a.px.size());
        r /= n, g /= n, b /= n;
        double far = 0;
        for (const auto& p : a.px) far += (p.r - r) * (p.r - r) + (p.g - g) * (p.g - g) + (p.b - b) * (p.b - b);
        out.push_back({d, float(r), float(g), float(b), float(far / n), a.width, a.height});
    };
    add(kPixelImage, kPixelFrame, 101);
    if (out.empty()) return out;
    for (const int look : {0, 100, 102, 103, 16}) add(kPixelImage, kPixelFrame, look);
    for (const int frame : kPixelTextures) add(kPixelTexture, frame, 0);
    return out;
}

// A color: a rectangle, with others in the same place that make it darker (a shadow) or lighter (white, half see-through).
struct Color {
    float r = 0, g = 0, b = 0, uneven = 0;
    int base = -1;
    int under = kAny;    // the color without the last of them
    int layer = -1;      // the last one (kLayers); -1: only the rectangle
    std::array<int, 5> then{kWrong, kWrong, kWrong, kWrong, kWrong};  // the color with one more
};
// What can lie over a color: a shadow, white, and three frames of the warp texture, each half see-through.
struct Layer {
    int image, frame, look;
};
constexpr std::array<Layer, 5> kLayers{{{kPixelImage, kPixelFrame, 10}, {kPixelImage, kPixelFrame, 6}, {kPixelTexture, 0, 6}, {kPixelTexture, 10, 6}, {kPixelTexture, 17, 6}}};
const Base* baseOf(const std::vector<Base>& bases, int image, int frame) {
    for (const Base& b : bases)
        if (b.dot.image == image && b.dot.frame == frame && (b.dot.look == 0)) return &b;
    return nullptr;
}
std::vector<Color> palette(const std::vector<Base>& bases) {
    std::vector<Color> out(1);  // (kAny)
    for (size_t i = 0; i < bases.size(); ++i) out.push_back({bases[i].r, bases[i].g, bases[i].b, bases[i].uneven, int(i)});
    for (size_t i = kBlack, end = out.size(); i < out.size() && i < 400; ++i) {
        int depth = 0;
        for (int k = int(i); out[size_t(k)].layer >= 0; k = out[size_t(k)].under) ++depth;
        if (depth == 2 || (i < end && i == size_t(kBlack))) continue;  // (black gets no shadow, and gray is white with one)
        for (size_t k = 0; k < kLayers.size(); ++k) {
            const Base* l = baseOf(bases, kLayers[k].image, kLayers[k].frame);
            if (!l) continue;
            Color c = out[i];
            const float a = k ? 0.5f : 0.0f;  // (the shadow is black)
            c.r = c.r * 0.5f + l->r * a, c.g = c.g * 0.5f + l->g * a, c.b = c.b * 0.5f + l->b * a, c.uneven = c.uneven * 0.25f + l->uneven * a * a;
            c.under = int(i), c.layer = int(k), c.then.fill(kWrong);
            // A color that is there already needs no longer way.
            const auto same = [&](const Color& o) { return o.base >= 0 && std::abs(o.r - c.r) + std::abs(o.g - c.g) + std::abs(o.b - c.b) < 0.06f; };
            if (std::any_of(out.begin() + 1, out.end(), same)) continue;
            out[i].then[k] = int(out.size());
            out.push_back(c);
        }
    }
    return out;
}

// The picture's pixels as colors of the palette.
struct Grid {
    int w = 0, h = 0;
    std::vector<int> px;
};

struct Paint {
    EffectPictureDot dot;
    int x = 0, y = 0;  // the rectangle's corner, map pixels from the picture's corner
    bool operator==(const Paint&) const = default;
};

class Painter {
public:
    Painter(const std::vector<Base>& bases, const std::vector<Color>& colors, int block) : bases_(bases), colors_(colors), block_(block) {}
    // The rectangles of a picture. `way`: 1 from the right, 2 from below, 4 column by column. False: more than `most`.
    bool go(const Grid& g, int way, size_t most, std::vector<Paint>& out) const {
        const bool right = way & 1, below = way & 2, columns = way & 4;
        const int reachX = (192 + block_ - 1) / block_ * 2, reachY = reachX, w = g.w + reachX, h = g.h + reachY;
        std::vector<int> at(size_t(w) * h, kAny);
        const auto want = [&](int x, int y) { return x >= g.w || y >= g.h ? kAny : g.px[size_t(below ? g.h - 1 - y : y) * g.w + size_t(right ? g.w - 1 - x : x)]; };
        const auto fine = [&](int have, int need) { return have == need || (need == kAny && have == kBlack); };
        // One rectangle on the pixels from x, y on.
        const auto put = [&](const EffectPictureDot& dot, int rw, int rh, int x, int y, auto&& color) {
            const int cw = (rw + block_ - 1) / block_, ch = (rh + block_ - 1) / block_, fw = rw / block_, fh = rh / block_;
            for (int j = y; j < std::min(h, y + ch); ++j)
                for (int i = x; i < std::min(w, x + cw); ++i) {
                    int& c = at[size_t(j) * w + i];
                    const int now = color(c);
                    // A pixel that it covers in part is wrong, but black in part is right where there is nothing or black.
                    if (i < x + fw && j < y + fh) c = now;
                    else if (now != kBlack || (c != kAny && c != kBlack)) c = kWrong;
                }
            out.push_back({dot, right ? (g.w - x) * block_ - rw : x * block_, below ? (g.h - y) * block_ - rh : y * block_});
        };
        const auto fix = [&](int x, int y) {
            const int have = at[size_t(y) * w + x], need = want(x, y);
            if (fine(have, need)) return true;
            std::vector<int> layers;
            int from = need == kAny ? kBlack : need;
            while (from != have && colors_[size_t(from)].layer >= 0) layers.push_back(colors_[size_t(from)].layer), from = colors_[size_t(from)].under;
            if (from != have || have == kAny) {
                const Base& b = bases_[size_t(colors_[size_t(from)].base)];
                put(b.dot, b.w, b.h, x, y, [&](int) { return from; });
            }
            for (size_t k = layers.size(); k-- > 0;) {
                const Layer& l = kLayers[size_t(layers[k])];
                const Base& p = *baseOf(bases_, l.image, l.frame);
                EffectPictureDot d = p.dot;
                d.look = uint8_t(l.look);
                put(d, p.w, p.h, x, y, [&](int c) { return c <= kAny ? kWrong : c == kBlack && layers[k] == 0 ? kBlack : colors_[size_t(c)].then[size_t(layers[k])]; });
            }
            return out.size() <= most;
        };
        for (int a = 0; a < (columns ? g.w : g.h); ++a)
            for (int b = 0; b < (columns ? g.h : g.w); ++b)
                if (!fix(columns ? a : b, columns ? b : a)) return false;
        for (int y = 0; y < h; ++y)  // (round it last: a black one there never reaches back)
            for (int x = y < g.h ? g.w : 0; x < w; ++x)
                if (!fix(x, y)) return false;
        return true;
    }

private:
    const std::vector<Base>& bases_;
    const std::vector<Color>& colors_;
    int block_;
};

// The dots of an animation are in one order for all frames. One list that has those of each frame in their order: `all`
// with those of `next` that it does not have yet.
std::vector<EffectPictureDot> joined(const std::vector<EffectPictureDot>& all, const std::vector<Paint>& next) {
    const size_t n = all.size(), m = next.size();
    std::vector<uint16_t> best((n + 1) * (m + 1), 0);  // the most that both have, from i and j on
    const auto at = [&](size_t i, size_t j) -> uint16_t& { return best[i * (m + 1) + j]; };
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;) at(i, j) = all[i] == next[j].dot ? uint16_t(at(i + 1, j + 1) + 1) : std::max(at(i + 1, j), at(i, j + 1));
    std::vector<EffectPictureDot> out;
    size_t i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && all[i] == next[j].dot) out.push_back(all[i]), ++i, ++j;
        else if (j == m || (i < n && at(i + 1, j) >= at(i, j + 1))) out.push_back(all[i++]);
        else out.push_back(next[j++].dot);
    }
    return out;
}

// Which dot each rectangle of a frame is. The most dots stay where they were in the last frame.
std::vector<int> placed(const std::vector<EffectPictureDot>& all, const std::vector<Paint>& frame, const std::vector<const Paint*>& last) {
    const size_t n = all.size(), m = frame.size();
    constexpr int kNo = -1000000;
    std::vector<int> best((n + 1) * (m + 1), kNo);
    const auto at = [&](size_t i, size_t j) -> int& { return best[i * (m + 1) + j]; };
    const auto worth = [&](size_t i, size_t j) { return last[i] && last[i]->x == frame[j].x && last[i]->y == frame[j].y ? 2 : 0; };
    for (size_t i = 0; i <= n; ++i) at(i, m) = 0;
    for (size_t i = n; i-- > 0;) {
        at(i, m) = at(i + 1, m) + (last[i] ? 0 : 1);  // (a dot that is hidden and stays so)
        for (size_t j = m; j-- > 0;) {
            at(i, j) = at(i + 1, j) + (last[i] ? 0 : 1);
            if (all[i] == frame[j].dot) at(i, j) = std::max(at(i, j), at(i + 1, j + 1) + worth(i, j));
        }
    }
    std::vector<int> out(m, -1);
    for (size_t i = 0, j = 0; i < n && j < m; ++i)
        if (all[i] == frame[j].dot && at(i, j) == at(i + 1, j + 1) + worth(i, j)) out[j++] = int(i);
    return out;
}

}  // namespace

bool convertPixels(const PictureKit::Impl& kit, const PictureFrames& f, int cycles, int most, const PictureProgress& progress, EffectPicture& out, std::string& why) {
    const std::vector<Base> all = bases(kit);
    if (all.empty()) return why = "the game's files do not have the effects", false;
    const std::vector<Color> colors = palette(all);
    const int step = f.block > 1 ? f.block : 1, side = std::max(f.width, f.height);
    std::vector<int> sizes;  // of a pixel, the smallest first
    const int least = f.width * f.height <= most ? step : std::max(2, step);  // (one map pixel: only a small picture has the dots)
    for (int b = least; b <= std::max(48, step); b += step)
        if (side / b >= 2 || b == least) sizes.push_back(b);
    for (size_t s = 0; s < sizes.size(); ++s) {
        const int block = sizes[s];
        const bool last = s + 1 == sizes.size();
        const Painter painter(all, colors, block);
        std::vector<Grid> grids;
        const int gw = std::max(1, (f.width + block / 2) / block), gh = std::max(1, (f.height + block / 2) / block);
        double error = 0, count = 0;
        const auto stopped = [&](float part) { return progress && !progress((float(s) + part) / float(sizes.size()), {}); };
        for (size_t t = 0; t < f.rgba.size(); ++t) {
            if (stopped(0.2f * float(t) / float(f.rgba.size()))) return why.clear(), false;
            Grid g{gw, gh, std::vector<int>(size_t(gw) * gh, kAny)};
            const auto& px = f.rgba[t];
            for (int y = 0; y < gh; ++y)
                for (int x = 0; x < gw; ++x) {
                    double r = 0, gr = 0, b = 0, a = 0, n = 0;  // (the middle of the pixel: its edges have the next one's color too)
                    const int in = f.block > 1 ? 0 : block / 4;
                    for (int j = std::min(y * block + in, f.height - 1); j < std::min(f.height, std::max(y * block + in + 1, (y + 1) * block - in)); ++j)
                        for (int i = std::min(x * block + in, f.width - 1); i < std::min(f.width, std::max(x * block + in + 1, (x + 1) * block - in)); ++i) {
                            const uint8_t* p = &px[(size_t(j) * f.width + i) * 4];
                            const double c = p[3] / 255.0;
                            r += p[0] * c, gr += p[1] * c, b += p[2] * c, a += c, ++n;
                        }
                    if (n < 1 || a < n / 2) continue;
                    r /= a * 255, gr /= a * 255, b /= a * 255;
                    double least = 1e30;
                    int& to = g.px[size_t(y) * gw + x];
                    for (size_t k = 1; k < colors.size(); ++k) {
                        const Color& c = colors[k];
                        const double dr = c.r - r, dg = c.g - gr, db = c.b - b, light = 0.3 * dr + 0.59 * dg + 0.11 * db;
                        const double d = dr * dr + dg * dg + db * db + 2 * light * light + c.uneven + (c.layer >= 0 ? 0.002 : 0);
                        if (d < least) least = d, to = int(k);
                    }
                    const Color& c = colors[size_t(to)];
                    error += (std::abs(c.r - r) + std::abs(c.g - gr) + std::abs(c.b - b)) / 3, ++count;
                }
            grids.push_back(std::move(g));
        }
        // The way with the fewest dots, one for all frames. Both leave the black edge at the right and below.
        std::vector<std::vector<Paint>> frames;
        std::vector<EffectPictureDot> dots;
        bool fits = false;
        for (const int way : {0, 4}) {
            const size_t room = fits ? dots.size() - 1 : size_t(most);
            std::vector<std::vector<Paint>> in(grids.size());
            std::vector<EffectPictureDot> d;
            bool ok = true;
            for (size_t t = 0; t < grids.size() && ok; ++t) {
                if (stopped(0.2f + 0.1f * (float(way) + 4 * float(t) / float(grids.size())))) return why.clear(), false;
                ok = painter.go(grids[t], way, room, in[t]);
                if (ok && t) d = joined(d, in[t]);
                else if (ok)
                    for (const auto& p : in[t]) d.push_back(p.dot);
                ok = ok && d.size() <= room;
            }
            if (ok) frames = std::move(in), dots = std::move(d), fits = true;
            if (fits && dots.empty()) break;
        }
        if (!fits && !last) continue;
        if (!fits) return why = "the picture needs more dots", false;
        if (dots.empty()) return why = "there is nothing to see in the picture", false;
        // Where each dot is, and what changes from frame to frame.
        EffectPicture e;
        e.width = gw * block, e.height = gh * block, e.cycles = std::max(1, cycles), e.dots = dots;
        std::vector<std::vector<const Paint*>> at;
        std::vector<const Paint*> was(dots.size(), nullptr);
        for (const auto& p : frames) {
            if (stopped(1.0f)) return why.clear(), false;
            const std::vector<int> to = placed(dots, p, was);
            std::vector<const Paint*> now(dots.size(), nullptr);
            for (size_t j = 0; j < p.size(); ++j)
                if (to[j] >= 0) now[size_t(to[j])] = &p[j];
            at.push_back(now), was = std::move(now);
        }
        std::map<std::array<int, 3>, std::array<int, 2>> corner;  // the art's corner from the dot's place
        for (const auto& d : dots)
            if (auto [it, fresh] = corner.try_emplace({d.image, d.frame, d.look}); fresh) {
                const DotArt a = kit.art(d, -1, kDotSd);
                it->second = {a.x, a.y};
            }
        const auto change = [&](const std::vector<const Paint*>* a, const std::vector<const Paint*>& b) {
            std::vector<EffectPictureMove> m;
            for (size_t i = 0; i < b.size(); ++i) {
                const Paint* old = a ? (*a)[i] : nullptr;
                if (old == b[i] || (old && b[i] && *old == *b[i])) continue;
                const auto& c = corner[{dots[i].image, dots[i].frame, dots[i].look}];
                if (b[i]) m.push_back({uint16_t(i), int16_t(b[i]->x - e.width / 2 - c[0]), int16_t(b[i]->y - e.height / 2 - c[1])});
                else m.push_back({uint16_t(i)});
            }
            return m;
        };
        for (size_t t = 0; t < at.size(); ++t) e.frames.push_back(change(t ? &at[t - 1] : nullptr, at[t]));
        if (at.size() > 1) e.frames.push_back(change(&at.back(), at[0]));
        // Many moves in one game frame make the game slow: larger pixels.
        size_t moves = 0;
        for (size_t t = 1; t < e.frames.size(); ++t) moves += e.frames[t].size();
        if (!last && at.size() > 1 && moves / at.size() > size_t(kPixelMoves)) continue;
        e.errorHd = e.errorSd = count > 0 ? float(std::lround(error / count * 10000)) / 10000.0f : 0.0f;  // (as the file has it)
        out = std::move(e);
        return true;
    }
    return false;
}

}  // namespace stardraft
